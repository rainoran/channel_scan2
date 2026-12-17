// MPMCRingBuffer.hpp
#pragma once
#ifndef MPMC_RING_BUFFER_HPP
#define MPMC_RING_BUFFER_HPP

#include <Windows.h>
#include <atomic>
#include <vector>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include "MemoryBudgetManager.hpp"
#include <chrono>
#include "DebugManager.h"

// ===== 追加トグル（既定ON推奨：薄いスピンロックでMP/MC競合を止める） =====
#ifndef MPMC_SAFE_LOCKS
#define MPMC_SAFE_LOCKS 1
#endif

// 管理対象の確保/解放イベントのみ出力。Push/Popは記録しない。
#ifndef TSCEPG_MEMORY_BUDGET_EVENT_LOG
#define TSCEPG_MEMORY_BUDGET_EVENT_LOG 1
#endif

template<typename T>
class MPMCRingBuffer {
public:
    // 旧コンストラクターは既存呼び出し互換のため予算管理なし。
    // 既存動作への影響を避け、利用箇所ごとに2引数版へ切り替える。
    explicit MPMCRingBuffer(std::size_t requestedCapacity)
        : capacity(requestedCapacity), head(0), tail(0)
    {
        ValidateCapacity_();
        buffer.resize(capacity);
    }

    // TS受信開始前の予算予約。確保済みリングは稼働中に縮小・解放しない。
    // tunerId は物理チューナー識別子。space/ch番号ではない。
    MPMCRingBuffer(
        std::size_t requestedCapacity,
        std::uint32_t tunerId,
        TSCEPG::MemoryBudget::Priority priority =
        TSCEPG::MemoryBudget::Priority::ProtectedStream)
        : capacity(requestedCapacity), tunerId_(tunerId), head(0), tail(0)
    {
        ValidateCapacity_();

        std::size_t requestedBytes = 0;
        if (!TSCEPG::MemoryBudget::TryCalculateBytes(
            capacity, sizeof(T), requestedBytes) || requestedBytes == 0) {
            throw std::length_error("MPMC ring allocation size overflow");
        }

        TSCEPG::MemoryBudget::Denied reason =
            TSCEPG::MemoryBudget::Denied::None;
        if (!TSCEPG::MemoryBudget::TryReserveForTuner(
            TSCEPG::MemoryBudget::Group::TsRing, tunerId_,
            static_cast<std::uint64_t>(requestedBytes), budget_,
            priority, &reason)) {
            // 予算判定が働いて拒否した場合だけ1回記録。
#if TSCEPG_MEMORY_BUDGET_EVENT_LOG
            try {
                DebugLogFormat(
                    L"[MEM-BUDGET][RING][DENIED] tuner=%u capacity=%zu bytes=%llu reason=%ls",
                    static_cast<unsigned>(tunerId_), capacity,
                    static_cast<unsigned long long>(requestedBytes),
                    TSCEPG::MemoryBudget::DeniedText(reason));
            }
            catch (...) {}
#endif
            throw std::bad_alloc();
        }

        // 例外時はメンバー逆順破棄: bufferを先に破棄→budget_がReset。
        buffer.resize(capacity);
        if (!budget_.Confirm()) {
            throw std::bad_alloc();
        }
#if TSCEPG_MEMORY_BUDGET_EVENT_LOG
        try {
            DebugLogFormat(
                L"[MEM-BUDGET][RING][RESERVED] tuner=%u capacity=%zu bytes=%llu",
                static_cast<unsigned>(tunerId_), capacity,
                static_cast<unsigned long long>(requestedBytes));
        }
        catch (...) {}
#endif
    }

    ~MPMCRingBuffer() noexcept
    {
        if (!budget_.IsHeld()) return; // 旧1引数版はログも予約操作もしない。

        // 前提: producer/consumer停止・join完了後だけオブジェクトを破棄。
        // vectorを実際に破棄してから予約を返却し、完了イベントを出す。
        const std::uint64_t bytes = BudgetedBytes();
        {
            std::vector<T> released;
            buffer.swap(released);
        } // releasedが保持していた要素を破棄・実メモリ解放
        budget_.Reset();
#if TSCEPG_MEMORY_BUDGET_EVENT_LOG
        try {
            DebugLogFormat(
                L"[MEM-BUDGET][RING][RELEASED] tuner=%u capacity=%zu bytes=%llu",
                static_cast<unsigned>(tunerId_), capacity,
                static_cast<unsigned long long>(bytes));
        }
        catch (...) {}
#endif
    }

    MPMCRingBuffer(const MPMCRingBuffer&) = delete;
    MPMCRingBuffer& operator=(const MPMCRingBuffer&) = delete;
    MPMCRingBuffer(MPMCRingBuffer&&) = delete;
    MPMCRingBuffer& operator=(MPMCRingBuffer&&) = delete;

    [[nodiscard]] bool IsBudgetManaged() const noexcept {
        return budget_.IsHeld();
    }

    // 管理対象: 要素格納領域の要求サイズ。vectorの実容量やT内の間接確保は別途監視。
    [[nodiscard]] std::uint64_t BudgetedBytes() const noexcept {
        return budget_.IsHeld()
            ? static_cast<std::uint64_t>(capacity) * sizeof(T) : 0ULL;
    }

    // 管理ループ等の低頻度箇所で呼ぶ。188Bごとのパケット経路では呼ばない。
    void ReportQueueUsage(std::uint32_t oldestWaitMs = 0) const noexcept {
        if (!budget_.IsHeld() ||
            tunerId_ >= TSCEPG::MemoryBudget::MaxTuners) return;
        TSCEPG::MemoryBudget::ReportQueueSample(
            tunerId_, static_cast<std::uint64_t>(Size()) * sizeof(T),
            static_cast<std::uint64_t>(capacity - 1) * sizeof(T),
            oldestWaitMs);
    }

    // 満杯なら false。落ちない・壊れないことを最優先
    bool Push(const T& item) {
        auto t_start = std::chrono::high_resolution_clock::now();

#if MPMC_SAFE_LOCKS
        SpinLock push_guard(pushLock);
#endif
        const size_t currentTail = tail.load(std::memory_order_relaxed);
        const size_t nextTail = Increment(currentTail);

        // 満杯判定
        if (nextTail == head.load(std::memory_order_acquire)) {
            auto duration = std::chrono::duration_cast<std::chrono::microseconds>(
                std::chrono::high_resolution_clock::now() - t_start).count();
            if (duration > 100) {
                DebugLogFormat(L"[MPMC] Push失敗 (満) 時間: %lldμs", (long long)duration);
            }
            return false;
        }

        // スロット書き込み（Tが非trivialでもOK）
        buffer[currentTail] = item;

        // tailを前進
        tail.store(nextTail, std::memory_order_release);

        auto duration = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::high_resolution_clock::now() - t_start).count();
        if (duration > 100) {
            DebugLogFormat(L"[MPMC] Push成功 時間: %lldμs", (long long)duration);
        }
        return true;
    }

    // 期限付きPush（必要なら呼び出し側を最小変更でタイムアウト制御可能）
    template<class Rep, class Period>
    bool TryPushFor(const T& item, const std::chrono::duration<Rep, Period>& timeout) {
        const auto deadline = std::chrono::high_resolution_clock::now() + timeout;
        do {
            if (Push(item)) return true;
            // 満杯なら短い休止でスピン抑制（Windows固有でも標準関数でもOK）
            YieldShort_();
        } while (std::chrono::high_resolution_clock::now() < deadline);
        return false;
    }

    bool Pop(T& item) {
#if MPMC_SAFE_LOCKS
        SpinLock pop_guard(popLock);
#endif
        const size_t currentHead = head.load(std::memory_order_relaxed);
        if (currentHead == tail.load(std::memory_order_acquire)) {
            return false; // 空
        }

        item = buffer[currentHead];
        head.store(Increment(currentHead), std::memory_order_release);
        return true;
    }

    bool Peek(T& item) const {
        // Popとの同時読み書きを防ぐ。Peek時の要素寿命をpopLockで保護。
#if MPMC_SAFE_LOCKS
        SpinLock pop_guard(popLock);
#endif
        const size_t currentHead = head.load(std::memory_order_acquire);
        if (currentHead == tail.load(std::memory_order_acquire))
            return false;
        item = buffer[currentHead];
        return true;
    }

    bool IsEmpty() const {
        return head.load(std::memory_order_acquire) == tail.load(std::memory_order_acquire);
    }
    bool IsFull() const {
        return Increment(tail.load(std::memory_order_acquire)) == head.load(std::memory_order_acquire);
    }

    // 注意：稼働中に Clear は基本禁止。テストや停止時のみ使用推奨。
    void Clear() {
#if MPMC_SAFE_LOCKS
        SpinLock push_guard(pushLock);
        SpinLock pop_guard(popLock);
#endif
        head.store(0, std::memory_order_relaxed);
        tail.store(0, std::memory_order_relaxed);
    }

    size_t Capacity() const { return capacity; }

    size_t Size() const {
        const size_t h = head.load(std::memory_order_acquire);
        const size_t t = tail.load(std::memory_order_acquire);
        return (t + capacity - h) & (capacity - 1);
    }

private:
    // ====== 追加：超軽量スピンロック（false sharing 回避のためパディング）======
#if MPMC_SAFE_LOCKS
    struct SpinLock {
        explicit SpinLock(std::atomic_flag& f) : flag(f) { lock(); }
        ~SpinLock() { unlock(); }
        void lock() {
            // 短い指数バックオフでCPU燃焼を抑制
            for (uint32_t spins = 1;; spins = (spins < 32 ? spins << 1 : 32)) {
                for (uint32_t i = 0; i < spins; ++i) {
                    if (!flag.test_and_set(std::memory_order_acquire)) return;
                    YieldProcessor_(); // very short pause
                }
                // スピン拡大の合間に OS へも一瞬譲る
                ::SwitchToThread();
            }
        }
        void unlock() { flag.clear(std::memory_order_release); }
        std::atomic_flag& flag;
    };
    static inline void YieldProcessor_() noexcept {
        // x86ならPAUSE、なければ Sleep(0) 相当
#if defined(_M_IX86) || defined(_M_X64)
        ::YieldProcessor(); // <Windows.h>
#else
        ::SwitchToThread();
#endif
    }
    static inline void YieldShort_() noexcept {
        // 微小休止（log連打やCPU燃焼を抑止）
        YieldProcessor_();
    }

    // push/pop 用の独立ロック（false sharing防止のため64B境界）
    alignas(64) mutable std::atomic_flag pushLock = ATOMIC_FLAG_INIT;
    alignas(64) mutable std::atomic_flag popLock = ATOMIC_FLAG_INIT;
#endif

    size_t Increment(size_t i) const { return (i + 1) & (capacity - 1); }

    void ValidateCapacity_() const {
        if (capacity < 2 || (capacity & (capacity - 1)) != 0) {
            throw std::invalid_argument("MPMC capacity must be a power of 2 and >= 2");
        }
        if (capacity > std::vector<T>().max_size()) {
            throw std::length_error("MPMC capacity exceeds vector max_size");
        }
    }

    // 宣言順序が重要: bufferの破棄後にbudget_デストラクタが実行される。
    TSCEPG::MemoryBudget::Reservation budget_{};
    std::vector<T> buffer;
    const size_t capacity;
    std::uint32_t tunerId_ = TSCEPG::MemoryBudget::UnknownTuner;

    // head/tail は既にキャッシュライン分離済み
    alignas(64) std::atomic<size_t> head;
    alignas(64) std::atomic<size_t> tail;
};

#endif // MPMC_RING_BUFFER_HPP

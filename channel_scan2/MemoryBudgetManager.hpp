#pragma once
#ifndef TSCEPG_MEMORY_BUDGET_MANAGER_HPP
#define TSCEPG_MEMORY_BUDGET_MANAGER_HPP

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace TSCEPG::MemoryBudget {

    inline constexpr std::uint64_t MiB = 1024ULL * 1024ULL;
    inline constexpr std::uint64_t GiB = 1024ULL * MiB;
    inline constexpr std::uint32_t UnknownTuner = (std::numeric_limits<std::uint32_t>::max)();
    inline constexpr std::size_t MaxTuners = 16;
    inline constexpr std::uint32_t DefaultSafetyFactorPermille = 2000;

    // 既存の列挙順・値を維持する。
    enum class Group : std::uint8_t {
        TsReceive, TsRing, Filter, Eit, Epg, Timeshift,
        Recording, Debug, Other, Count
    };
    inline constexpr std::size_t GroupCount = static_cast<std::size_t>(Group::Count);

    enum class Denied : std::uint8_t {
        None, InvalidArgument, AlreadyReserved, TooLarge,
        SystemQueryFailed, ManagedBudgetExceeded, ProcessLimitExceeded,
        PhysicalMemoryLow, CommitLimitLow, ReservationTableFull,
        GroupBudgetExceeded, TunerBudgetExceeded, PriorityRestricted,
        PoolBlockTooLarge, AllocationFailed
    };

    enum class Pressure : std::uint8_t {
        Normal = 0, Warning = 1, Critical = 2, QueryFailed = 3, High = 4
    };

    enum class Priority : std::uint8_t {
        ProtectedStream, Normal, Optional
    };

    // UseStateは所有者が通知する処理状態。ReservationのPendingは「実確保前」を指し、別概念。
    enum class UseState : std::uint8_t {
        Active,          // 利用中。回収禁止
        ProcessingQueue, // MPMC/非同期書込などの処理待ち。回収禁止
        Reusable,        // 再利用予定。回収禁止（管理器は勝手に破棄しない）
        Reclaimable,     // 所有者が安全な解放を保証し、回収を許可
        Released         // 所有者が実データを解放済み
    };

    enum class ReclaimClass : std::uint8_t {
        DisposableCache, // 最初に回収する
        DerivedData,     // 再生成可能なデータ。後から回収する
    };

    struct Limits final {
        // 旧5項目の並びは維持。バイト単位。
        std::uint64_t managedMaxBytes = 0;
        std::uint64_t processPrivateMaxBytes = 0;
        std::uint64_t minFreePhysicalBytes = 0;
        std::uint64_t minFreeCommitBytes = 0;
        std::uint64_t maxSingleAllocationBytes = 0;
        // 0の追加しきい値・グループ上限は無効を意味する。
        std::uint64_t processWarnBytes = 0;
        std::uint64_t processHighBytes = 0;
        std::array<std::uint64_t, GroupCount> groupMaxBytes{};
        std::uint64_t perTunerBaseBytes = 0;
        std::uint64_t perTunerMaxBytes = 0;
        std::uint64_t maxCachedPoolBytes = 0;
        std::uint64_t maxPoolBlockBytes = 0;
        std::uint32_t adaptiveFactorPermille = DefaultSafetyFactorPermille;
    };

    struct OsMemory final {
        std::uint64_t totalPhysicalBytes = 0;
        std::uint64_t availablePhysicalBytes = 0;
        std::uint64_t commitLimitBytes = 0;
        std::uint64_t committedBytes = 0;
        std::uint64_t availableCommitBytes = 0;
        std::uint64_t processPrivateBytes = 0;
        std::uint64_t processWorkingSetBytes = 0;
        bool valid = false;
    };

    struct PoolStats final {
        std::uint64_t inUseBytes = 0;
        std::uint64_t cachedBytes = 0;
        std::uint64_t peakInUseBytes = 0;
        std::uint64_t hits = 0;
        std::uint64_t misses = 0;
        std::uint64_t allocationFailures = 0;
        std::uint64_t releasedBlocks = 0;
        std::uint32_t inUseBlocks = 0;
        std::uint32_t cachedBlocks = 0;
    };

    struct TunerUsage final {
        std::uint64_t reservedBytes = 0;      // プール待機・予約pendingを含む
        std::uint64_t peakReservedBytes = 0;
        std::uint64_t adaptiveBudgetBytes = 0; // 計測ベースの推奨枠。運用中に縮小しない
        std::uint64_t hardBudgetBytes = 0;
        std::uint64_t queuePeakBytes = 0;
        std::uint64_t lastQueueBytes = 0;
        std::uint64_t queueCapacityBytes = 0;
        std::uint32_t maxQueueWaitMs = 0;
        std::uint64_t queueWarningCount = 0;
    };

    struct ReclaimStats final {
        std::uint32_t registered = 0;
        std::uint32_t reclaimable = 0;
        std::uint64_t attempted = 0;
        std::uint64_t succeeded = 0;
        std::uint64_t failed = 0;
    };

    struct Status final {
        // 旧APIフィールドの並びは維持。
        OsMemory os{};
        std::uint64_t pendingBytes = 0;
        std::uint64_t activeBytes = 0;
        std::array<std::uint64_t, GroupCount> groupBytes{};
        std::uint32_t reservations = 0;
        std::uint64_t deniedCount = 0;
        Pressure pressure = Pressure::QueryFailed;
        // 追加統計
        std::array<std::uint64_t, MaxTuners> tunerBytes{};
        std::uint64_t peakManagedBytes = 0;
        PoolStats pool{};
        ReclaimStats reclaim{};
    };

    // TryReserve -> 実確保 -> Confirm -> 実解放 -> Reset。
    // 非コピー/非ムーブ。トークン自体の同時Reset/Confirmは呼び出し側が直列化する。
    class Reservation final {
    public:
        Reservation() noexcept = default;
        Reservation(const Reservation&) = delete;
        Reservation& operator=(const Reservation&) = delete;
        Reservation(Reservation&&) = delete;
        Reservation& operator=(Reservation&&) = delete;
        ~Reservation() noexcept;

        [[nodiscard]] bool IsHeld() const noexcept { return id_ != 0; }
        [[nodiscard]] bool Confirm() const noexcept;
        void Reset() noexcept;
    private:
        friend bool TryReserve(Group, std::uint64_t, Reservation&, Denied*) noexcept;
        friend bool TryReserveForTuner(Group, std::uint32_t, std::uint64_t,
            Reservation&, Priority, Denied*) noexcept;
        std::uint64_t id_ = 0;
    };

    // 生バッファは単一所有者が保持し、使用中/待機中の参照が0になってからReleaseする。
    // VirtualAllocの64KiB単位。AVX2等のアラインメントが必要な場合でも先頭は十分整列。
    class PoolBlock final {
    public:
        PoolBlock() noexcept = default;
        PoolBlock(const PoolBlock&) = delete;
        PoolBlock& operator=(const PoolBlock&) = delete;
        PoolBlock(PoolBlock&&) = delete;
        PoolBlock& operator=(PoolBlock&&) = delete;
        ~PoolBlock() noexcept;

        [[nodiscard]] bool IsHeld() const noexcept { return leaseId_ != 0; }
        [[nodiscard]] void* Data() const noexcept { return data_; }
        [[nodiscard]] std::uint64_t Size() const noexcept { return bytes_; }
        // プールへの返却（≠ OS解放）。処理完了の保証後に呼ぶ。
        void Release() noexcept;
    private:
        friend bool AcquireBlock(Group, std::uint64_t, PoolBlock&,
            std::uint32_t, Priority, Denied*) noexcept;
        std::uint64_t leaseId_ = 0;
        void* data_ = nullptr;
        std::uint64_t bytes_ = 0;
    };

    // bool true は「所有者による実解放に成功」。コールバック内で対応Reservation::Resetする。
    // 管理器のロック外で呼ばれる。Unregisterを呼ぶ側は所有者のmutexを保持しないこと。
    using ReclaimCallback = bool (*)(void* ownerContext) noexcept;

    // 登録の単位は所有者の安定したキャッシュ領域。使用中/待機中のデータは登録後も
    // UseState::Active / ProcessingQueue にとどめる。回収可能化は所有者自身の判断。
    class ReclaimRegistration final {
    public:
        ReclaimRegistration() noexcept = default;
        ReclaimRegistration(const ReclaimRegistration&) = delete;
        ReclaimRegistration& operator=(const ReclaimRegistration&) = delete;
        ReclaimRegistration(ReclaimRegistration&&) = delete;
        ReclaimRegistration& operator=(ReclaimRegistration&&) = delete;
        ~ReclaimRegistration() noexcept;

        [[nodiscard]] bool IsRegistered() const noexcept { return id_ != 0; }
        [[nodiscard]] bool SetState(UseState state) noexcept;
        // 実行中コールバックの完了を待つ場合がある。コールバック自身から呼ばない。
        void Unregister() noexcept;
    private:
        friend bool RegisterReclaimCandidate(ReclaimRegistration&, ReclaimCallback,
            void*, ReclaimClass) noexcept;
        std::uint64_t id_ = 0;
    };

    struct MaintenanceResult final {
        Pressure pressure = Pressure::QueryFailed;
        std::uint32_t poolBlocksFreed = 0;
        std::uint32_t callbacksAttempted = 0;
        std::uint32_t callbacksSucceeded = 0;
        bool skippedBusy = false;
    };

    [[nodiscard]] Limits DefaultLimits() noexcept;
    [[nodiscard]] bool Configure(const Limits& limits) noexcept;
    [[nodiscard]] bool QueryStatus(Status& out) noexcept;
    [[nodiscard]] Pressure GetPressure() noexcept;
    [[nodiscard]] bool GetPoolStats(PoolStats& out) noexcept;
    [[nodiscard]] bool GetTunerUsage(std::uint32_t tunerId, TunerUsage& out) noexcept;

    [[nodiscard]] bool TryReserve(Group group, std::uint64_t bytes,
        Reservation& reservation, Denied* reason = nullptr) noexcept;
    [[nodiscard]] bool TryReserveForTuner(Group group, std::uint32_t tunerId,
        std::uint64_t bytes, Reservation& reservation,
        Priority priority = Priority::Normal, Denied* reason = nullptr) noexcept;
    [[nodiscard]] bool AcquireBlock(Group group, std::uint64_t minimumBytes,
        PoolBlock& block, std::uint32_t tunerId = UnknownTuner,
        Priority priority = Priority::Normal, Denied* reason = nullptr) noexcept;

    // 使用中のプールは触らず、返却済みの領域だけOSへ返す。
    [[nodiscard]] std::uint32_t TrimIdleBlocks(
        std::uint64_t targetCachedBytes = 0) noexcept;

    [[nodiscard]] bool RegisterReclaimCandidate(ReclaimRegistration& registration,
        ReclaimCallback callback, void* ownerContext,
        ReclaimClass reclaimClass = ReclaimClass::DisposableCache) noexcept;

    // 管理器内にワーカーは持たない。GUI/タスク管理ループから低頻度で実行する。
    // Warning/High/Critical時、未使用プール→所有者公認Reclaimableの順で回収。
    // CriticalでもActiveやProcessingQueueのデータは絶対に解放しない。
    [[nodiscard]] MaintenanceResult RunMaintenance(
        std::uint32_t maxCallbacks = 8) noexcept;

    void ReportQueueSample(std::uint32_t tunerId,
        std::uint64_t queuedBytes, std::uint64_t capacityBytes,
        std::uint32_t waitMs) noexcept;
    [[nodiscard]] bool TryRecommendQueueBytes(std::uint64_t bitrateBitsPerSec,
        std::uint32_t maximumWaitMs, std::uint64_t maxAllowedBytes,
        std::uint64_t& outBytes,
        std::uint32_t safetyFactorPermille = DefaultSafetyFactorPermille) noexcept;

    [[nodiscard]] inline bool TryCalculateBytes(std::size_t elementCount,
        std::size_t elementBytes, std::size_t& outBytes) noexcept {
        outBytes = 0;
        if (elementBytes != 0 && elementCount >
            (std::numeric_limits<std::size_t>::max)() / elementBytes) return false;
        outBytes = elementCount * elementBytes;
        return true;
    }

    [[nodiscard]] const wchar_t* DeniedText(Denied reason) noexcept;

} // namespace TSCEPG::MemoryBudget
#endif // TSCEPG_MEMORY_BUDGET_MANAGER_HPP

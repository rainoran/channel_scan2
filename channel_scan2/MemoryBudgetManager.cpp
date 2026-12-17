#include "MemoryBudgetManager.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <Psapi.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>

#if defined(_MSC_VER)
#pragma comment(lib, "Psapi.lib")
#endif

namespace TSCEPG::MemoryBudget {
    namespace {

        constexpr std::size_t kMaxEntries = 1024;
        constexpr std::size_t kMaxReclaimers = 64;
        constexpr std::uint64_t kPoolGranularity = 64ULL * 1024ULL;
        constexpr auto kMaxU64 = (std::numeric_limits<std::uint64_t>::max)();

        enum class EntryState : std::uint8_t {
            Free, Pending, Active, PoolPending, PoolUsed, PoolCached, PoolFreeing
        };

        struct Entry final {
            std::uint64_t id = 0;
            std::uint64_t bytes = 0;
            Group group = Group::Other;
            std::uint32_t tuner = UnknownTuner;
            EntryState state = EntryState::Free;
            void* address = nullptr;
        };

        struct ReclaimEntry final {
            std::uint64_t id = 0;
            ReclaimCallback callback = nullptr;
            void* context = nullptr;
            ReclaimClass reclaimClass = ReclaimClass::DisposableCache;
            UseState state = UseState::Active;
            bool inFlight = false;
            bool removing = false;
        };

        struct Totals final {
            std::uint64_t active = 0;
            std::uint64_t pending = 0;
            std::array<std::uint64_t, GroupCount> groups{};
            std::array<std::uint64_t, MaxTuners> tuners{};
            std::uint32_t entries = 0;
            PoolStats pool{};
        };

        SRWLOCK g_lock = SRWLOCK_INIT;
        std::array<Entry, kMaxEntries> g_entries{};
        std::array<ReclaimEntry, kMaxReclaimers> g_reclaimers{};
        std::array<TunerUsage, MaxTuners> g_tuners{};
        Limits g_limits = DefaultLimits();
        std::uint64_t g_nextId = 1;
        std::uint64_t g_nextReclaimId = 1;
        std::uint64_t g_deniedCount = 0;
        std::uint64_t g_peakManaged = 0;
        std::uint64_t g_peakPoolUsed = 0;
        std::uint64_t g_poolHits = 0;
        std::uint64_t g_poolMisses = 0;
        std::uint64_t g_poolFailures = 0;
        std::uint64_t g_poolFreed = 0;
        std::uint64_t g_reclaimAttempted = 0;
        std::uint64_t g_reclaimSucceeded = 0;
        std::uint64_t g_reclaimFailed = 0;
        std::atomic_bool g_maintenanceRunning{ false };

        [[nodiscard]] std::uint64_t AddSaturated(
            std::uint64_t a, std::uint64_t b) noexcept
        {
            return (b > kMaxU64 - a) ? kMaxU64 : a + b;
        }

        [[nodiscard]] bool MultiplyChecked(
            std::uint64_t a, std::uint64_t b, std::uint64_t& out) noexcept
        {
            out = 0;
            if (a != 0 && b > kMaxU64 / a) return false;
            out = a * b;
            return true;
        }

        [[nodiscard]] bool HasRoom(
            std::uint64_t cap, std::uint64_t used,
            std::uint64_t pending, std::uint64_t request) noexcept
        {
            if (used > cap) return false;
            cap -= used;
            if (pending > cap) return false;
            return request <= cap - pending;
        }

        [[nodiscard]] std::size_t GroupIndex(Group group) noexcept
        {
            return static_cast<std::size_t>(group);
        }

        [[nodiscard]] bool IsTunerValid(std::uint32_t tuner) noexcept
        {
            return tuner == UnknownTuner || tuner < MaxTuners;
        }

        [[nodiscard]] Denied ValidateRequest(
            Group group, std::uint32_t tuner, std::uint64_t bytes) noexcept
        {
            if (GroupIndex(group) >= GroupCount || !IsTunerValid(tuner) ||
                bytes == 0 ||
                bytes > static_cast<std::uint64_t>(
                    (std::numeric_limits<std::size_t>::max)())) {
                return Denied::InvalidArgument;
            }
            return Denied::None;
        }

        [[nodiscard]] bool RoundPoolBytes(
            std::uint64_t requested, std::uint64_t& rounded) noexcept
        {
            rounded = 0;
            if (requested == 0 || requested > kMaxU64 - (kPoolGranularity - 1))
                return false;
            rounded = ((requested + kPoolGranularity - 1) / kPoolGranularity)
                * kPoolGranularity;
            return rounded <= static_cast<std::uint64_t>(
                (std::numeric_limits<std::size_t>::max)());
        }

        [[nodiscard]] bool ReadOs(OsMemory& out) noexcept
        {
            out = OsMemory{};
            MEMORYSTATUSEX mem{};
            mem.dwLength = sizeof(mem);
            PERFORMANCE_INFORMATION perf{};
            perf.cb = sizeof(perf);
            PROCESS_MEMORY_COUNTERS_EX proc{};
            proc.cb = sizeof(proc);

            if (!::GlobalMemoryStatusEx(&mem) ||
                !::GetPerformanceInfo(&perf, sizeof(perf)) ||
                !::GetProcessMemoryInfo(
                    ::GetCurrentProcess(),
                    reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&proc),
                    sizeof(proc))) {
                return false;
            }
            const auto page = static_cast<std::uint64_t>(perf.PageSize);
            if (page == 0 ||
                static_cast<std::uint64_t>(perf.CommitLimit) > kMaxU64 / page ||
                static_cast<std::uint64_t>(perf.CommitTotal) > kMaxU64 / page) {
                return false;
            }
            out.totalPhysicalBytes = static_cast<std::uint64_t>(mem.ullTotalPhys);
            out.availablePhysicalBytes = static_cast<std::uint64_t>(mem.ullAvailPhys);
            out.commitLimitBytes = static_cast<std::uint64_t>(perf.CommitLimit) * page;
            out.committedBytes = static_cast<std::uint64_t>(perf.CommitTotal) * page;
            out.availableCommitBytes = out.commitLimitBytes > out.committedBytes
                ? out.commitLimitBytes - out.committedBytes : 0;
            out.processPrivateBytes = static_cast<std::uint64_t>(proc.PrivateUsage);
            out.processWorkingSetBytes = static_cast<std::uint64_t>(proc.WorkingSetSize);
            out.valid = true;
            return true;
        }

        [[nodiscard]] std::uint64_t PhysicalReserve(
            const Limits& limits, const OsMemory& os) noexcept
        {
#if defined(_M_IX86)
            const auto dynamicReserve = os.totalPhysicalBytes / 16;
#else
            const auto dynamicReserve = os.totalPhysicalBytes / 8;
#endif
            return (dynamicReserve > limits.minFreePhysicalBytes)
                ? dynamicReserve : limits.minFreePhysicalBytes;
        }

        [[nodiscard]] Pressure DetectPressure(
            const Limits& limits, const OsMemory& os) noexcept
        {
            if (!os.valid) return Pressure::QueryFailed;
            const auto physical = PhysicalReserve(limits, os);
            const auto commit = limits.minFreeCommitBytes;
            if (os.processPrivateBytes >= limits.processPrivateMaxBytes ||
                os.availablePhysicalBytes <= physical ||
                os.availableCommitBytes <= commit) {
                return Pressure::Critical;
            }
            if ((limits.processHighBytes != 0 &&
                os.processPrivateBytes >= limits.processHighBytes) ||
                os.availablePhysicalBytes <= AddSaturated(physical, physical / 4) ||
                os.availableCommitBytes <= AddSaturated(commit, commit / 4)) {
                return Pressure::High;
            }
            if ((limits.processWarnBytes != 0 &&
                os.processPrivateBytes >= limits.processWarnBytes) ||
                os.availablePhysicalBytes <= AddSaturated(physical, physical / 2) ||
                os.availableCommitBytes <= AddSaturated(commit, commit / 2)) {
                return Pressure::Warning;
            }
            return Pressure::Normal;
        }

        // 全てLocked関数は g_lock を保持した状態でだけ実行する。
        [[nodiscard]] Entry* FindEntryLocked(std::uint64_t id) noexcept
        {
            for (auto& entry : g_entries)
                if (entry.id == id && entry.state != EntryState::Free) return &entry;
            return nullptr;
        }

        [[nodiscard]] Entry* FindFreeEntryLocked() noexcept
        {
            for (auto& entry : g_entries)
                if (entry.state == EntryState::Free) return &entry;
            return nullptr;
        }

        [[nodiscard]] ReclaimEntry* FindReclaimerLocked(std::uint64_t id) noexcept
        {
            for (auto& entry : g_reclaimers)
                if (entry.id == id) return &entry;
            return nullptr;
        }

        [[nodiscard]] Totals SumLocked() noexcept
        {
            Totals total{};
            total.pool.hits = g_poolHits;
            total.pool.misses = g_poolMisses;
            total.pool.allocationFailures = g_poolFailures;
            total.pool.releasedBlocks = g_poolFreed;
            total.pool.peakInUseBytes = g_peakPoolUsed;
            for (const auto& entry : g_entries) {
                if (entry.state == EntryState::Free) continue;
                ++total.entries;
                const bool pending = entry.state == EntryState::Pending ||
                    entry.state == EntryState::PoolPending;
                if (pending) total.pending = AddSaturated(total.pending, entry.bytes);
                else total.active = AddSaturated(total.active, entry.bytes);
                total.groups[GroupIndex(entry.group)] = AddSaturated(
                    total.groups[GroupIndex(entry.group)], entry.bytes);
                if (entry.tuner < MaxTuners) {
                    total.tuners[entry.tuner] = AddSaturated(
                        total.tuners[entry.tuner], entry.bytes);
                }
                if (entry.state == EntryState::PoolUsed) {
                    total.pool.inUseBytes = AddSaturated(total.pool.inUseBytes, entry.bytes);
                    ++total.pool.inUseBlocks;
                }
                else if (entry.state == EntryState::PoolCached ||
                    entry.state == EntryState::PoolFreeing) {
                    total.pool.cachedBytes = AddSaturated(total.pool.cachedBytes, entry.bytes);
                    ++total.pool.cachedBlocks;
                }
            }
            return total;
        }

        [[nodiscard]] ReclaimStats ReclaimStatusLocked() noexcept
        {
            ReclaimStats status{};
            status.attempted = g_reclaimAttempted;
            status.succeeded = g_reclaimSucceeded;
            status.failed = g_reclaimFailed;
            for (const auto& entry : g_reclaimers) {
                if (entry.id == 0 || entry.removing) continue;
                ++status.registered;
                if (entry.state == UseState::Reclaimable && !entry.inFlight)
                    ++status.reclaimable;
            }
            return status;
        }

        void UpdatePeaksLocked(const Totals& total) noexcept
        {
            const auto managed = AddSaturated(total.active, total.pending);
            if (managed > g_peakManaged) g_peakManaged = managed;
            if (total.pool.inUseBytes > g_peakPoolUsed)
                g_peakPoolUsed = total.pool.inUseBytes;
            for (std::size_t i = 0; i < MaxTuners; ++i)
                if (total.tuners[i] > g_tuners[i].peakReservedBytes)
                    g_tuners[i].peakReservedBytes = total.tuners[i];
        }

        void UpdateAdaptiveLocked(std::uint32_t tuner, std::uint64_t used) noexcept
        {
            if (tuner >= MaxTuners || g_limits.perTunerMaxBytes == 0) return;
            auto& state = g_tuners[tuner];
            const auto factor = static_cast<std::uint64_t>(
                g_limits.adaptiveFactorPermille);
            // 直接used*factorせず分解してオーバーフローを防ぐ。
            std::uint64_t recommended = 0;
            const std::uint64_t integer = factor / 1000;
            const std::uint64_t fraction = factor % 1000;
            std::uint64_t first = 0;
            std::uint64_t second = 0;
            if (!MultiplyChecked(used, integer, first)) first = kMaxU64;
            // ここは128/256MiB上限の値なので普通は余裕がある。
            if (!MultiplyChecked(used, fraction, second)) second = kMaxU64;
            recommended = AddSaturated(first, second / 1000);
            if ((second % 1000 != 0) && recommended < kMaxU64)
                ++recommended;
            if (recommended < g_limits.perTunerBaseBytes)
                recommended = g_limits.perTunerBaseBytes;
            if (recommended > g_limits.perTunerMaxBytes)
                recommended = g_limits.perTunerMaxBytes;
            if (recommended > state.adaptiveBudgetBytes)
                state.adaptiveBudgetBytes = recommended;
            state.hardBudgetBytes = g_limits.perTunerMaxBytes;
        }

        [[nodiscard]] Denied CheckCapacityLocked(
            Group group, std::uint32_t tuner, std::uint64_t bytes,
            Priority priority, const Totals& total, const OsMemory& os) noexcept
        {
            if (bytes > g_limits.maxSingleAllocationBytes) return Denied::TooLarge;
            if (!HasRoom(g_limits.managedMaxBytes, total.active, total.pending, bytes))
                return Denied::ManagedBudgetExceeded;
            const auto cap = g_limits.groupMaxBytes[GroupIndex(group)];
            if (cap != 0 && !HasRoom(cap, total.groups[GroupIndex(group)], 0, bytes))
                return Denied::GroupBudgetExceeded;
            if (tuner < MaxTuners && g_limits.perTunerMaxBytes != 0 &&
                !HasRoom(g_limits.perTunerMaxBytes, total.tuners[tuner], 0, bytes))
                return Denied::TunerBudgetExceeded;
            // Private Bytesに含まれる確認済み領域は重ねて計上しない。
            if (!HasRoom(g_limits.processPrivateMaxBytes,
                os.processPrivateBytes, total.pending, bytes))
                return Denied::ProcessLimitExceeded;
            if (!HasRoom(os.availablePhysicalBytes, PhysicalReserve(g_limits, os),
                total.pending, bytes)) return Denied::PhysicalMemoryLow;
            if (!HasRoom(os.availableCommitBytes, g_limits.minFreeCommitBytes,
                total.pending, bytes)) return Denied::CommitLimitLow;
            const auto pressure = DetectPressure(g_limits, os);
            if (pressure == Pressure::Critical || pressure == Pressure::QueryFailed)
                return Denied::PriorityRestricted;
            if (pressure == Pressure::High && priority != Priority::ProtectedStream)
                return Denied::PriorityRestricted;
            if (pressure == Pressure::Warning && priority == Priority::Optional)
                return Denied::PriorityRestricted;
            return Denied::None;
        }

        [[nodiscard]] bool IsUsableId(std::uint64_t id) noexcept
        {
            return id != 0 && id != kMaxU64;
        }

    } // namespace

    Limits DefaultLimits() noexcept
    {
        Limits limits{};
#if defined(_M_IX86)
        limits.managedMaxBytes = 768 * MiB;
        limits.processPrivateMaxBytes = GiB;
        limits.minFreePhysicalBytes = 512 * MiB;
        limits.minFreeCommitBytes = GiB;
        limits.maxSingleAllocationBytes = 256 * MiB;
        limits.processWarnBytes = 768 * MiB;
        limits.processHighBytes = 896 * MiB;
        limits.groupMaxBytes = { 48 * MiB, 256 * MiB, 48 * MiB, 160 * MiB,
            96 * MiB, 64 * MiB, 64 * MiB, 16 * MiB, 16 * MiB };
        limits.perTunerBaseBytes = 64 * MiB;
        limits.perTunerMaxBytes = 128 * MiB;
        limits.maxCachedPoolBytes = 32 * MiB;
        limits.maxPoolBlockBytes = 16 * MiB;
#else
        limits.managedMaxBytes = 3 * GiB;
        limits.processPrivateMaxBytes = 4 * GiB;
        limits.minFreePhysicalBytes = GiB;
        limits.minFreeCommitBytes = 2 * GiB;
        limits.maxSingleAllocationBytes = GiB;
        limits.processWarnBytes = 3 * GiB;
        limits.processHighBytes = 3584 * MiB;
        limits.groupMaxBytes = { 192 * MiB, 1024 * MiB, 192 * MiB, 640 * MiB,
            384 * MiB, 256 * MiB, 256 * MiB, 64 * MiB, 64 * MiB };
        limits.perTunerBaseBytes = 128 * MiB;
        limits.perTunerMaxBytes = 256 * MiB;
        limits.maxCachedPoolBytes = 128 * MiB;
        limits.maxPoolBlockBytes = 32 * MiB;
#endif
        limits.adaptiveFactorPermille = DefaultSafetyFactorPermille;
        return limits;
    }

    bool Configure(const Limits& limits) noexcept
    {
        if (limits.managedMaxBytes == 0 || limits.processPrivateMaxBytes == 0 ||
            limits.maxSingleAllocationBytes == 0 ||
            limits.maxSingleAllocationBytes > limits.managedMaxBytes ||
            limits.processWarnBytes > limits.processPrivateMaxBytes ||
            limits.processHighBytes > limits.processPrivateMaxBytes ||
            (limits.processWarnBytes != 0 && limits.processHighBytes != 0 &&
                limits.processWarnBytes > limits.processHighBytes) ||
            limits.perTunerBaseBytes > limits.perTunerMaxBytes ||
            limits.maxPoolBlockBytes > limits.maxSingleAllocationBytes ||
            limits.maxCachedPoolBytes > limits.managedMaxBytes ||
            limits.adaptiveFactorPermille < 1000 ||
            limits.adaptiveFactorPermille > 8000) {
            return false;
        }
        ::AcquireSRWLockExclusive(&g_lock);
        const bool allowed = SumLocked().entries == 0 &&
            ReclaimStatusLocked().registered == 0;
        if (allowed) {
            g_limits = limits;
            g_tuners = {};
            g_peakManaged = 0;
            g_peakPoolUsed = 0;
        }
        ::ReleaseSRWLockExclusive(&g_lock);
        return allowed;
    }

    bool QueryStatus(Status& out) noexcept
    {
        out = Status{};
        const bool ok = ReadOs(out.os);
        ::AcquireSRWLockShared(&g_lock);
        const auto total = SumLocked();
        out.pendingBytes = total.pending;
        out.activeBytes = total.active;
        out.groupBytes = total.groups;
        out.tunerBytes = total.tuners;
        out.reservations = total.entries;
        out.deniedCount = g_deniedCount;
        out.peakManagedBytes = g_peakManaged;
        out.pool = total.pool;
        out.reclaim = ReclaimStatusLocked();
        out.pressure = DetectPressure(g_limits, out.os);
        ::ReleaseSRWLockShared(&g_lock);
        return ok;
    }

    Pressure GetPressure() noexcept
    {
        OsMemory os{};
        if (!ReadOs(os)) return Pressure::QueryFailed;
        ::AcquireSRWLockShared(&g_lock);
        const auto result = DetectPressure(g_limits, os);
        ::ReleaseSRWLockShared(&g_lock);
        return result;
    }

    bool GetPoolStats(PoolStats& out) noexcept
    {
        ::AcquireSRWLockShared(&g_lock);
        out = SumLocked().pool;
        ::ReleaseSRWLockShared(&g_lock);
        return true;
    }

    bool GetTunerUsage(std::uint32_t tuner, TunerUsage& out) noexcept
    {
        out = TunerUsage{};
        if (tuner >= MaxTuners) return false;
        ::AcquireSRWLockShared(&g_lock);
        out = g_tuners[tuner];
        out.reservedBytes = SumLocked().tuners[tuner];
        if (out.adaptiveBudgetBytes == 0)
            out.adaptiveBudgetBytes = g_limits.perTunerBaseBytes;
        out.hardBudgetBytes = g_limits.perTunerMaxBytes;
        ::ReleaseSRWLockShared(&g_lock);
        return true;
    }

    bool TryReserve(Group group, std::uint64_t bytes,
        Reservation& reservation, Denied* reason) noexcept
    {
        return TryReserveForTuner(group, UnknownTuner, bytes,
            reservation, Priority::Normal, reason);
    }

    bool TryReserveForTuner(Group group, std::uint32_t tuner,
        std::uint64_t bytes, Reservation& reservation,
        Priority priority, Denied* reason) noexcept
    {
        if (reason) *reason = Denied::None;
        Denied failure = ValidateRequest(group, tuner, bytes);
        if (failure == Denied::None && reservation.IsHeld())
            failure = Denied::AlreadyReserved;
        if (failure != Denied::None) {
            if (reason) *reason = failure;
            return false;
        }
        ::AcquireSRWLockExclusive(&g_lock);
        do {
            if (!IsUsableId(g_nextId)) {
                failure = Denied::ReservationTableFull;
                break;
            }
            Entry* entry = FindFreeEntryLocked();
            if (!entry) {
                failure = Denied::ReservationTableFull;
                break;
            }
            OsMemory os{};
            if (!ReadOs(os)) {
                failure = Denied::SystemQueryFailed;
                break;
            }
            failure = CheckCapacityLocked(group, tuner, bytes, priority,
                SumLocked(), os);
            if (failure != Denied::None) break;
            entry->id = g_nextId++;
            entry->bytes = bytes;
            entry->group = group;
            entry->tuner = tuner;
            entry->state = EntryState::Pending;
            reservation.id_ = entry->id;
            const auto updated = SumLocked();
            UpdatePeaksLocked(updated);
            if (tuner < MaxTuners)
                UpdateAdaptiveLocked(tuner, updated.tuners[tuner]);
        } while (false);
        if (failure != Denied::None) ++g_deniedCount;
        ::ReleaseSRWLockExclusive(&g_lock);
        if (reason) *reason = failure;
        return failure == Denied::None;
    }

    Reservation::~Reservation() noexcept { Reset(); }

    bool Reservation::Confirm() const noexcept
    {
        if (id_ == 0) return false;
        ::AcquireSRWLockExclusive(&g_lock);
        Entry* entry = FindEntryLocked(id_);
        const bool valid = entry && (entry->state == EntryState::Pending ||
            entry->state == EntryState::Active);
        if (entry && entry->state == EntryState::Pending)
            entry->state = EntryState::Active;
        ::ReleaseSRWLockExclusive(&g_lock);
        return valid;
    }

    void Reservation::Reset() noexcept
    {
        if (id_ == 0) return;
        ::AcquireSRWLockExclusive(&g_lock);
        Entry* entry = FindEntryLocked(id_);
        if (entry && (entry->state == EntryState::Pending ||
            entry->state == EntryState::Active)) *entry = Entry{};
        id_ = 0;
        ::ReleaseSRWLockExclusive(&g_lock);
    }

    bool AcquireBlock(Group group, std::uint64_t requested,
        PoolBlock& block, std::uint32_t tuner,
        Priority priority, Denied* reason) noexcept
    {
        if (reason) *reason = Denied::None;
        Denied failure = ValidateRequest(group, tuner, requested);
        if (failure == Denied::None && block.IsHeld())
            failure = Denied::AlreadyReserved;
        if (failure != Denied::None) {
            if (reason) *reason = failure;
            return false;
        }
        std::uint64_t bytes = 0;
        if (!RoundPoolBytes(requested, bytes)) {
            if (reason) *reason = Denied::PoolBlockTooLarge;
            return false;
        }

        std::uint64_t pendingId = 0;
        ::AcquireSRWLockExclusive(&g_lock);
        do {
            if (g_limits.maxPoolBlockBytes == 0 ||
                bytes > g_limits.maxPoolBlockBytes) {
                failure = Denied::PoolBlockTooLarge;
                break;
            }
            Entry* cached = nullptr;
            for (auto& entry : g_entries) {
                if (entry.state != EntryState::PoolCached ||
                    entry.group != group || entry.tuner != tuner ||
                    entry.bytes < bytes) continue;
                if (!cached || entry.bytes < cached->bytes) cached = &entry;
            }
            if (cached) {
                cached->state = EntryState::PoolUsed;
                block.leaseId_ = cached->id;
                block.data_ = cached->address;
                block.bytes_ = cached->bytes;
                ++g_poolHits;
                UpdatePeaksLocked(SumLocked());
                break;
            }
            ++g_poolMisses;
            if (!IsUsableId(g_nextId)) {
                failure = Denied::ReservationTableFull;
                break;
            }
            Entry* entry = FindFreeEntryLocked();
            if (!entry) {
                failure = Denied::ReservationTableFull;
                break;
            }
            OsMemory os{};
            if (!ReadOs(os)) {
                failure = Denied::SystemQueryFailed;
                break;
            }
            failure = CheckCapacityLocked(group, tuner, bytes, priority,
                SumLocked(), os);
            if (failure != Denied::None) break;
            entry->id = g_nextId++;
            entry->bytes = bytes;
            entry->group = group;
            entry->tuner = tuner;
            entry->state = EntryState::PoolPending;
            pendingId = entry->id;
            const auto updated = SumLocked();
            UpdatePeaksLocked(updated);
            if (tuner < MaxTuners)
                UpdateAdaptiveLocked(tuner, updated.tuners[tuner]);
        } while (false);
        if (failure != Denied::None) ++g_deniedCount;
        ::ReleaseSRWLockExclusive(&g_lock);

        if (failure != Denied::None) {
            if (reason) *reason = failure;
            return false;
        }
        if (pendingId == 0) return true; // キャッシュ再利用完了

        // Pendingの予約は維持したまま、管理ロック外で実確保。
        void* data = ::VirtualAlloc(nullptr, static_cast<SIZE_T>(bytes),
            MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        ::AcquireSRWLockExclusive(&g_lock);
        Entry* entry = FindEntryLocked(pendingId);
        if (!data || !entry || entry->state != EntryState::PoolPending) {
            if (entry && entry->state == EntryState::PoolPending) *entry = Entry{};
            ++g_poolFailures;
            ++g_deniedCount;
            failure = Denied::AllocationFailed;
        }
        else {
            entry->address = data;
            entry->state = EntryState::PoolUsed;
            block.leaseId_ = entry->id;
            block.data_ = data;
            block.bytes_ = bytes;
            UpdatePeaksLocked(SumLocked());
        }
        ::ReleaseSRWLockExclusive(&g_lock);
        if (failure != Denied::None && data)
            (void)::VirtualFree(data, 0, MEM_RELEASE);
        if (reason) *reason = failure;
        return failure == Denied::None;
    }

    PoolBlock::~PoolBlock() noexcept { Release(); }

    void PoolBlock::Release() noexcept
    {
        if (leaseId_ == 0) return;
        const std::uint64_t localId = leaseId_;
        void* releaseAddress = nullptr;
        ::AcquireSRWLockExclusive(&g_lock);
        Entry* entry = FindEntryLocked(localId);
        if (entry && entry->state == EntryState::PoolUsed &&
            entry->address == data_) {
            const Totals total = SumLocked();
            bool cache = g_limits.maxCachedPoolBytes != 0 &&
                HasRoom(g_limits.maxCachedPoolBytes,
                    total.pool.cachedBytes, 0, entry->bytes);
            if (cache) {
                OsMemory os{};
                cache = ReadOs(os) &&
                    DetectPressure(g_limits, os) == Pressure::Normal;
            }
            if (cache) {
                entry->state = EntryState::PoolCached;
                leaseId_ = 0;
                data_ = nullptr;
                bytes_ = 0;
            }
            else {
                entry->state = EntryState::PoolFreeing;
                releaseAddress = entry->address;
            }
        }
        ::ReleaseSRWLockExclusive(&g_lock);
        if (!releaseAddress) return;

        // OS解放はロック外。PoolFreeingは他スレッドの再貸出から保護される。
        const bool freed = ::VirtualFree(releaseAddress, 0, MEM_RELEASE) != 0;
        ::AcquireSRWLockExclusive(&g_lock);
        entry = FindEntryLocked(localId);
        if (entry && entry->state == EntryState::PoolFreeing) {
            if (freed) {
                *entry = Entry{};
                ++g_poolFreed;
                leaseId_ = 0;
                data_ = nullptr;
                bytes_ = 0;
            }
            else {
                // OS解放に失敗したら所有権・予算とも保留して再試行可能にする。
                entry->state = EntryState::PoolUsed;
                ++g_poolFailures;
            }
        }
        ::ReleaseSRWLockExclusive(&g_lock);
    }

    std::uint32_t TrimIdleBlocks(std::uint64_t targetCachedBytes) noexcept
    {
        std::uint32_t count = 0;
        for (;;) {
            std::uint64_t id = 0;
            void* address = nullptr;
            ::AcquireSRWLockExclusive(&g_lock);
            const Totals total = SumLocked();
            if (total.pool.cachedBytes > targetCachedBytes) {
                Entry* victim = nullptr;
                for (auto& entry : g_entries) {
                    if (entry.state != EntryState::PoolCached) continue;
                    if (!victim || entry.bytes > victim->bytes) victim = &entry;
                }
                if (victim) {
                    victim->state = EntryState::PoolFreeing;
                    id = victim->id;
                    address = victim->address;
                }
            }
            ::ReleaseSRWLockExclusive(&g_lock);
            if (!address) break;

            const bool freed = ::VirtualFree(address, 0, MEM_RELEASE) != 0;
            ::AcquireSRWLockExclusive(&g_lock);
            Entry* victim = FindEntryLocked(id);
            if (victim && victim->state == EntryState::PoolFreeing) {
                if (freed) {
                    *victim = Entry{};
                    ++g_poolFreed;
                    ++count;
                }
                else {
                    victim->state = EntryState::PoolCached;
                    ++g_poolFailures;
                }
            }
            ::ReleaseSRWLockExclusive(&g_lock);
            if (!freed) break;
        }
        return count;
    }

    bool RegisterReclaimCandidate(ReclaimRegistration& registration,
        ReclaimCallback callback, void* ownerContext,
        ReclaimClass reclaimClass) noexcept
    {
        if (!callback || registration.IsRegistered() ||
            (reclaimClass != ReclaimClass::DisposableCache &&
                reclaimClass != ReclaimClass::DerivedData)) return false;
        ::AcquireSRWLockExclusive(&g_lock);
        bool success = false;
        if (IsUsableId(g_nextReclaimId)) {
            for (auto& entry : g_reclaimers) {
                if (entry.id != 0) continue;
                entry.id = g_nextReclaimId++;
                entry.callback = callback;
                entry.context = ownerContext;
                entry.reclaimClass = reclaimClass;
                entry.state = UseState::Active;
                registration.id_ = entry.id;
                success = true;
                break;
            }
        }
        ::ReleaseSRWLockExclusive(&g_lock);
        return success;
    }

    ReclaimRegistration::~ReclaimRegistration() noexcept { Unregister(); }

    bool ReclaimRegistration::SetState(UseState state) noexcept
    {
        if (id_ == 0) return false;
        ::AcquireSRWLockExclusive(&g_lock);
        ReclaimEntry* entry = FindReclaimerLocked(id_);
        const bool accepted = entry && !entry->inFlight && !entry->removing;
        if (accepted) entry->state = state;
        ::ReleaseSRWLockExclusive(&g_lock);
        return accepted;
    }

    void ReclaimRegistration::Unregister() noexcept
    {
        if (id_ == 0) return;
        // 一度removingにするとRunMaintenanceから新たなcallbackが始まらない。
        // callbackが進行中ならロックを離して完了を待つ。
        for (;;) {
            ::AcquireSRWLockExclusive(&g_lock);
            ReclaimEntry* entry = FindReclaimerLocked(id_);
            if (!entry) {
                id_ = 0;
                ::ReleaseSRWLockExclusive(&g_lock);
                return;
            }
            entry->removing = true;
            if (!entry->inFlight) {
                *entry = ReclaimEntry{};
                id_ = 0;
                ::ReleaseSRWLockExclusive(&g_lock);
                return;
            }
            ::ReleaseSRWLockExclusive(&g_lock);
            ::Sleep(1);
        }
    }

    MaintenanceResult RunMaintenance(std::uint32_t maxCallbacks) noexcept
    {
        MaintenanceResult result{};
        bool expected = false;
        if (!g_maintenanceRunning.compare_exchange_strong(expected, true,
            std::memory_order_acq_rel)) {
            result.skippedBusy = true;
            return result;
        }
        result.pressure = GetPressure();
        if (result.pressure == Pressure::Warning ||
            result.pressure == Pressure::High ||
            result.pressure == Pressure::Critical) {
            result.poolBlocksFreed = TrimIdleBlocks(0);
            if (maxCallbacks > kMaxReclaimers) maxCallbacks =
                static_cast<std::uint32_t>(kMaxReclaimers);
            for (std::uint32_t n = 0; n < maxCallbacks; ++n) {
                std::uint64_t id = 0;
                ReclaimCallback callback = nullptr;
                void* context = nullptr;
                ::AcquireSRWLockExclusive(&g_lock);
                // 破棄可能キャッシュを優先し、再生成可能データは後から回収。
                for (const ReclaimClass reclaimClass :
                { ReclaimClass::DisposableCache, ReclaimClass::DerivedData }) {
                    for (auto& entry : g_reclaimers) {
                        if (!entry.id || entry.inFlight || entry.removing ||
                            entry.reclaimClass != reclaimClass ||
                            entry.state != UseState::Reclaimable) continue;
                        entry.inFlight = true;
                        id = entry.id;
                        callback = entry.callback;
                        context = entry.context;
                        break;
                    }
                    if (callback) break;
                }
                ::ReleaseSRWLockExclusive(&g_lock);
                if (!callback) break;

                // 所有者が指定した安全確認・実解放処理のみ呼び出す。
                // 管理ロック外なのでcallback内からReservation::Resetできる。
                const bool freed = callback(context);
                ++result.callbacksAttempted;
                if (freed) ++result.callbacksSucceeded;
                ::AcquireSRWLockExclusive(&g_lock);
                ReclaimEntry* entry = FindReclaimerLocked(id);
                if (entry && entry->inFlight) {
                    entry->state = freed ? UseState::Released : UseState::Reusable;
                    entry->inFlight = false;
                }
                ++g_reclaimAttempted;
                if (freed) ++g_reclaimSucceeded;
                else ++g_reclaimFailed;
                ::ReleaseSRWLockExclusive(&g_lock);
            }
        }
        g_maintenanceRunning.store(false, std::memory_order_release);
        return result;
    }

    void ReportQueueSample(std::uint32_t tuner,
        std::uint64_t queued, std::uint64_t capacity, std::uint32_t waitMs) noexcept
    {
        if (tuner >= MaxTuners) return;
        ::AcquireSRWLockExclusive(&g_lock);
        auto& state = g_tuners[tuner];
        state.lastQueueBytes = queued;
        state.queueCapacityBytes = capacity;
        if (queued > state.queuePeakBytes) state.queuePeakBytes = queued;
        if (waitMs > state.maxQueueWaitMs) state.maxQueueWaitMs = waitMs;
        if (capacity != 0 && queued >= capacity - capacity / 4 &&
            state.queueWarningCount != kMaxU64) ++state.queueWarningCount;
        ::ReleaseSRWLockExclusive(&g_lock);
    }

    bool TryRecommendQueueBytes(std::uint64_t bitrateBitsPerSec,
        std::uint32_t maximumWaitMs, std::uint64_t maxAllowedBytes,
        std::uint64_t& outBytes, std::uint32_t factorPermille) noexcept
    {
        outBytes = 0;
        if (!bitrateBitsPerSec || !maximumWaitMs || !maxAllowedBytes ||
            factorPermille < 1000 || factorPermille > 8000) return false;
        std::uint64_t a = bitrateBitsPerSec;
        std::uint64_t b = maximumWaitMs;
        std::uint64_t c = factorPermille;
        std::uint64_t denominator = 8'000'000ULL;
        const auto reduce = [&](std::uint64_t& n) noexcept {
            const std::uint64_t d = std::gcd(n, denominator);
            n /= d;
            denominator /= d;
            };
        reduce(a);
        reduce(b);
        reduce(c);
        std::uint64_t product = 0;
        std::uint64_t total = 0;
        if (!MultiplyChecked(a, b, product) ||
            !MultiplyChecked(product, c, total)) return false;
        std::uint64_t bytes = total / denominator;
        if (total % denominator != 0) {
            if (bytes == kMaxU64) return false;
            ++bytes;
        }
        if (!bytes || bytes > maxAllowedBytes) return false;
        outBytes = bytes;
        return true;
    }

    const wchar_t* DeniedText(Denied reason) noexcept
    {
        switch (reason) {
        case Denied::None: return L"None";
        case Denied::InvalidArgument: return L"InvalidArgument";
        case Denied::AlreadyReserved: return L"AlreadyReserved";
        case Denied::TooLarge: return L"TooLarge";
        case Denied::SystemQueryFailed: return L"SystemQueryFailed";
        case Denied::ManagedBudgetExceeded: return L"ManagedBudgetExceeded";
        case Denied::ProcessLimitExceeded: return L"ProcessLimitExceeded";
        case Denied::PhysicalMemoryLow: return L"PhysicalMemoryLow";
        case Denied::CommitLimitLow: return L"CommitLimitLow";
        case Denied::ReservationTableFull: return L"ReservationTableFull";
        case Denied::GroupBudgetExceeded: return L"GroupBudgetExceeded";
        case Denied::TunerBudgetExceeded: return L"TunerBudgetExceeded";
        case Denied::PriorityRestricted: return L"PriorityRestricted";
        case Denied::PoolBlockTooLarge: return L"PoolBlockTooLarge";
        case Denied::AllocationFailed: return L"AllocationFailed";
        default: return L"Unknown";
        }
    }

} // namespace TSCEPG::MemoryBudget

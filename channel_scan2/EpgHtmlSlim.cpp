#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "EpgHtmlSlim.hpp"
#include "EpgHtmlSlim_Common.hpp"
#include "EpgHtmlSlim_EitReader.hpp"
#include "EpgHtmlSlim_index.hpp"
#include "EpgHtmlSlim_DayData.hpp"
#include "EpgHtmlSlim_ServiceMap.hpp"
#include "EpgHtmlSlim_ReservationSwitch.hpp"
#include "EpgHtmlSlim_FeaturePages.hpp"
#include "EpgHtmlSlim_ReservationPage.hpp"
#include "EpgHtmlSlim_LogPage.hpp"
#include "EpgHtmlSlim_PageNavigation.hpp"
#include "EpgProgramHighlights.hpp"
#include "DebugManager.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <iomanip>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <tuple>
#include <limits>
#include <cctype>
#include <optional>
#include <utility>
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif
#include <new>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace EpgHtmlSlim
{
    namespace
    {
        using Path = std::filesystem::path;

        bool Publish(const Path& directory,
            std::wstring_view fileName,
            const std::string& content,
            Result& result)
        {
            const Path path = directory / std::wstring(fileName);
            if (!Common::WriteAtomically(path, content)) {
                result.errorMessage = L"ファイル書込失敗: " + path.wstring();
                return false;
            }
            result.generatedFiles.push_back(path.wstring());
            return true;
        }

        // Read only timing metadata. Never expose the entire tasks.ini to the browser.
        // tasks.ini may be UTF-16LE (Windows INI), UTF-8 BOM or 8-bit ASCII.
        std::string AsciiIniText_(const Path& path)
        {
            std::ifstream file(path, std::ios::binary | std::ios::ate);
            if (!file) return {};
            const auto end = file.tellg();
            if (end <= 0 || end > std::streamoff{ 2 * 1024 * 1024 }) return {};
            file.seekg(0);
            std::string bytes(static_cast<std::size_t>(end), '\0');
            if (!file.read(bytes.data(), static_cast<std::streamsize>(bytes.size()))) return {};
            const auto u = [&](std::size_t i) { return static_cast<unsigned char>(bytes[i]); };
            std::string text;
            if (bytes.size() >= 2 && u(0) == 0xFF && u(1) == 0xFE) {
                // Only INI field names and numeric values are needed; non-ASCII
                // UTF-16 characters are replaced with spaces, not re-encoded.
                text.reserve(bytes.size() / 2);
                for (std::size_t i = 2; i + 1 < bytes.size(); i += 2)
                    text.push_back(u(i + 1) == 0 && u(i) < 0x80 ? bytes[i] : ' ');
            }
            else if (bytes.size() >= 2 && u(0) == 0xFE && u(1) == 0xFF) {
                text.reserve(bytes.size() / 2);
                for (std::size_t i = 2; i + 1 < bytes.size(); i += 2)
                    text.push_back(u(i) == 0 && u(i + 1) < 0x80 ? bytes[i + 1] : ' ');
            }
            else {
                text = (bytes.size() >= 3 && u(0) == 0xEF && u(1) == 0xBB && u(2) == 0xBF)
                    ? bytes.substr(3) : std::move(bytes);
            }
            return text;
        }

        struct EpgTask_ {
            int kind = -1, instance = -1;
            std::map<std::string, std::string> fields;
        };

        int IniInt_(const EpgTask_& t, std::string_view field, int fallback = 0)
        {
            const auto it = t.fields.find(std::string(field));
            if (it == t.fields.end() || it->second.empty()) return fallback;
            try {
                std::size_t consumed = 0;
                const int x = std::stoi(it->second, &consumed, 10);
                return consumed == it->second.size() ? x : fallback;
            }
            catch (...) { return fallback; }
        }

        std::string FormatTaskDate_(int ymd)
        {
            const std::string s = std::to_string(ymd);
            if (s.size() != 8) return {};
            return s.substr(0, 4) + '-' + s.substr(4, 2) + '-' + s.substr(6, 2);
        }

        std::string FormatTaskClock_(int hhmm, int second = 0)
        {
            const int h = hhmm / 100, m = hhmm % 100;
            if (h < 0 || h > 23 || m < 0 || m > 59) return {};
            char buf[9]{};
            const auto digit = [](int n) { return static_cast<char>('0' + n); };
            buf[0] = digit(h / 10); buf[1] = digit(h % 10); buf[2] = ':';
            buf[3] = digit(m / 10); buf[4] = digit(m % 10);
            buf[5] = ':'; buf[6] = digit((std::clamp)(second, 0, 59) / 10);
            buf[7] = digit((std::clamp)(second, 0, 59) % 10);
            return buf;
        }

        Path FindTasksIni_(const Context& ctx)
        {
            std::vector<Path> candidates;
#ifdef _WIN32
            // Keep the Win32 maximum-length path buffer off the stack (C6262).
            constexpr DWORD kModulePathCapacity = 32768;
            std::vector<wchar_t> module(kModulePathCapacity, L'\0');
            const DWORD n = ::GetModuleFileNameW(nullptr, module.data(), kModulePathCapacity);
            if (n > 0 && n < kModulePathCapacity)
                candidates.push_back(Path(module.data()).parent_path() / L"tasks.ini");
#endif
            candidates.push_back(ctx.outputDir.parent_path() / L"tasks.ini");
            candidates.push_back(ctx.outputDir / L"tasks.ini");
            std::error_code ec;
            const auto cwd = std::filesystem::current_path(ec);
            if (!ec) candidates.push_back(cwd / L"tasks.ini");
            for (const auto& path : candidates) {
                ec.clear();
                if (std::filesystem::is_regular_file(path, ec) && !ec) return path;
            }
            return {};
        }

        bool PublishEpgTaskTimes_(const Context& ctx, const Path& directory, Result& result)
        {
            const Path iniPath = FindTasksIni_(ctx);
            const std::string ini = iniPath.empty() ? std::string{} : AsciiIniText_(iniPath);
            std::vector<EpgTask_> tasks;
            EpgTask_ current{};
            auto flush = [&]() {
                const auto it = current.fields.find("Category");
                if (current.kind >= 0 && current.instance >= 0 &&
                    it != current.fields.end() && it->second == "EPG")
                    tasks.push_back(std::move(current));
                current = {};
                };
            std::size_t begin = 0;
            while (begin < ini.size()) {
                const auto end = ini.find('\n', begin);
                std::string line = ini.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
                begin = end == std::string::npos ? ini.size() : end + 1;
                while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
                if (line.size() >= 7 && line[0] == '[' && line.back() == ']') {
                    flush();
                    const std::string section = line.substr(1, line.size() - 2);
                    int kind = -1, instance = -1;
                    if (section.rfind("Task_", 0) == 0) {
                        const auto sep = section.find('_', 5);
                        if (sep != std::string::npos) {
                            try {
                                kind = std::stoi(section.substr(5, sep - 5));
                                instance = std::stoi(section.substr(sep + 1));
                            }
                            catch (...) { kind = -1; instance = -1; }
                        }
                    }
                    current.kind = kind; current.instance = instance;
                }
                else if (current.kind >= 0) {
                    const auto equal = line.find('=');
                    if (equal != std::string::npos)
                        current.fields[line.substr(0, equal)] = line.substr(equal + 1);
                }
            }
            flush();
            std::string json = "{\"tasks\":[";
            bool first = true;
            for (const auto& task : tasks) {
                if (!first) json += ',';
                first = false;
                const int dueYmd = IniInt_(task, "DueYmd");
                const int dispatchYmd = IniInt_(task, "DispatchYmd");
                const int startYmd = dispatchYmd ? dispatchYmd : dueYmd;
                const int startHHMM = dispatchYmd ? IniInt_(task, "DispatchHHMM") : IniInt_(task, "DueHHMM");
                const int startSecond = dispatchYmd ? IniInt_(task, "DispatchSecond") : IniInt_(task, "DueSecond");
                const std::string startDate = FormatTaskDate_(startYmd);
                const std::string startTime = startDate.empty() ? "" : FormatTaskClock_(startHHMM, startSecond);
                const std::string endDate = FormatTaskDate_(IniInt_(task, "WindowEndYmd"));
                const std::string endTime = endDate.empty() ? "" : FormatTaskClock_(IniInt_(task, "WindowEndHHMM"));
                // Keys and values written here are ASCII-only and strictly validated.
                json += "{\"kind\":" + std::to_string(task.kind);
                json += ",\"instance\":" + std::to_string(task.instance);
                json += ",\"enabled\":" + std::to_string(IniInt_(task, "Enabled"));
                json += ",\"scheduleType\":" + std::to_string(IniInt_(task, "ScheduleType"));
                json += ",\"startDate\":\"" + startDate + "\"";
                json += ",\"startTime\":\"" + startTime + "\"";
                json += ",\"endDate\":\"" + endDate + "\"";
                json += ",\"endTime\":\"" + endTime + "\"";
                json += ",\"dailyTime\":\"" + FormatTaskClock_(IniInt_(task, "DailyHour") * 100 + IniInt_(task, "DailyMinute")) + "\"";
                json += ",\"hourlyMinute\":" + std::to_string(IniInt_(task, "HourlyAtMinute"));
                json += "}";
            }
            json += "]}\n";
            const bool ok = Publish(directory, L"epg_slim_epg_tasks.json", json, result);
            DebugLogFormat(L"[EPG][SLIM][TASK-META] loaded=%d count=%zu published=%d", !ini.empty() ? 1 : 0, tasks.size(), ok ? 1 : 0);
            return ok;
        }


        std::wstring BroadcastTodayKey_()
        {
            const std::time_t now = std::time(nullptr);
            std::tm local{};
#if defined(_WIN32)
            if (::localtime_s(&local, &now) != 0) return {};
#else
            if (::localtime_r(&now, &local) == nullptr) return {};
#endif
            auto today = std::chrono::sys_days{
                std::chrono::year{local.tm_year + 1900} /
                std::chrono::month{static_cast<unsigned>(local.tm_mon + 1)} /
                std::chrono::day{static_cast<unsigned>(local.tm_mday)} };
            if (local.tm_hour < 4) today -= std::chrono::days{ 1 };
            const auto ymd = std::chrono::year_month_day{ today };
            std::wostringstream out;
            out << std::setfill(L'0') << std::setw(4) << int(ymd.year())
                << std::setw(2) << unsigned(ymd.month())
                << std::setw(2) << unsigned(ymd.day());
            return out.str();
        }

        bool PublishHighlights_(const Context& ctx, const SharedData& data,
            const Path& output, Result& result)
        {
            const std::wstring todayKey = BroadcastTodayKey_();
            if (todayKey.size() != 8) {
                result.errorMessage = L"おすすめ番組の日付が取得できません";
                return false;
            }
            const auto makeDay = [](std::wstring_view key) {
                const int year = std::stoi(std::wstring(key.substr(0, 4)));
                const unsigned month = static_cast<unsigned>(std::stoul(std::wstring(key.substr(4, 2))));
                const unsigned day = static_cast<unsigned>(std::stoul(std::wstring(key.substr(6, 2))));
                const auto ymd = std::chrono::year{ year } / std::chrono::month{ month } / std::chrono::day{ day };
                return ymd.ok() ? std::chrono::sys_days{ ymd } : std::chrono::sys_days{};
                };
            const auto first = makeDay(todayKey);
            std::vector<EpgProgramHighlights::Program> programs;
            programs.reserve(data.entries.size());
            for (const auto& p : data.entries) {
                if (p.space != ctx.space || p.title.empty()) continue;
                const std::wstring key = Common::DateKey(p);
                if (key.size() != 8 || !std::all_of(key.begin(), key.end(), [](wchar_t c) {return c >= L'0' && c <= L'9'; })) continue;
                const auto date = makeDay(key);
                if (date < first || date >= first + std::chrono::days{ 8 }) continue;
                programs.push_back({ p.space,static_cast<std::uint32_t>(p.serviceId),
                    static_cast<std::uint32_t>(p.eventId),key,p.startTime,
                    p.serviceName,p.title,p.description,p.genreKey });
            }
            // The Lite shared data can contain a title and start time while
            // lacking EIT duration and a full ONID/TSID reservation identity.
            // Read the already-merged EIT file using the existing dedicated
            // reader. Do not re-capture a tuner or alter the original EPG data.
            SharedData eitBookingData;
            EitReader::ReadStats bookingStats{};
            std::wstring bookingReadError;
            const Path mergedEit = ctx.outputDir /
                (L"EpgMerged_space" + std::to_wstring(ctx.space) + L"_All_EIT.epg");
            const bool bookingEitLoaded = EitReader::Read(
                mergedEit, ctx.space, eitBookingData, bookingStats, bookingReadError);
            DebugLogFormat(
                L"[EPG][SLIM][HIGHLIGHTS-EIT-SOURCE] space=%d loaded=%d entries=%zu blocks=%zu valid=%zu missingIdentity=%zu missingDuration=%zu path=%ls error=%ls",
                ctx.space, bookingEitLoaded ? 1 : 0, eitBookingData.entries.size(),
                bookingStats.blocks, bookingStats.valid, bookingStats.missingIdentity,
                bookingStats.missingDuration, mergedEit.c_str(), bookingReadError.c_str());

            // Diagnostic: verify the Reader independently of recommendation matching.
            // Use numeric counters only; do not log individual titles or private learning data.
            std::size_t eitWithEnd = 0;
            std::size_t eitWithReserveKey = 0;
            for (const auto& epgRow : eitBookingData.entries) {
                if (!epgRow.endDate.empty() && !epgRow.endTime.empty()) ++eitWithEnd;
                if (!epgRow.reserveKey.empty()) ++eitWithReserveKey;
            }
            DebugLogFormat(
                L"[EPG][SLIM][HIGHLIGHTS-EIT-VERIFY] space=%d read=%zu endAvailable=%zu keyAvailable=%zu missingDuration=%zu",
                ctx.space, eitBookingData.entries.size(), eitWithEnd,
                eitWithReserveKey, bookingStats.missingDuration);

            // Main identity is service/event/broadcast date/start clock.
            // Do not use a title as a hard constraint: ARIB text decoding
            // may yield different strings for the same broadcast event.
            using EitLookupKey_ = std::tuple<int, unsigned, unsigned,
                std::wstring, std::wstring>;
            const auto eitKey = [](const ProgramEntry& entry) {
                return EitLookupKey_{ entry.space,
                    static_cast<unsigned>(entry.serviceId),
                    static_cast<unsigned>(entry.eventId),
                    Common::DateKey(entry), entry.startTime };
                };
            std::map<EitLookupKey_, const ProgramEntry*> sourceEntries;
            std::set<EitLookupKey_> ambiguousEitKeys;
            const auto usable = [](const ProgramEntry& entry) {
                return !entry.reserveKey.empty() &&
                    !entry.endDate.empty() && !entry.endTime.empty();
                };
            if (bookingEitLoaded) {
                for (const auto& entry : eitBookingData.entries) {
                    if (entry.space != ctx.space || !usable(entry)) continue;
                    const auto key = eitKey(entry);
                    if (!sourceEntries.try_emplace(key, &entry).second)
                        ambiguousEitKeys.insert(key);
                }
                for (const auto& key : ambiguousEitKeys) sourceEntries.erase(key);
            }
            const std::size_t mergedUsableRecords = sourceEntries.size();
            DebugLogFormat(
                L"[EPG][SLIM][HIGHLIGHTS-LOOKUP-SOURCE] space=%d available=%zu ambiguous=%zu",
                ctx.space, mergedUsableRecords, ambiguousEitKeys.size());
            // Preserve a safe fallback when the merged EIT file is unavailable.
            // Never replace a valid EIT record with incomplete Lite metadata.
            for (const auto& entry : data.entries) {
                if (entry.space != ctx.space || !usable(entry)) continue;
                sourceEntries.try_emplace(eitKey(entry), &entry);
            }
            const auto findBooking = [&](const EpgProgramHighlights::Program& value)
                -> const ProgramEntry* {
                const EitLookupKey_ key{ value.space, value.serviceId,
                    value.eventId, value.broadcastDateKey, value.startTime };
                const auto it = sourceEntries.find(key);
                return it == sourceEntries.end() ? nullptr : it->second;
                };
            // Known channel/time only. A next broadcast is never invented when
            // the transport/network identity or the clock is unavailable.
            using ChannelKey_ = std::tuple<int, unsigned, unsigned, unsigned>;
            using StartPoint_ = std::pair<std::chrono::sys_seconds, const ProgramEntry*>;
            const auto parsedIdentity = [](const ProgramEntry& e)
                -> std::optional<ChannelKey_> {
                int space = -1;
                unsigned nid = 0, tsid = 0, sid = 0, eid = 0;
                if (swscanf_s(e.reserveKey.c_str(), L"s%d_n%u_t%u_sid%u_eid%u",
                    &space, &nid, &tsid, &sid, &eid) != 5 ||
                    space != e.space || nid > 65535u || tsid > 65535u ||
                    sid != static_cast<unsigned>(e.serviceId) ||
                    eid != static_cast<unsigned>(e.eventId)) return std::nullopt;
                return ChannelKey_{ space, nid, tsid, sid };
                };
            const auto parsedStart = [](const ProgramEntry& e)
                -> std::optional<std::chrono::sys_seconds> {
                const auto& d = e.startDate;
                const auto& t = e.startTime;
                // ISO date/time emitted by EIT reader, no locale-dependent parsing.
                if (d.size() < 10 || t.size() < 5 || d[4] != L'-' ||
                    d[7] != L'-' || t[2] != L':') return std::nullopt;
                const auto digits = [](const std::wstring& s, std::size_t p,
                    std::size_t n) -> int {
                        if (p + n > s.size()) return -1;
                        int value = 0;
                        for (std::size_t j = 0; j < n; ++j) {
                            const wchar_t c = s[p + j];
                            if (c < L'0' || c > L'9') return -1;
                            value = value * 10 + static_cast<int>(c - L'0');
                        }
                        return value;
                    };
                const int y = digits(d, 0, 4), mo = digits(d, 5, 2),
                    day = digits(d, 8, 2), hh = digits(t, 0, 2),
                    mm = digits(t, 3, 2);
                if (y < 1 || mo < 1 || day < 1 || hh < 0 || hh >= 24 ||
                    mm < 0 || mm >= 60) return std::nullopt;
                const auto date = std::chrono::year{ y } /
                    std::chrono::month{ static_cast<unsigned>(mo) } /
                    std::chrono::day{ static_cast<unsigned>(day) };
                if (!date.ok()) return std::nullopt;
                return std::chrono::sys_seconds{
                    std::chrono::sys_days{date} +
                    std::chrono::hours{hh} + std::chrono::minutes{mm} };
                };
            // Reuse the same EPG entries, indexed by full broadcast identity.
            std::map<ChannelKey_, std::vector<StartPoint_>> channelStarts;
            for (const auto& e : data.entries) {
                if (e.space != ctx.space) continue;
                const auto key = parsedIdentity(e);
                const auto time = parsedStart(e);
                if (key && time) channelStarts[*key].emplace_back(*time, &e);
            }
            for (auto& [key, times] : channelStarts) {
                std::sort(times.begin(), times.end(),
                    [](const StartPoint_& a, const StartPoint_& b) {
                        return a.first < b.first;
                    });
            }
            const auto nextDurationSeconds = [&](const ProgramEntry& e) -> int {
                if (!e.endDate.empty() && !e.endTime.empty()) return 0;
                const auto key = parsedIdentity(e);
                const auto start = parsedStart(e);
                if (!key || !start) return 0;
                const auto group = channelStarts.find(*key);
                if (group == channelStarts.end()) return 0;
                const auto& times = group->second;
                const auto next = std::upper_bound(times.begin(), times.end(), *start,
                    [](std::chrono::sys_seconds t, const StartPoint_& p) {
                        return t < p.first;
                    });
                if (next == times.end()) return 0;
                // Check the time range before subtracting chrono time points.
                // The six-hour upper bound also guarantees the conversion to int.
                constexpr auto kMinInterval = std::chrono::seconds{ 60 };
                constexpr auto kMaxInterval = std::chrono::hours{ 6 };
                if (next->first < *start + kMinInterval ||
                    next->first > *start + kMaxInterval) return 0;
                const auto diff = next->first - *start;
                return static_cast<int>(diff.count());
                };
            const auto writeReservationFields = [&](std::ostringstream& out,
                const EpgProgramHighlights::Program& value) {
                    const ProgramEntry* record = findBooking(value);
                    if (!record) return;
                    const ProgramEntry& entry = *record;
                    int parsedSpace = 0;
                    unsigned networkId = 0, tsId = 0, keySid = 0, keyEid = 0;
                    if (swscanf_s(entry.reserveKey.c_str(), L"s%d_n%u_t%u_sid%u_eid%u",
                        &parsedSpace, &networkId, &tsId, &keySid, &keyEid) != 5 ||
                        parsedSpace != entry.space || keySid != value.serviceId ||
                        keyEid != value.eventId || networkId > 65535u || tsId > 65535u) {
                        networkId = 0;
                        tsId = 0;
                    }
                    out << ",\"space\":" << entry.space
                        << ",\"networkId\":" << networkId
                        << ",\"tsId\":" << tsId
                        << ",\"startMinute\":" << entry.startMinutesOfDay
                        << ",\"endMinute\":" << entry.endMinutesOfDay;
                    out << ",\"startDate\":"; Common::AppendString(out, entry.startDate);
                    out << ",\"endDate\":"; Common::AppendString(out, entry.endDate);
                    out << ",\"endTime\":"; Common::AppendString(out, entry.endTime);
                    out << ",\"reserveKey\":"; Common::AppendString(out, entry.reserveKey);
                    out << ",\"serviceKey\":\"\"";
                    out << ",\"nextDurationSec\":" << nextDurationSeconds(entry);
                    // The shared reservation switch validates the actual end time
                    // before making any API request. EIT may omit its duration.
                    out << ",\"bookingReady\":" <<
                        (parsedIdentity(entry).has_value() && parsedStart(entry).has_value() &&
                            value.serviceId != 0 ? "true" : "false");
                };
            // Read only local reservation snapshot; no personal profile or history is sent to HTML.
            const Path viewCache = ctx.outputDir.parent_path() / L"cache" / L"reservation" / L"view" / L"tasks_view_index.tsv";
            // Persist learned interests across reservation-list cache cleanup.
            // Import is idempotent and never creates/modifies reservations.
            const Path learningDirectory = ctx.outputDir.parent_path() / L"work" / L"epg_highlights";
            EpgProgramHighlights::ImportReservationSnapshot(learningDirectory, viewCache);
            const auto preferences = EpgProgramHighlights::LoadLearningProfile(learningDirectory);
            const auto findings = EpgProgramHighlights::ClassifyPersonalized(programs, preferences);
            const auto tracked = EpgProgramHighlights::BuildSeriesTracking(programs, preferences);
            // Reservation work data: serialize the ORIGINAL timetable EPG rows.
            // A recommendation Program does not carry all booking fields.
            // Never derive network/transport IDs from a service name.
            using WorkKey_ = std::tuple<int, unsigned, unsigned, std::wstring, std::wstring>;
            const auto programKey = [](const EpgProgramHighlights::Program& p) {
                return WorkKey_{ p.space, p.serviceId, p.eventId, p.startTime, p.title };
                };
            std::set<WorkKey_> needed;
            for (const auto& finding : findings) needed.insert(programKey(finding.program));
            for (const auto& item : tracked) {
                if (item.hasUpcoming) needed.insert(programKey(item.upcoming));
            }
            std::vector<const ProgramEntry*> originalRows;
            originalRows.reserve(needed.size());
            std::map<WorkKey_, std::size_t> originalRowIndex;
            std::size_t identityMissing = 0;
            std::size_t bookingNotFound = 0;
            for (const auto& finding : findings) {
                const auto key = programKey(finding.program);
                if (originalRowIndex.contains(key)) continue;
                const ProgramEntry* record = findBooking(finding.program);
                if (!record) { ++bookingNotFound; continue; }
                originalRowIndex.emplace(key, originalRows.size());
                if (record->reserveKey.empty()) ++identityMissing;
                originalRows.push_back(record);
            }
            for (const auto& item : tracked) {
                if (!item.hasUpcoming) continue;
                const auto key = programKey(item.upcoming);
                if (originalRowIndex.contains(key)) continue;
                const ProgramEntry* record = findBooking(item.upcoming);
                if (!record) { ++bookingNotFound; continue; }
                originalRowIndex.emplace(key, originalRows.size());
                if (record->reserveKey.empty()) ++identityMissing;
                originalRows.push_back(record);
            }
            DebugLogFormat(
                L"[EPG][SLIM][HIGHLIGHTS-LOOKUP-RESULT] space=%d uniqueRequested=%zu matchedUnique=%zu failedAttempts=%zu",
                ctx.space, needed.size(), originalRows.size(), bookingNotFound);
            // Separate EPG source matching from booking-field validation.
            std::size_t sourceIdentityValid = 0;
            std::size_t sourceStartValid = 0;
            std::size_t sourceEndAvailable = 0;
            std::size_t sourceNextEstimated = 0;
            for (const auto* e : originalRows) {
                if (parsedIdentity(*e)) ++sourceIdentityValid;
                if (parsedStart(*e)) ++sourceStartValid;
                if (!e->endDate.empty() && !e->endTime.empty()) ++sourceEndAvailable;
                else if (nextDurationSeconds(*e) > 0) ++sourceNextEstimated;
            }
            DebugLogFormat(L"[EPG][SLIM][HIGHLIGHTS-BOOKING-FIELDS] space=%d workRows=%zu identityValid=%zu startValid=%zu endPresent=%zu nextEstimate=%zu",
                ctx.space, originalRows.size(), sourceIdentityValid, sourceStartValid,
                sourceEndAvailable, sourceNextEstimated);
            const auto writeBookingIndex = [&](std::ostringstream& dst,
                const EpgProgramHighlights::Program& v) {
                    const auto it = originalRowIndex.find(programKey(v));
                    dst << ",\"bookingIndex\":";
                    if (it == originalRowIndex.end()) dst << -1;
                    else dst << it->second;
                };
            std::ostringstream json;
            json << "{\"space\":" << ctx.space << ",\"items\":[";
            bool firstRow = true;
            for (const auto& item : findings) {
                if (!firstRow) json << ',';
                firstRow = false;
                const auto& v = item.program;
                json << "{\"kind\":\"";
                switch (item.kind) {
                case EpgProgramHighlights::Kind::NewProgram: json << "new"; break;
                case EpgProgramHighlights::Kind::Finale: json << "final"; break;
                default: json << "recommended"; break;
                }
                json << "\",\"score\":" << item.score << ",\"sid\":" << v.serviceId
                    << ",\"eid\":" << v.eventId << ",\"date\":";
                Common::AppendString(json, v.broadcastDateKey);
                json << ",\"startTime\":"; Common::AppendString(json, v.startTime);
                json << ",\"service\":"; Common::AppendString(json, v.service);
                json << ",\"title\":"; Common::AppendString(json, v.title);
                json << ",\"genre\":"; Common::AppendString(json, v.genre);
                json << ",\"description\":"; Common::AppendString(json, v.description);
                writeReservationFields(json, v);
                writeBookingIndex(json, v);
                json << ",\"reason\":"; Common::AppendString(json, item.reason);
                json << ",\"explicit\":" << (item.explicitMarker ? "true" : "false") << '}';
            }
            json << "],\"series\":[";
            bool firstSeries = true;
            for (const auto& row : tracked) {
                if (!firstSeries) json << ',';
                firstSeries = false;
                json << "{\"name\":"; Common::AppendString(json, row.seriesKey);
                json << ",\"samples\":" << row.historySamples;
                json << ",\"hasUpcoming\":" << (row.hasUpcoming ? "true" : "false");
                json << ",\"relatedSeason\":" << (row.relatedSeason ? "true" : "false");
                json << ",\"excluded\":" << (row.excludedEpisode ? "true" : "false");
                if (row.hasUpcoming) {
                    const auto& v = row.upcoming;
                    json << ",\"date\":"; Common::AppendString(json, v.broadcastDateKey);
                    json << ",\"startTime\":"; Common::AppendString(json, v.startTime);
                    json << ",\"title\":"; Common::AppendString(json, v.title);
                    json << ",\"service\":"; Common::AppendString(json, v.service);
                    json << ",\"sid\":" << v.serviceId;
                    json << ",\"eid\":" << v.eventId;
                    writeReservationFields(json, v);
                    writeBookingIndex(json, v);
                }
                json << '}';
            }
            json << "]}\n";
            // Same format as the working timetable. No private learning history in this JSON.
            const std::string workJson = Common::JsonForDay(originalRows);
            if (!Publish(output, L"highlights_booking_work.json", workJson, result)) return false;
            DebugLogFormat(L"[EPG][SLIM][HIGHLIGHTS-BOOKING] space=%d selected=%zu matched=%zu missing=%zu noReserveKey=%zu",
                ctx.space, needed.size(), originalRows.size(),
                bookingNotFound, identityMissing);
            return Publish(output, L"highlights.json", json.str(), result);
        }

        std::string BuildHighlightsHtml_()
        {
            std::string html;
            html += "<!doctype html><html lang=\"ja\"><head><meta charset=\"utf-8\">";
            html += "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">";
            html += "<title>&#12362;&#12377;&#12377;&#12417;&#12539;&#26032;&#30058;&#32068;&#12539;&#26368;&#32066;&#22238; | EPG Slim</title>";
            html += "<link rel=\"stylesheet\" href=\"epg_slim_extra.css\">";
            html += "<style>main{max-width:1100px;margin:auto;padding:16px}#highlightsButtons{display:flex;gap:8px;flex-wrap:wrap;margin:12px 0}";
            html += "#highlightsButtons button[aria-pressed=true]{background:#315c8a;border-color:#8bc6ff}";
            html += ".highlight-card{padding:13px;margin:10px 0;border:1px solid #475a73;border-radius:9px;background:#1c2b3e}";
            html += ".highlight-card h3{margin:0 0 5px;font-size:16px}.highlight-card p{white-space:pre-wrap;line-height:1.5;margin:8px 0}";
            html += ".highlight-meta{font-size:12px;color:#c1d3e7}.highlight-hint{font-size:12px;color:#b6c7dd}";
            html += ".highlight-card .slim-reserve-actions{display:flex;margin-top:10px;gap:7px;position:static}";
            html += ".highlight-card details{margin:8px 0}.highlight-card details summary{cursor:pointer;color:#d8e8fa}.highlight-card details p{max-height:350px;overflow:auto}";
            html += "select{max-width:100%;padding:9px;background:#24334a;color:white;border:1px solid #5b7490;border-radius:7px}";
            html += "</style><script defer src=\"epg_slim_reservation_switch.js\"></script>";
            html += "<script defer src=\"epg_slim_highlights.js\"></script></head><body>";
            html += "<main><header><h1>&#12362;&#12377;&#12377;&#12417;&#12539;&#26032;&#30058;&#32068;&#12539;&#26368;&#32066;&#22238;</h1></header>";
            html += "<p class=\"highlight-hint\">&#12362;&#12377;&#12377;&#12417;&#12399;&#20104;&#32004;&#23653;&#27508;&#12398;&#12472;&#12515;&#12531;&#12523;&#12539;&#20986;&#28436;&#32773;&#20670;&#21521;&#12434;&#21442;&#32771;&#12395;&#12375;&#12414;&#12377;&#12290;&#26032;&#30058;&#32068;&#12392;&#26368;&#32066;&#22238;&#12399;&#25991;&#35328;&#12363;&#12425;&#12398;&#25512;&#23450;&#12391;&#12289;&#25918;&#36865;&#20107;&#23455;&#12434;&#20445;&#35388;&#12375;&#12414;&#12379;&#12435;&#12290;</p>";
            html += "<label for=\"highlightSpace\">&#25918;&#36865;&#27874; </label><select id=\"highlightSpace\">";
            html += "<option value=\"0\">&#22320;&#19978;&#27874;</option><option value=\"1\">BS</option><option value=\"2\">CS</option><option value=\"3\">&#12381;&#12398;&#20182;</option></select>";
            html += "<div id=\"highlightsButtons\">";
            html += "<button type=\"button\" data-kind=\"recommended\" aria-pressed=\"true\">&#12362;&#12377;&#12377;&#12417;</button>";
            html += "<button type=\"button\" data-kind=\"new\" aria-pressed=\"false\">&#26032;&#30058;&#32068;</button>";
            html += "<button type=\"button\" data-kind=\"final\" aria-pressed=\"false\">&#26368;&#32066;&#22238;</button>";
            html += "<button type=\"button\" data-kind=\"series\" aria-pressed=\"false\">&#12471;&#12522;&#12540;&#12474;&#36861;&#36321;</button>";
            // EPG analysis never registers reservations automatically.
            // Booking is only initiated by an explicit user click on the shared switch.
            html += "</div>";
            html += "<p class=\"highlight-hint\">&#20505;&#35036;&#26908;&#20986;&#12384;&#12369;&#12391;&#12399;&#20104;&#32004;&#12375;&#12414;&#12379;&#12435;&#12290;&#37682;&#30011;&#20104;&#32004;&#12399;&#21508;&#30058;&#32068;&#12398;&#12473;&#12452;&#12483;&#12481;&#12363;&#12425;&#25163;&#21205;&#12391;&#25805;&#20316;&#12375;&#12390;&#12367;&#12384;&#12373;&#12356;&#12290;</p>";
            html += "<p id=\"highlightStatus\" role=\"status\"></p><section id=\"highlightItems\"></section></main></body></html>";
            PageNavigation::Apply(html, "&#12362;&#12377;&#12377;&#12417;&#12539;&#26032;&#30058;&#32068;&#12539;&#26368;&#32066;&#22238;");
            return html;
        }

        std::string BuildHighlightsJs_()
        {
            std::string out;
            out += "(()=>{'use strict';\n";
            out += "const $=id=>document.getElementById(id),space=$('highlightSpace'),status=$('highlightStatus'),host=$('highlightItems');\n";
            out += "let kind='recommended',all=[],series=[],sequence=0;\n";
            // Timetable has its own per-row end resolver. Highlights carries
            // a verified next-event interval in the generated JSON instead.
            out += "window.SlimBookingEndCandidate=function(row){const n=Number(row&&row.nextDurationSec);return Number.isInteger(n)&&n>=60&&n<=21600?{durationSec:n,source:'next'}:null;};\n";
            // The day-data writer is the authority for booking fields. Prefer the
            // exact EPG record embedded into highlights.json; otherwise resolve
            // the corresponding original timetable row from booking work JSON.
            out += "let bookingSource=new Map(),bookingByEvent=new Map(),bookingRaw=[];\n";
            out += "function eventKey(r){return [Number(r.space??space.value),Number(r.sid),Number(r.eid),String(r.startTime||''),String(r.title||'')].join('\\u001f');}\n";
            out += "function workKey(r){return eventKey(r)+'\\u001f'+String(r.startDate||'');}\n";
            out += "// Source-of-truth: the same work rows used for the timetable.\n";
            out += "function bookingIssue(w){\n";
            out += " if(!w||typeof w!=='object')return 'work-row-missing';\n";
            out += " const sid=Number(w.sid),eid=Number(w.eid);\n";
            out += " if(!Number.isInteger(sid)||sid<=0||sid>65535)return 'sid-invalid';\n";
            out += " if(!Number.isInteger(eid)||eid<0||eid>65535)return 'eid-invalid';\n";
            out += " if(!/^\\d{4}-\\d{2}-\\d{2}$/.test(String(w.startDate||'')))return 'startDate-invalid';\n";
            out += " if(!/^\\d{2}:\\d{2}(?::\\d{2})?$/.test(String(w.startTime||'')))return 'startTime-invalid';\n";
            out += " const key=String(w.reserveKey||'');\n";
            out += " if(!key)return 'reserveKey-missing';\n";
            out += " const m=/^s(\\d+)_n(\\d+)_t(\\d+)_sid(\\d+)_eid(\\d+)(?:_|$)/.exec(key);\n";
            out += " if(!m)return 'reserveKey-format';\n";
            out += " if(Number(m[4])!==sid||Number(m[5])!==eid||Number(m[1])!==Number(w.space??space.value))return 'reserveKey-identity';\n";
            out += " if(Number(m[2])<1||Number(m[2])>65535||Number(m[3])<1||Number(m[3])>65535)return 'network-or-tsid-invalid';\n";
            out += " return 'ok';\n";
            out += "}\n";
            out += "function validBookingRow(w){return bookingIssue(w)==='ok';}\n";
            out += "function resolveBooking(r){\n";
            out += " if(!r)return {row:null,why:'highlight-row-missing'};\n";
            out += " const index=Number(r.bookingIndex);\n";
            out += " const fromIndex=Number.isInteger(index)&&index>=0&&index<bookingRaw.length?bookingRaw[index]:null;\n";
            out += " const match=w=>w&&Number(w.sid)===Number(r.sid)&&Number(w.eid)===Number(r.eid)&&String(w.startTime||'')===String(r.startTime||'')&&String(w.startDate||'')===String(r.startDate||'');\n";
            out += " const candidates=[];\n";
            out += " if(fromIndex){if(match(fromIndex))candidates.push(fromIndex);}\n";
            out += " candidates.push(r);\n";
            out += " const full=bookingSource.get(workKey(r));if(full)candidates.push(full);\n";
            out += " const byEvent=bookingByEvent.get(eventKey(r));if(byEvent)candidates.push(byEvent);\n";
            out += " for(const w of candidates){if(validBookingRow(w))return {row:{...w,nextDurationSec:Number(r.nextDurationSec)||Number(w.nextDurationSec)||0},why:'ok'};}\n";
            out += " const row=match(fromIndex)?fromIndex:(full||byEvent||r);\n";
            out += " const why=bookingIssue(row);\n";
            out += " return {row:null,why:fromIndex&&!match(fromIndex)?'bookingIndex-mismatch':why==='ok'?'work-lookup-mismatch':why};\n";
            out += "}\n";
            out += "function bookingRow(r){return resolveBooking(r).row;}\n";
            out += "const bookingErrors=new Set();\n";
            out += "function addBooking(card,r){\n";
            out += " const checked=resolveBooking(r);\n";
            out += " if(!checked.row){\n";
            out += "   const detail=String(checked.why);\n";
            out += "   card.append(el('div','\\u4e88\\u7d04\\u60c5\\u5831\\u4e0d\\u8db3 ('+detail+')','highlight-hint'));\n";
            out += "   if(!bookingErrors.has(detail)){bookingErrors.add(detail);console.warn('[EPG][SLIM][HIGHLIGHTS-BOOKING]',detail,{bookingIndex:r&&r.bookingIndex,highlight:r,work:bookingRaw[Number(r&&r.bookingIndex)]});}\n";
            out += "   return;\n";
            out += " }\n";
            out += " const sw=window.SlimReservationSwitch;\n";
            out += " if(!sw||typeof sw.attach!=='function'){\n";
            out += "    card.append(el('div','ReservationSwitch unavailable','highlight-hint'));\n";
            out += "    if(!bookingErrors.has('ReservationSwitch-unavailable')){bookingErrors.add('ReservationSwitch-unavailable');console.warn('[EPG][SLIM][HIGHLIGHTS-BOOKING] switch script not loaded');}\n";
            out += "    return;\n";
            out += " }\n";
            out += " const end=typeof sw.actualEnd==='function'?sw.actualEnd(checked.row):null;\n";
            out += " if(!end||!Number.isFinite(end.start)||!Number.isFinite(end.end)||end.end<=end.start){\n";
            out += "    card.append(el('div','\\u7d42\\u4e86\\u6642\\u523b\\u672a\\u78ba\\u5b9a (end-time-unavailable)','highlight-hint'));\n";
            out += "    if(!bookingErrors.has('end-time-unavailable')){bookingErrors.add('end-time-unavailable');console.warn('[EPG][SLIM][HIGHLIGHTS-BOOKING] end-time-unavailable',checked.row);}\n";
            out += "    return;\n";
            out += " }\n";
            out += " sw.attach(card,checked.row);\n";
            out += "}\n";
            out += "const el=(tag,text,cls='')=>{const n=document.createElement(tag);n.textContent=String(text==null?'':text);if(cls)n.className=cls;return n;};\n";
            out += "function show(){host.replaceChildren();document.querySelectorAll('[data-kind]').forEach(b=>b.setAttribute('aria-pressed',String(b.dataset.kind===kind)));\n";
            out += "if(kind==='series'){status.textContent=series.length+'\\u4ef6';for(const r of series){const c=el('article','','highlight-card');c.append(el('h3',r.name||''));\n";
            out += "c.append(el('div',String(r.samples||0)+'\\u4ef6\\u306e\\u4e88\\u7d04\\u5c65\\u6b74\\u304b\\u3089\\u691c\\u51fa','highlight-meta'));\n";
            out += "if(r.hasUpcoming){c.append(el('div',r.excluded?'\\u7121\\u52b9\\u5316\\u6e08\\u307f\\u306e\\u653e\\u9001\\u56de':(r.relatedSeason?'\\u95a2\\u9023\\u30b7\\u30fc\\u30ba\\u30f3\\u5019\\u88dc':'\\u6b21\\u56de\\u653e\\u9001\\u5019\\u88dc'),'highlight-meta'));\n";
            out += "c.append(el('p',r.title||''));c.append(el('div',`${r.startDate||r.date||''} ${r.startTime||''} / ${r.service||''}`,'highlight-meta'));}\n";
            out += "else c.append(el('p','\\u73fe\\u5728\\u306eEPG\\u306b\\u8a72\\u5f53\\u653e\\u9001\\u306a\\u3057'));if(r.hasUpcoming)addBooking(c,r);host.append(c);}\n";
            out += "if(!series.length)host.append(el('p','\\u8ffd\\u8de1\\u5bfe\\u8c61\\u306a\\u3057\\uff08\\u540c\\u4e00\\u30b7\\u30ea\\u30fc\\u30ba\\u306e\\u4e88\\u7d04\\u5c65\\u6b742\\u4ef6\\u4ee5\\u4e0a\\u304c\\u5fc5\\u8981\\uff09'));return;}\n";
            out += "const rows=all.filter(x=>x.kind===kind);status.textContent=rows.length+'\\u4ef6';\n";
            out += "for(const r of rows){const card=el('article','','highlight-card');card.append(el('h3',r.title||''));\n";
            out += "card.append(el('div',`${r.startDate||r.date||''} ${r.startTime||''} / ${r.service||''} / SID ${r.sid||0}`,'highlight-meta'));\n";
            out += "if(r.description){const d=el('details');const summary=el('summary','\\u756a\\u7d44\\u6982\\u8981\\u3092\\u8868\\u793a');d.append(summary,el('p',r.description));card.append(d);}";
            out += "if(r.reason)card.append(el('div','\\u5224\\u5b9a\\u6839\\u62e0: '+r.reason,'highlight-hint'));";
            out += "const booking=bookingRow(r);if(booking){const sw=window.SlimReservationSwitch;const t=sw&&typeof sw.actualEnd==='function'?sw.actualEnd(booking):null;";
            out += "if(t&&Number.isFinite(t.end)){const d=new Date(t.end),clock=String(d.getHours()).padStart(2,'0')+':'+String(d.getMinutes()).padStart(2,'0');";
            out += "card.append(el('div','\\u7d42\\u4e86 '+clock+(t.estimated?' (\\u63a8\\u5b9a)':''),'highlight-meta'));}}\n";
            out += "addBooking(card,r);host.append(card);}\n";
            out += "if(!rows.length)host.append(el('p','\\u8a72\\u5f53\\u756a\\u7d44\\u306f\\u3042\\u308a\\u307e\\u305b\\u3093'));}\n";
            out += "async function load(){const token=++sequence;host.replaceChildren();status.textContent='Loading...';const s=Number(space.value);\n";
            out += "const dataUrl=s===0?'highlights.json':'space'+s+'/highlights.json';\n";
            out += "try{const workUrl=s===0?'highlights_booking_work.json':'space'+s+'/highlights_booking_work.json';";
            out += "const [r,w]=await Promise.all([fetch(dataUrl,{cache:'no-store'}),fetch(workUrl,{cache:'no-store'})]);";
            out += "if(!r.ok)throw Error('Highlights HTTP '+r.status);if(!w.ok)throw Error('Booking work HTTP '+w.status);";
            out += "const [j,raw]=await Promise.all([r.json(),w.json()]);if(token!==sequence)return;";
            out += "bookingSource=new Map();bookingByEvent=new Map();bookingRaw=Array.isArray(raw)?raw:[];if(Array.isArray(raw)){for(const row of raw){const k=workKey(row),e=eventKey(row);";
            out += "if(!bookingSource.has(k))bookingSource.set(k,row);else bookingSource.set(k,null);";
            out += "if(!bookingByEvent.has(e))bookingByEvent.set(e,row);else bookingByEvent.set(e,null);}}";
            out += "bookingErrors.clear();";
            out += "const accepted=bookingRaw.filter(w=>bookingIssue(w)==='ok');";
            out += "const endKnown=accepted.filter(w=>w.endDate&&w.endTime).length;";
            out += "console.info('[EPG][SLIM][HIGHLIGHTS-BOOKING-VERIFY]',{space:s,workRows:bookingRaw.length,identityValid:accepted.length,endKnown,highlights:Array.isArray(j.items)?j.items.length:0});";
            out += "all=Array.isArray(j.items)?j.items:[];series=Array.isArray(j.series)?j.series:[];show();}\n";
            out += "catch(e){if(token!==sequence)return;all=[];series=[];bookingSource=new Map();bookingByEvent=new Map();bookingRaw=[];status.textContent='\\u672a\\u53d7\\u4fe1\\u30fb\\u672a\\u751f\\u6210 ('+String(e.message||e)+')';}}\n";
            out += "space.addEventListener('change',load);document.querySelectorAll('[data-kind]').forEach(b=>b.addEventListener('click',()=>{kind=b.dataset.kind;show();}));\n";
            out += "const q=new URLSearchParams(location.search).get('space');if(['0','1','2','3'].includes(q))space.value=q;load();\n";
            out += "})();\n";
            return out;
        }

        bool GenerateOutput(const Context& ctx,
            const SharedData& data,
            Result& result)
        {
            const Path directory = (ctx.outputDir / L"slim").lexically_normal();
            std::error_code ec;
            std::filesystem::create_directories(directory, ec);
            if (ec) {
                result.errorMessage = L"出力先ディレクトリ作成失敗: " + directory.wstring();
                return false;
            }

            // Broadcast-day selection and JSON publishing belong to DayData.
            // Its input is an owned copy, not the live tuner/EPG data.
            // Keep space 0 JSON in its original location for compatibility.
            // Other spaces keep their own independent JSON and old/ archive.
            const Path dayDirectory = ctx.space == 0
                ? directory : directory / (L"space" + std::to_wstring(ctx.space));
            ec.clear();
            std::filesystem::create_directories(dayDirectory, ec);
            if (ec) {
                result.errorMessage = L"space別データフォルダを作成できません: " + dayDirectory.wstring();
                return false;
            }
            if (!DayData::Generate(ctx, data, dayDirectory, result)) return false;
            if (!PublishHighlights_(ctx, data, dayDirectory, result)) return false;
            // A lightweight list of services used by search and rule editor.
            // A missing channel file must not prevent EPG generation.
            const Path channelFile = dayDirectory / L"channels.json";
            if (ServiceMap::WriteChannelChoices(ctx, channelFile))
                result.generatedFiles.push_back(channelFile.wstring());


            // index は子ユニット。Generate() は親の入口として残す。
            if (!Publish(directory, L"epg_slim.css", Index::BuildCss(), result)) return false;
            if (!Publish(directory, L"epg_slim_reservation_switch.js", ReservationSwitch::ReservationSwitchJs(), result)) return false;
            // Common JS must not embed the last generated space's SID list.
            // Per-page SID data is defined in the page before deferred JS runs.
            const std::string timetableJs = Index::BuildJs();
            if (!Publish(directory, L"epg_slim.js", timetableJs, result)) return false;
            // Slim-only feature pages. Keep index.html, DayData and subchannel logic unchanged.
            if (!Publish(directory, L"epg_slim_extra.css", FeaturePages::ExtraCss(), result)) return false;
            if (!Publish(directory, L"search.html", FeaturePages::SearchHtml(), result)) return false;
            if (!Publish(directory, L"highlights.html", BuildHighlightsHtml_(), result)) return false;
            if (!Publish(directory, L"epg_slim_highlights.js", BuildHighlightsJs_(), result)) return false;
            if (!Publish(directory, L"epg_slim_search.js", FeaturePages::SearchJs(), result)) return false;
            if (!Publish(directory, L"auto_reserve.html", FeaturePages::AutoReserveHtml(), result)) return false;
            if (!Publish(directory, L"epg_slim_auto_reserve.js", FeaturePages::AutoReserveJs(), result)) return false;
            if (!Publish(directory, L"reservation.html", ReservationPage::ReservationHtml(), result)) return false;
            if (!Publish(directory, L"epg_slim_reservations.js", ReservationPage::ReservationsJs(), result)) return false;
            if (!PublishEpgTaskTimes_(ctx, directory, result)) return false;
            if (!Publish(directory, L"log.html", LogPage::BuildHtml(), result)) return false;
            if (!Publish(directory, L"epg_slim_log.js", LogPage::BuildJs(), result)) return false;
            // Fixed main entry: always space 0, regardless of the space just updated.
            // Independent pages for 0..3 reuse one HTML builder and shared assets.
            const Path indexPath = (ctx.outputDir / L"index.html").lexically_normal();
            for (int pageSpace = 0; pageSpace <= 3; ++pageSpace) {
                Context pageContext = ctx;
                pageContext.space = pageSpace;
                const std::string page = Index::BuildHtml(ctx.title, pageSpace);
                if (page.find("TSCEPG_SLIM_INDEX_V1") == std::string::npos ||
                    page.find("slim/epg_slim.js") == std::string::npos) {
                    result.errorMessage = L"Slim HTML生成内容が不正です";
                    return false;
                }
                const auto sids = ServiceMap::SubchannelSids(pageContext);
                std::string inlineData = "<script>window.EPG_SLIM_SUB_SIDS=[";
                for (std::size_t i = 0; i < sids.size(); ++i) {
                    if (i) inlineData += ',';
                    inlineData += std::to_string(sids[i]);
                }
                inlineData += "];</script>";
                std::string html = page;
                const std::size_t bodyEnd = html.rfind("</body>");
                if (bodyEnd == std::string::npos) {
                    result.errorMessage = L"Slim HTMLのbody終了タグがありません";
                    return false;
                }
                html.insert(bodyEnd, inlineData);
                const std::wstring name = L"epg_space" + std::to_wstring(pageSpace) + L".html";
                if (!Publish(ctx.outputDir, name, html, result)) return false;
                if (pageSpace == 0) {
                    // Preserve the existing fixed entry path.
                    if (!Publish(ctx.outputDir, L"index.html", html, result)) return false;
                }
            }
            // Verify the fixed entry is really a space-0 Slim page.
            std::ifstream verify(indexPath, std::ios::binary);
            if (!verify) {
                result.errorMessage = L"Slim indexを再読込できません: " + indexPath.wstring();
                return false;
            }
            const std::string written((std::istreambuf_iterator<char>(verify)),
                std::istreambuf_iterator<char>());
            if (written.find("TSCEPG_SLIM_INDEX_V1") == std::string::npos ||
                written.find("window.EPG_SLIM_SPACE=0") == std::string::npos ||
                written.find("window.EPG_SLIM_SUB_SIDS=[") == std::string::npos) {
                result.errorMessage = L"Slim indexの検証に失敗しました: " + indexPath.wstring();
                return false;
            }
            DebugLogFormat(L"[EPG][SLIM][INDEX] regenerated=1 verified=1 bytes=%zu path=%ls",
                written.size(), indexPath.c_str());
            result.indexPath = indexPath.wstring();
            return true;
        }
    }

    bool Generate(const Context& ctx, Result* outResult)
    {
        Result result{};
        const auto start = std::chrono::steady_clock::now();
        const std::size_t entryCount = ctx.sharedData ? ctx.sharedData->entries.size() : 0;
        const std::wstring outputDir = ctx.outputDir.wstring();

        DebugLogFormat(
            L"[EPG][DIAG][SLIM][GENERATE-BEGIN] space=%d entries=%zu futureDays=%d pastKeepDays=%d outputDir=%ls",
            ctx.space, entryCount, ctx.futureDays, ctx.pastKeepDays, outputDir.c_str());

        const auto finish = [&](bool ok) {
            result.success = ok;
            const auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
                std::chrono::steady_clock::now() - start).count();
            DebugLogFormat(
                L"[EPG][DIAG][SLIM][GENERATE-END] ok=%d elapsedMs=%lld entries=%zu files=%zu index=%ls reason=%ls",
                ok ? 1 : 0, static_cast<long long>(elapsed), entryCount,
                result.generatedFiles.size(), result.indexPath.c_str(),
                result.errorMessage.c_str());
            if (outResult) *outResult = result;
            return ok;
            };

        try {
            if (ctx.outputDir.empty()) {
                result.errorMessage = L"outputDir が空です";
                return finish(false);
            }
            if (!ctx.sharedData) {
                result.errorMessage = L"sharedData が指定されていません";
                return finish(false);
            }

            // Lite と同じ入口で、受信側の寿命から完全に切り離して処理する。
            SharedData detachedData = *ctx.sharedData;

            // 共有データのコピー完了後にだけ呼ぶ。HTML生成中には再実行しない。
            if (ctx.releaseInputResources) {
                bool released = false;
                try {
                    released = ctx.releaseInputResources();
                }
                catch (...) {
                    result.errorMessage = L"入力資源の解放コールバックで例外が発生しました";
                    return finish(false);
                }
                if (!released) {
                    result.errorMessage = L"入力資源の解放コールバックが失敗しました";
                    return finish(false);
                }
                DebugLog(L"[EPG][DIAG][SLIM][INPUT-RESOURCES-RELEASED]");
            }

            // Restore service names on the detached display copy before writing day JSON.
            // The channel-list resolver never changes the original EPG data.
            const auto serviceResult = ServiceMap::Resolve(ctx, detachedData);
            DebugLogFormat(
                L"[EPG][SLIM][SERVICE-CHECK] loaded=%d rows=%zu matched=%zu corrected=%zu missing=%zu",
                serviceResult.fileLoaded ? 1 : 0,
                serviceResult.loadedServices,
                serviceResult.matchedEntries,
                serviceResult.correctedNames,
                serviceResult.missingEntries);

            // 下位ユニットにはコピー済みデータしか渡さない。
            if (!GenerateOutput(ctx, detachedData, result)) return finish(false);
            return finish(true);
        }
        catch (const std::bad_alloc&) {
            result.errorMessage = L"Slim生成中にメモリ確保に失敗しました";
        }
        catch (const std::exception&) {
            result.errorMessage = L"Slim生成中に標準例外が発生しました";
        }
        catch (...) {
            result.errorMessage = L"Slim生成中に不明な例外が発生しました";
        }
        return finish(false);
    }
}

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "EpgHtmlSlim_EitReader.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <fstream>
#include <limits>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif

namespace EpgHtmlSlim::EitReader {
    namespace {

        std::string_view Trim(std::string_view s) noexcept {
            while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r' || s.front() == '\n')) s.remove_prefix(1);
            while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r' || s.back() == '\n')) s.remove_suffix(1);
            return s;
        }

        bool Starts(std::string_view s, std::string_view p) noexcept { return s.starts_with(p); }

        int Hex(char c) noexcept {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'a' && c <= 'f') return c - 'a' + 10;
            if (c >= 'A' && c <= 'F') return c - 'A' + 10;
            return -1;
        }

        bool FindUnsigned(std::string_view s, std::string_view key, unsigned& out) noexcept {
            std::size_t from = 0;
            while (from < s.size()) {
                const auto pos = s.find(key, from);
                if (pos == std::string_view::npos) return false;
                from = pos + 1;
                const auto isName = [](char c) noexcept {
                    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (c >= '0' && c <= '9') || c == '_';
                    };
                if ((pos != 0 && isName(s[pos - 1])) ||
                    (pos + key.size() < s.size() && isName(s[pos + key.size()]))) continue;
                std::size_t i = pos + key.size();
                while (i < s.size() && (s[i] == ':' || s[i] == '=' || s[i] == ' ' || s[i] == '\t')) ++i;
                bool hex = i + 1 < s.size() && s[i] == '0' && (s[i + 1] == 'x' || s[i + 1] == 'X');
                if (hex) i += 2;
                const unsigned base = hex ? 16u : 10u;
                unsigned value = 0;
                bool any = false;
                for (; i < s.size(); ++i) {
                    const int d = hex ? Hex(s[i]) : ((s[i] >= '0' && s[i] <= '9') ? s[i] - '0' : -1);
                    if (d < 0 || static_cast<unsigned>(d) >= base) break;
                    if (value > ((std::numeric_limits<unsigned>::max)() - static_cast<unsigned>(d)) / base) break;
                    value = value * base + static_cast<unsigned>(d);
                    any = true;
                }
                if (any) { out = value; return true; }
            }
            return false;
        }

        bool FindAny(std::string_view s, std::initializer_list<std::string_view> keys, unsigned& out) noexcept {
            for (const auto k : keys) if (FindUnsigned(s, k, out)) return true;
            return false;
        }

        bool RawStart40(std::string_view s, std::uint64_t& out) noexcept {
            const auto pos = s.find("0x");
            if (pos == std::string_view::npos) return false;
            std::uint64_t raw = 0;
            std::size_t digits = 0;
            for (std::size_t i = pos + 2; i < s.size(); ++i) {
                const int digit = Hex(s[i]);
                if (digit < 0) break;
                if (++digits > 10) return false;
                raw = (raw << 4u) | static_cast<unsigned>(digit);
            }
            if (digits != 10 || raw == 0 || raw == 0xffffffffffULL) return false;
            out = raw;
            return true;
        }

        int Bcd(std::uint8_t v) noexcept {
            const int a = (v >> 4) & 0x0f;
            const int b = v & 0x0f;
            return (a <= 9 && b <= 9) ? a * 10 + b : -1;
        }

        bool DateTime(std::uint64_t raw, std::chrono::sys_seconds& start) noexcept {
            const int mjd = static_cast<int>((raw >> 24) & 0xffffULL);
            const int hour = Bcd(static_cast<std::uint8_t>((raw >> 16) & 0xffULL));
            const int minute = Bcd(static_cast<std::uint8_t>((raw >> 8) & 0xffULL));
            const int second = Bcd(static_cast<std::uint8_t>(raw & 0xffULL));
            if (mjd < 40000 || hour < 0 || hour > 23 || minute < 0 || minute > 59 || second < 0 || second > 59) return false;
            const auto epoch = std::chrono::sys_days{ std::chrono::year{1858} / 11 / 17 };
            start = epoch + std::chrono::days{ mjd } + std::chrono::hours{ hour } +
                std::chrono::minutes{ minute } + std::chrono::seconds{ second };
            return true;
        }

        bool ParseDuration(std::string_view line, unsigned& duration) noexcept {
            // The label contains colons (HH:MM:SS), so line.find(':')
            // incorrectly points inside the label instead of its value.
            constexpr std::string_view prefix = "Duration(HH:MM:SS):";
            if (!Starts(line, prefix)) return false;
            auto data = Trim(line.substr(prefix.size()));
            unsigned p[3]{};
            for (int n = 0; n < 3; ++n) {
                bool found = false;
                while (!data.empty() && data.front() >= '0' && data.front() <= '9') {
                    const unsigned digit = static_cast<unsigned>(data.front() - '0');
                    if (p[n] > (999u - digit) / 10u) return false;
                    p[n] = p[n] * 10u + digit;
                    data.remove_prefix(1);
                    found = true;
                }
                if (!found || (n < 2 && (data.empty() || data.front() != ':'))) return false;
                if (n < 2) data.remove_prefix(1);
            }
            if (p[0] > 48 || p[1] > 59 || p[2] > 59) return false;
            duration = p[0] * 3600u + p[1] * 60u + p[2];
            return duration != 0;
        }

        bool Utf8ToWide(std::string_view s, std::wstring& out) {
            out.clear();
            if (s.empty()) return true;
#ifdef _WIN32
            if (s.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)())) return false;
            const int len = static_cast<int>(s.size());
            const int needed = ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), len, nullptr, 0);
            if (needed <= 0) return false;
            out.resize(static_cast<std::size_t>(needed));
            return ::MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), len, out.data(), needed) == needed;
#else
            for (std::size_t i = 0; i < s.size();) {
                const unsigned char a = static_cast<unsigned char>(s[i]);
                std::uint32_t cp = 0;
                std::size_t len = 0;
                if (a < 0x80) { cp = a; len = 1; }
                else if ((a & 0xe0u) == 0xc0u) { cp = a & 0x1fu; len = 2; }
                else if ((a & 0xf0u) == 0xe0u) { cp = a & 0x0fu; len = 3; }
                else if ((a & 0xf8u) == 0xf0u) { cp = a & 0x07u; len = 4; }
                else return false;
                if (i + len > s.size()) return false;
                for (std::size_t j = 1; j < len; ++j) {
                    const unsigned char b = static_cast<unsigned char>(s[i + j]);
                    if ((b & 0xc0u) != 0x80u) return false;
                    cp = (cp << 6u) | (b & 0x3fu);
                }
                if ((len == 2 && cp < 0x80u) || (len == 3 && cp < 0x800u) ||
                    (len == 4 && cp < 0x10000u) || cp > 0x10ffffu ||
                    (cp >= 0xd800u && cp <= 0xdfffu)) return false;
                out.push_back(static_cast<wchar_t>(cp));
                i += len;
            }
            return true;
#endif
        }

        std::wstring DateString(std::chrono::sys_days d) {
            const std::chrono::year_month_day v{ d };
            wchar_t text[16]{};
#ifdef _WIN32
            swprintf_s(text, L"%04d-%02u-%02u", int(v.year()), unsigned(v.month()), unsigned(v.day()));
#else
            swprintf(text, 16, L"%04d-%02u-%02u", int(v.year()), unsigned(v.month()), unsigned(v.day()));
#endif
            return text;
        }

        std::wstring DayKey(std::chrono::sys_days d) {
            const auto v = std::chrono::year_month_day{ d };
            wchar_t text[16]{};
#ifdef _WIN32
            swprintf_s(text, L"%04d%02u%02u", int(v.year()), unsigned(v.month()), unsigned(v.day()));
#else
            swprintf(text, 16, L"%04d%02u%02u", int(v.year()), unsigned(v.month()), unsigned(v.day()));
#endif
            return text;
        }

        std::wstring TimeString(int seconds) {
            wchar_t text[16]{};
#ifdef _WIN32
            swprintf_s(text, L"%02d:%02d:%02d", seconds / 3600, (seconds / 60) % 60, seconds % 60);
#else
            swprintf(text, 16, L"%02d:%02d:%02d", seconds / 3600, (seconds / 60) % 60, seconds % 60);
#endif
            return text;
        }

        std::wstring Genre(std::string_view line) {
            unsigned primary = 0;
            if (!FindUnsigned(line, "primary", primary)) return L"other";
            static constexpr const wchar_t* names[16] = {
                L"news", L"sports", L"info", L"drama", L"music", L"variety", L"movie", L"anime",
                L"documentary", L"stage", L"hobby", L"other", L"other", L"other", L"other", L"other"
            };
            return names[primary & 15u];
        }

        struct Event {
            unsigned nid = 0, tsid = 0, sid = 0, eid = 0;
            unsigned duration = 0;
            std::uint64_t raw = 0;
            std::wstring title, description, genre = L"other";
            bool active = false;
            bool headerValid = false;
        };

        struct Key {
            unsigned nid, tsid, sid, eid;
            std::chrono::sys_seconds start;
            bool operator==(const Key&) const = default;
        };

        struct KeyHash {
            std::size_t operator()(const Key& k) const noexcept {
                std::size_t x = k.nid;
                x = x * 16777619u + k.tsid;
                x = x * 16777619u + k.sid;
                x = x * 16777619u + k.eid;
                return x ^ std::hash<std::int64_t>{}(k.start.time_since_epoch().count());
            }
        };

        std::wstring StatsString(const ReadStats& s) {
            return L" blocks=" + std::to_wstring(s.blocks) +
                L" valid=" + std::to_wstring(s.valid) +
                L" noTitle=" + std::to_wstring(s.missingTitle) +
                L" noIdentity=" + std::to_wstring(s.missingIdentity) +
                L" badStart=" + std::to_wstring(s.invalidStart) +
                L" badUtf8=" + std::to_wstring(s.invalidText) +
                L" noDuration=" + std::to_wstring(s.missingDuration) +
                L" lines=" + std::to_wstring(s.lines);
        }

    } // namespace

    bool Read(const std::filesystem::path& path,
        int space,
        SharedData& result,
        ReadStats& stats,
        std::wstring& error) {
        stats = {};
        error.clear();
        if (path.empty()) { error = L"統合EPGのパスが未指定です"; return false; }

        std::ifstream input(path, std::ios::binary);
        if (!input) { error = L"統合EPGを開けません: " + path.wstring(); return false; }

        // 解析が成功するまで呼び出し元のデータを破棄しない。
        SharedData parsed;
        std::unordered_map<Key, std::size_t, KeyHash> known;
        known.max_load_factor(0.70f);
        Event event;

        auto flush = [&]() {
            if (!event.active) return;
            ++stats.blocks;
            if (!event.headerValid || event.sid == 0 || event.sid > 65535u ||
                event.eid == 0 || event.eid > 65535u || event.nid == 0 ||
                event.nid > 65535u || event.tsid == 0 || event.tsid > 65535u) {
                ++stats.missingIdentity; ++stats.invalid; event = {}; return;
            }
            std::chrono::sys_seconds begin{};
            if (!DateTime(event.raw, begin)) {
                ++stats.invalidStart; ++stats.invalid; event = {}; return;
            }
            if (event.title.empty()) {
                ++stats.missingTitle; ++stats.invalid; event = {}; return;
            }
            if (event.duration == 0) ++stats.missingDuration;

            const auto day = std::chrono::floor<std::chrono::days>(begin);
            const int startSecond = static_cast<int>((begin - day).count());
            const auto finish = begin + std::chrono::seconds{ event.duration };
            const auto finishDay = std::chrono::floor<std::chrono::days>(finish);
            const int finishSecond = static_cast<int>((finish - finishDay).count());

            ProgramEntry row{};
            row.space = space;
            row.serviceId = static_cast<std::uint16_t>(event.sid);
            row.eventId = static_cast<std::uint16_t>(event.eid);
            row.title = std::move(event.title);
            row.description = std::move(event.description);
            row.genreKey = std::move(event.genre);
            row.startDate = DateString(day);
            row.startTime = TimeString(startSecond);
            row.startMinutesOfDay = startSecond / 60;
            // Unknown EIT duration must not turn into an apparent zero-length programme.
            // The browser can display a separate estimate from the next event.
            if (event.duration > 0) {
                row.endDate = DateString(finishDay);
                row.endTime = TimeString(finishSecond);
                row.endMinutesOfDay = finishSecond / 60;
            }
            else {
                row.endDate.clear();
                row.endTime.clear();
                row.endMinutesOfDay = -1;
            }
            const auto broadcastDay = (startSecond < 4 * 3600) ? day - std::chrono::days{ 1 } : day;
            row.broadcastDateKey = DayKey(broadcastDay);
            row.broadcastDate = DateString(broadcastDay);
            row.startText = row.startTime.substr(0, 5);
            row.endText = row.endTime.size() >= 5 ? row.endTime.substr(0, 5) : L"";
            row.reserveKey = L"s" + std::to_wstring(space) + L"_n" + std::to_wstring(event.nid) +
                L"_t" + std::to_wstring(event.tsid) + L"_sid" + std::to_wstring(event.sid) +
                L"_eid" + std::to_wstring(event.eid) + L"_" + row.startDate + L"_" + row.startTime;

            Key key{ event.nid, event.tsid, event.sid, event.eid, begin };
            auto [it, inserted] = known.try_emplace(key, parsed.entries.size());
            if (inserted) parsed.entries.push_back(std::move(row));
            else { parsed.entries[it->second] = std::move(row); ++stats.replaced; }
            ++stats.valid;
            event = {};
            };

        std::string line;
        bool first = true;
        while (std::getline(input, line)) {
            ++stats.lines;
            auto text = Trim(line);
            if (first) {
                first = false;
                if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xefu &&
                    static_cast<unsigned char>(text[1]) == 0xbbu &&
                    static_cast<unsigned char>(text[2]) == 0xbfu) text.remove_prefix(3);
                if (text.size() >= 2 && ((static_cast<unsigned char>(text[0]) == 0xffu &&
                    static_cast<unsigned char>(text[1]) == 0xfeu) ||
                    (static_cast<unsigned char>(text[0]) == 0xfeu &&
                        static_cast<unsigned char>(text[1]) == 0xffu))) {
                    error = L"統合EPGがUTF-16です。UTF-8形式が必要です: " + path.wstring();
                    return false;
                }
            }
            if (Starts(text, "TableID:")) {
                flush();
                event = {};
                event.active = true;
                event.headerValid =
                    FindAny(text, { "ServiceID", "ServiceId", "SID" }, event.sid) &&
                    FindAny(text, { "EventID", "EventId", "EID" }, event.eid) &&
                    FindAny(text, { "TSID", "TransportStreamID" }, event.tsid) &&
                    FindAny(text, { "ONID", "OriginalNetworkID" }, event.nid);
                continue;
            }
            if (!event.active) continue;
            if (Starts(text, "StartTime(raw MJD+BCD40bit):")) {
                if (!RawStart40(text, event.raw)) event.raw = 0;
            }
            else if (Starts(text, "Duration(HH:MM:SS):")) {
                if (!ParseDuration(text, event.duration)) event.duration = 0;
            }
            else if (Starts(text, "[短形式タイトル]")) {
                auto val = Trim(text.substr(std::string_view("[短形式タイトル]").size()));
                if (!Utf8ToWide(val, event.title)) {
                    ++stats.invalidText;
                    event.title.clear();
                }
            }
            else if (Starts(text, "[短形式概要]")) {
                auto val = Trim(text.substr(std::string_view("[短形式概要]").size()));
                if (!Utf8ToWide(val, event.description)) {
                    ++stats.invalidText;
                    event.description.clear();
                }
            }
            else if (Starts(text, "[ジャンル]")) {
                event.genre = Genre(text);
            }
            else if (Starts(text, "(") && event.description.size() < 4096) {
                const auto sep = text.find(':');
                if (sep != std::string_view::npos) {
                    std::wstring more;
                    if (Utf8ToWide(Trim(text.substr(sep + 1)), more) && !more.empty()) {
                        if (!event.description.empty()) event.description += L" / ";
                        event.description += more;
                    }
                }
            }
        }
        if (input.bad()) { error = L"統合EPG読込中のI/Oエラー: " + path.wstring(); return false; }
        flush();
        if (parsed.entries.empty()) {
            error = L"統合EPGの有効番組が0件です: " + path.wstring() + StatsString(stats);
            return false;
        }
        result.entries.swap(parsed.entries);
        return true;
    }
} // namespace EpgHtmlSlim::EitReader

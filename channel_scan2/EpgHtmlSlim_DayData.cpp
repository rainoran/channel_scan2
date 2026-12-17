#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "EpgHtmlSlim_DayData.hpp"
#include "EpgHtmlSlim_Common.hpp"
#include "DebugManager.h"

#include <algorithm>
#include <chrono>
#include <cctype>
#include <cstddef>
#include <cstdio>
#include <iterator>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace EpgHtmlSlim::DayData {
    namespace {
        using Day = std::chrono::sys_days;

        bool ValidDateKey(std::wstring_view s) noexcept {
            if (s.size() != 8) return false;
            for (const auto c : s) if (c < L'0' || c > L'9') return false;
            const int y = (s[0] - L'0') * 1000 + (s[1] - L'0') * 100 + (s[2] - L'0') * 10 + s[3] - L'0';
            const unsigned m = static_cast<unsigned>((s[4] - L'0') * 10 + s[5] - L'0');
            const unsigned d = static_cast<unsigned>((s[6] - L'0') * 10 + s[7] - L'0');
            const std::chrono::year_month_day ymd{ std::chrono::year{y},std::chrono::month{m},std::chrono::day{d} };
            return ymd.ok();
        }
        Day FromDayKey(std::wstring_view s) noexcept {
            const int y = (s[0] - L'0') * 1000 + (s[1] - L'0') * 100 + (s[2] - L'0') * 10 + s[3] - L'0';
            const unsigned m = static_cast<unsigned>((s[4] - L'0') * 10 + s[5] - L'0');
            const unsigned d = static_cast<unsigned>((s[6] - L'0') * 10 + s[7] - L'0');
            return Day{ std::chrono::year{y} / std::chrono::month{m} / std::chrono::day{d} };
        }
        bool GetLocal(std::tm& out) noexcept {
            const std::time_t now = std::time(nullptr);
#if defined(_WIN32)
            return ::localtime_s(&out, &now) == 0;
#else
            return ::localtime_r(&now, &out) != nullptr;
#endif
        }
        Day BroadcastToday(const std::tm& now) noexcept {
            auto d = Day{ std::chrono::year{now.tm_year + 1900} /
                std::chrono::month{static_cast<unsigned>(now.tm_mon + 1)} /
                std::chrono::day{static_cast<unsigned>(now.tm_mday)} };
            return now.tm_hour < 4 ? d - std::chrono::days{ 1 } : d;
        }
        int BroadcastMinute(int m) noexcept {
            if (m < 0) return 99999;
            m %= 1440;
            return m < 240 ? m + 1440 : m;
        }
        // EpgHtmlSlim_Common::JsonForDay is the only current writer. These are
        // flat JSON objects. Preserve existing daily rows without applying time status;
        // do not decode/re-encode ARIB-derived Unicode strings.
        struct Row {
            std::string json;
            std::string id;
            int minute = 99999;
            unsigned sid = 0;
            unsigned eid = 0;
        };
        void SkipSpace(std::string_view s, std::size_t& i) noexcept {
            while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) ++i;
        }
        bool Quoted(std::string_view s, std::size_t& i, std::string& out) {
            if (i >= s.size() || s[i] != '"') return false;
            ++i; out.clear();
            while (i < s.size()) {
                const char c = s[i++];
                if (c == '"') return true;
                if (c == '\\') {
                    if (i == s.size()) return false;
                    const char e = s[i++];
                    // Date/ID fields are ASCII; retain escapes for other values.
                    if (e == '"' || e == '\\' || e == '/') out.push_back(e);
                    else { out.push_back('\\'); out.push_back(e); }
                }
                else out.push_back(c);
            }
            return false;
        }
        bool Field(std::string_view object, std::string_view target, std::string& value) {
            std::size_t i = 0; SkipSpace(object, i);
            if (i == object.size() || object[i++] != '{') return false;
            while (i < object.size()) {
                SkipSpace(object, i);
                if (i < object.size() && object[i] == '}') return false;
                std::string key;
                if (!Quoted(object, i, key)) return false;
                SkipSpace(object, i);
                if (i == object.size() || object[i++] != ':') return false;
                SkipSpace(object, i);
                std::string v;
                if (i < object.size() && object[i] == '"') {
                    if (!Quoted(object, i, v)) return false;
                }
                else {
                    const auto begin = i;
                    while (i < object.size() && object[i] != ',' && object[i] != '}' &&
                        object[i] != '\r' && object[i] != '\n') ++i;
                    v = std::string(object.substr(begin, i - begin));
                    while (!v.empty() && v.back() == ' ') v.pop_back();
                }
                if (key == target) { value = std::move(v); return true; }
                SkipSpace(object, i);
                if (i < object.size() && object[i] == ',') { ++i; continue; }
                return false;
            }
            return false;
        }
        // Scan JSON objects with escape/string handling, not a regex or a naive
        // '}' search (descriptions can contain braces and escaped quotations).
        bool ParseArray(std::string_view s, std::vector<std::string>& objects) {
            // Accept a UTF-8 BOM from an older Slim writer, without invoking the
            // active Windows ANSI/OEM code page.
            if (s.size() >= 3 && static_cast<unsigned char>(s[0]) == 0xEFu &&
                static_cast<unsigned char>(s[1]) == 0xBBu &&
                static_cast<unsigned char>(s[2]) == 0xBFu) s.remove_prefix(3);
            std::size_t i = 0; SkipSpace(s, i);
            if (i == s.size() || s[i++] != '[') return false;
            SkipSpace(s, i);
            if (i < s.size() && s[i] == ']') { ++i; SkipSpace(s, i); return i == s.size(); }
            while (i < s.size()) {
                SkipSpace(s, i);
                if (i == s.size() || s[i] != '{') return false;
                const auto begin = i;
                bool inString = false, escaped = false;
                unsigned depth = 0;
                for (; i < s.size(); ++i) {
                    const char c = s[i];
                    if (inString) {
                        if (escaped) escaped = false;
                        else if (c == '\\') escaped = true;
                        else if (c == '"') inString = false;
                    }
                    else if (c == '"') inString = true;
                    else if (c == '{') ++depth;
                    else if (c == '}') { if (depth == 0) return false; --depth; if (depth == 0) { ++i; break; } }
                }
                if (depth != 0 || inString || i > s.size()) return false;
                objects.emplace_back(s.substr(begin, i - begin));
                SkipSpace(s, i);
                if (i == s.size()) return false;
                if (s[i] == ']') { ++i; SkipSpace(s, i); return i == s.size(); }
                if (s[i++] != ',') return false;
            }
            return false;
        }
        bool Unsigned(std::string_view s, unsigned& out) noexcept {
            if (s.empty() || s.size() > 10) return false;
            unsigned v = 0;
            for (char c : s) {
                if (c < '0' || c>'9') return false;
                const unsigned n = static_cast<unsigned>(c - '0');
                if (v > (65535u - n) / 10u) return false;
                v = v * 10u + n;
            }
            out = v; return true;
        }
        bool ValidDate(std::string_view d) noexcept {
            if (d.size() != 10 || d[4] != '-' || d[7] != '-') return false;
            std::wstring key;
            for (char c : d) if (c != '-') key.push_back(static_cast<wchar_t>(c));
            return ValidDateKey(key);
        }
        bool ValidClock(std::string_view t) noexcept {
            if (t.size() < 5 || t[2] != ':') return false;
            for (std::size_t i : {0u, 1u, 3u, 4u}) if (t[i] < '0' || t[i]>'9') return false;
            const int h = (t[0] - '0') * 10 + t[1] - '0';
            const int m = (t[3] - '0') * 10 + t[4] - '0';
            return h < 24 && m < 60;
        }
        std::string RowId(unsigned sid, unsigned eid, std::string_view date, std::string_view clock) {
            return std::to_string(sid) + ":" + std::to_string(eid) + ":" +
                std::string(date) + ":" + std::string(clock.substr(0, 5));
        }
        bool DecodeRow(std::string raw, Row& row) {
            std::string sidS, eidS, startDate, startTime;
            if (!Field(raw, "sid", sidS) || !Field(raw, "eid", eidS) ||
                !Field(raw, "startDate", startDate) || !Field(raw, "startTime", startTime)) return false;
            if (!Unsigned(sidS, row.sid) || !Unsigned(eidS, row.eid) ||
                !ValidDate(startDate) || !ValidClock(startTime)) return false;
            row.id = RowId(row.sid, row.eid, startDate, startTime);
            const int h = (startTime[0] - '0') * 10 + startTime[1] - '0';
            const int m = (startTime[3] - '0') * 10 + startTime[4] - '0';
            row.minute = BroadcastMinute(h * 60 + m);
            row.json = std::move(raw);
            return true;
        }
        std::string EncodeArray(const std::vector<Row>& rows) {
            std::string out = "[\n";
            for (std::size_t i = 0; i < rows.size(); ++i) {
                if (i) out += ",\n";
                out += rows[i].json;
            }
            out += "\n]\n";
            return out;
        }
        bool Publish(const std::filesystem::path& dir, const std::wstring& filename,
            const std::string& body, Result& r) {
            const auto path = dir / filename;
            if (!Common::WriteAtomically(path, body)) {
                r.errorMessage = L"Slim番組データ書込失敗: " + path.wstring();
                return false;
            }
            r.generatedFiles.push_back(path.wstring());
            return true;
        }
        // The file belongs to one generation only. Do not use stale files from
        // other dates or other channels as the source of current-day history.
        // Update only the "service" field of a retained JSON row. All other EPG
        // fields, dates, and original event payload are preserved byte-for-byte.
        bool ReplaceServiceName(Row& row, const std::map<unsigned, std::string>& serviceNames) {
            const auto found = serviceNames.find(row.sid);
            if (found == serviceNames.end()) return false;
            std::size_t i = 0;
            SkipSpace(row.json, i);
            if (i >= row.json.size() || row.json[i++] != '{') return false;
            while (i < row.json.size()) {
                SkipSpace(row.json, i);
                if (i >= row.json.size() || row.json[i] == '}') return false;
                std::string key;
                if (!Quoted(row.json, i, key)) return false;
                SkipSpace(row.json, i);
                if (i >= row.json.size() || row.json[i++] != ':') return false;
                SkipSpace(row.json, i);
                const std::size_t valueBegin = i;
                if (i < row.json.size() && row.json[i] == '"') {
                    std::string ignored;
                    if (!Quoted(row.json, i, ignored)) return false;
                }
                else {
                    while (i < row.json.size() && row.json[i] != ',' && row.json[i] != '}' &&
                        row.json[i] != '\n' && row.json[i] != '\r') ++i;
                }
                if (key == "service") {
                    const std::string replacement = "\"" + Common::EscapeJson(found->second) + "\"";
                    if (row.json.compare(valueBegin, i - valueBegin, replacement) == 0) return false;
                    row.json.replace(valueBegin, i - valueBegin, replacement);
                    return true;
                }
                SkipSpace(row.json, i);
                if (i >= row.json.size() || row.json[i] != ',') return false;
                ++i;
            }
            return false;
        }
        std::size_t AddMissingFromPrevious(const std::filesystem::path& file,
            const std::wstring& day,
            std::vector<Row>& rows, std::unordered_set<std::string>& ids,
            const std::map<unsigned, std::string>& serviceNames,
            std::size_t& correctedNames) {
            std::error_code ec;
            const auto size = std::filesystem::file_size(file, ec);
            if (ec || size > 32ULL * 1024ULL * 1024ULL) return 0;
            std::ifstream in(file, std::ios::binary);
            if (!in) return 0;
            std::string contents((std::istreambuf_iterator<char>(in)), {});
            if (!in.good() && !in.eof()) return 0;
            std::vector<std::string> objects;
            if (!ParseArray(contents, objects)) {
                DebugLogFormat(L"[EPG][SLIM][HISTORY][WARN] invalid previous JSON path=%ls", file.wstring().c_str());
                return 0;
            }
            std::size_t kept = 0;
            for (auto& object : objects) {
                Row row{};
                if (!DecodeRow(std::move(object), row)) continue;
                // Verify the broadcast date independently of the file name.
                std::string startDate;
                if (!Field(row.json, "startDate", startDate)) continue;
                std::wstring key;
                for (char c : startDate) if (c != '-') key.push_back(static_cast<wchar_t>(c));
                if (row.minute >= 1440) {
                    if (!ValidDateKey(key)) continue;
                    const Day previous = FromDayKey(key) - std::chrono::days{ 1 };
                    const auto ymd = std::chrono::year_month_day{ previous };
                    wchar_t b[16]{};
                    std::swprintf(b, 16, L"%04d%02u%02u", int(ymd.year()), unsigned(ymd.month()), unsigned(ymd.day()));
                    key = b;
                }
                if (key != day) continue;
                if (ids.insert(row.id).second) {
                    if (ReplaceServiceName(row, serviceNames)) ++correctedNames;
                    rows.push_back(std::move(row));
                    ++kept;
                }
            }
            return kept;
        }
    }


    // A broadcast day, not an individual program end, is the archival unit.
    // Never remove a source day until its archive and new manifest are published.
    bool Generate(const Context& context, const SharedData& detachedData,
        const std::filesystem::path& slimDirectory, Result& result) {
        std::tm now{};
        if (!GetLocal(now)) {
            result.errorMessage = L"Slim: ローカル時刻を取得できません";
            return false;
        }
        const Day today = BroadcastToday(now);
        auto dayKey = [](Day d) -> std::wstring {
            const auto ymd = std::chrono::year_month_day{ d };
            wchar_t buf[16]{};
            std::swprintf(buf, 16, L"%04d%02u%02u", int(ymd.year()),
                unsigned(ymd.month()), unsigned(ymd.day()));
            return buf;
            };
        const std::wstring todayKey = dayKey(today);
        const auto oldDirectory = slimDirectory / L"old";
        std::error_code ec;
        std::filesystem::create_directories(oldDirectory, ec);
        if (ec) {
            result.errorMessage = L"Slim: old フォルダ作成失敗";
            return false;
        }
        struct PendingOld { std::wstring key; std::filesystem::path source; };
        std::vector<PendingOld> moved;
        std::map<std::wstring, std::filesystem::path> oldFiles;

        // Preserve previously generated per-day JSON before rebuilding the present.
        // Do not scan other spaces or non-day assets.
        auto scan = [&](const std::filesystem::path& dir, bool archiveRoot) -> bool {
            std::error_code scanEc;
            std::filesystem::directory_iterator it(dir, scanEc), end;
            if (scanEc) return false;
            for (; it != end; it.increment(scanEc)) {
                if (scanEc) return false;
                if (!it->is_regular_file(scanEc)) { if (scanEc) return false; continue; }
                const std::wstring filename = it->path().filename().wstring();
                if (filename.size() != 22 || filename.substr(0, 9) != L"programs_" ||
                    filename.substr(17) != L".json") continue;
                const std::wstring key = filename.substr(9, 8);
                if (!ValidDateKey(key) || FromDayKey(key) >= today) continue;
                if (archiveRoot) {
                    const auto target = oldDirectory / filename;
                    std::error_code existsEc;
                    if (!std::filesystem::exists(target, existsEc)) {
                        const auto bytesSize = std::filesystem::file_size(it->path(), existsEc);
                        if (existsEc || bytesSize > 32ull * 1024ull * 1024ull) return false;
                        std::ifstream in(it->path(), std::ios::binary);
                        if (!in) return false;
                        std::string bytes((std::istreambuf_iterator<char>(in)), {});
                        std::vector<std::string> objects;
                        if (!ParseArray(bytes, objects)) {
                            DebugLogFormat(L"[EPG][SLIM][OLD][WARN] invalid day file=%ls", it->path().wstring().c_str());
                            return false;
                        }
                        if (!Common::WriteAtomically(target, bytes)) return false;
                        result.generatedFiles.push_back(target.wstring());
                    }
                    else if (existsEc) return false;
                    moved.push_back({ key, it->path() });
                    oldFiles[key] = target;
                }
                else {
                    oldFiles[key] = it->path();
                }
            }
            return !scanEc;
            };
        if (!scan(oldDirectory, false) || !scan(slimDirectory, true)) {
            result.errorMessage = L"Slim: 過去放送日の隔離に失敗しました（元ファイルは保持）";
            return false;
        }

        std::map<std::wstring, std::vector<const ProgramEntry*>> byDay;
        for (const auto& p : detachedData.entries) {
            if (p.space != context.space || p.title.empty()) continue;
            const std::wstring key = Common::DateKey(p);
            if (!ValidDateKey(key)) continue;
            const auto offset = (FromDayKey(key) - today).count();
            // Fixed daily window: broadcast today plus seven following days.
            // Neither program start nor program end time can shift a day to old.
            if (offset < 0 || offset >= 8) continue;
            byDay[key].push_back(&p);
        }
        // Always publish exactly eight live broadcast-day slots. A day without
        // fresh EIT is retained from its previous valid JSON, or published as [].
        // This also prevents manifest date selections from silently disappearing.
        for (int i = 0; i < 8; ++i)
            byDay.try_emplace(dayKey(today + std::chrono::days{ i }));
        // Names are resolved by ServiceMap before DayData::Generate. Use those
        // authoritative names to refresh old "SID ..." labels in retained rows.
        // Never guess or borrow a name from another space. Ambiguous SID -> skip.
        std::map<unsigned, std::string> serviceNames;
        std::set<unsigned> ambiguousNames;
        for (const auto& p : detachedData.entries) {
            if (p.space != context.space || p.serviceId == 0 || p.serviceName.empty()) continue;
            if (p.serviceName.starts_with(L"SID ") || p.serviceName.starts_with(L"Service ")) continue;
            const unsigned sid = static_cast<unsigned>(p.serviceId);
            const auto utf8Name = Common::Utf8(p.serviceName);
            const auto [it, inserted] = serviceNames.try_emplace(sid, utf8Name);
            if (!inserted && it->second != utf8Name) ambiguousNames.insert(sid);
        }
        for (const auto sid : ambiguousNames) serviceNames.erase(sid);
        const auto existingToday = slimDirectory / (L"programs_" + todayKey + L".json");

        struct PublishedDay {
            std::wstring key;
            std::wstring url;
            std::size_t count;
            std::size_t sidCount;
            bool archived;

            PublishedDay() noexcept
                : count(0), sidCount(0), archived(false) {
            }

            PublishedDay(std::wstring dayKey, std::wstring dayUrl,
                std::size_t programCount, std::size_t serviceCount,
                bool isArchived)
                : key(std::move(dayKey)),
                url(std::move(dayUrl)),
                count(programCount),
                sidCount(serviceCount),
                archived(isArchived) {
            }
        };
        std::map<std::wstring, PublishedDay> published;
        auto countExisting = [&](const std::filesystem::path& file, std::size_t& count, std::size_t& sidCount) {
            count = sidCount = 0;
            std::error_code sizeEc;
            const auto n = std::filesystem::file_size(file, sizeEc);
            if (sizeEc || n > 32ull * 1024ull * 1024ull) return false;
            std::ifstream in(file, std::ios::binary);
            if (!in) return false;
            std::string contents((std::istreambuf_iterator<char>(in)), {});
            std::vector<std::string> objects;
            if (!ParseArray(contents, objects)) return false;
            count = objects.size();
            std::set<unsigned> sids;
            for (const auto& obj : objects) {
                std::string raw; unsigned sid = 0;
                if (Field(obj, "sid", raw) && Unsigned(raw, sid)) sids.insert(sid);
            }
            sidCount = sids.size();
            return true;
            };
        for (const auto& [key, file] : oldFiles) {
            const auto age = (today - FromDayKey(key)).count();
            if (age <= 0 || (context.pastKeepDays > 0 && age > context.pastKeepDays)) continue;
            std::size_t count = 0, sidCount = 0;
            if (!countExisting(file, count, sidCount)) {
                result.errorMessage = L"Slim: old 日付ファイルが不正です: " + file.wstring();
                return false;
            }
            published[key] = { key, L"old/programs_" + key + L".json", count, sidCount, true };
        }

        for (auto& [day, entries] : byDay) {
            std::stable_sort(entries.begin(), entries.end(), [](const ProgramEntry* a, const ProgramEntry* b) {
                const int ma = BroadcastMinute(a->startMinutesOfDay);
                const int mb = BroadcastMinute(b->startMinutesOfDay);
                if (ma != mb) return ma < mb;
                if (a->sortOrder != b->sortOrder) return a->sortOrder < b->sortOrder;
                if (a->serviceId != b->serviceId) return a->serviceId < b->serviceId;
                return a->eventId < b->eventId;
                });
            const std::string freshJson = Common::JsonForDay(entries);
            std::vector<std::string> freshObjects;
            if (!ParseArray(freshJson, freshObjects)) {
                result.errorMessage = L"Slim: 新規番組JSONの解析失敗";
                return false;
            }
            std::vector<Row> rows;
            std::unordered_set<std::string> ids;
            rows.reserve(freshObjects.size());
            for (auto& object : freshObjects) {
                Row row{};
                if (!DecodeRow(std::move(object), row)) {
                    // Do not destroy the previous day if an incomplete event slipped through.
                    result.errorMessage = L"Slim: 日付・時刻情報が不正な番組イベントを検出";
                    return false;
                }
                if (ids.insert(row.id).second) rows.push_back(std::move(row));
            }
            const std::wstring filename = L"programs_" + day + L".json";
            std::size_t restored = 0;
            std::size_t correctedRetainedNames = 0;
            const auto previousFile = slimDirectory / filename;
            if (day == todayKey || rows.empty()) {
                // Today: keep every previously saved row, irrespective of time.
                // Future: never replace a usable day with an empty EIT result.
                // A populated future day uses fresh EIT as the authoritative plan.
                restored = AddMissingFromPrevious(previousFile, day, rows, ids,
                    serviceNames, correctedRetainedNames);
            }
            DebugLogFormat(L"[EPG][SLIM][DAY-UPDATE] day=%ls fresh=%zu retained=%zu total=%zu live=1 correctedRetainedNames=%zu",
                day.c_str(), freshObjects.size(), restored, rows.size(), correctedRetainedNames);
            // If an existing file cannot be parsed, do not publish an empty
            // replacement; preserve the old file and report the problem.
            std::error_code oldEc;
            if (freshObjects.empty() && rows.empty() &&
                std::filesystem::exists(previousFile, oldEc) && !oldEc) {
                result.errorMessage = L"Slim: 既存日別JSONを検証できず上書きを中止: " + previousFile.wstring();
                return false;
            }
            std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) {
                if (a.minute != b.minute) return a.minute < b.minute;
                if (a.sid != b.sid) return a.sid < b.sid;
                return a.eid < b.eid;
                });
            if (!Publish(slimDirectory, filename, EncodeArray(rows), result)) return false;
            std::set<unsigned> sids;
            for (const Row& row : rows) sids.insert(row.sid);
            published[day] = { day, filename, rows.size(), sids.size(), false };
        }
        std::ostringstream manifest;
        manifest << "{\"space\":" << context.space << ",\"days\":[";
        bool first = true;
        for (const auto& [key, item] : published) {
            if (!first) manifest << ',';
            first = false;
            manifest << "{\"key\":"; Common::AppendString(manifest, key);
            manifest << ",\"label\":";
            Common::AppendString(manifest, key.substr(0, 4) + L"/" + key.substr(4, 2) + L"/" + key.substr(6, 2));
            manifest << ",\"url\":"; Common::AppendString(manifest, item.url);
            manifest << ",\"current\":" << (key == todayKey ? "true" : "false")
                << ",\"archived\":" << (item.archived ? "true" : "false")
                << ",\"count\":" << item.count << ",\"sidCount\":" << item.sidCount << '}';
        }
        manifest << "]}\n";
        if (!Publish(slimDirectory, L"manifest.json", manifest.str(), result)) return false;
        for (const auto& item : moved) {
            std::error_code removeEc;
            std::filesystem::remove(item.source, removeEc);
            if (removeEc) DebugLogFormat(L"[EPG][SLIM][OLD][WARN] retained source=%ls", item.source.wstring().c_str());
        }
        DebugLogFormat(L"[EPG][SLIM][DAY-WINDOW] broadcastToday=%ls liveDays=8 archivedDays=%zu visiblePastDays=%zu manifestDays=%zu",
            todayKey.c_str(), moved.size(), oldFiles.size(), published.size());
        return true;
    }
}

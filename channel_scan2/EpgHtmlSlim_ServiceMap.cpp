#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "EpgHtmlSlim_ServiceMap.hpp"
#include "EpgHtmlSlim_Common.hpp"
#include "DebugManager.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>

#include <charconv>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <algorithm>
#include <fstream>
#include <iterator>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace EpgHtmlSlim::ServiceMap
{
    namespace
    {
        struct ServiceRow
        {
            std::wstring name;
            int space = -1;
            int channel = -1;
            std::uint16_t sid = 0;
            int onid = -1;
            int tsid = -1;
        };

        std::string_view Trim(std::string_view text) noexcept
        {
            while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\r'))
                text.remove_prefix(1);
            while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r'))
                text.remove_suffix(1);
            return text;
        }

        bool Integer(std::string_view s, int& value) noexcept
        {
            s = Trim(s);
            if (s.empty()) return false;
            int parsed = 0;
            const auto result = std::from_chars(s.data(), s.data() + s.size(), parsed);
            if (result.ec != std::errc{} || result.ptr != s.data() + s.size()) return false;
            value = parsed;
            return true;
        }

        std::vector<std::string> SplitCsv(std::string_view line)
        {
            std::vector<std::string> fields;
            std::string field;
            bool quoted = false;
            for (std::size_t i = 0; i < line.size(); ++i) {
                const char c = line[i];
                if (c == '"') {
                    if (quoted && i + 1 < line.size() && line[i + 1] == '"') {
                        field.push_back('"');
                        ++i;
                    }
                    else {
                        quoted = !quoted;
                    }
                }
                else if (c == ',' && !quoted) {
                    fields.push_back(std::move(field));
                    field.clear();
                }
                else {
                    field.push_back(c);
                }
            }
            fields.push_back(std::move(field));
            return fields;
        }

        // Strict UTF-8 decoder; supports the BOM and Windows UTF-16 wchar_t.
        // This is independent of the current Windows ACP / MSVC source encoding.
        bool DecodeUtf8(std::string_view bytes, std::wstring& result)
        {
            result.clear();
            if (bytes.size() >= 3 &&
                static_cast<unsigned char>(bytes[0]) == 0xEF &&
                static_cast<unsigned char>(bytes[1]) == 0xBB &&
                static_cast<unsigned char>(bytes[2]) == 0xBF) bytes.remove_prefix(3);
            result.reserve(bytes.size());
            for (std::size_t i = 0; i < bytes.size();) {
                const auto first = static_cast<unsigned char>(bytes[i]);
                std::uint32_t cp = 0;
                std::size_t length = 0;
                if (first < 0x80) { cp = first; length = 1; }
                else if (first >= 0xC2 && first <= 0xDF) { cp = first & 0x1F; length = 2; }
                else if (first >= 0xE0 && first <= 0xEF) { cp = first & 0x0F; length = 3; }
                else if (first >= 0xF0 && first <= 0xF4) { cp = first & 0x07; length = 4; }
                else return false;
                if (i + length > bytes.size()) return false;
                for (std::size_t n = 1; n < length; ++n) {
                    const auto next = static_cast<unsigned char>(bytes[i + n]);
                    if ((next & 0xC0u) != 0x80u) return false;
                    cp = (cp << 6) | (next & 0x3Fu);
                }
                if ((length == 2 && cp < 0x80u) ||
                    (length == 3 && cp < 0x800u) ||
                    (length == 4 && cp < 0x10000u) ||
                    cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) return false;
                if constexpr (sizeof(wchar_t) == 2) {
                    if (cp > 0xFFFFu) {
                        cp -= 0x10000u;
                        result.push_back(static_cast<wchar_t>(0xD800u + (cp >> 10)));
                        result.push_back(static_cast<wchar_t>(0xDC00u + (cp & 0x3FFu)));
                    }
                    else result.push_back(static_cast<wchar_t>(cp));
                }
                else result.push_back(static_cast<wchar_t>(cp));
                i += length;
            }
            return true;
        }

        bool Synthetic(std::wstring_view s) noexcept
        {
            if (s.empty()) return true;
            if (s.starts_with(L"SID ") || s.starts_with(L"sid ") ||
                s.starts_with(L"Service ")) return true;
            for (wchar_t c : s) if (c < L'0' || c > L'9') return false;
            return true;
        }

        std::filesystem::path ExecutableDirectory()
        {
            // The process working directory may differ from the executable directory.
            // Wide Win32 APIs are independent of the machine's ANSI code page.
            std::wstring buffer(512, L'\0');
            for (int attempt = 0; attempt < 8; ++attempt) {
                const DWORD capacity = static_cast<DWORD>(buffer.size());
                const DWORD length = ::GetModuleFileNameW(nullptr, buffer.data(), capacity);
                if (length == 0) return {};
                if (length < capacity - 1) {
                    buffer.resize(length);
                    return std::filesystem::path(buffer).parent_path();
                }
                buffer.resize(buffer.size() * 2);
            }
            return {};
        }

        std::vector<std::filesystem::path> Candidates(const Context& ctx)
        {
            const std::wstring filename = L"channellist_space" + std::to_wstring(ctx.space) + L".ch";
            std::vector<std::filesystem::path> paths;
            const auto add = [&](const std::filesystem::path& directory) {
                if (directory.empty()) return;
                const auto path = (directory / filename).lexically_normal();
                if (std::find(paths.begin(), paths.end(), path) == paths.end())
                    paths.push_back(path);
                };
            // The definitive root is where the executable lives, NOT the CWD.
            const auto exeDir = ExecutableDirectory();
            add(exeDir);
            // Compatibility with an absolute outputDir or a launcher-controlled CWD.
            if (!ctx.outputDir.empty()) {
                std::error_code ec;
                const auto fullOutputDir = std::filesystem::absolute(ctx.outputDir, ec);
                if (!ec) add(fullOutputDir.parent_path());
                add(ctx.outputDir.parent_path());
                add(ctx.outputDir);
            }
            std::error_code ec;
            const auto cwd = std::filesystem::current_path(ec);
            if (!ec) add(cwd);
            DebugLogFormat(L"[EPG-SLIM][SERVICE][PATHS] exe=%ls cwd=%ls output=%ls candidates=%zu",
                exeDir.wstring().c_str(), cwd.wstring().c_str(),
                ctx.outputDir.wstring().c_str(), paths.size());
            return paths;
        }

        bool Load(const std::filesystem::path& path, int space,
            std::map<std::uint16_t, ServiceRow>& found)
        {
            std::ifstream stream(path, std::ios::binary);
            if (!stream) return false;
            std::string line;
            while (std::getline(stream, line)) {
                std::string_view text = Trim(line);
                if (text.size() >= 3 &&
                    static_cast<unsigned char>(text[0]) == 0xEF &&
                    static_cast<unsigned char>(text[1]) == 0xBB &&
                    static_cast<unsigned char>(text[2]) == 0xBF) text.remove_prefix(3);
                if (text.empty() || text.front() == ';' || text.front() == '#') continue;
                const auto fields = SplitCsv(text);
                if (fields.size() < 5) continue;
                int rowSpace = -1, sid = 0;
                if (!Integer(fields[1], rowSpace) || rowSpace != space ||
                    !Integer(fields[4], sid) || sid <= 0 || sid > 65535) continue;
                std::wstring name;
                if (!DecodeUtf8(Trim(fields[0]), name) || name.empty()) continue;
                ServiceRow row;
                row.name = std::move(name);
                row.space = rowSpace;
                if (fields.size() > 2) Integer(fields[2], row.channel);
                row.sid = static_cast<std::uint16_t>(sid);
                if (fields.size() > 6) Integer(fields[6], row.tsid);
                if (fields.size() > 7) Integer(fields[7], row.onid);
                found.try_emplace(row.sid, std::move(row));
            }
            return !found.empty();
        }
    }

    bool WriteChannelChoices(const Context& context, const std::filesystem::path& outputPath)
    {
        std::map<std::uint16_t, ServiceRow> services;
        for (const auto& path : Candidates(context)) {
            std::error_code error;
            if (!std::filesystem::is_regular_file(path, error) || error) continue;
            if (Load(path, context.space, services)) break;
            services.clear();
        }
        // The lowest SID per physical channel is treated as primary, matching SubchannelSids().
        std::map<int, std::uint16_t> minSid;
        for (const auto& [sid, row] : services) {
            if (row.channel < 0) continue;
            auto [it, inserted] = minSid.try_emplace(row.channel, sid);
            if (!inserted && sid < it->second) it->second = sid;
        }
        std::string json = "{\"space\":" + std::to_string(context.space) + ",\"services\":[";
        bool first = true;
        for (const auto& [sid, row] : services) {
            if (!first) json += ',';
            first = false;
            const auto utf8 = Common::Utf8(row.name);
            json += "{\"sid\":" + std::to_string(sid);
            json += ",\"name\":\"" + Common::EscapeJson(utf8) + "\"";
            const auto it = minSid.find(row.channel);
            const bool sub = it != minSid.end() && sid > it->second;
            json += sub ? ",\"subchannel\":true}" : ",\"subchannel\":false}";
        }
        json += "]}";
        const bool ok = Common::WriteAtomically(outputPath, json);
        DebugLogFormat(L"[EPG-SLIM][CHOICES] space=%d services=%zu result=%d path=%ls",
            context.space, services.size(), ok ? 1 : 0, outputPath.c_str());
        return ok;
    }

    Result Resolve(const Context& context, SharedData& data)
    {
        Result stats{};
        std::map<std::uint16_t, ServiceRow> serviceMap;
        std::filesystem::path selected;
        for (const auto& path : Candidates(context)) {
            std::error_code error;
            const bool exists = std::filesystem::is_regular_file(path, error) && !error;
            DebugLogFormat(L"[EPG-SLIM][SERVICE][PATH-CHECK] exists=%d path=%ls",
                exists ? 1 : 0, path.wstring().c_str());
            if (!exists) continue;
            if (Load(path, context.space, serviceMap)) {
                selected = path;
                stats.fileLoaded = true;
                break;
            }
            serviceMap.clear();
            DebugLogFormat(L"[EPG-SLIM][SERVICE][WARN] channel list unreadable/empty: %ls", path.wstring().c_str());
        }
        stats.loadedServices = serviceMap.size();
        for (const unsigned sid : {1056u, 1057u, 1058u, 1064u, 1065u, 1066u, 1072u}) {
            const auto it = serviceMap.find(static_cast<std::uint16_t>(sid));
            DebugLogFormat(L"[EPG-SLIM][SERVICE][CHECK-SID] sid=%u found=%d name=%ls",
                sid, it != serviceMap.end() ? 1 : 0,
                it == serviceMap.end() ? L"(none)" : it->second.name.c_str());
        }
        std::set<std::uint16_t> unknownSids;
        for (ProgramEntry& entry : data.entries) {
            if (entry.space != context.space || entry.serviceId == 0) continue;
            const auto it = serviceMap.find(entry.serviceId);
            if (it != serviceMap.end()) {
                ++stats.matchedEntries;
                // Channel list is authoritative for display names, as in Lite.
                if (entry.serviceName != it->second.name) {
                    entry.serviceName = it->second.name;
                    ++stats.correctedNames;
                }
            }
            else {
                ++stats.missingEntries;
                unknownSids.insert(entry.serviceId);
                if (Synthetic(entry.serviceName))
                    entry.serviceName = L"SID " + std::to_wstring(entry.serviceId);
            }
        }
        const std::wstring selectedText = selected.empty() ? L"(not found)" : selected.wstring();
        DebugLogFormat(
            L"[EPG-SLIM][SERVICE] space=%d loaded=%d channelRows=%zu matched=%zu corrected=%zu missing=%zu missingSids=%zu path=%ls",
            context.space, stats.fileLoaded ? 1 : 0, stats.loadedServices,
            stats.matchedEntries, stats.correctedNames, stats.missingEntries,
            unknownSids.size(), selectedText.c_str());
        // Bound warning volume; do not print one message for every program event.
        std::size_t shown = 0;
        for (const auto sid : unknownSids) {
            if (shown++ >= 16) break;
            DebugLogFormat(L"[EPG-SLIM][SERVICE][MISS] space=%d sid=%u",
                context.space, static_cast<unsigned>(sid));
        }
        return stats;
    }
    std::vector<std::uint16_t> SubchannelSids(const Context& context)
    {
        std::map<std::uint16_t, ServiceRow> services;
        std::filesystem::path source;
        for (const auto& path : Candidates(context)) {
            std::error_code ec;
            if (!std::filesystem::is_regular_file(path, ec) || ec) continue;
            if (Load(path, context.space, services)) { source = path; break; }
            services.clear();
        }
        std::map<int, std::uint16_t> minimum;
        for (const auto& [sid, row] : services) {
            if (row.channel < 0) continue;
            auto [it, inserted] = minimum.try_emplace(row.channel, sid);
            if (!inserted && sid < it->second) it->second = sid;
        }
        std::vector<std::uint16_t> subs;
        for (const auto& [sid, row] : services) {
            const auto it = minimum.find(row.channel);
            if (it != minimum.end() && sid > it->second) subs.push_back(sid);
        }
        DebugLogFormat(
            L"[EPG-SLIM][SUBCHANNEL] space=%d loaded=%zu channelGroups=%zu subSids=%zu source=%ls",
            context.space, services.size(), minimum.size(), subs.size(),
            source.empty() ? L"(not found)" : source.c_str());
        return subs;
    }

}

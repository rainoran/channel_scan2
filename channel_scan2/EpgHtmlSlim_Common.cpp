#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "EpgHtmlSlim_Common.hpp"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cwchar>
#include <limits>
#include <fstream>
#include <sstream>
#include <system_error>

#if defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#endif

namespace EpgHtmlSlim::Common
{
    std::string Utf8(std::wstring_view src)
    {
        std::string result;
        result.reserve(src.size() * 3u + 8u);
        auto emit = [&](std::uint32_t cp) {
            if (cp <= 0x7Fu) {
                result.push_back(static_cast<char>(cp));
            }
            else if (cp <= 0x7FFu) {
                result.push_back(static_cast<char>(0xC0u | (cp >> 6u)));
                result.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
            else if (cp <= 0xFFFFu) {
                result.push_back(static_cast<char>(0xE0u | (cp >> 12u)));
                result.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
                result.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
            else {
                result.push_back(static_cast<char>(0xF0u | (cp >> 18u)));
                result.push_back(static_cast<char>(0x80u | ((cp >> 12u) & 0x3Fu)));
                result.push_back(static_cast<char>(0x80u | ((cp >> 6u) & 0x3Fu)));
                result.push_back(static_cast<char>(0x80u | (cp & 0x3Fu)));
            }
            };
        for (std::size_t i = 0; i < src.size(); ++i) {
            std::uint32_t cp = static_cast<std::uint32_t>(src[i]);
            if constexpr (sizeof(wchar_t) == 2) {
                if (cp >= 0xD800u && cp <= 0xDBFFu && i + 1 < src.size()) {
                    const auto low = static_cast<std::uint32_t>(src[i + 1]);
                    if (low >= 0xDC00u && low <= 0xDFFFu) {
                        cp = 0x10000u + ((cp - 0xD800u) << 10u) + (low - 0xDC00u);
                        ++i;
                    }
                    else {
                        cp = 0xFFFDu;
                    }
                }
                else if (cp >= 0xD800u && cp <= 0xDFFFu) {
                    cp = 0xFFFDu;
                }
            }
            if (cp > 0x10FFFFu || (cp >= 0xD800u && cp <= 0xDFFFu)) cp = 0xFFFDu;
            emit(cp);
        }
        return result;
    }

    std::string EscapeHtml(std::string_view text)
    {
        std::string out;
        out.reserve(text.size() + 16u);
        for (char c : text) {
            switch (c) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default: out += c; break;
            }
        }
        return out;
    }

    std::string EscapeJson(std::string_view text)
    {
        std::string out;
        out.reserve(text.size() + 16u);
        constexpr char hex[] = "0123456789abcdef";
        for (unsigned char c : text) {
            if (c == '"') out += "\\\"";
            else if (c == '\\') out += "\\\\";
            else if (c == '\n') out += "\\n";
            else if (c == '\r') out += "\\r";
            else if (c == '\t') out += "\\t";
            else if (c < 0x20u) {
                out += "\\u00";
                out += hex[(c >> 4u) & 0xFu];
                out += hex[c & 0xFu];
            }
            else out.push_back(static_cast<char>(c));
        }
        return out;
    }

    void AppendString(std::ostringstream& out, std::wstring_view s)
    {
        out << '"' << EscapeJson(Utf8(s)) << '"';
    }

    bool WriteAtomically(const std::filesystem::path& path, const std::string& contents)
    {
        // 既存ファイルを消す前に書き込みとフラッシュを完了させる。
        // 同じディレクトリに一時ファイルを作り、置換失敗時は元ファイルを維持。
        const std::filesystem::path tmp = path.wstring() + L".tmp";
        {
            std::ofstream stream(tmp, std::ios::binary | std::ios::trunc);
            if (!stream) return false;
            stream.write(contents.data(), static_cast<std::streamsize>(contents.size()));
            stream.flush();
            if (!stream.good()) return false;
        }
#if defined(_WIN32)
        if (::MoveFileExW(tmp.c_str(), path.c_str(),
            MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0) return true;
#else
        std::error_code renameEc;
        std::filesystem::rename(tmp, path, renameEc);
        if (!renameEc) return true;
#endif
        std::error_code ec;
        std::filesystem::remove(tmp, ec);
        return false;
    }

    std::wstring DateKey(const ProgramEntry& p)
    {
        if (p.broadcastDateKey.size() == 8) return p.broadcastDateKey;
        if (p.startDate.size() >= 10) {
            std::wstring key;
            for (wchar_t c : p.startDate.substr(0, 10)) if (c >= L'0' && c <= L'9') key.push_back(c);
            if (key.size() == 8) return key;
        }
        return {};
    }

    namespace {
        // Parse EIT-derived civil times without the local C runtime timezone.
        // This function only validates/serializes; it never invents an end time.
        bool DateDigits(std::wstring_view date, int& year, unsigned& month, unsigned& day) noexcept
        {
            if (date.size() != 10 || date[4] != L'-' || date[7] != L'-') return false;
            for (std::size_t i = 0; i < date.size(); ++i) {
                if (i == 4 || i == 7) continue;
                if (date[i] < L'0' || date[i] > L'9') return false;
            }
            const auto digit = [&](std::size_t i) -> unsigned { return static_cast<unsigned>(date[i] - L'0'); };
            year = static_cast<int>(digit(0) * 1000u + digit(1) * 100u + digit(2) * 10u + digit(3));
            month = digit(5) * 10u + digit(6);
            day = digit(8) * 10u + digit(9);
            return std::chrono::year_month_day{ std::chrono::year{year},
                std::chrono::month{month}, std::chrono::day{day} }.ok();
        }

        bool ParseBroadcastTimestamp(std::wstring_view date, std::wstring_view time,
            std::chrono::sys_seconds& value) noexcept
        {
            int year = 0;
            unsigned month = 0, day = 0;
            if (!DateDigits(date, year, month, day)) return false;
            if (time.size() != 5 && time.size() != 8) return false;
            if (time[2] != L':' || (time.size() == 8 && time[5] != L':')) return false;
            for (std::size_t i = 0; i < time.size(); ++i) {
                if (i == 2 || (i == 5 && time.size() == 8)) continue;
                if (time[i] < L'0' || time[i] > L'9') return false;
            }
            const auto digit = [&](std::size_t i) -> unsigned { return static_cast<unsigned>(time[i] - L'0'); };
            const unsigned hour = digit(0) * 10u + digit(1);
            const unsigned minute = digit(3) * 10u + digit(4);
            const unsigned second = time.size() == 8 ? digit(6) * 10u + digit(7) : 0u;
            if (hour > 23u || minute > 59u || second > 59u) return false;
            value = std::chrono::sys_days{ std::chrono::year{year} /
                std::chrono::month{month} / std::chrono::day{day} } +
                std::chrono::hours{ hour } + std::chrono::minutes{ minute } +
                std::chrono::seconds{ second };
            return true;
        }

        bool ExtractReserveIdentity(const ProgramEntry& program,
            unsigned& networkId, unsigned& tsId) noexcept
        {
            networkId = tsId = 0;
            int keySpace = -1;
            unsigned onid = 0, tsid = 0, sid = 0, eid = 0;
#if defined(_WIN32)
            const int parsed = swscanf_s(program.reserveKey.c_str(),
                L"s%d_n%u_t%u_sid%u_eid%u", &keySpace, &onid, &tsid, &sid, &eid);
#else
            const int parsed = swscanf(program.reserveKey.c_str(),
                L"s%d_n%u_t%u_sid%u_eid%u", &keySpace, &onid, &tsid, &sid, &eid);
#endif
            if (parsed != 5 || keySpace != program.space ||
                sid != static_cast<unsigned>(program.serviceId) ||
                eid != static_cast<unsigned>(program.eventId) ||
                onid == 0u || onid > 65535u || tsid == 0u || tsid > 65535u)
                return false;
            networkId = onid;
            tsId = tsid;
            return true;
        }
    }

    std::string JsonForDay(const std::vector<const ProgramEntry*>& entries)
    {
        std::ostringstream out;
        out << "[\n";
        for (std::size_t i = 0; i < entries.size(); ++i) {
            const ProgramEntry& p = *entries[i];
            if (i != 0) out << ",\n";
            const int parsedSpace = p.space;
            unsigned networkId = 0, tsId = 0;
            const bool identityValid = ExtractReserveIdentity(p, networkId, tsId);
            std::chrono::sys_seconds start{}, end{};
            const bool startValid = ParseBroadcastTimestamp(p.startDate, p.startTime, start);
            const bool endValid = ParseBroadcastTimestamp(p.endDate, p.endTime, end);
            const bool timeValid = startValid && endValid && end > start;
            // EIT permits unknown duration. Do not substitute a fabricated end.
            // An explicit end is valid only when it is later than the start.
            std::int64_t durationSec = 0;
            if (timeValid) {
                const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(end - start).count();
                if (seconds > 0 && seconds <= 48 * 3600) durationSec = seconds;
            }
            const bool bookingReady = identityValid && startValid && durationSec > 0;
            out << "{\"sid\":" << p.serviceId << ",\"eid\":" << p.eventId;
            out << ",\"space\":" << parsedSpace << ",\"networkId\":" << networkId << ",\"tsId\":" << tsId;
            out << ",\"startMinute\":" << p.startMinutesOfDay;
            out << ",\"endMinute\":" << p.endMinutesOfDay;
            // Additive fields shared by timetable and recommendation booking data.
            // Preserve all existing field names and reserveKey for older readers.
            out << ",\"durationSec\":" << durationSec;
            out << ",\"bookingReady\":" << (bookingReady ? "true" : "false");
            out << ",\"timeSource\":\"" << (durationSec > 0 ? "eit" : "unknown") << "\"";
            out << ",\"bookingIssue\":\""
                << (!identityValid ? "invalid-reserve-key" : !startValid ? "invalid-start"
                    : !timeValid ? "missing-or-invalid-end" : durationSec == 0 ? "invalid-duration" : "ok")
                << "\"";
            out << ",\"past\":" << (p.isPast ? "true" : "false");
            out << ",\"service\":"; AppendString(out, p.serviceName);
            out << ",\"title\":"; AppendString(out, p.title);
            out << ",\"description\":"; AppendString(out, p.description);
            out << ",\"genre\":"; AppendString(out, p.genreKey);
            out << ",\"startDate\":"; AppendString(out, p.startDate);
            out << ",\"startTime\":"; AppendString(out, p.startTime);
            out << ",\"endDate\":"; AppendString(out, p.endDate);
            out << ",\"endTime\":"; AppendString(out, p.endTime);
            out << ",\"reserveKey\":"; AppendString(out, p.reserveKey);
            out << '}';
        }
        out << "\n]\n";
        return out.str();
    }

}

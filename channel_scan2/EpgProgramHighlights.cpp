#include "EpgProgramHighlights.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <limits>
#include <cmath>
#include <fstream>
#include <mutex>
#include <sstream>
#include <system_error>
#include <optional>
#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#endif
#include <iterator>
#include <map>
#include <set>
#include <string_view>
#include <tuple>
#include <utility>

namespace EpgProgramHighlights {
    namespace {
        bool HasAny(std::wstring_view s, std::initializer_list<std::wstring_view> words) {
            for (auto word : words) if (s.find(word) != s.npos) return true;
            return false;
        }
        bool NewMarker(const Program& p) {
            return HasAny(p.title, { L"[新]",L"［新］",L"【新】",L"(新)",L"（新）",L"🈟",L"新番組",L"第1話",L"第１話",L"第1回",L"第１回" }) ||
                HasAny(p.description, { L"新番組スタート",L"新シリーズ開始",L"シリーズ第1話" });
        }
        bool FinalMarker(const Program& p) {
            return HasAny(p.title, { L"[終]",L"［終］",L"【終】",L"(終)",L"（終）",L"🈡",L"最終回",L"最終話",L"完結編" }) ||
                HasAny(p.description, { L"シリーズ最終回",L"今回で最終回",L"最終話を迎える" });
        }
        int BaseScore(const Program& p, bool newer, bool finale) {
            int score = (newer ? 35 : 0) + (finale ? 35 : 0);
            if (HasAny(p.title, { L"特集",L"特別編",L"スペシャル",L"生中継" }))score += 18;
            if (HasAny(p.description, { L"初放送",L"注目",L"独占",L"初公開",L"生中継" }))score += 12;
            if (p.genre == L"movie" || p.genre == L"documentary" || p.genre == L"anime")score += 5;
            return score;
        }
        std::wstring Trim(std::wstring s) {
            constexpr std::wstring_view ws = L" \t\r\n　";
            const auto a = s.find_first_not_of(ws);
            if (a == s.npos)return {};
            const auto b = s.find_last_not_of(ws);
            return s.substr(a, b - a + 1);
        }
        std::wstring GenreKey(std::wstring s) {
            s = Trim(std::move(s));
            if (s == L"anime" || HasAny(s, { L"アニメ",L"特撮" }))return L"anime";
            if (s == L"movie" || s.find(L"映画") != s.npos)return L"movie";
            if (s == L"documentary" || HasAny(s, { L"ドキュメンタリー",L"教養" }))return L"documentary";
            if (s == L"drama" || s.find(L"ドラマ") != s.npos)return L"drama";
            if (s == L"news" || s.find(L"ニュース") != s.npos)return L"news";
            if (s == L"sports" || s.find(L"スポーツ") != s.npos)return L"sports";
            if (s == L"music" || s.find(L"音楽") != s.npos)return L"music";
            if (s == L"variety" || s.find(L"バラエティ") != s.npos)return L"variety";
            if (s == L"info" || HasAny(s, { L"情報",L"ワイドショー" }))return L"info";
            if (s == L"stage" || HasAny(s, { L"劇場",L"公演" }))return L"stage";
            if (s == L"hobby" || s.find(L"趣味") != s.npos)return L"hobby";
            if (s == L"other" || s == L"all" || s == L"unknown" || s.empty())return {};
            return s.size() <= 40 ? s : std::wstring{};
        }
        // Work/series parser: strip episode identifiers only at a clear boundary.
        // Do not merge unrelated titles via arbitrary prefix matching.
        struct SeriesId { std::wstring exact, family; bool hasSeason = false; };
        bool IsDigit(wchar_t c) { return (c >= L'0' && c <= L'9') || (c >= L'０' && c <= L'９'); }
        std::wstring CleanTitle(std::wstring title) {
            title = Trim(std::move(title));
            constexpr std::array<std::wstring_view, 9> marks = {
                L"[新]",L"[終]",L"【新】",L"【終】",L"［新］",L"［終］",L"（新）",L"（終）",L"🈟" };
            bool removed = true;
            while (removed) { removed = false; for (const auto& m : marks) { if (title.starts_with(m)) { title = Trim(title.substr(m.size())); removed = true; break; } } }
            return title;
        }
        bool UsableSeries(std::wstring_view key) {
            if (key.size() < 4 || key.size() > 90)return false;
            return !HasAny(key, { L"ニュース",L"天気予報",L"番組案内",L"放送休止",L"テレビショッピング" });
        }
        SeriesId GetSeriesId(std::wstring_view raw) {
            SeriesId r;
            std::wstring title = CleanTitle(std::wstring(raw));
            if (title.empty())return r;
            // A numbered episode follows the base title; trim from that boundary.
            const std::array<std::wstring_view, 7> epTokens = { L" 第",L"　第",L" #",L" ＃",L"#",L"＃",L" Episode" };
            std::size_t cut = title.npos;
            for (const auto& token : epTokens) {
                auto pos = title.find(token);
                while (pos != title.npos) {
                    std::size_t i = pos + token.size();
                    if (i < title.size() && IsDigit(title[i])) {
                        while (i < title.size() && IsDigit(title[i]))++i;
                        const bool isEpisode = token.find(L"第") == token.npos ||
                            (i < title.size() && (title.compare(i, 1, L"話") == 0 || title.compare(i, 1, L"回") == 0));
                        if (isEpisode) { cut = (std::min)(cut, pos); break; }
                    }
                    pos = title.find(token, pos + token.size());
                }
            }
            if (cut != title.npos)title = Trim(title.substr(0, cut));
            // Quoted subtitles only when preceded by a distinct separator.
            for (auto sep : { L"「",L"『" }) {
                auto pos = title.find(sep); if (pos != title.npos && pos > 3 &&
                    (title[pos - 1] == L' ' || title[pos - 1] == L'　'))title = Trim(title.substr(0, pos));
            }
            r.exact = Trim(title);
            r.family = r.exact;
            const std::array<std::wstring_view, 8> seasons = { L" Season 2",L" Season 3",L" Season 4",L" SEASON 2",L" 2nd Season",L" 第2期",L" 第3期",L" 第２期" };
            for (const auto& token : seasons) {
                if (r.family.ends_with(token)) {
                    r.family = Trim(r.family.substr(0, r.family.size() - token.size())); r.hasSeason = true; break;
                }
            }
            if (!UsableSeries(r.exact))return {};
            if (!UsableSeries(r.family))r.family = r.exact;
            return r;
        }
        bool IsExcluded(const Program& p, const UserPreferenceProfile& profile) {
            const auto& day = p.broadcastDateKey;
            for (const auto& ex : profile.excludedEpisodes) {
                if (ex.date != day)continue;
                if (ex.space >= 0 && ex.space != p.space)continue;
                // An exact event match is preferred; legacy snapshots fall back
                // to title+time (never use genre or series for exclusion).
                if (ex.serviceId != 0 && ex.eventId != 0 && p.serviceId != 0 && p.eventId != 0) {
                    if (ex.serviceId == p.serviceId && ex.eventId == p.eventId)return true;
                }
                if (!ex.title.empty() && ex.title == p.title &&
                    (ex.time.empty() || ex.time == p.startTime))return true;
            }
            return false;
        }
        bool CreditStop(wchar_t c) {
            return c == L'\n' || c == L'\r' || c == L'。' || c == L'【' || c == L'［' || c == L'[' || c == L'／';
        }
        bool IsBadName(std::wstring_view s) {
            if (s.size() < 2 || s.size() > 30)return true;
            if (HasAny(s, { L"ほか",L"その他",L"ほか多数",L"ほか出演",L"番組",L"スタッフ",L"制作",L"監督",L"出演",L"解説",L"ゲスト",L"ナレーション",L"MC",L"ＶＴＲ",L"VTR" }))return true;
            bool hasText = false;
            for (wchar_t c : s) { if (c >= L'0' && c <= L'9')return true; if (c >= 128)hasText = true; }
            return !hasText;
        }
        std::wstring NormalizePerson(std::wstring s) {
            s = Trim(std::move(s));
            // Remove enclosing roles or character descriptions only at end.
            const auto bracket = s.find_first_of(L"（(");
            if (bracket != s.npos)s = Trim(s.substr(0, bracket));
            return IsBadName(s) ? std::wstring{} : s;
        }
        void LimitAdd(std::map<std::wstring, double>& scores,
            std::map<std::wstring, std::uint32_t>& counts,
            const std::wstring& key, double weight) {
            auto& count = counts[key];
            if (count >= 12)return; // cap repeated observations to prevent runaway rules
            ++count; scores[key] += weight;
        }
        std::wstring DayKey(std::wstring s) {
            std::wstring out;
            for (auto c : s)if (c >= L'0' && c <= L'9')out.push_back(c);
            return out.size() == 8 ? out : std::wstring{};
        }
        struct Key {
            int space; std::wstring day, time, title;
            auto operator<=>(const Key&) const = default;
        };
        std::wstring DecodeUtf8(std::string_view data) {
            std::wstring out;
            for (std::size_t i = 0; i < data.size();) {
                auto c = static_cast<unsigned char>(data[i]); std::uint32_t cp = 0; std::size_t n = 0;
                if (c < 0x80) { cp = c; n = 1; }
                else if (c >= 0xC2 && c <= 0xDF) { cp = c & 31; n = 2; }
                else if (c >= 0xE0 && c <= 0xEF) { cp = c & 15; n = 3; }
                else if (c >= 0xF0 && c <= 0xF4) { cp = c & 7; n = 4; }
                else return {};
                if (i + n > data.size())return {};
                for (std::size_t k = 1; k < n; ++k) { auto v = static_cast<unsigned char>(data[i + k]); if ((v & 0xC0) != 0x80)return {}; cp = (cp << 6) | (v & 63); }
                if ((n == 2 && cp < 128) || (n == 3 && cp < 2048) || (n == 4 && cp < 65536) || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF))return {};
                if constexpr (sizeof(wchar_t) == 2) { if (cp > 65535) { cp -= 0x10000; out.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10))); out.push_back(static_cast<wchar_t>(0xDC00 + (cp & 1023))); } else out.push_back(static_cast<wchar_t>(cp)); }
                else out.push_back(static_cast<wchar_t>(cp));
                i += n;
            }
            return out;
        }
        std::wstring DecodeText(const std::string& bytes) {
            if (bytes.size() >= 2 && static_cast<unsigned char>(bytes[0]) == 0xff && static_cast<unsigned char>(bytes[1]) == 0xfe) {
                if ((bytes.size() - 2) % 2 != 0)return {};
                std::wstring out; for (std::size_t i = 2; i + 1 < bytes.size(); i += 2) { const auto cp = static_cast<unsigned char>(bytes[i]) | (static_cast<unsigned char>(bytes[i + 1]) << 8); out.push_back(static_cast<wchar_t>(cp)); }return out;
            }
            std::size_t offset = bytes.size() >= 3 && static_cast<unsigned char>(bytes[0]) == 0xef && static_cast<unsigned char>(bytes[1]) == 0xbb && static_cast<unsigned char>(bytes[2]) == 0xbf ? 3 : 0;
            return DecodeUtf8(std::string_view(bytes).substr(offset));
        }
        std::vector<std::wstring> SplitTab(std::wstring_view line) {
            std::vector<std::wstring> fields; std::size_t pos = 0;
            for (;;) { const auto end = line.find(L'\t', pos); fields.emplace_back(line.substr(pos, end == line.npos ? line.size() - pos : end - pos)); if (end == line.npos)break; pos = end + 1; }
            return fields;
        }
        bool IsTrue(const std::wstring& s) { return s == L"1" || s == L"true" || s == L"TRUE" || s == L"yes" || s == L"on"; }
    }

    std::vector<std::wstring> ExtractPerformers(std::wstring_view description) {
        std::set<std::wstring> names;
        // Cast is only recognized from explicit metadata labels; never mine arbitrary prose.
        constexpr std::array<std::wstring_view, 7> labels = { L"出演者：",L"出演：",L"出演者:",L"出演:",L"主演：",L"声の出演：",L"キャスト：" };
        for (const auto& label : labels) {
            std::size_t begin = 0;
            while ((begin = description.find(label, begin)) != description.npos) {
                auto pos = begin + label.size(), end = pos;
                while (end < description.size() && !CreditStop(description[end]) && end - pos < 160)++end;
                const auto segment = description.substr(pos, end - pos);
                std::size_t token = 0;
                for (std::size_t i = 0; i <= segment.size(); ++i) {
                    const bool separator = i == segment.size() || segment[i] == L'、' || segment[i] == L'，' || segment[i] == L',' || segment[i] == L'・' || segment[i] == L'／' || segment[i] == L'/' || segment[i] == L'　';
                    if (!separator)continue;
                    const auto name = NormalizePerson(std::wstring(segment.substr(token, i - token)));
                    if (!name.empty())names.insert(name);
                    token = i + 1;
                    if (names.size() >= 24)break;
                }
                begin = end;
                if (names.size() >= 24)break;
            }
            if (names.size() >= 24)break;
        }
        return { names.begin(),names.end() };
    }

    UserPreferenceProfile AnalyzeHistory(std::span<const ReservationSample> samples) {
        UserPreferenceProfile profile;
        std::map<std::wstring, double> genreScore, performerScore, seriesScore, familyScore;
        std::map<std::wstring, std::uint32_t> genreCount, performerCount, seriesCount, familyCount;
        std::set<std::tuple<std::wstring, std::wstring, std::wstring>> unique;
        std::set<std::tuple<std::wstring, std::wstring, std::wstring>> excluded;
        for (const auto& sample : samples) {
            if (sample.title.empty())continue;
            const auto day = DayKey(sample.broadcastDateKey);
            if (sample.disabledByUser) {
                auto key = std::make_tuple(sample.title, day, sample.startTime);
                if (excluded.insert(key).second) {
                    profile.excludedEpisodes.push_back({ sample.space,sample.serviceId,sample.eventId,
                        day,sample.startTime,sample.title });
                }
                continue;
            }
            if (!sample.enabled)continue;
            const auto fingerprint = std::make_tuple(sample.title, day, sample.startTime);
            if (!unique.insert(fingerprint).second)continue;
            ++profile.analyzedReservations;
            const double weight = (sample.autoReserved ? 0.35 : 1.0) + (sample.recordingCompleted ? 0.25 : 0.0);
            const auto genre = GenreKey(sample.genre);
            if (!genre.empty())LimitAdd(genreScore, genreCount, genre, weight);
            for (const auto& person : ExtractPerformers(sample.description))
                LimitAdd(performerScore, performerCount, person, weight);
            const auto series = GetSeriesId(sample.title);
            if (!series.exact.empty()) {
                LimitAdd(seriesScore, seriesCount, series.exact, weight);
                if (series.hasSeason && series.family != series.exact)
                    LimitAdd(familyScore, familyCount, series.family, weight);
            }
            if (profile.analyzedReservations >= 20000)break;
        }
        for (const auto& [key, weight] : genreScore)profile.genres.push_back({ key,weight,genreCount[key] });
        for (const auto& [key, weight] : performerScore)profile.performers.push_back({ key,weight,performerCount[key] });
        // One episode is not evidence of series loyalty; require two distinct recordings.
        for (const auto& [key, weight] : seriesScore)if (seriesCount[key] >= 2)
            profile.series.push_back({ key,weight,seriesCount[key] });
        for (const auto& [key, weight] : familyScore)if (familyCount[key] >= 2)
            profile.seriesFamilies.push_back({ key,weight,familyCount[key] });
        return profile;
    }

    namespace {
        std::optional<std::vector<ReservationSample>> ReadReservationSamples_(const std::filesystem::path& path) {
            std::ifstream file(path, std::ios::binary | std::ios::ate);
            if (!file)return std::nullopt;
            const auto end = file.tellg();
            if (end <= 0 || end > std::streamoff{ 8 * 1024 * 1024 })return std::nullopt;
            file.seekg(0); std::string bytes(static_cast<std::size_t>(end), '\0');
            if (!file.read(bytes.data(), static_cast<std::streamsize>(bytes.size())))return std::nullopt;
            const auto text = DecodeText(bytes);
            if (text.empty())return std::nullopt;
            std::vector<std::wstring> headers;
            std::vector<ReservationSample> samples;
            std::size_t pos = 0;
            while (pos < text.size() && samples.size() < 20000) {
                const auto endLine = text.find(L'\n', pos);
                auto line = std::wstring_view(text).substr(pos, endLine == text.npos ? text.size() - pos : endLine - pos);
                pos = endLine == text.npos ? text.size() : endLine + 1;
                if (!line.empty() && line.back() == L'\r')line.remove_suffix(1);
                if (line.empty() || line.front() == L'#')continue;
                auto cells = SplitTab(line);
                if (headers.empty()) {
                    headers = std::move(cells);
                    const bool hasTitle = std::find(headers.begin(), headers.end(), L"title") != headers.end() ||
                        std::find(headers.begin(), headers.end(), L"titleLabel") != headers.end();
                    if (!hasTitle)return std::nullopt;
                    continue;
                }
                const auto get = [&](std::initializer_list<std::wstring_view> names)->std::wstring {
                    for (auto name : names) { for (std::size_t i = 0; i < headers.size(); ++i)if (headers[i] == name && i < cells.size())return cells[i]; }
                    return {};
                    };
                const auto mode = get({ L"mode",L"reserveMode",L"category",L"taskType" });
                if (mode == L"epg" || mode == L"EPG" || mode == L"watch" || mode == L"視聴" || mode == L"EPG取得")continue;
                const auto enabled = get({ L"enabled" });
                const auto disabled = get({ L"disabledByUser",L"userDisabled",L"manuallyDisabled" });
                ReservationSample s;
                s.title = get({ L"title",L"titleLabel" });
                s.genre = get({ L"genre",L"genreKey" });
                s.description = get({ L"summary",L"description",L"detail",L"extendedDescription" });
                s.broadcastDateKey = get({ L"startDate",L"dateText" });
                s.autoReserved = IsTrue(get({ L"autoReserved" }));
                s.disabledByUser = IsTrue(disabled);
                s.enabled = (enabled.empty() || IsTrue(enabled)) && !s.disabledByUser;
                s.startTime = get({ L"startTime",L"timeText",L"startClock" });
                const auto parseUInt = [&](std::wstring v)->std::uint32_t {
                    try {
                        std::size_t used = 0; auto x = std::stoull(v, &used, 10);
                        if (used == v.size() && x <= std::numeric_limits<std::uint32_t>::max())return static_cast<std::uint32_t>(x);
                    }
                    catch (...) {}return 0;
                    };
                s.serviceId = parseUInt(get({ L"serviceId",L"sid" }));
                s.eventId = parseUInt(get({ L"eventId",L"eid" }));
                const auto spaceValue = parseUInt(get({ L"space",L"spaceIndex" }));
                const auto spaceText = get({ L"space",L"spaceIndex" });
                s.space = (!spaceText.empty() && spaceValue <= 3) ? static_cast<int>(spaceValue) : -1;
                samples.push_back(std::move(s));
            }
            if (headers.empty())return std::nullopt;
            return samples;
        }
    } // namespace

    UserPreferenceProfile LoadReservationView(const std::filesystem::path& path) {
        const auto samples = ReadReservationSamples_(path);
        return samples ? AnalyzeHistory(*samples) : UserPreferenceProfile{};
    }


    // Kept separate from the UI/view snapshot. All IO is bounded, synchronized,
    // and performed on the EPG/management path, never on the TS reception path.
    namespace {
        std::mutex& LearningMutex_() {
            static std::mutex mutex;
            return mutex;
        }
        constexpr std::size_t kMaxLearned = 20000;
        constexpr std::uintmax_t kMaxStoreBytes = 64u * 1024u * 1024u;
        constexpr std::wstring_view kStoreHeader = L"#EpgProgramHighlights-Learning-v1";

        std::string EncodeUtf8_(std::wstring_view text) {
            std::string result;
            result.reserve(text.size() * 3);
            for (std::size_t i = 0; i < text.size(); ++i) {
                std::uint32_t cp = static_cast<std::uint32_t>(text[i]);
                if constexpr (sizeof(wchar_t) == 2) {
                    if (cp >= 0xD800 && cp <= 0xDBFF) {
                        if (i + 1 >= text.size()) return {};
                        const auto next = static_cast<std::uint32_t>(text[++i]);
                        if (next < 0xDC00 || next > 0xDFFF) return {};
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (next - 0xDC00);
                    }
                    else if (cp >= 0xDC00 && cp <= 0xDFFF) return {};
                }
                if (cp > 0x10FFFF) return {};
                if (cp < 0x80) result.push_back(static_cast<char>(cp));
                else if (cp < 0x800) {
                    result.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                    result.push_back(static_cast<char>(0x80 | (cp & 63)));
                }
                else if (cp < 0x10000) {
                    result.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                    result.push_back(static_cast<char>(0x80 | ((cp >> 6) & 63)));
                    result.push_back(static_cast<char>(0x80 | (cp & 63)));
                }
                else {
                    result.push_back(static_cast<char>(0xF0 | (cp >> 18)));
                    result.push_back(static_cast<char>(0x80 | ((cp >> 12) & 63)));
                    result.push_back(static_cast<char>(0x80 | ((cp >> 6) & 63)));
                    result.push_back(static_cast<char>(0x80 | (cp & 63)));
                }
            }
            return result;
        }
        std::wstring EscapeField_(std::wstring_view text) {
            std::wstring out;
            out.reserve(text.size());
            for (const auto c : text) {
                switch (c) {
                case L'\\': out += L"\\\\"; break;
                case L'\t': out += L"\\t"; break;
                case L'\r': out += L"\\r"; break;
                case L'\n': out += L"\\n"; break;
                default: out += c; break;
                }
            }
            return out;
        }
        std::optional<std::wstring> UnescapeField_(std::wstring_view text) {
            std::wstring out;
            for (std::size_t i = 0; i < text.size(); ++i) {
                if (text[i] != L'\\') { out += text[i]; continue; }
                if (++i >= text.size())return std::nullopt;
                switch (text[i]) {
                case L'\\':out += L'\\'; break;
                case L't':out += L'\t'; break;
                case L'r':out += L'\r'; break;
                case L'n':out += L'\n'; break;
                default:return std::nullopt;
                }
            }
            return out;
        }
        bool ValidLearned_(const ReservationSample& s) {
            return !s.title.empty() && s.title.size() <= 240 &&
                s.genre.size() <= 120 && s.description.size() <= 4096 &&
                s.space >= -1 && s.space <= 3 && DayKey(s.broadcastDateKey).size() == 8 &&
                s.startTime.size() <= 32;
        }
        // Day, space, and EIT IDs form the strongest available identity.
        // Fall back to title+time for legacy reservation snapshots with no EIT ID.
        bool SameEpisode_(const ReservationSample& a, const ReservationSample& b) {
            if (a.space != b.space || DayKey(a.broadcastDateKey) != DayKey(b.broadcastDateKey))return false;
            if (a.serviceId && a.eventId && b.serviceId && b.eventId)
                return a.serviceId == b.serviceId && a.eventId == b.eventId;
            return a.title == b.title && a.startTime == b.startTime;
        }
        std::filesystem::path HistoryPath_(const std::filesystem::path& dir) {
            return dir / L"learning_history.tsv";
        }
        // Returns nullopt on corruption, so a bad file can never be overwritten with an empty one.
        std::optional<std::vector<ReservationSample>> ReadHistory_(const std::filesystem::path& dir) {
            const auto path = HistoryPath_(dir);
            std::error_code ec;
            if (!std::filesystem::exists(path, ec) && !ec)return std::vector<ReservationSample>{};
            if (ec || std::filesystem::file_size(path, ec) > kMaxStoreBytes || ec)return std::nullopt;
            std::ifstream input(path, std::ios::binary);
            if (!input)return std::nullopt;
            const std::string raw((std::istreambuf_iterator<char>(input)), {});
            if (!input.eof() && input.bad())return std::nullopt;
            const auto decoded = DecodeText(raw);
            if (decoded.empty())return std::nullopt;
            std::vector<ReservationSample> rows;
            std::size_t pos = 0;
            bool first = true;
            while (pos < decoded.size()) {
                const auto e = decoded.find(L'\n', pos);
                auto line = std::wstring_view(decoded).substr(pos, e == decoded.npos ? decoded.size() - pos : e - pos);
                pos = e == decoded.npos ? decoded.size() : e + 1;
                if (!line.empty() && line.back() == L'\r')line.remove_suffix(1);
                if (first) { if (line != kStoreHeader)return std::nullopt; first = false; continue; }
                if (line.empty())continue;
                const auto cells = SplitTab(line);
                if (cells.size() != 12)return std::nullopt;
                std::array<std::wstring, 12> fields;
                for (std::size_t j = 0; j < 12; ++j) {
                    auto field = UnescapeField_(cells[j]);
                    if (!field)return std::nullopt;
                    fields[j] = std::move(*field);
                }
                ReservationSample s;
                try {
                    s.space = std::stoi(fields[0]);
                    s.serviceId = static_cast<std::uint32_t>(std::stoul(fields[1]));
                    s.eventId = static_cast<std::uint32_t>(std::stoul(fields[2]));
                }
                catch (...) { return std::nullopt; }
                s.broadcastDateKey = std::move(fields[3]);
                s.startTime = std::move(fields[4]);
                s.title = std::move(fields[5]);
                s.genre = std::move(fields[6]);
                s.description = std::move(fields[7]);
                if (fields[8] != L"0" && fields[8] != L"1")return std::nullopt;
                if (fields[9] != L"0" && fields[9] != L"1")return std::nullopt;
                if (fields[10] != L"0" && fields[10] != L"1")return std::nullopt;
                if (fields[11] != L"0" && fields[11] != L"1")return std::nullopt;
                s.autoReserved = fields[8] == L"1";
                s.enabled = fields[9] == L"1";
                s.disabledByUser = fields[10] == L"1";
                s.recordingCompleted = fields[11] == L"1";
                if (!ValidLearned_(s) || rows.size() >= kMaxLearned)return std::nullopt;
                rows.push_back(std::move(s));
            }
            return first ? std::nullopt : std::optional{ std::move(rows) };
        }
        bool AtomicSave_(const std::filesystem::path& dir,
            std::span<const ReservationSample> samples) {
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            if (ec)return false;
            const auto path = HistoryPath_(dir);
            const auto temp = path.wstring() + L".tmp";
            {
                std::ofstream output(std::filesystem::path(temp), std::ios::binary | std::ios::trunc);
                if (!output)return false;
                output << "#EpgProgramHighlights-Learning-v1\n";
                std::size_t written = 0;
                for (const auto& s : samples) {
                    std::wstring line = std::to_wstring(s.space) + L'\t' +
                        std::to_wstring(s.serviceId) + L'\t' + std::to_wstring(s.eventId) + L'\t' +
                        EscapeField_(s.broadcastDateKey) + L'\t' + EscapeField_(s.startTime) + L'\t' +
                        EscapeField_(s.title) + L'\t' + EscapeField_(s.genre) + L'\t' +
                        EscapeField_(s.description) + L'\t' + (s.autoReserved ? L"1" : L"0") + L'\t' +
                        (s.enabled ? L"1" : L"0") + L'\t' + (s.disabledByUser ? L"1" : L"0") + L'\t' +
                        (s.recordingCompleted ? L"1" : L"0") + L'\n';
                    auto bytes = EncodeUtf8_(line);
                    written += bytes.size();
                    if (written > kMaxStoreBytes) { output.close(); std::filesystem::remove(temp, ec); return false; }
                    output.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
                    if (!output) { output.close(); std::filesystem::remove(temp, ec); return false; }
                }
                output.flush();
                if (!output) { output.close(); std::filesystem::remove(temp, ec); return false; }
            }
#ifdef _WIN32
            if (!::MoveFileExW(temp.c_str(), path.c_str(),
                MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                std::filesystem::remove(temp, ec); return false;
            }
#else
            std::filesystem::rename(temp, path, ec);
            if (ec) { std::filesystem::remove(temp, ec); return false; }
#endif
            return true;
        }
        // A snapshot is not an event stream: absence of a row isn't user rejection.
        // Explicit invalidation takes precedence over a prior positive observation.
        bool Merge_(std::vector<ReservationSample>& rows, const ReservationSample& incoming,
            LearningStoreStats* stats,
            const std::optional<std::size_t> existingIndex = std::nullopt,
            bool indexLookupDone = false) {
            if (!ValidLearned_(incoming))return false;
            ReservationSample* matched = nullptr;
            if (indexLookupDone) {
                if (existingIndex && *existingIndex < rows.size())matched = &rows[*existingIndex];
            }
            else {
                for (auto& row : rows)if (SameEpisode_(row, incoming)) {
                    matched = &row; break;
                }
            }
            if (matched) {
                auto& current = *matched;
                const auto before = current;
                if (!incoming.genre.empty())current.genre = incoming.genre;
                if (!incoming.description.empty())current.description = incoming.description;
                if (!incoming.title.empty())current.title = incoming.title;
                if (current.serviceId == 0)current.serviceId = incoming.serviceId;
                if (current.eventId == 0)current.eventId = incoming.eventId;
                if (current.startTime.empty())current.startTime = incoming.startTime;
                // Preserve a known manual reservation when an auto-generated entry is seen.
                current.autoReserved = current.autoReserved && incoming.autoReserved;
                if (incoming.disabledByUser) { current.disabledByUser = true; current.enabled = false; }
                else if (incoming.enabled) {
                    // The current reservation snapshot explicitly says this entry
                    // is enabled; re-enable the exact episode, never its series.
                    current.enabled = true;
                    current.disabledByUser = false;
                }
                // Snapshot rows without explicit disable cannot clear a user exclusion.
                if (incoming.recordingCompleted)current.recordingCompleted = true;
                const bool modified = current.title != before.title || current.genre != before.genre ||
                    current.description != before.description || current.serviceId != before.serviceId ||
                    current.eventId != before.eventId || current.startTime != before.startTime ||
                    current.autoReserved != before.autoReserved || current.enabled != before.enabled ||
                    current.disabledByUser != before.disabledByUser ||
                    current.recordingCompleted != before.recordingCompleted;
                if (modified && stats)++stats->updatedEpisodes;
                return modified;
            }
            if (rows.size() >= kMaxLearned)return false;
            rows.push_back(incoming);
            if (stats)++stats->addedEpisodes;
            return true;
        }
    }

    bool ImportReservationSnapshot(const std::filesystem::path& storeDirectory,
        const std::filesystem::path& reservationViewPath,
        LearningStoreStats* stats) {
        if (stats)*stats = {};
        try {
            const auto fresh = ReadReservationSamples_(reservationViewPath);
            if (!fresh)return false;
            std::scoped_lock lock(LearningMutex_());
            auto existing = ReadHistory_(storeDirectory);
            if (!existing)return false;
            LearningStoreStats counts{};
            bool changed = false;
            using StrongKey = std::tuple<int, std::wstring, std::uint32_t, std::uint32_t>;
            using WeakKey = std::tuple<int, std::wstring, std::wstring, std::wstring>;
            std::map<StrongKey, std::size_t> strong;
            std::map<WeakKey, std::size_t> weakAll, weakLegacy;
            const auto strongKey = [](const ReservationSample& row) {
                return StrongKey{ row.space,DayKey(row.broadcastDateKey),row.serviceId,row.eventId };
                };
            const auto weakKey = [](const ReservationSample& row) {
                return WeakKey{ row.space,DayKey(row.broadcastDateKey),row.title,row.startTime };
                };
            const auto addIndex = [&](const ReservationSample& row, std::size_t index) {
                if (row.serviceId && row.eventId)strong.try_emplace(strongKey(row), index);
                else weakLegacy.try_emplace(weakKey(row), index);
                weakAll.try_emplace(weakKey(row), index);
                };
            for (std::size_t i = 0; i < existing->size(); ++i)addIndex((*existing)[i], i);
            for (const auto& row : *fresh) {
                if (!ValidLearned_(row))continue;
                std::optional<std::size_t> found;
                if (row.serviceId && row.eventId) {
                    if (const auto it = strong.find(strongKey(row)); it != strong.end())found = it->second;
                    else if (const auto it = weakLegacy.find(weakKey(row)); it != weakLegacy.end())found = it->second;
                }
                else if (const auto it = weakAll.find(weakKey(row)); it != weakAll.end())found = it->second;
                const auto oldSize = existing->size();
                changed = Merge_(*existing, row, &counts, found, true) || changed;
                if (existing->size() != oldSize)addIndex(existing->back(), existing->size() - 1);
                else if (found)addIndex((*existing)[*found], *found);
            }
            counts.storedEpisodes = existing->size();
            if (changed && !AtomicSave_(storeDirectory, *existing))return false;
            if (stats)*stats = counts;
            return true;
        }
        catch (...) { return false; }
    }

    bool RecordLearningEvent(const std::filesystem::path& storeDirectory,
        const LearningEvent& event) {
        try {
            auto sample = event.sample;
            if (!ValidLearned_(sample))return false;
            switch (event.action) {
            case LearningAction::ManualReservation:sample.autoReserved = false; sample.enabled = true; sample.disabledByUser = false; break;
            case LearningAction::AutomaticReservation:sample.autoReserved = true; sample.enabled = true; sample.disabledByUser = false; break;
            case LearningAction::RecordingCompleted:sample.recordingCompleted = true; sample.enabled = true; break;
            case LearningAction::UserDisabledEpisode:sample.disabledByUser = true; sample.enabled = false; break;
            case LearningAction::UserReenabledEpisode:sample.disabledByUser = false; sample.enabled = true; break;
            }
            std::scoped_lock lock(LearningMutex_());
            auto existing = ReadHistory_(storeDirectory);
            if (!existing)return false;
            if (event.action == LearningAction::RecordingCompleted ||
                event.action == LearningAction::UserDisabledEpisode ||
                event.action == LearningAction::UserReenabledEpisode) {
                for (const auto& row : *existing)if (SameEpisode_(row, sample)) {
                    sample.autoReserved = row.autoReserved;
                    break;
                }
            }
            const bool changed = Merge_(*existing, sample, nullptr);
            // Only an explicit user action may clear an existing exclusion.
            if (event.action == LearningAction::UserReenabledEpisode ||
                event.action == LearningAction::ManualReservation) {
                for (auto& current : *existing)if (SameEpisode_(current, sample)) {
                    if (current.disabledByUser || !current.enabled) {
                        current.disabledByUser = false; current.enabled = true;
                        return AtomicSave_(storeDirectory, *existing);
                    }
                    break;
                }
            }
            return !changed || AtomicSave_(storeDirectory, *existing);
        }
        catch (...) { return false; }
    }

    UserPreferenceProfile LoadLearningProfile(const std::filesystem::path& storeDirectory) {
        try {
            std::scoped_lock lock(LearningMutex_());
            const auto history = ReadHistory_(storeDirectory);
            return history ? AnalyzeHistory(*history) : UserPreferenceProfile{};
        }
        catch (...) { return {}; }
    }

    namespace {
        using SuggestionKey = std::tuple<int, std::uint32_t, std::uint32_t, std::wstring, std::wstring>;
        SuggestionKey MakeKey(int space, std::uint32_t sid, std::uint32_t eid,
            const std::wstring& date, const std::wstring& time) {
            return { space,sid,eid,date,time };
        }
        int ScorePreference(const Program& p, const UserPreferenceProfile& profile, std::wstring& reason) {
            int bonus = 0;
            const auto genre = GenreKey(p.genre);
            for (const auto& pref : profile.genres) {
                if (!genre.empty() && pref.key == genre) {
                    bonus += (std::min)(40, static_cast<int>(std::round(pref.weight * 7)));
                    reason = L"genre"; break;
                }
            }
            int bestPersonScore = 0;
            for (const auto& actor : ExtractPerformers(p.description)) {
                for (const auto& pref : profile.performers)if (actor == pref.key) {
                    bestPersonScore = (std::max)(bestPersonScore,
                        (std::min)(50, static_cast<int>(std::round(pref.weight * 12)))); break;
                }
            }
            if (bestPersonScore) {
                bonus += bestPersonScore;
                reason += reason.empty() ? L"performer" : L"+performer";
            }
            const auto series = GetSeriesId(p.title);
            int seriesBonus = 0;
            if (!series.exact.empty()) {
                for (const auto& pref : profile.series)if (pref.key == series.exact) {
                    seriesBonus = (std::min)(60, static_cast<int>(std::round(pref.weight * 8)));
                    break;
                }
                if (seriesBonus == 0 && series.hasSeason) {
                    // A past first season may be stored without any season suffix.
                    for (const auto& pref : profile.series)if (pref.key == series.family) {
                        seriesBonus = (std::min)(20, static_cast<int>(std::round(pref.weight * 3)));
                        break;
                    }
                    if (seriesBonus == 0)for (const auto& pref : profile.seriesFamilies)if (pref.key == series.family) {
                        seriesBonus = (std::min)(20, static_cast<int>(std::round(pref.weight * 3)));
                        break;
                    }
                }
            }
            if (seriesBonus) {
                bonus += seriesBonus;
                reason += reason.empty() ? L"series" : L"+series";
            }
            return bonus;
        }
        int RuleScore(const Program& p, const UserPreferenceProfile& profile, std::wstring& reason) {
            return BaseScore(p, NewMarker(p), FinalMarker(p)) + ScorePreference(p, profile, reason);
        }
        std::vector<Finding> ClassifyCore(
            std::span<const Program> programs, const UserPreferenceProfile& profile,
            std::span<const AiScoreSuggestion> suggestions, std::size_t maxPerCategory) {
            std::map<SuggestionKey, int> ai;
            for (const auto& suggestion : suggestions) {
                if (suggestion.serviceId == 0 || suggestion.eventId == 0 || suggestion.date.size() != 8)continue;
                const auto key = MakeKey(suggestion.space, suggestion.serviceId, suggestion.eventId,
                    suggestion.date, suggestion.time);
                ai.try_emplace(key, (std::clamp)(suggestion.scoreDelta, -20, 20));
            }
            std::map<Key, const Program*> representative;
            for (const auto& p : programs) {
                if (p.title.empty() || p.broadcastDateKey.size() != 8)continue;
                Key key{ p.space,p.broadcastDateKey,p.startTime,p.title };
                auto [it, added] = representative.try_emplace(std::move(key), &p);
                if (!added && p.serviceId != 0 && (it->second->serviceId == 0 || p.serviceId < it->second->serviceId))
                    it->second = &p;
            }
            std::array<std::vector<Finding>, 3> groups;
            for (const auto& [key, ptr] : representative) {
                const auto& p = *ptr;
                const bool isNew = NewMarker(p), isFinal = FinalMarker(p);
                std::wstring reason;
                const int ruleScore = RuleScore(p, profile, reason);
                int score = ruleScore;
                // AI cannot change objective new/finale categories or undo user exclusions.
                if (!IsExcluded(p, profile)) {
                    const auto it = ai.find(MakeKey(p.space, p.serviceId, p.eventId,
                        p.broadcastDateKey, p.startTime));
                    if (it != ai.end()) {
                        score += it->second;
                        if (it->second != 0)reason += reason.empty() ? L"ai" : L"+ai";
                    }
                    if (score >= 12)groups[0].push_back({ p,Kind::Recommended,score,isNew || isFinal,reason });
                }
                if (isNew)groups[1].push_back({ p,Kind::NewProgram,ruleScore,true,{} });
                if (isFinal)groups[2].push_back({ p,Kind::Finale,ruleScore,true,{} });
            }
            for (auto& group : groups) {
                std::stable_sort(group.begin(), group.end(), [](const Finding& a, const Finding& b) {
                    if (a.score != b.score)return a.score > b.score;
                    return std::tie(a.program.broadcastDateKey, a.program.startTime, a.program.serviceId) <
                        std::tie(b.program.broadcastDateKey, b.program.startTime, b.program.serviceId);
                    });
                if (group.size() > maxPerCategory)group.resize(maxPerCategory);
            }
            std::vector<Finding> result;
            for (auto& group : groups)for (auto& item : group)result.push_back(std::move(item));
            return result;
        }
    }
    std::vector<SeriesTracking> BuildSeriesTracking(
        std::span<const Program> programs,
        const UserPreferenceProfile& profile, std::size_t maxSeries) {
        std::vector<SeriesTracking> results;
        if (maxSeries == 0) return results;
        // The same series identity function used for preference scoring is reused
        // here: no second parser, fuzzy prefix matching, or reservation mutations.
        std::map<std::wstring, SeriesTracking> tracked;
        for (const auto& pref : profile.series) {
            if (pref.key.empty() || pref.samples < 2) continue;
            auto& row = tracked[pref.key];
            row.seriesKey = pref.key;
            row.historySamples = pref.samples;
            row.preferenceWeight = pref.weight;
        }
        // Only season-specific series already evidenced in history are tracked.
        // A season candidate can be related via its family name, but does not
        // automatically become a new, independently learned preference.
        for (const auto& p : programs) {
            if (p.title.empty() || p.broadcastDateKey.size() != 8) continue;
            const auto id = GetSeriesId(p.title);
            if (id.exact.empty()) continue;
            auto it = tracked.find(id.exact);
            bool related = false;
            if (it == tracked.end() && id.hasSeason && id.family != id.exact) {
                it = tracked.find(id.family);
                related = (it != tracked.end());
            }
            if (it == tracked.end()) continue;
            auto& row = it->second;
            const bool excluded = IsExcluded(p, profile);
            const auto earlier = [&] {
                return std::tie(p.broadcastDateKey, p.startTime, p.serviceId, p.eventId) <
                    std::tie(row.upcoming.broadcastDateKey, row.upcoming.startTime,
                        row.upcoming.serviceId, row.upcoming.eventId);
                };
            // Prefer a non-excluded upcoming slot; otherwise show excluded status
            // so a disabled episode isn't mislabeled as a missed reservation.
            if (!row.hasUpcoming || (row.excludedEpisode && !excluded) ||
                (row.excludedEpisode == excluded && earlier())) {
                row.upcoming = p;
                row.hasUpcoming = true;
                row.relatedSeason = related;
                row.excludedEpisode = excluded;
            }
        }
        for (auto& [key, row] : tracked) results.push_back(std::move(row));
        std::stable_sort(results.begin(), results.end(),
            [](const SeriesTracking& a, const SeriesTracking& b) {
                if (a.hasUpcoming != b.hasUpcoming) return a.hasUpcoming;
                if (a.hasUpcoming && b.hasUpcoming) {
                    const auto da = std::tie(a.upcoming.broadcastDateKey, a.upcoming.startTime);
                    const auto db = std::tie(b.upcoming.broadcastDateKey, b.upcoming.startTime);
                    if (da != db) return da < db;
                }
                if (a.preferenceWeight != b.preferenceWeight)
                    return a.preferenceWeight > b.preferenceWeight;
                return a.seriesKey < b.seriesKey;
            });
        if (results.size() > maxSeries) results.resize(maxSeries);
        return results;
    }

    std::vector<AiCandidate> BuildAiCandidates(std::span<const Program> programs,
        const UserPreferenceProfile& profile) {
        std::vector<AiCandidate> candidates;
        for (const auto& p : programs) {
            if (p.title.empty() || p.broadcastDateKey.size() != 8 || IsExcluded(p, profile))continue;
            std::wstring reason;
            candidates.push_back({ p.space,p.serviceId,p.eventId,p.broadcastDateKey,
                                  p.startTime,p.title,p.genre,RuleScore(p,profile,reason) });
        }
        return candidates;
    }
    std::vector<Finding> ClassifyWithAiSuggestions(
        std::span<const Program> programs, const UserPreferenceProfile& profile,
        std::span<const AiScoreSuggestion> suggestions, std::size_t maxPerCategory) {
        return ClassifyCore(programs, profile, suggestions, maxPerCategory);
    }
    std::vector<Finding> ClassifyPersonalized(std::span<const Program> programs,
        const UserPreferenceProfile& profile,
        std::size_t maxPerCategory) {
        return ClassifyCore(programs, profile, {}, maxPerCategory);
    }
    std::vector<Finding> Classify(std::span<const Program> programs, std::size_t maxPerCategory) {
        return ClassifyPersonalized(programs, {}, maxPerCategory);
    }
}

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "EpgHtmlSlim.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <sstream>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace EpgHtmlSlim
{
    namespace
    {
        using Path = std::filesystem::path;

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

        bool WriteAtomically(const Path& path, const std::string& contents)
        {
            // 生成中のファイルをブラウザが途中読込しないよう一時ファイルから置換。
            const Path tmp = path.wstring() + L".tmp";
            {
                std::ofstream stream(tmp, std::ios::binary | std::ios::trunc);
                if (!stream) return false;
                stream.write(contents.data(), static_cast<std::streamsize>(contents.size()));
                stream.flush();
                if (!stream.good()) return false;
            }
            std::error_code ec;
            std::filesystem::rename(tmp, path, ec);
            if (!ec) return true;
            // Windows では既存ファイルに対する rename が失敗するため置換を試行する。
            std::filesystem::remove(path, ec);
            ec.clear();
            std::filesystem::rename(tmp, path, ec);
            if (!ec) return true;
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

        int Minute(int value)
        {
            if (value < 0) return -1;
            return value % 1440;
        }

        std::string Clock(int value)
        {
            if (value < 0) return "--:--";
            const int minute = Minute(value);
            std::string s(5, '0');
            s[0] = static_cast<char>('0' + minute / 600);
            s[1] = static_cast<char>('0' + minute / 60 % 10);
            s[3] = static_cast<char>('0' + minute % 60 / 10);
            s[4] = static_cast<char>('0' + minute % 10);
            s[2] = ':';
            return s;
        }

        std::string JsonForDay(const std::vector<const ProgramEntry*>& entries)
        {
            std::ostringstream out;
            out << "[\n";
            for (std::size_t i = 0; i < entries.size(); ++i) {
                const ProgramEntry& p = *entries[i];
                if (i != 0) out << ",\n";
                out << "{\"sid\":" << p.serviceId << ",\"eid\":" << p.eventId;
                out << ",\"startMinute\":" << p.startMinutesOfDay;
                out << ",\"endMinute\":" << p.endMinutesOfDay;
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

        std::string BuildIndex(std::wstring_view title, int space)
        {
            std::ostringstream out;
            out << "<!doctype html>\n<html lang=\"ja\"><head><meta charset=\"utf-8\">\n";
            out << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\n";
            out << "<title>" << EscapeHtml(Utf8(title)) << "</title>\n";
            out << "<link rel=\"stylesheet\" href=\"epg_slim.css\">\n";
            out << "<script defer src=\"epg_slim.js\"></script></head><body>\n";
            out << "<header class=\"slim-header\"><button id=\"menuToggle\" type=\"button\" aria-expanded=\"false\" aria-controls=\"slimMenu\" aria-label=\"メニューを開く\">☰</button>";
            out << "<strong>" << EscapeHtml(Utf8(title)) << "</strong><span id=\"currentStatus\">番組表</span></header>\n";
            out << "<nav id=\"slimMenu\" class=\"slim-menu\" hidden aria-label=\"機能メニュー\">";
            out << "<div class=\"slim-menu-grid\"><button class=\"slim-nav\" type=\"button\" data-view=\"guide\">番組表</button>";
            out << "<button class=\"slim-nav\" type=\"button\" data-view=\"list\">番組一覧</button>";
            out << "<a href=\"../index.html\">Lite版に戻る</a></div>";
            out << "<div class=\"slim-menu-controls\"><label>放送日 <select id=\"dateSelect\"></select></label>";
            out << "<label>放送局 <select id=\"serviceSelect\"><option value=\"all\">全局</option></select></label>";
            out << "<label>時間帯 <select id=\"blockSelect\"><option value=\"all\">全時間帯</option>";
            out << "<option value=\"b04\">04～10時</option><option value=\"b10\">10～16時</option>";
            out << "<option value=\"b16\">16～22時</option><option value=\"b22\">22～翌04時</option></select></label></div>";
            out << "</nav><main id=\"slimMain\"><div class=\"slim-toolbar\">";
            out << "<button type=\"button\" id=\"prevDay\" aria-label=\"前の日\">‹</button>";
            out << "<span id=\"dayLabel\">データ読込中</span>";
            out << "<button type=\"button\" id=\"nextDay\" aria-label=\"次の日\">›</button>";
            out << "<button type=\"button\" id=\"refreshBtn\">再読込</button></div>";
            out << "<div id=\"slimMessage\" role=\"status\"></div><section id=\"programHost\" aria-label=\"番組表\"></section></main>";
            out << "<script>window.EPG_SLIM_SPACE=" << space << ";</script></body></html>\n";
            return out.str();
        }

        std::string BuildCss()
        {
            // 複数の小さなリテラルに分割。MSVC C2026 回避。
            std::string css;
            css += ":root{color-scheme:dark;--bg:#0f131a;--panel:#18212d;--line:#354255;--fg:#e9f0fa;--sub:#b4c0d0;}\n";
            css += "*{box-sizing:border-box}html{scroll-behavior:smooth}body{margin:0;background:var(--bg);color:var(--fg);font-family:'Yu Gothic UI',Meiryo,sans-serif;}\n";
            css += "button,select{font:inherit;color:inherit}button,select,.slim-menu a{border:1px solid #52627a;border-radius:8px;background:#233149;padding:9px 12px;min-height:42px;}\n";
            css += "button{cursor:pointer}button:focus-visible,a:focus-visible,select:focus-visible{outline:2px solid #8bc6ff;outline-offset:2px;}\n";
            css += ".slim-header{position:sticky;top:0;z-index:20;display:flex;gap:12px;align-items:center;padding:8px 12px;background:#111924;border-bottom:1px solid var(--line);min-height:58px;}\n";
            css += ".slim-header strong{font-size:17px}.slim-header span{margin-left:auto;font-size:12px;color:var(--sub);min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;}\n";
            css += ".slim-menu{position:sticky;top:58px;z-index:19;padding:12px;background:#172232;border-bottom:1px solid var(--line);max-height:calc(100dvh - 58px);overflow:auto;}\n";
            css += ".slim-menu[hidden]{display:none!important}.slim-menu-grid{display:flex;flex-wrap:wrap;gap:8px}.slim-menu a{text-decoration:none;display:inline-flex;align-items:center;}\n";
            css += ".slim-menu-controls{display:grid;grid-template-columns:repeat(3,minmax(0,1fr));gap:10px;margin-top:12px}.slim-menu-controls label{display:flex;flex-direction:column;gap:5px;font-size:13px;}\n";
            css += "main{width:min(100%,1400px);margin:0 auto;padding:10px 12px 28px}.slim-toolbar{display:flex;align-items:center;gap:8px;margin:4px 0 12px;flex-wrap:wrap;}\n";
            css += "#dayLabel{font-weight:700;flex:1;text-align:center;min-width:130px}#slimMessage{font-size:13px;color:var(--sub)}#slimMessage:empty{display:none;}\n";
            css += ".slim-program-list{display:grid;grid-template-columns:repeat(auto-fit,minmax(min(100%,320px),1fr));gap:10px}.slim-station{min-width:0;}\n";
            css += ".slim-station h2{position:sticky;top:58px;background:#1c2b3e;padding:10px;margin:0 0 8px;border:1px solid var(--line);font-size:15px;z-index:2;}\n";
            css += ".slim-card{background:var(--panel);border:1px solid var(--line);border-radius:9px;margin:0 0 7px;padding:10px;overflow-wrap:anywhere;}\n";
            css += ".slim-card time{font-size:12px;color:#c6d9f6;font-variant-numeric:tabular-nums}.slim-card h3{font-size:14px;line-height:1.48;margin:5px 0;white-space:normal;}\n";
            css += ".slim-card details{font-size:12px;color:var(--sub);margin-top:6px}.slim-card summary{cursor:pointer;min-height:28px;padding-top:5px}.slim-card p{white-space:pre-wrap;line-height:1.55;}\n";
            css += ".slim-list .slim-card{display:grid;grid-template-columns:minmax(90px,130px) minmax(0,1fr);gap:9px;align-items:start}.slim-list .slim-card h3{margin:0;}\n";
            css += "@media(max-width:700px){.slim-menu-controls{grid-template-columns:1fr}.slim-program-list{display:block}.slim-station h2{top:58px}.slim-list .slim-card{display:block}.slim-header strong{font-size:15px;}main{padding:8px;} }\n";
            css += "@media(prefers-reduced-motion:reduce){html{scroll-behavior:auto}}\n";
            return css;
        }

        std::string BuildJs()
        {
            std::string js;
            auto line = [&](const char* s) { js += s; js += '\n'; };
            line("'use strict';");
            line("(()=>{");
            line("const $=id=>document.getElementById(id);");
            line("const state={days:[],day:0,view:'guide',service:'all',block:'all',rows:[],serial:0};");
            line("const msg=s=>{$('slimMessage').textContent=s||'';};");
            line("const keyOf=r=>String(r.service||('SID '+r.sid));");
            line("function minute(v){return Number.isInteger(v)&&v>=0?v%1440:-1;}");
            line("function clock(v){const m=minute(v);return m<0?'--:--':String(Math.floor(m/60)).padStart(2,'0')+':'+String(m%60).padStart(2,'0');}");
            line("function timeText(r){return (r.startTime?String(r.startTime).slice(0,5):clock(r.startMinute))+'～'+(r.endTime?String(r.endTime).slice(0,5):clock(r.endMinute));}");
            line("function normalizedStart(r){const m=minute(r.startMinute);return m>=0&&m<240?m+1440:m;}");
            line("function matchesBlock(r){if(state.block==='all')return true;const b=normalizedStart(r);let e=minute(r.endMinute);if(b<0)return true;if(e<0)e=b+1;else{if(e<240)e+=1440;if(e<=b)e+=1440;}const span={b04:[240,600],b10:[600,960],b16:[960,1320],b22:[1320,1680]}[state.block];return !span||b<span[1]&&span[0]<e;}");
            line("function el(tag,cls,content){const n=document.createElement(tag);if(cls)n.className=cls;if(content!=null)n.textContent=content;return n;}");
            line("function card(r){const a=el('article','slim-card');const t=el('time','',timeText(r));a.appendChild(t);a.appendChild(el('h3','',r.title||'(タイトルなし)'));const detail=el('details');detail.appendChild(el('summary','','番組詳細'));detail.appendChild(el('p','',r.description||'概要なし'));detail.appendChild(el('p','',r.genre||''));a.appendChild(detail);return a;}");
            line("function render(){const host=$('programHost');host.replaceChildren();const rows=state.rows.filter(r=>matchesBlock(r)&&(state.service==='all'||keyOf(r)===state.service));if(!rows.length){msg('この条件で表示できる番組はありません');return;}msg('');rows.sort((a,b)=>normalizedStart(a)-normalizedStart(b)||keyOf(a).localeCompare(keyOf(b),'ja'));if(state.view==='list'){const wrap=el('div','slim-list');for(const r of rows){const item=card(r);item.insertBefore(el('strong','',keyOf(r)+' '),item.firstChild);wrap.appendChild(item);}host.appendChild(wrap);return;}const map=new Map();for(const r of rows){const k=keyOf(r);if(!map.has(k))map.set(k,[]);map.get(k).push(r);}const wrap=el('div','slim-program-list');for(const [station,items] of map){const sec=el('section','slim-station');sec.appendChild(el('h2','',station));for(const r of items)sec.appendChild(card(r));wrap.appendChild(sec);}host.appendChild(wrap);}");
            line("function renderServiceSelect(){const select=$('serviceSelect');const old=state.service;select.replaceChildren(new Option('全局','all'));for(const service of [...new Set(state.rows.map(keyOf))].sort((a,b)=>a.localeCompare(b,'ja')))select.add(new Option(service,service));if([...select.options].some(o=>o.value===old))select.value=old;else{state.service='all';select.value='all';}}");
            line("async function loadDay(){const day=state.days[state.day];if(!day)return;const serial=++state.serial;$('dayLabel').textContent=day.label||day.key;msg('番組データを読み込み中…');try{const response=await fetch(day.url,{cache:'no-store',credentials:'same-origin'});if(!response.ok)throw Error('HTTP '+response.status);const rows=await response.json();if(serial!==state.serial)return;if(!Array.isArray(rows))throw Error('データ形式が不正です');state.rows=rows;renderServiceSelect();render();}catch(e){if(serial!==state.serial)return;state.rows=[];$('programHost').replaceChildren();msg('番組データの読込失敗: '+String(e.message||e));}}");
            line("function switchDay(step){state.day=(state.day+step+state.days.length)%state.days.length;$('dateSelect').value=String(state.day);loadDay();}");
            line("$('menuToggle').addEventListener('click',()=>{const menu=$('slimMenu');menu.hidden=!menu.hidden;$('menuToggle').setAttribute('aria-expanded',String(!menu.hidden));$('menuToggle').setAttribute('aria-label',menu.hidden?'メニューを開く':'メニューを閉じる');});");
            line("document.querySelectorAll('[data-view]').forEach(b=>b.addEventListener('click',()=>{state.view=b.dataset.view;$('currentStatus').textContent=state.view==='guide'?'番組表':'番組一覧';$('slimMenu').hidden=true;$('menuToggle').setAttribute('aria-expanded','false');render();}));");
            line("$('dateSelect').addEventListener('change',e=>{state.day=Number(e.target.value)||0;loadDay();});");
            line("$('serviceSelect').addEventListener('change',e=>{state.service=e.target.value;render();});");
            line("$('blockSelect').addEventListener('change',e=>{state.block=e.target.value;render();});");
            line("$('prevDay').addEventListener('click',()=>switchDay(-1));$('nextDay').addEventListener('click',()=>switchDay(1));$('refreshBtn').addEventListener('click',loadDay);");
            line("async function init(){try{const response=await fetch('manifest.json',{cache:'no-store'});if(!response.ok)throw Error('HTTP '+response.status);const manifest=await response.json();state.days=Array.isArray(manifest.days)?manifest.days:[];state.days.forEach((d,i)=>$('dateSelect').add(new Option(d.label||d.key,String(i))));if(!state.days.length){msg('番組データがありません');return;}await loadDay();}catch(e){msg('マニフェスト読込失敗: '+String(e.message||e));}}");
            line("init();");
            line("})();");
            return js;
        }

        bool Publish(const Path& dir, std::wstring_view name, const std::string& bytes, Result& result)
        {
            const Path path = dir / std::wstring(name);
            if (!WriteAtomically(path, bytes)) {
                result.errorMessage = L"ファイル書込失敗: " + path.wstring();
                return false;
            }
            result.generatedFiles.push_back(path.wstring());
            return true;
        }
    }

    bool Generate(const Context& ctx, Result* outResult)
    {
        Result result{};
        auto finish = [&](bool ok) {
            result.success = ok;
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

            // Lite と同じく入力の寿命から完全に切り離してから処理する。
            SharedData detached = *ctx.sharedData;
            if (ctx.releaseInputResources && !ctx.releaseInputResources()) {
                result.errorMessage = L"入力資源の解放コールバックが失敗しました";
                return finish(false);
            }

            const Path dir = (ctx.outputDir / L"slim").lexically_normal();
            std::error_code ec;
            std::filesystem::create_directories(dir, ec);
            if (ec) {
                result.errorMessage = L"出力先ディレクトリを作成できません";
                return finish(false);
            }

            // 放送日で分割して必要な日のデータだけ読み込む。
            std::map<std::wstring, std::vector<const ProgramEntry*>> byDay;
            for (const ProgramEntry& p : detached.entries) {
                if (p.space != ctx.space || p.title.empty()) continue;
                if (p.isPast) {
                    if (ctx.pastKeepDays >= 0 && p.dayIndex < -ctx.pastKeepDays) continue;
                }
                else {
                    if (p.dayIndex < 0 || (ctx.futureDays > 0 && p.dayIndex >= ctx.futureDays)) continue;
                }
                const std::wstring key = DateKey(p);
                if (key.empty()) continue;
                byDay[key].push_back(&p);
            }
            std::ostringstream manifest;
            manifest << "{\"space\":" << ctx.space << ",\"days\":[";
            bool first = true;
            for (const auto& [day, rows] : byDay) {
                const std::wstring filename = L"programs_" + day + L".json";
                if (!Publish(dir, filename, JsonForDay(rows), result)) return finish(false);
                if (!first) manifest << ',';
                first = false;
                const std::wstring label = day.substr(0, 4) + L"/" + day.substr(4, 2) + L"/" + day.substr(6, 2);
                manifest << "{\"key\":"; AppendString(manifest, day);
                manifest << ",\"label\":"; AppendString(manifest, label);
                manifest << ",\"url\":"; AppendString(manifest, filename);
                manifest << '}';
            }
            manifest << "]}\n";
            if (!Publish(dir, L"manifest.json", manifest.str(), result)) return finish(false);
            if (!Publish(dir, L"epg_slim.css", BuildCss(), result)) return finish(false);
            if (!Publish(dir, L"epg_slim.js", BuildJs(), result)) return finish(false);
            if (!Publish(dir, L"index.html", BuildIndex(ctx.title, ctx.space), result)) return finish(false);
            result.indexPath = (dir / L"index.html").wstring();
            return finish(true);
        }
        catch (const std::exception&) {
            result.errorMessage = L"Slim生成処理で標準例外が発生しました";
        }
        catch (...) {
            result.errorMessage = L"Slim生成処理で例外が発生しました";
        }
        return finish(false);
    }
}

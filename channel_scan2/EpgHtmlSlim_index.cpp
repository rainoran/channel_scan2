#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "EpgHtmlSlim_index.hpp"
#include "EpgHtmlSlim_Common.hpp"
#include "EpgHtmlSlim_Timetable.hpp"
#include "EpgHtmlSlim_Navigation.hpp"

#include <sstream>
#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

namespace EpgHtmlSlim::Index
{
    std::string BuildHtml(std::wstring_view title, int space)
    {
        const auto buildToken = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::system_clock::now().time_since_epoch()).count();
        std::ostringstream out;
        out << "\xEF\xBB\xBF"; // UTF-8 BOM: HTML only
        out << "<!doctype html>\n<html lang=\"ja\"><head><meta charset=\"utf-8\">\n";
        out << "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">\n";
        out << "<meta name=\"generator\" content=\"EpgHtmlSlim\">\n";
        out << "<!-- TSCEPG_SLIM_INDEX_V1 -->\n";
        out << "<title>" << Common::EscapeHtml(Common::Utf8(title)) << "</title>\n";
        out << "<link rel=\"stylesheet\" href=\"slim/epg_slim.css?v=" << buildToken << "\">\n";
        out << "<script defer src=\"slim/epg_slim_reservation_switch.js?v=" << buildToken << "\"></script>\n";
        out << "<script defer src=\"slim/epg_slim.js?v=" << buildToken << "\"></script></head><body>\n";
        out << Navigation::BuildHtml(title);
        out << "<div id=\"slimMessage\" role=\"status\">&#35501;&#36796;&#20013;...</div><section id=\"programHost\" aria-label=\"&#30058;&#32068;&#34920;\"></section></main>";
        out << "<script>window.EPG_SLIM_SPACE=" << space << ";</script></body></html>\n";
        return out.str();
    }

    std::string BuildCss()
    {
        // 複数の小さなリテラルに分割。MSVC C2026 回避。
        std::string css;
        css += ":root{color-scheme:dark;--bg:#0f131a;--panel:#18212d;--line:#354255;--fg:#e9f0fa;--sub:#b4c0d0;}\n";
        css += "*{box-sizing:border-box}html{scroll-behavior:smooth}body{margin:0;background:var(--bg);color:var(--fg);font-family:'Yu Gothic UI',Meiryo,sans-serif;}\n";
        css += Navigation::BuildCss();
        css += "main{width:min(100%,1400px);margin:0 auto;padding:10px 12px 28px}\n";
        css += "#slimMessage{font-size:13px;color:var(--sub)}#slimMessage:empty{display:none}\n";
        css += Timetable::BuildCss();
        css += "main#slimMain{width:100%;max-width:none;}#programHost{width:100%;min-width:0;}\n";
        return css;
    }

    std::string BuildJs()
    {
        std::string js;
        auto line = [&](const char* s) { js += s; js += '\n'; };
        line("'use strict';");
        line("(()=>{");
        line("window.addEventListener('error',e=>{const el=document.getElementById('slimMessage');if(el)el.textContent='Slim JavaScript error: '+String(e.message||'unknown');});");
        line("window.addEventListener('unhandledrejection',e=>{const el=document.getElementById('slimMessage');if(el)el.textContent='Slim load error: '+String(e.reason||'unknown');});");
        line("const $=id=>document.getElementById(id);");
        line("const slimSpace=Number(window.EPG_SLIM_SPACE)||0;");
        line("const slimDataBase=slimSpace===0?'slim/':'slim/space'+slimSpace+'/';");
        line("const slimSubchannelsKey='tscepg.slim.subchannels.space'+String(Number(window.EPG_SLIM_SPACE)||0);");
        line("function slimStoredSubchannels(){try{return localStorage.getItem(slimSubchannelsKey)==='hide'?'hide':'show';}catch(_){return 'show';}}");
        // Restore display preferences without changing the original day-data loader.
        line("const slimPrefsKey='tscepg.slim.filters.v2.space'+String(Number(window.EPG_SLIM_SPACE)||0);");
        line("function slimReadPrefs(){try{const v=JSON.parse(localStorage.getItem(slimPrefsKey)||'{}');return v&&typeof v==='object'&&!Array.isArray(v)?v:{};}catch(_){return {};}}");
        line("const slimPrefs=slimReadPrefs();");
        line("const state={days:[],day:0,view:'guide',service:'all',span:'24',genre:'all',subchannels:slimStoredSubchannels(),rows:[],serial:0};");
        line("function slimSavePrefs(){try{const d=state.days[state.day];localStorage.setItem(slimPrefsKey,JSON.stringify({dayKey:d?String(d.key||''):'',view:state.view,service:state.service,span:state.span,genre:state.genre}));}catch(_){}}");
        line("function slimRestorePrefs(){state.view=slimPrefs.view==='list'?'list':'guide';state.span=['24','12a','12b'].includes(slimPrefs.span)?slimPrefs.span:'24';state.service=typeof slimPrefs.service==='string'&&slimPrefs.service.length<256?slimPrefs.service:'all';state.genre=typeof slimPrefs.genre==='string'&&slimPrefs.genre.length<128?slimPrefs.genre:'all';const span=$('spanSelect');if(span)span.value=state.span;const status=$('currentStatus');if(status)status.textContent=state.view==='guide'?'\\u756A\\u7D44\\u8868':'\\u756A\\u7D44\\u4E00\\u89A7';}");

        line("const msg=s=>{$('slimMessage').textContent=s||'';};");
        Timetable::AppendJs(js);
        line("function renderServiceSelect(){const select=$('serviceSelect');const old=state.service;select.replaceChildren(new Option('\\u5168\\u5C40','all'));const stations=new Map();for(const row of state.rows){const key=keyOf(row);if(!stations.has(key))stations.set(key,stationLabel(row));}for(const [key,label] of [...stations.entries()].sort((a,b)=>a[1].localeCompare(b[1],'ja')))select.add(new Option(label,key));if([...select.options].some(o=>o.value===old))select.value=old;else{state.service='all';select.value='all';slimSavePrefs();}}");
        line("const slimGenreNames=new Map([['news','\\u30cb\\u30e5\\u30fc\\u30b9\\u30fb\\u5831\\u9053'],['sports','\\u30b9\\u30dd\\u30fc\\u30c4'],['info','\\u60c5\\u5831\\u30fb\\u30ef\\u30a4\\u30c9\\u30b7\\u30e7\\u30fc'],['drama','\\u30c9\\u30e9\\u30de'],['music','\\u97f3\\u697d'],['variety','\\u30d0\\u30e9\\u30a8\\u30c6\\u30a3'],['movie','\\u6620\\u753b'],['anime','\\u30a2\\u30cb\\u30e1\\u30fb\\u7279\\u64ae'],['documentary','\\u30c9\\u30ad\\u30e5\\u30e1\\u30f3\\u30bf\\u30ea\\u30fc\\u30fb\\u6559\\u990a'],['stage','\\u5287\\u5834\\u30fb\\u516c\\u6f14'],['hobby','\\u8da3\\u5473\\u30fb\\u6559\\u80b2'],['other','\\u305d\\u306e\\u4ed6'],['unknown','\\u672a\\u5206\\u985e']]);");
        line("function renderGenreSelect(){const select=$('genreSelect');if(!select)return;const old=state.genre||'all';const counts=new Map();for(const row of state.rows){const key=String(row.genre||'all').trim()||'all';if(key==='all')continue;counts.set(key,(counts.get(key)||0)+1);}select.replaceChildren(new Option('\\u5168\\u30B8\\u30E3\\u30F3\\u30EB','all'));for(const [key,label] of slimGenreNames){select.add(new Option(label+(counts.has(key)?' ('+counts.get(key)+')':''),key));}for(const [key,count] of counts){if(!slimGenreNames.has(key))select.add(new Option(key+' ('+count+')',key));}select.value=[...select.options].some(option=>option.value===old)?old:'all';state.genre=select.value;if(old!==state.genre)slimSavePrefs();}");
        line("async function loadDay(){const day=state.days[state.day];if(!day)return;const serial=++state.serial;$('dayLabel').textContent=day.label||day.key;msg('\\u756A\\u7D44\\u30C7\\u30FC\\u30BF\\u3092\\u8AAD\\u307F\\u8FBC\\u307F\\u4E2D\\u2026');try{const response=await fetch(slimDataBase+day.url,{cache:'no-store',credentials:'same-origin'});if(!response.ok)throw Error('HTTP '+response.status);const rows=await response.json();if(serial!==state.serial)return;if(!Array.isArray(rows))throw Error('\\u30C7\\u30FC\\u30BF\\u5F62\\u5F0F\\u304C\\u4E0D\\u6B63\\u3067\\u3059');state.rows=rows;renderServiceSelect();renderGenreSelect();render();}catch(e){if(serial!==state.serial)return;state.rows=[];$('programHost').replaceChildren();msg('\\u756A\\u7D44\\u30C7\\u30FC\\u30BF\\u306E\\u8AAD\\u8FBC\\u5931\\u6557: '+String(e.message||e));}}");
        line("function switchDay(step){const next=state.day+step;if(next<0||next>=state.days.length)return;state.day=next;$('dateSelect').value=String(state.day);slimSavePrefs();loadDay();}");
        Navigation::AppendJs(js);
        line("async function init(){try{const response=await fetch(slimDataBase+'manifest.json',{cache:'no-store'});if(response.status===404){msg('\\u3053\\u306espace\\u306fEPG\\u672a\\u53d7\\u4fe1\\u3067\\u3059');return;}if(!response.ok)throw Error('HTTP '+response.status);const manifest=await response.json();if(Number(manifest.space)!==slimSpace)throw Error('space\\u756a\\u53f7\\u304c\\u4e0d\\u4e00\\u81f4\\u3067\\u3059');state.days=Array.isArray(manifest.days)?manifest.days:[];state.days.forEach((d,i)=>$('dateSelect').add(new Option(d.label||d.key,String(i))));if(!state.days.length||!state.days.some(d=>Number(d.count)>0)){msg('\\u3053\\u306espace\\u306fEPG\\u672a\\u53d7\\u4fe1\\u3067\\u3059');return;}const current=state.days.findIndex(d=>d.current);const savedIndex=state.days.findIndex(d=>String(d.key||'')===String(slimPrefs.dayKey||''));state.day=savedIndex>=0?savedIndex:(current>=0?current:0);$('dateSelect').value=String(state.day);slimRestorePrefs();await loadDay();}catch(e){msg('\\u30DE\\u30CB\\u30D5\\u30A7\\u30B9\\u30C8\\u8AAD\\u8FBC\\u5931\\u6557: '+String(e.message||e));}}");
        // JS failures must become visible even when the stylesheet and menu load.
        line("window.addEventListener('error',e=>{msg('Slim JS error: '+String(e.message||'unknown'));});");
        line("window.addEventListener('unhandledrejection',e=>{msg('Slim load error: '+String(e.reason||'unknown'));});");
        line("init();");
        line("})();");
        return js;
    }

}

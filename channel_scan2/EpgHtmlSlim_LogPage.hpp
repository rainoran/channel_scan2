#pragma once
#pragma once
#ifndef EPG_HTML_SLIM_LOG_PAGE_HPP
#define EPG_HTML_SLIM_LOG_PAGE_HPP
#include <string>
#include "EpgHtmlSlim_PageNavigation.hpp"
namespace EpgHtmlSlim::LogPage {
    inline std::string BuildHtml() {
        std::string html;
        html += "<!doctype html><html lang=\"ja\"><head><meta charset=\"utf-8\"><meta name=\"viewport\" content=\"width=";
        html += "device-width,initial-scale=1\"><title>&#12471;&#12473;&#12486;&#12512;&#12525;&#12464; - Slim</ti";
        html += "tle></head><body><header><strong>EPG</strong></header><main><h1>&#12471;&#12473;&#12486;&#12512;";
        html += "&#12525;&#12464; (system.log)</h1><div class=\"log-tools\"><button id=\"logReload\" type=\"button\">&#";
        html += "20877;&#35501;&#36796;</button><button id=\"logMore\" type=\"button\">&#36861;&#21152;&#21462;&#2447";
        html += "1;</button><select id=\"logLevel\" aria-label=\"&#12524;&#12505;&#12523;\"><option value=\"all\">ALL</";
        html += "option><option value=\"info\">INFO</option><option value=\"warn\">WARN</option><option value=\"error\"";
        html += ">ERROR</option></select><input id=\"logSearch\" type=\"search\" placeholder=\"&#12461;&#12540;&#12527";
        html += ";&#12540;&#12489;&#32094;&#12426;&#36796;&#12415;\" aria-label=\"&#12525;&#12464;&#26908;&#32034;\"";
        html += "></div><div class=\"log-status\" id=\"logStatus\" role=\"status\"></div><div class=\"log-status\">&#3492";
        html += "0;&#31034; <span id=\"logCount\">0 / 0</span></div><section class=\"log-view\" id=\"logView\" aria-lab";
        html += "el=\"system.log\"></section></main><script defer src=\"epg_slim_log.js\"></script></body></html>";
        std::string style;
        style += ":root{color-scheme:dark;--bg:#0f131a;--fg:#e9f0fa;--sub:#b4c0d0;--line:#354255}\n*{box-sizing:bor";
        style += "der-box}body{margin:0;background:var(--bg);color:var(--fg);font-family:'Yu Gothic UI',Meiryo,san";
        style += "s-serif}\nmain{width:100%;padding:12px;max-width:none}\n.log-tools{display:flex;flex-wrap:wrap;gap";
        style += ":9px;margin:12px 0;align-items:center}\n.log-tools button,.log-tools select,.log-tools input{font";
        style += ":inherit;background:#233149;color:var(--fg);border:1px solid #52627a;border-radius:8px;padding:9";
        style += "px;min-height:42px}\n.log-tools input{flex:1 1 240px;min-width:0}\n.log-tools button{cursor:pointe";
        style += "r}\n.log-status{font-size:13px;color:var(--sub);padding:4px 2px 10px}\n.log-status.error{color:#ff";
        style += "9c9c}\n.log-view{background:#111924;border:1px solid #354255;border-radius:9px;padding:7px 0;min-";
        style += "height:200px;width:100%;overflow-wrap:anywhere}\n.log-line{white-space:pre-wrap;overflow-wrap:any";
        style += "where;font:12px/1.6 Consolas,'Yu Gothic UI',monospace;padding:3px 10px;border-left:3px solid tra";
        style += "nsparent}\n.log-line.info{border-color:#497ea9}.log-line.warn{color:#ffdb92;border-color:#dfae44}";
        style += ".log-line.error{color:#ff9c9c;border-color:#e45b5b}\n.log-empty{color:var(--sub);padding:20px}\n@m";
        style += "edia(max-width:600px){main{padding:8px}.log-tools>*{flex:1 1 auto}}";
        const auto head = html.find("</head>");
        if (head != std::string::npos)html.insert(head, "<style>" + style + "</style>");
        PageNavigation::Apply(html, "system.log");
        return html;
    }
    inline std::string BuildJs() {
        std::string javascript;
        javascript += "(()=>{'use strict';\nconst $=id=>document.getElementById(id);\nconst view=$('logView'), status=$('";
        javascript += "logStatus'), count=$('logCount');\nlet cursor='0', entries=[], busy=false;\nconst limit=400, maxEn";
        javascript += "tries=3000;\nconst apiUrl=()=>{const x=window.EPG_RUNTIME||{};if(x.systemLogApiUrl)return String(";
        javascript += "x.systemLogApiUrl);if(x.systemApiBase)return String(x.systemApiBase).replace(/\\/+$/,'')+'/log';r";
        javascript += "eturn '/api/system/log';};\nfunction severity(s){if(/\\[(ERROR|FATAL)\\]/i.test(s))return 'error';i";
        javascript += "f(/\\[(WARN|WARNING)\\]/i.test(s))return 'warn';return 'info';}\nfunction render(){const filter=$('";
        javascript += "logLevel').value, word=$('logSearch').value.toLocaleLowerCase('ja');const output=document.create";
        javascript += "DocumentFragment();let shown=0;for(const s of entries){const level=severity(s);if(filter!=='all'";
        javascript += "&&level!==filter)continue;if(word&&!s.toLocaleLowerCase('ja').includes(word))continue;const row=";
        javascript += "document.createElement('div');row.className='log-line '+level;row.textContent=s;output.appendChi";
        javascript += "ld(row);shown++;}view.replaceChildren(output);if(!shown){const p=document.createElement('div');p";
        javascript += ".className='log-empty';p.textContent='\\u8868\\u793a\\u3067\\u304d\\u308b\\u30ed\\u30b0\\u306f\\u3042\\u30";
        javascript += "8a\\u307e\\u305b\\u3093';view.append(p);}count.textContent=String(shown)+' / '+String(entries.lengt";
        javascript += "h);}\nasync function load(reset){if(busy)return;busy=true;const requestedCursor=reset?'0':cursor;";
        javascript += "status.classList.remove('error');status.textContent='\\u30b7\\u30b9\\u30c6\\u30e0\\u30ed\\u30b0\\u3092\\";
        javascript += "u8aad\\u307f\\u8fbc\\u307f\\u4e2d...';try{const url=apiUrl()+'?cursor='+encodeURIComponent(requested";
        javascript += "Cursor)+'&limit='+limit+'&v='+Date.now();const response=await fetch(url,{method:'GET',cache:'no-";
        javascript += "store',credentials:'same-origin',headers:{Accept:'application/json'}});if(!response.ok)throw Err";
        javascript += "or('HTTP '+response.status);const data=await response.json();if(data.ok===false)throw Error(data";
        javascript += ".message||data.reason||'API error');if(reset||data.reset)entries=[];for(const item of Array.isAr";
        javascript += "ray(data.lines)?data.lines:[]){entries.push(typeof item==='string'?item:String(item?.text||item?";
        javascript += ".line||item?.message||''));}if(entries.length>maxEntries)entries=entries.slice(-maxEntries);if(d";
        javascript += "ata.cursor!=null)cursor=String(data.cursor);render();status.textContent='system.log / '+String(e";
        javascript += "ntries.length)+' lines';}catch(e){status.classList.add('error');status.textContent='\\u8aad\\u307f";
        javascript += "\\u8fbc\\u307f\\u5931\\u6557: '+String(e.message||e);}finally{busy=false;}}\n$('logReload').addEventL";
        javascript += "istener('click',()=>load(true));$('logMore').addEventListener('click',()=>load(false));$('logLev";
        javascript += "el').addEventListener('change',render);$('logSearch').addEventListener('input',render);load(true";
        javascript += ");\n})();";
        return javascript;
    }
} // namespace EpgHtmlSlim::LogPage
#endif

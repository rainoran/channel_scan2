#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "EpgHtmlSlim_Timetable.hpp"
#include <string>

namespace EpgHtmlSlim::Timetable
{
    std::string BuildCss()
    {
        std::string css;
        css += ".slim-guide-actions{position:sticky;top:58px;z-index:24;display:flex;align-items:center;gap:8px;margin:5px 0 10px;padding:5px 8px;flex-wrap:wrap;background:#111924;border:1px solid var(--line);border-radius:8px}.slim-guide-actions button{min-width:85px}.slim-guide-hint{font-size:12px;color:var(--sub)}\n";
        // Keep the toolbar and the station headings in one sticky viewport layer.
        // The actual timetable continues to use the browser's vertical scroll.
        css += ".slim-guide-controls{position:sticky;top:58px;z-index:25;min-width:0;background:#0f131a;padding:4px 0 5px;}\n";
        css += ".slim-guide-controls .slim-guide-actions{position:static;top:auto;margin:0 0 5px;z-index:auto;}\n";
        css += ".slim-station-strip{position:relative;width:100%;height:64px;overflow:hidden;border:1px solid var(--line);border-radius:6px;background:#26354b;}\n";
        css += ".slim-station-track{display:grid;grid-template-columns:72px repeat(var(--station-count),236px);width:max-content;min-width:100%;height:64px;will-change:transform;}\n";
        css += ".slim-station-track .slim-paper-heading{position:static;top:auto;min-width:0;height:64px;}\n";
        css += ".slim-station-placeholder{height:64px;background:#21334d;}\n";
        css += ".slim-station-pinned{position:absolute;left:0;top:0;width:72px;height:64px;z-index:2;}\n";
        css += ".slim-newspaper>.slim-corner,.slim-newspaper>.slim-paper-heading{visibility:hidden;}\n";
        css += ".slim-guide-scroll{width:100%;max-width:100%;height:auto;min-height:0;max-height:none;overflow-x:auto;overflow-y:hidden;touch-action:pan-x pan-y;border:1px solid var(--line);border-radius:8px;background:#17202c;}\n";
        css += ".slim-guide-scroll:focus-visible{outline:2px solid #8bc6ff;outline-offset:2px}.slim-newspaper{display:grid;grid-template-columns:72px repeat(var(--station-count),236px);grid-template-rows:var(--timeline-height);width:max-content;min-width:100%;position:relative;}\n";
        css += ".slim-corner,.slim-paper-heading{position:sticky;top:0;z-index:5;display:flex;align-items:center;justify-content:center;padding:7px;text-align:center;border-right:1px solid #52627a;border-bottom:2px solid #6f829e;background:#26354b;font-weight:700;font-size:13px;overflow-wrap:anywhere;}\n";
        css += ".slim-corner{left:0;z-index:10;background:#21334d}.slim-paper-heading{flex-direction:column;line-height:1.35;gap:3px}.slim-paper-heading small{font-weight:400;color:#c3d3e7;font-size:10px}\n";
        css += ".slim-time-axis{position:sticky;left:0;z-index:4;background:#27364a;border-right:2px solid #647a99;}\n";
        css += ".slim-hour-label{position:absolute;left:0;width:100%;height:18px;transform:translateY(-50%);padding:0 3px;text-align:center;background:#27364a;font-size:12px;font-weight:700;font-variant-numeric:tabular-nums;color:#e0eaf8;}\n";
        css += ".slim-paper-lane{position:relative;min-width:0;border-right:1px solid #4f5f74;background:#1b2635;}\n";
        css += ".slim-status-label{display:inline-flex;font-size:11px;padding:2px 7px;border-radius:99px;margin:4px 5px 4px 0;background:#273b52;color:#daecff;border:1px solid #536b83}.slim-card.is-onair .slim-status-label{background:#125d4d;color:#e6fff5}.slim-card.is-ended{opacity:.78}.slim-card.is-ended .slim-status-label{background:#343944;color:#ccd5e0}.slim-reserve-button{display:inline-block;min-height:28px;margin:4px 0;padding:3px 8px;font-size:11px}.slim-reserve-button:disabled{cursor:default;opacity:.76}.slim-paper-program .slim-reserve-button{position:absolute;bottom:3px;right:5px;z-index:2}.slim-paper-program .slim-status-label{position:absolute;bottom:6px;left:7px;z-index:2;margin:0}.slim-paper-program{padding-bottom:38px!important}.slim-paper-program details{display:none!important}.slim-paper-program h3{-webkit-line-clamp:unset!important;display:block!important;overflow:visible!important}.slim-card.is-ended{background:#222b36}.slim-card.is-onair{box-shadow:inset 0 0 0 1px #69b8d3}.slim-paper-program{min-height:0}.slim-paper-program.is-short .slim-status-label{display:none}.slim-paper-program.is-short .slim-reserve-button{display:none}\n";
        css += ".slim-card{background:var(--panel);border:1px solid var(--line);border-radius:7px;padding:8px;min-width:0;overflow-wrap:anywhere}.slim-card.is-onair{border-color:#76bfff;background:#192f47;}\n";
        css += ".slim-paper-program{position:absolute;box-sizing:border-box;left:2px;right:2px;margin:0;overflow:hidden;padding:9px 8px 24px;border-radius:3px;background:#27374b;border-color:#485c75;}\n";
        css += ".slim-paper-program:nth-child(even){background:#2c3e51}.slim-paper-program h3{font-size:12px;line-height:1.48;margin:7px 0 0;white-space:normal;overflow-wrap:anywhere;display:-webkit-box;-webkit-box-orient:vertical;-webkit-line-clamp:4;overflow:hidden}.slim-paper-program .slim-card-time{font-size:12px;font-weight:700;color:#d3e4fa;white-space:nowrap}.slim-paper-program.is-roomy h3{-webkit-line-clamp:6}.slim-paper-program.is-roomy{padding-bottom:34px}\n";
        css += ".slim-paper-program details{position:absolute;bottom:2px;left:7px;right:7px;font-size:11px;margin:0;max-height:60%;overflow:auto;background:#27374b;z-index:1}.slim-paper-program details p{white-space:pre-wrap;line-height:1.45}.slim-paper-program.is-short details{display:none}.slim-paper-program:focus-within{z-index:3;overflow:visible}.slim-paper-program:focus-within details[open]{max-height:180px;background:#27374b;box-shadow:0 4px 15px #0009;padding:4px;border:1px solid #617995}.slim-time-rule{position:absolute;left:0;right:0;height:1px;background:#455c75;pointer-events:none}.slim-time-rule.is-half{opacity:.35}\n";
        css += ".slim-card-time{display:block;font-size:12px;color:#c6d9f6;font-variant-numeric:tabular-nums}.slim-card h3{font-size:14px;line-height:1.5;margin:5px 0}.slim-card-service{display:block;font-size:12px;color:#b9d7ff}.slim-card details{font-size:12px;color:var(--sub)}.slim-card summary{cursor:pointer}.slim-card p{white-space:pre-wrap;line-height:1.5}\n";
        css += ".slim-program-times{display:flex;flex-wrap:wrap;align-items:center;column-gap:8px;row-gap:1px;font-variant-numeric:tabular-nums;font-size:11px;line-height:1.35;font-weight:700;color:#d3e4fa}.slim-program-times .slim-time-end{color:#bcd6ec}.slim-program-times .slim-time-unavailable{color:#9baec1;font-weight:400}.slim-paper-program .slim-program-times{min-height:15px;margin-bottom:2px}.slim-paper-program .slim-program-times span{white-space:nowrap}.slim-list .slim-program-times{font-size:12px}\n";
        css += ".slim-list{display:grid;gap:8px}.slim-result-info{font-size:12px;color:var(--sub);margin:10px 0}.slim-load-more{display:block;width:min(100%,480px);margin:14px auto 28px}\n";
        css += ".slim-auto-rule-link{display:inline-flex;align-items:center;max-width:100%;margin:5px 0 2px;padding:3px 7px;border:1px solid #6d89aa;border-radius:5px;background:#253d55;color:#e5f4ff;font-size:11px;line-height:1.4;text-decoration:none;position:relative;z-index:3;white-space:normal;overflow-wrap:anywhere}.slim-auto-rule-link:hover,.slim-auto-rule-link:focus-visible{background:#395a78;outline:2px solid #a5d1ff;outline-offset:1px}.slim-paper-program.is-short .slim-auto-rule-link{display:none}\n";
        css += "@media(max-width:700px){.slim-guide-scroll{height:auto;min-height:0;max-height:none}.slim-newspaper,.slim-station-track{grid-template-columns:58px repeat(var(--station-count),208px)}.slim-station-pinned{width:58px}.slim-paper-heading{font-size:12px}.slim-hour-label{font-size:11px}.slim-card{padding:7px}.slim-guide-actions button{min-height:38px}}\n";
        // Genre colors are presentation only. Keep reservation buttons and status overlays independent.
        css += ".slim-card[class*=\"slim-genre-\"]{color:#fff;border-left-width:4px;border-left-style:solid}.slim-card[class*=\"slim-genre-\"] h3{color:#fff}\n";
        css += ".slim-card.slim-genre-news{background:#244B70;border-left-color:#70B9FF}\n";
        css += ".slim-card.slim-genre-sports{background:#235C43;border-left-color:#70D6A0}\n";
        css += ".slim-card.slim-genre-info{background:#665027;border-left-color:#F0CF7C}\n";
        css += ".slim-card.slim-genre-drama{background:#593A73;border-left-color:#CDA5F2}\n";
        css += ".slim-card.slim-genre-music{background:#70415D;border-left-color:#FFACD2}\n";
        css += ".slim-card.slim-genre-variety{background:#745027;border-left-color:#FFBE76}\n";
        css += ".slim-card.slim-genre-movie{background:#354C75;border-left-color:#9EBAFF}\n";
        css += ".slim-card.slim-genre-anime{background:#623F76;border-left-color:#D7A7FF}\n";
        css += ".slim-card.slim-genre-documentary{background:#345A60;border-left-color:#9CDCE3}\n";
        css += ".slim-card.slim-genre-stage{background:#68444A;border-left-color:#F4B3BC}\n";
        css += ".slim-card.slim-genre-hobby{background:#4A6040;border-left-color:#B8E59D}\n";
        css += ".slim-card.slim-genre-other{background:#414750;border-left-color:#B0B8C4}\n";
        css += ".slim-card.slim-genre-unknown{background:#414750;border-left-color:#B0B8C4}\n";
        css += ".slim-card[class*=\"slim-genre-\"].is-onair{outline:1px solid #76bfff;outline-offset:-1px}.slim-card[class*=\"slim-genre-\"].is-ended{filter:saturate(.75)}\n";
        return css;
    }

    void AppendJs(std::string& javascript)
    {
        javascript += "const keyOf=r=>Number(r.sid)>0?'sid:'+String(Number(r.sid)):'name:'+String(r.service||'unknown');\n";
        javascript += "const stationName=r=>String(r.service||((Number(r.sid)>0)?'SID '+r.sid:'\\u4E0D\\u660E\\u306A\\u653E\\u9001\\u5C40'));\n";
        javascript += "const stationLabel=r=>stationName(r)+(Number(r.sid)>0?' (SID '+String(Number(r.sid))+')':'');\n";
        // Generated at build time from channellist_spaceN.ch, never guessed from names.
        // A missing list means no services are hidden (fail open).
        javascript += "let slimSubSids=new Set((Array.isArray(window.EPG_SLIM_SUB_SIDS)?window.EPG_SLIM_SUB_SIDS:[]).map(Number).filter(Number.isInteger));\n";
        javascript += "function slimIsSubchannel(r){return slimSubSids.has(Number(r.sid));}\n";

        javascript += "function minute(v){const n=Number(v);return Number.isInteger(n)&&n>=0?n%1440:-1;}\n";
        javascript += "function clock(v){const m=minute(v);return m<0?'--:--':String(Math.floor(m/60)).padStart(2,'0')+':'+String(m%60).padStart(2,'0');}\n";
        javascript += "function validClockText(v){const m=String(v==null?'':v).match(/^(\\d{1,2}):(\\d{2})(?::\\d{2})?$/);if(!m)return '';const h=Number(m[1]),mi=Number(m[2]);return h>=0&&h<24&&mi>=0&&mi<60?String(h).padStart(2,'0')+':'+String(mi).padStart(2,'0'):'';}\n";
        javascript += "function startClock(r){return validClockText(r.startTime)||clock(r.startMinute);}\n";
        javascript += "function endClock(r){const x=slimEndMap.get(r);if(x&&x.end>0)return clock(x.end);const t=validClockText(r.endTime);if(t)return t;const n=Number(r.endMinute);return Number.isInteger(n)&&n>=0?clock(n):'';}\n";
        javascript += "function timeText(r){return startClock(r)+'\\uFF5E'+(endClock(r)||'--:--');}\n";
        javascript += "function programTimes(r){const host=el('div','slim-program-times');host.appendChild(el('span','slim-time-start','\\u958B\\u59CB '+startClock(r)));const end=endClock(r),info=slimEndMap.get(r);const label=end?'\\u7D42\\u4E86 '+end:'\\u7D42\\u4E86\\u6642\\u523B\\u672A\\u53D6\\u5F97';const endNode=el('span',end?'slim-time-end':'slim-time-unavailable',label);if(info&&info.source==='next')endNode.title='\\u6B21\\u756A\\u7D44\\u306E\\u958B\\u59CB\\u6642\\u523B\\u304B\\u3089\\u88DC\\u5B8C';if(info&&info.source==='assumed')endNode.title='\\u7D42\\u4E86\\u6642\\u523B\\u672A\\u53D6\\u5F97\\u306E\\u305F\\u308130\\u5206\\u3067\\u4EEE\\u8868\\u793A';host.appendChild(endNode);return host;}\n";
        javascript += "function normalizedStart(r){const m=minute(r.startMinute);return m<0?99999:m<240?m+1440:m;}\n";
        javascript += "function normalizedEnd(r,start){const info=slimEndMap.get(r);if(info&&info.end>start)return info.end;let m=minute(r.endMinute);if(m<0)return -1;if(m<240)m+=1440;while(m<=start)m+=1440;return m;}\n";
        // Keep the full day's original programs for end-time inference, even when
        // the user filters services or genres.  A missing EIT end is a DISPLAY
        // fallback only; never write it back to the EIT/booking data.
        javascript += "let slimEndMap=new WeakMap();\n";
        javascript += "function buildResolvedEnds(allRows){\n";
        javascript += "slimEndMap=new WeakMap();const groups=new Map();for(const r of allRows){const st=normalizedStart(r);if(st>=99999)continue;const key=keyOf(r);if(!groups.has(key))groups.set(key,[]);groups.get(key).push(r); }\n";
        javascript += "for(const list of groups.values()){list.sort((a,b)=>normalizedStart(a)-normalizedStart(b)||Number(a.eid)-Number(b.eid));for(let i=0;i<list.length;i++){const r=list[i],start=normalizedStart(r);let next=-1;for(let j=i+1;j<list.length;j++){const n=normalizedStart(list[j]);if(n>start){next=n;break;}}\n";
        javascript += "let finish=-1,source='unknown';const raw=validClockText(r.endTime);let m=raw&&raw!==startClock(r)?Number(raw.slice(0,2))*60+Number(raw.slice(3,5)):-1;if(Number.isInteger(m)&&m>=0&&m<2880){if(m<240)m+=1440;while(m<=start)m+=1440;if(m>start&&m<=start+1440){finish=m;source='eit';}}\n";
        javascript += "if(finish<0){if(next>start){finish=next;source='next';}else{finish=Math.min(1680,start+30);source='assumed';}}else if(next>finish&&next-finish<=3){finish=next;source='gap-repair';}\n";
        javascript += "if(next>start&&finish>next){finish=next;if(source!=='eit')source='next';}if(finish>start)slimEndMap.set(r,{end:finish,source});}}}\n";
        javascript += "function spanBounds(){return state.span==='12a'?[240,960]:state.span==='12b'?[960,1680]:[240,1680];}\n";
        javascript += "function matchesSpan(r){const start=normalizedStart(r);if(start>=99999)return false;const end=normalizedEnd(r,start);const [a,b]=spanBounds();return start<b&&(end<0?start+1:end)>a;}\n";
        // All service lanes share the same adaptive time coordinate.  Short programs
        // reserve enough screen space for their title and future control switches.
        javascript += "function buildAdaptiveTimeline(groups,begin,end){\n";
        javascript += "const minCardPx=165,pxPerMinute=1.7,times=new Set([begin,end]),ranges=[];\n";
        javascript += "for(let t=begin;t<=end;t+=30)times.add(t);\n";
        javascript += "for(const group of groups){const sorted=group.items.slice().sort((a,b)=>normalizedStart(a)-normalizedStart(b));for(let i=0;i<sorted.length;i++){const r=sorted[i],start=normalizedStart(r);if(start>=99999)continue;let finish=normalizedEnd(r,start);if(finish<0){const next=sorted.find(x=>normalizedStart(x)>start);finish=next?normalizedStart(next):start+30;}const next=sorted.find(x=>normalizedStart(x)>start);if(next)finish=Math.min(finish,normalizedStart(next));const a=Math.max(begin,start),b=Math.min(end,finish);if(b<=a)continue;times.add(a);times.add(b);ranges.push({r,a,b});}}\n";
        javascript += "const ticks=[...times].sort((a,b)=>a-b),index=new Map(ticks.map((t,i)=>[t,i])),requirements=new Map();\n";
        javascript += "for(const range of ranges){const i=index.get(range.b);if(!requirements.has(i))requirements.set(i,[]);requirements.get(i).push({from:index.get(range.a),pixels:minCardPx});}\n";
        javascript += "const y=new Array(ticks.length).fill(0);for(let i=1;i<ticks.length;i++){let v=y[i-1]+(ticks[i]-ticks[i-1])*pxPerMinute;for(const req of requirements.get(i)||[])v=Math.max(v,y[req.from]+req.pixels);y[i]=v;}\n";
        javascript += "return {height:y[y.length-1],position:t=>y[index.get(t)]??0,ranges};}\n";

        javascript += "function el(tag,cls,content){const n=document.createElement(tag);if(cls)n.className=cls;if(content!=null)n.textContent=String(content);return n;}\n";
        // Share the existing auto-rule registration form (keyword & space URL parameters).
        javascript += "function slimRuleUrl(r){const title=String(r.title||'').trim();if(!title)return '';const params=new URLSearchParams();params.set('keyword',title);const pageSpace=Number(window.EPG_SLIM_SPACE);const rowSpace=Number(r.space);const space=Number.isInteger(pageSpace)&&pageSpace>=0?pageSpace:rowSpace;if(Number.isInteger(space)&&space>=0)params.set('space',String(space));return 'slim/auto_reserve.html?'+params.toString();}\n";
        javascript += "const slimGenreKeys=new Set(['news','sports','info','drama','music','variety','movie','anime','documentary','stage','hobby','other']);\n";
        javascript += "function applyGenreColor(a,r){const value=String(r.genre||'').trim().toLowerCase();a.classList.add('slim-genre-'+(slimGenreKeys.has(value)?value:'unknown'));}\n";
        javascript += "function card(r,showService){const a=el('article','slim-card');applyGenreColor(a,r);a.appendChild(programTimes(r));if(showService)a.appendChild(el('span','slim-card-service',stationLabel(r)));a.appendChild(el('h3','',r.title||'(\\u30bf\\u30a4\\u30c8\\u30eb\\u306a\\u3057)'));if(r.description||r.genre){const d=el('details');d.appendChild(el('summary','','\\u756a\\u7d44\\u8a73\\u7d30'));if(r.description)d.appendChild(el('p','',r.description));if(r.genre)d.appendChild(el('p','',r.genre));a.appendChild(d);}const ruleUrl=slimRuleUrl(r);if(ruleUrl){const link=el('a','slim-auto-rule-link','\\u3053\\u306e\\u756a\\u7d44\\u3067\\u81ea\\u52d5\\u4e88\\u7d04');link.href=ruleUrl;link.title=String(r.title||'');a.appendChild(link);}const reservation=window.SlimReservationSwitch;if(typeof reservation?.attach==='function')return reservation.attach(a,r);if(typeof reservation?.button==='function')a.appendChild(reservation.button(r));return a;}\n";
        javascript += "let slimShown=180,slimPreviousRows=null,slimPreviousFilter='';\n";
        javascript += "function render(){\n";
        javascript += "const host=$('programHost');if(!host)return;\n";
        javascript += "const filter=[state.day,state.view,state.service,state.span,state.genre,state.subchannels].join('|');\n";
        javascript += "if(slimPreviousRows!==state.rows||slimPreviousFilter!==filter){slimShown=180;slimPreviousRows=state.rows;slimPreviousFilter=filter;}\n";
        javascript += "buildResolvedEnds(state.rows);\n";
        // Booking uses a distinct, explicitly marked next-program estimate.
        // Never pass the 30-minute display-only assumption as recording time.
        javascript += "window.SlimBookingEndCandidate=function(row){const info=slimEndMap.get(row);if(!info||info.source!=='next')return null;const start=normalizedStart(row);if(start>=99999||info.end<=start)return null;const duration=(info.end-start)*60;if(duration<=0||duration>86400)return null;return {durationSec:duration,source:'next'};};\n";

        // Booking uses a distinct, explicitly marked next-program estimate.
        // Never pass the 30-minute display-only assumption as recording time.
        javascript += "window.SlimBookingEndCandidate=function(row){const info=slimEndMap.get(row);if(!info||info.source!=='next')return null;const start=normalizedStart(row);if(start>=99999||info.end<=start)return null;const duration=(info.end-start)*60;if(duration<=0||duration>86400)return null;return {durationSec:duration,source:'next'};};\n";

        javascript += "const rows=state.rows.filter(r=>matchesSpan(r)&&(state.service==='all'||keyOf(r)===state.service)&&(!state.genre||state.genre==='all'||String(r.genre||'all')===state.genre)&&(state.subchannels!=='hide'||!slimIsSubchannel(r)));\n";
        javascript += "rows.sort((a,b)=>normalizedStart(a)-normalizedStart(b)||Number(a.sid)-Number(b.sid)||keyOf(a).localeCompare(keyOf(b),'ja'));\n";
        javascript += "host.replaceChildren();if(!rows.length){msg('\\u3053\\u306E\\u6761\\u4EF6\\u3067\\u8868\\u793A\\u3067\\u304D\\u308B\\u756A\\u7D44\\u306F\\u3042\\u308A\\u307E\\u305B\\u3093');return;}msg('');\n";
        javascript += "const frag=document.createDocumentFragment();\n";
        javascript += "if(state.view==='list'){\n";
        javascript += "const visible=rows.slice(0,slimShown),wrap=el('div','slim-list');\n";
        javascript += "for(const r of visible)wrap.appendChild(card(r,true));frag.appendChild(wrap);\n";
        javascript += "frag.appendChild(el('p','slim-result-info',String(visible.length)+' / '+String(rows.length)+' \\u4EF6\\u8868\\u793A'));\n";
        javascript += "if(visible.length<rows.length){const more=el('button','slim-load-more','\\u3055\\u3089\\u306B180\\u4EF6\\u8868\\u793A');more.type='button';more.addEventListener('click',()=>{slimShown+=180;render();});frag.appendChild(more);}\n";
        javascript += "}else{\n";
        javascript += "const stations=new Map();for(const r of rows){const k=keyOf(r);if(!stations.has(k))stations.set(k,{first:r,items:[]});stations.get(k).items.push(r);}\n";
        javascript += "const groups=[...stations.values()].sort((a,b)=>Number(a.first.sid)-Number(b.first.sid)||stationName(a.first).localeCompare(stationName(b.first),'ja'));\n";
        javascript += "const [begin,end]=spanBounds(),timeline=buildAdaptiveTimeline(groups,begin,end),height=timeline.height;\n";
        javascript += "const toolbar=el('div','slim-guide-actions');const prev=el('button','','\\u25C0 \\u5DE6\\u3078');const next=el('button','','\\u53F3\\u3078 \\u25B6');prev.type='button';next.type='button';const hint=el('span','slim-guide-hint','\\u6A2A\\u30B9\\u30AF\\u30ED\\u30FC\\u30EB\\u3067\\u5C40\\u3092\\u79FB\\u52D5');toolbar.append(prev,next,hint);const controls=el('div','slim-guide-controls');controls.appendChild(toolbar);frag.appendChild(controls);\n";
        // This strip is outside the horizontal scrolling element so it can
        // follow the browser's vertical scroll.  Its track follows scrollLeft.
        javascript += "const strip=el('div','slim-station-strip');strip.setAttribute('aria-label','\\u653E\\u9001\\u5C40\\u540D');\n";
        javascript += "const track=el('div','slim-station-track');track.style.setProperty('--station-count',String(groups.length));track.appendChild(el('div','slim-station-placeholder'));\n";
        javascript += "for(const group of groups){const heading=el('div','slim-paper-heading',stationName(group.first));heading.appendChild(el('small','',Number(group.first.sid)>0?'SID '+String(Number(group.first.sid)):' '));track.appendChild(heading);}strip.appendChild(track);\n";
        javascript += "const pinned=el('div','slim-corner slim-station-pinned','\\u6642\\u523B');strip.appendChild(pinned);controls.appendChild(strip);\n";
        javascript += "const scroller=el('div','slim-guide-scroll');scroller.tabIndex=0;scroller.setAttribute('role','region');scroller.setAttribute('aria-label','\\u653E\\u9001\\u5C40\\u5225\\u756A\\u7D44\\u6642\\u9593\\u5272');\n";
        javascript += "const grid=el('div','slim-newspaper');grid.style.setProperty('--station-count',String(groups.length));grid.style.setProperty('--timeline-height',height+'px');\n";
        javascript += "const axis=el('div','slim-time-axis');axis.style.height=height+'px';for(let t=begin;t<=end;t+=60){const label=el('span','slim-hour-label',String(Math.floor(t/60)%24).padStart(2,'0')+':00');label.style.top=timeline.position(t)+'px';if(t===end)label.style.transform='translateY(-100%)';if(t===begin)label.style.transform='translateY(0)';axis.appendChild(label);}grid.appendChild(axis);\n";
        javascript += "for(const group of groups){const lane=el('div','slim-paper-lane');lane.style.height=height+'px';for(let t=begin+60;t<end;t+=60){const rule=el('div','slim-time-rule');rule.style.top=timeline.position(t)+'px';lane.appendChild(rule); }\n";
        javascript += "const sorted=group.items.slice().sort((a,b)=>normalizedStart(a)-normalizedStart(b)||Number(a.eid)-Number(b.eid));\n";
        javascript += "for(const r of sorted){const start=normalizedStart(r);if(start>=99999)continue;let finish=normalizedEnd(r,start);if(finish<0){const next=sorted.find(x=>normalizedStart(x)>start);finish=next?normalizedStart(next):start+30;}const nextEntry=sorted.find(x=>normalizedStart(x)>start);if(nextEntry)finish=Math.min(finish,normalizedStart(nextEntry));const clippedStart=Math.max(begin,start),clippedEnd=Math.min(end,finish);if(clippedEnd<=clippedStart)continue;\n";
        javascript += "const top=timeline.position(clippedStart),cardHeight=timeline.position(clippedEnd)-top;const article=card(r,false);article.classList.add('slim-paper-program');article.style.top=top+'px';article.style.height=Math.max(1,cardHeight-1)+'px';article.title=stationName(r)+' '+timeText(r)+' '+String(r.title||'');if(cardHeight<148)article.classList.add('is-short');if(cardHeight>=182)article.classList.add('is-roomy');lane.appendChild(article);\n";
        javascript += "}grid.appendChild(lane);}\n";
        javascript += "scroller.appendChild(grid);frag.appendChild(scroller);\n";
        javascript += "const syncStationHeaders=()=>{track.style.transform='translate3d(' + (-scroller.scrollLeft) + 'px,0,0)';};\n";
        javascript += "scroller.addEventListener('scroll',syncStationHeaders,{passive:true});syncStationHeaders();\n";
        javascript += "prev.addEventListener('click',()=>scroller.scrollBy({left:-Math.max(220,scroller.clientWidth*.75),behavior:'smooth'}));next.addEventListener('click',()=>scroller.scrollBy({left:Math.max(220,scroller.clientWidth*.75),behavior:'smooth'}));\n";
        javascript += "scroller.addEventListener('wheel',e=>{if(e.shiftKey&&Math.abs(e.deltaY)>Math.abs(e.deltaX)){e.preventDefault();scroller.scrollLeft+=e.deltaY;}},{passive:false});\n";
        javascript += "frag.appendChild(el('p','slim-result-info',String(groups.length)+' SID / '+String(rows.length)+' \\u4EF6\\u8868\\u793A / '+String(Math.floor(begin/60)%24).padStart(2,'0')+':00 - '+String(Math.floor(end/60)%24).padStart(2,'0')+':00'));\n";
        javascript += "}\n";
        javascript += "host.appendChild(frag);\n";
        javascript += "}\n";
    }
}

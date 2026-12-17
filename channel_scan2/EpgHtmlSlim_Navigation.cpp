#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "EpgHtmlSlim_Navigation.hpp"
#include "EpgHtmlSlim_Common.hpp"
#include <string>

namespace EpgHtmlSlim::Navigation
{
    std::string BuildHtml(std::wstring_view title)
    {
        std::string html;
        html += "<header class=\"slim-header\">";
        html += "<button id=\"menuToggle\" type=\"button\" aria-expanded=\"false\" aria-controls=\"slimMenu\" aria-haspopup=\"true\" aria-label=\"&#12513;&#12491;&#12517;&#12540;&#12434;&#38283;&#12367;\">&#9776;</button>";
        html += "<strong>" + Common::EscapeHtml(Common::Utf8(title)) + "</strong>";
        html += "<span id=\"currentStatus\">&#30058;&#32068;&#34920;</span></header>\n";
        html += "<div id=\"slimMenuBackdrop\" class=\"slim-menu-backdrop\" hidden></div>\n";
        html += "<nav id=\"slimMenu\" class=\"slim-menu\" hidden aria-label=\"&#27231;&#33021;&#12513;&#12491;&#12517;&#12540;\" tabindex=\"-1\">";
        html += "<div class=\"slim-menu-grid\">";
        html += "<button type=\"button\" class=\"slim-nav\" data-view=\"guide\">&#30058;&#32068;&#34920;</button>";
        html += "<button type=\"button\" class=\"slim-nav\" data-view=\"list\">&#30058;&#32068;&#19968;&#35239;</button>";
        // The Lite pages live directly under epg_out/, just like the Slim index.
        // JS replaces the default space0 links with the selected output space.
        html += "<a href=\"slim/highlights.html\">&#12362;&#12377;&#12377;&#12417;&#12539;&#26032;&#30058;&#32068;&#12539;&#26368;&#32066;&#22238;</a>";
        html += "<a href=\"slim/search.html\">&#33258;&#21205;&#20104;&#32004;&#30331;&#37682;&#12539;&#26908;&#32034;</a>";
        html += "<a href=\"slim/auto_reserve.html\">&#33258;&#21205;&#20104;&#32004;&#12523;&#12540;&#12523;&#19968;&#35239;</a>";
        html += "<a href=\"slim/reservation.html\">&#20104;&#32004;&#19968;&#35239;</a>";
        html += "<a href=\"slim/log.html\">&#12471;&#12473;&#12486;&#12512;&#12525;&#12464;</a>";
        html += "<a href=\"../index.html\">&#24467;&#26469;&#29256;&#12395;&#25147;&#12427;</a></div>";
        html += "<div class=\"slim-menu-controls\">";
        html += "<label>&#25918;&#36865;&#26085;<select id=\"dateSelect\"></select></label>";
        html += "<label>&#25918;&#36865;&#23616;<select id=\"serviceSelect\"><option value=\"all\">&#20840;&#23616;</option></select></label>";
        html += "<label>&#34920;&#31034;&#26178;&#38291;<select id=\"spanSelect\">";
        html += "<option value=\"24\">24&#26178;&#38291;&#65288;04&#65374;&#32716;04&#26178;&#65289;</option>";
        html += "<option value=\"12a\">&#21069;&#21322;12&#26178;&#38291;&#65288;04&#65374;16&#26178;&#65289;</option>";
        html += "<option value=\"12b\">&#24460;&#21322;12&#26178;&#38291;&#65288;16&#65374;&#32716;04&#26178;&#65289;</option>";
        html += "</select></label>";
        html += "<label>&#12472;&#12515;&#12531;&#12523;<select id=\"genreSelect\"><option value=\"all\">&#20840;&#12472;&#12515;&#12531;&#12523;</option></select></label>";
        html += "<label>&#12469;&#12502;&#12481;&#12515;&#12531;&#12493;&#12523;<select id=\"subchannelSelect\"><option value=\"show\">&#20840;&#34920;&#31034;</option><option value=\"hide\">&#12469;&#12502;&#38750;&#34920;&#31034;</option></select></label>";
        html += "</div></nav>\n";
        html += "<main id=\"slimMain\"><div class=\"slim-toolbar\">";
        html += "<button type=\"button\" id=\"prevDay\" aria-label=\"&#21069;&#12398;&#26085;\">&#8249;</button>";
        html += "<span id=\"dayLabel\">&#12487;&#12540;&#12479;&#35501;&#36796;&#20013;</span>";
        html += "<button type=\"button\" id=\"nextDay\" aria-label=\"&#27425;&#12398;&#26085;\">&#8250;</button>";
        html += "<button type=\"button\" id=\"refreshBtn\">&#20877;&#35501;&#36796;</button></div>";
        return html;
    }

    std::string BuildCss()
    {
        std::string css;
        css += "button,select{font:inherit;color:inherit}button,select,.slim-menu a{border:1px solid #52627a;border-radius:8px;background:#233149;padding:9px 12px;min-height:42px;}\n";
        css += "button{cursor:pointer}button:focus-visible,a:focus-visible,select:focus-visible{outline:2px solid #8bc6ff;outline-offset:2px;}\n";
        css += ".slim-header{position:sticky;top:0;z-index:31;display:flex;gap:12px;align-items:center;padding:8px 12px;background:#111924;border-bottom:1px solid var(--line);min-height:58px;}\n";
        css += ".slim-header strong{font-size:17px}.slim-header span{margin-left:auto;font-size:12px;color:var(--sub);min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;}\n";
        css += ".slim-menu-backdrop{position:fixed;inset:58px 0 0;z-index:29;background:rgba(0,0,0,.52);touch-action:manipulation;}\n";
        css += ".slim-menu-backdrop[hidden],.slim-menu[hidden]{display:none!important}\n";
        css += ".slim-menu{position:fixed;top:64px;left:12px;right:12px;z-index:30;padding:16px;background:#172232;border:1px solid #52627a;border-radius:12px;box-shadow:0 20px 50px rgba(0,0,0,.55);max-height:calc(100dvh - 76px);overflow:auto;overscroll-behavior:contain;}\n";
        css += ".slim-menu-grid{display:flex;flex-wrap:wrap;gap:8px}.slim-menu a{text-decoration:none;display:inline-flex;align-items:center;}\n";
        css += ".slim-menu-controls{display:grid;grid-template-columns:repeat(2,minmax(0,1fr));gap:10px;margin-top:12px}.slim-menu-controls label{display:flex;flex-direction:column;gap:5px;font-size:13px;}\n";
        css += ".slim-toolbar{display:flex;align-items:center;gap:8px;margin:4px 0 12px;flex-wrap:wrap;}#dayLabel{font-weight:700;flex:1;text-align:center;min-width:130px;}\n";
        css += "@media(min-width:900px){.slim-menu{left:12px;right:auto;width:min(640px,calc(100vw - 24px));}}\n";
        css += "@media(max-width:700px){.slim-menu-controls{grid-template-columns:1fr}.slim-header strong{font-size:15px;}main{padding:8px;}}\n";
        css += "@media(prefers-reduced-motion:reduce){html{scroll-behavior:auto}}\n";
        return css;
    }

    void AppendJs(std::string& javascript)
    {
        auto line = [&](const char* text) { javascript += text; javascript += '\n'; };
        line("function setMenu(open,restoreFocus=false){const menu=$('slimMenu'),toggle=$('menuToggle');menu.hidden=!open;$('slimMenuBackdrop').hidden=!open;toggle.setAttribute('aria-expanded',String(open));toggle.setAttribute('aria-label',open?'\\u30E1\\u30CB\\u30E5\\u30FC\\u3092\\u9589\\u3058\\u308B':'\\u30E1\\u30CB\\u30E5\\u30FC\\u3092\\u958B\\u304F');if(open){menu.focus({preventScroll:true});}else if(restoreFocus){toggle.focus({preventScroll:true});}}");
        // No hardcoded tuner/space assumption; the top-level Slim index provides the space.
        line("$('menuToggle').addEventListener('click',()=>setMenu($('slimMenu').hidden));");
        line("$('slimMenuBackdrop').addEventListener('click',()=>setMenu(false,true));");
        line("document.addEventListener('keydown',e=>{if(e.key==='Escape'&&!$('slimMenu').hidden){setMenu(false,true);}});");
        line("document.addEventListener('pointerdown',e=>{const menu=$('slimMenu');if(!menu.hidden&&!menu.contains(e.target)&&!$('menuToggle').contains(e.target))setMenu(false);});");
        line("document.querySelectorAll('[data-view]').forEach(b=>b.addEventListener('click',()=>{state.view=b.dataset.view;slimSavePrefs();$('currentStatus').textContent=state.view==='guide'?'\\u756A\\u7D44\\u8868':'\\u756A\\u7D44\\u4E00\\u89A7';setMenu(false);render();}));");
        line("$('dateSelect').addEventListener('change',e=>{state.day=Number(e.target.value)||0;slimSavePrefs();setMenu(false);loadDay();});");
        line("$('serviceSelect').addEventListener('change',e=>{state.service=e.target.value;slimSavePrefs();setMenu(false);render();});");
        line("$('genreSelect').addEventListener('change',e=>{state.genre=e.target.value;slimSavePrefs();setMenu(false);render();});");
        line("$('subchannelSelect').value=state.subchannels;");
        line("$('subchannelSelect').addEventListener('change',e=>{state.subchannels=e.target.value==='hide'?'hide':'show';try{localStorage.setItem(slimSubchannelsKey,state.subchannels);}catch(_){}setMenu(false);render();});");
        line("$('spanSelect').addEventListener('change',e=>{state.span=e.target.value;slimSavePrefs();setMenu(false);render();});");
        line("$('prevDay').addEventListener('click',()=>switchDay(-1));$('nextDay').addEventListener('click',()=>switchDay(1));$('refreshBtn').addEventListener('click',loadDay);");
    }
}

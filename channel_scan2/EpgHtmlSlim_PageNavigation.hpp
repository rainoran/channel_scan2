#pragma once
#ifndef EPG_HTML_SLIM_PAGE_NAVIGATION_HPP
#define EPG_HTML_SLIM_PAGE_NAVIGATION_HPP

#include <string>
#include <string_view>

// Shared navigation for the three Slim auxiliary pages only.
// Does not modify the main guide's Navigation, state, or its menus.
namespace EpgHtmlSlim::PageNavigation {
    inline void Apply(std::string& html, std::string_view pageTitle) {
        const auto start = html.find("<header>");
        if (start == std::string::npos) return;
        const auto end = html.find("</header>", start);
        if (end == std::string::npos) return;

        std::string header;
        header += "<header class=\"slim-page-header\">";
        header += "<button id=\"slimPageMenuToggle\" class=\"slim-page-toggle\" type=\"button\" aria-controls=\"slimPageMenu\" aria-expanded=\"false\" aria-label=\"&#12513;&#12491;&#12517;&#12540;&#12434;&#38283;&#12367;\">&#9776;</button>";
        header += "<strong class=\"slim-page-brand\">EPG</strong>";
        header += "<span class=\"slim-page-title\">";
        header.append(pageTitle.data(), pageTitle.size());
        header += "</span></header>";
        header += "<div id=\"slimPageMenuBackdrop\" class=\"slim-page-backdrop\" hidden></div>";
        header += "<nav id=\"slimPageMenu\" class=\"slim-page-menu\" hidden tabindex=\"-1\" aria-label=\"&#12506;&#12540;&#12472;&#20999;&#12426;&#26367;&#12360;\">";
        header += "<a href=\"../index.html\">&#30058;&#32068;&#34920;</a>";
        header += "<a href=\"highlights.html\">&#12362;&#12377;&#12377;&#12417;&#12539;&#26032;&#30058;&#32068;&#12539;&#26368;&#32066;&#22238;</a>";
        header += "<a href=\"search.html\">&#30058;&#32068;&#26908;&#32034;&#12539;&#33258;&#21205;&#20104;&#32004;&#30331;&#37682;</a>";
        header += "<a href=\"auto_reserve.html\">&#33258;&#21205;&#20104;&#32004;&#12523;&#12540;&#12523;&#19968;&#35239;</a>";
        header += "<a href=\"reservation.html\">&#20104;&#32004;&#19968;&#35239;</a>";
        header += "<a href=\"log.html\">&#12471;&#12473;&#12486;&#12512;&#12525;&#12464;</a>";
        header += "</nav>";
        html.replace(start, end + sizeof("</header>") - 1 - start, header);

        static constexpr std::string_view style =
            "<style>"
            ".slim-page-header{position:sticky;top:0;z-index:41;display:flex;flex-wrap:nowrap;align-items:center;gap:12px;min-height:58px;padding:8px 12px;background:#111924;border-bottom:1px solid #40516a;}"
            ".slim-page-header .slim-page-toggle{flex:0 0 auto;width:42px;min-width:42px;height:42px;padding:4px;font-size:22px;line-height:1;border-radius:8px;}"
            ".slim-page-brand{font-size:17px;color:#e8f0fa;}"
            ".slim-page-title{margin-left:auto;min-width:0;overflow:hidden;text-overflow:ellipsis;white-space:nowrap;color:#b4c7dc;font-size:13px;text-align:right;}"
            ".slim-page-backdrop{position:fixed;inset:0;z-index:39;background:rgba(0,0,0,.52);}"
            ".slim-page-menu[hidden],.slim-page-backdrop[hidden]{display:none!important;}"
            ".slim-page-menu{position:fixed;top:64px;left:12px;z-index:40;width:min(460px,calc(100vw - 24px));max-height:calc(100dvh - 76px);overflow-y:auto;background:#172232;border:1px solid #52627a;border-radius:12px;padding:12px;box-shadow:0 20px 50px rgba(0,0,0,.55);display:grid;gap:8px;}"
            ".slim-page-menu a{display:block;text-decoration:none;color:#e8f0fa;border:1px solid #52627a;border-radius:8px;background:#233149;padding:10px 12px;min-height:42px;}"
            ".slim-page-menu a[aria-current=page]{border-color:#8bc6ff;background:#304461;}"
            ".slim-page-menu a:focus-visible,.slim-page-header button:focus-visible{outline:2px solid #8bc6ff;outline-offset:2px;}"
            "@media(max-width:600px){.slim-page-header{gap:8px;padding:8px;}.slim-page-title{font-size:12px;}}"
            "</style>";
        const auto headEnd = html.find("</head>");
        if (headEnd != std::string::npos) html.insert(headEnd, style.data(), style.size());

        static constexpr std::string_view script =
            "<script>"
            "(()=>{'use strict';"
            "const toggle=document.getElementById('slimPageMenuToggle');"
            "const menu=document.getElementById('slimPageMenu');"
            "const backdrop=document.getElementById('slimPageMenuBackdrop');"
            "if(!toggle||!menu||!backdrop)return;"
            "const setOpen=(open,focus=false)=>{menu.hidden=!open;backdrop.hidden=!open;toggle.setAttribute('aria-expanded',String(open));toggle.setAttribute('aria-label',open?'\\u30E1\\u30CB\\u30E5\\u30FC\\u3092\\u9589\\u3058\\u308B':'\\u30E1\\u30CB\\u30E5\\u30FC\\u3092\\u958B\\u304F');if(open)menu.focus({preventScroll:true});else if(focus)toggle.focus({preventScroll:true});};"
            "toggle.addEventListener('click',()=>setOpen(menu.hidden));"
            "backdrop.addEventListener('click',()=>setOpen(false,true));"
            "document.addEventListener('keydown',e=>{if(e.key==='Escape'&&!menu.hidden)setOpen(false,true);});"
            "const current=location.pathname.split('/').pop();"
            "menu.querySelectorAll('a').forEach(a=>{if(a.getAttribute('href')===current)a.setAttribute('aria-current','page');});"
            "})();"
            "</script>";
        const auto bodyEnd = html.rfind("</body>");
        if (bodyEnd != std::string::npos) html.insert(bodyEnd, script.data(), script.size());
    }
} // namespace EpgHtmlSlim::PageNavigation
#endif // EPG_HTML_SLIM_PAGE_NAVIGATION_HPP

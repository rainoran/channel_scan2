#pragma once
#pragma once
#ifndef EPG_HTML_SLIM_NAVIGATION_HPP
#define EPG_HTML_SLIM_NAVIGATION_HPP
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <string>
#include <string_view>
namespace EpgHtmlSlim::Navigation
{
    // Creates the single-page shell header, popup and date controls.
    std::string BuildHtml(std::wstring_view title);
    std::string BuildCss();
    // Requires state, $, render(), loadDay(), and switchDay() in host script.
    void AppendJs(std::string& javascript);
}
#endif // EPG_HTML_SLIM_NAVIGATION_HPP

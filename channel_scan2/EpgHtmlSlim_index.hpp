#pragma once
#pragma once
#ifndef EPG_HTML_SLIM_INDEX_HPP
#define EPG_HTML_SLIM_INDEX_HPP

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <string>
#include <string_view>

namespace EpgHtmlSlim::Index
{
    // Build the Slim entry page. Called only from EpgHtmlSlim::Generate().
    // The output path and publishing lifecycle are owned by the parent.
    std::string BuildHtml(std::wstring_view title, int space);
    std::string BuildCss();
    std::string BuildJs();
}

#endif // EPG_HTML_SLIM_INDEX_HPP

#pragma once
#ifndef EPG_HTML_SLIM_COMMON_HPP
#define EPG_HTML_SLIM_COMMON_HPP

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "EpgHtmlSlim.hpp"
#include <filesystem>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

namespace EpgHtmlSlim::Common
{
    std::string Utf8(std::wstring_view src);
    std::string EscapeHtml(std::string_view text);
    std::string EscapeJson(std::string_view text);
    void AppendString(std::ostringstream& out, std::wstring_view s);
    bool WriteAtomically(const std::filesystem::path& path, const std::string& contents);
    std::wstring DateKey(const ProgramEntry& program);
    std::string JsonForDay(const std::vector<const ProgramEntry*>& entries);
}

#endif // EPG_HTML_SLIM_COMMON_HPP

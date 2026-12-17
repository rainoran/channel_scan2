#pragma once
#pragma once
#ifndef EPG_HTML_SLIM_TIMETABLE_HPP
#define EPG_HTML_SLIM_TIMETABLE_HPP

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <string>

namespace EpgHtmlSlim::Timetable
{
    // Timetable-specific layout. The shell/menu are managed by EpgHtmlSlim.cpp.
    std::string BuildCss();

    // Append ES2018 timetable helpers to the caller's script after its state
    // and msg() declarations. Keep the caller in charge of lifecycle/navigation.
    void AppendJs(std::string& javascript);
}

#endif // EPG_HTML_SLIM_TIMETABLE_HPP

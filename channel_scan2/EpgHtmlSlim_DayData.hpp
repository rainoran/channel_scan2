#pragma once
#pragma once
#ifndef EPG_HTML_SLIM_DAY_DATA_HPP
#define EPG_HTML_SLIM_DAY_DATA_HPP

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "EpgHtmlSlim.hpp"
#include <filesystem>

namespace EpgHtmlSlim::DayData
{
    // Receives a detached copy of SharedData; it does not own or release inputs.
    // Writes the selected non-archive broadcast days and manifest.json.
    // Publishes manifest LAST so its references always point to completed JSON.
    bool Generate(const Context& context,
        const SharedData& detachedData,
        const std::filesystem::path& slimDirectory,
        Result& result);
}

#endif // EPG_HTML_SLIM_DAY_DATA_HPP

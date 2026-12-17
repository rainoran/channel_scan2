#pragma once
#ifndef EPG_HTML_SLIM_SERVICE_MAP_HPP
#define EPG_HTML_SLIM_SERVICE_MAP_HPP

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "EpgHtmlSlim.hpp"
#include <cstddef>
#include <cstdint>
#include <vector>

namespace EpgHtmlSlim::ServiceMap
{
    struct Result
    {
        std::size_t loadedServices = 0;
        std::size_t matchedEntries = 0;
        std::size_t correctedNames = 0;
        std::size_t missingEntries = 0;
        bool fileLoaded = false;
    };

    // Only modifies the parent's detached copy; never edits source SharedData.
    // Read-only channel list; does not change EIT capture/enable settings.
    Result Resolve(const Context& context, SharedData& data);

    // Write lightweight channel names for Slim filters from channellist_spaceX.ch.
    bool WriteChannelChoices(const Context& context, const std::filesystem::path& outPath);

    // Read registered services (not the currently visible program rows).
    // For each physical channel, the smallest SID is main.
    std::vector<std::uint16_t> SubchannelSids(const Context& context);
}

#endif // EPG_HTML_SLIM_SERVICE_MAP_HPP

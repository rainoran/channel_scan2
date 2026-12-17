#pragma once
#pragma once
#ifndef TSCEPG_TS_OUTPUT_PLUGIN_API_HPP
#define TSCEPG_TS_OUTPUT_PLUGIN_API_HPP

// C++20 / Windows / x86+x64. Exported ABI must use POD, no STL/Win32 handles.
#include <cstddef>
#include <cstdint>

namespace TscepgTsOutputApi {
    inline constexpr std::uint32_t kVersion = 1u;
    inline constexpr std::uint32_t kFeatureOutputFilter = 0x00000001u;
    inline constexpr std::size_t kTsPacketBytes = 188u;

    using Emit = std::int32_t(__cdecl*)(
        void* user, const std::uint8_t* bytes, std::size_t count);

    using Open = void* (__cdecl*)();
    using Process = std::int32_t(__cdecl*)(
        void* instance, const std::uint8_t* bytes, std::size_t count,
        Emit emit, void* user);
    using Flush = std::int32_t(__cdecl*)(
        void* instance, Emit emit, void* user);
    using Close = void(__cdecl*)(void* instance);

    struct Api {
        std::uint32_t structSize = sizeof(Api);
        std::uint32_t version = kVersion;
        std::uint32_t features = 0;
        std::uint32_t reserved = 0;
        Open open = nullptr;
        Process process = nullptr;
        Flush flush = nullptr;
        Close close = nullptr;
    };

    using Query = std::int32_t(__cdecl*)(std::uint32_t version, Api* out);
} // namespace TscepgTsOutputApi

// Export name (not C++ mangled): TSCEPG_QueryTsOutputPlugin
#endif // TSCEPG_TS_OUTPUT_PLUGIN_API_HPP

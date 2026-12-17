#pragma once
#pragma once
#ifndef TSCEPG_TS_OUTPUT_FILTER_PORT_HPP
#define TSCEPG_TS_OUTPUT_FILTER_PORT_HPP

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <Windows.h>
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include "TscepgTsOutputPluginApi.hpp"

// A session-local optional TS output filter. Not shareable between threads.
// Open before receiving/reading; Finish then Reset after the worker stops.
class TscepgTsOutputFilterPort final {
public:
    using Emit = TscepgTsOutputApi::Emit;

    TscepgTsOutputFilterPort() noexcept = default;
    ~TscepgTsOutputFilterPort() noexcept { Reset(); } // fallback only

    TscepgTsOutputFilterPort(const TscepgTsOutputFilterPort&) = delete;
    TscepgTsOutputFilterPort& operator=(const TscepgTsOutputFilterPort&) = delete;
    TscepgTsOutputFilterPort(TscepgTsOutputFilterPort&&) = delete;
    TscepgTsOutputFilterPort& operator=(TscepgTsOutputFilterPort&&) = delete;

    [[nodiscard]] bool Open(bool enable, std::wstring& error) noexcept;
    [[nodiscard]] bool Active() const noexcept { return instance_ != nullptr; }
    [[nodiscard]] bool Process(
        const std::uint8_t* p, std::size_t n,
        Emit emit, void* user, std::wstring& error) noexcept;
    [[nodiscard]] bool Finish(
        Emit emit, void* user, std::wstring& error) noexcept;
    void Reset() noexcept;

private:
    struct CheckedSink final {
        Emit downstream = nullptr;
        void* downstreamUser = nullptr;
        bool failed = false;
    };

    static std::int32_t __cdecl CheckedEmit_(
        void* user, const std::uint8_t* p, std::size_t n) noexcept;

    [[nodiscard]] bool Send_(
        const std::uint8_t* p, std::size_t n,
        Emit emit, void* user, std::wstring& error) noexcept;

    HMODULE library_ = nullptr;
    TscepgTsOutputApi::Api api_{};
    void* instance_ = nullptr;
    std::array<std::uint8_t, TscepgTsOutputApi::kTsPacketBytes> remain_{};
    std::size_t remainSize_ = 0;
    bool failed_ = false;
    bool finished_ = false;
};

#endif // TSCEPG_TS_OUTPUT_FILTER_PORT_HPP

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "TscepgTsOutputFilterPort.hpp"
#include <algorithm>
#include <cstring>
#include <filesystem>
#include <limits>

namespace {
    std::filesystem::path PluginPath_() {
        std::wstring exePath(32768, L'\0');
        const DWORD n = ::GetModuleFileNameW(
            nullptr, exePath.data(), static_cast<DWORD>(exePath.size()));
        if (n == 0 || n >= exePath.size()) return {};
        exePath.resize(n);
        const auto pluginDir = std::filesystem::path(exePath).parent_path() / L"plugins";
        const auto primary = pluginDir / L"B25Plugin.dll";
        const auto attr = ::GetFileAttributesW(primary.wstring().c_str());
        if (attr != INVALID_FILE_ATTRIBUTES &&
            (attr & FILE_ATTRIBUTE_DIRECTORY) == 0) return primary;
        return pluginDir / L"TsOutput" / L"B25Plugin.dll";
    }
    bool Exists_(const std::filesystem::path& p) noexcept {
        const std::wstring pathWide = p.wstring();
        const DWORD attr = ::GetFileAttributesW(pathWide.c_str());
        return attr != INVALID_FILE_ATTRIBUTES &&
            (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
    }
    bool ValidPacketBlock_(const std::uint8_t* p, std::size_t n) noexcept {
        if (!p || !n || n % TscepgTsOutputApi::kTsPacketBytes) return false;
        for (std::size_t i = 0; i < n; i += TscepgTsOutputApi::kTsPacketBytes)
            if (p[i] != 0x47u) return false;
        return true;
    }
}

bool TscepgTsOutputFilterPort::Open(bool enable, std::wstring& error) noexcept {
    Reset();
    error.clear();
    if (!enable) return true;
    try {
        const auto path = PluginPath_();
        if (path.empty()) { error = L"実行ファイルの場所を取得できません。"; return false; }
        if (!Exists_(path)) return true;  // default: raw TS
        const std::wstring pluginPathWide = path.wstring();
        library_ = ::LoadLibraryExW(pluginPathWide.c_str(), nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!library_) { error = L"TS出力DLLの読み込みに失敗しました: " + path.wstring(); Reset(); return false; }
        auto query = reinterpret_cast<TscepgTsOutputApi::Query>(
            ::GetProcAddress(library_, "TSCEPG_QueryTsOutputPlugin"));
        if (!query) { error = L"TS出力DLLのAPIが見つかりません。"; Reset(); return false; }
        TscepgTsOutputApi::Api api{};
        if (query(TscepgTsOutputApi::kVersion, &api) == 0 ||
            api.structSize != sizeof(api) ||
            api.version != TscepgTsOutputApi::kVersion ||
            (api.features & TscepgTsOutputApi::kFeatureOutputFilter) == 0 ||
            !api.open || !api.process || !api.flush || !api.close) {
            error = L"TS出力DLLのバージョン・機能定義が不正です。";
            Reset(); return false;
        }
        api_ = api;
        instance_ = api_.open();
        if (!instance_) { error = L"TS出力DLLの初期化に失敗しました。B-CAS/ライブラリを確認してください。"; Reset(); return false; }
        return true;
    }
    catch (...) {
        error = L"TS出力DLLの初期化中に例外が発生しました。";
        Reset(); return false;
    }
}

std::int32_t __cdecl TscepgTsOutputFilterPort::CheckedEmit_(
    void* user, const std::uint8_t* p, std::size_t n) noexcept {
    auto* sink = static_cast<CheckedSink*>(user);
    if (!sink || sink->failed || !sink->downstream || !ValidPacketBlock_(p, n)) {
        if (sink) sink->failed = true;
        return 0;
    }
    try {
        if (!sink->downstream(sink->downstreamUser, p, n)) {
            sink->failed = true;
            return 0;
        }
        return 1;
    }
    catch (...) { sink->failed = true; return 0; }
}

bool TscepgTsOutputFilterPort::Send_(
    const std::uint8_t* p, std::size_t n,
    Emit emit, void* user, std::wstring& error) noexcept {
    if (n == 0) return true;
    if (!ValidPacketBlock_(p, n)) {
        failed_ = true; error = L"TS入力の188バイト境界または同期バイトが不正です。";
        return false;
    }
    CheckedSink sink{ emit,user,false };
    try {
        if (api_.process(instance_, p, n, &CheckedEmit_, &sink) == 0 || sink.failed) {
            failed_ = true;
            error = L"TS出力プラグインの加工処理が失敗しました。";
            return false;
        }
        return true;
    }
    catch (...) {
        failed_ = true; error = L"TS出力プラグインの処理中に例外が発生しました。";
        return false;
    }
}

bool TscepgTsOutputFilterPort::Process(
    const std::uint8_t* p, std::size_t n,
    Emit emit, void* user, std::wstring& error) noexcept {
    error.clear();
    if (!p || n == 0 || !emit || failed_ || finished_) {
        error = L"TS出力フックの引数または状態が無効です。";
        return false;
    }
    // Raw path is normally bypassed by callers; this is a safe fallback.
    if (!Active()) {
        try { return emit(user, p, n) != 0; }
        catch (...) { return false; }
    }
    constexpr std::size_t k = TscepgTsOutputApi::kTsPacketBytes;
    if (remainSize_) {
        const std::size_t take = (std::min)(k - remainSize_, n);
        std::memcpy(remain_.data() + remainSize_, p, take);
        remainSize_ += take; p += take; n -= take;
        if (remainSize_ == k) {
            if (!Send_(remain_.data(), k, emit, user, error)) return false;
            remainSize_ = 0;
        }
    }
    const std::size_t full = (n / k) * k;
    if (full && !Send_(p, full, emit, user, error)) return false;
    p += full; n -= full;
    if (n) { std::memcpy(remain_.data(), p, n); remainSize_ = n; }
    return true;
}

bool TscepgTsOutputFilterPort::Finish(
    Emit emit, void* user, std::wstring& error) noexcept {
    error.clear();
    if (finished_) return !failed_;
    if (failed_) { error = L"TS出力プラグインが失敗状態です。"; return false; }
    if (!Active()) { finished_ = true; return true; }
    if (!emit || remainSize_) {
        error = L"TS出力プラグインの入力末尾に不完全なパケットがあります。";
        failed_ = true; return false;
    }
    CheckedSink sink{ emit,user,false };
    try {
        if (!api_.flush(instance_, &CheckedEmit_, &sink) || sink.failed) {
            failed_ = true;
            error = L"TS出力プラグインのFlushが失敗しました。";
            return false;
        }
        finished_ = true;
        return true;
    }
    catch (...) {
        failed_ = true; error = L"TS出力プラグインのFlush中に例外が発生しました。";
        return false;
    }
}

void TscepgTsOutputFilterPort::Reset() noexcept {
    if (instance_ && api_.close) {
        try { api_.close(instance_); }
        catch (...) {}
    }
    instance_ = nullptr;
    api_ = {};
    if (library_) { ::FreeLibrary(library_); library_ = nullptr; }
    remainSize_ = 0;
    failed_ = false;
    finished_ = false;
}

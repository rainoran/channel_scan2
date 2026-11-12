#pragma once
#pragma once
#ifndef EPG_HTML_SLIM_HPP
#define EPG_HTML_SLIM_HPP

#ifndef NOMINMAX
#define NOMINMAX
#endif

#include "EpgHtmlLite.hpp"

#include <filesystem>
#include <functional>
#include <string>
#include <vector>

namespace EpgHtmlSlim
{
    // Lite と同一の番組データを使用する。既存の Lite の型定義は変更しない。
    using ProgramEntry = EpgHtmlLite::ProgramEntry;
    using SharedData = EpgHtmlLite::SharedData;

    struct Context
    {
        // epg_out を指定する。Slim は必ず epg_out/slim 以下へ生成する。
        std::filesystem::path outputDir;
        std::wstring title = L"EPG Slim";
        int space = 0;
        int futureDays = 8;
        int pastKeepDays = 30;
        const SharedData* sharedData = nullptr;

        // 入力データを独立コピーした後に一度だけ呼ぶ（任意）。
        // false / 例外の場合は生成処理を中止する。
        std::function<bool()> releaseInputResources;
    };

    struct Result
    {
        bool success = false;
        std::wstring indexPath;
        std::vector<std::wstring> generatedFiles;
        std::wstring errorMessage;
    };

    // 既存の epg_out/index.html と Lite 出力を上書きしない。
    // 入口: epg_out/slim/index.html
    bool Generate(const Context& ctx, Result* outResult = nullptr);
}

#endif // EPG_HTML_SLIM_HPP

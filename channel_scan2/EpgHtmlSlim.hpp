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
        // epg_out を指定する。index.html は直下、補助ファイルは slim/ に生成する。
        std::filesystem::path outputDir;
        std::wstring title = L"EPG Slim";
        int space = 0;
        int futureDays = 8;
        int pastKeepDays = 30; // 互換設定。通常番組表に過去分は読み込まない。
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

    // Slim 選択時には epg_out/index.html を生成する（既存トップページを置換）。
    // 補助ファイルは epg_out/slim/ に保存し、Lite の日別データは変更しない。
    bool Generate(const Context& ctx, Result* outResult = nullptr);
}

#endif // EPG_HTML_SLIM_HPP

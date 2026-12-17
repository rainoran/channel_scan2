#pragma once
#ifndef EPG_HTML_SLIM_EIT_READER_HPP
#define EPG_HTML_SLIM_EIT_READER_HPP

#include "EpgHtmlSlim.hpp"
#include <cstddef>
#include <filesystem>
#include <string>

namespace EpgHtmlSlim::EitReader {
    struct ReadStats {
        std::size_t blocks = 0;
        std::size_t valid = 0;
        std::size_t invalid = 0;
        std::size_t replaced = 0;
        std::size_t missingTitle = 0;
        std::size_t missingIdentity = 0;
        std::size_t invalidStart = 0;
        std::size_t invalidText = 0;
        std::size_t missingDuration = 0;
        std::size_t lines = 0;
    };

    // EpgMerged_spaceX_All_EIT.epg の UTF-8 EIT テキストを直接読み込む。
    // 成功時のみ result に確定データを反映し、失敗時は従来データを変更しない。
    bool Read(const std::filesystem::path& path,
        int space,
        SharedData& result,
        ReadStats& stats,
        std::wstring& error);
}

#endif // EPG_HTML_SLIM_EIT_READER_HPP

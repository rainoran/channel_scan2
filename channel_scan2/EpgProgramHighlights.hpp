#pragma once
#ifndef EPG_PROGRAM_HIGHLIGHTS_HPP
#define EPG_PROGRAM_HIGHLIGHTS_HPP

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// Standalone EPG classifier: no BonDriver, GUI or WinAPI dependency.
namespace EpgProgramHighlights {
    enum class Kind : std::uint8_t { Recommended, NewProgram, Finale };

    struct Program {
        int space = 0;
        std::uint32_t serviceId = 0;
        std::uint32_t eventId = 0;
        std::wstring broadcastDateKey;
        std::wstring startTime;
        std::wstring service;
        std::wstring title;
        std::wstring description;
        std::wstring genre;
    };
    struct Finding {
        Program program;
        Kind kind = Kind::Recommended;
        int score = 0;
        bool explicitMarker = false;
        // Only public program metadata is exposed; user history is never serialized.
        std::wstring reason;
    };
    struct ReservationSample {
        std::wstring title;
        std::wstring genre;
        std::wstring description; // Prefer explicit cast/performer credits.
        std::wstring broadcastDateKey;
        bool autoReserved = false;
        bool enabled = true;
        // Set only for a clearly user-disabled individual reservation.
        // Disabling an automatic reservation RULE must not set this flag.
        bool disabledByUser = false;
        bool recordingCompleted = false; // Only set by an explicit recording-result event.
        std::wstring startTime;
        std::uint32_t serviceId = 0;
        std::uint32_t eventId = 0;
        int space = -1;
    };
    struct Preference {
        std::wstring key;
        double weight = 0.0;
        std::uint32_t samples = 0;
    };
    struct UserPreferenceProfile {
        std::vector<Preference> genres;
        std::vector<Preference> performers;
        std::vector<Preference> series; // exact work/season
        std::vector<Preference> seriesFamilies; // related seasons, weaker match
        // Excluded single episodes; no global genre/actor downranking.
        struct ExcludedEpisode {
            int space = -1;
            std::uint32_t serviceId = 0;
            std::uint32_t eventId = 0;
            std::wstring date;
            std::wstring time;
            std::wstring title;
        };
        std::vector<ExcludedEpisode> excludedEpisodes;
        std::size_t analyzedReservations = 0;
    };

    // Only explicit credit labels in descriptions produce performer tokens.
    std::vector<std::wstring> ExtractPerformers(std::wstring_view description);
    UserPreferenceProfile AnalyzeHistory(std::span<const ReservationSample> history);
    // Reads existing reservation view snapshot; missing file -> empty profile.
    // TSV: UTF-8 (with/without BOM) or UTF-16LE BOM, max 8 MiB.
    UserPreferenceProfile LoadReservationView(const std::filesystem::path& path);

    // Persistent preference learning. Files are private local cache (UTF-8 TSV).
    // The snapshot import is idempotent: repeated EPG builds do not add evidence.
    // Missing snapshot does not erase historical learning.
    // These functions never create recording reservations or invoke AI plugins.
    enum class LearningAction : std::uint8_t {
        ManualReservation,
        AutomaticReservation,
        RecordingCompleted,
        UserDisabledEpisode,
        UserReenabledEpisode
    };
    struct LearningEvent {
        ReservationSample sample;
        LearningAction action = LearningAction::ManualReservation;
    };
    struct LearningStoreStats {
        std::size_t storedEpisodes = 0;
        std::size_t addedEpisodes = 0;
        std::size_t updatedEpisodes = 0;
    };
    // Import only a valid TSV snapshot. A missing/invalid snapshot is not learned.
    bool ImportReservationSnapshot(const std::filesystem::path& storeDirectory,
        const std::filesystem::path& reservationViewPath,
        LearningStoreStats* stats = nullptr);
    // The reservation manager may explicitly notify confirmed events later.
    bool RecordLearningEvent(const std::filesystem::path& storeDirectory,
        const LearningEvent& event);
    UserPreferenceProfile LoadLearningProfile(const std::filesystem::path& storeDirectory);

    // AI adapter: optional, precomputed, bounded ranking suggestions.
    // No callbacks, networking or private user history are exposed here.
    // The caller owns AI execution and must keep it off TS/BonDriver threads.
    struct AiCandidate {
        int space = 0;
        std::uint32_t serviceId = 0, eventId = 0;
        std::wstring date, time, title, genre;
        int ruleScore = 0;
    };
    struct AiScoreSuggestion {
        int space = 0;
        std::uint32_t serviceId = 0, eventId = 0;
        std::wstring date, time;
        int scoreDelta = 0; // clamped to [-20, +20]
    };
    std::vector<AiCandidate> BuildAiCandidates(
        std::span<const Program> programs, const UserPreferenceProfile& profile);
    std::vector<Finding> ClassifyWithAiSuggestions(
        std::span<const Program> programs, const UserPreferenceProfile& profile,
        std::span<const AiScoreSuggestion> suggestions,
        std::size_t maxPerCategory = 48);

    // Read-only tracker derived from the same profile as recommendations.
    // This is NOT a confirmed reservation or recording-completion state.
    struct SeriesTracking {
        std::wstring seriesKey;
        std::uint32_t historySamples = 0;
        double preferenceWeight = 0.0;
        Program upcoming;
        bool hasUpcoming = false;
        bool relatedSeason = false;
        bool excludedEpisode = false;
    };
    std::vector<SeriesTracking> BuildSeriesTracking(
        std::span<const Program> programs,
        const UserPreferenceProfile& profile,
        std::size_t maxSeries = 64);

    // Existing non-personalized API remains available.
    std::vector<Finding> Classify(std::span<const Program> programs,
        std::size_t maxPerCategory = 48);
    std::vector<Finding> ClassifyPersonalized(std::span<const Program> programs,
        const UserPreferenceProfile& profile,
        std::size_t maxPerCategory = 48);
}
#endif // EPG_PROGRAM_HIGHLIGHTS_HPP

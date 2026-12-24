#pragma once

#include <chrono>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

#include "AltTabPlus.Settings/Json.h"

namespace AltTabPlus::Engine
{
    // What the search learns from use: which window was picked for a
    // query ("learned shortcuts", from Contexts) and how often each app is activated
    // ("frequency"). Plain data with JSON round-tripping; the engine owns one, on its thread,
    // and saves it to search-history.json in the local data folder (never synced: it holds
    // window titles). Time comes in as a parameter so tests control it.
    class SearchMemory
    {
    public:
        using TimePoint = std::chrono::system_clock::time_point;

        static constexpr std::size_t kMaxChoices = 500;
        // Activations count half as much after this long, and are forgotten after kForgetAfter.
        static constexpr std::chrono::hours kHalfLife{24 * 7};
        static constexpr std::chrono::hours kForgetAfter{24 * 60};

        struct Choice
        {
            std::wstring query; // Normalize()d
            std::wstring appKey;
            std::wstring title; // the window's title then
            bool operator==(const Choice&) const = default;
        };

        // The query as remembered: folded (case and accents), trimmed, single-spaced.
        static std::wstring Normalize(std::wstring_view query);
        // A title with its digits taken out, so "Inbox (3)" and "Inbox (12)" count as the same window.
        static std::wstring TitlePattern(std::wstring_view title);

        // The user picked this window for this query; the newest choice per query wins, and the
        // least recently used ones go past kMaxChoices.
        void RememberChoice(std::wstring_view query, std::wstring appKey, std::wstring title);
        const Choice* ChoiceFor(std::wstring_view query) const;
        // How well a window fits a remembered choice: 2 = same app and title pattern, 1 = same
        // app, 0 = neither (the search's priority for it).
        static int Fit(const Choice& choice, std::wstring_view appKey, std::wstring_view title);
        std::size_t ChoiceCount() const noexcept { return m_choices.size(); }

        // An app was activated (any way: switcher, search, shortcut).
        void NoteActivation(const std::wstring& appKey, TimePoint now);
        // Its activations, each worth less the older it is (half after kHalfLife).
        double Frequency(const std::wstring& appKey, TimePoint now) const;
        // The ranking factor: 1 for apps never used, up to 1 + strength for the most used.
        double FrequencyWeight(const std::wstring& appKey, TimePoint now, double strength) const;

        // Predicting the next window (setting switcher.predict). The user went from `from` to
        // `to`; `before` is the app they were in before `from`. Only app names are kept.
        void NoteSwitch(const std::wstring& from, const std::wstring& before, const std::wstring& to, TimePoint now);
        // Where they usually go from here, or empty when it isn't clear: it takes at least
        // kPredictSwitches (recent ones count most) and kPredictShare of them to the same app.
        // What happened after the same two apps counts first, then after `from` alone.
        std::wstring PredictNext(const std::wstring& from, const std::wstring& before, TimePoint now) const;
        static constexpr double kPredictSwitches    = 3.0;
        static constexpr double kPredictShare       = 0.6;
        static constexpr std::size_t kMaxSituations = 400;

        void Clear();
        bool Empty() const noexcept { return m_choices.empty() && m_usage.empty() && m_switches.empty(); }

        Settings::Json ToJson(TimePoint now) const;
        static SearchMemory FromJson(const Settings::Json& json);
        // search-history.json: a missing or broken file gives an empty memory.
        static SearchMemory Load(const std::filesystem::path& file);
        bool Save(const std::filesystem::path& file, TimePoint now) const;

    private:
        struct Usage
        {
            double score = 0; // decayed count at `at`
            TimePoint at{};
        };
        static double Decay(TimePoint from, TimePoint to);

        std::vector<Choice> m_choices; // most recently used first
        std::map<std::wstring, Usage> m_usage;
        // Per situation (the app, or "app\nthe one before"): how often each app came next.
        std::map<std::wstring, std::map<std::wstring, Usage>> m_switches;
    };
}

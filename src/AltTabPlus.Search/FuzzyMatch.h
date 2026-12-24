#pragma once

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace AltTabPlus::Search
{
    // A run of matched characters, for highlighting.
    struct Range
    {
        int start                           = 0;
        int length                          = 0;
        bool operator==(const Range&) const = default;
    };

    // Case folding for matching, without locales: ASCII, Latin-1, Latin Extended-A, Greek and
    // Cyrillic. Other characters are returned unchanged.
    wchar_t FoldCase(wchar_t c) noexcept;

    // How a term has to appear in a field (setting search.mode).
    enum class MatchMode
    {
        Fuzzy,      // in order, gaps allowed (fzf-style); the default
        WordPrefix, // a run of the text starting where a word (or camelCase hump) starts
        Substring,  // a run of the text anywhere
    };

    struct MatchOptions
    {
        MatchMode mode = MatchMode::Fuzzy;
        bool fold      = true; // accent and width folding (Fold.h); case is always folded
    };

    // What the user typed: whitespace-separated terms, folded. Every term must match.
    class Pattern
    {
    public:
        Pattern() = default;
        explicit Pattern(std::wstring_view text, bool fold = true);

        bool Empty() const noexcept { return m_terms.empty(); }
        const std::vector<std::wstring>& Terms() const noexcept { return m_terms; }
        // The terms joined by single spaces: what a field must equal to be an exact match.
        const std::wstring& Whole() const noexcept { return m_whole; }
        bool Folded() const noexcept { return m_fold; }

    private:
        std::vector<std::wstring> m_terms;
        std::wstring m_whole;
        bool m_fold = true;
    };

    struct TermMatch
    {
        int score = 0;
        std::vector<int> positions; // indexes into the text, ascending
    };

    // Scores one (already case-folded) term against `text` the way fzf does:
    // the best alignment of the term as a subsequence, rewarding matches at the start,
    // after spaces and punctuation, at camelCase humps and in consecutive runs, and penalising
    // gaps. Nothing if the term isn't a subsequence. Reuses internal buffers, so keep one per
    // thread.
    class Matcher
    {
    public:
        std::optional<TermMatch> Match(std::wstring_view term, std::wstring_view text, MatchOptions options = {});

        // Scoring constants (fzf's values).
        static constexpr int kMatch           = 16;
        static constexpr int kGapStart        = -3;
        static constexpr int kGapExtension    = -1;
        static constexpr int kBoundary        = kMatch / 2;                // after punctuation
        static constexpr int kBoundaryWhite   = kBoundary + 2;             // after a space, or at the start
        static constexpr int kBoundaryDelim   = kBoundary + 1;             // after / \ - _ . : etc.
        static constexpr int kCamel           = kBoundary + kGapExtension; // aB, a1
        static constexpr int kConsecutive     = -(kGapStart + kGapExtension);
        static constexpr int kFirstCharFactor = 2;
        static constexpr std::size_t kMaxText = 512; // longer texts are matched on their start
        static constexpr std::size_t kMaxTerm = 64;

        // A term that is probably a misspelling of the start of a word in `text`: "chorme" for
        // Chrome. One wrong, missing, extra or swapped letter is allowed from kTypoTerm letters,
        // two from kTwoTypoTerm; the first letter has to be right (or swapped with the second),
        // which keeps the guesses sensible and the search fast. Fewer mistakes score higher.
        std::optional<TermMatch> MatchTypo(std::wstring_view term, std::wstring_view text, bool fold);
        static constexpr std::size_t kTypoTerm    = 4;
        static constexpr std::size_t kTwoTypoTerm = 8;

    private:
        void Prepare(std::wstring_view text, std::size_t n);
        std::optional<TermMatch> MatchRun(std::wstring_view term, std::size_t n, bool wordStart);

        std::vector<int> m_bonus;
        std::vector<wchar_t> m_folded;
        std::vector<int> m_score; // best score with term[i] at text[j], or kNone
        std::vector<int> m_run;   // length of the consecutive run ending there
        std::vector<int> m_from;  // where term[i-1] was matched for that score
    };

    // One searchable entry.
    struct Candidate
    {
        std::wstring_view title;
        std::wstring_view appName;
        int recency = 0; // 0 = most recently used
        // Other fields (process name, exe path, monitor, desktop, …; setting search.fields). They
        // match like the title but score at RankOptions::extraFieldFactor, so they never outrank
        // the same term found in the title or app name.
        std::span<const std::wstring_view> extras;
        double weight = 1.0; // multiplies the score (frequency, kind)
        int priority  = 0;   // higher sorts first among non-exact matches (learned shortcuts)
    };

    struct Hit
    {
        int index    = 0;   // into the candidates
        double score = 0.0; // match score × recency weight × candidate weight
        std::vector<Range> title;
        std::vector<Range> appName;
        bool exact = false; // the whole query equals the title or the app name
    };

    struct RankOptions
    {
        MatchMode mode          = MatchMode::Fuzzy;
        double recencyStrength  = 0.3; // RecencyWeight's boost for the most recent (0 = recency ignored)
        double extraFieldFactor = 0.5;
        // When nothing matches as typed, accept small spelling mistakes (Fuzzy mode only).
        bool typos = false;
    };

    // The candidates every term matches (in the title, the app name or an extra field), best
    // first: exact matches, then higher priority, then higher score; equal ones keep the input
    // order. An empty pattern matches everything, in input order, with no highlights.
    std::vector<Hit> Rank(const Pattern& pattern, std::span<const Candidate> candidates,
                          const RankOptions& options = {});

    // Recent windows rank a little higher: 1 + strength for the most recent (1.3 by default),
    // falling towards 1.0.
    double RecencyWeight(int recency, double strength = 0.3) noexcept;

    // Sorted, merged ranges from match positions.
    std::vector<Range> ToRanges(std::vector<int> positions);
}

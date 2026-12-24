#include "FuzzyMatch.h"

#include <algorithm>
#include <array>
#include <limits>

#include "Fold.h"

namespace AltTabPlus::Search
{
    namespace
    {
        constexpr int kNone = std::numeric_limits<int>::min() / 2;

        enum class CharClass
        {
            White,
            Delimiter,
            NonWord,
            Lower,
            Upper,
            Digit,
            Letter, // other scripts: no case humps
        };

        CharClass Classify(wchar_t c) noexcept
        {
            if (c >= L'a' && c <= L'z')
                return CharClass::Lower;
            if (c >= L'A' && c <= L'Z')
                return CharClass::Upper;
            if (c >= L'0' && c <= L'9')
                return CharClass::Digit;
            switch (c)
            {
            case L' ':
            case L'\t':
            case 0x3000: return CharClass::White;
            case L'/':
            case L'\\':
            case L'-':
            case L'_':
            case L'.':
            case L':':
            case L',':
            case L';':
            case L'|':
            case L'(':
            case L')':
            case L'[':
            case L']':
            case 0x2013: // en dash, as in "Document – Word"
            case 0x2014: return CharClass::Delimiter;
            default:     break;
            }
            if (c < 0x80)
                return CharClass::NonWord;
            if (FoldCase(c) != c)
                return CharClass::Upper;
            return CharClass::Letter;
        }

        bool IsWord(CharClass c) noexcept
        {
            return c == CharClass::Lower || c == CharClass::Upper || c == CharClass::Digit || c == CharClass::Letter;
        }

        int Bonus(CharClass previous, CharClass current) noexcept
        {
            if (IsWord(current))
            {
                switch (previous)
                {
                case CharClass::White:     return Matcher::kBoundaryWhite;
                case CharClass::Delimiter: return Matcher::kBoundaryDelim;
                case CharClass::NonWord:   return Matcher::kBoundary;
                default:                   break;
                }
                if (previous == CharClass::Lower && current == CharClass::Upper)
                    return Matcher::kCamel;
                if (previous != CharClass::Digit && current == CharClass::Digit)
                    return Matcher::kCamel;
                return 0;
            }
            return current == CharClass::White ? Matcher::kBoundaryWhite : Matcher::kBoundary;
        }
    }

    wchar_t FoldCase(wchar_t c) noexcept
    {
        if (c < 0x80)
            return (c >= L'A' && c <= L'Z') ? static_cast<wchar_t>(c + 0x20) : c;
        if (c >= 0xC0 && c <= 0xDE && c != 0xD7)
            return static_cast<wchar_t>(c + 0x20); // Latin-1
        if (c >= 0x100 && c <= 0x17F)              // Latin Extended-A: mostly upper/lower pairs
        {
            if (c == 0x130)
                return L'i';
            if (c == 0x178)
                return 0xFF;
            const bool evenUpper = (c <= 0x137) || (c >= 0x14A && c <= 0x177);
            const bool oddUpper  = (c >= 0x139 && c <= 0x148) || (c >= 0x179 && c <= 0x17E);
            if ((evenUpper && c % 2 == 0) || (oddUpper && c % 2 == 1))
                return static_cast<wchar_t>(c + 1);
            return c;
        }
        if (c >= 0x391 && c <= 0x3A9 && c != 0x3A2)
            return static_cast<wchar_t>(c + 0x20); // Greek
        if (c >= 0x410 && c <= 0x42F)
            return static_cast<wchar_t>(c + 0x20); // Cyrillic
        if (c >= 0x400 && c <= 0x40F)
            return static_cast<wchar_t>(c + 0x50);
        return c;
    }

    Pattern::Pattern(std::wstring_view text, bool fold) : m_fold(fold)
    {
        std::wstring term;
        for (const wchar_t c : text)
        {
            if (Classify(c) == CharClass::White)
            {
                if (!term.empty())
                    m_terms.push_back(std::move(term));
                term.clear();
            }
            else if (term.size() < Matcher::kMaxTerm)
            {
                term.push_back(FoldForSearch(c, fold));
            }
        }
        if (!term.empty())
            m_terms.push_back(std::move(term));
        for (const auto& t : m_terms)
        {
            if (!m_whole.empty())
                m_whole.push_back(L' ');
            m_whole += t;
        }
    }

    void Matcher::Prepare(std::wstring_view text, std::size_t n)
    {
        m_bonus.resize(n);
        CharClass previous = CharClass::White; // the start counts as a word start
        for (std::size_t j = 0; j < n; ++j)
        {
            const CharClass current = Classify(text[j]);
            m_bonus[j]              = Bonus(previous, current);
            previous                = current;
        }
    }

    // Substring and word-prefix modes: the term as one run. The best-placed run wins, scored the
    // way the fuzzy matcher scores a run, so the modes rank alike.
    std::optional<TermMatch> Matcher::MatchRun(std::wstring_view term, std::size_t n, bool wordStart)
    {
        const std::size_t m = term.size();
        int bestScore       = kNone;
        std::size_t bestAt  = 0;
        for (std::size_t s = 0; s + m <= n; ++s)
        {
            if (wordStart && m_bonus[s] < kCamel)
                continue;
            if (!std::equal(term.begin(), term.end(), m_folded.begin() + static_cast<std::ptrdiff_t>(s)))
                continue;
            const int first    = m_bonus[s];
            const int runBonus = std::max(first, static_cast<int>(kConsecutive));
            const int score    = kMatch + first * kFirstCharFactor + static_cast<int>(m - 1) * (kMatch + runBonus);
            if (score > bestScore)
            {
                bestScore = score;
                bestAt    = s;
            }
        }
        if (bestScore == kNone)
            return std::nullopt;
        TermMatch result;
        result.score = bestScore;
        result.positions.resize(m);
        for (std::size_t i = 0; i < m; ++i)
            result.positions[i] = static_cast<int>(bestAt + i);
        return result;
    }

    std::optional<TermMatch> Matcher::Match(std::wstring_view term, std::wstring_view text, MatchOptions options)
    {
        const std::size_t m = term.size();
        const std::size_t n = std::min(text.size(), kMaxText);
        if (m == 0 || m > n)
        {
            return m == 0 ? std::optional<TermMatch>(TermMatch{}) : std::nullopt;
        }

        // Fold once, and check it's a subsequence at all before the expensive part: most
        // windows don't match most queries.
        m_folded.resize(n);
        std::size_t next = 0;
        for (std::size_t j = 0; j < n; ++j)
        {
            m_folded[j] = FoldForSearch(text[j], options.fold);
            if (next < m && m_folded[j] == term[next])
                ++next;
        }
        if (next < m)
        {
            return std::nullopt;
        }

        Prepare(text, n);
        if (options.mode != MatchMode::Fuzzy)
        {
            return MatchRun(term, n, options.mode == MatchMode::WordPrefix);
        }

        m_score.assign(m * n, kNone);
        m_run.assign(m * n, 0);
        m_from.assign(m * n, -1);
        const auto at = [n](std::size_t i, std::size_t j) { return i * n + j; };

        for (std::size_t i = 0; i < m; ++i)
        {
            // Best "previous term character somewhere before j-1, then a gap" seen so far.
            int gapScore = kNone;
            int gapFrom  = -1;
            for (std::size_t j = i; j < n; ++j)
            {
                if (i > 0 && j >= 2)
                {
                    const int skipOne = m_score[at(i - 1, j - 2)];
                    if (gapScore != kNone)
                        gapScore += kGapExtension;
                    if (skipOne != kNone && skipOne + kGapStart > gapScore)
                    {
                        gapScore = skipOne + kGapStart;
                        gapFrom  = static_cast<int>(j - 2);
                    }
                }
                if (m_folded[j] != term[i])
                {
                    continue;
                }

                const int bonus = m_bonus[j];
                if (i == 0)
                {
                    m_score[at(i, j)] = kMatch + bonus * kFirstCharFactor;
                    m_run[at(i, j)]   = 1;
                    continue;
                }

                int best = kNone;
                int from = -1;
                int run  = 1;
                if (j >= 1 && m_score[at(i - 1, j - 1)] != kNone)
                {
                    // Continue a run: a run keeps the bonus of its first character.
                    const int previousRun = m_run[at(i - 1, j - 1)];
                    const int runStart    = static_cast<int>(j) - previousRun;
                    const int runBonus    = std::max(
                        {bonus, kConsecutive, runStart >= 0 ? m_bonus[static_cast<std::size_t>(runStart)] : 0});
                    best = m_score[at(i - 1, j - 1)] + kMatch + runBonus;
                    from = static_cast<int>(j - 1);
                    run  = previousRun + 1;
                }
                if (gapScore != kNone && gapScore + kMatch + bonus > best)
                {
                    best = gapScore + kMatch + bonus;
                    from = gapFrom;
                    run  = 1;
                }
                m_score[at(i, j)] = best;
                m_from[at(i, j)]  = from;
                m_run[at(i, j)]   = run;
            }
        }

        int bestScore = kNone;
        int bestEnd   = -1;
        for (std::size_t j = m - 1; j < n; ++j)
        {
            if (m_score[at(m - 1, j)] > bestScore)
            {
                bestScore = m_score[at(m - 1, j)];
                bestEnd   = static_cast<int>(j);
            }
        }
        if (bestScore == kNone)
        {
            return std::nullopt;
        }

        TermMatch result;
        result.score = bestScore;
        result.positions.resize(m);
        int j = bestEnd;
        for (std::size_t i = m; i-- > 0;)
        {
            result.positions[i] = j;
            j                   = m_from[at(i, static_cast<std::size_t>(j))];
        }
        return result;
    }

    std::optional<TermMatch> Matcher::MatchTypo(std::wstring_view term, std::wstring_view text, bool fold)
    {
        const std::size_t m = term.size();
        const std::size_t n = std::min(text.size(), kMaxText);
        if (m < kTypoTerm || m > kMaxTerm || n == 0)
            return std::nullopt;
        const int allowed = m >= kTwoTypoTerm ? 2 : 1;
        m_folded.resize(n);
        for (std::size_t j = 0; j < n; ++j)
            m_folded[j] = FoldForSearch(text[j], fold);
        Prepare(text, n);

        int bestDistance       = allowed + 1;
        std::size_t bestAt     = 0;
        std::size_t bestLength = 0;
        for (std::size_t s = 0; s < n && bestDistance > 1; ++s)
        {
            // Words start after spaces and punctuation, and at camelCase humps.
            if (m_bonus[s] < kCamel || !IsWord(Classify(text[s])))
                continue;
            const bool swapped = s + 1 < n && m_folded[s] == term[1] && m_folded[s + 1] == term[0];
            if (m_folded[s] != term[0] && !swapped)
                continue;
            // Edit distance with swaps between the term and every start of the word: row i holds
            // the distances of the term's first i letters to the word's first 0…width letters.
            const std::size_t width = std::min(n - s, m + static_cast<std::size_t>(allowed));
            std::array<std::array<int, kMaxTerm + 3>, 3> rows{};
            for (std::size_t w = 0; w <= width; ++w)
                rows[0][w] = static_cast<int>(w);
            for (std::size_t i = 1; i <= m; ++i)
            {
                auto& row          = rows[i % 3];
                const auto& above  = rows[(i + 2) % 3];
                const auto& above2 = rows[(i + 1) % 3];
                row[0]             = static_cast<int>(i);
                int least          = row[0];
                for (std::size_t w = 1; w <= width; ++w)
                {
                    const wchar_t c = m_folded[s + w - 1];
                    int cost = std::min({above[w] + 1, row[w - 1] + 1, above[w - 1] + (c == term[i - 1] ? 0 : 1)});
                    if (i > 1 && w > 1 && c == term[i - 2] && m_folded[s + w - 2] == term[i - 1])
                        cost = std::min(cost, above2[w - 2] + 1);
                    row[w] = cost;
                    least  = std::min(least, cost);
                }
                if (least > allowed)
                {
                    row.fill(allowed + 1); // too different already
                    break;
                }
                if (i < m)
                    continue;
                for (std::size_t w = 1; w <= width; ++w)
                {
                    if (row[w] < bestDistance)
                    {
                        bestDistance = row[w];
                        bestAt       = s;
                        bestLength   = w;
                    }
                }
            }
        }
        if (bestDistance > allowed)
            return std::nullopt;
        TermMatch result;
        result.score = static_cast<int>(m) * kMatch / (1 + bestDistance) + m_bonus[bestAt];
        for (std::size_t i = 0; i < bestLength; ++i)
            result.positions.push_back(static_cast<int>(bestAt + i));
        return result;
    }

    double RecencyWeight(int recency, double strength) noexcept
    {
        return 1.0 + std::max(0.0, strength) / (1.0 + 0.5 * std::max(0, recency));
    }

    std::vector<Range> ToRanges(std::vector<int> positions)
    {
        std::sort(positions.begin(), positions.end());
        positions.erase(std::unique(positions.begin(), positions.end()), positions.end());
        std::vector<Range> ranges;
        for (const int position : positions)
        {
            if (!ranges.empty() && ranges.back().start + ranges.back().length == position)
                ++ranges.back().length;
            else
                ranges.push_back({position, 1});
        }
        return ranges;
    }

    namespace
    {
        // The field, folded, with runs of spaces collapsed and spaces at either end ignored,
        // equals the whole query.
        bool EqualsQuery(std::wstring_view field, const std::wstring& whole, bool fold) noexcept
        {
            if (whole.empty() || field.size() < whole.size())
                return false;
            std::size_t q     = 0;
            bool pendingSpace = false;
            bool started      = false;
            for (const wchar_t raw : field)
            {
                const wchar_t c = FoldForSearch(raw, fold);
                if (Classify(c) == CharClass::White)
                {
                    pendingSpace = started;
                    continue;
                }
                if (pendingSpace)
                {
                    if (q >= whole.size() || whole[q] != L' ')
                        return false;
                    ++q;
                    pendingSpace = false;
                }
                if (q >= whole.size() || whole[q] != c)
                    return false;
                ++q;
                started = true;
            }
            return q == whole.size();
        }
    }

    std::vector<Hit> Rank(const Pattern& pattern, std::span<const Candidate> candidates, const RankOptions& options)
    {
        std::vector<Hit> hits;
        hits.reserve(candidates.size());
        if (pattern.Empty())
        {
            for (std::size_t i = 0; i < candidates.size(); ++i)
                hits.push_back({static_cast<int>(i), 0.0, {}, {}, false});
            return hits;
        }

        thread_local Matcher matcher;
        const MatchOptions matchOptions{options.mode, pattern.Folded()};
        std::vector<int> titlePositions;
        std::vector<int> appPositions;
        bool typos       = false; // the second pass: nothing matched as typed
        const auto match = [&](std::wstring_view term, std::wstring_view text)
        {
            auto found = matcher.Match(term, text, matchOptions);
            return found || !typos ? found : matcher.MatchTypo(term, text, matchOptions.fold);
        };
        const auto consider = [&](std::size_t i)
        {
            const Candidate& candidate = candidates[i];
            titlePositions.clear();
            appPositions.clear();
            double total = 0;
            bool matched = true;
            for (const auto& term : pattern.Terms())
            {
                auto inTitle = match(term, candidate.title);
                auto inApp   = match(term, candidate.appName);
                // The title is what people read, so it wins ties with the app name.
                if (inTitle && (!inApp || inTitle->score >= inApp->score))
                {
                    total += inTitle->score;
                    titlePositions.insert(titlePositions.end(), inTitle->positions.begin(), inTitle->positions.end());
                    continue;
                }
                if (inApp)
                {
                    total += inApp->score;
                    appPositions.insert(appPositions.end(), inApp->positions.begin(), inApp->positions.end());
                    continue;
                }
                // Extra fields count less and aren't highlighted (they aren't on the card).
                std::optional<int> best;
                for (const auto& extra : candidate.extras)
                {
                    if (auto inExtra = matcher.Match(term, extra, matchOptions)) // no guesses here
                        best = std::max(best.value_or(inExtra->score), inExtra->score);
                }
                if (!best)
                {
                    matched = false;
                    break;
                }
                total += *best * options.extraFieldFactor;
            }
            if (matched)
            {
                const bool exact = EqualsQuery(candidate.title, pattern.Whole(), pattern.Folded()) ||
                                   EqualsQuery(candidate.appName, pattern.Whole(), pattern.Folded());
                hits.push_back({static_cast<int>(i),
                                total * RecencyWeight(candidate.recency, options.recencyStrength) * candidate.weight,
                                ToRanges(titlePositions), ToRanges(appPositions), exact});
            }
        };
        for (std::size_t i = 0; i < candidates.size(); ++i)
            consider(i);
        if (hits.empty() && options.typos && options.mode == MatchMode::Fuzzy)
        {
            typos = true;
            for (std::size_t i = 0; i < candidates.size(); ++i)
                consider(i);
        }
        std::stable_sort(hits.begin(), hits.end(),
                         [&](const Hit& a, const Hit& b)
                         {
                             if (a.exact != b.exact)
                                 return a.exact;
                             const int pa = candidates[static_cast<std::size_t>(a.index)].priority;
                             const int pb = candidates[static_cast<std::size_t>(b.index)].priority;
                             if (pa != pb)
                                 return pa > pb;
                             return a.score > b.score;
                         });
        return hits;
    }
}

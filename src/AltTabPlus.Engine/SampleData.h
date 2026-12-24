#pragma once

#include <chrono>
#include <string>
#include <vector>

#include "StateSnapshot.h"

namespace AltTabPlus::Engine
{
    // Made-up windows for previews: the theme and layout editors and the layout designer.
    // Every set is the same each time, so screenshots and
    // tests are stable. Titles go through Tr. Pure.
    enum class SampleSet
    {
        Typical,    // six everyday windows
        One,        // a single window
        Eight,      // eight windows
        Sixty,      // sixty windows (scrolling, shrinking)
        LongTitles, // titles and paths far longer than a card
        States,     // minimised, maximised, not responding, administrator, pinned
        Elsewhere,  // on other monitors and virtual desktops
        Tabs,       // browser tabs as entries
    };

    const std::vector<SampleSet>& AllSampleSets();
    std::wstring SampleSetName(SampleSet set); // for the designer's picker

    std::vector<SwitcherEntry> SampleEntries(SampleSet set);
    // The moment the samples are shown at (a snapshot's openedAt), so {lastActivatedAgo} reads
    // "7 min", "14 min", … for them.
    std::chrono::steady_clock::time_point SampleNow();
}

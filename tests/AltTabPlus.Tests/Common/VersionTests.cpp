#include <gtest/gtest.h>

#include <filesystem>

#include "AltTabPlus.Common/Version.h"
#include "TestHelpers.h"

TEST(Version, MatchesTheVersionFile)
{
    const auto file =
        std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path() / "VERSION";
    std::string text = AltTabPlus::Tests::ReadFile(file);
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r' || text.back() == ' '))
        text.pop_back();
    EXPECT_EQ(std::string(AltTabPlus::Common::kVersion), text.substr(0, text.find('-')));
    EXPECT_GE(AltTabPlus::Common::kVersionMinor, 11);
}

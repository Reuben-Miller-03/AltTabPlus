#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Settings/Json.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Common;
namespace L = AltTabPlus::Common::Localization;

namespace
{
    class LocalizationTest : public ::testing::Test
    {
    protected:
        void TearDown() override { L::SetLanguage("en-US", folder.Path()); }
        AltTabPlus::Tests::TempDirectory folder;
    };
}

TEST_F(LocalizationTest, EnglishIsTheInlineText)
{
    EXPECT_EQ(L::SetLanguage("en-GB", folder.Path()), "en-US");
    EXPECT_EQ(Tr("tray.quit", L"&Quit AltTabPlus"), L"&Quit AltTabPlus");
}

TEST_F(LocalizationTest, TranslationsComeFromTheLanguageFileAndFallBackToEnglish)
{
    std::ofstream(folder.Path() / "de.json", std::ios::binary)
        << R"({ "tray.quit": "AltTabPlus &beenden", "first.title": "Willkommen\n\"Zeile\" ä" })";
    EXPECT_EQ(L::SetLanguage("de-AT", folder.Path()), "de") << "de-AT falls back to de";
    EXPECT_EQ(Tr("tray.quit", L"&Quit AltTabPlus"), L"AltTabPlus &beenden");
    EXPECT_EQ(Tr("first.title", L"Welcome"), L"Willkommen\n\"Zeile\" ä");
    EXPECT_EQ(Tr("not.translated", L"Settings"), L"Settings");
    EXPECT_EQ(L::SetLanguage("fr-FR", folder.Path()), "en-US") << "no file: English";
}

TEST_F(LocalizationTest, PseudoLocaleIsLongerAccentedAndBracketed)
{
    EXPECT_EQ(L::SetLanguage("qps-ploc", folder.Path()), "qps-ploc");
    const std::wstring text = Tr("any", L"Open settings");
    EXPECT_EQ(text.front(), L'[');
    EXPECT_EQ(text.back(), L']');
    EXPECT_GT(text.size(), std::wstring(L"Open settings").size() + 4);
    EXPECT_EQ(text.find(L"Open"), std::wstring::npos) << "letters are accented";
    EXPECT_NE(L::Pseudo(L"{0} windows").find(L"{0}"), std::wstring::npos) << "placeholders untouched";
}

TEST_F(LocalizationTest, ListsAvailableLanguages)
{
    std::ofstream(folder.Path() / "nl-NL.json") << "{}";
    const auto tags = L::Available(folder.Path());
    EXPECT_NE(std::find(tags.begin(), tags.end(), "nl-NL"), tags.end());
    EXPECT_NE(std::find(tags.begin(), tags.end(), "qps-ploc"), tags.end());
}

TEST_F(LocalizationTest, FormatFillsPlaceholdersInAnyOrder)
{
    EXPECT_EQ(L::Format(L"Step {0} of {1}", {L"2", L"3"}), L"Step 2 of 3");
    EXPECT_EQ(L::Format(L"{1}: {0} ({0})", {L"a", L"b"}), L"b: a (a)");
}

TEST_F(LocalizationTest, ReadsFilesWithAByteOrderMark)
{
    std::ofstream(folder.Path() / "nl.json", std::ios::binary) << "\xEF\xBB\xBF{ \"tray.quit\": \"\u0026Afsluiten\" }";
    L::SetLanguage("nl", folder.Path());
    EXPECT_EQ(Tr("tray.quit", L"&Quit AltTabPlus"), L"&Afsluiten");
}

TEST_F(LocalizationTest, ChineseGoesByScript)
{
    std::ofstream(folder.Path() / "zh-Hans.json", std::ios::binary) << R"({ "tray.quit": "退出" })";
    EXPECT_EQ(L::SetLanguage("zh-CN", folder.Path()), "zh-Hans");
    EXPECT_EQ(L::SetLanguage("zh-Hans-SG", folder.Path()), "zh-Hans");
    EXPECT_EQ(Tr("tray.quit", L"&Quit AltTabPlus"), L"退出");
    EXPECT_EQ(L::SetLanguage("zh-TW", folder.Path()), "en-US") << "Traditional readers don't get Simplified";
}

TEST_F(LocalizationTest, LanguagesAreListedByTheirOwnNames)
{
    std::ofstream(folder.Path() / "en-US.json") << "{}";
    const auto tags = L::Available(folder.Path());
    EXPECT_EQ(std::count(tags.begin(), tags.end(), "en-US"), 1) << "the translators' file isn't a second English";
    EXPECT_EQ(L::NativeName("de"), L"Deutsch");
    EXPECT_EQ(L::NativeName("fr"), L"Français");
    EXPECT_NE(L::NativeName("zh-Hans").find(L"中文"), std::wstring::npos);
}

namespace
{
    // {0}, {title}, … in the order they appear in the sorted text.
    std::vector<std::string> Placeholders(const std::string& text)
    {
        std::vector<std::string> found;
        for (auto at = text.find('{'); at != std::string::npos; at = text.find('{', at + 1))
        {
            if (const auto end = text.find('}', at); end != std::string::npos)
                found.push_back(text.substr(at, end - at + 1));
        }
        std::sort(found.begin(), found.end());
        return found;
    }

    AltTabPlus::Settings::Json ReadStrings(const std::filesystem::path& path)
    {
        const auto text = AltTabPlus::Settings::ReadTextFile(path);
        return text ? AltTabPlus::Settings::Json::parse(*text) : AltTabPlus::Settings::Json::object();
    }
}

// The files in strings/: a wrong placeholder shows "{0}" to the user or drops what it stood for.
TEST(Translations, MatchTheEnglishStrings)
{
    const auto folder =
        std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path() / "strings";
    const auto english = ReadStrings(folder / "en-US.json");
    ASSERT_GT(english.size(), 1000u);
    int languages = 0;
    for (const auto& file : std::filesystem::directory_iterator(folder))
    {
        if (file.path().filename() == "en-US.json" || file.path().extension() != ".json")
            continue;
        ++languages;
        SCOPED_TRACE(file.path().filename().string());
        const auto translated = ReadStrings(file.path());
        for (const auto& [id, value] : translated.items())
        {
            ASSERT_TRUE(english.contains(id)) << id << " isn't in en-US.json (renamed or removed?)";
            const auto text   = value.get<std::string>();
            const auto source = english[id].get<std::string>();
            EXPECT_FALSE(text.empty()) << id;
            EXPECT_EQ(Placeholders(text), Placeholders(source)) << id << ": " << text;
            EXPECT_EQ(text.back() == ' ', source.back() == ' ') << id << " is put before other text";
            if (id.rfind("tray.", 0) == 0)
            {
                EXPECT_EQ(text.find('&') != std::string::npos, source.find('&') != std::string::npos)
                    << id << " needs an access key";
            }
        }
        // New strings show in English until they're translated; a language that falls far behind
        // reads as broken.
        EXPECT_GE(translated.size() * 100, english.size() * 95) << "less than 95% translated";
    }
    EXPECT_GE(languages, 4);
}

#include <gtest/gtest.h>

#include <fstream>
#include <set>

#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Settings/Json.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Engine;
using AltTabPlus::Tests::TempDirectory;

TEST(AppConfig, DefaultsWithoutASettingsFile)
{
    TempDirectory folder;
    const AppConfig config = LoadAppConfig(folder.Path());
    EXPECT_EQ(config.engine.layoutName, "grid");
    EXPECT_EQ(config.engine.themeName, "windows-default");
    EXPECT_EQ(config.engine.keymapName, "windows");
    EXPECT_EQ(config.engine.customizationFolder, folder.Path());
    EXPECT_FALSE(config.engine.darkMode.has_value());
    EXPECT_EQ(config.engine.switcher.showDelay, std::chrono::milliseconds(100));
    ASSERT_EQ(config.engine.input.excludedProcesses.size(), 1u);
    EXPECT_EQ(config.engine.input.excludedProcesses[0], L"mstsc.exe");
}

TEST(AppConfig, ReadsTheSettingsFile)
{
    TempDirectory folder;
    std::ofstream(folder.Path() / "settings.json") << R"({
        "version": 1,
        "appearance": {"layout": "search-list", "theme": "nord", "colorMode": "light", "reducedMotion": "on"},
        "input": {"keymap": "vim", "excludedProcesses": []},
        "switcher": {"showDelayMs": 0}
    })";
    const AppConfig config = LoadAppConfig(folder.Path());
    EXPECT_TRUE(config.issues.empty());
    EXPECT_EQ(config.engine.layoutName, "search-list");
    EXPECT_EQ(config.engine.themeName, "nord");
    EXPECT_EQ(config.engine.keymapName, "vim");
    EXPECT_EQ(config.engine.darkMode, false);
    EXPECT_TRUE(config.reducedMotion);
    EXPECT_EQ(config.engine.switcher.showDelay, std::chrono::milliseconds(0));
    EXPECT_TRUE(config.engine.input.excludedProcesses.empty());
}

TEST(AppConfig, BadValuesFallBackAndAreReported)
{
    TempDirectory folder;
    std::ofstream(folder.Path() / "settings.json") << R"({"version": 1, "switcher": {"showDelayMs": 99999}})";
    const AppConfig config = LoadAppConfig(folder.Path());
    EXPECT_FALSE(config.issues.empty());
    EXPECT_EQ(config.engine.switcher.showDelay, std::chrono::milliseconds(100));
}

TEST(AppConfig, ActiveProfileIsLaidOverTheSettings)
{
    TempDirectory folder;
    std::ofstream(folder.Path() / "settings.json") << R"({"appearance": {"layout": "search-list", "theme": "nord"}})";
    std::ofstream(folder.Path() / "profiles.json") << R"({"profiles": [
        {"name": "Docked", "settings": {"appearance": {"theme": "dark"}}, "when": {"monitors": {"min": 2}}},
        {"name": "Plain", "settings": {"appearance": {"layout": "grid"}}}]})";
    AltTabPlus::Customization::SystemConditions one;
    one.monitors = 1;
    AltTabPlus::Customization::SystemConditions two;
    two.monitors = 2;

    const AppConfig single = LoadAppConfig(folder.Path(), one);
    EXPECT_EQ(single.activeProfile, "");
    EXPECT_EQ(single.engine.themeName, "nord");

    const AppConfig docked = LoadAppConfig(folder.Path(), two);
    EXPECT_EQ(docked.activeProfile, "Docked");
    EXPECT_EQ(docked.engine.themeName, "dark");
    EXPECT_EQ(docked.engine.layoutName, "search-list") << "settings the profile doesn't touch stay";

    std::ofstream(folder.Path() / "settings.json")
        << R"({"appearance": {"theme": "nord"}, "profiles": {"active": "Plain"}})";
    const AppConfig chosen = LoadAppConfig(folder.Path(), two);
    EXPECT_EQ(chosen.activeProfile, "Plain");
    EXPECT_EQ(chosen.chosenProfile, "Plain");
    EXPECT_EQ(chosen.engine.layoutName, "grid");
    EXPECT_EQ(chosen.engine.themeName, "nord");
}

TEST(AppConfig, PortableMarkerKeepsDataNextToTheExe)
{
    TempDirectory folder;
    EXPECT_FALSE(PortableDataFolder(folder.Path()));
    std::ofstream(folder.Path() / "portable") << "";
    ASSERT_TRUE(PortableDataFolder(folder.Path()));
    EXPECT_EQ(*PortableDataFolder(folder.Path()), folder.Path() / "data");
    std::filesystem::remove(folder.Path() / "portable");
    std::filesystem::create_directories(folder.Path() / "portable");
    EXPECT_FALSE(PortableDataFolder(folder.Path())) << "a folder called portable isn't the marker";
}

TEST(AppConfig, FullscreenAndLogLevelSettingsAreRead)
{
    TempDirectory folder;
    AppConfig config = LoadAppConfig(folder.Path());
    EXPECT_TRUE(config.engine.input.passThroughFullscreen);
    EXPECT_EQ(config.logLevel, AltTabPlus::Common::Log::Level::Info);
    std::ofstream(folder.Path() / "settings.json")
        << R"({"input": {"passThroughFullscreen": false}, "logging": {"level": "trace"}})";
    config = LoadAppConfig(folder.Path());
    EXPECT_FALSE(config.engine.input.passThroughFullscreen);
    EXPECT_EQ(config.logLevel, AltTabPlus::Common::Log::Level::Trace);
}

// A setting that's declared but never read shows a switch in Settings that does nothing.
TEST(AppConfig, EveryDeclaredSettingIsUsed)
{
    const auto source = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path() /
                        "src" / "AltTabPlus.Engine" / "AppConfig.cpp";
    const auto code   = AltTabPlus::Settings::ReadTextFile(source);
    ASSERT_TRUE(code.has_value());
    AltTabPlus::Settings::SettingsRegistry registry;
    AltTabPlus::Settings::RegisterCoreSettings(registry);
    // Read by the settings window's Gallery page and the first-run window, not by LoadAppConfig.
    const std::set<std::string> elsewhere = {"gallery.source", "general.firstRunDone"};
    for (const auto& setting : registry.All())
    {
        // The tab sources are read in a loop over their names.
        const bool tabSource =
            setting.key.starts_with("tabs.") && code->find("\"" + setting.key.substr(5) + "\"") != std::string::npos;
        EXPECT_TRUE(tabSource || elsewhere.contains(setting.key) ||
                    code->find("\"" + setting.key + "\"") != std::string::npos)
            << setting.key << " is declared in CoreSettings.cpp but LoadAppConfig never reads it";
    }
}

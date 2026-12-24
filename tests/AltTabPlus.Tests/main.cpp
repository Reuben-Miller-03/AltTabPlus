#include <gtest/gtest.h>

#include <Windows.h>
#include <objbase.h>

#include <algorithm>
#include <cctype>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <exception>

#include <filesystem>
#include <fstream>
#include <map>
#include <string>

#include "../../AltTabPlus.Setup/Payload.h"
#include "AltTabPlus.Common/CrashHandler.h"
#include "AltTabPlus.Customization/BuiltIns.h"
#include "AltTabPlus.Customization/CardTemplate.h"
#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Customization/DocumentEditor.h"
#include "AltTabPlus.Customization/Package.h"
#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Integrations/UiaTabSource.h"
#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.Settings/SettingsEditor.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"

namespace
{
    wchar_t g_markerPath[MAX_PATH * 2] = {};

    // Emergency cleanup used by the crash child: proves cleanup runs before the process dies.
    void WriteMarker(void*) noexcept
    {
        HANDLE file =
            CreateFileW(g_markerPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file != INVALID_HANDLE_VALUE)
        {
            CloseHandle(file);
        }
    }

    // AltTabPlus.Tests.exe --crash-child <dump folder> <access|terminate|abort>
    // Used by CrashHandlerTests to crash a separate process on purpose.
    [[noreturn]] void RunCrashChild(const char* folder, const char* kind)
    {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        wchar_t wideFolder[MAX_PATH * 2] = {};
        MultiByteToWideChar(CP_UTF8, 0, folder, -1, wideFolder, MAX_PATH * 2);
        swprintf_s(g_markerPath, L"%s\\cleanup-ran.txt", wideFolder);

        AltTabPlus::Common::Crash::Config config;
        config.directory = wideFolder;
        AltTabPlus::Common::Crash::Install(config);
        AltTabPlus::Common::Crash::AddEmergencyCleanup(&WriteMarker, nullptr);

        if (std::strcmp(kind, "terminate") == 0)
        {
            std::terminate();
        }
        if (std::strcmp(kind, "abort") == 0)
        {
            std::abort();
        }
        volatile int* null = nullptr;
        *null              = 1; // access violation
        std::_Exit(0);          // not reached
    }
}

namespace
{
    // AltTabPlus.Tests.exe --dump-strings <file.json>: the ids and English text of every setting,
    // command and settings page, which the UI translates by key.
    void AddNotes(const AltTabPlus::Settings::Json& schema, std::map<std::string, std::string>& strings)
    {
        if (!schema.contains("properties"))
            return;
        for (const auto& [name, field] : schema["properties"].items())
        {
            if (name == "version" || name == "$schema" || name == "template" || name == "panel" || name == "components")
                continue;
            if (field.contains("description"))
                strings["note." + name] = field["description"].get<std::string>();
            AddNotes(field, strings);
        }
    }

    int DumpStrings(const char* path)
    {
        AltTabPlus::Settings::SettingsRegistry settings;
        AltTabPlus::Settings::RegisterCoreSettings(settings);
        AltTabPlus::Input::CommandRegistry commands;
        AltTabPlus::Input::RegisterBuiltInCommands(commands);
        std::map<std::string, std::string> strings;
        for (const auto& definition : settings.All())
        {
            strings["setting." + definition.key + ".name"] = definition.displayName;
            if (!definition.description.empty())
                strings["setting." + definition.key + ".description"] = definition.description;
            for (std::size_t i = 0; i < definition.enumLabels.size(); ++i)
                strings["setting." + definition.key + ".value." + definition.enumValues[i]] = definition.enumLabels[i];
            if (!definition.note.empty())
                strings["setting." + definition.key + ".note"] = definition.note;
            for (const auto& preset : definition.presets)
                strings["preset." + preset.label] = preset.label;
            if (!definition.section.empty())
                strings["section." + definition.section] = definition.section;
        }
        for (const auto& group : settings.Groups())
        {
            strings["group." + group.name]                  = group.name;
            strings["group." + group.name + ".description"] = group.description;
        }
        for (const auto& page : AltTabPlus::Settings::BuildPages(settings))
        {
            strings["page." + page.title] = page.title;
            for (const auto& subpage : page.subpages)
            {
                strings["page." + page.title + "." + subpage.title]                  = subpage.title;
                strings["page." + page.title + "." + subpage.title + ".description"] = subpage.description;
            }
        }
        for (const auto& name : AltTabPlus::Customization::EditorNames())
            strings["name." + name] = AltTabPlus::Customization::PlainName(name);
        AddNotes(AltTabPlus::Customization::LayoutJsonSchema(), strings);
        for (AltTabPlus::Input::CommandIndex i = 0; i < commands.Count(); ++i)
        {
            const auto& info                        = commands.Info(i);
            strings["command." + info.id + ".name"] = info.displayName;
            if (!info.description.empty())
                strings["command." + info.id + ".description"] = info.description;
        }
        AltTabPlus::Settings::Json json = AltTabPlus::Settings::Json::object();
        for (const auto& [id, text] : strings)
            json[id] = text;
        std::ofstream(path, std::ios::binary) << json.dump(2);
        return 0;
    }

    // AltTabPlus.Tests.exe --layout-v2 <built-in layout> <name>: the layout as a format 2 file
    // whose card is the equivalent element template (for comparing v1 and v2 snapshots).
    int LayoutV2(const char* layoutName, const char* newName)
    {
        using namespace AltTabPlus::Customization;
        const Catalog catalog;
        auto layout         = catalog.LoadLayout(layoutName);
        layout.cardTemplate = std::make_shared<const CardTemplate>(TemplateFromV1(layout));
        layout.name         = newName;
        std::printf("%s\n", LayoutToJson(layout).dump(2).c_str());
        return 0;
    }

    // AltTabPlus.Tests.exe --pack <source folder> <out.alttabpack>: builds a gallery package
    // from a folder holding package.json and the themes/, layouts/,
    // keymaps/ and components/ it lists, with ExportPackage, then checks it the way an install
    // would. Non-zero, with the reasons, when either step fails.
    int Pack(const char* sourceFolder, const char* outFile)
    {
        using namespace AltTabPlus::Customization;
        const std::filesystem::path source(sourceFolder);
        const auto text = AltTabPlus::Settings::ReadTextFile(source / L"package.json");
        const auto json = AltTabPlus::Settings::ParseJson(text.value_or(std::string()));
        if (!text || !json)
        {
            std::fprintf(stderr, "%s: no readable package.json\n", sourceFolder);
            return 1;
        }
        std::vector<ValidationIssue> issues;
        const auto manifest = ParsePackageManifest(*json.value, &issues);
        std::string error;
        if (!ExportPackage(Catalog(source), manifest, outFile, &error, &issues))
        {
            std::fprintf(stderr, "%s: %s\n", sourceFolder, error.c_str());
            return 1;
        }
        const auto empty = std::filesystem::temp_directory_path() / L"AltTabPlus-pack-check";
        std::filesystem::remove_all(empty);
        std::filesystem::create_directories(empty);
        const auto plan =
            InspectPackage(outFile, Catalog(empty), manifest.minAppVersion.empty() ? "99.0.0" : manifest.minAppVersion);
        std::filesystem::remove_all(empty);
        for (const auto& issue : issues)
            std::fprintf(stderr, "warning: %s %s\n", issue.path.c_str(), issue.message.c_str());
        for (const auto& issue : plan.issues)
            std::fprintf(stderr, "%s: %s\n", issue.severity == ValidationIssue::Severity::Error ? "error" : "warning",
                         issue.message.c_str());
        return plan.CanInstall() ? 0 : 1;
    }

    // AltTabPlus.Tests.exe --record-tabs <window class>: prints the tab strip of each visible
    // window of that class through every built-in tab source, as recorded-strip JSON for the
    // Integrations tests.
    int RecordTabs(const char* className)
    {
        CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        {
            auto sources = AltTabPlus::Integrations::BuiltInTabSources();
            const std::wstring wanted(className, className + std::strlen(className));
            for (HWND window = GetTopWindow(nullptr); window; window = GetWindow(window, GW_HWNDNEXT))
            {
                wchar_t name[256]{};
                GetClassNameW(window, name, 256);
                if (!IsWindowVisible(window) || wanted != name)
                    continue;
                for (auto& source : sources)
                {
                    auto* uia = dynamic_cast<AltTabPlus::Integrations::UiaTabSource*>(source.get());
                    std::string error;
                    const auto records =
                        uia ? uia->Record(window, std::chrono::milliseconds(2000), &error) : std::nullopt;
                    if (!records)
                        continue;
                    auto json   = AltTabPlus::Integrations::RecordsToJson(*records);
                    json["app"] = source->Info().id;
                    std::printf("%s\n", json.dump(2).c_str());
                    break;
                }
            }
            for (auto& source : sources)
                source->Release();
        }
        CoUninitialize();
        return 0;
    }
}

int main(int argc, char** argv)
{
    if (argc == 3 && std::strcmp(argv[1], "--dump-strings") == 0)
    {
        return DumpStrings(argv[2]);
    }
    if (argc == 4 && std::strcmp(argv[1], "--layout-v2") == 0)
    {
        return LayoutV2(argv[2], argv[3]);
    }
    if (argc == 4 && std::strcmp(argv[1], "--pack") == 0)
    {
        return Pack(argv[2], argv[3]);
    }
    // --pack-setup <setup stub> <app folder> <out.exe>: the installer.
    if (argc == 5 && std::strcmp(argv[1], "--pack-setup") == 0)
    {
        const auto files = AltTabPlus::Setup::ReadFolder(argv[3]);
        const bool ok =
            files && AltTabPlus::Setup::WriteSetup(argv[2], argv[4], AltTabPlus::Setup::PackPayload(*files));
        std::fprintf(stderr, ok ? "Wrote %s\n" : "Couldn't write %s\n", argv[4]);
        return ok ? 0 : 1;
    }
    if (argc == 3 && std::strcmp(argv[1], "--record-tabs") == 0)
    {
        return RecordTabs(argv[2]);
    }
    if (argc == 4 && std::strcmp(argv[1], "--crash-child") == 0)
    {
        RunCrashChild(argv[2], argv[3]);
    }
    ::testing::InitGoogleTest(&argc, argv);
    return RUN_ALL_TESTS();
}

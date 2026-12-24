#include "pch.h"

#include "AppListEditor.xaml.h"
#if __has_include("AppListEditor.g.cpp")
#include "AppListEditor.g.cpp"
#endif

#include <algorithm>
#include <chrono>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Engine/EngineCore.h"
#include "AltTabPlus.Settings/SettingsEditor.h"
#include "AltTabPlus.WindowModel/Icons.h"
#include "FileDialogs.h"
#include "SettingsUi.h"

#pragma comment(lib, "version.lib")

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::ToUtf8;
using ::AltTabPlus::Common::Tr;
using ::AltTabPlus::Common::Localization::Format;
using Windows::Foundation::IInspectable;

namespace winrt::AltTabPlus_UI::implementation
{
    namespace
    {
        std::wstring Lower(std::wstring text)
        {
            for (auto& c : text)
                c = static_cast<wchar_t>(towlower(c));
            return text;
        }

        // What a program calls itself ("Remote Desktop Connection"), or "" when it doesn't say.
        std::wstring DescriptionOf(const std::filesystem::path& program)
        {
            DWORD ignored    = 0;
            const DWORD size = GetFileVersionInfoSizeW(program.c_str(), &ignored);
            std::vector<BYTE> data(size);
            if (size == 0 || !GetFileVersionInfoW(program.c_str(), 0, size, data.data()))
                return {};
            struct Translation
            {
                WORD language, codePage;
            }* translation = nullptr;
            UINT length    = 0;
            if (!VerQueryValueW(data.data(), L"\\VarFileInfo\\Translation", reinterpret_cast<void**>(&translation),
                                &length) ||
                length < sizeof(Translation))
                return {};
            wchar_t block[64];
            swprintf_s(block, L"\\StringFileInfo\\%04x%04x\\FileDescription", translation->language,
                       translation->codePage);
            wchar_t* text = nullptr;
            if (!VerQueryValueW(data.data(), block, reinterpret_cast<void**>(&text), &length) || length == 0)
                return {};
            return text;
        }

        // "mstsc.exe" → "Mstsc", when nothing better is known.
        std::wstring NameFromFile(const std::wstring& file)
        {
            std::wstring name = std::filesystem::path(file).stem().wstring();
            if (!name.empty())
                name[0] = static_cast<wchar_t>(towupper(name[0]));
            return name;
        }

        // Where a program that isn't open is, when Windows can find it by name (its own tools).
        std::filesystem::path InstalledProgram(const std::wstring& file)
        {
            wchar_t path[MAX_PATH];
            const DWORD length = SearchPathW(nullptr, file.c_str(), L".exe", MAX_PATH, path, nullptr);
            return length > 0 && length < MAX_PATH ? std::filesystem::path(path) : std::filesystem::path();
        }

        std::wstring NameOf(const std::wstring& file, const std::filesystem::path& program)
        {
            const auto name = program.empty() ? std::wstring() : DescriptionOf(program);
            return name.empty() ? NameFromFile(file) : name;
        }

        // What a row says about a program, kept so the page has it at once the next time. UI thread only.
        struct Known
        {
            std::wstring name;
            std::optional<::AltTabPlus::WindowModel::IconImage> icon;
        };
        std::map<std::wstring, Known>& KnownApps()
        {
            static std::map<std::wstring, Known> apps;
            return apps;
        }

        UIElement PictureOf(const std::optional<::AltTabPlus::WindowModel::IconImage>& image)
        {
            if (!image)
            {
                FontIcon icon;
                icon.FontSize(20);
                icon.Glyph(L"\uECAA");
                Automation::AutomationProperties::SetAccessibilityView(icon, Automation::Peers::AccessibilityView::Raw);
                return icon;
            }
            Image picture;
            picture.Width(20);
            picture.Height(20);
            picture.Source(::AltTabPlus::UI::IconBitmap(*image));
            Automation::AutomationProperties::SetAccessibilityView(picture, Automation::Peers::AccessibilityView::Raw);
            return picture;
        }
    }

    void AppListEditor::Attach(::AltTabPlus::UI::SettingsHost& host, std::string key)
    {
        m_host                 = &host;
        m_key                  = std::move(key);
        const auto* definition = host.Registry().Find(m_key);
        if (!definition)
            return;
        AddCard().Header(Tr("setting." + m_key + ".name", ToUtf16(definition->displayName)));
        AddCard().Description(Tr("setting." + m_key + ".description", ToUtf16(definition->description)));
        if (const wchar_t glyph = ::AltTabPlus::Settings::SettingIconGlyph(definition->icon))
            AddCard().Glyph(hstring(std::wstring(1, glyph)));
        m_shown = {"?"}; // so the first Refresh fills the list
        Refresh();
    }

    void AppListEditor::FindOpenApps()
    {
        auto* const engine = m_host->SwitcherEngine();
        if (!engine)
            return;
        auto future = engine->DiagnoseWindows();
        if (future.wait_for(std::chrono::seconds(2)) != std::future_status::ready)
            return;
        for (const auto& window : future.get())
        {
            if (window.IsListed() && !window.exePath.empty())
                m_open[Lower(std::filesystem::path(window.exePath).filename().wstring())] = window.exePath;
        }
    }

    void AppListEditor::Refresh()
    {
        if (!m_host)
            return;
        const auto names = m_host->Editor().Values().GetStringList(m_key);
        if (names == m_shown)
            return;
        m_shown = names;
        Apps().Children().Clear();
        m_rows.clear();
        std::vector<std::wstring> files;
        for (const auto& name : names)
        {
            const std::wstring file = ToUtf16(name);
            const auto known        = KnownApps().find(Lower(file));
            const std::wstring text = known == KnownApps().end() ? NameFromFile(file) : known->second.name;
            files.push_back(file);

            Border card;
            card.Style(::AltTabPlus::UI::AppStyle(L"SettingsAppRowStyle"));
            Grid row;
            row.ColumnSpacing(16);
            ColumnDefinition iconColumn, textColumn, buttonColumn;
            iconColumn.Width({20, GridUnitType::Pixel});
            buttonColumn.Width({0, GridUnitType::Auto});
            row.ColumnDefinitions().Append(iconColumn);
            row.ColumnDefinitions().Append(textColumn);
            row.ColumnDefinitions().Append(buttonColumn);
            Border icon;
            icon.Child(PictureOf(known == KnownApps().end() ? std::nullopt : known->second.icon));
            row.Children().Append(icon);
            StackPanel labels;
            labels.VerticalAlignment(VerticalAlignment::Center);
            const auto title = ::AltTabPlus::UI::StyledText(text, L"SettingsCardHeaderStyle");
            labels.Children().Append(title);
            labels.Children().Append(::AltTabPlus::UI::StyledText(file, L"SettingsCardDescriptionStyle"));
            Grid::SetColumn(labels, 1);
            row.Children().Append(labels);
            Button remove;
            remove.Content(box_value(Tr("settings.remove", L"Remove")));
            Automation::AutomationProperties::SetName(remove, Format(Tr("apps.removeNamed", L"Remove {0}"), {text}));
            remove.Click(
                [weak = get_weak(), name](auto&&, auto&&)
                {
                    if (const auto self = weak.get())
                        self->Remove(name);
                });
            Grid::SetColumn(remove, 2);
            row.Children().Append(remove);
            card.Child(row);
            Apps().Children().Append(card);
            m_rows[Lower(file)] = {icon, title, remove};
        }
        FillInAsync(std::move(files), ++m_filling);
    }

    // Asking the engine for the open windows and reading programs' files takes too long for the UI
    // thread: the page would open late.
    fire_and_forget AppListEditor::FillInAsync(std::vector<std::wstring> files, int number)
    {
        const auto weak    = get_weak();
        const auto queue   = DispatcherQueue();
        auto open          = m_open;
        auto* const engine = m_host->SwitcherEngine();
        auto windows       = engine ? engine->DiagnoseWindows() : decltype(engine->DiagnoseWindows())();
        co_await resume_background();
        std::vector<std::pair<std::wstring, Known>> found;
        try
        {
            if (windows.valid() && windows.wait_for(std::chrono::seconds(2)) == std::future_status::ready)
            {
                for (const auto& window : windows.get())
                {
                    if (window.IsListed() && !window.exePath.empty())
                        open.emplace(Lower(std::filesystem::path(window.exePath).filename().wstring()), window.exePath);
                }
            }
            for (const auto& file : files)
            {
                const auto place   = open.find(Lower(file));
                const auto program = place == open.end() ? InstalledProgram(file) : place->second;
                Known known{NameOf(file, program), std::nullopt};
                if (!program.empty())
                    known.icon = ::AltTabPlus::WindowModel::LoadShellIcon(program.wstring(), false, 32);
                found.emplace_back(Lower(file), std::move(known));
            }
        }
        catch (const std::exception& e)
        {
            ATP_LOG_WARN("The list of apps couldn't be read: {}", e.what()); // the rows keep their file names
        }
        co_await wil::resume_foreground(queue);
        const auto self = weak.get();
        if (!self || self->m_filling != number)
            co_return;
        for (auto& [file, known] : found)
        {
            if (const auto row = self->m_rows.find(file); row != self->m_rows.end())
            {
                row->second.name.Text(known.name);
                row->second.icon.Child(PictureOf(known.icon));
                Automation::AutomationProperties::SetName(row->second.remove,
                                                          Format(Tr("apps.removeNamed", L"Remove {0}"), {known.name}));
            }
            KnownApps()[file] = std::move(known);
        }
    }

    // The apps that are open and not in the list yet, then any other program.
    void AppListEditor::OnMenuOpening(IInspectable const&, IInspectable const&)
    {
        FindOpenApps();
        auto items = AddMenu().Items();
        items.Clear();
        std::vector<std::pair<std::wstring, std::filesystem::path>> apps;
        for (const auto& [file, program] : m_open)
        {
            if (std::none_of(m_shown.begin(), m_shown.end(),
                             [&](const std::string& name) { return Lower(ToUtf16(name)) == file; }))
                apps.emplace_back(NameOf(file, program), program);
        }
        std::sort(apps.begin(), apps.end(),
                  [](const auto& a, const auto& b) { return Lower(a.first) < Lower(b.first); });
        for (const auto& [name, program] : apps)
        {
            MenuFlyoutItem item;
            item.Text(name);
            if (auto image = ::AltTabPlus::WindowModel::LoadShellIcon(program.wstring(), false, 32))
            {
                ImageIcon icon;
                icon.Source(::AltTabPlus::UI::IconBitmap(*image));
                item.Icon(icon);
            }
            item.Click(
                [weak = get_weak(), program = program](auto&&, auto&&)
                {
                    if (const auto self = weak.get())
                        self->Add(program);
                });
            items.Append(item);
        }
        if (!apps.empty())
            items.Append(MenuFlyoutSeparator());
        MenuFlyoutItem other;
        other.Text(Tr("apps.chooseProgram", L"Another program…"));
        other.Click(
            [weak = get_weak()](auto&&, auto&&)
            {
                const auto self = weak.get();
                if (!self)
                    return;
                if (const auto program =
                        ::AltTabPlus::UI::PickOpenFile(self->m_host->Hwnd(), Tr("apps.choose", L"Choose a program"),
                                                       {{Tr("settings3.programs", L"Programs"), L"*.exe"}}))
                    self->Add(*program);
            });
        items.Append(other);
    }

    void AppListEditor::Add(const std::filesystem::path& program)
    {
        const std::wstring file = program.filename().wstring();
        m_open[Lower(file)]     = program;
        auto names              = m_host->Editor().Values().GetStringList(m_key);
        if (std::any_of(names.begin(), names.end(),
                        [&](const std::string& name) { return Lower(ToUtf16(name)) == Lower(file); }))
            return;
        names.push_back(ToUtf8(file));
        m_host->SetSetting(m_key, names);
    }

    void AppListEditor::Remove(const std::string& name)
    {
        auto names = m_host->Editor().Values().GetStringList(m_key);
        std::erase(names, name);
        m_host->SetSetting(m_key, names);
    }
}

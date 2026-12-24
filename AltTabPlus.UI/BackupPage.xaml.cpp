#include "pch.h"

#include "BackupPage.xaml.h"
#if __has_include("BackupPage.g.cpp")
#include "BackupPage.g.cpp"
#endif

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Customization/Library.h"
#include "AltTabPlus.Customization/Package.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Engine/Backup.h"
#include "FileDialogs.h"
#include "PackageDialogs.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using Windows::Foundation::IInspectable;
namespace Common        = ::AltTabPlus::Common;
namespace Customization = ::AltTabPlus::Customization;
namespace EngineNs      = ::AltTabPlus::Engine;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::ToUtf8;
using ::AltTabPlus::Common::Tr;
using ::AltTabPlus::UI::FileType;

namespace winrt::AltTabPlus_UI::implementation
{
    namespace
    {
        struct KindInfo
        {
            Customization::CatalogKind kind;
            const char* tag;
        };
        // In the order of the Export kind box.
        constexpr KindInfo kKinds[] = {{Customization::CatalogKind::Theme, "theme"},
                                       {Customization::CatalogKind::Layout, "layout"},
                                       {Customization::CatalogKind::Keymap, "keymap"}};

        std::vector<FileType> JsonTypes()
        {
            return {{Tr("settings3.jsonFile", L"JSON file"), L"*.json"}};
        }
    }

    void BackupPage::Attach(::AltTabPlus::UI::SettingsHost& host)
    {
        m_host = &host;
        Refresh();
    }

    void BackupPage::ShowOnly(std::wstring_view part)
    {
        BackupPart().Visibility(part == L"backup" ? Visibility::Visible : Visibility::Collapsed);
        SharePart().Visibility(part == L"share" ? Visibility::Visible : Visibility::Collapsed);
    }

    void BackupPage::Refresh()
    {
        const auto folder = EngineNs::AppDataFolder();
        FolderCard().Description(hstring(folder.wstring()));
        DefaultFolderButton().Visibility(folder != EngineNs::LocalDataFolder() ? Visibility::Visible
                                                                               : Visibility::Collapsed);
        if (ExportKind().SelectedIndex() < 0)
            ExportKind().SelectedIndex(0); // fills the names
        else
            FillExportNames();

        auto packages = ::AltTabPlus::UI::NewEntryList();
        const Customization::Catalog catalog(EngineNs::AppDataFolder());
        for (const auto& package : Customization::InstalledPackages(catalog))
        {
            const auto& m      = package.manifest;
            std::wstring about = m.author.empty() ? std::wstring()
                                                  : Common::Localization::Format(Tr("settings.packageBy", L"By {0}"),
                                                                                 {ToUtf16(m.author)});
            if (!m.description.empty())
                about += (about.empty() ? L"" : L" · ") + ToUtf16(m.description);
            packages.Append(::AltTabPlus::UI::MakeListEntry(
                {.id         = ToUtf16(m.id),
                 .title      = Common::Localization::Format(Tr("settings.packageNameVersion", L"{0} {1}"),
                                                            {ToUtf16(m.name), ToUtf16(m.version)}),
                 .detail     = about,
                 .action     = Tr("settings.uninstallPackage", L"Uninstall"),
                 .actionName = Common::Localization::Format(Tr("settings.uninstallNamed", L"Uninstall {0}"),
                                                            {ToUtf16(m.name)})}));
        }
        PackageList().ItemsSource(packages);
    }

    void BackupPage::MoveFolder(const std::filesystem::path& folder)
    {
        const auto result = EngineNs::MoveSettingsFolder(folder);
        if (!result.ok)
        {
            m_host->Notify(false, Tr("settings3.theSettingsFolderWasnT", L"The settings folder wasn't changed"),
                           ToUtf16(result.error));
            return;
        }
        m_host->SettingsFolderChanged();
        m_host->ReloadAfterOutsideChange();
        if (folder.empty())
            m_host->Notify(true, Tr("settings3.usingTheDefaultSettingsFolder", L"Using the default settings folder"),
                           L"");
        else
            m_host->Notify(
                true, Tr("settings3.settingsFolderChanged", L"Settings folder changed"),
                result.adoptedExisting
                    ? Tr("backup.folderAdopted", L"That folder already had AltTab+ settings, so they're "
                                                 L"used now.")
                    : Tr("backup.folderCopied", L"Your settings were copied there and will be kept in sync."));
    }

    void BackupPage::OnChangeFolder(IInspectable const&, RoutedEventArgs const&)
    {
        const auto picked = ::AltTabPlus::UI::PickFolder(
            m_host->Hwnd(), Tr("settings3.chooseAFolderForAlttabplus", L"Choose a folder for AltTab+ settings"));
        if (picked)
            MoveFolder(*picked);
    }

    void BackupPage::OnDefaultFolder(IInspectable const&, RoutedEventArgs const&)
    {
        MoveFolder(std::filesystem::path());
    }

    void BackupPage::OnBackUp(IInspectable const&, RoutedEventArgs const&)
    {
        SYSTEMTIME now{};
        GetLocalTime(&now);
        wchar_t name[64]{};
        swprintf_s(name, L"AltTabPlus %04u-%02u-%02u.alttabplus", now.wYear, now.wMonth, now.wDay);
        const auto target = ::AltTabPlus::UI::PickSaveFile(
            m_host->Hwnd(), Tr("settings3.backUpAlttabplusSettings", L"Back up AltTab+ settings"),
            {{Tr("settings3.alttabplusBackup2", L"AltTab+ backup"), L"*.alttabplus"}}, name);
        if (!target)
            return;
        std::string error;
        if (EngineNs::WriteBackup(EngineNs::AppDataFolder(), *target, &error))
            m_host->Notify(true, Tr("settings3.backedUp", L"Backed up"), target->wstring());
        else
            m_host->Notify(false, Tr("settings3.theBackupCouldnTBe", L"The backup couldn't be saved"), ToUtf16(error));
    }

    void BackupPage::OnRestore(IInspectable const&, RoutedEventArgs const&)
    {
        const auto source = ::AltTabPlus::UI::PickOpenFile(
            m_host->Hwnd(), Tr("settings3.restoreAlttabplusSettings", L"Restore AltTab+ settings"),
            {{Tr("settings3.alttabplusBackup", L"AltTab+ backup"), L"*.alttabplus"}});
        if (!source)
            return;
        const auto result = EngineNs::RestoreBackupFile(EngineNs::AppDataFolder(), *source);
        if (!result.ok)
        {
            m_host->Notify(false, Tr("settings3.nothingWasRestored", L"Nothing was restored"), ToUtf16(result.error));
            return;
        }
        m_host->ReloadAfterOutsideChange();
        m_host->Notify(true, Tr("settings3.restored", L"Restored"),
                       Common::Localization::Format(Tr("backup.restoredDetail",
                                                       L"Your previous settings were saved to {0}, so you can "
                                                       L"restore them if you change your mind."),
                                                    {result.safetyCopy.wstring()}));
    }

    void BackupPage::OnImport(IInspectable const& sender, RoutedEventArgs const&)
    {
        const auto tag = ToUtf8(unbox_value_or<hstring>(sender.as<FrameworkElement>().Tag(), hstring()));
        const auto info =
            std::find_if(std::begin(kKinds), std::end(kKinds), [&](const KindInfo& kind) { return tag == kind.tag; });
        if (info == std::end(kKinds))
            return;
        const auto source = ::AltTabPlus::UI::PickOpenFile(
            m_host->Hwnd(), Tr("settings.importFile", L"Import a theme, layout or keymap"), JsonTypes());
        if (!source)
            return;
        const Customization::Catalog catalog(EngineNs::AppDataFolder());
        const auto result = Customization::ImportFile(catalog, info->kind, *source);
        if (!result.name)
        {
            m_host->Notify(false, Tr("designer.importFailed", L"That file couldn't be imported"),
                           ToUtf16(result.error));
            return;
        }
        Refresh(); // the export list
        m_host->Notify(true, Tr("settings3.imported", L"Imported"),
                       ::AltTabPlus::Common::Localization::Format(
                           info->kind == Customization::CatalogKind::Keymap
                               ? Tr("settings.addedKeymap", L"Added “{0}”. Choose it on Keyboard & mouse.")
                           : info->kind == Customization::CatalogKind::Layout
                               ? Tr("settings.addedLayout", L"Added “{0}”. Choose it on Appearance.")
                               : Tr("settings.addedTheme", L"Added “{0}”. Choose it on the Appearance page."),
                           {ToUtf16(*result.name)}));
    }

    void BackupPage::FillExportNames()
    {
        auto names      = ExportName();
        const int index = ExportKind().SelectedIndex();
        names.Items().Clear();
        if (index < 0 || index >= static_cast<int>(std::size(kKinds)))
            return;
        const Customization::Catalog catalog(EngineNs::AppDataFolder());
        for (const auto& name : catalog.Names(kKinds[index].kind))
        {
            ComboBoxItem item;
            item.Content(box_value(ToUtf16(catalog.DisplayName(kKinds[index].kind, name))));
            item.Tag(box_value(ToUtf16(name)));
            names.Items().Append(item);
        }
        names.SelectedIndex(0);
    }

    void BackupPage::OnExportKindChanged(IInspectable const&, SelectionChangedEventArgs const&)
    {
        FillExportNames();
    }

    void BackupPage::OnExport(IInspectable const&, RoutedEventArgs const&)
    {
        const int index = ExportKind().SelectedIndex();
        if (index < 0 || index >= static_cast<int>(std::size(kKinds)) || !ExportName().SelectedItem())
            return;
        const std::wstring name(unbox_value<hstring>(ExportName().SelectedItem().as<ComboBoxItem>().Tag()));
        const auto target = ::AltTabPlus::UI::PickSaveFile(m_host->Hwnd(), Tr("settings3.export2", L"Export"),
                                                           JsonTypes(), name + L".json");
        if (!target)
            return;
        const Customization::Catalog catalog(EngineNs::AppDataFolder());
        std::string error;
        if (Customization::ExportFile(catalog, kKinds[index].kind, ToUtf8(name), *target, &error))
            m_host->Notify(true, Tr("settings3.exported", L"Exported"), target->wstring());
        else
            m_host->Notify(false, Tr("settings3.exportFailed", L"Export failed"), ToUtf16(error));
    }

    void BackupPage::OnInstallPackage(IInspectable const&, RoutedEventArgs const&)
    {
        ::AltTabPlus::UI::InstallPackageWithPrompt(
            m_host->Root(), m_host->Hwnd(),
            [this](bool ok, const std::wstring& title, const std::wstring& message)
            {
                if (ok)
                    Refresh(); // the new package in the list
                m_host->Notify(ok, title, message);
            });
    }

    void BackupPage::OnSaveAsPackage(IInspectable const&, RoutedEventArgs const&)
    {
        ::AltTabPlus::UI::SaveAsPackage(m_host->Root(), m_host->Hwnd(), {},
                                        [this](bool ok, const std::wstring& title, const std::wstring& message)
                                        { m_host->Notify(ok, title, message); });
    }

    fire_and_forget BackupPage::OnUninstall(IInspectable const& sender, RoutedEventArgs const&)
    {
        auto strong       = get_strong();
        const auto button = sender.as<Button>();
        const auto entry  = button.DataContext().try_as<AltTabPlus_UI::ListEntry>();
        if (!entry)
            co_return;
        const std::string id = ToUtf8(entry.Id());
        const auto name      = std::wstring(entry.Title());
        ContentDialog confirm;
        confirm.XamlRoot(m_host->Root());
        confirm.Title(
            box_value(Common::Localization::Format(Tr("settings.uninstallConfirm", L"Uninstall {0}?"), {name})));
        confirm.Content(box_value(Tr("settings.uninstallConfirmHelp",
                                     L"Its themes, layouts and keymaps go away; anything using them falls back to the "
                                     L"defaults. Copies you edited are kept.")));
        confirm.PrimaryButtonText(Tr("settings.uninstallPackage2", L"Uninstall"));
        confirm.CloseButtonText(Tr("settings2.cancel3", L"Cancel"));
        confirm.DefaultButton(ContentDialogButton::Close);
        if (co_await confirm.ShowAsync() != ContentDialogResult::Primary)
            co_return;
        std::string error;
        const bool ok = Customization::UninstallPackage(Customization::Catalog(EngineNs::AppDataFolder()), id, &error);
        Refresh();
        if (ok)
            m_host->Notify(true, Tr("settings.uninstalled", L"Uninstalled"), name);
        else
            m_host->Notify(false, Tr("settings.notUninstalled", L"The package wasn't uninstalled"), ToUtf16(error));
    }
}

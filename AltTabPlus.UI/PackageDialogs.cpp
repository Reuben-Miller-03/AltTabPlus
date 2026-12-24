#include "pch.h"

#include "PackageDialogs.h"

#include <algorithm>
#include <format>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Common/Version.h"
#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Customization/Library.h"
#include "AltTabPlus.Customization/Package.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "FileDialogs.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::ToUtf8;
using ::AltTabPlus::Common::Tr;
using ::AltTabPlus::Common::Localization::Format;
namespace Customization = ::AltTabPlus::Customization;

namespace AltTabPlus::UI
{
    namespace
    {
        std::vector<FileType> PackageTypes()
        {
            return {{Tr("package.fileType", L"AltTab+ package"), L"*.alttabpack"}};
        }

        TextBlock Text(const std::wstring& text, bool secondary = false, int weight = 400)
        {
            TextBlock block;
            block.Text(text);
            block.TextWrapping(TextWrapping::Wrap);
            block.FontWeight(Windows::UI::Text::FontWeight{static_cast<uint16_t>(weight)});
            if (secondary)
                block.Foreground(Application::Current()
                                     .Resources()
                                     .Lookup(box_value(L"TextFillColorSecondaryBrush"))
                                     .as<Media::Brush>());
            return block;
        }

        std::wstring KindLabel(const std::string& kind)
        {
            if (kind == "theme")
                return Tr("package.kind.theme", L"Theme");
            if (kind == "layout")
                return Tr("package.kind.layout", L"Layout");
            if (kind == "keymap")
                return Tr("package.kind.keymap", L"Keymap");
            return Tr("package.kind.component", L"Card part");
        }

        std::wstring Megabytes(std::uint64_t bytes)
        {
            return std::format(L"{:.1f}", static_cast<double>(bytes) / (1024.0 * 1024.0));
        }

        void Show(XamlRoot root, PackageReport report, bool ok, const std::wstring& title, const std::wstring& message)
        {
            if (report)
            {
                report(ok, title, message);
                return;
            }
            ContentDialog dialog;
            dialog.XamlRoot(root);
            dialog.Title(box_value(title));
            dialog.Content(Text(message));
            dialog.CloseButtonText(Tr("package.ok", L"OK"));
            dialog.ShowAsync();
        }

        // The plan as the dialog's content: what's in it, then problems.
        StackPanel PlanView(const Customization::PackagePlan& plan)
        {
            const auto& m = plan.manifest;
            StackPanel panel;
            panel.Spacing(6);
            panel.MaxWidth(520);
            panel.Children().Append(Text(Format(Tr("package.nameVersion", L"{0} {1}"),
                                                {ToUtf16(m.name.empty() ? m.id : m.name), ToUtf16(m.version)}),
                                         false, 600));
            if (!m.author.empty())
                panel.Children().Append(Text(Format(Tr("package.by", L"By {0}"), {ToUtf16(m.author)}), true));
            if (!m.description.empty())
                panel.Children().Append(Text(ToUtf16(m.description)));
            if (!plan.installedVersion.empty())
                panel.Children().Append(
                    Text(Format(Tr("package.replaces", L"Version {0} is installed; this replaces it. Your own copies "
                                                       L"of anything you edited are kept."),
                                {ToUtf16(plan.installedVersion)}),
                         true));

            if (!plan.items.empty())
            {
                auto heading = Text(Tr("package.adds", L"It adds"), false, 600);
                heading.Margin(Thickness{0, 8, 0, 0});
                panel.Children().Append(heading);
                for (const auto& item : plan.items)
                {
                    std::wstring line = KindLabel(item.kind) + L": " + ToUtf16(item.name);
                    if (!item.note.empty())
                        line += L" (" + ToUtf16(item.note) + L")";
                    panel.Children().Append(Text(line));
                }
            }
            if (plan.assetCount > 0)
                panel.Children().Append(Text(Format(Tr("package.assets", L"{0} pictures and videos, {1} MB"),
                                                    {std::to_wstring(plan.assetCount), Megabytes(plan.assetBytes)}),
                                             true));

            std::wstring errors, warnings;
            for (const auto& issue : plan.issues)
            {
                auto& list = issue.severity == Settings::ValidationIssue::Severity::Error ? errors : warnings;
                list += (list.empty() ? L"" : L"\n") + ToUtf16(issue.message);
            }
            const auto bar = [&](const std::wstring& title, const std::wstring& text, InfoBarSeverity severity)
            {
                InfoBar info;
                info.Title(title);
                info.Message(text);
                info.Severity(severity);
                info.IsClosable(false);
                info.IsOpen(true);
                info.Margin(Thickness{0, 8, 0, 0});
                panel.Children().Append(info);
            };
            if (!errors.empty())
                bar(Tr("package.cantInstall", L"This package can't be installed"), errors, InfoBarSeverity::Error);
            if (!warnings.empty())
                bar(Tr("package.warnings", L"Worth knowing"), warnings, InfoBarSeverity::Warning);
            return panel;
        }
    }

    winrt::fire_and_forget InstallPackageWithPrompt(XamlRoot root, HWND owner, PackageReport report)
    {
        const auto source = PickOpenFile(owner, Tr("package.installTitle", L"Install a package"), PackageTypes());
        if (!source)
            co_return;
        InstallPackageFile(root, *source, std::move(report), {}, false);
    }

    winrt::fire_and_forget InstallPackageFile(XamlRoot root, std::filesystem::path file, PackageReport report,
                                              PackageCheck check, bool deleteAfter)
    {
        auto queue        = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        const auto folder = Engine::AppDataFolder();
        // Removes a downloaded file however the install ends.
        struct Cleanup
        {
            std::filesystem::path file;
            bool remove;
            ~Cleanup()
            {
                std::error_code error;
                if (remove)
                    std::filesystem::remove(file, error);
            }
        } const cleanup{file, deleteAfter};

        co_await winrt::resume_background();
        const Customization::Catalog catalog(folder);
        auto plan = Customization::InspectPackage(file, catalog, Common::kVersion);
        if (check)
        {
            if (auto problem = check(plan); !problem.empty())
                plan.issues.push_back({Settings::ValidationIssue::Severity::Error, "", std::move(problem)});
        }
        co_await wil::resume_foreground(queue);

        ContentDialog dialog;
        dialog.XamlRoot(root);
        dialog.Title(box_value(Tr("package.installTitle2", L"Install a package")));
        ScrollViewer scroll;
        scroll.MaxHeight(460);
        scroll.Content(PlanView(plan));
        dialog.Content(scroll);
        dialog.PrimaryButtonText(Tr("package.install", L"Install"));
        dialog.IsPrimaryButtonEnabled(plan.CanInstall());
        dialog.CloseButtonText(Tr("package.cancel", L"Cancel"));
        dialog.DefaultButton(plan.CanInstall() ? ContentDialogButton::Primary : ContentDialogButton::Close);
        if (co_await dialog.ShowAsync() != ContentDialogResult::Primary)
            co_return;

        co_await winrt::resume_background();
        // Checked again as it installs: the file may have changed since.
        const auto result = Customization::InstallPackage(file, catalog, Common::kVersion);
        co_await wil::resume_foreground(queue);
        const std::wstring name = ToUtf16(result.plan.manifest.name);
        if (result.ok)
            Show(root, report, true, Tr("package.installed", L"Package installed"),
                 Format(Tr("package.installedMessage",
                           L"{0} is installed. Its themes and layouts are on the Appearance page."),
                        {name}));
        else
            Show(root, report, false, Tr("package.notInstalled", L"The package wasn't installed"),
                 ToUtf16(result.error));
    }

    winrt::fire_and_forget SaveAsPackage(XamlRoot root, HWND owner, PackageSelection preselected, PackageReport report)
    {
        using Customization::CatalogKind;
        auto queue        = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        const auto folder = Engine::AppDataFolder();
        const Customization::Catalog catalog(folder);

        ContentDialog dialog;
        dialog.XamlRoot(root);
        dialog.Title(box_value(Tr("package.saveTitle", L"Save as package")));
        dialog.PrimaryButtonText(Tr("package.saveButton", L"Save…"));
        dialog.CloseButtonText(Tr("package.cancel2", L"Cancel"));
        dialog.DefaultButton(ContentDialogButton::Primary);

        StackPanel form;
        form.Spacing(8);
        form.MinWidth(420);
        const auto field = [&](const std::wstring& header, const std::wstring& value, const std::wstring& placeholder)
        {
            TextBox box;
            box.Header(box_value(header));
            box.Text(value);
            box.PlaceholderText(placeholder);
            Automation::AutomationProperties::SetName(box, header);
            form.Children().Append(box);
            return box;
        };
        std::string first = !preselected.themes.empty()    ? preselected.themes[0]
                            : !preselected.layouts.empty() ? preselected.layouts[0]
                            : !preselected.keymaps.empty() ? preselected.keymaps[0]
                                                           : std::string("my-look");
        auto nameBox      = field(Tr("package.field.name", L"Name"), ToUtf16(first), L"");
        auto idBox = field(Tr("package.field.id", L"Id"),
                           L"com.example." + ToUtf16(Customization::SanitizeName(first, "look")), L"com.example.dusk");
        auto versionBox = field(Tr("package.field.version", L"Version"), L"1.0.0", L"1.0.0");
        auto authorBox  = field(Tr("package.field.author", L"Author"), L"", L"");
        auto aboutBox   = field(Tr("package.field.description", L"Description"), L"", L"");
        auto help       = Text(Tr("package.idHelp",
                                  L"The id identifies the package, so a newer version replaces this one when it's "
                                  L"installed. Pictures and videos are included; built-in themes and layouts aren't, "
                                  L"because everybody has them."),
                               true);
        form.Children().Append(help);

        // What to include: the user's own and installed items (built-ins are on every PC).
        std::vector<std::pair<CheckBox, std::pair<CatalogKind, std::string>>> boxes;
        const std::pair<CatalogKind, const std::vector<std::string>*> kinds[] = {
            {CatalogKind::Theme, &preselected.themes},
            {CatalogKind::Layout, &preselected.layouts},
            {CatalogKind::Keymap, &preselected.keymaps},
        };
        for (const auto& [kind, ticked] : kinds)
        {
            std::vector<std::string> names;
            for (const auto& name : catalog.Names(kind))
            {
                if (!Customization::Catalog::IsBuiltIn(kind, name))
                    names.push_back(name);
            }
            if (names.empty())
                continue;
            auto heading = Text(kind == CatalogKind::Theme    ? Tr("package.themes", L"Themes")
                                : kind == CatalogKind::Layout ? Tr("package.layouts", L"Layouts")
                                                              : Tr("package.keymaps", L"Keymaps"),
                                false, 600);
            heading.Margin(Thickness{0, 6, 0, 0});
            form.Children().Append(heading);
            for (const auto& name : names)
            {
                CheckBox box;
                box.Content(box_value(ToUtf16(name)));
                box.IsChecked(std::find(ticked->begin(), ticked->end(), name) != ticked->end());
                form.Children().Append(box);
                boxes.push_back({box, {kind, name}});
            }
        }
        if (boxes.empty())
            form.Children().Append(Text(Tr("package.nothingToShare",
                                           L"You don't have any themes, layouts or keymaps of your own yet. Edit a "
                                           L"built-in one to make your own copy."),
                                        true));
        ScrollViewer scroll;
        scroll.MaxHeight(480);
        scroll.Content(form);
        dialog.Content(scroll);
        if (co_await dialog.ShowAsync() != ContentDialogResult::Primary)
            co_return;

        Customization::PackageManifest manifest;
        manifest.name          = ToUtf8(std::wstring(nameBox.Text()));
        manifest.id            = ToUtf8(std::wstring(idBox.Text()));
        manifest.version       = ToUtf8(std::wstring(versionBox.Text()));
        manifest.author        = ToUtf8(std::wstring(authorBox.Text()));
        manifest.description   = ToUtf8(std::wstring(aboutBox.Text()));
        manifest.minAppVersion = Common::kVersion;
        for (const auto& [box, item] : boxes)
        {
            if (!box.IsChecked().Value())
                continue;
            auto& list = item.first == CatalogKind::Theme    ? manifest.themes
                         : item.first == CatalogKind::Layout ? manifest.layouts
                                                             : manifest.keymaps;
            list.push_back(item.second);
        }
        if (manifest.themes.empty() && manifest.layouts.empty() && manifest.keymaps.empty())
        {
            Show(root, report, false, Tr("package.notSaved", L"The package wasn't saved"),
                 Tr("package.chooseSomething", L"Tick at least one theme, layout or keymap."));
            co_return;
        }
        // One theme and one layout together make a look (first-run window, gallery).
        if (manifest.themes.size() == 1 && manifest.layouts.size() == 1)
            manifest.pairs.push_back({manifest.name, manifest.themes[0], manifest.layouts[0]});

        const auto target =
            PickSaveFile(owner, Tr("package.saveTitle2", L"Save as package"), PackageTypes(),
                         ToUtf16(Customization::SanitizeName(manifest.name, "package")) + L".alttabpack");
        if (!target)
            co_return;
        const auto destination = *target;
        co_await winrt::resume_background();
        std::string error;
        std::vector<Settings::ValidationIssue> warnings;
        const bool ok =
            Customization::ExportPackage(Customization::Catalog(folder), manifest, destination, &error, &warnings);
        co_await wil::resume_foreground(queue);
        if (!ok)
        {
            Show(root, report, false, Tr("package.notSaved2", L"The package wasn't saved"), ToUtf16(error));
            co_return;
        }
        std::wstring message = destination.wstring();
        for (const auto& warning : warnings)
            message += L"\n" + ToUtf16(warning.message);
        Show(root, report, true, Tr("package.saved", L"Package saved"), message);
    }
}

#include "pch.h"

#include "GalleryPage.xaml.h"
#if __has_include("GalleryPage.g.cpp")
#include "GalleryPage.g.cpp"
#endif

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Common/Version.h"
#include "AltTabPlus.Customization/Catalog.h"
#include "AltTabPlus.Customization/Package.h"
#include "AltTabPlus.Engine/AppConfig.h"
#include "AltTabPlus.Engine/GalleryClient.h"
#include "AltTabPlus.Settings/SettingsEditor.h"
#include "PackageDialogs.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::ToUtf8;
using ::AltTabPlus::Common::Tr;
using ::AltTabPlus::Common::Localization::Format;
using Windows::Foundation::IInspectable;
namespace Cz     = ::AltTabPlus::Customization;
namespace Engine = ::AltTabPlus::Engine;

namespace winrt::AltTabPlus_UI::implementation
{
    namespace
    {
        std::vector<Cz::PackageManifest> InstalledManifests()
        {
            std::vector<Cz::PackageManifest> manifests;
            for (auto& package : Cz::InstalledPackages(Cz::Catalog(Engine::AppDataFolder())))
                manifests.push_back(std::move(package.manifest));
            return manifests;
        }

        struct StateText
        {
            std::wstring status, action, actionName;
        };

        StateText TextFor(const Cz::GalleryEntry& entry, const Cz::GalleryStatus& status)
        {
            const auto name    = ToUtf16(entry.name);
            const auto version = ToUtf16(status.installedVersion);
            switch (status.state)
            {
            case Cz::GalleryState::Installed: return {Tr("gallery.installed", L"Installed"), L"", L""};
            case Cz::GalleryState::UpdateAvailable:
                return {Format(Tr("gallery.olderInstalled", L"Version {0} is installed"), {version}),
                        Tr("gallery.update", L"Update"), Format(Tr("gallery.updateName", L"Update {0}"), {name})};
            case Cz::GalleryState::NewerInstalled:
                return {Format(Tr("gallery.newerInstalled", L"Version {0} is installed"), {version}), L"", L""};
            case Cz::GalleryState::NeedsNewerApp:
                return {Format(Tr("gallery.needsApp", L"Needs AltTab+ {0} or newer"), {ToUtf16(entry.minAppVersion)}),
                        L"", L""};
            default:
                return {L"", Tr("gallery.install", L"Install"),
                        Format(Tr("gallery.installName", L"Install {0}"), {name})};
            }
        }

        // A JPEG or PNG as an image source, decoded at the card's size.
        Windows::Foundation::IAsyncOperation<Media::ImageSource> DecodePreview(std::vector<std::uint8_t> bytes)
        {
            Windows::Storage::Streams::InMemoryRandomAccessStream stream;
            Windows::Storage::Streams::DataWriter writer(stream);
            writer.WriteBytes(bytes);
            co_await writer.StoreAsync();
            writer.DetachStream();
            stream.Seek(0);
            Media::Imaging::BitmapImage image;
            image.DecodePixelWidth(560);
            co_await image.SetSourceAsync(stream);
            co_return image;
        }
    }

    Windows::Foundation::IAsyncAction GalleryPage::LoadAsync()
    {
        if (!m_host)
            co_return;
        auto weak             = get_weak();
        const int generation  = ++m_generation;
        auto queue            = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        const std::string src = m_host->Editor().Values().GetString("gallery.source");
        const auto location   = Cz::ParseGalleryLocation(src);
        SourceCard().Description(
            hstring(Tr("gallery.sourceHelp",
                       L"Showing this page downloads the gallery's list and pictures. Nothing about you is sent.")));
        Busy().IsActive(true);
        RefreshButton().IsEnabled(false);
        Problem().IsOpen(false);
        Message().Visibility(Visibility::Collapsed);

        co_await resume_background();
        auto fetch           = Engine::FetchGallery(src);
        const auto installed = fetch.ok ? InstalledManifests() : std::vector<Cz::PackageManifest>{};
        co_await wil::resume_foreground(queue);
        auto self = weak.get();
        if (!self || generation != m_generation)
            co_return;
        Busy().IsActive(false);
        RefreshButton().IsEnabled(true);

        m_location = fetch.location;
        m_entries  = std::move(fetch.index.packages);
        m_items.clear();
        for (const auto& entry : m_entries)
        {
            std::wstring byline = entry.author.empty()
                                      ? Format(Tr("gallery.version", L"Version {0}"), {ToUtf16(entry.version)})
                                      : Format(Tr("gallery.byline", L"By {0} · version {1}"),
                                               {ToUtf16(entry.author), ToUtf16(entry.version)});
            for (std::size_t i = 0; i < entry.tags.size(); ++i)
                byline += (i == 0 ? L" · " : L", ") + ToUtf16(entry.tags[i]);
            const auto text = TextFor(entry, Cz::StatusOf(entry, installed, ::AltTabPlus::Common::kVersion));
            m_items.push_back(make_self<GalleryItem>(GalleryItem::Fields{
                .id          = ToUtf16(entry.id),
                .name        = ToUtf16(entry.name),
                .byline      = std::move(byline),
                .description = ToUtf16(entry.description),
                .tags        = {},
                .status      = text.status,
                .action      = text.action,
                .actionName  = text.actionName,
            }));
        }

        if (!fetch.ok)
        {
            Problem().Severity(InfoBarSeverity::Error);
            Problem().Title(Tr("gallery.cantRead", L"The gallery couldn't be read"));
            Problem().Message(ToUtf16(fetch.error));
            Problem().IsOpen(true);
        }
        else if (!fetch.issues.empty())
        {
            std::wstring details;
            for (const auto& issue : fetch.issues)
                details += (details.empty() ? L"" : L"\n") + ToUtf16(issue.message);
            Problem().Severity(InfoBarSeverity::Warning);
            Problem().Title(Format(Tr("gallery.leftOut", L"{0} entries in the gallery were left out"),
                                   {std::to_wstring(fetch.issues.size())}));
            Problem().Message(details);
            Problem().IsOpen(true);
        }
        ShowMatches();
        LoadPreviews(generation);
    }

    // One at a time, in list order, so a big gallery never floods the connection.
    fire_and_forget GalleryPage::LoadPreviews(int generation)
    {
        auto weak           = get_weak();
        auto queue          = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        const auto location = m_location;
        const auto entries  = m_entries;
        for (std::size_t i = 0; i < entries.size(); ++i)
        {
            if (entries[i].preview.empty())
                continue;
            co_await resume_background();
            auto bytes = Engine::FetchGalleryPreview(location, entries[i]);
            co_await wil::resume_foreground(queue);
            auto self = weak.get();
            if (!self || generation != m_generation)
                co_return;
            if (!bytes)
                continue;
            try
            {
                auto image = co_await DecodePreview(std::move(*bytes));
                if (generation == m_generation && i < m_items.size())
                    m_items[i]->SetPreview(image);
            }
            catch (const hresult_error&)
            {
                // Not a picture WinUI can decode: the placeholder stays.
            }
        }
    }

    void GalleryPage::ShowMatches()
    {
        const auto query = ToUtf8(std::wstring(SearchBox().Text()));
        auto list        = single_threaded_observable_vector<IInspectable>();
        for (std::size_t i = 0; i < m_entries.size(); ++i)
        {
            if (Cz::GalleryMatches(m_entries[i], query))
                list.Append(m_items[i].as<AltTabPlus_UI::GalleryItem>());
        }
        Items().ItemsSource(list);
        std::wstring message;
        if (Problem().IsOpen() && Problem().Severity() == InfoBarSeverity::Error)
            message = L"";
        else if (m_entries.empty())
            message = Tr("gallery.empty", L"The gallery has no packages yet.");
        else if (list.Size() == 0)
            message = Format(Tr("gallery.noMatch", L"Nothing in the gallery matches “{0}”."),
                             {std::wstring(SearchBox().Text())});
        Message().Text(message);
        Message().Visibility(message.empty() ? Visibility::Collapsed : Visibility::Visible);
    }

    void GalleryPage::UpdateStates()
    {
        const auto installed = InstalledManifests();
        for (std::size_t i = 0; i < m_entries.size() && i < m_items.size(); ++i)
        {
            auto text = TextFor(m_entries[i], Cz::StatusOf(m_entries[i], installed, ::AltTabPlus::Common::kVersion));
            m_items[i]->SetState(std::move(text.status), std::move(text.action), std::move(text.actionName));
        }
    }

    void GalleryPage::OnRefresh(IInspectable const&, RoutedEventArgs const&)
    {
        LoadAsync();
    }

    void GalleryPage::OnSearchChanged(IInspectable const&, TextChangedEventArgs const&)
    {
        ShowMatches();
    }

    fire_and_forget GalleryPage::OnAction(IInspectable const& sender, RoutedEventArgs const&)
    {
        auto button      = sender.as<Button>();
        const auto id    = ToUtf8(std::wstring(unbox_value<hstring>(button.Tag())));
        const auto found = std::find_if(m_entries.begin(), m_entries.end(),
                                        [&](const Cz::GalleryEntry& entry) { return entry.id == id; });
        if (found == m_entries.end() || !m_host)
            co_return;
        const auto entry    = *found;
        const auto location = m_location;
        auto weak           = get_weak();
        auto queue          = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        button.IsEnabled(false);
        Busy().IsActive(true);

        co_await resume_background();
        auto download = Engine::DownloadGalleryPackage(location, entry, Engine::LocalDataFolder() / L"downloads");
        co_await wil::resume_foreground(queue);
        auto self = weak.get();
        if (!self)
            co_return;
        Busy().IsActive(false);
        button.IsEnabled(true);
        if (!download.ok)
        {
            m_host->Notify(false, Tr("gallery.notDownloaded", L"The package wasn't downloaded"),
                           ToUtf16(download.error));
            co_return;
        }
        // The usual install prompt: what the package adds and every problem in it, plus a check
        // that it's the package the gallery listed.
        ::AltTabPlus::UI::InstallPackageFile(
            m_host->Root(), download.file,
            [weak](bool ok, const std::wstring& title, const std::wstring& message)
            {
                if (auto page = weak.get())
                {
                    page->m_host->Notify(ok, title, message);
                    page->UpdateStates();
                }
            },
            [entry](const Cz::PackagePlan& plan) { return Cz::CheckGalleryPackage(entry, plan); }, true);
    }
}

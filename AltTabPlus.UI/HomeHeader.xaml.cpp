#include "pch.h"

#include "HomeHeader.xaml.h"
#if __has_include("HomeHeader.g.cpp")
#include "HomeHeader.g.cpp"
#endif

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Common/Version.h"
#include "AltTabPlus.Engine/EngineCore.h"
#include "AltTabPlus.Engine/Startup.h"
#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Settings/SettingsEditor.h"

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
    void HomeHeader::Attach(::AltTabPlus::UI::SettingsHost& host)
    {
        m_host             = &host;
        auto* const engine = host.SwitcherEngine();
        const bool on      = engine && !engine->IsPaused();
        StateText().Text(on ? Tr("home.on", L"AltTab+ is on") : Tr("home.paused", L"AltTab+ is paused"));
        const std::wstring version =
            Format(Tr("settings.home.version", L"Version {0}"), {ToUtf16(::AltTabPlus::Common::kVersion)});
        DetailText().Text(Format(host.Editor().Values().GetBool("general.checkForUpdates")
                                     ? Tr("home.updatesOn", L"{0} · Looks for updates by itself")
                                     : Tr("home.updatesOff", L"{0} · Doesn't look for updates"),
                                 {version}));
        TryButton().IsEnabled(on);
        Microsoft::UI::Xaml::Media::Imaging::BitmapImage logo;
        logo.UriSource(Windows::Foundation::Uri(
            (::AltTabPlus::Engine::CurrentExecutable().parent_path() / L"Assets" / L"Logo.png").wstring()));
        Logo().Source(logo);
    }

    void HomeHeader::OnTry(IInspectable const&, RoutedEventArgs const&)
    {
        if (auto* const engine = m_host ? m_host->SwitcherEngine() : nullptr)
            engine->PostCommand(::AltTabPlus::Input::CommandIds::OpenSticky);
    }
}

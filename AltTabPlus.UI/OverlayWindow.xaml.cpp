#include "pch.h"

#include "OverlayWindow.xaml.h"
#if __has_include("OverlayWindow.g.cpp")
#include "OverlayWindow.g.cpp"
#endif

#include <CommCtrl.h>
#include <DispatcherQueue.h>
#include <winrt/Microsoft.UI.Xaml.Media.Animation.h>
#include <winrt/Windows.UI.Composition.h>

#include <algorithm>
#include <cstring>
#include <fstream>
#include <functional>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Common/Tracing.h"
#include "AltTabPlus.Engine/MediaProbe.h"
#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Input/KeyText.h"
#include "AltTabPlus.WindowModel/Desktops.h"
#include "SettingsUi.h"

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "CoreMessaging.lib")

namespace Customization = ::AltTabPlus::Customization;
namespace Engine        = ::AltTabPlus::Engine;
namespace WindowModel   = ::AltTabPlus::WindowModel;
namespace Thumbnails    = ::AltTabPlus::Thumbnails;
namespace CommandIds    = ::AltTabPlus::Input::CommandIds;

using namespace winrt;
using ::AltTabPlus::Common::Tr;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using namespace Microsoft::UI::Xaml::Media;
using namespace Microsoft::UI::Composition::SystemBackdrops;

#pragma comment(lib, "comctl32.lib") // SetWindowSubclass
namespace Tokens = Customization::ColorTokens;

namespace winrt::AltTabPlus_UI::implementation
{
    namespace
    {
        constexpr wchar_t kCloseGlyph = L'';

        Windows::UI::Color ToWinUI(Customization::Color c)
        {
            return Windows::UI::Color{c.a, c.r, c.g, c.b};
        }

        CornerRadius Radius(double r)
        {
            return CornerRadius{r, r, r, r};
        }

        void PlaceAt(FrameworkElement const& element, const Customization::Rect& rect)
        {
            Canvas::SetLeft(element, rect.x);
            Canvas::SetTop(element, rect.y);
            element.Width(rect.width);
            element.Height(rect.height);
        }

        Windows::UI::Text::FontWeight Weight(int weight)
        {
            return Windows::UI::Text::FontWeight{static_cast<uint16_t>(std::clamp(weight, 100, 900))};
        }

        template <typename T> void Mix(std::uintptr_t& seed, const T& value)
        {
            seed ^= std::hash<T>{}(value) + 0x9e3779b97f4a7c15ull + (seed << 6) + (seed >> 2);
        }

        // Refuses the frame styles whoever sets them, so the window is all client area.
        LRESULT CALLBACK KeepFrameless(HWND hwnd, UINT message, WPARAM wParam, LPARAM lParam, UINT_PTR id, DWORD_PTR)
        {
            if (message == WM_NCDESTROY)
                RemoveWindowSubclass(hwnd, &KeepFrameless, id);
            const LRESULT result = DefSubclassProc(hwnd, message, wParam, lParam);
            // Last, because the Windows App SDK's own handler adds the dialog frame here.
            if (message == WM_STYLECHANGING && static_cast<int>(wParam) == GWL_STYLE)
                reinterpret_cast<STYLESTRUCT*>(lParam)->styleNew &= ~static_cast<DWORD>(WS_CAPTION | WS_THICKFRAME);
            return result;
        }
    }

    // ---- Setup --------------------------------------------------------------------------------

    void OverlayWindow::Initialize(Engine::EngineCore& engine, bool reducedMotion)
    {
        m_engine        = &engine;
        m_reducedMotion = reducedMotion;
        m_dispatcher    = Microsoft::UI::Dispatching::DispatcherQueue::GetForCurrentThread();
        m_iconFont      = FontFamily(L"Segoe Fluent Icons, Segoe MDL2 Assets");

        auto native = this->m_inner.as<::IWindowNative>();
        check_hresult(native->get_WindowHandle(&m_hwnd));

        // No title bar or border, never in the taskbar or Alt+Tab, always on top, never focused:
        // the keyboard stays with the app the user is switching from, and the hook does the rest.
        auto appWindow = AppWindow();
        auto presenter = Microsoft::UI::Windowing::OverlappedPresenter::Create();
        presenter.SetBorderAndTitleBar(false, false);
        presenter.IsResizable(false);
        presenter.IsMaximizable(false);
        presenter.IsMinimizable(false);
        presenter.IsAlwaysOnTop(true);
        appWindow.SetPresenter(presenter);
        appWindow.IsShownInSwitchers(false);
        const LONG_PTR exStyle = GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE);
        SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, exStyle | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST);
        SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE) & ~WS_EX_APPWINDOW);
        // The presenter without a border still leaves a dialog frame (and puts it back later): 3 light
        // pixels all around that no theme can reach. The only border is DWM's, in the theme's colour.
        SetWindowSubclass(m_hwnd, &KeepFrameless, 0, 0);
        SetWindowLongPtrW(m_hwnd, GWL_STYLE, GetWindowLongPtrW(m_hwnd, GWL_STYLE) & ~WS_CAPTION);
        SetWindowPos(m_hwnd, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);

        ::AltTabPlus::UI::ApplyLanguage(Root());
        AttachChrome();
        m_thumbnails      = std::make_unique<::AltTabPlus::Thumbnails::ThumbnailManager>(m_dwm, m_hwnd);
        m_backgroundLayer = std::make_unique<BackgroundLayer>(BackgroundHost());
        m_effects.SetReducedMotion(reducedMotion);
        Scroller().ViewChanged([this](auto&&, auto&&) { UpdateThumbnails(); });
        // Opening on another monitor resizes the window while it's hidden, and XAML takes the new
        // size and DPI scale a moment after the first render; place the previews again once it has.
        Root().SizeChanged([this](auto&&, auto&&) { UpdateThumbnails(); });
        Root().Loaded(
            [this](auto&&, auto&&)
            {
                if (auto xamlRoot = Root().XamlRoot(); xamlRoot && !m_xamlRootChanged)
                {
                    m_xamlRootChanged =
                        xamlRoot.Changed(winrt::auto_revoke, [this](auto&&, auto&&) { UpdateThumbnails(); });
                }
            });

        // The wheel moves the selection when there's nothing to scroll.
        Root().PointerWheelChanged(
            [this](auto&&, Input::PointerRoutedEventArgs const& args)
            {
                if (!m_engine || !m_view.visible || m_view.scrolls)
                    return;
                const int delta = args.GetCurrentPoint(Root()).Properties().MouseWheelDelta();
                m_engine->PostCommand(delta > 0 ? CommandIds::Previous : CommandIds::Next);
                args.Handled(true);
            });
        m_hoverTimer = m_dispatcher.CreateTimer();
        m_hoverTimer.IsRepeating(false);
        m_hoverTimer.Tick(
            [this](auto&&, auto&&)
            {
                if (m_engine && m_hoverIndex >= 0)
                    m_engine->PostCommand(CommandIds::Select, EntryIndex(m_hoverIndex));
            });

        // Nothing to show until the engine publishes a visible snapshot.
        appWindow.Hide();
        ScheduleTrim();
    }

    void OverlayWindow::Shutdown()
    {
        for (auto& panel : m_panelWindows)
        {
            get_self<OverlayWindow>(panel)->Shutdown();
            panel.Close();
        }
        m_panelWindows.clear();
        m_engine = nullptr;
        if (m_peekTimer)
            m_peekTimer.Stop();
        m_peek.reset();
        m_thumbnails.reset();
        m_backgroundLayer.reset();
        if (m_mica)
        {
            m_mica.Close();
            m_mica = nullptr;
        }
        if (m_acrylic)
        {
            m_acrylic.Close();
            m_acrylic = nullptr;
        }
    }

    void OverlayWindow::RequestRender()
    {
        if (m_renderQueued.exchange(true) || !m_dispatcher)
        {
            return;
        }
        m_dispatcher.TryEnqueue(
            [weak = get_weak()]
            {
                if (auto self = weak.get())
                {
                    self->m_renderQueued = false;
                    self->Render();
                }
            });
    }

    Windows::Foundation::IAsyncOperation<bool> OverlayWindow::SaveSnapshotAsync(std::wstring path)
    {
        auto strong = get_strong();
        try
        {
            // Mica/Acrylic aren't part of the XAML tree, so paint the theme's tint behind the
            // content while capturing; otherwise light text would sit on transparency.
            // The background's still (videos can't be captured), once its picture has decoded.
            m_stillBackground = true;
            Render();
            for (int i = 0; i < 60 && m_backgroundLayer && m_backgroundLayer->Loading(); ++i)
            {
                co_await winrt::resume_after(std::chrono::milliseconds(50)); // developer tool only
                co_await wil::resume_foreground(m_dispatcher);
            }
            m_stillBackground = false;
            auto root         = Root();
            auto previous     = root.Background();
            if (m_theme)
            {
                auto tint = m_theme->backdropTint;
                tint.a    = 255;
                root.Background(Brush(tint));
            }
            Imaging::RenderTargetBitmap target;
            co_await target.RenderAsync(root);
            root.Background(previous);
            auto pixels = co_await target.GetPixelsAsync();
            if (target.PixelWidth() <= 0 || target.PixelHeight() <= 0)
            {
                co_return false;
            }
            Windows::Storage::Streams::InMemoryRandomAccessStream stream;
            auto encoder = co_await Windows::Graphics::Imaging::BitmapEncoder::CreateAsync(
                Windows::Graphics::Imaging::BitmapEncoder::PngEncoderId(), stream);
            encoder.SetPixelData(Windows::Graphics::Imaging::BitmapPixelFormat::Bgra8,
                                 Windows::Graphics::Imaging::BitmapAlphaMode::Premultiplied,
                                 static_cast<uint32_t>(target.PixelWidth()),
                                 static_cast<uint32_t>(target.PixelHeight()), 96.0, 96.0,
                                 array_view<uint8_t const>(pixels.data(), pixels.Length()));
            co_await encoder.FlushAsync();

            const auto size = static_cast<uint32_t>(stream.Size());
            Windows::Storage::Streams::DataReader reader(stream.GetInputStreamAt(0));
            co_await reader.LoadAsync(size);
            std::vector<uint8_t> bytes(size);
            reader.ReadBytes(bytes);
            std::ofstream file(std::filesystem::path(path), std::ios::binary);
            file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
            co_return file.good();
        }
        catch (const hresult_error& error)
        {
            ATP_LOG_ERROR("Overlay snapshot failed: {}", ::AltTabPlus::Common::ToUtf8(error.message()));
            co_return false;
        }
    }

    // ---- Rendering ----------------------------------------------------------------------------

    void OverlayWindow::Render()
    {
        if (!m_engine)
        {
            return;
        }
        const Engine::SnapshotPtr latest = m_engine->Latest();
        const bool pictures              = m_pictureArrived.exchange(false);
        m_newPictures                    = pictures;
        ForEachPanel([pictures](OverlayWindow& panel) { panel.m_newPictures = pictures; });
        RenderSnapshot(latest);
        RenderPanels(latest);
    }

    template <class F> void OverlayWindow::ForEachPanel(F&& f)
    {
        for (auto& panel : m_panelWindows)
            f(*get_self<OverlayWindow>(panel));
    }

    void OverlayWindow::RenderPanels(const Engine::SnapshotPtr& latest)
    {
        const std::size_t panels =
            latest && latest->OverlayVisible() && latest->geometry ? latest->geometry->panels.size() : 0;
        // Overlays for the other monitors, created the first time a per-monitor layout needs them
        // and kept (hidden) after.
        while (m_engine && panels > m_panelWindows.size() + 1)
        {
            auto window   = make<OverlayWindow>();
            auto* self    = get_self<OverlayWindow>(window);
            self->m_panel = static_cast<int>(m_panelWindows.size()) + 1;
            self->Initialize(*m_engine, m_reducedMotion);
            self->SetMouseOptions(m_hoverSelect, m_hoverDelay);
            self->SetShowPerformance(m_showPerformance);
            self->SetSnapshots(m_snapshots);
            m_panelWindows.push_back(window);
        }
        ForEachPanel([&](OverlayWindow& panel) { panel.RenderSnapshot(latest); });
        if (latest)
            UpdatePeek(*latest);
    }

    void OverlayWindow::UpdatePeek(const Engine::StateSnapshot& snapshot)
    {
        const auto* selected = snapshot.Selected();
        const HWND window =
            snapshot.peek && snapshot.OverlayVisible() && selected && selected->kind == Engine::EntryKind::Window
                ? selected->window.hwnd
                : nullptr;
        if (!window)
        {
            m_peekNext = nullptr;
            if (m_peekTimer)
                m_peekTimer.Stop();
            if (m_peek)
                m_peek->Hide();
            return;
        }
        // Once one window shows, the next ones follow the selection at once.
        if (snapshot.peekDelay.count() <= 0 || (m_peek && m_peek->Target()))
        {
            ShowPeek(window);
            return;
        }
        if (m_peekNext == window)
            return; // already waiting
        m_peekNext = window;
        if (!m_peekTimer)
        {
            m_peekTimer = m_dispatcher.CreateTimer();
            m_peekTimer.IsRepeating(false);
            m_peekTimer.Tick(
                [weak = get_weak()](auto&&, auto&&)
                {
                    if (auto self = weak.get(); self && self->m_peekNext)
                        self->ShowPeek(self->m_peekNext);
                });
        }
        m_peekTimer.Stop();
        m_peekTimer.Interval(snapshot.peekDelay);
        m_peekTimer.Start();
    }

    void OverlayWindow::ShowPeek(HWND window)
    {
        if (!m_peek)
            m_peek = std::make_unique<::AltTabPlus::Thumbnails::PeekWindow>(
                m_dwm,
                [weak = get_weak()]
                {
                    if (auto self = weak.get(); self && self->m_engine)
                        self->m_engine->PostCommand(CommandIds::Activate);
                });
        if (!m_peek->Show(window, m_hwnd))
            return;
        // It went right under this overlay: the other monitors' overlays belong above it too.
        ForEachPanel(
            [&](OverlayWindow& panel)
            {
                SetWindowPos(panel.m_hwnd, m_hwnd, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_NOOWNERZORDER);
            });
    }

    int OverlayWindow::EntryIndex(int index) const noexcept
    {
        return m_panelEntries.empty() || index < 0 || static_cast<std::size_t>(index) >= m_panelEntries.size()
                   ? index
                   : m_panelEntries[static_cast<std::size_t>(index)];
    }

    void OverlayWindow::SetReducedMotion(bool reduced)
    {
        m_reducedMotion = reduced;
        m_effects.SetReducedMotion(reduced);
        ForEachPanel([&](OverlayWindow& panel) { panel.SetReducedMotion(reduced); });
    }

    void OverlayWindow::SetSnapshots(std::shared_ptr<::AltTabPlus::Thumbnails::WindowSnapshots> snapshots)
    {
        m_snapshots = snapshots;
        ForEachPanel([&](OverlayWindow& panel) { panel.SetSnapshots(snapshots); });
    }

    void OverlayWindow::PictureArrived()
    {
        if (m_awaitingPictures)
        {
            m_pictureArrived = true;
            RequestRender();
        }
    }

    void OverlayWindow::RenderSnapshot(const Engine::SnapshotPtr& latest)
    {
        if (!m_engine)
        {
            return;
        }
        try
        {
            ::AltTabPlus::Common::Tracing::ScopedDuration trace("UI.Render");
            const auto renderStart             = std::chrono::steady_clock::now();
            const Engine::SnapshotPtr snapshot = Engine::PanelSnapshot(latest, m_panel);
            if (!snapshot)
            {
                HideOverlay(); // per-monitor: no windows on this monitor now
                return;
            }
            const Engine::OverlayView view = Engine::BuildOverlayView(
                *snapshot, &m_engine->Commands(), ::AltTabPlus::Input::KeyboardLayoutOf(GetForegroundWindow()), true);
            if (!view.visible)
            {
                HideOverlay();
                return;
            }
            m_panelEntries = snapshot->panelEntries;
            m_perMonitor   = snapshot->layout &&
                             snapshot->layout->placement.monitor == ::AltTabPlus::Customization::MonitorRule::Each;
            if (snapshot->theme && snapshot->theme != m_theme)
            {
                ApplyTheme(snapshot->theme, snapshot->layout ? std::string_view(snapshot->layout->name) : "");
            }
            // m_view is still the previous view while this one is drawn; pictures need this one's DPI.
            m_drawingDpi   = view.dpiScale > 0 ? view.dpiScale : 1.0;
            auto signature = Signature(*snapshot);
            WantPictures(view);
            // A carousel goes on from what it shows (a search without results takes its cards away).
            const bool carousel = view.carousel || (m_shown && m_carousel && view.cards.empty());
            if (carousel)
            {
                if (signature != m_signature || m_newPictures || view.selected != m_selected)
                {
                    m_signature = std::move(signature);
                    UpdateCarousel(view);
                }
            }
            else if (signature != m_signature)
            {
                m_signature = std::move(signature);
                Rebuild(view);
            }
            else
            {
                UpdateSelection(view);
            }
            UpdateChrome(view);
            ScrollIntoView(view);
            Place(view);
            ShowBackground(*snapshot, view);
            if (!m_shown)
            {
                ShowOverlay(); // cloaked: the first frame is drawn before anyone sees the window
                WatchFirstFrame(std::chrono::duration_cast<std::chrono::microseconds>(std::chrono::steady_clock::now() -
                                                                                      renderStart));
            }
            m_view = view;
            UpdateThumbnails();
            if (!snapshot->OverlayVisible())
                return; // ready, and waiting for the show delay: a quick switch never shows it
            if (!m_revealed)
                RevealWhenDrawn(*snapshot);
            if (view.textInput && !m_textMode)
            {
                EnterTextMode(view);
            }
            else if (!view.textInput)
            {
                LeaveTextMode();
            }
        }
        catch (const hresult_error& error)
        {
            ATP_LOG_ERROR("Overlay render failed: {}", ::AltTabPlus::Common::ToUtf8(error.message()));
        }
    }

    // Waits for the first frame since the overlay was shown (still cloaked), and shows it if it's due.
    void OverlayWindow::WatchFirstFrame(std::chrono::microseconds render)
    {
        m_buildTime  = render;
        m_frameDrawn = false;
        if (m_waitingForFrame)
            Media::CompositionTarget::Rendering(m_renderingToken);
        m_waitingForFrame = true;
        m_renderingToken  = Media::CompositionTarget::Rendering(
            [weak = get_weak()](auto&&, auto&&)
            {
                auto self = weak.get();
                if (!self || !self->m_waitingForFrame)
                    return;
                self->m_waitingForFrame = false;
                Media::CompositionTarget::Rendering(self->m_renderingToken);
                // This is raised before the frame is handed to DWM; what's queued runs after.
                self->m_dispatcher.TryEnqueue(
                    [weak]
                    {
                        auto self = weak.get();
                        if (!self || !self->m_shown)
                            return;
                        self->m_frameDrawn = true;
                        if (self->m_revealDue)
                            self->Reveal();
                    });
            });
    }

    void OverlayWindow::RevealWhenDrawn(const Engine::StateSnapshot& snapshot)
    {
        m_revealTiming         = {};
        m_revealTiming.windows = snapshot.entries.size();
        m_revealTiming.layout  = snapshot.layout ? snapshot.layout->name : std::string();
        m_due                  = snapshot.visibleSince;
        m_opened               = snapshot.openedAt;
        if (m_frameDrawn)
        {
            Reveal();
            return;
        }
        if (m_revealDue)
            return; // already waiting
        m_revealDue = true;
        // No frames are drawn while the screen is locked or off: don't wait for one for ever.
        if (!m_revealTimer)
        {
            m_revealTimer = m_dispatcher.CreateTimer();
            m_revealTimer.IsRepeating(false);
            m_revealTimer.Interval(std::chrono::milliseconds(100));
            m_revealTimer.Tick(
                [weak = get_weak()](auto&&, auto&&)
                {
                    if (auto self = weak.get(); self && self->m_revealDue)
                        self->Reveal();
                });
        }
        m_revealTimer.Start();
    }

    // The whole overlay appears at once: its backdrop, cards and live previews, already drawn.
    void OverlayWindow::Reveal()
    {
        m_revealDue = false;
        if (m_revealTimer)
            m_revealTimer.Stop();
        m_revealed = true;
        PlayOpenAnimation();
        Cloak(false);
        Announce(m_view);

        const auto now          = std::chrono::steady_clock::now();
        m_revealTiming.fromDue  = std::chrono::duration_cast<std::chrono::microseconds>(now - m_due);
        m_revealTiming.fromOpen = std::chrono::duration_cast<std::chrono::microseconds>(now - m_opened);
        m_revealTiming.render   = m_buildTime;
        m_lastFrame             = m_revealTiming;
        m_recentFrames.push_back(m_lastFrame);
        if (m_recentFrames.size() > 20)
            m_recentFrames.pop_front();
        ATP_TRACE_EVENT("UI.FirstFrame", TraceLoggingInt64(m_lastFrame.fromDue.count(), "FromDueUs"),
                        TraceLoggingInt64(m_lastFrame.fromOpen.count(), "FromOpenUs"));
        UpdatePerfText();
        if (m_frameObserver)
            m_frameObserver(m_lastFrame);
    }

    // A cloaked window is composed by DWM like any other, but not shown and never clicked.
    void OverlayWindow::Cloak(bool cloak)
    {
        const BOOL value = cloak;
        DwmSetWindowAttribute(m_hwnd, DWMWA_CLOAK, &value, sizeof(value));
    }

    void OverlayWindow::DropThumbnails()
    {
        ForEachPanel([](OverlayWindow& panel) { panel.DropThumbnails(); });
        if (m_thumbnails)
            m_thumbnails->Clear();
        m_signature.clear();
    }

    void OverlayWindow::SetShowPerformance(bool show)
    {
        m_showPerformance = show;
        UpdatePerfText();
        ForEachPanel([&](OverlayWindow& panel) { panel.SetShowPerformance(show); });
    }

    // The debug readout (setting "Show performance numbers"), drawn last so it's on top.
    void OverlayWindow::UpdatePerfText()
    {
        if (!m_showPerformance)
        {
            if (m_perfText)
                m_perfText.Visibility(Visibility::Collapsed);
            return;
        }
        if (!m_perfText)
        {
            m_perfText = TextBlock();
            m_perfText.FontSize(11);
            m_perfText.Margin(Thickness{8, 4, 8, 4});
            m_perfText.HorizontalAlignment(HorizontalAlignment::Right);
            m_perfText.VerticalAlignment(VerticalAlignment::Bottom);
            m_perfText.IsHitTestVisible(false);
            Root().Children().Append(m_perfText);
        }
        if (m_theme)
            m_perfText.Foreground(Brush(m_theme->Get(Customization::ColorTokens::TextSecondary)));
        wchar_t text[160];
        swprintf_s(text, L"first frame %.1f ms (%.1f ms from open) · build %.1f ms · %zu windows",
                   m_lastFrame.fromDue.count() / 1000.0, m_lastFrame.fromOpen.count() / 1000.0,
                   m_lastFrame.render.count() / 1000.0, m_lastFrame.windows);
        m_perfText.Text(text);
        m_perfText.Visibility(Visibility::Visible);
    }

    // What the built cards depend on, apart from the selection (which only restyles two cards).
    std::vector<std::uintptr_t> OverlayWindow::Signature(const Engine::StateSnapshot& snapshot)
    {
        std::vector<std::uintptr_t> signature;
        signature.reserve(snapshot.entries.size() + 2);
        signature.push_back(reinterpret_cast<std::uintptr_t>(snapshot.geometry.get()));
        signature.push_back(reinterpret_cast<std::uintptr_t>(snapshot.theme.get()));
        signature.push_back(std::hash<std::wstring>{}(snapshot.search));
        for (const auto& entry : snapshot.entries)
        {
            std::uintptr_t seed = reinterpret_cast<std::uintptr_t>(entry.window.hwnd);
            Mix(seed, entry.window.title);
            Mix(seed, reinterpret_cast<std::uintptr_t>(entry.icon.get()));
            Mix(seed, entry.pinned);
            Mix(seed, entry.marked);
            Mix(seed, entry.set);
            Mix(seed, static_cast<int>(entry.sound));
            Mix(seed, entry.windowCount);
            Mix(seed, entry.excerpt);
            Mix(seed, entry.window.topmost);
            Mix(seed, entry.window.onOtherDesktop);
            Mix(seed, entry.window.hung);
            Mix(seed, entry.window.elevated);
            Mix(seed, static_cast<int>(entry.window.state));
            signature.push_back(seed);
        }
        return signature;
    }

    void OverlayWindow::ApplyTheme(const std::shared_ptr<const Customization::ResolvedTheme>& theme,
                                   std::string_view layout)
    {
        m_theme = theme;
        m_brushes.clear();
        m_signature.clear(); // every card needs the new brushes
        m_font = FontFamily(::AltTabPlus::Common::ToUtf16(theme->typography.fontFamily));
        StyleChrome();
        m_effects.SetTheme(*theme, m_reducedMotion);
        m_icons.clear(); // iconStyle may have changed
        m_pictures.clear();

        // The scroll bar's thumb in the theme's scrollbar colour (WinUI's ScrollBar resources).
        auto scrollResources = Scroller().Resources();
        for (const wchar_t* key :
             {L"ScrollBarThumbFill", L"ScrollBarThumbFillPointerOver", L"ScrollBarThumbFillPressed",
              L"ScrollBarPanningThumbBackground", L"ScrollBarThumbBackground"})
            scrollResources.Insert(box_value(key), Brush(theme->Get(Tokens::Scrollbar)));

        // The theme as a resource dictionary keyed by token name, for anything bound in XAML.
        auto resources = Root().Resources();
        for (const auto& [token, color] : theme->colors)
        {
            resources.Insert(box_value(::AltTabPlus::Common::ToUtf16(token)), Brush(color));
        }
        Root().RequestedTheme(theme->dark ? ElementTheme::Dark : ElementTheme::Light);
        ApplyBackdrop();

        // Rounded corners and the border colour of the window itself come from DWM. Rounding also gives
        // the window a shadow, which would outline a switcher that has nothing behind its cards.
        const bool invisible =
            !theme->highContrast && Customization::IsInvisible(theme->backdrop) && !theme->BackgroundFor(layout);
        const DWM_WINDOW_CORNER_PREFERENCE corners =
            theme->shape.overlayRadius > 0 && !invisible ? DWMWCP_ROUND : DWMWCP_DONOTROUND;
        DwmSetWindowAttribute(m_hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &corners, sizeof(corners));
        // DWM's border can't be translucent: the faint white of most themes would be solid white. So
        // it gets the colour it would have over the overlay's own background.
        const Customization::Color token = theme->Get(Tokens::OverlayBorder);
        const auto border    = Customization::Composite(token, Customization::WithAlpha(theme->backdropTint, 255));
        COLORREF borderColor = theme->shape.borderThickness > 0 && token.a > 0 && !invisible
                                   ? RGB(border.r, border.g, border.b)
                                   : DWMWA_COLOR_NONE;
        DwmSetWindowAttribute(m_hwnd, DWMWA_BORDER_COLOR, &borderColor, sizeof(borderColor));
    }

    void OverlayWindow::ApplyBackdrop()
    {
        if (m_mica)
        {
            m_mica.Close();
            m_mica = nullptr;
        }
        if (m_acrylic)
        {
            m_acrylic.Close();
            m_acrylic = nullptr;
        }
        const auto& theme = *m_theme;
        auto tint         = theme.backdropTint;

        // The overlay is never the active window, so tell the backdrop it is: otherwise Mica and
        // Acrylic fall back to their flat "inactive" colour.
        m_backdropConfig = SystemBackdropConfiguration();
        m_backdropConfig.IsInputActive(true);
        m_backdropConfig.Theme(theme.dark ? SystemBackdropTheme::Dark : SystemBackdropTheme::Light);
        auto target = this->try_as<Microsoft::UI::Composition::ICompositionSupportsSystemBackdrop>();

        using Type = Customization::BackdropType;
        Type type  = theme.highContrast ? Type::Solid : theme.backdrop.type;
        if ((type == Type::Mica || type == Type::MicaAlt) && !MicaController::IsSupported())
        {
            type = Type::Acrylic;
        }
        const bool seeThrough = target && (type == Type::Transparent || type == Type::None);
        SetSeeThrough(seeThrough);
        if (type != Type::Solid && type != Type::Mica && type != Type::MicaAlt && !seeThrough &&
            !DesktopAcrylicController::IsSupported())
        {
            type = Type::Solid;
        }

        if (target)
            target.SystemBackdrop(Windows::UI::Composition::CompositionBrush{nullptr});
        const float tintOpacity = static_cast<float>(std::clamp(theme.backdrop.tintOpacity, 0.0, 1.0));
        const float luminosity  = static_cast<float>(std::clamp(theme.backdrop.luminosity, 0.0, 1.0));
        auto opaqueTint         = tint;
        opaqueTint.a            = 255;
        if ((type == Type::Mica || type == Type::MicaAlt) && target)
        {
            m_mica = MicaController();
            m_mica.Kind(type == Type::MicaAlt ? Microsoft::UI::Composition::SystemBackdrops::MicaKind::BaseAlt
                                              : Microsoft::UI::Composition::SystemBackdrops::MicaKind::Base);
            m_mica.TintColor(ToWinUI(opaqueTint));
            m_mica.TintOpacity(tintOpacity);
            m_mica.LuminosityOpacity(luminosity);
            m_mica.FallbackColor(ToWinUI(opaqueTint));
            m_mica.SetSystemBackdropConfiguration(m_backdropConfig);
            Root().Background(Brush(Customization::Color{0, 0, 0, 0}));
        }
        else if (seeThrough)
        {
            // What's behind the switcher, through the tint at its opacity (no blur).
            auto glass = tint;
            glass.a = type == Type::None ? std::uint8_t{0} : static_cast<std::uint8_t>(std::lround(255 * tintOpacity));
            target.SystemBackdrop(SystemCompositor().CreateColorBrush(ToWinUI(glass)));
            Root().Background(Brush(Customization::Color{0, 0, 0, 0}));
        }
        else if (type == Type::Image)
        {
            // An opaque tint with the picture (the theme's background layer) over it.
            Root().Background(Brush(opaqueTint));
        }
        else if (type != Type::Solid && target)
        {
            m_acrylic = DesktopAcrylicController();
            m_acrylic.TintColor(ToWinUI(opaqueTint));
            m_acrylic.TintOpacity(tintOpacity);
            m_acrylic.LuminosityOpacity(luminosity);
            m_acrylic.FallbackColor(ToWinUI(opaqueTint));
            m_acrylic.SetSystemBackdropConfiguration(m_backdropConfig);
            Root().Background(Brush(Customization::Color{0, 0, 0, 0}));
        }
        else
        {
            Root().Background(Brush(opaqueTint));
        }
        m_backdropAttached = false;
        AttachBackdrop(m_shown);
    }

    // DWM takes a window's own surface as opaque black, under whatever its content leaves clear. "Blur
    // behind" makes it honour the surface's alpha; the region is outside the window, so nothing is blurred
    // (and since Windows 8 nothing would be).
    void OverlayWindow::SetSeeThrough(bool seeThrough)
    {
        const HRGN nowhere = CreateRectRgn(-2, -2, -1, -1);
        DWM_BLURBEHIND blur{};
        blur.dwFlags  = DWM_BB_ENABLE | DWM_BB_BLURREGION;
        blur.fEnable  = seeThrough;
        blur.hRgnBlur = nowhere;
        if (const HRESULT result = DwmEnableBlurBehindWindow(m_hwnd, &blur); FAILED(result))
            ATP_LOG_WARN("Overlay: couldn't make the window see-through ({:#x})", static_cast<unsigned>(result));
        DeleteObject(nowhere); // DWM keeps its own copy
    }

    // System backdrop brushes are Windows.UI.Composition ones, so the "transparent" backdrop needs
    // that compositor, which needs a Windows.System dispatcher queue on this thread.
    Windows::UI::Composition::Compositor OverlayWindow::SystemCompositor()
    {
        if (!m_systemCompositor)
        {
            if (!Windows::System::DispatcherQueue::GetForCurrentThread())
            {
                DispatcherQueueOptions options{sizeof(options), DQTYPE_THREAD_CURRENT, DQTAT_COM_NONE};
                check_hresult(CreateDispatcherQueueController(
                    options,
                    reinterpret_cast<ABI::Windows::System::IDispatcherQueueController**>(put_abi(m_systemQueue))));
            }
            m_systemCompositor = Windows::UI::Composition::Compositor();
        }
        return m_systemCompositor;
    }

    // The backdrop works away even while the window is hidden, so it's attached only while the
    // overlay shows (idle CPU budget).
    void OverlayWindow::AttachBackdrop(bool attach)
    {
        if (attach == m_backdropAttached)
            return;
        auto target = this->try_as<Microsoft::UI::Composition::ICompositionSupportsSystemBackdrop>();
        if (!target)
            return;
        if (attach)
        {
            if (m_mica)
                m_mica.AddSystemBackdropTarget(target);
            if (m_acrylic)
                m_acrylic.AddSystemBackdropTarget(target);
        }
        else
        {
            if (m_mica)
                m_mica.RemoveAllSystemBackdropTargets();
            if (m_acrylic)
                m_acrylic.RemoveAllSystemBackdropTargets();
        }
        m_backdropAttached = attach;
    }

    void OverlayWindow::Rebuild(const Engine::OverlayView& view)
    {
        StopCarousel();
        m_leaving.clear();
        m_carousel    = false;
        auto children = Cards().Children();
        children.Clear();
        m_effects.Begin(Cards(), view.cards.size());
        // Cards from last time, by what they show: most survive between openings (only the order
        // changes), and moving one is far cheaper than building it.
        std::unordered_map<std::wstring, CardElements> pool;
        for (auto& old : m_cards)
            pool.emplace(old.key, std::move(old));
        m_cards.clear();
        m_cards.reserve(view.cards.size());
        // A finger scrolls a list that's too long; when it fits, the finger is the card's (AttachMouse).
        const auto manipulation = view.scrolls ? Input::ManipulationModes::System : Input::ManipulationModes::None;
        for (const auto& card : view.cards)
        {
            std::wstring key = CardKey(card, view);
            CardElements elements;
            if (auto found = pool.find(key); found != pool.end())
            {
                elements = std::move(found->second);
                pool.erase(found);
                elements.slot->index = card.index;
                elements.slot->rect  = card.rect;
                elements.slot->piece = card.index;
                PlaceAt(elements.card, card.rect);
                elements.hovered = false;
                elements.pressed = false;
            }
            else
            {
                elements = MakeCard(card, view, std::move(key));
            }
            elements.card.ManipulationMode(manipulation);
            elements.selected = card.selected;
            elements.pose     = card.pose;
            elements.shadow   = m_effects.AddShadow(card.rect, card.content.scale);
            StyleCard(elements);
            children.Append(elements.card);
            m_cards.push_back(std::move(elements));
        }
        m_selected = view.selected;
        SelectEffects(view, std::nullopt);
        if (m_revealed)
            Announce(view); // else when it's shown

        // Section titles for layouts that group windows (by app, monitor or desktop).
        for (const auto& header : view.headers)
        {
            auto title = Text(header.label, m_theme->typography.appName, Tokens::TextSecondary, 1.0);
            title.FontWeight(Weight(600));
            title.VerticalAlignment(VerticalAlignment::Bottom);
            PlaceAt(title, header.rect);
            children.Append(title);
        }

        PlaceContent(view);
    }

    void OverlayWindow::PlaceContent(const Engine::OverlayView& view)
    {
        Cards().Width(view.contentWidth);
        Cards().Height(view.contentHeight);
        Scroller().Margin(Thickness{view.content.x, view.content.y, 0, 0});
        Scroller().Width(view.content.width);
        Scroller().Height(view.content.height);

        // Drop bitmaps of icons nobody uses any more.
        std::erase_if(m_icons, [](const auto& entry) { return entry.second.icon.expired(); });
    }

    // Builds a card that isn't in the pool. In a carousel it's drawn at the front card's size on a
    // canvas of its own, which is what moves (DrawPose).
    OverlayWindow::CardElements OverlayWindow::MakeCard(const Engine::CardView& card, const Engine::OverlayView& view,
                                                        std::wstring key)
    {
        CardElements elements;
        elements.key      = std::move(key);
        elements.card     = BuildCard(card);
        elements.slot     = std::exchange(m_pendingSlot, nullptr);
        elements.stateful = std::move(m_pendingStateful);
        m_pendingStateful.clear();
        elements.preview     = std::exchange(m_pendingPreview, nullptr);
        elements.window      = card.window;
        elements.slot->piece = card.index;
        // (Only windows have a last picture; the others may share one window.)
        elements.who         = std::to_wstring(reinterpret_cast<std::uintptr_t>(card.window)) + L'|' +
                               (card.lastFrame ? std::wstring() : card.title);
        elements.marked      = card.marked;
        elements.hasPicture  = LastFrameOf(card.window, card.lastFrame) != nullptr;
        elements.livePreview = card.content.preview && (view.carousel ? card.liveInFront : card.livePreview);
        if (card.content.preview)
        {
            const auto& preview = *card.content.preview;
            if (card.content.hintKey && !card.hint.empty())
                elements.insetTop = card.content.hintKey->Bottom() - preview.y;
            if (card.content.badges && !card.badges.empty())
                elements.insetBottom = preview.Bottom() - card.content.badges->y;
        }
        elements.accent = card.accent ? std::optional<Customization::Color>(
                                            Customization::Color{card.accent->r, card.accent->g, card.accent->b})
                                      : std::nullopt;
        Automation::AutomationProperties::SetName(
            elements.card, card.accessibleName.empty() ? card.title + L", " + card.appName : card.accessibleName);
        if (view.carousel)
        {
            PlaceAt(elements.card, view.front);
            elements.turn = Canvas();
            PlaceAt(elements.turn, view.front); // it turns about the card's middle
            elements.shadow = m_effects.MakeShadowFor(view.front);
            if (elements.shadow)
                elements.turn.Children().Append(elements.shadow);
            elements.turn.Children().Append(elements.card);
            elements.mount = Canvas();
            elements.mount.Children().Append(elements.turn);
            elements.place = Media::CompositeTransform();
            elements.mount.RenderTransform(elements.place);
        }
        return elements;
    }

    // Everything a built card shows apart from its place and selection. Same key = reusable.
    std::wstring OverlayWindow::CardKey(const Engine::CardView& card, const Engine::OverlayView& view) const
    {
        std::wstring key;
        key.reserve(160 + card.title.size() + card.appName.size());
        const auto number = [&](double value)
        {
            key += std::to_wstring(std::llround(value * 100));
            key += L'|';
        };
        number(static_cast<double>(reinterpret_cast<std::uintptr_t>(card.window)));
        number(static_cast<double>(reinterpret_cast<std::uintptr_t>(card.icon.get())));
        number(static_cast<double>(reinterpret_cast<std::uintptr_t>(m_theme.get())));
        key += card.title + L'|' + card.appName + L'|' + card.hint + L'|';
        for (const auto badge : card.badges)
            number(static_cast<int>(badge));
        for (const auto& range : card.titleMatches)
            number(range.start * 1000.0 + range.length);
        key += L'/';
        for (const auto& range : card.appNameMatches)
            number(range.start * 1000.0 + range.length);
        number(view.carousel ? card.liveInFront : card.livePreview);
        number(view.carousel);
        // A newer picture of the window makes a new card.
        number(static_cast<double>(reinterpret_cast<std::uintptr_t>(LastFrameOf(card.window, card.lastFrame).get())));
        for (const auto& element : card.elements)
        {
            number(static_cast<int>(element.type));
            number(element.rect.x);
            number(element.rect.y);
            number(element.rect.width);
            number(element.rect.height);
            key += element.text + L'|';
            key += ::AltTabPlus::Common::ToUtf16(element.color + "/" + element.background) + L'|';
            number(element.opacity);
            for (const auto* state : {&element.hover, &element.pressed})
            {
                if (*state)
                {
                    key += ::AltTabPlus::Common::ToUtf16((*state)->color + "/" + (*state)->background) + L'|';
                    number((*state)->opacity.value_or(1.0));
                    number((*state)->cornerRadius.value_or(-1.0));
                }
            }
        }
        number(card.accent ? (card.accent->r << 16 | card.accent->g << 8 | card.accent->b) + 1 : 0);
        number(view.carousel ? view.front.width : card.rect.width);
        number(view.carousel ? view.front.height : card.rect.height);
        number(card.content.scale);
        for (const auto* part : {&card.content.icon, &card.content.title, &card.content.appName, &card.content.preview,
                                 &card.content.badges, &card.content.closeButton, &card.content.hintKey})
        {
            if (*part)
            {
                number((*part)->x);
                number((*part)->y);
                number((*part)->width);
                number((*part)->height);
            }
            else
            {
                key += L"-|";
            }
        }
        return key;
    }

    Border OverlayWindow::BuildCard(const Engine::CardView& view)
    {
        const auto& theme   = *m_theme;
        const double scale  = view.content.scale;
        const auto& content = view.content;
        // Handlers read the card's place from here, so the card can be reused when it moves.
        auto slot     = std::make_shared<CardSlot>(CardSlot{view.index, view.rect});
        m_pendingSlot = slot;

        Border card;
        PlaceAt(card, view.rect);
        card.CornerRadius(Radius(theme.shape.cardRadius * scale));
        Canvas inner;
        card.Child(inner);
        auto children = inner.Children();

        auto addIcon = [&](const Customization::Rect& rect)
        {
            if (auto source = IconSource(view.icon, rect.height))
            {
                Image image;
                image.Source(source);
                image.Stretch(Stretch::Uniform);
                PlaceAt(image, rect);
                children.Append(image);
            }
            else
            {
                auto glyph = Glyph(view.noIconGlyph, rect.height * 0.8, Tokens::TextSecondary);
                PlaceAt(glyph, rect);
                children.Append(glyph);
            }
        };

        FrameworkElement previewElement{nullptr};
        if (!view.elements.empty())
        {
            previewElement = DrawElements(view, children, slot);
        }
        else if (content.preview)
        {
            // The app's icon, under the live thumbnail: it shows while the thumbnail isn't there
            // (minimised windows, over the live limit, or a window DWM can't preview).
            Border preview;
            previewElement = preview;
            preview.Background(Brush(Tokens::CardPressed));
            preview.CornerRadius(Radius(theme.shape.thumbnailRadius * scale));
            PlaceAt(preview, *content.preview);
            children.Append(preview);
            // The window's last saved picture when there is one (a minimised window, or the
            // moment before a live thumbnail appears), else the app's icon.
            if (!AddLastFrame(children, view.window, view.lastFrame, *content.preview,
                              theme.shape.thumbnailRadius * scale))
            {
                const double size =
                    std::min({48.0 * scale, content.preview->width * 0.5, content.preview->height * 0.6});
                addIcon({content.preview->CenterX() - size / 2, content.preview->CenterY() - size / 2, size, size});
            }
        }
        if (content.icon && view.elements.empty())
        {
            addIcon(*content.icon);
        }
        if (view.elements.empty() && (content.title))
        {
            auto title = Highlighted(view.title, view.titleMatches, theme.typography.title, Tokens::TextPrimary, scale);
            title.TextAlignment(content.preview || !content.icon || content.title->x > content.icon->x
                                    ? TextAlignment::Left
                                    : TextAlignment::Center);
            PlaceAt(title, *content.title);
            children.Append(title);
        }
        if (view.elements.empty() && (content.appName))
        {
            auto appName =
                Highlighted(view.appName, view.appNameMatches, theme.typography.appName, Tokens::TextSecondary, scale);
            appName.TextAlignment(content.preview || !content.icon || content.appName->x > content.icon->x
                                      ? TextAlignment::Left
                                      : TextAlignment::Center);
            PlaceAt(appName, *content.appName);
            children.Append(appName);
        }
        if (view.elements.empty() && (content.badges && !view.badges.empty()))
        {
            StackPanel row;
            row.Orientation(Orientation::Horizontal);
            row.Spacing(4 * scale);
            const double height = content.badges->height;
            for (const auto badge : view.badges)
            {
                const auto info = Engine::Describe(badge);
                Border pill;
                pill.Background(Brush(Tokens::BadgeBackground));
                pill.CornerRadius(Radius(height / 2));
                pill.Height(height);
                pill.MinWidth(height);
                pill.Padding(Thickness{height * 0.2, 0, height * 0.2, 0});
                auto glyph = Glyph(info.glyph, height * 0.6, Tokens::BadgeText);
                glyph.HorizontalAlignment(HorizontalAlignment::Center);
                pill.Child(glyph);
                ToolTipService::SetToolTip(pill, box_value(hstring(Engine::BadgeText(info))));
                row.Children().Append(pill);
            }
            Canvas::SetLeft(row, content.badges->x);
            Canvas::SetTop(row, content.badges->y);
            row.Height(content.badges->height);
            row.MaxWidth(content.badges->width);
            children.Append(row);
        }
        if (view.elements.empty() && (content.hintKey && !view.hint.empty()))
        {
            Border hint;
            hint.Background(Brush(Tokens::HintBackground));
            hint.CornerRadius(Radius(4 * scale));
            auto label = Text(view.hint, theme.typography.hint, Tokens::HintText, scale);
            label.HorizontalAlignment(HorizontalAlignment::Center);
            label.VerticalAlignment(VerticalAlignment::Center);
            hint.Child(label);
            PlaceAt(hint, *content.hintKey);
            children.Append(hint);
        }
        if (view.elements.empty() && (content.closeButton))
        {
            Border close;
            close.Background(Brush(Customization::Color{0, 0, 0, 0})); // transparent but hit-testable
            close.CornerRadius(Radius(4 * scale));
            auto glyph = Glyph(kCloseGlyph, content.closeButton->height * 0.5, Tokens::TextSecondary);
            glyph.HorizontalAlignment(HorizontalAlignment::Center);
            glyph.VerticalAlignment(VerticalAlignment::Center);
            close.Child(glyph);
            PlaceAt(close, *content.closeButton);
            ToolTipService::SetToolTip(close, box_value(Tr("overlay.closeWindow", L"Close window")));
            close.PointerEntered([this, close](auto&&, auto&&) { close.Background(Brush(Tokens::CloseButton)); });
            close.PointerExited([this, close](auto&&, auto&&)
                                { close.Background(Brush(Customization::Color{0, 0, 0, 0})); });
            close.Tapped(
                [this, slot](auto&&, Input::TappedRoutedEventArgs const& args)
                {
                    args.Handled(true);
                    if (m_engine)
                        m_engine->PostCommand(CommandIds::CloseWindow, EntryIndex(slot->index));
                });
            children.Append(close);
        }

        m_pendingPreview = previewElement;

        // Mouse: hover and press feedback, click to switch.
        card.PointerEntered(
            [this, slot](auto&&, auto&&)
            {
                if (slot->piece < static_cast<int>(m_cards.size()))
                {
                    m_cards[slot->piece].hovered = true;
                    StyleCard(m_cards[slot->piece]);
                }
            });
        card.PointerExited(
            [this, slot](auto&&, auto&&)
            {
                if (slot->piece < static_cast<int>(m_cards.size()))
                {
                    m_cards[slot->piece].hovered = false;
                    m_cards[slot->piece].pressed = false;
                    StyleCard(m_cards[slot->piece]);
                }
            });
        card.PointerPressed(
            [this, slot](auto&&, auto&&)
            {
                if (slot->piece < static_cast<int>(m_cards.size()))
                {
                    m_cards[slot->piece].pressed = true;
                    StyleCard(m_cards[slot->piece]);
                }
            });
        card.Tapped(
            [this, slot](auto&&, auto&&)
            {
                if (m_suppressTap)
                {
                    m_suppressTap = false;
                    return;
                }
                // Ctrl+click picks several windows, like in File Explorer.
                const bool pick = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                if (m_engine)
                    m_engine->PostCommand(pick ? CommandIds::Mark : CommandIds::Activate, EntryIndex(slot->index));
            });
        AttachMouse(card, slot);
        return card;
    }

    // Layout v2: every element is already placed and filled in by the
    // engine; this only turns each into a control. Returns the preview area (for the thumbnail).
    FrameworkElement OverlayWindow::DrawElements(const Engine::CardView& view, UIElementCollection const& children,
                                                 const std::shared_ptr<CardSlot>& slot)
    {
        using Customization::ElementType;
        const auto& theme  = *m_theme;
        const double scale = view.content.scale;
        FrameworkElement preview{nullptr};
        const auto brush = [this](const std::string& spec, std::string_view fallback)
        { return ElementBrush(spec, fallback); };
        const auto radius = [&](const Engine::ElementView& e, double fallback)
        { return Radius(e.cornerRadius ? *e.cornerRadius * scale : fallback); };
        for (const auto& e : view.elements)
        {
            FrameworkElement element{nullptr};
            switch (e.type)
            {
            case ElementType::Shape:
            case ElementType::Stack:
            {
                Border shape;
                shape.Background(brush(e.background, Tokens::CardBorder));
                shape.CornerRadius(radius(e, 0));
                element = shape;
                break;
            }
            case ElementType::Thumbnail:
            {
                Border box;
                box.Background(brush(e.background, Tokens::CardPressed));
                box.CornerRadius(radius(e, theme.shape.thumbnailRadius * scale));
                if (!preview)
                    preview = box;
                PlaceAt(box, e.rect);
                box.Opacity(e.opacity);
                children.Append(box);
                // The saved picture or the icon under the live thumbnail, as in v1 cards.
                if (AddLastFrame(children, view.window, view.lastFrame, e.rect,
                                 radius(e, theme.shape.thumbnailRadius * scale).TopLeft))
                    continue;
                const double size = std::min({48.0 * scale, e.rect.width * 0.5, e.rect.height * 0.6});
                const Customization::Rect iconRect{e.rect.CenterX() - size / 2, e.rect.CenterY() - size / 2, size,
                                                   size};
                if (auto source = IconSource(view.icon, iconRect.height))
                {
                    Image image;
                    image.Source(source);
                    PlaceAt(image, iconRect);
                    children.Append(image);
                }
                continue;
            }
            case ElementType::Image:
            {
                Image image;
                image.Source(PictureSource(e.image, e.rect.width));
                image.Stretch(Stretch::Uniform);
                element = image;
                break;
            }
            case ElementType::Icon:
            {
                if (auto source = IconSource(view.icon, e.rect.height))
                {
                    Image image;
                    image.Source(source);
                    image.Stretch(Stretch::Uniform);
                    element = image;
                }
                else
                {
                    element = Glyph(view.noIconGlyph, e.rect.height * 0.8, Tokens::TextSecondary);
                }
                break;
            }
            case ElementType::Text:
            {
                const auto& style               = e.role == "appName"  ? theme.typography.appName
                                                  : e.role == "search" ? theme.typography.search
                                                  : e.role == "hint"   ? theme.typography.hint
                                                                       : theme.typography.title;
                const std::string_view fallback = e.role == "title" ? Tokens::TextPrimary : Tokens::TextSecondary;
                TextBlock text = e.isTitle     ? Highlighted(e.text, view.titleMatches, style, fallback, scale)
                                 : e.isAppName ? Highlighted(e.text, view.appNameMatches, style, fallback, scale)
                                               : Text(e.text, style, fallback, scale);
                if (!e.color.empty())
                    text.Foreground(brush(e.color, fallback));
                if (e.lines > 1)
                {
                    text.TextWrapping(TextWrapping::WrapWholeWords);
                    text.MaxLines(e.lines);
                }
                element = text;
                break;
            }
            case ElementType::Badges:
            {
                if (view.badges.empty())
                    continue;
                StackPanel row;
                row.Orientation(Orientation::Horizontal);
                row.Spacing(4 * scale);
                const double height = e.rect.height;
                for (const auto badge : view.badges)
                {
                    const auto info = Engine::Describe(badge);
                    Border pill;
                    pill.Background(Brush(Tokens::BadgeBackground));
                    pill.CornerRadius(Radius(height / 2));
                    pill.Height(height);
                    pill.MinWidth(height);
                    pill.Padding(Thickness{height * 0.2, 0, height * 0.2, 0});
                    auto glyph = Glyph(info.glyph, height * 0.6, Tokens::BadgeText);
                    glyph.HorizontalAlignment(HorizontalAlignment::Center);
                    pill.Child(glyph);
                    ToolTipService::SetToolTip(pill, box_value(hstring(Engine::BadgeText(info))));
                    row.Children().Append(pill);
                }
                Canvas::SetLeft(row, e.rect.x);
                Canvas::SetTop(row, e.rect.y);
                row.Height(e.rect.height);
                row.MaxWidth(e.rect.width);
                row.Opacity(e.opacity);
                children.Append(row);
                continue;
            }
            case ElementType::Hint:
            {
                if (view.hint.empty())
                    continue;
                Border hint;
                hint.Background(brush(e.background, Tokens::HintBackground));
                hint.CornerRadius(radius(e, 4 * scale));
                auto label = Text(view.hint, theme.typography.hint, Tokens::HintText, scale);
                label.HorizontalAlignment(HorizontalAlignment::Center);
                label.VerticalAlignment(VerticalAlignment::Center);
                hint.Child(label);
                element = hint;
                break;
            }
            case ElementType::Button:
            {
                Border button;
                button.Background(Brush(Customization::Color{0, 0, 0, 0})); // transparent but hit-testable
                button.CornerRadius(radius(e, 4 * scale));
                auto glyph = Glyph(e.glyph, e.rect.height * 0.5, Tokens::TextSecondary);
                glyph.HorizontalAlignment(HorizontalAlignment::Center);
                glyph.VerticalAlignment(VerticalAlignment::Center);
                button.Child(glyph);
                button.PointerEntered([this, button](auto&&, auto&&)
                                      { button.Background(Brush(Tokens::CloseButton)); });
                button.PointerExited([this, button](auto&&, auto&&)
                                     { button.Background(Brush(Customization::Color{0, 0, 0, 0})); });
                button.Tapped(
                    [this, slot, command = e.command](auto&&, Input::TappedRoutedEventArgs const& args)
                    {
                        args.Handled(true);
                        if (m_engine && !command.empty())
                            m_engine->PostCommand(command, EntryIndex(slot->index));
                    });
                element = button;
                break;
            }
            default: continue;
            }
            if (!element)
                continue;
            PlaceAt(element, e.rect);
            element.Opacity(e.opacity);
            if (!e.tooltip.empty())
                ToolTipService::SetToolTip(element, box_value(e.tooltip));
            children.Append(element);
            // Pointer states restyle these in place (StyleCard); geometry never changes.
            if ((e.hover || e.pressed) &&
                (e.type == ElementType::Text || e.type == ElementType::Shape || e.type == ElementType::Stack ||
                 e.type == ElementType::Hint || e.type == ElementType::Icon))
            {
                StatefulElement stateful;
                stateful.element             = element;
                stateful.text                = e.type == ElementType::Text;
                stateful.fallback            = e.type == ElementType::Text
                                                   ? (e.role == "title" ? Tokens::TextPrimary : Tokens::TextSecondary)
                                               : e.type == ElementType::Hint ? Tokens::HintBackground
                                               : e.type == ElementType::Icon ? std::string_view()
                                                                             : Tokens::CardBorder;
                stateful.scale               = scale;
                stateful.normal.color        = e.color;
                stateful.normal.background   = e.background;
                stateful.normal.opacity      = e.opacity;
                stateful.normal.cornerRadius = e.cornerRadius;
                stateful.hover               = e.hover;
                stateful.pressed             = e.pressed;
                m_pendingStateful.push_back(std::move(stateful));
            }
        }
        return preview;
    }

    SolidColorBrush OverlayWindow::ElementBrush(const std::string& spec, std::string_view fallback)
    {
        if (spec.empty())
            return Brush(fallback);
        if (spec.front() == '#')
        {
            if (const auto color = Customization::ParseHexColor(spec))
                return Brush(*color);
        }
        return Brush(std::string_view(spec));
    }

    void OverlayWindow::StyleCard(CardElements& elements)
    {
        const auto& theme               = *m_theme;
        const bool hoverTint            = m_effects.HoverTints();
        std::string_view token          = elements.selected               ? Tokens::CardSelected
                                          : elements.pressed              ? Tokens::CardPressed
                                          : elements.hovered && hoverTint ? Tokens::CardHover
                                                                          : Tokens::CardBackground;
        Customization::Color background = theme.Get(token);
        if (elements.accent && !elements.selected)
        {
            // Per-app accent: a light wash of the app's icon colour.
            Customization::Color wash = *elements.accent;
            wash.a                    = 0x30;
            background                = Customization::Over(wash, background);
        }
        if (m_carousel)
        {
            // The selection is a place here: a card takes on its look as it comes to the front. The
            // outline is always as thick, so that nothing inside moves. Cards overlap: nothing may
            // show through the one in front.
            const auto between = [&](Customization::Color from, Customization::Color to)
            {
                const auto part = [&](std::uint8_t x, std::uint8_t y)
                { return static_cast<std::uint8_t>(std::lround(x + (y - x) * elements.front)); };
                return Customization::Color{part(from.r, to.r), part(from.g, to.g), part(from.b, to.b),
                                            part(from.a, to.a)};
            };
            auto behind = theme.backdropTint;
            behind.a    = 255;
            behind      = Customization::Composite(theme.Get(Tokens::OverlayBackground), behind);
            elements.card.Background(Brush(between(Customization::Composite(background, behind),
                                                   Customization::Composite(theme.Get(Tokens::CardSelected), behind))));
            auto edge = theme.Get(elements.marked ? Tokens::SelectedOutline : Tokens::CardBorder);
            if (elements.marked)
                edge.a = static_cast<std::uint8_t>(edge.a * 0.6); // the selection stays the strongest
            const double thickness = std::max(2.0, theme.shape.borderThickness);
            elements.card.BorderThickness(Thickness{thickness, thickness, thickness, thickness});
            elements.card.BorderBrush(Brush(between(edge, theme.Get(Tokens::SelectedOutline))));
        }
        else
        {
            elements.card.Background(Brush(background));
            // With the "slide" effect one outline moves between cards instead.
            const bool outlined = elements.selected && m_effects.CardDrawsOutline();
            // Windows selected together keep an outline, also in layouts without badges.
            const double thickness =
                outlined || elements.marked ? std::max(2.0, theme.shape.borderThickness) : theme.shape.borderThickness;
            elements.card.BorderThickness(Thickness{thickness, thickness, thickness, thickness});
            elements.card.BorderBrush(
                Brush(outlined || elements.marked ? Tokens::SelectedOutline : Tokens::CardBorder));
            if (elements.marked && !elements.selected)
            {
                auto faint = theme.Get(Tokens::SelectedOutline); // the selection stays the strongest
                faint.a    = static_cast<std::uint8_t>(faint.a * 0.6);
                elements.card.BorderBrush(Brush(faint));
            }
        }
        if (!m_carousel) // its cards have a transform of their own, and the selected one is already larger
            m_effects.Transform(elements.card, elements.shadow, elements.selected, elements.hovered);

        // Layout v2 pointer states (pressed implies hovered).
        for (auto& s : elements.stateful)
        {
            const auto& style = elements.pressed && s.pressed                       ? *s.pressed
                                : (elements.hovered || elements.pressed) && s.hover ? *s.hover
                                                                                    : s.normal;
            s.element.Opacity(style.opacity.value_or(1.0));
            if (s.fallback.empty())
                continue; // icons: opacity only
            if (s.text)
            {
                if (auto text = s.element.try_as<TextBlock>())
                    text.Foreground(ElementBrush(style.color, s.fallback));
            }
            else if (auto border = s.element.try_as<Border>())
            {
                border.Background(ElementBrush(style.background, s.fallback));
                if (style.cornerRadius)
                    border.CornerRadius(Radius(*style.cornerRadius * s.scale));
            }
        }
    }

    void OverlayWindow::UpdateSelection(const Engine::OverlayView& view)
    {
        if (view.selected == m_selected)
        {
            return;
        }
        std::optional<Customization::Rect> from;
        if (m_selected >= 0 && m_selected < static_cast<int>(m_cards.size()))
            from = m_cards[static_cast<std::size_t>(m_selected)].slot->rect;
        for (const int index : {m_selected, view.selected})
        {
            if (index >= 0 && index < static_cast<int>(m_cards.size()))
            {
                m_cards[index].selected = index == view.selected;
                StyleCard(m_cards[index]);
            }
        }
        m_selected = view.selected;
        SelectEffects(view, from);
        if (m_revealed)
            Announce(view);
    }

    void OverlayWindow::SelectEffects(const Engine::OverlayView& view, const std::optional<Customization::Rect>& from)
    {
        std::optional<Customization::Rect> rect;
        double scale = 1.0;
        if (view.selected >= 0 && view.selected < static_cast<int>(m_cards.size()))
        {
            rect = m_cards[static_cast<std::size_t>(view.selected)].slot->rect;
            if (static_cast<std::size_t>(view.selected) < view.cards.size())
                scale = view.cards[static_cast<std::size_t>(view.selected)].content.scale;
        }
        m_effects.Select(rect, from, scale);
    }

    // ---- Carousel layouts -----------------------------------------------------------------------

    bool OverlayWindow::MovesCards() const
    {
        return m_revealed && !m_reducedMotion && m_theme->motion.animateSelection && m_theme->motion.durationMs > 0;
    }

    // Everything that changes in a carousel goes through here: the selection (the cards glide on),
    // what a card shows (the new one fades in over it) and the list itself (cards move to their new
    // places, others fade in or out).
    void OverlayWindow::UpdateCarousel(const Engine::OverlayView& view)
    {
        using Pose           = Customization::CarouselPath::Pose;
        const bool moves     = MovesCards();
        const auto count     = view.cards.size();
        const auto pieces    = static_cast<std::size_t>(count == 0 ? 0 : view.path.Pieces());
        const int selected   = std::max(0, view.selected);
        const bool selection = view.selected != m_selected;
        const auto cardOf    = [&](std::size_t piece) -> const Engine::CardView& { return view.cards[piece % count]; };
        const auto whoOf     = [](const Engine::CardView& card)
        {
            return std::to_wstring(reinterpret_cast<std::uintptr_t>(card.window)) + L'|' +
                   (card.lastFrame ? std::wstring() : card.title);
        };
        bool same = m_carousel && m_carouselTheme == m_theme.get() && m_cards.size() == pieces && pieces > 0;
        for (std::size_t i = 0; same && i < pieces; ++i)
            same = m_cards[i].who == whoOf(cardOf(i));

        const auto place = [&](CardElements& elements, std::size_t piece)
        {
            const auto& card     = cardOf(piece);
            elements.slot->index = card.index;
            elements.slot->rect  = card.rect;
            elements.slot->piece = static_cast<int>(piece);
            elements.selected    = card.selected;
            elements.pose        = card.pose;
            elements.card.ManipulationMode(Input::ManipulationModes::None);
            // Screen readers hear of each window once.
            Automation::AutomationProperties::SetAccessibilityView(
                elements.card, piece < count ? Automation::Peers::AccessibilityView::Content
                                             : Automation::Peers::AccessibilityView::Raw);
        };
        auto children = Cards().Children();
        if (same)
        {
            const int from = m_path.Step(m_selected, selected);
            m_path         = view.path;
            for (std::size_t i = 0; i < pieces; ++i)
            {
                auto& elements = m_cards[i];
                if (std::wstring key = CardKey(cardOf(i), view); key != elements.key)
                {
                    auto fresh = MakeCard(cardOf(i), view, std::move(key));
                    fresh.from = elements.from;
                    if (std::uint32_t at = 0; children.IndexOf(elements.mount, at))
                        children.SetAt(at, fresh.mount);
                    FadeOver(fresh, elements);
                    elements = std::move(fresh);
                }
                place(elements, i);
            }
            if (selection && moves)
                m_glide.MoveTo(m_glide.Target() + from);
            else if (!moves)
                m_glide.Jump(selected);
        }
        else
        {
            // Another list. Cards of windows that were there go on from where they are.
            std::vector<CardElements> old = std::move(m_cards);
            const bool seen               = m_carousel && moves;
            if (!m_carousel)
                old.clear();
            m_carousel      = true;
            m_carouselTheme = m_theme.get();
            m_path          = view.path;
            m_glide.Jump(selected);
            children.Clear();
            m_effects.Begin(Cards(), count);
            const auto visible = [](const CardElements& card) { return card.drawn && card.drawn->opacity > 0; };
            // Those that show choose first, each the nearest one.
            std::vector<std::size_t> order(pieces);
            for (std::size_t i = 0; i < pieces; ++i)
                order[i] = i;
            const auto target = [&](std::size_t i) { return m_path.At(static_cast<double>(i) - selected); };
            std::stable_partition(order.begin(), order.end(), [&](std::size_t i) { return target(i).opacity > 0; });
            std::vector<CardElements> now(pieces);
            std::vector<bool> taken(old.size());
            for (const std::size_t i : order)
            {
                const auto& card  = cardOf(i);
                const Pose goal   = target(i);
                std::wstring key  = CardKey(card, view);
                const auto wanted = whoOf(card);
                std::size_t best  = old.size();
                double bestCost   = 0;
                for (std::size_t k = 0; k < old.size(); ++k)
                {
                    if (taken[k] || old[k].who != wanted)
                        continue;
                    const double cost = (seen && !visible(old[k]) ? 1e6 : 0) + (old[k].key == key ? 0 : 1e5) +
                                        (old[k].drawn ? std::abs(old[k].drawn->rect.x - goal.rect.x) : 0);
                    if (best == old.size() || cost < bestCost)
                        best = k, bestCost = cost;
                }
                auto& elements = now[i];
                Pose from      = goal;
                from.opacity   = 0;
                if (best < old.size())
                {
                    taken[best] = true;
                    if (visible(old[best]))
                        from = *old[best].drawn;
                    if (old[best].key == key)
                        elements = std::move(old[best]);
                }
                if (!elements.card)
                {
                    elements = MakeCard(card, view, std::move(key));
                    if (seen && best < old.size())
                        FadeOver(elements, old[best]);
                }
                elements.hovered = elements.pressed = false;
                elements.from                       = seen ? std::optional<Pose>(from) : std::nullopt;
                place(elements, i);
            }
            for (std::size_t k = 0; seen && k < old.size(); ++k)
            {
                if (taken[k] || !visible(old[k]))
                    continue;
                old[k].from = old[k].drawn;
                old[k].card.IsHitTestVisible(false);
                m_leaving.push_back(std::move(old[k]));
            }
            if (!seen)
                m_leaving.clear();
            for (auto& card : m_leaving)
            {
                if (card.drawn)
                    card.from = card.drawn; // also one that was already on its way out
                children.Append(card.mount);
            }
            m_blend = seen ? 0 : 1;
            m_cards = std::move(now);
            for (const auto& elements : m_cards)
                children.Append(elements.mount);
            PlaceContent(view);
            std::erase_if(m_icons, [](const auto& entry) { return entry.second.icon.expired(); });
        }
        m_selected = view.selected;
        if (selection && m_revealed)
            Announce(view);
        if (m_glide.Moving() || m_blend < 1)
            StartCarousel();
        DrawCarousel();
        for (auto& elements : m_cards)
            StyleCard(elements);
    }

    void OverlayWindow::FadeOver(CardElements& fresh, CardElements& old)
    {
        if (!MovesCards() || !old.card || !old.turn || !old.drawn || old.drawn->opacity <= 0 ||
            old.card.Width() != fresh.card.Width() || old.card.Height() != fresh.card.Height())
            return;
        auto under = old.card;
        old.turn.Children().Clear();
        under.IsHitTestVisible(false);
        Automation::AutomationProperties::SetAccessibilityView(under, Automation::Peers::AccessibilityView::Raw);
        fresh.turn.Children().InsertAt(fresh.shadow ? 1 : 0, under);
        Animation::DoubleAnimation fade;
        fade.From(0.0);
        fade.To(1.0);
        fade.Duration(DurationHelper::FromTimeSpan(std::chrono::milliseconds(m_theme->motion.durationMs)));
        fade.FillBehavior(Animation::FillBehavior::Stop);
        Animation::Storyboard story;
        Animation::Storyboard::SetTarget(fade, fresh.card);
        Animation::Storyboard::SetTargetProperty(fade, L"Opacity");
        story.Children().Append(fade);
        story.Completed(
            [turn = fresh.turn, under](auto&&, auto&&)
            {
                if (std::uint32_t at = 0; turn.Children().IndexOf(under, at))
                    turn.Children().RemoveAt(at);
            });
        story.Begin();
    }

    // Every card where the glide has it now.
    void OverlayWindow::DrawCarousel()
    {
        using Pose         = Customization::CarouselPath::Pose;
        const double t     = m_blend * m_blend * (3 - 2 * m_blend);
        const auto between = [t](double a, double b) { return a + (b - a) * t; };
        for (std::size_t i = 0; i < m_cards.size(); ++i)
        {
            const double offset = static_cast<double>(i) - m_glide.Position();
            Pose pose           = m_path.At(offset);
            auto& elements      = m_cards[i];
            if (elements.from && m_blend < 1)
            {
                const Pose& from = *elements.from;
                if (pose.opacity <= 0)
                    pose.rect = from.rect, pose.tilt = from.tilt; // it only fades out
                pose.rect    = {between(from.rect.x, pose.rect.x), between(from.rect.y, pose.rect.y),
                                between(from.rect.width, pose.rect.width), between(from.rect.height, pose.rect.height)};
                pose.tilt    = between(from.tilt, pose.tilt);
                pose.opacity = between(from.opacity, pose.opacity);
            }
            DrawPose(elements, pose, m_path.InFront(offset));
        }
        for (auto& card : m_leaving)
        {
            if (!card.from)
                continue;
            Pose pose = *card.from;
            pose.opacity *= 1 - t;
            card.mount.Opacity(pose.opacity);
            card.drawn = pose;
        }
        if (!m_cards.empty())
        {
            const double away = std::abs(m_glide.Position() - std::round(m_glide.Position()));
            m_effects.Front(m_path.spots.front(), 1 - 2 * away, Customization::CarouselPath::kFrontZ - 1);
        }
        else
        {
            m_effects.Select(std::nullopt, std::nullopt, 1.0);
        }
    }

    void OverlayWindow::DrawPose(CardElements& elements, const Customization::CarouselPath::Pose& pose, double front)
    {
        if (std::abs(elements.front - front) > 0.004 || (elements.front != front && (front == 0 || front == 1)))
        {
            elements.front = front;
            StyleCard(elements);
        }
        if (elements.drawn == pose)
            return;
        const bool hidden = pose.opacity <= 0;
        auto before       = std::exchange(elements.drawn, pose);
        if (before && before->opacity <= 0 && !hidden)
            before.reset(); // where it went while nobody saw it was never drawn
        if (!before || (before->opacity <= 0) != hidden)
            elements.mount.Visibility(hidden ? Visibility::Collapsed : Visibility::Visible);
        if (hidden)
            return;
        const double width = m_path.spots.front().width, height = m_path.spots.front().height;
        elements.place.ScaleX(width > 0 ? pose.rect.width / width : 1.0);
        elements.place.ScaleY(height > 0 ? pose.rect.height / height : 1.0);
        elements.place.TranslateX(pose.rect.x);
        elements.place.TranslateY(pose.rect.y);
        if (!before || before->opacity != pose.opacity)
            elements.mount.Opacity(pose.opacity);
        if (!before || before->z != pose.z)
            Canvas::SetZIndex(elements.mount, pose.z);
        if (pose.tilt == 0)
        {
            if (elements.turned)
                elements.turn.Projection(nullptr); // text is drawn sharp again
            elements.turned = nullptr;
            return;
        }
        if (!elements.turned)
        {
            elements.turned = Media::PlaneProjection();
            elements.turn.Projection(elements.turned);
        }
        elements.turned.RotationY(pose.tilt);
    }

    // The frame callback runs only while cards move.
    void OverlayWindow::StartCarousel()
    {
        if (m_carouselMoving)
            return; // a new target only bends the movement
        m_carouselMoving = true;
        m_carouselLast   = std::chrono::steady_clock::now();
        if (m_motionHeld)
            return; // AdvanceMotion takes the steps
        m_carouselToken = Media::CompositionTarget::Rendering(
            [weak = get_weak()](auto&&, auto&&)
            {
                if (auto self = weak.get())
                    self->StepCarousel();
            });
    }

    bool OverlayWindow::AdvanceMotion(double elapsedMs)
    {
        if (m_carouselMoving)
            AdvanceCarousel(elapsedMs);
        return m_carouselMoving;
    }

    void OverlayWindow::StepCarousel()
    {
        if (!m_carouselMoving)
            return;
        const auto now = std::chrono::steady_clock::now();
        // After a hitch the cards carry on rather than leap.
        const double elapsed =
            std::min(40.0, std::chrono::duration<double, std::milli>(now - std::exchange(m_carouselLast, now)).count());
        AdvanceCarousel(elapsed);
    }

    void OverlayWindow::AdvanceCarousel(double elapsed)
    {
        const double settle = Customization::Glide::SettleMs(m_theme->motion.durationMs);
        const bool gliding  = m_glide.Step(elapsed, settle);
        if (m_blend < 1)
            m_blend = std::min(1.0, m_blend + elapsed / settle);
        if (gliding || m_blend < 1)
        {
            DrawCarousel();
            return;
        }
        StopCarousel();
        StartFade(true); // the front card is live again
        UpdateThumbnails();
    }

    void OverlayWindow::StopCarousel()
    {
        if (m_carouselMoving && !m_motionHeld)
            Media::CompositionTarget::Rendering(m_carouselToken);
        m_carouselMoving = false;
        if (!m_carousel)
            return;
        for (const auto& card : m_leaving)
        {
            if (std::uint32_t at = 0; Cards().Children().IndexOf(card.mount, at))
                Cards().Children().RemoveAt(at);
        }
        m_leaving.clear();
        m_blend = 1;
        for (auto& card : m_cards)
            card.from.reset();
        if (m_cards.empty())
            return;
        // The same place, without the rounds made on the way.
        const double rounds = m_path.ring ? std::floor(m_glide.Target() / m_path.Pieces()) : 0;
        m_glide.Jump(m_glide.Target() - rounds * m_path.Pieces());
        DrawCarousel();
    }

    // A carousel draws its cards from the windows' pictures, large: they should be sharp, and the
    // window you're in changed since its last one. Asked for once per opening; the cards that got
    // a new one are drawn again when it arrives (PictureArrived).
    void OverlayWindow::WantPictures(const Engine::OverlayView& view)
    {
        if (!m_snapshots || std::exchange(m_picturesWanted, true))
            return;
        constexpr int kUsual = 480, kMost = 1200;
        double area = 0;
        for (const auto& card : view.cards)
        {
            if (view.carousel && card.content.preview)
                area = std::max({area, card.content.preview->width, card.content.preview->height});
        }
        const int edge = std::clamp(static_cast<int>(std::ceil(area * m_drawingDpi)), kUsual, kMost);
        m_snapshots->SetMaxEdge(edge);
        if (!view.carousel)
            return;
        m_awaitingPictures = true;
        const HWND front   = GetForegroundWindow();
        // The newest request goes first: the nearest last. Those too far to show yet need one too,
        // or they'd come round as an icon that turns into a picture.
        std::vector<const Engine::CardView*> cards;
        for (const auto& card : view.cards)
        {
            if (card.liveInFront && card.lastFrame)
                cards.push_back(&card);
        }
        std::stable_sort(cards.begin(), cards.end(), [](const auto* a, const auto* b)
                         { return std::abs(a->pose.offset) < std::abs(b->pose.offset); });
        constexpr std::size_t kKept = 24; // WindowSnapshots::Options::capacity
        cards.resize(std::min(cards.size(), kKept));
        for (auto it = cards.rbegin(); it != cards.rend(); ++it)
        {
            const auto* card   = *it;
            const auto picture = m_snapshots->Get(card->window);
            const int sharp    = picture ? std::min(edge, std::max(picture->sourceWidth, picture->sourceHeight)) : edge;
            const bool blurred = picture && std::max(picture->width, picture->height) < sharp * 9 / 10;
            if (card->window == front || !picture || (blurred && !card->pose.hidden))
                m_snapshots->Request(card->window);
        }
    }

    void OverlayWindow::ShowBackground(const Engine::StateSnapshot& snapshot, const Engine::OverlayView& view)
    {
        if (!m_backgroundLayer)
            return;
        const bool animate =
            !m_stillBackground && ::AltTabPlus::Customization::BackgroundMayAnimate(
                                      m_reducedMotion, Engine::BatterySaverOn(), Engine::RemoteSession());
        m_backgroundLayer->Show(snapshot.theme, snapshot.layout ? std::string_view(snapshot.layout->name) : "",
                                Customization::Rect{0, 0, view.overlay.width, view.overlay.height}, view.dpiScale,
                                animate);
    }

    void OverlayWindow::Announce(const Engine::OverlayView& view)
    {
        if (view.selected < 0 || view.selected >= static_cast<int>(view.cards.size()))
            return;
        const auto& card = view.cards[static_cast<std::size_t>(view.selected)];
        // A v2 layout says what a card is called (its template's accessibleName).
        std::wstring text =
            card.accessibleName.empty()
                ? ::AltTabPlus::Common::Localization::Format(
                      ::AltTabPlus::Common::Tr("overlay.selected", L"{0}, {1}, {2} of {3}"),
                      {card.title, card.appName, std::to_wstring(view.selected + 1),
                       std::to_wstring(view.cards.size())})
                : ::AltTabPlus::Common::Localization::Format(
                      ::AltTabPlus::Common::Tr("overlay.selectedNamed", L"{0}, {1} of {2}"),
                      {card.accessibleName, std::to_wstring(view.selected + 1), std::to_wstring(view.cards.size())});
        if (card.marked)
            text += L", " + ::AltTabPlus::Common::Tr("overlay.marked", L"picked");
        auto peer = Automation::Peers::FrameworkElementAutomationPeer::FromElement(Root());
        if (!peer)
            peer = Automation::Peers::FrameworkElementAutomationPeer::CreatePeerForElement(Root());
        if (peer)
            peer.RaiseNotificationEvent(Automation::Peers::AutomationNotificationKind::ActionCompleted,
                                        Automation::Peers::AutomationNotificationProcessing::ImportantMostRecent, text,
                                        L"AltTabPlus.selection");
    }

    void OverlayWindow::AttachChrome()
    {
        // Text input mode: the box's text goes to the engine, and the switcher's shortcuts still work.
        SearchBox().TextChanged(
            [this](auto&&, auto&&)
            {
                if (!m_settingText && m_engine)
                    m_engine->PostSearchText(std::wstring(SearchBox().Text()));
            });
        SearchBox().PreviewKeyDown([this](auto&&, Input::KeyRoutedEventArgs const& args) { OnSearchKeyDown(args); });
        // Right-aligned chips and a bottom-aligned banner: placed again once their size is known.
        ChipRow().SizeChanged([this](auto&&, auto&&)
                              { Canvas::SetLeft(ChipRow(), m_chipsRight - ChipRow().ActualWidth()); });
        Banner().SizeChanged([this](auto&&, auto&&)
                             { Canvas::SetTop(Banner(), m_bannerBottom - Banner().ActualHeight()); });
    }

    void OverlayWindow::StyleChrome()
    {
        if (!m_theme)
            return;
        const auto& theme = *m_theme;

        SearchBar().Background(Brush(Tokens::SearchBackground));
        SearchBar().CornerRadius(Radius(theme.shape.searchRadius));
        SearchBar().BorderBrush(Brush(Tokens::FocusOutline));
        StyleText(SearchLabel(), theme.typography.search, Tokens::SearchText, 1.0);
        SearchLabel().Margin(Thickness{12, 0, 12, 0});
        // The text box's own template colours are replaced with the theme's tokens so it matches
        // the bar in every state.
        auto box       = SearchBox();
        auto resources = box.Resources();
        for (const wchar_t* key :
             {L"TextControlBackground", L"TextControlBackgroundPointerOver", L"TextControlBackgroundFocused"})
            resources.Insert(box_value(key), Brush(Tokens::SearchBackground));
        for (const wchar_t* key :
             {L"TextControlForeground", L"TextControlForegroundPointerOver", L"TextControlForegroundFocused"})
            resources.Insert(box_value(key), Brush(Tokens::SearchText));
        for (const wchar_t* key : {L"TextControlPlaceholderForeground", L"TextControlPlaceholderForegroundPointerOver",
                                   L"TextControlPlaceholderForegroundFocused"})
            resources.Insert(box_value(key), Brush(Tokens::SearchPlaceholder));
        for (const wchar_t* key :
             {L"TextControlBorderBrush", L"TextControlBorderBrushPointerOver", L"TextControlBorderBrushFocused"})
            resources.Insert(box_value(key), Brush(Customization::Color{0, 0, 0, 0}));
        if (m_font)
            box.FontFamily(m_font);
        box.FontSize(theme.typography.search.size);
        box.Padding(Thickness{12, 6, 12, 6});

        ChipRow().Spacing(6);
        StyleText(NoResults(), theme.typography.title, Tokens::TextSecondary, 1.0);

        Banner().Background(Brush(Tokens::BadgeBackground));
        Banner().CornerRadius(Radius(theme.shape.cardRadius));
        Banner().Padding(Thickness{12, 8, 12, 8});
        StyleText(BannerText(), theme.typography.title, Tokens::BadgeText, 1.0);

        // It lies over the cards, and themes make card backgrounds see-through: solid here.
        auto behindSheet = theme.backdropTint;
        behindSheet.a    = 255;
        CheatSheet().Background(Brush(
            Customization::Composite(theme.Get(Tokens::CardBackground),
                                     Customization::Composite(theme.Get(Tokens::OverlayBackground), behindSheet))));
        CheatSheet().BorderBrush(Brush(Tokens::CardBorder));
        CheatSheet().BorderThickness(Thickness{1, 1, 1, 1});
        CheatSheet().CornerRadius(Radius(theme.shape.cardRadius));
        CheatSheet().Padding(Thickness{16, 12, 16, 12});
        CheatSheetLines().ColumnSpacing(24);
        CheatSheetLines().RowSpacing(2);
    }

    void OverlayWindow::UpdateChrome(const Engine::OverlayView& view)
    {
        const auto& theme = *m_theme;
        Overlays().Children().Clear();
        UpdateSearchBar(view);

        // Layout v2 panel template: its own text and shapes, placed by the engine.
        for (const auto& e : view.panelElements)
        {
            FrameworkElement element{nullptr};
            if (e.type == Customization::ElementType::Text)
            {
                const auto& style               = e.role == "appName"  ? theme.typography.appName
                                                  : e.role == "search" ? theme.typography.search
                                                  : e.role == "hint"   ? theme.typography.hint
                                                                       : theme.typography.title;
                const std::string_view fallback = e.role == "title" ? Tokens::TextPrimary : Tokens::TextSecondary;
                auto text                       = Text(e.text, style, fallback, 1.0);
                if (!e.color.empty())
                    text.Foreground(ElementBrush(e.color, fallback));
                if (e.lines > 1)
                {
                    text.TextWrapping(TextWrapping::WrapWholeWords);
                    text.MaxLines(e.lines);
                }
                element = text;
            }
            else if (e.type == Customization::ElementType::Image)
            {
                Image image;
                image.Source(PictureSource(e.image, e.rect.width));
                image.Stretch(Stretch::Uniform);
                element = image;
            }
            else
            {
                Border shape;
                shape.Background(ElementBrush(e.background, Tokens::CardBorder));
                shape.CornerRadius(Radius(e.cornerRadius.value_or(0)));
                element = shape;
            }
            PlaceAt(element, e.rect);
            element.Opacity(e.opacity);
            if (!e.tooltip.empty())
                ToolTipService::SetToolTip(element, box_value(e.tooltip));
            Overlays().Children().Append(element);
        }

        // How the list is filtered: typed filters, "This monitor only" and
        // the sort order. Clicking a chip takes it away.
        auto chips = ChipRow();
        chips.Children().Clear();
        chips.Visibility(view.chips.empty() ? Visibility::Collapsed : Visibility::Visible);
        for (const auto& chipView : view.chips)
        {
            Border chip;
            chip.Background(Brush(Tokens::BadgeBackground));
            chip.CornerRadius(Radius(10));
            chip.Padding(Thickness{10, 2, 10, 2});
            StackPanel content;
            content.Orientation(Orientation::Horizontal);
            content.Spacing(6);
            content.Children().Append(Text(chipView.label, theme.typography.hint, Tokens::BadgeText, 1.0));
            FontIcon remove;
            remove.Glyph(L"");
            remove.FontSize(theme.typography.hint.size * 0.8);
            remove.Foreground(Brush(Tokens::BadgeText));
            content.Children().Append(remove);
            chip.Child(content);
            const std::wstring name = ::AltTabPlus::Common::Localization::Format(
                Tr("overlay.removeFilter", L"Remove filter: {0}"), {chipView.label});
            Automation::AutomationProperties::SetName(chip, name);
            ToolTipService::SetToolTip(chip, box_value(name));
            chip.Tapped(
                [this, command = chipView.command, without = chipView.searchWithout](auto&&, auto&& args)
                {
                    args.Handled(true);
                    if (!m_engine)
                        return;
                    if (!command.empty())
                        m_engine->PostCommand(command);
                    else
                        m_engine->PostSearchText(without);
                });
            chips.Children().Append(chip);
        }
        if (!view.chips.empty())
        {
            // Right-aligned in its place: the panel template's status slot, or the top-right corner.
            const Customization::Rect place =
                view.status.value_or(Customization::Rect{0, 6, view.overlay.width - 8, 0});
            m_chipsRight = place.Right();
            Canvas::SetTop(chips, place.y);
            const double width =
                chips.ActualWidth() > 0 ? chips.ActualWidth() : 132.0 * static_cast<double>(view.chips.size());
            Canvas::SetLeft(chips, m_chipsRight - width);
        }

        if (view.featured)
        {
            Border featured;
            featured.Background(Brush(Tokens::CardPressed));
            featured.CornerRadius(Radius(theme.shape.thumbnailRadius));
            PlaceAt(featured, *view.featured);
            Overlays().Children().Append(featured);
            // The selection's saved picture or icon underneath; the live thumbnail covers it when
            // there is one.
            if (view.selected >= 0 && view.selected < static_cast<int>(view.cards.size()) &&
                !AddLastFrame(Overlays().Children(), view.featuredWindow, view.featuredLastFrame, *view.featured,
                              theme.shape.thumbnailRadius))
            {
                const double size = std::min({96.0, view.featured->width / 3, view.featured->height / 3});
                const Customization::Rect iconArea{view.featured->CenterX() - size / 2,
                                                   view.featured->CenterY() - size / 2, size, size};
                if (auto source = IconSource(view.cards[view.selected].icon, iconArea.height))
                {
                    Image image;
                    image.Source(source);
                    image.Stretch(Stretch::Uniform);
                    PlaceAt(image, iconArea);
                    Overlays().Children().Append(image);
                }
            }
        }

        NoResults().Visibility(view.noResults ? Visibility::Visible : Visibility::Collapsed);
        if (view.noResults)
        {
            NoResults().Text(::AltTabPlus::Common::Localization::Format(
                Tr("overlay.noResults", L"No windows match \u201C{0}\u201D"), {view.searchText}));
            PlaceAt(NoResults(), view.noResultsRect.value_or(Customization::Rect{
                                     view.content.x, view.content.y + std::max(0.0, view.content.height / 2 - 12),
                                     view.content.width, 28}));
        }

        const double margin = 16;
        Banner().Visibility(view.banner.empty() ? Visibility::Collapsed : Visibility::Visible);
        if (!view.banner.empty())
        {
            BannerText().Text(view.banner);
            Canvas::SetLeft(Banner(), margin);
            Banner().Width(std::max(0.0, view.overlay.width - 2 * margin));
            m_bannerBottom = view.overlay.height - margin;
            Canvas::SetTop(Banner(), m_bannerBottom - (Banner().ActualHeight() > 0 ? Banner().ActualHeight() : 48));
        }

        CheatSheet().Visibility(view.cheatSheet.empty() ? Visibility::Collapsed : Visibility::Visible);
        auto lines = CheatSheetLines();
        lines.Children().Clear();
        lines.RowDefinitions().Clear();
        if (!view.cheatSheet.empty())
        {
            PlaceAt(CheatSheet(), {margin, margin, std::max(0.0, view.overlay.width - 2 * margin),
                                   std::max(0.0, view.overlay.height - 2 * margin)});
            int row = 0;
            for (const auto& line : view.cheatSheet)
            {
                lines.RowDefinitions().Append(RowDefinition());
                auto keys = Text(line.keys, theme.typography.hint, Tokens::TextPrimary, 1.2);
                auto name = Text(line.command, theme.typography.appName, Tokens::TextSecondary, 1.0);
                Grid::SetRow(keys, row);
                Grid::SetRow(name, row);
                Grid::SetColumn(name, 1);
                lines.Children().Append(keys);
                lines.Children().Append(name);
                ++row;
            }
        }
    }

    void OverlayWindow::UpdateSearchBar(const Engine::OverlayView& view)
    {
        auto bar = SearchBar();
        bar.Visibility(view.searchBar ? Visibility::Visible : Visibility::Collapsed);
        if (!view.searchBar)
        {
            return;
        }
        PlaceAt(bar, *view.searchBar);
        auto box   = SearchBox();
        auto label = SearchLabel();
        box.PlaceholderText(view.searchPlaceholder);

        // The keyboard focus ring (focusOutline) while the text box has the focus.
        const double ring = view.textInput ? m_theme->shape.focusThickness : 0.0;
        bar.BorderThickness(Thickness{ring, ring, ring, ring});
        if (view.textInput)
        {
            label.Visibility(Visibility::Collapsed);
            box.Visibility(Visibility::Visible);
            // Only push the engine's text into the box when it really differs (e.g. Escape
            // cleared it), so typing and IME composition aren't disturbed.
            if (std::wstring_view(box.Text()) != view.searchText)
            {
                m_settingText = true;
                box.Text(view.searchText);
                box.SelectionStart(static_cast<int32_t>(view.searchText.size()));
                m_settingText = false;
            }
        }
        else
        {
            box.Visibility(Visibility::Collapsed);
            label.Visibility(Visibility::Visible);
            const bool empty = view.searchText.empty();
            label.Text(empty ? view.searchPlaceholder : view.searchText);
            label.Foreground(Brush(empty ? Tokens::SearchPlaceholder : Tokens::SearchText));
        }
    }

    void OverlayWindow::EnterTextMode(const Engine::OverlayView& view)
    {
        m_textMode = true;
        // The overlay may now be activated, so the text box (and the IME) get the keyboard.
        SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE) & ~WS_EX_NOACTIVATE);
        SetForegroundWindow(m_hwnd); // the engine also activates it, with its fallbacks
        UpdateSearchBar(view);
        m_dispatcher.TryEnqueue(Microsoft::UI::Dispatching::DispatcherQueuePriority::Low,
                                [weak = get_weak()]
                                {
                                    if (auto self = weak.get(); self && self->m_textMode)
                                        self->SearchBox().Focus(FocusState::Keyboard);
                                });
    }

    void OverlayWindow::LeaveTextMode()
    {
        if (!m_textMode)
        {
            return;
        }
        m_textMode = false;
        SetWindowLongPtrW(m_hwnd, GWL_EXSTYLE, GetWindowLongPtrW(m_hwnd, GWL_EXSTYLE) | WS_EX_NOACTIVATE);
    }

    // In text input mode the hook lets keys through, so the switcher's shortcuts arrive here.
    // Keys that edit text stay with the text box; the rest go through the active keymap.
    void OverlayWindow::OnSearchKeyDown(Input::KeyRoutedEventArgs const& args)
    {
        using Windows::System::VirtualKey;
        const auto key = args.Key();
        if (!m_engine || key == static_cast<VirtualKey>(VK_PROCESSKEY))
        {
            return; // the IME is composing
        }
        const auto down = [](int vk) { return (GetKeyState(vk) & 0x8000) != 0; };
        ::AltTabPlus::Input::ModifierState modifiers;
        modifiers.leftCtrl   = down(VK_LCONTROL);
        modifiers.rightCtrl  = down(VK_RCONTROL);
        modifiers.leftAlt    = down(VK_LMENU);
        modifiers.rightAlt   = down(VK_RMENU);
        modifiers.leftShift  = down(VK_LSHIFT);
        modifiers.rightShift = down(VK_RSHIFT);
        const bool ctrl      = modifiers.leftCtrl || modifiers.rightCtrl;
        const int vk         = static_cast<int>(key);

        const bool editing = vk == VK_BACK || vk == VK_DELETE || vk == VK_LEFT || vk == VK_RIGHT || vk == VK_HOME ||
                             vk == VK_END ||
                             (ctrl && (vk == 'A' || vk == 'C' || vk == 'V' || vk == 'X' || vk == 'Z' || vk == 'Y'));
        const bool special = vk == VK_TAB || vk == VK_RETURN || vk == VK_ESCAPE || vk == VK_UP || vk == VK_DOWN ||
                             vk == VK_PRIOR || vk == VK_NEXT || (vk >= VK_F1 && vk <= VK_F24);
        if (editing || (!ctrl && !special))
        {
            return; // the text box handles it (characters, caret, clipboard)
        }
        const auto snapshot = m_engine->Latest();
        if (!snapshot->keymap)
        {
            return;
        }
        const auto command = snapshot->keymap->LookupWhileOpen(static_cast<std::uint8_t>(vk), modifiers, {});
        if (command != ::AltTabPlus::Input::kNoCommand)
        {
            args.Handled(true);
            m_engine->PostCommand(m_engine->Commands().Info(command).id);
        }
    }

    void OverlayWindow::ScrollIntoView(const Engine::OverlayView& view)
    {
        if (!view.scrolls || view.selected < 0 || view.selected >= static_cast<int>(view.cards.size()))
        {
            return;
        }
        const auto& rect    = view.cards[view.selected].rect;
        auto scroller       = Scroller();
        const double left   = scroller.HorizontalOffset();
        const double top    = scroller.VerticalOffset();
        const double width  = view.content.width;
        const double height = view.content.height;
        double x            = left;
        double y            = top;
        if (rect.x < left)
            x = rect.x;
        else if (rect.Right() > left + width)
            x = rect.Right() - width;
        if (rect.y < top)
            y = rect.y;
        else if (rect.Bottom() > top + height)
            y = rect.Bottom() - height;
        if (x != left || y != top)
        {
            scroller.ChangeView(box_value(x).as<Windows::Foundation::IReference<double>>(),
                                box_value(y).as<Windows::Foundation::IReference<double>>(), nullptr,
                                m_reducedMotion || !m_revealed);
        }
    }

    // ---- Mouse --------------------------------------------------------------------------------

    void OverlayWindow::SetMouseOptions(bool hoverSelect, std::chrono::milliseconds hoverDelay)
    {
        m_hoverSelect = hoverSelect;
        m_hoverDelay  = hoverDelay;
        if (m_hoverTimer)
            m_hoverTimer.Interval(hoverDelay);
        ForEachPanel([&](OverlayWindow& panel) { panel.SetMouseOptions(hoverSelect, hoverDelay); });
    }

    void OverlayWindow::AttachMouse(Border const& card, std::shared_ptr<CardSlot> slot)
    {
        // Upward flick of a finger, in DIPs: when the card starts to follow, and when it closes.
        constexpr double kFlickStart = 12;
        constexpr double kFlickClose = 70;
        card.PointerEntered(
            [this, slot](auto&&, auto&&)
            {
                // (Not in a carousel: selecting moves another card under a pointer that hasn't moved.)
                if (m_hoverSelect && m_hoverTimer && m_drag.index < 0 && !m_carousel)
                {
                    m_hoverIndex = slot->index;
                    m_hoverTimer.Stop();
                    m_hoverTimer.Start();
                }
            });
        card.PointerExited(
            [this, slot](auto&&, auto&&)
            {
                if (m_hoverIndex == slot->index && m_hoverTimer)
                {
                    m_hoverTimer.Stop();
                    m_hoverIndex = -1;
                }
            });
        card.PointerPressed(
            [this, card, slot](auto&&, Input::PointerRoutedEventArgs const& args)
            {
                m_suppressTap    = false; // a new press: whatever the last one suppressed is over
                const auto point = args.GetCurrentPoint(card);
                if (point.Properties().IsMiddleButtonPressed())
                {
                    args.Handled(true);
                    if (m_engine)
                        m_engine->PostCommand(CommandIds::CloseWindow, EntryIndex(slot->index)); // middle-click closes
                    return;
                }
                if (!m_view.canvas && !m_perMonitor && !m_view.scrolls &&
                    args.Pointer().PointerDeviceType() == Microsoft::UI::Input::PointerDeviceType::Touch)
                {
                    // Touch: flick a card up to close its window, as on tablets and phones.
                    m_flick = {slot->index, args.GetCurrentPoint(Cards()).Position().Y, 0};
                    card.CapturePointer(args.Pointer());
                    return;
                }
                if ((!m_view.canvas && !m_perMonitor) || !point.Properties().IsLeftButtonPressed())
                    return;
                // Canvas: start moving, or resizing from the bottom-right corner. Per-monitor:
                // the card may be dropped on another monitor's overlay.
                constexpr double kGrip = 16;
                const auto local       = point.Position();
                m_drag                 = {};
                m_drag.index           = slot->index;
                m_drag.toMonitor       = !m_view.canvas;
                m_drag.resize =
                    m_view.canvas && local.X > card.ActualWidth() - kGrip && local.Y > card.ActualHeight() - kGrip;
                m_drag.start = args.GetCurrentPoint(Cards()).Position();
                m_drag.from  = slot->rect;
                m_drag.to    = slot->rect;
                card.CapturePointer(args.Pointer());
            });
        card.PointerMoved(
            [this, card, slot](auto&&, Input::PointerRoutedEventArgs const& args)
            {
                if (m_flick.index >= 0 && m_flick.index == slot->index)
                {
                    m_flick.moved = std::min(0.0, args.GetCurrentPoint(Cards()).Position().Y - m_flick.start);
                    if (m_flick.moved < -kFlickStart)
                    {
                        auto rect = m_carousel ? m_view.front : slot->rect;
                        rect.y += m_flick.moved;
                        PlaceAt(card, rect);
                        if (slot->piece < static_cast<int>(m_cards.size()))
                            m_effects.Place(m_cards[static_cast<std::size_t>(slot->piece)].shadow, rect);
                        UpdateThumbnails();
                        card.Opacity(m_flick.moved < -kFlickClose ? 0.4 : 0.8); // far enough: it will close
                    }
                    return;
                }
                if (m_drag.index != slot->index)
                    return;
                const auto now  = args.GetCurrentPoint(Cards()).Position();
                const double dx = now.X - m_drag.start.X;
                const double dy = now.Y - m_drag.start.Y;
                if (!m_drag.moved && std::abs(dx) < 4 && std::abs(dy) < 4)
                    return; // a click, not a drag (yet)
                m_drag.moved = true;
                if (m_drag.toMonitor)
                {
                    card.Opacity(0.6); // lifted; it lands where the pointer is let go
                    return;
                }
                auto& to = m_drag.to;
                if (m_drag.resize)
                {
                    to.width  = std::clamp(m_drag.from.width + dx, 60.0, m_view.contentWidth - to.x);
                    to.height = std::clamp(m_drag.from.height + dy, 45.0, m_view.contentHeight - to.y);
                }
                else
                {
                    to.x = std::clamp(m_drag.from.x + dx, 0.0, std::max(0.0, m_view.contentWidth - to.width));
                    to.y = std::clamp(m_drag.from.y + dy, 0.0, std::max(0.0, m_view.contentHeight - to.height));
                }
                PlaceAt(card, to);
                if (slot->index >= 0 && slot->index < static_cast<int>(m_cards.size()))
                    m_effects.Place(m_cards[static_cast<std::size_t>(slot->index)].shadow, to);
                UpdateThumbnails();
            });
        const auto finish = [this, card, slot](auto&&, Input::PointerRoutedEventArgs const& args)
        {
            if (m_flick.index >= 0 && m_flick.index == slot->index)
            {
                const Flick flick = m_flick;
                m_flick           = {};
                card.ReleasePointerCapture(args.Pointer());
                card.Opacity(1.0);
                const auto home = m_carousel ? m_view.front : slot->rect;
                PlaceAt(card, home);
                if (slot->piece < static_cast<int>(m_cards.size()))
                    m_effects.Place(m_cards[static_cast<std::size_t>(slot->piece)].shadow, home);
                UpdateThumbnails();
                if (flick.moved < -kFlickStart)
                    m_suppressTap = true;
                if (flick.moved < -kFlickClose && m_engine)
                    m_engine->PostCommand(CommandIds::CloseWindow, EntryIndex(slot->index));
                return;
            }
            if (m_drag.index != slot->index)
                return;
            card.ReleasePointerCapture(args.Pointer());
            const Drag drag = m_drag;
            m_drag          = {};
            if (drag.toMonitor)
            {
                card.Opacity(1.0);
                if (!drag.moved || !m_engine)
                    return;
                m_suppressTap = true;
                // Dropped on another monitor: move the window there (its card follows).
                POINT cursor{};
                GetCursorPos(&cursor);
                const HMONITOR target = MonitorFromPoint(cursor, MONITOR_DEFAULTTONULL);
                if (!target || target == MonitorFromWindow(m_hwnd, MONITOR_DEFAULTTONEAREST))
                    return;
                for (const auto& monitor : ::AltTabPlus::WindowModel::EnumerateMonitors())
                {
                    if (monitor.handle == target)
                        m_engine->PostMoveToMonitor(EntryIndex(slot->index), monitor.number);
                }
                return;
            }
            if (!drag.moved || !m_engine || m_view.contentWidth <= 0 || m_view.contentHeight <= 0)
                return;
            m_suppressTap  = true;
            const auto& to = drag.to;
            m_engine->PostCanvasMove(EntryIndex(slot->index),
                                     {to.x / m_view.contentWidth, to.y / m_view.contentHeight,
                                      to.width / m_view.contentWidth, to.height / m_view.contentHeight});
        };
        card.PointerReleased(finish);
        card.PointerCaptureLost(finish);
        card.RightTapped(
            [this, card, slot](auto&&, Input::RightTappedRoutedEventArgs const& args)
            {
                args.Handled(true);
                ShowContextMenu(EntryIndex(slot->index), card, args.GetPosition(card));
            });
    }

    // Every window action for one card, with its shortcut from the active keymap.
    void OverlayWindow::ShowContextMenu(int index, UIElement const& target, Windows::Foundation::Point position)
    {
        if (!m_engine)
            return;
        const auto latest = m_engine->Latest();
        if (latest->mode == ::AltTabPlus::Engine::SwitcherMode::Palette)
            return; // palette items are actions themselves; window actions don't apply
        if (index < 0 || index >= static_cast<int>(latest->entries.size()) ||
            !latest->entries[static_cast<std::size_t>(index)].IsWindowLike())
            return; // apps, desktops and closed windows: choosing them is the only action
        const auto& commands = m_engine->Commands();
        const auto keymap    = m_engine->Latest()->keymap;
        MenuFlyout menu;
        // Items go into `items`: the menu, or a submenu while one is being filled.
        auto items     = menu.Items();
        const auto add = [&](std::string_view id, const std::wstring& label = {})
        {
            const auto command = commands.Find(id);
            if (!command)
                return;
            MenuFlyoutItem item;
            item.Text(!label.empty() ? hstring(label)
                                     : hstring(Tr("command." + std::string(id) + ".name",
                                                  ::AltTabPlus::Common::ToUtf16(commands.Info(*command).displayName))));
            if (keymap)
            {
                const auto chords = keymap->ChordsFor(*command);
                if (!chords.empty())
                    item.KeyboardAcceleratorTextOverride(::AltTabPlus::Input::DisplayChord(
                        chords.front(), ::AltTabPlus::Input::KeyboardLayoutOf(GetForegroundWindow())));
            }
            item.Click(
                [this, id = std::string(id), index](auto&&, auto&&)
                {
                    if (m_engine)
                        m_engine->PostCommand(id, index);
                });
            items.Append(item);
        };
        const auto separator = [&] { items.Append(MenuFlyoutSeparator()); };

        add(CommandIds::Activate, Tr("overlay.switchTo", L"Switch to"));
        separator();
        add(CommandIds::CloseWindow);
        add(CommandIds::CloseApp);
        add(CommandIds::Minimize);
        add(CommandIds::ToggleMaximize);
        separator();
        MenuFlyoutSubItem placement;
        placement.Text(Tr("overlay.position", L"Position"));
        items = placement.Items();
        add(CommandIds::SnapLeft);
        add(CommandIds::SnapRight);
        add(CommandIds::SnapTop);
        add(CommandIds::SnapBottom);
        separator();
        add(CommandIds::SnapTopLeft);
        add(CommandIds::SnapTopRight);
        add(CommandIds::SnapBottomLeft);
        add(CommandIds::SnapBottomRight);
        separator();
        add(CommandIds::SnapLeftThird);
        add(CommandIds::SnapCentreThird);
        add(CommandIds::SnapRightThird);
        add(CommandIds::SnapLeftTwoThirds);
        add(CommandIds::SnapRightTwoThirds);
        separator();
        // The user's own positions.
        bool ownPositions = false;
        for (std::size_t i = 0; i < commands.Count(); ++i)
        {
            const auto command = static_cast<::AltTabPlus::Input::CommandIndex>(i);
            const auto& id     = commands.Info(command).id;
            if (const auto place = ::AltTabPlus::Input::PlaceTarget(id); place && commands.HasHandler(command))
            {
                add(id, ::AltTabPlus::Common::ToUtf16(*place));
                ownPositions = true;
            }
        }
        if (ownPositions)
            separator();
        add(CommandIds::Centre);
        add(CommandIds::RestorePlacement);
        separator();
        add(CommandIds::MoveToPrevMonitor);
        add(CommandIds::MoveToNextMonitor);
        items = menu.Items();
        items.Append(placement);
        add(CommandIds::ToggleTopmost);
        add(CommandIds::ToggleMute);
        add(CommandIds::TogglePin);
        add(CommandIds::FilterApp);
        separator();
        add(CommandIds::CopyTitle);
        add(CommandIds::NewWindow);
        add(CommandIds::OpenLocation);
        separator();
        add(CommandIds::Mark);
        add(CommandIds::Tile);
        add(CommandIds::SetToggle);
        separator();
        add(CommandIds::MinimizeOthers);
        add(CommandIds::CloseOthers);
        separator();
        add(CommandIds::TerminateProcess);
        if (m_view.canvas)
        {
            separator();
            add(CommandIds::AutoArrange);
        }
        Primitives::FlyoutShowOptions options;
        options.Position(position);
        menu.ShowAt(target, options);
    }

    // ---- Live previews ----------------------------------------------------------------------------

    void OverlayWindow::UpdateThumbnails()
    {
        if (!m_thumbnails || !m_shown || !m_view.visible)
        {
            return;
        }
        if (m_carouselMoving)
        {
            // DWM draws a live preview a frame out of step with the card: the pictures move instead.
            m_thumbnails->Update({}, 0);
            return;
        }
        auto root = Root();
        root.UpdateLayout(); // positions must be final before DWM draws at them
        const double scale = root.XamlRoot() ? root.XamlRoot().RasterizationScale() : m_view.dpiScale;
        using ::AltTabPlus::Thumbnails::PixelRect;
        const auto toPixels = [scale](double x, double y, double width, double height)
        {
            return PixelRect{static_cast<int>(std::lround(x * scale)), static_cast<int>(std::lround(y * scale)),
                             static_cast<int>(std::lround((x + width) * scale)),
                             static_cast<int>(std::lround((y + height) * scale))};
        };

        auto scroller         = Scroller();
        const auto scrollerAt = scroller.TransformToVisual(root).TransformPoint({0, 0});
        const PixelRect viewport =
            toPixels(scrollerAt.X, scrollerAt.Y, scroller.ActualWidth(), scroller.ActualHeight());

        std::vector<::AltTabPlus::Thumbnails::ThumbnailRequest> requests;
        if (m_view.featured && m_view.featuredLive && m_view.featuredWindow)
        {
            const auto& area      = *m_view.featured;
            const PixelRect whole = toPixels(0, 0, root.ActualWidth(), root.ActualHeight());
            requests.push_back({m_view.featuredWindow, 1, toPixels(area.x, area.y, area.width, area.height), whole});
        }
        for (const auto& card : m_cards)
        {
            if (!card.livePreview || !card.preview || !card.window)
            {
                continue;
            }
            // The others in a carousel show their pictures, or are live too when they have none and
            // lie flat and free (Windows draws a live preview flat and over everything).
            if (m_carousel)
            {
                if (!card.drawn || card.drawn->opacity <= 0)
                    continue;
                if (card.front < 1 && (card.hasPicture || card.pose.covered || card.drawn->tilt != 0))
                    continue;
            }
            const double zoom   = m_carousel && card.drawn ? card.drawn->rect.width / m_path.spots.front().width : 1.0;
            const auto at       = card.preview.TransformToVisual(root).TransformPoint({0, 0});
            const double top    = at.Y + card.insetTop * zoom;
            const double height = (card.preview.ActualHeight() - card.insetTop - card.insetBottom) * zoom;
            if (height <= 0)
            {
                continue;
            }
            requests.push_back(
                {card.window, 0, toPixels(at.X, top, card.preview.ActualWidth() * zoom, height), viewport});
        }
        const std::size_t before = m_thumbnails->LiveCount();
        m_thumbnails->Update(requests, m_view.maxLivePreviews + (m_view.featured ? 1 : 0));
        if (m_thumbnails->LiveCount() != before)
        {
            ATP_LOG_DEBUG("Live previews: {} of {} requested", m_thumbnails->LiveCount(), requests.size());
        }
    }

    // ---- Window placement and visibility ------------------------------------------------------

    void OverlayWindow::Place(const Engine::OverlayView& view)
    {
        const Customization::Rect physical = Customization::ToPhysical(view.overlay, view.dpiScale);
        const Windows::Graphics::RectInt32 rect{static_cast<int32_t>(physical.x), static_cast<int32_t>(physical.y),
                                                static_cast<int32_t>(physical.width),
                                                static_cast<int32_t>(physical.height)};
        auto appWindow      = AppWindow();
        const auto position = appWindow.Position();
        const auto size     = appWindow.Size();
        if (position.X == rect.X && position.Y == rect.Y && size.Width == rect.Width && size.Height == rect.Height)
        {
            return;
        }
        appWindow.MoveAndResize(rect);
        // Moving onto a monitor with a different DPI can make Windows rescale the window; put it back.
        const auto after = appWindow.Size();
        if (after.Width != rect.Width || after.Height != rect.Height)
        {
            appWindow.MoveAndResize(rect);
        }
    }

    void OverlayWindow::ShowOverlay()
    {
        AttachBackdrop(true);
        Cloak(true);
        m_revealed = false;
        PrepareOpenAnimation();
        AppWindow().Show(false); // don't activate: focus stays where it was
        SetWindowPos(m_hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        m_shown = true;
    }

    // Idle memory budget: once the switcher has been closed for a while,
    // hand Windows the pages nobody is touching. One timer, not polling.
    void OverlayWindow::ScheduleTrim()
    {
        if (!m_trimTimer && m_dispatcher)
        {
            m_trimTimer = m_dispatcher.CreateTimer();
            m_trimTimer.IsRepeating(false);
            m_trimTimer.Interval(
                std::chrono::minutes(5)); // long enough that frequent switching never pays the page-in cost
            m_trimTimer.Tick(
                [weak = get_weak()](auto&&, auto&&)
                {
                    if (auto self = weak.get(); self && !self->m_shown)
                    {
                        if (self->m_backgroundLayer)
                            self->m_backgroundLayer->Release(); // decoded again on the next opening
                        // The cards and the bitmaps they show, built again on the next opening.
                        self->Cards().Children().Clear();
                        self->m_cards.clear();
                        self->m_leaving.clear();
                        self->m_icons.clear();
                        self->m_lastFrames.clear();
                        SetProcessWorkingSetSize(GetCurrentProcess(), static_cast<SIZE_T>(-1), static_cast<SIZE_T>(-1));
                    }
                });
        }
        if (m_trimTimer)
        {
            m_trimTimer.Stop();
            m_trimTimer.Start();
        }
    }

    void OverlayWindow::HideOverlay()
    {
        if (!m_shown)
        {
            return;
        }
        Cloak(true); // gone at once, whatever the rest takes
        StopCarousel();
        StopFade();
        if (m_revealTimer)
            m_revealTimer.Stop();
        m_revealDue        = false;
        m_revealed         = false;
        m_picturesWanted   = false;
        m_awaitingPictures = false;
        if (m_thumbnails)
            m_thumbnails->Clear();
        AppWindow().Hide();
        m_shown = false;
        AttachBackdrop(false);
        if (m_backgroundLayer)
            m_backgroundLayer->Stop(); // video decoder released as the switcher hides
        ScheduleTrim();
        LeaveTextMode();
        // Close any open tooltip or hover state with the overlay.
        for (auto& card : m_cards)
        {
            card.hovered = false;
            card.pressed = false;
        }
        m_signature.clear(); // rebuild next time: the list will have changed anyway
    }

    bool OverlayWindow::AnimatesOpening() const
    {
        return m_theme && !m_reducedMotion && m_theme->motion.open != Customization::Animation::None &&
               m_theme->motion.durationMs > 0;
    }

    // The first frame, still cloaked, is the animation's first.
    void OverlayWindow::PrepareOpenAnimation()
    {
        const bool animates = AnimatesOpening();
        auto visual         = Microsoft::UI::Xaml::Hosting::ElementCompositionPreview::GetElementVisual(Root());
        visual.StopAnimation(L"Opacity");
        visual.Opacity(animates ? 0.0f : 1.0f);
        if (m_thumbnails)
            m_thumbnails->SetOpacity(animates ? 0 : 255);
    }

    // DWM draws the live previews, so they fade in step with the rest here. Frames only while it lasts.
    void OverlayWindow::StartFade(bool settled)
    {
        StopFade();
        if (settled && m_thumbnails)
            m_thumbnails->SetOpacity(0);
        m_fading      = true;
        m_fadeSettled = settled;
        m_fadeStart   = std::chrono::steady_clock::now();
        m_fadeToken   = Media::CompositionTarget::Rendering(
            [weak = get_weak()](auto&&, auto&&)
            {
                auto self = weak.get();
                if (!self || !self->m_fading || !self->m_thumbnails)
                    return;
                const auto& motion = self->m_theme->motion;
                const double t     = std::clamp(
                    std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - self->m_fadeStart)
                            .count() /
                        std::max(1, motion.durationMs),
                    0.0, 1.0);
                // With a fade: about the content's own easing. While the content moves, the
                // previews can't move with it, so they come in near the end.
                const double seen = self->m_fadeSettled                             ? t
                                    : motion.open == Customization::Animation::Fade ? 1 - std::pow(1 - t, 5)
                                                                                    : t * t;
                self->m_thumbnails->SetOpacity(static_cast<std::uint8_t>(std::lround(255 * seen)));
                if (t >= 1)
                    self->StopFade();
            });
    }

    void OverlayWindow::StopFade()
    {
        if (m_fading)
            Media::CompositionTarget::Rendering(m_fadeToken);
        m_fading = false;
        if (m_thumbnails)
            m_thumbnails->SetOpacity(255);
    }

    void OverlayWindow::PlayOpenAnimation()
    {
        auto root   = Root();
        auto visual = Microsoft::UI::Xaml::Hosting::ElementCompositionPreview::GetElementVisual(root);
        visual.Opacity(1.0f);
        const auto& motion = m_theme->motion;
        using Animation    = Customization::Animation;
        if (!AnimatesOpening())
        {
            StopFade();
            return;
        }
        StartFade();
        auto compositor = visual.Compositor();
        const auto ms   = std::chrono::milliseconds(motion.durationMs);
        auto easing =
            motion.easing == "linear"
                ? compositor.CreateLinearEasingFunction().as<Microsoft::UI::Composition::CompositionEasingFunction>()
            : motion.easing == "accelerate" ? compositor.CreateCubicBezierEasingFunction({0.7f, 0.0f}, {1.0f, 0.5f})
                                                  .as<Microsoft::UI::Composition::CompositionEasingFunction>()
                                            : compositor.CreateCubicBezierEasingFunction({0.1f, 0.9f}, {0.2f, 1.0f})
                                                  .as<Microsoft::UI::Composition::CompositionEasingFunction>();

        auto fade = compositor.CreateScalarKeyFrameAnimation();
        fade.InsertKeyFrame(0.0f, 0.0f);
        fade.InsertKeyFrame(1.0f, 1.0f, easing);
        fade.Duration(ms);
        visual.StartAnimation(L"Opacity", fade);

        if (motion.open == Animation::Scale)
        {
            visual.CenterPoint(
                {static_cast<float>(root.ActualWidth() / 2), static_cast<float>(root.ActualHeight() / 2), 0.0f});
            auto grow = compositor.CreateVector3KeyFrameAnimation();
            grow.InsertKeyFrame(0.0f, {0.96f, 0.96f, 1.0f});
            grow.InsertKeyFrame(1.0f, {1.0f, 1.0f, 1.0f}, easing);
            grow.Duration(ms);
            visual.StartAnimation(L"Scale", grow);
        }
        else if (motion.open == Animation::Slide)
        {
            Microsoft::UI::Xaml::Hosting::ElementCompositionPreview::SetIsTranslationEnabled(root, true);
            auto slide = compositor.CreateVector3KeyFrameAnimation();
            slide.InsertKeyFrame(0.0f, {0.0f, 12.0f, 0.0f});
            slide.InsertKeyFrame(1.0f, {0.0f, 0.0f, 0.0f}, easing);
            slide.Duration(ms);
            visual.StartAnimation(L"Translation", slide);
        }
    }

    // ---- Helpers ------------------------------------------------------------------------------

    SolidColorBrush OverlayWindow::Brush(std::string_view token)
    {
        const std::string key(token);
        if (auto found = m_brushes.find(key); found != m_brushes.end())
        {
            return found->second;
        }
        SolidColorBrush brush = Brush(m_theme ? m_theme->Get(token) : Customization::Color{});
        m_brushes.emplace(key, brush);
        return brush;
    }

    SolidColorBrush OverlayWindow::Brush(Customization::Color color) const
    {
        return SolidColorBrush(ToWinUI(color));
    }

    TextBlock OverlayWindow::Text(const std::wstring& text, const Customization::TextStyle& style,
                                  std::string_view colorToken, double scale)
    {
        TextBlock block;
        block.Text(text);
        StyleText(block, style, colorToken, scale);
        block.TextTrimming(TextTrimming::CharacterEllipsis);
        block.TextWrapping(TextWrapping::NoWrap);
        return block;
    }

    void OverlayWindow::StyleText(TextBlock const& block, const Customization::TextStyle& style,
                                  std::string_view colorToken, double scale)
    {
        if (m_font)
            block.FontFamily(m_font);
        block.FontSize(std::max(6.0, style.size * scale));
        block.FontWeight(Weight(style.weight));
        block.Foreground(Brush(colorToken));
        block.IsTextScaleFactorEnabled(false); // sizes come from the theme and layout
    }

    TextBlock OverlayWindow::Highlighted(const std::wstring& text,
                                         const std::vector<::AltTabPlus::Search::Range>& matches,
                                         const Customization::TextStyle& style, std::string_view colorToken,
                                         double scale)
    {
        TextBlock block = Text(L"", style, colorToken, scale);
        if (matches.empty())
        {
            block.Text(text);
            return block;
        }
        auto inlines   = block.Inlines();
        const int size = static_cast<int>(text.size());
        const auto add = [&](int start, int end, bool highlight)
        {
            if (end <= start)
                return;
            Documents::Run run;
            run.Text(hstring(std::wstring_view(text).substr(static_cast<std::size_t>(start),
                                                            static_cast<std::size_t>(end - start))));
            if (highlight)
            {
                run.Foreground(Brush(Tokens::MatchHighlight));
                run.FontWeight(Weight(std::max(style.weight, 700)));
            }
            inlines.Append(run);
        };
        int position = 0;
        for (const auto& match : matches)
        {
            const int start = std::clamp(match.start, position, size);
            const int end   = std::clamp(match.start + match.length, start, size);
            add(position, start, false);
            add(start, end, true);
            position = end;
        }
        add(position, size, false);
        return block;
    }

    FontIcon OverlayWindow::Glyph(wchar_t glyph, double size, std::string_view colorToken)
    {
        FontIcon icon;
        icon.FontFamily(m_iconFont);
        icon.Glyph(hstring(std::wstring_view(&glyph, 1)));
        icon.FontSize(std::max(6.0, size));
        icon.Foreground(Brush(colorToken));
        return icon;
    }

    // A template's picture element: decoded once at about the size it's drawn, then shared by
    // every card. A missing or broken file just shows nothing (the loader already reported it).
    ImageSource OverlayWindow::PictureSource(const std::filesystem::path& file, double width)
    {
        if (file.empty() || !file.is_absolute())
            return nullptr;
        const auto key = file.wstring();
        if (const auto found = m_pictures.find(key); found != m_pictures.end())
            return found->second;
        Imaging::BitmapImage bitmap;
        bitmap.DecodePixelType(Imaging::DecodePixelType::Logical);
        bitmap.DecodePixelWidth(static_cast<int32_t>(std::clamp(std::ceil(width), 1.0, 1024.0)));
        std::wstring uri = key;
        std::replace(uri.begin(), uri.end(), L'\\', L'/');
        bitmap.UriSource(Windows::Foundation::Uri(L"file:///" + uri));
        m_pictures.emplace(key, bitmap);
        return bitmap;
    }

    ImageSource OverlayWindow::IconSource(const std::shared_ptr<const WindowModel::AppIcon>& icon, double size)
    {
        if (!icon || icon->image.Empty())
        {
            return nullptr;
        }
        // The size it's drawn at, in pixels: XAML shrinks a larger bitmap by skipping pixels, which
        // frays the edges.
        const int edge = std::max(1, static_cast<int>(std::lround(size * m_drawingDpi)));
        const std::pair key{icon.get(), edge};
        if (auto found = m_icons.find(key); found != m_icons.end() && !found->second.icon.expired())
        {
            return found->second.source;
        }
        const auto& image = icon->image;
        std::vector<std::uint8_t> premultiplied(image.pixels.size() * 4);
        uint8_t* pixel = premultiplied.data();
        // iconStyle "monochrome": every icon in textSecondary, keeping its shape (alpha).
        const bool mono = m_theme && m_theme->iconStyle == Customization::IconStyle::Monochrome;
        const auto tint = m_theme ? m_theme->Get(Tokens::TextSecondary) : Customization::Color{};
        for (std::uint32_t argb : image.pixels)
        {
            if (mono)
                argb = (((argb >> 24) * tint.a / 255) << 24) | (static_cast<std::uint32_t>(tint.r) << 16) |
                       (static_cast<std::uint32_t>(tint.g) << 8) | tint.b;
            // Straight BGRA in, premultiplied BGRA out.
            const uint32_t a = argb >> 24;
            *pixel++         = static_cast<uint8_t>((argb & 0xFF) * a / 255);
            *pixel++         = static_cast<uint8_t>(((argb >> 8) & 0xFF) * a / 255);
            *pixel++         = static_cast<uint8_t>(((argb >> 16) & 0xFF) * a / 255);
            *pixel++         = static_cast<uint8_t>(a);
        }
        const auto drawn =
            Thumbnails::Downscale(premultiplied.data(), image.width, image.height, image.width * 4, edge);
        Imaging::WriteableBitmap bitmap(drawn.width, drawn.height);
        auto buffer = bitmap.PixelBuffer();
        std::memcpy(buffer.data(), drawn.bgra.data(), std::min<std::size_t>(buffer.Length(), drawn.bgra.size()));
        bitmap.Invalidate();
        m_icons[key] = {icon, bitmap};
        return bitmap;
    }

    std::shared_ptr<const Thumbnails::SnapshotImage> OverlayWindow::LastFrameOf(HWND window, bool allowed) const
    {
        return allowed && window && m_snapshots ? m_snapshots->Get(window) : nullptr;
    }

    ImageSource OverlayWindow::LastFrameSource(const std::shared_ptr<const Thumbnails::SnapshotImage>& image)
    {
        if (auto found = m_lastFrames.find(image.get()); found != m_lastFrames.end() && !found->second.image.expired())
            return found->second.bitmap;
        if (m_lastFrames.size() > 64)
            std::erase_if(m_lastFrames, [](const auto& item) { return item.second.image.expired(); });
        Imaging::WriteableBitmap bitmap(image->width, image->height);
        auto buffer = bitmap.PixelBuffer();
        std::memcpy(buffer.data(), image->bgra.data(), std::min<std::size_t>(buffer.Length(), image->bgra.size()));
        bitmap.Invalidate();
        m_lastFrames[image.get()] = {image, bitmap};
        return bitmap;
    }

    bool OverlayWindow::AddLastFrame(Controls::UIElementCollection const& children, HWND window, bool allowed,
                                     const Customization::Rect& area, double radius)
    {
        const auto image = LastFrameOf(window, allowed);
        if (!image || image->sourceWidth <= 0 || image->sourceHeight <= 0 || area.width <= 0 || area.height <= 0)
            return false;
        // As Thumbnails::Fit does for the live thumbnail: keep the aspect ratio, centre it, and
        // never draw it bigger than the window's own pixels.
        const double dpi = m_drawingDpi;
        const double scale =
            std::min({area.width * dpi / image->sourceWidth, area.height * dpi / image->sourceHeight, 1.0});
        const double width  = image->sourceWidth * scale / dpi;
        const double height = image->sourceHeight * scale / dpi;
        Border picture;
        ImageBrush fill;
        fill.ImageSource(LastFrameSource(image));
        fill.Stretch(Stretch::Fill);
        picture.Background(fill);
        picture.CornerRadius(Radius(std::min(radius, std::min(width, height) / 2)));
        PlaceAt(picture, {area.CenterX() - width / 2, area.CenterY() - height / 2, width, height});
        children.Append(picture);
        return true;
    }
}

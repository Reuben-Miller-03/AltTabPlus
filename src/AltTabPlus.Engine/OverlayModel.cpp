#include "OverlayModel.h"

#include <atomic>
#include <cmath>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Input/KeyText.h"

namespace AltTabPlus::Engine
{
    BadgeInfo Describe(Badge badge) noexcept
    {
        switch (badge)
        {
        case Badge::Pinned:        return {L'', "badge.pinned", L"Pinned"};
        case Badge::Elevated:      return {L'', "badge.elevated", L"Running as administrator"};
        case Badge::NotResponding: return {L'', "badge.notResponding", L"Not responding"};
        case Badge::Minimized:     return {L'', "badge.minimized", L"Minimised"};
        case Badge::Tab:           return {L'\uE737', "badge.tab", L"Tab"};
        case Badge::Command:       return {L'\uE756', "badge.command", L"Command"};
        case Badge::App:           return {L'\uE71D', "badge.app", L"App"};
        case Badge::Desktop:       return {L'\uE7C4', "badge.desktop", L"Virtual desktop"};
        case Badge::Closed:        return {L'\uE81C', "badge.closed", L"Recently closed"};
        case Badge::Topmost:       return {L'\uE840', "badge.topmost", L"Always on top"};
        case Badge::Marked:        return {L'\uE73E', "badge.marked", L"Selected"};
        case Badge::Playing:       return {L'\uE767', "badge.playing", L"Playing sound"};
        case Badge::Muted:         return {L'\uE74F', "badge.muted", L"Muted"};
        case Badge::Set:           return {L'\uE71B', "badge.set", L"In a window set"};
        case Badge::OtherDesktop:  return {L'', "badge.otherDesktop", L"On another desktop"};
        }
        return {L' ', "", L""};
    }

    std::wstring BadgeText(const BadgeInfo& info)
    {
        return Common::Tr(info.id, info.description);
    }

    namespace
    {
        std::atomic<AppIdentity> g_appIdentity{AppIdentity::AppId};
    }

    void SetAppIdentity(AppIdentity identity) noexcept
    {
        g_appIdentity.store(identity, std::memory_order_relaxed);
    }

    AppIdentity CurrentAppIdentity() noexcept
    {
        return g_appIdentity.load(std::memory_order_relaxed);
    }

    std::wstring AppKey(const WindowModel::WindowInfo& window)
    {
        // UWP apps all run in ApplicationFrameHost, so they keep their AUMID either way.
        if (CurrentAppIdentity() == AppIdentity::Executable && !window.exePath.empty() && !window.uwp)
            return window.exePath;
        if (!window.appUserModelId.empty())
            return window.appUserModelId;
        if (!window.exePath.empty())
            return window.exePath;
        return L"pid:" + std::to_wstring(window.processId);
    }

    std::wstring AgoText(std::chrono::steady_clock::duration ago)
    {
        using namespace std::chrono;
        using Common::Localization::Format;
        using Common::Localization::Tr;
        const auto minutes = duration_cast<std::chrono::minutes>(ago).count();
        if (minutes < 1)
            return Tr("field.ago.now", L"just now");
        if (minutes < 60)
            return Format(Tr("field.ago.minutes", L"{0} min"), {std::to_wstring(minutes)});
        if (minutes < 24 * 60)
            return Format(Tr("field.ago.hours", L"{0} h"), {std::to_wstring(minutes / 60)});
        return Format(Tr("field.ago.days", L"{0} d"), {std::to_wstring(minutes / (24 * 60))});
    }

    std::wstring FieldValue(const SwitcherEntry& entry, std::string_view field, int ordinal,
                            std::chrono::steady_clock::time_point now)
    {
        const auto& w   = entry.window;
        const auto flag = [](bool value) { return std::wstring(value ? L"true" : L"false"); };
        if (field == "title")
            return w.title;
        if (field == "appName")
            return EntryAppName(entry);
        if (field == "processName")
            return w.processName;
        if (field == "exePath")
            return w.exePath;
        if (field == "pid")
            return w.processId ? std::to_wstring(w.processId) : std::wstring();
        if (field == "className")
            return w.className;
        if (field == "state")
            return w.state == WindowModel::WindowState::Minimized   ? L"minimized"
                   : w.state == WindowModel::WindowState::Maximized ? L"maximized"
                                                                    : L"normal";
        if (field == "isActive")
            return flag(ordinal == 1);
        if (field == "monitor.number")
            return w.monitorNumber ? std::to_wstring(w.monitorNumber) : std::wstring();
        if (field == "monitor.name")
            return w.monitorName;
        if (field == "lastActivatedAgo")
        {
            if (w.activatedAt == std::chrono::steady_clock::time_point{})
                return {};
            if (now == std::chrono::steady_clock::time_point{})
                now = std::chrono::steady_clock::now();
            return AgoText(now > w.activatedAt ? now - w.activatedAt : std::chrono::steady_clock::duration{});
        }
        if (field == "desktop.number")
            return w.desktopNumber ? std::to_wstring(w.desktopNumber) : std::wstring();
        if (field == "desktop.name")
            return w.desktopName;
        if (field == "bounds.size")
            return std::to_wstring(w.bounds.right - w.bounds.left) + L"×" +
                   std::to_wstring(w.bounds.bottom - w.bounds.top);
        if (field == "elevated")
            return flag(w.elevated);
        if (field == "hung")
            return flag(w.hung);
        if (field == "pinned")
            return flag(entry.pinned);
        if (field == "group.name")
            return entry.groupLabel;
        if (field == "hintLabel")
            return entry.hintLabel;
        if (field == "ordinal")
            return std::to_wstring(ordinal);
        if (field == "kind")
        {
            switch (entry.kind)
            {
            case EntryKind::Window:  return L"window";
            case EntryKind::Tab:     return L"tab";
            case EntryKind::Command: return L"command";
            case EntryKind::App:     return L"app";
            case EntryKind::Desktop: return L"desktop";
            case EntryKind::Closed:  return L"closed";
            }
            return {};
        }
        if (field == "tab.title")
            return entry.kind == EntryKind::Tab ? w.title : std::wstring();
        if (field == "tab.parentTitle")
            return entry.kind == EntryKind::Tab ? entry.windowTitle : std::wstring();
        if (field == "tab.count")
            return entry.tabCount ? std::to_wstring(entry.tabCount) : std::wstring();
        return {};
    }

    namespace
    {
        // Positions reach XAML rounded to 1/1000 DIP, so v1 parts and the v2 elements that match
        // them draw the same pixels even when their arithmetic differs in the last digits.
        Customization::Rect Snap(Customization::Rect r)
        {
            const auto round = [](double v) { return std::round(v * 1000) / 1000; };
            return {round(r.x), round(r.y), round(r.width), round(r.height)};
        }
        void Snap(Customization::CardContent& content)
        {
            for (auto* part : {&content.icon, &content.title, &content.appName, &content.preview, &content.badges,
                               &content.closeButton, &content.hintKey})
            {
                if (*part)
                    **part = Snap(**part);
            }
        }

        Customization::ElementStyle Merge(Customization::ElementStyle base, const Customization::ElementStyle& over)
        {
            if (!over.color.empty())
                base.color = over.color;
            if (!over.background.empty())
                base.background = over.background;
            if (over.opacity)
                base.opacity = over.opacity;
            if (over.cornerRadius)
                base.cornerRadius = over.cornerRadius;
            return base;
        }

        // Places a v2 template in one card and turns it into drawable elements.
        void BuildElements(CardView& card, const SwitcherEntry& entry, int ordinal,
                           const Customization::CardTemplate& tmpl, const Customization::Typography& typography,
                           const Customization::Rect& size, double scale, std::chrono::steady_clock::time_point now)
        {
            using Customization::ElementType;
            const auto value    = [&](std::string_view field) { return FieldValue(entry, field, ordinal, now); };
            const auto placed   = Customization::SolveTemplate(tmpl, typography, size.width, size.height, scale,
                                                               [&](const Customization::ElementCondition& c)
                                                               { return Customization::EvaluateCondition(c, value); });
            card.content        = {};
            card.content.scale  = scale;
            card.accessibleName = Customization::FormatFields(tmpl.accessibleName, "", value);
            for (const auto& p : placed)
            {
                const auto& e = *p.element;
                ElementView view;
                view.type  = e.type;
                view.rect  = Snap(p.rect);
                auto style = e.style;
                if (const auto selected = e.states.find("selected"); card.selected && selected != e.states.end())
                    style = Merge(style, selected->second);
                if (const auto focused = e.states.find("focused"); card.focused && focused != e.states.end())
                    style = Merge(style, focused->second);
                view.color        = style.color;
                view.background   = style.background;
                view.opacity      = style.opacity.value_or(1.0);
                view.cornerRadius = style.cornerRadius;
                if (const auto hover = e.states.find("hover"); hover != e.states.end())
                    view.hover = Merge(style, hover->second);
                if (const auto pressed = e.states.find("pressed"); pressed != e.states.end())
                    view.pressed = Merge(style, pressed->second);
                switch (e.type)
                {
                case ElementType::Text:
                    view.text       = Customization::FormatFields(e.text, e.fallback, value);
                    view.role       = e.role;
                    view.lines      = e.lines;
                    view.trimMiddle = e.trimMiddle;
                    view.isTitle    = e.text == "{title}";
                    view.isAppName  = e.text == "{appName}";
                    if (view.isTitle && !card.content.title)
                        card.content.title = p.rect;
                    if (view.isAppName && !card.content.appName)
                        card.content.appName = p.rect;
                    break;
                case ElementType::Icon:
                    if (!card.content.icon)
                        card.content.icon = p.rect;
                    break;
                case ElementType::Thumbnail:
                    if (!card.content.preview)
                        card.content.preview = p.rect;
                    break;
                case ElementType::Badges:
                    if (!card.content.badges)
                        card.content.badges = p.rect;
                    break;
                case ElementType::Hint:
                    if (!card.content.hintKey)
                        card.content.hintKey = p.rect;
                    break;
                case ElementType::Button:
                    if (e.command == "window.close" && !entry.IsWindowLike())
                        continue; // nothing to close
                    view.command = e.command;
                    view.glyph =
                        e.glyph.empty()
                            ? L'\uE711'
                            : static_cast<wchar_t>(std::wcstoul(Common::ToUtf16(e.glyph).c_str(), nullptr, 16));
                    if (e.command == "window.close" && !card.content.closeButton)
                        card.content.closeButton = p.rect;
                    break;
                case ElementType::Image: view.image = Common::ToUtf16(e.source); break;
                default:                 break;
                }
                if (!e.tooltip.empty())
                    view.tooltip = Customization::FormatFields(e.tooltip, "", value);
                // Containers with nothing to paint stay out of the list.
                if (e.type == ElementType::Stack && view.background.empty())
                    continue;
                card.elements.push_back(std::move(view));
            }
        }
    }

    std::wstring PanelFieldValue(const StateSnapshot& snapshot, std::string_view field)
    {
        if (field == "count")
            return std::to_wstring(snapshot.entries.size());
        if (field == "total")
            return std::to_wstring(
                std::max<std::size_t>(snapshot.entries.size(), static_cast<std::size_t>(snapshot.totalEntries)));
        if (field == "query")
            return snapshot.search;
        if (field == "layout.name")
            return snapshot.layout
                       ? Common::ToUtf16(snapshot.layout->displayName.empty() ? snapshot.layout->name
                                                                              : snapshot.layout->displayName)
                       : std::wstring();
        if (const auto* selected = snapshot.Selected())
        {
            if (field == "selection.title")
                return selected->window.title;
            if (field == "selection.appName")
                return EntryAppName(*selected);
        }
        return {};
    }

    std::wstring EntryAppName(const SwitcherEntry& entry)
    {
        return entry.displayName.empty() ? AppDisplayName(entry.window) : entry.displayName;
    }

    std::wstring AppDisplayName(const WindowModel::WindowInfo& window)
    {
        std::wstring name = window.processName;
        const auto dot    = name.find_last_of(L'.');
        if (dot != std::wstring::npos && dot > 0)
        {
            name.resize(dot);
        }
        return name.empty() ? window.title : name;
    }

    std::shared_ptr<const StateSnapshot> PanelSnapshot(const std::shared_ptr<const StateSnapshot>& snapshot, int panel)
    {
        if (!snapshot || panel < 0)
            return nullptr;
        if (!snapshot->geometry || snapshot->geometry->panels.empty())
            return panel == 0 ? snapshot : nullptr;
        const auto& panels = snapshot->geometry->panels;
        if (static_cast<std::size_t>(panel) >= panels.size())
            return nullptr;
        const auto& source = panels[static_cast<std::size_t>(panel)];
        auto copy          = std::make_shared<StateSnapshot>(*snapshot);
        copy->entries.clear();
        if (panel > 0)
        {
            // The search, its chips, messages and the cheat sheet are the main panel's.
            copy->search.clear();
            copy->chips.clear();
            copy->textInput = false;
            copy->hintTyped.clear();
            copy->showCheatSheet = false;
            copy->confirmTerminateProcessId.reset();
            copy->confirmTerminateName.clear();
        }
        copy->geometry         = source.geometry;
        copy->panel            = panel;
        copy->panelEntries     = source.entries;
        copy->allPanelsEntries = snapshot->entries.size();
        copy->selected         = -1;
        copy->entries.reserve(source.entries.size());
        for (const int index : source.entries)
        {
            if (index < 0 || static_cast<std::size_t>(index) >= snapshot->entries.size())
                continue;
            if (index == snapshot->selected)
                copy->selected = static_cast<int>(copy->entries.size());
            copy->entries.push_back(snapshot->entries[static_cast<std::size_t>(index)]);
        }
        return copy;
    }

    OverlayView BuildOverlayView(const StateSnapshot& snapshot, const Input::CommandRegistry* commands,
                                 HKL keyboardLayout, bool early)
    {
        OverlayView view;
        const bool wanted = snapshot.OverlayVisible() || (early && snapshot.state == SwitcherState::Opening);
        if (!wanted || !snapshot.geometry || !snapshot.layout)
        {
            return view;
        }
        const auto& geometry = *snapshot.geometry;
        const auto& layout   = *snapshot.layout;
        const Customization::Typography typography =
            snapshot.theme ? snapshot.theme->typography : Customization::Typography{};
        const bool tint = snapshot.theme && snapshot.theme->perAppAccent;

        view.visible       = true;
        view.overlay       = geometry.overlay;
        view.dpiScale      = geometry.dpiScale;
        view.content       = geometry.content;
        view.contentWidth  = geometry.contentWidth;
        view.contentHeight = geometry.contentHeight;
        view.scrolls       = geometry.scrolls;
        view.selected      = snapshot.selected;
        view.textInput     = snapshot.textInput;
        view.canvas        = layout.arrangement == Customization::Arrangement::Canvas;
        view.carousel      = !geometry.poses.empty() && !geometry.path.Empty();
        if (view.carousel)
        {
            view.path  = geometry.path;
            view.front = {0, 0, geometry.path.spots.front().width, geometry.path.spots.front().height};
        }
        view.noResults = !snapshot.search.empty() &&
                         (snapshot.allPanelsEntries ? *snapshot.allPanelsEntries == 0 : snapshot.entries.empty());
        if (geometry.searchBar)
        {
            view.searchBar         = geometry.searchBar;
            view.searchText        = snapshot.search;
            view.searchPlaceholder = Common::ToUtf16(layout.search.placeholder);
        }
        view.status        = geometry.status;
        view.noResultsRect = geometry.noResults;
        if (layout.panelTemplate)
        {
            // The panel's own text and shapes; the slots (content, search, …) are the overlay's
            // existing controls, placed by the geometry above.
            Customization::PanelSlots slots;
            slots.contentWidth  = geometry.content.width;
            slots.contentHeight = geometry.content.height;
            slots.searchHeight  = layout.search.height;
            slots.searchShown   = geometry.searchBar.has_value();
            const auto value    = [&](std::string_view field) { return PanelFieldValue(snapshot, field); };
            for (const auto& p : Customization::SolvePanel(*layout.panelTemplate, typography, geometry.overlay.width,
                                                           geometry.overlay.height, slots))
            {
                const auto& e = *p.element;
                using Customization::ElementType;
                if (e.type != ElementType::Text && e.type != ElementType::Shape && e.type != ElementType::Image &&
                    !(e.type == ElementType::Stack && !e.style.background.empty()))
                    continue;
                ElementView element;
                element.type         = e.type;
                element.rect         = Snap(p.rect);
                element.color        = e.style.color;
                element.background   = e.style.background;
                element.opacity      = e.style.opacity.value_or(1.0);
                element.cornerRadius = e.style.cornerRadius;
                if (e.type == ElementType::Text)
                {
                    element.text       = Customization::FormatFields(e.text, e.fallback, value);
                    element.role       = e.role;
                    element.lines      = e.lines;
                    element.trimMiddle = e.trimMiddle;
                }
                if (e.type == ElementType::Image)
                    element.image = Common::ToUtf16(e.source);
                if (!e.tooltip.empty())
                    element.tooltip = Customization::FormatFields(e.tooltip, "", value);
                view.panelElements.push_back(std::move(element));
            }
        }

        const bool live      = layout.previews.quality == Customization::PreviewQuality::Live;
        const bool pictures  = layout.previews.quality != Customization::PreviewQuality::Icon;
        view.maxLivePreviews = static_cast<std::size_t>(std::max(0, layout.previews.maxLive));
        // Hint labels need a place on the card even in layouts that don't normally show one.
        Customization::LayoutDefinition withHints;
        const bool addHints = snapshot.hintsShown && !layout.card.Has(Customization::CardElement::HintKey);
        if (addHints)
        {
            withHints = layout;
            withHints.card.elements.push_back(Customization::CardElement::HintKey);
        }
        const Customization::LayoutDefinition& cardLayout = addHints ? withHints : layout;
        const std::size_t count                           = std::min(snapshot.entries.size(), geometry.items.size());
        view.cards.reserve(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto& entry  = snapshot.entries[i];
            const auto& window = entry.window;
            CardView card;
            card.index = static_cast<int>(i);
            card.rect  = geometry.items[i];
            if (view.carousel && i < geometry.poses.size())
                card.pose = geometry.poses[i];
            const double scale                 = geometry.scale;
            const Customization::Rect& drawnAt = view.carousel ? view.front : card.rect;
            card.content =
                Customization::ComputeCardContent(cardLayout, typography, drawnAt.width, drawnAt.height, scale);
            card.title = window.title;
            // A tab says which window it's in; a window, which app.
            card.appName = entry.kind == EntryKind::Tab ? entry.windowTitle : EntryAppName(entry);
            if (!entry.excerpt.empty())
                card.appName += L" · " + entry.excerpt; // why it's a result
            if (entry.tabCount > 1)
            {
                card.appName +=
                    L" · " + Common::Localization::Format(Common::Localization::Tr("overlay.tabCount", L"{0} tabs"),
                                                          {std::to_wstring(entry.tabCount)});
            }
            if (entry.windowCount > 1)
            {
                card.appName += L" · " + Common::Localization::Format(
                                             Common::Localization::Tr("overlay.windowCount", L"{0} windows"),
                                             {std::to_wstring(entry.windowCount)});
            }
            // Hint labels while hints are on, else the number-key shortcuts 1-9.
            const int number = snapshot.EntryIndex(static_cast<int>(i)); // number keys pick from the whole list
            card.hint        = snapshot.hintsShown ? entry.hintLabel
                               : number < 9        ? std::to_wstring(number + 1)
                                                   : std::wstring();
            card.selected    = static_cast<int>(i) == snapshot.selected;
            card.focused     = card.selected && !snapshot.pointerSelection;
            card.icon        = entry.icon;
            card.window      = window.hwnd;
            // A tab's window shows its current tab, not this one: tabs keep the icon.
            card.livePreview = live && entry.kind == EntryKind::Window && window.hwnd &&
                               window.state != WindowModel::WindowState::Minimized;
            card.liveInFront = card.livePreview;
            // Windows draws a live thumbnail flat and over everything: a turned or partly covered
            // card shows the window's last picture.
            if (card.pose.hidden || card.pose.covered || card.pose.tilt != 0)
                card.livePreview = false;
            card.lastFrame      = pictures && entry.kind == EntryKind::Window && window.hwnd;
            card.titleMatches   = entry.titleMatches;
            card.appNameMatches = entry.appNameMatches;
            if (entry.accent)
            {
                card.accent = entry.accent; // a rule's tint wins, even when per-app tint is off
            }
            else if (tint && entry.icon)
            {
                card.accent = entry.icon->dominantColor;
            }
            if (entry.kind == EntryKind::Desktop ||
                (entry.palette && entry.palette->command == Input::CommandIds::ShowDesktop))
                card.noIconGlyph = L'\uE7F4';
            card.marked = entry.marked;
            if (entry.marked)
                card.badges.push_back(Badge::Marked);
            if (entry.set > 0)
                card.badges.push_back(Badge::Set);
            if (entry.sound != Sound::None)
                card.badges.push_back(entry.sound == Sound::Muted ? Badge::Muted : Badge::Playing);
            if (entry.pinned)
                card.badges.push_back(Badge::Pinned);
            if (window.elevated)
                card.badges.push_back(Badge::Elevated);
            if (window.hung)
                card.badges.push_back(Badge::NotResponding);
            if (window.state == WindowModel::WindowState::Minimized)
                card.badges.push_back(Badge::Minimized);
            if (window.onOtherDesktop)
                card.badges.push_back(Badge::OtherDesktop);
            if (window.topmost)
                card.badges.push_back(Badge::Topmost);
            switch (entry.kind)
            {
            case EntryKind::Window:  break;
            case EntryKind::Tab:     card.badges.push_back(Badge::Tab); break;
            case EntryKind::Command: break; // the palette is all commands: no badge needed
            case EntryKind::App:     card.badges.push_back(Badge::App); break;
            case EntryKind::Desktop: card.badges.push_back(Badge::Desktop); break;
            case EntryKind::Closed:  card.badges.push_back(Badge::Closed); break;
            }
            if (layout.cardTemplate)
            {
                BuildElements(card, entry, static_cast<int>(i) + 1, *layout.cardTemplate, typography, drawnAt, scale,
                              snapshot.openedAt);
                card.livePreview = card.livePreview && card.content.preview.has_value();
                card.liveInFront = card.liveInFront && card.content.preview.has_value();
            }
            if (!entry.IsWindowLike())
                card.content.closeButton.reset(); // nothing to close
            Snap(card.content);
            view.cards.push_back(std::move(card));
        }

        view.monitorOnly = snapshot.monitorOnly;
        view.chips       = snapshot.chips;
        for (const auto& header : geometry.headers)
        {
            const auto entry = std::find_if(snapshot.entries.begin(), snapshot.entries.end(),
                                            [&](const SwitcherEntry& e) { return e.group == header.group; });
            if (entry != snapshot.entries.end() && !entry->groupLabel.empty())
            {
                view.headers.push_back({entry->groupLabel, header.rect});
            }
        }

        if (geometry.featured)
        {
            if (const auto* selected = snapshot.Selected())
            {
                view.featured          = geometry.featured;
                view.featuredWindow    = selected->window.hwnd;
                view.featuredLive      = layout.previews.quality == Customization::PreviewQuality::Live &&
                                         selected->window.state != WindowModel::WindowState::Minimized;
                view.featuredLastFrame = layout.previews.quality != Customization::PreviewQuality::Icon &&
                                         selected->kind == EntryKind::Window;
            }
        }

        if (view.noResults)
        {
            // An empty layout collapses to just the search bar; keep room for the message,
            // growing around the centre so the overlay stays where it was anchored.
            constexpr double kMessageWidth  = 360;
            constexpr double kMessageHeight = 64;
            if (view.content.height < kMessageHeight)
            {
                const double extra = kMessageHeight - view.content.height;
                view.content.height += extra;
                view.overlay.height += extra;
                view.overlay.y -= extra / 2;
            }
            if (view.content.width < kMessageWidth)
            {
                const double extra = kMessageWidth - view.content.width;
                view.content.width += extra;
                view.overlay.width += extra;
                view.overlay.x -= extra / 2;
                if (view.searchBar)
                    view.searchBar->width += extra;
            }
        }

        if (snapshot.confirmTerminateProcessId)
        {
            view.banner = Common::Localization::Format(
                Common::Tr("overlay.endProcess",
                           L"End {0}? Unsaved work will be lost. Enter to end it, Escape to cancel."),
                {snapshot.confirmTerminateName});
        }

        if (snapshot.showCheatSheet && snapshot.keymap && commands)
        {
            for (const auto& binding : snapshot.keymap->WhileOpen())
            {
                if (binding.command == Input::kNoCommand || binding.command >= commands->Count())
                {
                    continue;
                }
                const auto& info = commands->Info(binding.command);
                view.cheatSheet.push_back(
                    {Input::DisplayChord(binding.chord, keyboardLayout),
                     Common::Tr("command." + info.id + ".name", Common::ToUtf16(info.displayName))});
            }
        }
        return view;
    }
}

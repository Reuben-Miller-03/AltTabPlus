#include "HookFilter.h"

#include <Windows.h>

namespace AltTabPlus::Input
{
    namespace
    {
        // The modifiers that keep a non-sticky switcher open. Shift never anchors (unless it is
        // the only modifier): after Alt+Shift+Tab, Shift+Tab must still mean "previous".
        ModifierSpec AnchorFrom(const ModifierSpec& chord) noexcept
        {
            ModifierSpec anchor = chord;
            if (anchor.ctrl != Side::None || anchor.alt != Side::None || anchor.win != Side::None)
            {
                anchor.shift = Side::None;
            }
            return anchor;
        }

        bool IsEmpty(const ModifierSpec& spec) noexcept
        {
            return spec == ModifierSpec{};
        }
    }

    void HookFilter::SetRecording(bool recording) noexcept
    {
        m_recordingRestarted.store(true, std::memory_order_release);
        m_recording.store(recording, std::memory_order_release);
    }

    HookDecision HookFilter::Record(const HookKeyEvent& event, bool repeat)
    {
        HookDecision decision;
        if (event.injected && !m_acceptInjected)
        {
            return decision;
        }
        if (IsModifierKey(event.vk))
        {
            if (!event.down)
            {
                const ModifierState held = m_state.Modifiers();
                if (!(held.leftAlt || held.rightAlt || held.leftWin || held.rightWin))
                {
                    m_maskSent = false;
                }
            }
        }
        else if (event.down)
        {
            m_swallowedDown.set(event.vk);
            decision.swallow    = true;
            decision.injectMask = TakeMask(); // so releasing Alt/Win doesn't open a menu or Start
            if (!repeat)
            {
                decision.post            = MakeEvent(InputEventType::Recorded, event, false);
                decision.post.anchorHold = m_state.HeldNonModifierExcept(event.vk);
                m_recorded               = true;
            }
            return decision;
        }
        else if (m_swallowedDown.test(event.vk))
        {
            m_swallowedDown.reset(event.vk);
            m_holdPending.reset(event.vk); // a hold key pressed before recording started
            m_holdUsed.reset(event.vk);
            decision.swallow = true;
        }
        if (!event.down && m_recorded && !m_state.AnyHeld())
        {
            m_recorded    = false;
            decision.post = MakeEvent(InputEventType::RecordReleased, event, false);
        }
        return decision;
    }

    void HookFilter::SetBindings(std::vector<ResolvedBinding> globalBindings)
    {
        m_bindings = std::move(globalBindings);
        UpdateHoldKeys();
    }

    void HookFilter::SetFastSearch(std::uint8_t key, CommandIndex command)
    {
        m_fastKey     = command == kNoCommand ? std::uint8_t{0} : key;
        m_fastCommand = command;
        UpdateHoldKeys();
    }

    void HookFilter::UpdateHoldKeys()
    {
        m_holdKeys.reset();
        if (m_fastKey != 0 && !IsModifierKey(m_fastKey))
        {
            m_holdKeys.set(m_fastKey);
        }
        for (const ResolvedBinding& binding : m_bindings)
        {
            if (binding.chord.holdKey != 0)
            {
                m_holdKeys.set(binding.chord.holdKey);
            }
        }
    }

    // Keys that type characters: digits, letters and punctuation. With AltGr, Windows reports
    // left Ctrl as well, so a right-Alt fast key never gets in the way of typing "@" or "€".
    bool HookFilter::StartsFastSearch(std::uint8_t vk) const noexcept
    {
        const bool types = (vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z') || (vk >= VK_OEM_1 && vk <= VK_OEM_3) ||
                           (vk >= VK_OEM_4 && vk <= VK_OEM_8) || vk == VK_OEM_102;
        if (m_fastKey == 0 || !types || !m_state.IsHeld(m_fastKey))
        {
            return false;
        }
        ModifierState only;
        only.rightCtrl = m_fastKey == VK_RCONTROL;
        only.rightAlt  = m_fastKey == VK_RMENU;
        return m_state.Modifiers() == only;
    }

    void HookFilter::OpenFromMouse() noexcept
    {
        m_fast       = false;
        m_anchor     = {};
        m_anchorHold = 0;
        m_sticky     = true;
        m_open.store(true, std::memory_order_release);
    }

    void HookFilter::Reset() noexcept
    {
        m_state.Reset();
        m_swallowedDown.reset();
        m_holdPending.reset();
        m_holdUsed.reset();
        m_maskSent = false;
    }

    bool HookFilter::AnchorHeld() const noexcept
    {
        const ModifierState held = m_state.Modifiers();
        return (m_anchor.ctrl != Side::None && (held.leftCtrl || held.rightCtrl)) ||
               (m_anchor.alt != Side::None && (held.leftAlt || held.rightAlt)) ||
               (m_anchor.shift != Side::None && (held.leftShift || held.rightShift)) ||
               (m_anchor.win != Side::None && (held.leftWin || held.rightWin)) ||
               (m_anchorHold != 0 && m_state.IsHeld(m_anchorHold));
    }

    bool HookFilter::TakeMask() noexcept
    {
        const ModifierState held = m_state.Modifiers();
        if (m_maskSent || !(held.leftAlt || held.rightAlt || held.leftWin || held.rightWin))
        {
            return false;
        }
        m_maskSent = true;
        return true;
    }

    InputEvent HookFilter::MakeEvent(InputEventType type, const HookKeyEvent& event, bool repeat) const noexcept
    {
        InputEvent result;
        result.type       = type;
        result.vk         = event.vk;
        result.textVk     = m_textVk;
        result.down       = event.down;
        result.repeat     = repeat;
        result.modifiers  = m_state.Modifiers();
        result.anchor     = m_sticky ? ModifierSpec{} : m_anchor;
        result.anchorHold = m_sticky ? std::uint8_t{0} : m_anchorHold;
        result.time       = event.time;
        if (m_fast)
        {
            result.fastSearch = true;
            if (m_fastKey == VK_RCONTROL)
                result.modifiers.rightCtrl = false;
            else if (m_fastKey == VK_RMENU)
                result.modifiers.rightAlt = false;
        }
        return result;
    }

    HookDecision HookFilter::Process(const HookKeyEvent& rawEvent)
    {
        HookDecision decision;
        // From here on OEM punctuation keys are named by where they are, not by what the layout
        // calls them; the layout's own key is kept for typing.
        HookKeyEvent event = rawEvent;
        event.vk           = PositionalKey(rawEvent.vk, rawEvent.scanCode, rawEvent.extended);
        m_textVk           = rawEvent.vk;
        if (m_stickyRequested.load(std::memory_order_acquire) && m_stickyRequested.exchange(false))
        {
            if (m_open.load(std::memory_order_acquire))
            {
                m_sticky = true;
            }
        }

        // Our own injected keys.
        if (event.injected && event.extraInfo == kProbeSignature)
        {
            decision.swallow   = true; // nobody else needs to see the probe
            decision.probeSeen = true;
            return decision;
        }
        if (event.injected && (event.extraInfo == kMaskSignature || event.extraInfo == kReplaySignature))
        {
            return decision; // must reach Windows to break the Alt/Win "tap"
        }

        const bool wasHeld = m_state.IsHeld(event.vk);
        m_state.Update(event.vk, event.down);
        const bool repeat = event.down && wasHeld;
        const bool open   = m_open.load(std::memory_order_acquire);

        if (m_recording.load(std::memory_order_acquire))
        {
            if (m_recordingRestarted.exchange(false, std::memory_order_acq_rel))
            {
                m_lastRecordTime = event.time;
                m_recorded       = false;
            }
            if (event.time - m_lastRecordTime > kRecordingIdleMs)
            {
                m_recording.store(false, std::memory_order_release); // forgotten: give the keyboard back
            }
            else
            {
                m_lastRecordTime = event.time;
                return Record(event, repeat);
            }
        }

        if (IsModifierKey(event.vk))
        {
            if (!event.down)
            {
                const ModifierState held = m_state.Modifiers();
                if (!(held.leftAlt || held.rightAlt || held.leftWin || held.rightWin))
                {
                    m_maskSent = false;
                }
                if (open && !m_sticky && !AnchorHeld())
                {
                    m_open.store(false, std::memory_order_release);
                    decision.post = MakeEvent(InputEventType::Released, event, false);
                }
            }
            return decision; // modifiers always pass
        }

        // A hold key pressed while closed: hold it back until we know whether a chord uses it.
        if (m_holdPending.test(event.vk))
        {
            decision.swallow = true;
            if (event.down)
            {
                return decision; // auto-repeat
            }
            m_holdPending.reset(event.vk);
            m_swallowedDown.reset(event.vk);
            if (open && !m_sticky && m_anchorHold == event.vk && !AnchorHeld())
            {
                m_open.store(false, std::memory_order_release);
                decision.post = MakeEvent(InputEventType::Released, event, false);
            }
            else if (!m_holdUsed.test(event.vk))
            {
                decision.replayKey = m_textVk; // tapped alone: do what it normally does
            }
            m_holdUsed.reset(event.vk);
            return decision;
        }
        if (event.down && !repeat && !open && m_holdKeys.test(event.vk) && (!event.injected || m_acceptInjected))
        {
            m_holdPending.set(event.vk);
            m_holdUsed.reset(event.vk);
            m_swallowedDown.set(event.vk);
            decision.swallow = true;
            return decision;
        }

        // Key-up: swallow only if we swallowed the key-down.
        if (!event.down)
        {
            if (m_swallowedDown.test(event.vk))
            {
                m_swallowedDown.reset(event.vk);
                decision.swallow = true;
            }
            return decision;
        }

        if (event.injected && !m_acceptInjected)
        {
            return decision; // other software's keystrokes never trigger us
        }

        if (open)
        {
            m_swallowedDown.set(event.vk);
            decision.swallow    = true;
            decision.injectMask = TakeMask();
            decision.post       = MakeEvent(InputEventType::KeyWhileOpen, event, repeat);
            return decision;
        }

        for (const ResolvedBinding& binding : m_bindings)
        {
            if (!m_state.Matches(binding.chord, event.vk))
            {
                continue;
            }
            if (m_passThrough && m_passThrough())
            {
                return decision; // excluded app or fullscreen game: leave the key alone
            }
            if (binding.chord.holdKey != 0)
            {
                m_holdUsed.set(binding.chord.holdKey);
            }
            m_fast = false;
            if (binding.flags & CommandFlags::OpensSwitcher)
            {
                m_anchor     = AnchorFrom(binding.chord.modifiers);
                m_anchorHold = m_holdPending.test(binding.chord.holdKey) ? binding.chord.holdKey : 0;
                // Without anchor keys there's nothing to release, so stay open like sticky mode.
                m_sticky = (binding.flags & CommandFlags::Sticky) != 0 || (IsEmpty(m_anchor) && m_anchorHold == 0);
                m_open.store(true, std::memory_order_release);
            }
            m_swallowedDown.set(event.vk);
            decision.swallow      = true;
            decision.injectMask   = TakeMask();
            decision.post         = MakeEvent(InputEventType::Command, event, repeat);
            decision.post.command = binding.command;
            return decision;
        }
        if (StartsFastSearch(event.vk) && !(m_passThrough && m_passThrough()))
        {
            const bool modifier = IsModifierKey(m_fastKey);
            m_anchor            = {};
            m_anchor.ctrl       = m_fastKey == VK_RCONTROL ? Side::Right : Side::None;
            m_anchor.alt        = m_fastKey == VK_RMENU ? Side::Right : Side::None;
            m_anchorHold        = modifier ? std::uint8_t{0} : m_fastKey;
            if (!modifier)
            {
                m_holdUsed.set(m_fastKey);
            }
            m_sticky = false;
            m_fast   = true;
            m_open.store(true, std::memory_order_release);
            m_swallowedDown.set(event.vk);
            decision.swallow      = true;
            decision.injectMask   = TakeMask();
            decision.post         = MakeEvent(InputEventType::Command, event, repeat);
            decision.post.command = m_fastCommand;
        }
        return decision;
    }
}

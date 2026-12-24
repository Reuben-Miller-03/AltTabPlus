#include "Gestures.h"

#include <cmath>

#include "Commands.h"

namespace AltTabPlus::Input
{
    std::optional<std::vector<TouchContact>> TouchFrames::Add(int contactCount,
                                                              const std::vector<TouchContact>& touching,
                                                              int contactsInReport)
    {
        if (contactCount > 0)
        {
            m_frame.clear(); // a new frame; what was missing of the last one was lost
            m_missing = contactCount;
        }
        else if (m_missing <= 0)
        {
            return std::nullopt; // the end of a frame whose start we didn't see
        }
        m_frame.insert(m_frame.end(), touching.begin(), touching.end());
        m_missing -= contactsInReport > 0 ? contactsInReport : m_missing;
        if (m_missing > 0)
        {
            return std::nullopt;
        }
        m_missing = 0;
        return std::move(m_frame);
    }

    void SwipeTracker::SetFingers(int fingers) noexcept
    {
        m_fingers = fingers;
        m_state   = State::Idle;
        m_opened  = false;
    }

    std::vector<std::string_view> SwipeTracker::Process(const std::vector<TouchContact>& fingers, bool switcherOpen)
    {
        std::vector<std::string_view> commands;
        if (m_fingers == 0)
        {
            return commands;
        }
        const int count = static_cast<int>(fingers.size());
        if (m_state == State::Choosing && count < m_fingers)
        {
            // The first finger up ends it: people don't lift all three at once. Sent even if the
            // switcher isn't open yet, so a quick flick switches; when it's closed it does nothing.
            if (m_opened)
            {
                commands.push_back(CommandIds::Activate);
            }
            m_state = State::Ignored;
        }
        if (count == 0)
        {
            m_state = State::Idle;
            return commands;
        }
        if (m_state == State::Ignored)
        {
            return commands;
        }
        if (count > m_fingers)
        {
            if (m_state == State::Choosing && m_opened)
            {
                commands.push_back(CommandIds::Cancel); // a palm or another finger: not what was meant
            }
            m_state = State::Ignored;
            return commands;
        }
        if (count < m_fingers)
        {
            m_state = State::Idle; // still landing
            return commands;
        }

        double x = 0, y = 0;
        for (const TouchContact& finger : fingers)
        {
            x += finger.x / count;
            y += finger.y / count;
        }
        if (m_state == State::Idle)
        {
            m_state  = State::Down;
            m_opened = false;
            m_x      = x;
            m_y      = y;
            return commands;
        }
        const double dx = x - m_x;
        const double dy = y - m_y;
        if (m_state == State::Down)
        {
            if (std::abs(dx) < kStart && std::abs(dy) < kStart)
            {
                return commands;
            }
            if (std::abs(dy) > std::abs(dx))
            {
                if (dy < 0 && !switcherOpen)
                {
                    commands.push_back(CommandIds::OpenSticky);
                }
                else if (dy > 0 && switcherOpen)
                {
                    commands.push_back(CommandIds::Cancel);
                }
                m_state = State::Ignored;
                return commands;
            }
            m_state = State::Choosing;
            if (!switcherOpen)
            {
                commands.push_back(CommandIds::OpenSticky);
                m_opened = true;
                m_x      = x;
                m_y      = y;
                return commands;
            }
        }
        while (x - m_x >= kStep)
        {
            commands.push_back(CommandIds::Next);
            m_x += kStep;
        }
        while (m_x - x >= kStep)
        {
            commands.push_back(CommandIds::Previous);
            m_x -= kStep;
        }
        while (y - m_y >= kRow)
        {
            commands.push_back(CommandIds::Down);
            m_y += kRow;
        }
        while (m_y - y >= kRow)
        {
            commands.push_back(CommandIds::Up);
            m_y -= kRow;
        }
        return commands;
    }

    std::string_view GamepadNavigator::Direction() const noexcept
    {
        if (m_last.x != 0)
        {
            return m_last.x < 0 ? CommandIds::Left : CommandIds::Right;
        }
        if (m_last.y != 0)
        {
            return m_last.y < 0 ? CommandIds::Up : CommandIds::Down;
        }
        return {};
    }

    std::vector<std::string_view> GamepadNavigator::Process(const GamepadState& state, bool switcherOpen,
                                                            Clock::time_point now)
    {
        std::vector<std::string_view> commands;
        if (state == m_last)
        {
            return commands; // some controllers report all the time
        }
        const GamepadState before   = m_last;
        const std::uint32_t pressed = state.buttons & ~before.buttons;
        m_last                      = state;
        if (m_waitRelease && state.buttons == 0)
        {
            m_waitRelease = false;
        }

        constexpr std::uint32_t kOpen = GamepadState::View | GamepadState::Menu;
        if (!m_waitRelease && (state.buttons & kOpen) == kOpen && (pressed & kOpen) != 0)
        {
            m_waitRelease = true;
            m_repeat.reset();
            commands.push_back(switcherOpen ? CommandIds::Cancel : CommandIds::OpenSticky);
            return commands;
        }
        if (!switcherOpen)
        {
            m_repeat.reset();
            return commands;
        }
        if (state.x != before.x || state.y != before.y)
        {
            m_repeat.reset();
            if (const auto direction = Direction(); !direction.empty())
            {
                commands.push_back(direction);
                m_repeat = now + kRepeatDelay;
            }
        }
        if (m_waitRelease)
        {
            return commands;
        }
        struct Binding
        {
            std::uint32_t button;
            std::string_view command;
        };
        static constexpr Binding kBindings[] = {
            {GamepadState::Left, CommandIds::Previous},    {GamepadState::Right, CommandIds::Next},
            {GamepadState::West, CommandIds::CloseWindow}, {GamepadState::North, CommandIds::Peek},
            {GamepadState::South, CommandIds::Activate},   {GamepadState::East, CommandIds::Cancel},
        };
        for (const Binding& binding : kBindings)
        {
            if (pressed & binding.button)
            {
                commands.push_back(binding.command);
            }
        }
        return commands;
    }

    std::vector<std::string_view> GamepadNavigator::Tick(bool switcherOpen, Clock::time_point now)
    {
        std::vector<std::string_view> commands;
        if (!m_repeat || now < *m_repeat)
        {
            return commands;
        }
        m_repeat.reset();
        if (const auto direction = Direction(); switcherOpen && !direction.empty())
        {
            commands.push_back(direction);
            m_repeat = now + kRepeatEvery;
        }
        return commands;
    }
}

#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

namespace AltTabPlus::Input
{
    // Touchpad, touch screen and game controller: every decision, pure.
    // The answers are command ids (Commands.h) for the engine to run in order, so gestures do
    // nothing a shortcut couldn't. DeviceInput feeds them from raw input.

    // One finger on a touchpad or touch screen, in millimetres from the top left.
    struct TouchContact
    {
        std::uint32_t id = 0;
        double x = 0, y = 0;
    };

    // Puts frames together: a device may send one frame's fingers over several reports, where only
    // the first says how many there are (Windows Precision Touchpad, "hybrid" reporting).
    class TouchFrames
    {
    public:
        // One report: the contact count it carries (0 = more of the last frame), the contacts in
        // it that touch, and how many it holds in all, lifted ones included. Returns the fingers
        // down once the frame is complete.
        std::optional<std::vector<TouchContact>> Add(int contactCount, const std::vector<TouchContact>& touching,
                                                     int contactsInReport);

    private:
        int m_missing = 0; // contacts of this frame still to come
        std::vector<TouchContact> m_frame;
    };

    // A swipe with a fixed number of fingers:
    //  - sideways opens the switcher on the previous window; going on moves the selection, a step
    //    per kStep, up and down between rows; letting go switches. If the switcher was open
    //    already, it only moves the selection.
    //  - up opens the switcher and leaves it open; down closes it.
    // Another number of fingers, or fingers that land one after the other, is left alone.
    class SwipeTracker
    {
    public:
        static constexpr double kStart = 8;  // mm before a swipe counts
        static constexpr double kStep  = 12; // mm per window
        static constexpr double kRow   = 16; // mm per row

        void SetFingers(int fingers) noexcept;
        int Fingers() const noexcept { return m_fingers; }
        std::vector<std::string_view> Process(const std::vector<TouchContact>& fingers, bool switcherOpen);

    private:
        enum class State : std::uint8_t
        {
            Idle,
            Down,     // the right number of fingers, not moved far yet
            Choosing, // moving the selection
            Ignored,  // wait until every finger is up
        };
        int m_fingers = 0; // 0 = off
        State m_state = State::Idle;
        bool m_opened = false; // this swipe opened the switcher: letting go switches
        double m_x = 0, m_y = 0;
    };

    // A game controller's state, whatever its make.
    struct GamepadState
    {
        enum Button : std::uint32_t
        {
            South = 1 << 0, // A, or Cross
            East  = 1 << 1, // B, or Circle
            West  = 1 << 2, // X, or Square
            North = 1 << 3, // Y, or Triangle
            Left  = 1 << 4, // the shoulder buttons
            Right = 1 << 5,
            View  = 1 << 6, // Back, View, Share or Create
            Menu  = 1 << 7, // Start, Menu or Options
        };
        std::uint32_t buttons = 0;
        int x = 0, y = 0; // direction of the D-pad or left stick: -1, 0 or 1 (y down)
        bool operator==(const GamepadState&) const = default;
    };

    // View and Menu together open the switcher, or close it. While it's open: the D-pad or stick
    // moves (and repeats while held), the shoulders go back and forward, A switches, B closes, X
    // closes the window and Y peeks at it. Nothing else while it's closed: games own the controller.
    class GamepadNavigator
    {
    public:
        using Clock = std::chrono::steady_clock;
        static constexpr std::chrono::milliseconds kRepeatDelay{400};
        static constexpr std::chrono::milliseconds kRepeatEvery{130};

        std::vector<std::string_view> Process(const GamepadState& state, bool switcherOpen, Clock::time_point now);
        // Call at NextRepeat() (if any) for a direction that's held.
        std::vector<std::string_view> Tick(bool switcherOpen, Clock::time_point now);
        std::optional<Clock::time_point> NextRepeat() const noexcept { return m_repeat; }
        void Reset() noexcept { *this = {}; }

    private:
        std::string_view Direction() const noexcept;

        GamepadState m_last;
        bool m_waitRelease = false; // opened or closed with the buttons still down: they do nothing until up
        std::optional<Clock::time_point> m_repeat;
    };
}

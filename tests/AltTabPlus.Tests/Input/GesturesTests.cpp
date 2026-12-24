#include <gtest/gtest.h>

#include <Windows.h>

#include <hidsdi.h>

#include <vector>

#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Input/Gestures.h"
#include "AltTabPlus.Input/HidDevice.h"

using namespace AltTabPlus::Input;
using namespace std::chrono_literals;

namespace
{
    using Commands = std::vector<std::string_view>;

    // `count` fingers side by side, the first at (x, y) mm.
    std::vector<TouchContact> Fingers(int count, double x, double y)
    {
        std::vector<TouchContact> fingers;
        for (int i = 0; i < count; ++i)
            fingers.push_back({static_cast<std::uint32_t>(i), x + i * 15.0, y});
        return fingers;
    }

    class Swipe : public ::testing::Test
    {
    protected:
        void SetUp() override { tracker.SetFingers(3); }
        Commands Move(int count, double x, double y) { return tracker.Process(Fingers(count, x, y), open); }
        SwipeTracker tracker;
        bool open = false;
    };
}

TEST(TouchFrames, OneReportPerFrameOrOnePerFinger)
{
    TouchFrames frames;
    // Room for five fingers, two reported.
    EXPECT_EQ(frames.Add(2, Fingers(2, 0, 0), 5)->size(), 2u);
    // One finger per report: the first says how many.
    EXPECT_FALSE(frames.Add(3, Fingers(1, 0, 0), 1));
    EXPECT_FALSE(frames.Add(0, Fingers(1, 10, 0), 1));
    EXPECT_EQ(frames.Add(0, Fingers(1, 20, 0), 1)->size(), 3u);
    // A lifted finger is still counted in that frame, but isn't down.
    EXPECT_FALSE(frames.Add(2, Fingers(1, 0, 0), 1));
    EXPECT_EQ(frames.Add(0, {}, 1)->size(), 1u);
    // Joined in the middle of a frame, and a frame cut short by the next.
    EXPECT_FALSE(frames.Add(0, Fingers(1, 0, 0), 1));
    EXPECT_FALSE(frames.Add(3, Fingers(1, 0, 0), 1));
    EXPECT_EQ(frames.Add(1, Fingers(1, 5, 0), 1)->size(), 1u);
}

TEST_F(Swipe, SidewaysOpensChoosesAndSwitches)
{
    EXPECT_TRUE(Move(1, 20, 20).empty()); // fingers land one by one
    EXPECT_TRUE(Move(3, 20, 20).empty());
    EXPECT_TRUE(Move(3, 24, 20).empty()) << "not far enough yet";
    EXPECT_EQ(Move(3, 29, 20), Commands{CommandIds::OpenSticky});
    open = true;
    EXPECT_TRUE(Move(3, 35, 20).empty());
    EXPECT_EQ(Move(3, 42, 20), Commands{CommandIds::Next});
    EXPECT_EQ(Move(3, 66, 20), (Commands{CommandIds::Next, CommandIds::Next}));
    EXPECT_EQ(Move(3, 53, 20), Commands{CommandIds::Previous});
    EXPECT_EQ(Move(3, 53, 37), Commands{CommandIds::Down});
    EXPECT_EQ(Move(2, 53, 37), Commands{CommandIds::Activate}) << "the first finger up";
    open = false;
    EXPECT_TRUE(Move(3, 90, 37).empty()) << "nothing more until all are up";
    EXPECT_TRUE(Move(0, 0, 0).empty());
}

TEST_F(Swipe, AFlickSwitchesEvenBeforeTheSwitcherIsOpen)
{
    Move(3, 20, 20);
    EXPECT_EQ(Move(3, 10, 20), Commands{CommandIds::OpenSticky});
    EXPECT_EQ(Move(0, 0, 0), Commands{CommandIds::Activate});
}

TEST_F(Swipe, UpLeavesItOpenAndDownCloses)
{
    Move(3, 20, 40);
    EXPECT_EQ(Move(3, 21, 30), Commands{CommandIds::OpenSticky});
    open = true;
    EXPECT_TRUE(Move(3, 60, 10).empty());
    EXPECT_TRUE(Move(0, 0, 0).empty()) << "it stays open";
    // Swiping in the open switcher moves the selection, and letting go doesn't switch.
    Move(3, 20, 20);
    EXPECT_EQ(Move(3, 33, 20), Commands{CommandIds::Next});
    EXPECT_TRUE(Move(0, 0, 0).empty());
    Move(3, 20, 20);
    EXPECT_EQ(Move(3, 20, 30), Commands{CommandIds::Cancel});
}

TEST_F(Swipe, OtherNumbersOfFingersAreLeftAlone)
{
    for (const int count : {1, 2, 4, 5})
    {
        EXPECT_TRUE(Move(count, 20, 20).empty());
        EXPECT_TRUE(Move(count, 80, 20).empty()) << count;
        Move(0, 0, 0);
    }
    // Three on the way to four.
    Move(3, 20, 20);
    Move(4, 20, 20);
    EXPECT_TRUE(Move(3, 60, 20).empty());
    Move(0, 0, 0);
    // A fourth while choosing: never mind.
    Move(3, 20, 20);
    Move(3, 40, 20);
    EXPECT_EQ(Move(4, 40, 20), Commands{CommandIds::Cancel});
    tracker.SetFingers(0);
    Move(3, 20, 20);
    EXPECT_TRUE(Move(3, 60, 20).empty()) << "off";
}

TEST(Gamepad, OpensWithTwoButtonsAndLeavesTheRestToGames)
{
    using S = GamepadState;
    GamepadNavigator pad;
    const auto now = GamepadNavigator::Clock::now();
    EXPECT_TRUE(pad.Process({S::South, 1, 0}, false, now).empty());
    EXPECT_FALSE(pad.NextRepeat());
    pad.Process({}, false, now);
    EXPECT_TRUE(pad.Process({S::View}, false, now).empty());
    EXPECT_EQ(pad.Process({S::View | S::Menu}, false, now), Commands{CommandIds::OpenSticky});
    EXPECT_TRUE(pad.Process({S::View | S::Menu | S::South}, true, now).empty()) << "until they're let go";
    EXPECT_TRUE(pad.Process({S::Menu}, true, now).empty());
    EXPECT_TRUE(pad.Process({S::View | S::Menu}, true, now).empty());
    pad.Process({}, true, now);
    EXPECT_EQ(pad.Process({S::South}, true, now), Commands{CommandIds::Activate});
    pad.Process({}, true, now);
    EXPECT_EQ(pad.Process({S::Right}, true, now), Commands{CommandIds::Next});
    EXPECT_EQ(pad.Process({S::Right | S::West}, true, now), Commands{CommandIds::CloseWindow});
    pad.Process({}, true, now);
    EXPECT_EQ(pad.Process({S::View | S::Menu}, true, now), Commands{CommandIds::Cancel});
}

TEST(Gamepad, ADirectionRepeatsWhileHeld)
{
    GamepadNavigator pad;
    const auto now = GamepadNavigator::Clock::now();
    EXPECT_EQ(pad.Process({0, 1, 0}, true, now), Commands{CommandIds::Right});
    EXPECT_TRUE(pad.Process({0, 1, 0}, true, now + 10ms).empty());
    EXPECT_TRUE(pad.Tick(true, now + 100ms).empty());
    ASSERT_TRUE(pad.NextRepeat());
    EXPECT_EQ(*pad.NextRepeat(), now + GamepadNavigator::kRepeatDelay);
    EXPECT_EQ(pad.Tick(true, now + 400ms), Commands{CommandIds::Right});
    EXPECT_EQ(*pad.NextRepeat(), now + 400ms + GamepadNavigator::kRepeatEvery);
    EXPECT_TRUE(pad.Tick(false, now + 2s).empty()) << "closed meanwhile";
    EXPECT_FALSE(pad.NextRepeat());
    pad.Process({0, 0, -1}, true, now + 3s);
    pad.Process({}, true, now + 3s);
    EXPECT_FALSE(pad.NextRepeat()) << "let go";
}

namespace
{
    // Fills in reports the way the device's own descriptor lays them out, as if it had been touched.
    void ReadsBuiltReports(HidDevice& device, HANDLE handle)
    {
        UINT size = 0;
        GetRawInputDeviceInfoW(handle, RIDI_PREPARSEDDATA, nullptr, &size);
        std::vector<BYTE> preparsed(size);
        GetRawInputDeviceInfoW(handle, RIDI_PREPARSEDDATA, preparsed.data(), &size);
        const auto data = reinterpret_cast<PHIDP_PREPARSED_DATA>(preparsed.data());
        HIDP_CAPS caps{};
        ASSERT_EQ(HidP_GetCaps(data, &caps), HIDP_STATUS_SUCCESS);
        USHORT count = caps.NumberInputValueCaps;
        std::vector<HIDP_VALUE_CAPS> values(count);
        ASSERT_EQ(HidP_GetValueCaps(HidP_Input, values.data(), &count, data), HIDP_STATUS_SUCCESS);
        std::vector<char> report(caps.InputReportByteLength);
        std::vector<USHORT> slots;
        for (const auto& value : values)
        {
            if (value.UsagePage == HID_USAGE_PAGE_DIGITIZER && value.NotRange.Usage == 0x54)
                report[0] = static_cast<char>(value.ReportID);
        }
        const auto length = static_cast<ULONG>(report.size());
        LONG width        = 0;
        for (const auto& value : values)
        {
            if (value.UsagePage == HID_USAGE_PAGE_GENERIC && value.NotRange.Usage == HID_USAGE_GENERIC_X &&
                value.ReportID == static_cast<UCHAR>(report[0]))
            {
                slots.push_back(value.LinkCollection);
                width = value.LogicalMax;
            }
        }
        const int fingers = std::min<int>(3, static_cast<int>(slots.size()));
        for (int i = 0; i < fingers; ++i)
        {
            USAGE down[] = {0x42, 0x47};   // tip, confidence
            ULONG two    = i == 2 ? 1 : 2; // the third is a palm: no confidence
            EXPECT_EQ(
                HidP_SetUsages(HidP_Input, HID_USAGE_PAGE_DIGITIZER, slots[i], down, &two, data, report.data(), length),
                HIDP_STATUS_SUCCESS);
            EXPECT_EQ(HidP_SetUsageValue(HidP_Input, HID_USAGE_PAGE_GENERIC, slots[i], HID_USAGE_GENERIC_X,
                                         static_cast<ULONG>(width * i / 2), data, report.data(), length),
                      HIDP_STATUS_SUCCESS);
        }
        EXPECT_EQ(HidP_SetUsageValue(HidP_Input, HID_USAGE_PAGE_DIGITIZER, 0, 0x54, static_cast<ULONG>(fingers), data,
                                     report.data(), length),
                  HIDP_STATUS_SUCCESS);
        const auto touch = device.ReadTouch(reinterpret_cast<const BYTE*>(report.data()), length);
        ASSERT_TRUE(touch);
        EXPECT_EQ(touch->contactCount, fingers);
        ASSERT_EQ(touch->touching.size(), static_cast<std::size_t>(std::min(fingers, 2)));
        EXPECT_NEAR(touch->touching[0].x, 0, 0.1);
        if (fingers >= 2)
        {
            std::cout << "[ info ] half its width is " << touch->touching[1].x << " mm\n";
            EXPECT_GT(touch->touching[1].x, 20);
            EXPECT_LT(touch->touching[1].x, 120);
        }
    }
}

// Reads the descriptors of this PC's real devices; nothing is sent or changed.
TEST(HidDeviceIntegration, ReadsTheTouchpadsHere)
{
    UINT count = 0;
    GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST));
    std::vector<RAWINPUTDEVICELIST> devices(count);
    count = GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST));
    ASSERT_NE(count, static_cast<UINT>(-1));
    int read = 0;
    for (UINT i = 0; i < count; ++i)
    {
        const auto device = HidDevice::Open(devices[i].hDevice);
        if (!device)
            continue;
        ++read;
        std::cout << "[ info ] " << device->Describe() << "\n";
        if (device->Type() == HidDevice::Kind::Touchpad)
            ReadsBuiltReports(*device, devices[i].hDevice);
        const std::vector<BYTE> empty(8);
        EXPECT_FALSE(device->ReadTouch(empty.data(), static_cast<DWORD>(empty.size()))) << "not a real report";
    }
    if (read == 0)
        GTEST_SKIP() << "no precision touchpad, touch screen or controller here";
}

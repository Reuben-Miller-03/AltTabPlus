// Integration tests: these install a REAL low-level keyboard hook and drive it with SendInput.
// They are excluded from normal runs; use
// `AltTabPlus.Tests.exe --gtest_filter=InputSystemIntegration.*`.
// Run them on an unlocked desktop and don't type while they run.

#include <gtest/gtest.h>

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

#include "AltTabPlus.Input/InputSystem.h"
#include "AltTabPlus.Input/Keymap.h"

using namespace AltTabPlus::Input;
using namespace std::chrono_literals;

namespace
{
    void SendKey(std::uint8_t vk, bool down)
    {
        INPUT input{};
        input.type       = INPUT_KEYBOARD;
        input.ki.wVk     = vk;
        input.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
        SendInput(1, &input, sizeof(INPUT));
    }

    class InputSystemIntegration : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            RegisterBuiltInCommands(registry);
            keymap = CompiledKeymap::Compile(DefaultWindowsKeymap(), registry);
            InputSystem::Options options;
            options.acceptInjectedInput = true;
            ASSERT_TRUE(input.Start(options, keymap.Global(), [this] { ++notifications; }));
        }

        void TearDown() override
        {
            // Never leave a modifier stuck down, whatever happened.
            for (int vk : {VK_TAB, VK_LSHIFT, VK_LCONTROL, VK_LMENU})
            {
                SendKey(static_cast<std::uint8_t>(vk), false);
            }
            std::this_thread::sleep_for(50ms);
            input.Stop();
        }

        // Collects events until `count` have arrived or the timeout passes.
        std::vector<InputEvent> WaitForEvents(std::size_t count, std::chrono::milliseconds timeout = 2s)
        {
            const auto deadline = std::chrono::steady_clock::now() + timeout;
            while (events.size() < count && std::chrono::steady_clock::now() < deadline)
            {
                while (auto event = input.PopEvent())
                {
                    events.push_back(*event);
                }
                std::this_thread::sleep_for(5ms);
            }
            return events;
        }

        CommandIndex Id(std::string_view id) const { return registry.Find(id).value(); }

        CommandRegistry registry;
        CompiledKeymap keymap;
        InputSystem input;
        std::vector<InputEvent> events;
        std::atomic<int> notifications{0};
    };
}

TEST_F(InputSystemIntegration, HookIsInstalled)
{
    EXPECT_TRUE(input.IsRunning());
    EXPECT_TRUE(input.IsHookInstalled());
    EXPECT_FALSE(input.IsPaused());
}

TEST_F(InputSystemIntegration, AltTabOpensAndAltReleaseCloses)
{
    SendKey(VK_LMENU, true);
    SendKey(VK_TAB, true);
    SendKey(VK_TAB, false);
    auto received = WaitForEvents(1);
    ASSERT_GE(received.size(), 1u);
    EXPECT_EQ(received[0].type, InputEventType::Command);
    EXPECT_EQ(received[0].command, Id(CommandIds::Open));
    EXPECT_TRUE(input.IsSwitcherOpen());

    SendKey(VK_TAB, true); // while open
    SendKey(VK_TAB, false);
    SendKey(VK_LMENU, false);
    received = WaitForEvents(3);
    ASSERT_EQ(received.size(), 3u);
    EXPECT_EQ(received[1].type, InputEventType::KeyWhileOpen);
    EXPECT_EQ(keymap.LookupWhileOpen(received[1].vk, received[1].modifiers, received[1].anchor), Id(CommandIds::Next));
    EXPECT_EQ(received[2].type, InputEventType::Released);
    EXPECT_FALSE(input.IsSwitcherOpen());
    EXPECT_GE(notifications.load(), 3);
    EXPECT_EQ(input.DroppedEvents(), 0u);
}

TEST_F(InputSystemIntegration, EngineCanCloseTheSwitcher)
{
    SendKey(VK_LCONTROL, true);
    SendKey(VK_LMENU, true);
    SendKey(VK_TAB, true);
    SendKey(VK_TAB, false);
    SendKey(VK_LMENU, false);
    SendKey(VK_LCONTROL, false);
    auto received = WaitForEvents(1);
    ASSERT_GE(received.size(), 1u);
    EXPECT_EQ(received[0].command, Id(CommandIds::OpenSticky));
    std::this_thread::sleep_for(50ms);
    EXPECT_TRUE(input.IsSwitcherOpen()) << "sticky stays open";
    input.SetSwitcherOpen(false);
    EXPECT_FALSE(input.IsSwitcherOpen());
}

TEST_F(InputSystemIntegration, PauseRemovesTheHookAndResumeRestoresIt)
{
    ASSERT_TRUE(input.Pause());
    EXPECT_TRUE(input.IsPaused());
    EXPECT_FALSE(input.IsHookInstalled());
    ASSERT_TRUE(input.Resume());
    EXPECT_FALSE(input.IsPaused());
    EXPECT_TRUE(input.IsHookInstalled());
}

TEST_F(InputSystemIntegration, OnlyOneInstanceAtATime)
{
    InputSystem second;
    EXPECT_FALSE(second.Start({}, keymap.Global(), nullptr));
}

TEST_F(InputSystemIntegration, RecordingCapturesAltTabWithoutOpening)
{
    input.SetRecording(true);
    SendKey(VK_LMENU, true);
    SendKey(VK_TAB, true);
    SendKey(VK_TAB, false);
    SendKey(VK_LMENU, false);
    const auto received = WaitForEvents(2);
    input.SetRecording(false);
    ASSERT_EQ(received.size(), 2u);
    EXPECT_EQ(received[0].type, InputEventType::Recorded);
    EXPECT_EQ(received[0].vk, VK_TAB);
    EXPECT_TRUE(received[0].modifiers.leftAlt);
    EXPECT_EQ(received[1].type, InputEventType::RecordReleased);
    EXPECT_FALSE(input.IsSwitcherOpen()) << "Alt+Tab was recorded, not acted on";
}

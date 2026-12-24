#include <gtest/gtest.h>

#include <Windows.h>
#include <dwmapi.h>

#include "AltTabPlus.WindowModel/Eligibility.h"
#include "WindowModel/FakeWindowSystem.h"

using namespace AltTabPlus::WindowModel;
using AltTabPlus::Tests::FakeWindow;
using AltTabPlus::Tests::FakeWindowSystem;

namespace
{
    class EligibilityTest : public ::testing::Test
    {
    protected:
        Eligibility Check(HWND hwnd) { return CheckEligibility(windows, hwnd, options); }

        FakeWindowSystem windows;
        EligibilityOptions options;
    };
}

TEST_F(EligibilityTest, OrdinaryWindowIsEligible)
{
    EXPECT_EQ(Check(windows.Add({})), Eligibility::Eligible);
}

TEST_F(EligibilityTest, BasicExclusions)
{
    EXPECT_EQ(Check(nullptr), Eligibility::NotAWindow);
    EXPECT_EQ(Check(reinterpret_cast<HWND>(0x9990)), Eligibility::NotAWindow);

    FakeWindow hidden;
    hidden.visible = false;
    EXPECT_EQ(Check(windows.Add(hidden)), Eligibility::NotVisible);

    FakeWindow untitled;
    untitled.title            = L"";
    const HWND untitledWindow = windows.Add(untitled);
    EXPECT_EQ(Check(untitledWindow), Eligibility::Untitled);
    options.includeUntitled = true;
    EXPECT_EQ(Check(untitledWindow), Eligibility::Eligible);
}

TEST_F(EligibilityTest, ChildWindowsAreNotEntries)
{
    const HWND parent = windows.Add({});
    FakeWindow child;
    child.parent = parent;
    EXPECT_EQ(Check(windows.Add(child)), Eligibility::ChildWindow);
}

TEST_F(EligibilityTest, OwnProcessIsExcluded)
{
    FakeWindow ours;
    ours.pid             = 4242;
    options.ownProcessId = 4242;
    EXPECT_EQ(Check(windows.Add(ours)), Eligibility::OwnProcess);
}

TEST_F(EligibilityTest, ShellWindowsAreExcluded)
{
    for (const wchar_t* className :
         {L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"Windows.UI.Core.CoreWindow"})
    {
        FakeWindow shell;
        shell.className = className;
        EXPECT_EQ(Check(windows.Add(shell)), Eligibility::ShellWindow) << className;
    }
}

TEST_F(EligibilityTest, CloakedWindowsAreExcludedUnlessOnAnotherDesktopAndAllowed)
{
    FakeWindow appCloaked;
    appCloaked.cloak = DWM_CLOAKED_APP;
    EXPECT_EQ(Check(windows.Add(appCloaked)), Eligibility::Cloaked);

    FakeWindow otherDesktop;
    otherDesktop.cloak     = DWM_CLOAKED_SHELL;
    const HWND otherWindow = windows.Add(otherDesktop);
    EXPECT_EQ(Check(otherWindow), Eligibility::Cloaked);
    options.includeShellCloaked = true;
    EXPECT_EQ(Check(otherWindow), Eligibility::Eligible);
}

TEST_F(EligibilityTest, ToolAndNoActivateWindowsAreExcludedUnlessAppWindow)
{
    FakeWindow tool;
    tool.exStyle = WS_EX_TOOLWINDOW;
    EXPECT_EQ(Check(windows.Add(tool)), Eligibility::ToolWindow);

    FakeWindow noActivate;
    noActivate.exStyle = WS_EX_NOACTIVATE;
    EXPECT_EQ(Check(windows.Add(noActivate)), Eligibility::NoActivate);

    FakeWindow forcedTool;
    forcedTool.exStyle = WS_EX_TOOLWINDOW | WS_EX_APPWINDOW;
    EXPECT_EQ(Check(windows.Add(forcedTool)), Eligibility::Eligible);
}

TEST_F(EligibilityTest, DialogOwnedByVisibleWindowIsCoveredByItsOwner)
{
    const HWND main = windows.Add({});
    FakeWindow dialog;
    dialog.owner          = main;
    const HWND dialogHwnd = windows.Add(dialog);
    EXPECT_EQ(Check(main), Eligibility::Eligible);
    EXPECT_EQ(Check(dialogHwnd), Eligibility::OwnedByVisibleWindow);
}

TEST_F(EligibilityTest, WindowOwnedByHiddenOwnerIsShown)
{
    // e.g. Delphi/WinForms apps whose main window is owned by a hidden application window.
    FakeWindow hiddenOwner;
    hiddenOwner.visible = false;
    const HWND owner    = windows.Add(hiddenOwner);
    FakeWindow main;
    main.owner = owner;
    EXPECT_EQ(Check(windows.Add(main)), Eligibility::Eligible);
}

TEST_F(EligibilityTest, OwnedAppWindowIsShown)
{
    const HWND main = windows.Add({});
    FakeWindow secondary;
    secondary.owner   = main;
    secondary.exStyle = WS_EX_APPWINDOW;
    EXPECT_EQ(Check(windows.Add(secondary)), Eligibility::Eligible);
}

TEST_F(EligibilityTest, ActivationTargetIsTheVisibleLastActivePopup)
{
    const HWND main = windows.Add({});
    FakeWindow dialog;
    dialog.owner          = main;
    const HWND dialogHwnd = windows.Add(dialog);
    EXPECT_EQ(ActivationTarget(windows, main), main) << "no popup yet";

    windows.Get(main).lastActivePopup = dialogHwnd;
    EXPECT_EQ(ActivationTarget(windows, main), dialogHwnd);

    windows.Get(dialogHwnd).visible = false;
    EXPECT_EQ(ActivationTarget(windows, main), main) << "hidden popup";

    windows.Get(dialogHwnd).visible = true;
    windows.Get(dialogHwnd).enabled = false;
    EXPECT_EQ(ActivationTarget(windows, main), main) << "disabled popup";
}

TEST(EligibilityNames, EveryReasonHasAName)
{
    for (int i = 0; i <= static_cast<int>(Eligibility::Untitled); ++i)
    {
        EXPECT_NE(ToString(static_cast<Eligibility>(i)), "unknown") << i;
    }
}

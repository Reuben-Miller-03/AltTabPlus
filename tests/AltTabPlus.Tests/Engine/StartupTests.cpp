#include <gtest/gtest.h>

#include <Windows.h>

#include "AltTabPlus.Engine/Startup.h"

using namespace AltTabPlus::Engine;

namespace
{
    // A throwaway key, never the real Run key.
    class StartupTest : public ::testing::Test
    {
    protected:
        void TearDown() override { RegDeleteTreeW(HKEY_CURRENT_USER, kKey.c_str()); }
        const std::wstring kKey = L"Software\\AltTabPlusTests\\Run" + std::to_wstring(GetCurrentProcessId());
        StartupRegistration registration{kKey, L"AltTabPlus"};
    };
}

TEST_F(StartupTest, EnableDisableRoundTrip)
{
    EXPECT_FALSE(registration.IsEnabled());
    EXPECT_TRUE(registration.Disable()) << "disabling when off is fine";
    const std::filesystem::path exe = L"C:\\Program Files\\AltTab Plus\\AltTabPlus.exe";
    ASSERT_TRUE(registration.Enable(exe));
    EXPECT_TRUE(registration.IsEnabled());
    EXPECT_EQ(registration.Target(), exe) << "quoted in the registry, plain here";
    EXPECT_TRUE(registration.Disable());
    EXPECT_FALSE(registration.IsEnabled());
}

TEST_F(StartupTest, CurrentExecutableIsThisProcess)
{
    EXPECT_EQ(CurrentExecutable().filename(), L"AltTabPlus.Tests.exe");
}

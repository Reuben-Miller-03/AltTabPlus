#include <gtest/gtest.h>

#include "AltTabPlus.Common/SingleInstance.h"

using AltTabPlus::Common::SingleInstance;

namespace
{
    std::wstring TestName()
    {
        return L"Local\\AltTabPlus.Tests.SingleInstance." + std::to_wstring(GetCurrentProcessId());
    }
}

TEST(SingleInstance, SecondHolderIsRefusedUntilTheFirstGoesAway)
{
    {
        SingleInstance first(TestName());
        EXPECT_TRUE(first.Acquired());
        SingleInstance second(TestName());
        EXPECT_FALSE(second.Acquired());
    }
    SingleInstance again(TestName());
    EXPECT_TRUE(again.Acquired());
}

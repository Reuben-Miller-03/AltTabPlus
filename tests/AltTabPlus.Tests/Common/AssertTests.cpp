#include <gtest/gtest.h>

#include <Windows.h>

#include <vector>

#include "AltTabPlus.Common/Assert.h"

using namespace AltTabPlus::Common;

namespace
{
    std::vector<AssertionFailure> g_failures;

    void Capture(const AssertionFailure& failure)
    {
        g_failures.push_back(failure);
    }

    class AssertTest : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            g_failures.clear();
            m_previous = SetAssertionHandler(&Capture);
        }
        void TearDown() override { SetAssertionHandler(m_previous); }

    private:
        AssertionHandler m_previous = nullptr;
    };
}

TEST_F(AssertTest, PassingAssertionReportsNothing)
{
    ATP_ASSERT(1 + 1 == 2);
    ATP_ASSERT_MSG(true, "never shown {}", 1);
    EXPECT_TRUE(g_failures.empty());
}

TEST_F(AssertTest, FailingAssertionReportsExpressionAndLocation)
{
    const int expectedLine = __LINE__ + 1;
    ATP_ASSERT(2 + 2 == 5);
    ASSERT_EQ(g_failures.size(), 1u);
    EXPECT_STREQ(g_failures[0].expression, "2 + 2 == 5");
    EXPECT_TRUE(g_failures[0].message.empty());
    EXPECT_EQ(g_failures[0].location.line(), static_cast<unsigned>(expectedLine));
    EXPECT_NE(std::string(g_failures[0].location.file_name()).find("AssertTests.cpp"), std::string::npos);
}

TEST_F(AssertTest, MessageIsFormatted)
{
    const int count = 3;
    ATP_ASSERT_MSG(count == 0, "expected no windows, found {}", count);
    ASSERT_EQ(g_failures.size(), 1u);
    EXPECT_EQ(g_failures[0].message, "expected no windows, found 3");
}

TEST_F(AssertTest, ExecutionContinuesAfterFailure)
{
    int reached = 0;
    ATP_ASSERT(false);
    reached = 1;
    EXPECT_EQ(reached, 1);
}

TEST_F(AssertTest, VerifyReturnsTheCondition)
{
    EXPECT_TRUE(ATP_VERIFY(true));
    EXPECT_FALSE(ATP_VERIFY(false));
    ASSERT_EQ(g_failures.size(), 1u);
    EXPECT_STREQ(g_failures[0].expression, "false");
}

TEST_F(AssertTest, ConditionIsEvaluatedOnce)
{
    int calls  = 0;
    auto check = [&]
    {
        ++calls;
        return false;
    };
    ATP_ASSERT(check());
    (void)ATP_VERIFY(check());
    EXPECT_EQ(calls, 2);
}

TEST(AssertDefaultHandler, LogsAndContinuesWithoutDebugger)
{
    if (IsDebuggerPresent())
    {
        GTEST_SKIP() << "the default handler breaks into an attached debugger";
    }
    SetAssertionHandler(nullptr);
    ATP_ASSERT_MSG(false, "default handler test");
    SUCCEED();
}

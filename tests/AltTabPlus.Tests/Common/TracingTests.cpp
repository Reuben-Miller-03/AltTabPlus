#include <gtest/gtest.h>

#include "AltTabPlus.Common/Tracing.h"

using namespace AltTabPlus::Common;

namespace
{
    class TracingTest : public ::testing::Test
    {
    protected:
        void TearDown() override { Tracing::Unregister(); }
    };
}

TEST_F(TracingTest, RegisterAndUnregister)
{
    EXPECT_TRUE(Tracing::Register());
    EXPECT_TRUE(Tracing::IsRegistered());
    Tracing::Unregister();
    EXPECT_FALSE(Tracing::IsRegistered());
}

TEST_F(TracingTest, RegisterAndUnregisterAreRepeatable)
{
    EXPECT_TRUE(Tracing::Register());
    EXPECT_TRUE(Tracing::Register());
    Tracing::Unregister();
    Tracing::Unregister();
    EXPECT_TRUE(Tracing::Register());
    EXPECT_TRUE(Tracing::IsRegistered());
}

TEST_F(TracingTest, WritingEventsIsSafeWithOrWithoutRegistration)
{
    // Not registered: writes are no-ops.
    Tracing::WriteDuration("Unregistered", 5);
    ATP_TRACE_EVENT("Custom", TraceLoggingUInt32(3u, "Count"));

    ASSERT_TRUE(Tracing::Register());
    Tracing::WriteDuration("Registered", 5);
    ATP_TRACE_EVENT("Custom", TraceLoggingUInt32(3u, "Count"), TraceLoggingWideString(L"title", "Title"));
    {
        Tracing::ScopedDuration duration("Scope");
    }
    SUCCEED();
}

TEST_F(TracingTest, NotEnabledWithoutATraceSession)
{
    ASSERT_TRUE(Tracing::Register());
    // No session is listening during unit tests (unless someone is recording one).
    if (Tracing::IsEnabled())
    {
        GTEST_SKIP() << "an ETW session is listening to AltTabPlus";
    }
    EXPECT_FALSE(Tracing::IsEnabled());
}

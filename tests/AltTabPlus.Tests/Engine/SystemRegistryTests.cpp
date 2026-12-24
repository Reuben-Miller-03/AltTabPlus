#include <gtest/gtest.h>

#include <stdexcept>
#include <string>
#include <vector>

#include "AltTabPlus.Engine/SystemRegistry.h"

using namespace AltTabPlus::Engine;

namespace
{
    // Records start/stop calls into a shared log.
    class FakeSystem : public ISystem
    {
    public:
        FakeSystem(std::string name, std::vector<std::string>& log, std::vector<std::string_view> dependencies = {})
            : m_name(std::move(name)), m_log(log), m_dependencies(std::move(dependencies))
        {
        }

        std::string_view Name() const override { return m_name; }
        std::vector<std::string_view> Dependencies() const override { return m_dependencies; }
        bool IsRequired() const override { return required; }

        bool Start() override
        {
            m_log.push_back("start " + m_name);
            if (throws)
            {
                throw std::runtime_error("boom");
            }
            return startResult;
        }
        void Stop() override { m_log.push_back("stop " + m_name); }

        bool required    = true;
        bool startResult = true;
        bool throws      = false;

    private:
        std::string m_name;
        std::vector<std::string>& m_log;
        std::vector<std::string_view> m_dependencies;
    };
}

TEST(SystemRegistry, StartsInDependencyOrderAndStopsInReverse)
{
    std::vector<std::string> log;
    FakeSystem switcher("Switcher", log, {"Input", "Windows"});
    FakeSystem windows("Windows", log);
    FakeSystem input("Input", log);
    SystemRegistry registry;
    registry.Add(switcher);
    registry.Add(windows);
    registry.Add(input);

    ASSERT_TRUE(registry.StartAll());
    EXPECT_EQ(log, (std::vector<std::string>{"start Input", "start Windows", "start Switcher"}));
    EXPECT_EQ(registry.StartOrder(), (std::vector<std::string_view>{"Input", "Windows", "Switcher"}));
    EXPECT_EQ(registry.State("Switcher"), SystemState::Running);

    log.clear();
    registry.StopAll();
    EXPECT_EQ(log, (std::vector<std::string>{"stop Switcher", "stop Windows", "stop Input"}));
    EXPECT_EQ(registry.State("Input"), SystemState::Stopped);

    log.clear();
    registry.StopAll();
    EXPECT_TRUE(log.empty()) << "second StopAll does nothing";
}

TEST(SystemRegistry, RequiredFailureStopsWhatAlreadyStarted)
{
    std::vector<std::string> log;
    FakeSystem input("Input", log);
    FakeSystem windows("Windows", log, {"Input"});
    windows.startResult = false;
    FakeSystem switcher("Switcher", log, {"Windows"});
    SystemRegistry registry;
    registry.Add(input);
    registry.Add(windows);
    registry.Add(switcher);

    EXPECT_FALSE(registry.StartAll());
    EXPECT_EQ(log, (std::vector<std::string>{"start Input", "start Windows", "stop Input"}));
    EXPECT_EQ(registry.State("Windows"), SystemState::Failed);
    EXPECT_FALSE(registry.Errors().empty());
}

TEST(SystemRegistry, OptionalFailureSkipsDependentsButNotOthers)
{
    std::vector<std::string> log;
    FakeSystem thumbnails("Thumbnails", log);
    thumbnails.required    = false;
    thumbnails.startResult = false;
    FakeSystem previews("Previews", log, {"Thumbnails"});
    previews.required = false;
    FakeSystem input("Input", log);
    SystemRegistry registry;
    registry.Add(thumbnails);
    registry.Add(previews);
    registry.Add(input);

    EXPECT_TRUE(registry.StartAll());
    EXPECT_EQ(registry.State("Thumbnails"), SystemState::Failed);
    EXPECT_EQ(registry.State("Previews"), SystemState::Skipped);
    EXPECT_EQ(registry.State("Input"), SystemState::Running);
    EXPECT_EQ(log, (std::vector<std::string>{"start Thumbnails", "start Input"})) << "Previews never started";
    EXPECT_EQ(registry.Errors().size(), 2u);
}

TEST(SystemRegistry, RequiredSystemDependingOnFailedOptionalFails)
{
    std::vector<std::string> log;
    FakeSystem optional("Optional", log);
    optional.required    = false;
    optional.startResult = false;
    FakeSystem required("Required", log, {"Optional"});
    SystemRegistry registry;
    registry.Add(optional);
    registry.Add(required);
    EXPECT_FALSE(registry.StartAll());
    EXPECT_EQ(registry.State("Required"), SystemState::Skipped);
}

TEST(SystemRegistry, ThrowingStartCountsAsFailure)
{
    std::vector<std::string> log;
    FakeSystem input("Input", log);
    FakeSystem bad("Bad", log);
    bad.throws = true;
    SystemRegistry registry;
    registry.Add(input);
    registry.Add(bad);
    EXPECT_FALSE(registry.StartAll());
    EXPECT_EQ(registry.State("Bad"), SystemState::Failed);
    EXPECT_NE(registry.Errors().front().find("boom"), std::string::npos);
    EXPECT_EQ(log.back(), "stop Input");
}

TEST(SystemRegistry, RejectsCyclesUnknownDependenciesAndDuplicates)
{
    std::vector<std::string> log;
    {
        FakeSystem a("A", log, {"B"});
        FakeSystem b("B", log, {"A"});
        SystemRegistry registry;
        registry.Add(a);
        registry.Add(b);
        EXPECT_FALSE(registry.StartAll());
        EXPECT_NE(registry.Errors().front().find("cycle"), std::string::npos);
    }
    {
        FakeSystem a("A", log, {"Missing"});
        SystemRegistry registry;
        registry.Add(a);
        EXPECT_FALSE(registry.StartAll());
        EXPECT_NE(registry.Errors().front().find("Missing"), std::string::npos);
    }
    {
        FakeSystem a1("A", log);
        FakeSystem a2("A", log);
        SystemRegistry registry;
        registry.Add(a1);
        registry.Add(a2);
        EXPECT_FALSE(registry.StartAll());
    }
    EXPECT_TRUE(log.empty()) << "nothing starts when the order can't be resolved";
}

TEST(SystemRegistry, DestructorStopsRunningSystems)
{
    std::vector<std::string> log;
    FakeSystem input("Input", log);
    {
        SystemRegistry registry;
        registry.Add(input);
        ASSERT_TRUE(registry.StartAll());
    }
    EXPECT_EQ(log.back(), "stop Input");
}

#include <gtest/gtest.h>

#include <set>
#include <string>

#include "AltTabPlus.Common/Assert.h"
#include "AltTabPlus.Input/Commands.h"

using namespace AltTabPlus::Common;
using namespace AltTabPlus::Input;

namespace
{
    int g_assertions = 0;
    void CountAssertion(const AssertionFailure&)
    {
        ++g_assertions;
    }
}

TEST(CommandRegistry, RegisterAndFind)
{
    CommandRegistry registry;
    const CommandIndex a = registry.Register({"test.a", "A", "", CommandScope::Global, CommandFlags::OpensSwitcher});
    const CommandIndex b = registry.Register({"test.b", "B", "", CommandScope::WhileOpen, CommandFlags::None});
    EXPECT_EQ(a, 0);
    EXPECT_EQ(b, 1);
    EXPECT_EQ(registry.Count(), 2u);
    EXPECT_EQ(registry.Find("test.b"), b);
    EXPECT_FALSE(registry.Find("test.c").has_value());
    EXPECT_EQ(registry.Info(a).displayName, "A");
    EXPECT_TRUE(registry.HasFlag(a, CommandFlags::OpensSwitcher));
    EXPECT_FALSE(registry.HasFlag(b, CommandFlags::OpensSwitcher));
    EXPECT_FALSE(registry.HasFlag(kNoCommand, CommandFlags::None)) << "out of range";
}

TEST(CommandRegistry, RejectsDuplicateAndEmptyIds)
{
    g_assertions  = 0;
    auto previous = SetAssertionHandler(&CountAssertion);
    CommandRegistry registry;
    registry.Register({"dup", "", "", CommandScope::Global, 0});
    EXPECT_EQ(registry.Register({"dup", "", "", CommandScope::Global, 0}), kNoCommand);
    EXPECT_EQ(registry.Register({"", "", "", CommandScope::Global, 0}), kNoCommand);
    EXPECT_EQ(registry.Count(), 1u);
    EXPECT_EQ(g_assertions, 2);
    SetAssertionHandler(previous);
}

TEST(CommandRegistry, ExecuteRunsHandlerWithContext)
{
    CommandRegistry registry;
    const CommandIndex index = registry.Register({"test.run", "", "", CommandScope::WhileOpen, 0});
    CommandContext context;
    context.command = index;
    context.repeat  = true;
    EXPECT_FALSE(registry.Execute(context)) << "no handler yet";

    int calls = 0;
    registry.SetHandler(index,
                        [&](const CommandContext& c)
                        {
                            ++calls;
                            EXPECT_TRUE(c.repeat);
                        });
    EXPECT_TRUE(registry.Execute(context));
    EXPECT_EQ(calls, 1);

    context.command = kNoCommand;
    EXPECT_FALSE(registry.Execute(context));
}

TEST(BuiltInCommands, AllRegisteredWithUniqueIdsAndNames)
{
    CommandRegistry registry;
    RegisterBuiltInCommands(registry);
    EXPECT_GE(registry.Count(), 30u);
    std::set<std::string> ids;
    for (CommandIndex i = 0; i < registry.Count(); ++i)
    {
        const auto& info = registry.Info(i);
        EXPECT_TRUE(ids.insert(info.id).second) << info.id;
        EXPECT_FALSE(info.displayName.empty()) << info.id;
        EXPECT_FALSE(info.description.empty()) << info.id;
    }
}

TEST(BuiltInCommands, OpeningCommandsAreGlobalAndFlagged)
{
    CommandRegistry registry;
    RegisterBuiltInCommands(registry);
    for (auto id : {CommandIds::Open, CommandIds::OpenReverse, CommandIds::OpenCurrentApp, CommandIds::OpenSticky})
    {
        const auto index = registry.Find(id);
        ASSERT_TRUE(index.has_value()) << id;
        EXPECT_EQ(registry.Info(*index).scope, CommandScope::Global) << id;
        EXPECT_TRUE(registry.HasFlag(*index, CommandFlags::OpensSwitcher)) << id;
    }
    EXPECT_TRUE(registry.HasFlag(*registry.Find(CommandIds::OpenSticky), CommandFlags::Sticky));
    EXPECT_FALSE(registry.HasFlag(*registry.Find(CommandIds::Open), CommandFlags::Sticky));
    EXPECT_EQ(registry.Info(*registry.Find(CommandIds::CloseWindow)).scope, CommandScope::WhileOpen);
    for (int n = 1; n <= 9; ++n)
    {
        EXPECT_TRUE(registry.Find(SelectIndexId(n)).has_value()) << n;
    }
}

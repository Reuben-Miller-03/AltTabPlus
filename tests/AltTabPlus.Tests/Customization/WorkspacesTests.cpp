#include <gtest/gtest.h>

#include "AltTabPlus.Customization/Workspaces.h"

using namespace AltTabPlus::Customization;
using AltTabPlus::Settings::Json;
using AltTabPlus::Settings::ValidationIssue;

TEST(Workspaces, ReadsWindows)
{
    const auto json = Json::parse(R"({
        "version": 1,
        "workspaces": [
            {"name": "work", "displayName": "Work", "windows": [
                {"app": "C:\\Windows\\notepad.exe", "title": "notes.txt", "x": -1920, "y": 10, "width": 800,
                 "height": 600, "state": "maximized"},
                {"app": "Microsoft.WindowsCalculator_8wekyb3d8bbwe!App", "x": 0, "y": 0, "width": 300, "height": 500}
            ]}
        ]})");
    std::vector<ValidationIssue> issues;
    const auto document = ParseWorkspaces(json, &issues);
    EXPECT_TRUE(issues.empty());
    ASSERT_EQ(document.workspaces.size(), 1u);
    const auto* work = document.Find("work");
    ASSERT_NE(work, nullptr);
    EXPECT_EQ(work->displayName, "Work");
    ASSERT_EQ(work->windows.size(), 2u);
    EXPECT_EQ(work->windows[0].x, -1920);
    EXPECT_EQ(work->windows[0].state, "maximized");
    EXPECT_EQ(work->windows[0].title, "notes.txt");
    EXPECT_EQ(work->windows[1].state, "normal");
}

TEST(Workspaces, SkipsBadWindowsAndNames)
{
    const auto json = Json::parse(R"({"workspaces": [
        {"name": "a", "windows": [{"x": 1, "y": 1, "width": 10, "height": 10}, {"app": "x.exe", "x": 0, "y": 0},
                                   {"app": "y.exe", "x": 0, "y": 0, "width": 5, "height": 5, "state": "huge"}]},
        {"name": "a"}, {"name": "no:colons"}, 3]})");
    std::vector<ValidationIssue> issues;
    const auto document = ParseWorkspaces(json, &issues);
    ASSERT_EQ(document.workspaces.size(), 1u);
    ASSERT_EQ(document.workspaces[0].windows.size(), 1u);
    EXPECT_EQ(document.workspaces[0].windows[0].app, "y.exe");
    EXPECT_EQ(document.workspaces[0].windows[0].state, "normal");
    EXPECT_GE(issues.size(), 5u);
}

TEST(Workspaces, RoundTripsThroughJson)
{
    WorkspacesDocument document;
    Workspace workspace;
    workspace.name        = "home";
    workspace.displayName = "At home";
    WorkspaceWindow window;
    window.app          = "C:\\Apps\\code.exe";
    window.title        = "project";
    window.x            = 10;
    window.y            = 20;
    window.width        = 1000;
    window.height       = 700;
    window.state        = "minimized";
    workspace.windows   = {window};
    document.workspaces = {workspace};
    std::vector<ValidationIssue> issues;
    EXPECT_EQ(ParseWorkspaces(WorkspacesToJson(document), &issues).workspaces, document.workspaces);
    EXPECT_TRUE(issues.empty());
}

TEST(Workspaces, UnusedNamesCountUp)
{
    WorkspacesDocument document;
    EXPECT_EQ(document.UnusedName(), "workspace-1");
    document.workspaces.push_back({"workspace-1", "", {}});
    document.workspaces.push_back({"workspace-3", "", {}});
    EXPECT_EQ(document.UnusedName(), "workspace-2");
}

TEST(Workspaces, SchemaDescribesWindows)
{
    const auto schema = WorkspacesJsonSchema();
    const auto text   = schema.dump();
    EXPECT_NE(text.find("\"workspaces\""), std::string::npos);
    EXPECT_NE(text.find("\"maximized\""), std::string::npos);
}

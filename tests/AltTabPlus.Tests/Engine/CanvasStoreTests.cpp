#include <gtest/gtest.h>

#include <fstream>

#include "AltTabPlus.Engine/CanvasStore.h"
#include "TestHelpers.h"

using namespace AltTabPlus::Engine;
using AltTabPlus::Customization::Rect;
using AltTabPlus::Tests::TempDirectory;

TEST(CanvasStore, RemembersPositionsAcrossRuns)
{
    TempDirectory folder;
    const auto file = folder.Path() / "canvas.json";
    {
        CanvasStore store(file);
        EXPECT_FALSE(store.Get(L"C:\\app.exe"));
        store.Set(L"C:\\app.exe", {0.1, 0.2, 0.3, 0.4});
        store.Set(L"Microsoft.WindowsTerminal_8wekyb3d8bbwe!App", {0.5, 0.5, 0.25, 0.25});
    }
    CanvasStore reloaded(file);
    EXPECT_EQ(reloaded.Size(), 2u);
    EXPECT_EQ(reloaded.Get(L"C:\\app.exe"), (Rect{0.1, 0.2, 0.3, 0.4}));
    reloaded.Clear();
    EXPECT_EQ(CanvasStore(file).Size(), 0u);
}

TEST(CanvasStore, KeepsRectanglesOnTheCanvas)
{
    CanvasStore store;
    store.Set(L"app", {0.9, -0.5, 0.5, 2.0});
    const auto rect = store.Get(L"app").value();
    EXPECT_DOUBLE_EQ(rect.width, 0.5);
    EXPECT_DOUBLE_EQ(rect.height, 1.0);
    EXPECT_DOUBLE_EQ(rect.x, 0.5);
    EXPECT_DOUBLE_EQ(rect.y, 0.0);
}

TEST(CanvasStore, BrokenFileStartsEmpty)
{
    TempDirectory folder;
    const auto file = folder.Path() / "canvas.json";
    std::ofstream(file) << "{ broken";
    EXPECT_EQ(CanvasStore(file).Size(), 0u);
}

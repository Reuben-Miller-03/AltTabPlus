#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>

#include "AltTabPlus.Customization/Layout.h"

namespace AltTabPlus::Engine
{
    // Where the user put each app on the Canvas layout: one rectangle per
    // app, as fractions (0..1) of the canvas, so it survives monitor and DPI changes. Saved to a
    // small JSON file next to settings.json. Engine thread only.
    class CanvasStore
    {
    public:
        CanvasStore() = default; // in memory only
        explicit CanvasStore(std::filesystem::path file);

        std::optional<Customization::Rect> Get(const std::wstring& appKey) const;
        void Set(const std::wstring& appKey, Customization::Rect fraction); // saves
        void Clear();                                                       // saves
        std::size_t Size() const noexcept { return m_positions.size(); }

    private:
        void Save() const;

        std::filesystem::path m_file;
        std::map<std::wstring, Customization::Rect> m_positions;
    };
}

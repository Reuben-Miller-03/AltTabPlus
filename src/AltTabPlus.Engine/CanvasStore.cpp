#include "CanvasStore.h"

#include <algorithm>

#include "AltTabPlus.Common/Log.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Settings/Json.h"

namespace AltTabPlus::Engine
{
    namespace
    {
        double Fraction(const Settings::Json& json, const char* key)
        {
            const auto found = json.find(key);
            return found != json.end() && found->is_number() ? std::clamp(found->get<double>(), 0.0, 1.0) : 0.0;
        }
    }

    CanvasStore::CanvasStore(std::filesystem::path file) : m_file(std::move(file))
    {
        const auto text = Settings::ReadTextFile(m_file);
        if (!text)
        {
            return; // nothing arranged yet
        }
        const auto parsed = Settings::ParseJson(*text);
        if (!parsed || !parsed.value->is_object() || !parsed.value->contains("positions"))
        {
            ATP_LOG_WARN("canvas.json can't be read; starting with an empty canvas");
            return;
        }
        for (const auto& [key, value] : (*parsed.value)["positions"].items())
        {
            if (!value.is_object())
                continue;
            const Customization::Rect rect{Fraction(value, "x"), Fraction(value, "y"), Fraction(value, "width"),
                                           Fraction(value, "height")};
            if (rect.width > 0 && rect.height > 0)
                m_positions[Common::ToUtf16(key)] = rect;
        }
    }

    std::optional<Customization::Rect> CanvasStore::Get(const std::wstring& appKey) const
    {
        const auto found = m_positions.find(appKey);
        return found == m_positions.end() ? std::nullopt : std::optional<Customization::Rect>(found->second);
    }

    void CanvasStore::Set(const std::wstring& appKey, Customization::Rect fraction)
    {
        fraction.width      = std::clamp(fraction.width, 0.01, 1.0);
        fraction.height     = std::clamp(fraction.height, 0.01, 1.0);
        fraction.x          = std::clamp(fraction.x, 0.0, 1.0 - fraction.width);
        fraction.y          = std::clamp(fraction.y, 0.0, 1.0 - fraction.height);
        m_positions[appKey] = fraction;
        Save();
    }

    void CanvasStore::Clear()
    {
        m_positions.clear();
        Save();
    }

    void CanvasStore::Save() const
    {
        if (m_file.empty())
        {
            return;
        }
        Settings::Json positions = Settings::Json::object();
        for (const auto& [key, rect] : m_positions)
        {
            positions[Common::ToUtf8(key)] = {
                {"x", rect.x}, {"y", rect.y}, {"width", rect.width}, {"height", rect.height}};
        }
        const Settings::Json document = {{"version", 1}, {"positions", positions}};
        std::error_code error;
        std::filesystem::create_directories(m_file.parent_path(), error);
        if (!Settings::WriteTextFileAtomic(m_file, Settings::DumpJson(document)))
        {
            ATP_LOG_WARN("Couldn't save canvas.json");
        }
    }
}

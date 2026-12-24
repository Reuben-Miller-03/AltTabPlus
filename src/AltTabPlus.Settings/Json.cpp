#include "Json.h"

#include <Windows.h>

#include <fstream>
#include <sstream>

namespace AltTabPlus::Settings
{
    JsonParseResult ParseJson(std::string_view text)
    {
        JsonParseResult result;
        try
        {
            result.value = Json::parse(text.begin(), text.end(), nullptr, /*allow_exceptions*/ true,
                                       /*ignore_comments*/ true);
        }
        catch (const Json::parse_error& e)
        {
            // e.byte is the 1-based offset just past the problem; turn it into line/column.
            const std::size_t offset = e.byte == 0 ? 0 : std::min<std::size_t>(e.byte - 1, text.size());
            result.line              = 1;
            result.column            = 1;
            for (std::size_t i = 0; i < offset; ++i)
            {
                if (text[i] == '\n')
                {
                    ++result.line;
                    result.column = 1;
                }
                else
                {
                    ++result.column;
                }
            }
            // nlohmann messages start with "[json.exception.parse_error.101] parse error at line …: ".
            std::string message = e.what();
            if (const auto colon = message.find(": "); colon != std::string::npos)
            {
                message = message.substr(colon + 2);
            }
            result.error =
                "Line " + std::to_string(result.line) + ", column " + std::to_string(result.column) + ": " + message;
        }
        catch (const Json::exception& e)
        {
            // Not a syntax error but still unreadable, e.g. a number too big for a double ("1e400").
            result.value.reset();
            result.error = e.what();
            if (const auto bracket = result.error.find("] "); bracket != std::string::npos)
                result.error = result.error.substr(bracket + 2);
        }
        return result;
    }

    std::string DumpJson(const Json& value)
    {
        return value.dump(2) + "\n";
    }

    std::optional<std::string> ReadTextFile(const std::filesystem::path& path)
    {
        std::ifstream stream(path, std::ios::binary);
        if (!stream)
        {
            return std::nullopt;
        }
        std::ostringstream contents;
        contents << stream.rdbuf();
        std::string text = contents.str();
        // Skip a UTF-8 byte order mark (Notepad adds one).
        if (text.size() >= 3 && static_cast<unsigned char>(text[0]) == 0xEF &&
            static_cast<unsigned char>(text[1]) == 0xBB && static_cast<unsigned char>(text[2]) == 0xBF)
        {
            text.erase(0, 3);
        }
        return text;
    }

    bool WriteTextFileAtomic(const std::filesystem::path& path, std::string_view text, std::string* error)
    {
        std::error_code ec;
        std::filesystem::create_directories(path.parent_path(), ec);
        const std::filesystem::path temporary = path.wstring() + L".tmp";
        {
            std::ofstream stream(temporary, std::ios::binary | std::ios::trunc);
            if (!stream)
            {
                if (error)
                {
                    *error = "Could not create " + temporary.string();
                }
                return false;
            }
            stream.write(text.data(), static_cast<std::streamsize>(text.size()));
            if (!stream.flush())
            {
                if (error)
                {
                    *error = "Could not write " + temporary.string();
                }
                return false;
            }
        }
        if (!MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        {
            if (error)
            {
                *error = "Could not replace " + path.string() + " (error " + std::to_string(GetLastError()) + ")";
            }
            std::filesystem::remove(temporary, ec);
            return false;
        }
        return true;
    }

    Json MergeJson(const Json& base, const Json& overlay)
    {
        if (!base.is_object() || !overlay.is_object())
        {
            return overlay;
        }
        Json merged = base;
        for (auto it = overlay.begin(); it != overlay.end(); ++it)
        {
            if (merged.contains(it.key()))
            {
                merged[it.key()] = MergeJson(merged[it.key()], it.value());
            }
            else
            {
                merged[it.key()] = it.value();
            }
        }
        return merged;
    }

    std::string KeyToPointer(std::string_view dottedKey)
    {
        std::string pointer = "/";
        for (char c : dottedKey)
        {
            pointer += c == '.' ? '/' : c;
        }
        return pointer;
    }
}

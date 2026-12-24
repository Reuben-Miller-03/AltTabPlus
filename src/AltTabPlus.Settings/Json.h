#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

#include <nlohmann/json.hpp>

namespace AltTabPlus::Settings
{
    // Ordered so files keep the key order people wrote them in.
    using Json = nlohmann::ordered_json;

    struct JsonParseResult
    {
        std::optional<Json> value;
        std::string error; // set on failure
        int line   = 0;    // 1-based position of the problem, 0 if unknown
        int column = 0;

        explicit operator bool() const noexcept { return value.has_value(); }
    };

    // Parses JSON, allowing // and /* */ comments (hand-edited files often have them).
    // On failure reports the line and column of the problem.
    JsonParseResult ParseJson(std::string_view text);

    // Pretty-printed with 2-space indents and a trailing newline.
    std::string DumpJson(const Json& value);

    // Whole-file UTF-8 read; nothing if the file doesn't exist or can't be read.
    std::optional<std::string> ReadTextFile(const std::filesystem::path& path);

    // Writes via a temporary file and an atomic rename, so a crash mid-write never leaves a
    // half-written file behind.
    bool WriteTextFileAtomic(const std::filesystem::path& path, std::string_view text, std::string* error = nullptr);

    // "appearance.theme" -> "/appearance/theme" (JSON pointer used in error messages).
    std::string KeyToPointer(std::string_view dottedKey);

    // `overlay` on top of `base`: objects merge key by key (recursively); anything else in
    // `overlay` replaces the base value. Used for "basedOn" inheritance.
    Json MergeJson(const Json& base, const Json& overlay);
}

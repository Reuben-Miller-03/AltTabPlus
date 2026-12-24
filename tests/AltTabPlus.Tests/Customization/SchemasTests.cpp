#include <gtest/gtest.h>

#include <cstdlib>
#include <filesystem>
#include <regex>

#include "AltTabPlus.Customization/BuiltIns.h"
#include "AltTabPlus.Customization/Schemas.h"
#include "AltTabPlus.Settings/Json.h"

using namespace AltTabPlus;
using namespace AltTabPlus::Customization;
using Settings::Json;

namespace
{
    // Checks `value` against the subset of JSON Schema the generators produce (type, enum,
    // minimum/maximum, exclusiveMinimum, pattern, properties, additionalProperties, required,
    // items, anyOf). Returns the problems, one per line.
    void Validate(const Json& schema, const Json& value, const std::string& path, std::string& problems)
    {
        const auto fail = [&](const std::string& message) { problems += path + ": " + message + "\n"; };
        if (auto anyOf = schema.find("anyOf"); anyOf != schema.end())
        {
            bool matched = false;
            for (const auto& option : *anyOf)
            {
                std::string inner;
                Validate(option, value, path, inner);
                matched |= inner.empty();
            }
            if (!matched)
                fail("matches none of anyOf");
        }
        if (auto type = schema.find("type"); type != schema.end())
        {
            const std::string t = type->get<std::string>();
            const bool ok       = (t == "object" && value.is_object()) || (t == "array" && value.is_array()) ||
                                  (t == "string" && value.is_string()) || (t == "boolean" && value.is_boolean()) ||
                                  (t == "number" && value.is_number()) || (t == "integer" && value.is_number_integer());
            if (!ok)
            {
                fail("should be " + t);
                return;
            }
        }
        if (auto values = schema.find("enum"); values != schema.end())
        {
            if (std::find(values->begin(), values->end(), value) == values->end())
                fail(value.dump() + " isn't one of the allowed values");
        }
        if (value.is_number())
        {
            const double number = value.get<double>();
            if (schema.contains("minimum") && number < schema["minimum"].get<double>())
                fail("below minimum");
            if (schema.contains("maximum") && number > schema["maximum"].get<double>())
                fail("above maximum");
            if (schema.contains("exclusiveMinimum") && number <= schema["exclusiveMinimum"].get<double>())
                fail("not above exclusiveMinimum");
        }
        if (value.is_string() && schema.contains("pattern"))
        {
            if (!std::regex_search(value.get<std::string>(), std::regex(schema["pattern"].get<std::string>())))
                fail("doesn't match pattern");
        }
        if (value.is_object())
        {
            const Json properties = schema.value("properties", Json::object());
            for (auto it = value.begin(); it != value.end(); ++it)
            {
                if (properties.contains(it.key()))
                    Validate(properties[it.key()], it.value(), path + "/" + it.key(), problems);
                else if (auto extra = schema.find("additionalProperties"); extra != schema.end())
                {
                    if (extra->is_boolean() && !extra->get<bool>())
                        fail("unknown property \"" + it.key() + "\"");
                    else if (extra->is_object())
                        Validate(*extra, it.value(), path + "/" + it.key(), problems);
                }
            }
            for (const auto& required : schema.value("required", Json::array()))
            {
                if (!value.contains(required.get<std::string>()))
                    fail("missing " + required.get<std::string>());
            }
        }
        if (value.is_array() && schema.contains("items"))
        {
            for (std::size_t i = 0; i < value.size(); ++i)
                Validate(schema["items"], value[i], path + "/" + std::to_string(i), problems);
        }
    }

    std::string Check(const Json& schema, const Json& value)
    {
        std::string problems;
        Validate(schema, value, "", problems);
        return problems;
    }

    class SchemasTest : public ::testing::Test
    {
    protected:
        void SetUp() override
        {
            Settings::RegisterCoreSettings(settings);
            Input::RegisterBuiltInCommands(commands);
            for (auto& file : AllSchemas(settings, commands))
                schemas[file.fileName] = std::move(file.schema);
        }

        static Json Parse(std::string_view text)
        {
            auto parsed = Settings::ParseJson(text);
            EXPECT_TRUE(parsed.value.has_value());
            return parsed.value ? *parsed.value : Json();
        }

        Settings::SettingsRegistry settings;
        Input::CommandRegistry commands;
        std::map<std::string, Json> schemas;
    };
}

TEST_F(SchemasTest, EveryBuiltInMatchesItsSchema)
{
    for (const auto& file : BuiltInThemes())
        EXPECT_EQ(Check(schemas["theme.schema.json"], Parse(file.json)), "") << "theme " << file.name;
    for (const auto& file : BuiltInLayouts())
        EXPECT_EQ(Check(schemas["layout.schema.json"], Parse(file.json)), "") << "layout " << file.name;
    for (const auto& file : BuiltInKeymaps())
        EXPECT_EQ(Check(schemas["keymap.schema.json"], Parse(file.json)), "") << "keymap " << file.name;
}

TEST_F(SchemasTest, SchemasCatchMistakesTheLoadersReport)
{
    const Json& theme = schemas["theme.schema.json"];
    EXPECT_NE(Check(theme, Json{{"shape", {{"cardRadius", 500}}}}), "") << "out of range";
    EXPECT_NE(Check(theme, Json{{"backdrop", {{"type", "frosted"}}}}), "") << "not an allowed value";
    EXPECT_NE(Check(theme, Json{{"colors", {{"cardBackgrond", "#fff"}}}}), "") << "misspelt colour token";
    EXPECT_NE(Check(theme, Json{{"motion", {{"easing", "bouncy"}}}}), "") << "hand-parsed enum";
    EXPECT_EQ(Check(theme, Json{{"$schema", "../theme.schema.json"}, {"version", 1}, {"mode", "dark"}}), "");

    const Json& layout = schemas["layout.schema.json"];
    EXPECT_EQ(Check(layout, Json{{"placement", {{"maxWidth", "80%"}}}}), "");
    EXPECT_EQ(Check(layout, Json{{"placement", {{"maxWidth", 900}}}}), "");
    EXPECT_NE(Check(layout, Json{{"placement", {{"maxWidth", "wide"}}}}), "");
    EXPECT_NE(Check(layout, Json{{"card", {{"elements", {"icon", "sparkles"}}}}}), "");

    const Json& keymap = schemas["keymap.schema.json"];
    EXPECT_EQ(Check(keymap, Json{{"bindings", {{{"keys", "Alt+Tab"}, {"command", "switcher.open"}}}}}), "");
    EXPECT_NE(Check(keymap, Json{{"bindings", {{{"keys", "Alt+Tab"}, {"command", "switcher.fly"}}}}}), "");
    EXPECT_NE(Check(keymap, Json{{"bindings", {{{"keys", "Alt+Tab"}}}}}), "") << "command is required";
    EXPECT_EQ(Check(keymap, Json{{"bindings", {{{"keys", "Ctrl+Alt+F"}, {"command", "app.focus:C:/x/firefox.exe"}}}}}),
              "");
}

TEST_F(SchemasTest, WritesAndLinksSchemas)
{
    EXPECT_EQ(SchemaLink("theme"), "../theme.schema.json");
    const auto folder = std::filesystem::temp_directory_path() / L"AltTabPlusSchemasTest";
    std::filesystem::remove_all(folder);
    ASSERT_TRUE(WriteSchemas(folder, settings, commands));
    for (const auto& [name, schema] : schemas)
    {
        const auto text = Settings::ReadTextFile(folder / name);
        ASSERT_TRUE(text.has_value()) << name;
        EXPECT_EQ(Parse(*text), schema) << name;
    }
    std::filesystem::remove_all(folder);
}

// The copies in the repository's schemas/ folder are what editors can link to online. Set
// ATP_UPDATE_SCHEMAS=1 and run this test to regenerate them after changing a loader or setting.
TEST_F(SchemasTest, PublishedCopiesAreCurrent)
{
    const auto folder =
        std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path() / L"schemas";
    char* update     = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&update, &size, "ATP_UPDATE_SCHEMAS") == 0 && update)
    {
        free(update);
        ASSERT_TRUE(WriteSchemas(folder, settings, commands));
    }
    for (const auto& [name, schema] : schemas)
    {
        const auto text = Settings::ReadTextFile(folder / name);
        ASSERT_TRUE(text.has_value()) << (folder / name).string() << " is missing; set ATP_UPDATE_SCHEMAS=1";
        EXPECT_EQ(Parse(*text), schema) << name << " is out of date; set ATP_UPDATE_SCHEMAS=1 and rerun";
    }
}

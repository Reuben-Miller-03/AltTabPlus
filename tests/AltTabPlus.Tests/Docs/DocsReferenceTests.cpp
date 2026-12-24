#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

#include "AltTabPlus.Customization/BuiltIns.h"
#include "AltTabPlus.Input/Commands.h"
#include "AltTabPlus.Settings/Json.h"
#include "AltTabPlus.Settings/SettingsEditor.h"
#include "AltTabPlus.Settings/SettingsRegistry.h"

// The docs site's settings and command reference are written by hand (website/docs). These tests
// read those pages and fail when they no longer match the app: a setting or command missing,
// left over, or with the wrong name, type, default, range, choices, place or shortcut. Every
// failure names the file and line and says what to write. Descriptions and choice labels are
// prose and aren't checked.

using namespace AltTabPlus;

namespace
{
    std::filesystem::path RepoRoot()
    {
        return std::filesystem::path(__FILE__).parent_path().parent_path().parent_path().parent_path();
    }

    std::filesystem::path Website()
    {
        return RepoRoot() / L"website";
    }

    // A component in an MDX page: its attributes (a bare attribute such as `more` has no value),
    // where it starts and its line.
    struct Tag
    {
        std::map<std::string, std::optional<std::string>> attributes;
        std::size_t position = 0;
        std::size_t line     = 0;
        std::string error;        // why the attributes couldn't be read
        bool selfClosing = false; // <Setting ... />: no children

        bool Has(const std::string& name) const { return attributes.contains(name); }
        std::string Get(const std::string& name) const
        {
            const auto it = attributes.find(name);
            return it == attributes.end() || !it->second ? std::string() : *it->second;
        }
    };

    // `text` with MDX comments ({/* ... */}), code blocks and `code` blanked out (newlines kept, so
    // positions and line numbers stay right): components named there are examples, not content.
    std::string Prose(std::string text)
    {
        const auto blank = [&](std::size_t from, std::size_t to)
        {
            for (std::size_t i = from; i < to && i < text.size(); ++i)
                if (text[i] != '\n')
                    text[i] = ' ';
        };
        // Blanks from `i` to the end of the next `close` (or of the text), returning where to go on.
        const auto skip = [&](std::size_t i, std::size_t openLength, std::string_view close)
        {
            const auto found = text.find(close, i + openLength);
            const auto end   = found == std::string::npos ? text.size() : found + close.size();
            blank(i, end);
            return end;
        };
        for (std::size_t i = 0; i < text.size();)
        {
            if (text.compare(i, 3, "{/*") == 0)
                i = skip(i, 3, "*/}");
            else if (text.compare(i, 3, "```") == 0)
                i = skip(i, 3, "\n```");
            else if (text[i] == '`')
                i = skip(i, 1, "`");
            else
                ++i;
        }
        return text;
    }

    // Every `<name ...>` in `text`. Values must be quoted ("..." or '...'); a `{...}` expression
    // is reported rather than read, so the tests never guess at what it means.
    std::vector<Tag> FindTags(const std::string& text, const std::string& name)
    {
        std::vector<Tag> tags;
        const std::string open = "<" + name;
        for (std::size_t at = text.find(open); at != std::string::npos; at = text.find(open, at + 1))
        {
            std::size_t i = at + open.size();
            if (i >= text.size() || !(std::isspace(static_cast<unsigned char>(text[i])) || text[i] == '>'))
                continue; // <SettingsPage, <Commands, ...
            Tag tag;
            tag.position = at;
            tag.line     = 1 + static_cast<std::size_t>(std::count(text.begin(), text.begin() + at, '\n'));
            while (i < text.size())
            {
                while (i < text.size() && std::isspace(static_cast<unsigned char>(text[i])))
                    ++i;
                if (i < text.size() && text[i] == '/')
                    tag.selfClosing = true;
                if (i >= text.size() || text[i] == '>' || text[i] == '/')
                    break;
                std::size_t end = i;
                while (end < text.size() && (std::isalnum(static_cast<unsigned char>(text[end])) || text[end] == '-'))
                    ++end;
                if (end == i)
                {
                    tag.error = std::string("unexpected '") + text[i] + "'";
                    break;
                }
                const std::string attribute = text.substr(i, end - i);
                i                           = end;
                if (i < text.size() && text[i] == '=')
                {
                    ++i;
                    const char quote = i < text.size() ? text[i] : '\0';
                    if (quote != '"' && quote != '\'')
                    {
                        tag.error = "`" + attribute + "` isn't a quoted value (write " + attribute + "=\"...\")";
                        break;
                    }
                    const auto close = text.find(quote, i + 1);
                    if (close == std::string::npos)
                    {
                        tag.error = "`" + attribute + "` has no closing quote";
                        break;
                    }
                    tag.attributes[attribute] = text.substr(i + 1, close - i - 1);
                    i                         = close + 1;
                }
                else
                {
                    tag.attributes[attribute] = std::nullopt;
                }
            }
            tags.push_back(std::move(tag));
        }
        return tags;
    }

    std::string Relative(const std::filesystem::path& file)
    {
        return std::filesystem::relative(file, RepoRoot()).generic_string();
    }

    std::string Where(const std::filesystem::path& file, const Tag& tag)
    {
        return Relative(file) + ":" + std::to_string(tag.line);
    }

    // "Backup & sync" -> "backup-sync": a settings page's partial is _partials/settings/<slug>.mdx.
    std::string PageSlug(std::string_view title)
    {
        std::string slug;
        for (const char c : title)
        {
            if (std::isalnum(static_cast<unsigned char>(c)))
                slug += static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            else if (!slug.empty() && slug.back() != '-')
                slug += '-';
        }
        return slug;
    }

    const char* TypeName(Settings::SettingType type)
    {
        using Settings::SettingType;
        switch (type)
        {
        case SettingType::Bool:       return "On/off";
        case SettingType::Int:        return "Whole number";
        case SettingType::Double:     return "Number";
        case SettingType::String:     return "Text";
        case SettingType::Enum:       return "Choice";
        case SettingType::StringList: return "List of text";
        }
        return "";
    }

    std::string Number(double value)
    {
        std::string text = std::to_string(value);
        text.erase(text.find_last_not_of('0') + 1);
        if (!text.empty() && text.back() == '.')
            text.pop_back();
        return text;
    }

    std::optional<double> ParseNumber(const std::string& text)
    {
        if (text == "…")
            return std::nullopt;
        char* end          = nullptr;
        const double value = std::strtod(text.c_str(), &end);
        if (end == text.c_str() || *end != '\0')
            return std::nullopt;
        return value;
    }

    // Where a setting is shown, as the docs describe it.
    struct ShownSetting
    {
        const Settings::SettingDefinition* definition = nullptr;
        std::string page; // the partial's slug
        bool more = false;
        std::string inside; // the parent's display name, or the group's
    };

    std::string DefaultText(const Settings::SettingDefinition& d)
    {
        if (d.type == Settings::SettingType::Enum && d.defaultValue.is_string())
            return d.defaultValue.get<std::string>();
        return d.defaultValue.dump();
    }

    // The tag to write for `s`, for messages.
    std::string ExpectedTag(const ShownSetting& s)
    {
        const auto& d    = *s.definition;
        const auto value = DefaultText(d);
        std::string tag =
            "<Setting id=\"" + d.key + "\" name=\"" + d.displayName + "\" type=\"" + TypeName(d.type) +
            "\" default=" + (value.find('"') != std::string::npos ? "'" + value + "'" : "\"" + value + "\"");
        if (d.minimum || d.maximum)
            tag += " range=\"" + (d.minimum ? Number(*d.minimum) : "…") + " to " +
                   (d.maximum ? Number(*d.maximum) : "…") + "\"";
        if (s.more)
            tag += " more";
        if (!s.inside.empty())
            tag += " inside=\"" + s.inside + "\"";
        if (d.requiresRestart)
            tag += " restart";
        return tag + ">";
    }

    std::map<std::string, ShownSetting> ShownSettings(const std::vector<Settings::SettingsPage>& pages)
    {
        std::map<std::string, ShownSetting> shown;
        for (const auto& page : pages)
        {
            const auto slug = PageSlug(page.title);
            const auto add  = [&](const Settings::SettingsPage& p)
            {
                for (const auto* d : p.settings)
                {
                    shown[d->key] = {d, slug, false, d->group}; // a tick box is in its group's card
                    for (const auto* child : p.ChildrenOf(d->key))
                        shown[child->key] = {child, slug, false, d->displayName};
                }
                for (const auto* d : p.advanced)
                    shown[d->key] = {d, slug, true, {}};
            };
            add(page);
            for (const auto& subpage : page.subpages)
                add(subpage);
        }
        return shown;
    }
}

TEST(DocsReference, EverySettingIsDocumentedAsTheAppHasIt)
{
    Settings::SettingsRegistry registry;
    Settings::RegisterCoreSettings(registry);
    const auto shown   = ShownSettings(Settings::BuildPages(registry));
    const auto folder  = Website() / L"docs" / L"_partials" / L"settings";
    const auto partial = [&](const std::string& slug) { return Relative(folder / (slug + ".mdx")); };
    ASSERT_TRUE(std::filesystem::is_directory(folder)) << Relative(folder) << " is missing";

    std::set<std::string> documented;
    for (const auto& entry : std::filesystem::directory_iterator(folder))
    {
        if (entry.path().extension() != L".mdx")
            continue;
        const auto file = entry.path();
        const auto read = Settings::ReadTextFile(file);
        ASSERT_TRUE(read.has_value()) << Relative(file);
        const auto text = std::optional<std::string>(Prose(*read));
        const auto slug = file.stem().string();
        for (const auto& tag : FindTags(*text, "Setting"))
        {
            const auto where = Where(file, tag);
            if (!tag.error.empty())
            {
                ADD_FAILURE() << where << ": <Setting> can't be read: " << tag.error;
                continue;
            }
            const auto id = tag.Get("id");
            const auto it = shown.find(id);
            if (it == shown.end())
            {
                ADD_FAILURE() << where << ": <Setting id=\"" << id
                              << "\"> isn't a setting the app shows (renamed or removed?). Fix the id or delete it.";
                continue;
            }
            if (!documented.insert(id).second)
                ADD_FAILURE() << where << ": " << id << " is documented twice. Keep one.";
            const auto& s = it->second;
            const auto& d = *s.definition;
            if (s.page != slug)
                ADD_FAILURE() << where << ": " << id << " is on the settings window's " << d.category
                              << " page, so it belongs in " << partial(s.page) << ".";
            const auto expect = [&](const char* attribute, const std::string& actual, const std::string& wanted)
            {
                if (actual != wanted)
                    ADD_FAILURE() << where << ": <Setting id=\"" << id << "\"> " << attribute << " is \"" << actual
                                  << "\" but the app's is \"" << wanted << "\". Write: " << ExpectedTag(s);
            };
            expect("name", tag.Get("name"), d.displayName);
            expect("type", tag.Get("type"), TypeName(d.type));
            // A JSON default is compared as JSON (1 and 1.0 are the same); a choice's is its value.
            const auto written = tag.Get("default");
            if (d.type == Settings::SettingType::Enum)
            {
                expect("default", written, DefaultText(d));
            }
            else
            {
                const auto parsed = Settings::ParseJson(written);
                if (!parsed || *parsed.value != d.defaultValue)
                    expect("default", written, DefaultText(d));
            }
            const auto range = tag.Get("range");
            if (d.minimum || d.maximum)
            {
                const auto split = range.find(" to ");
                const bool same  = split != std::string::npos && ParseNumber(range.substr(0, split)) == d.minimum &&
                                   ParseNumber(range.substr(split + 4)) == d.maximum;
                if (!same)
                    expect("range", range,
                           (d.minimum ? Number(*d.minimum) : "…") + " to " + (d.maximum ? Number(*d.maximum) : "…"));
            }
            else if (tag.Has("range"))
            {
                expect("range", range, "");
            }
            expect("more", tag.Has("more") ? "more" : "", s.more ? "more" : "");
            expect("inside", tag.Get("inside"), s.inside);
            expect("restart", tag.Has("restart") ? "restart" : "", d.requiresRestart ? "restart" : "");

            // Its <Choice>s, up to </Setting>: the app's values, in its order.
            const auto close = tag.selfClosing ? tag.position : text->find("</Setting>", tag.position);
            const auto body =
                text->substr(tag.position, close == std::string::npos ? std::string::npos : close - tag.position);
            std::vector<std::string> values;
            for (const auto& choice : FindTags(body, "Choice"))
                values.push_back(choice.Get("value"));
            if (values != d.enumValues)
            {
                std::string wanted;
                for (const auto& v : d.enumValues)
                    wanted += "<Choice value=\"" + v + "\">…</Choice> ";
                ADD_FAILURE() << where << ": <Setting id=\"" << id << "\"> has " << values.size()
                              << " <Choice>s that don't match the app's " << d.enumValues.size()
                              << ". Write, in this order: " << (wanted.empty() ? "no <Choice>s" : wanted);
            }
        }
    }
    for (const auto& [key, s] : shown)
    {
        if (!documented.contains(key))
            ADD_FAILURE() << key << " (\"" << s.definition->displayName << "\") isn't documented. Add to "
                          << partial(s.page) << ", in the order the settings window shows it: " << ExpectedTag(s)
                          << "\n"
                          << s.definition->description << "\n</Setting>";
    }
}

namespace
{
    // Each built-in keymap's bindings: command -> keys, in the file's order.
    std::map<std::string, std::vector<std::pair<std::string, std::string>>> BuiltInBindings()
    {
        std::map<std::string, std::vector<std::pair<std::string, std::string>>> bindings;
        for (const auto& file : Customization::BuiltInKeymaps())
        {
            const auto json = Settings::ParseJson(file.json);
            if (!json)
                continue;
            auto& list = bindings[std::string(file.name)];
            for (const auto& binding : json.value->value("bindings", Settings::Json::array()))
                list.emplace_back(binding.value("keys", ""), binding.value("command", ""));
        }
        return bindings;
    }

    std::vector<std::string> SplitKeys(const std::string& keys)
    {
        std::vector<std::string> list;
        for (std::size_t start = 0; start < keys.size();)
        {
            auto end = keys.find(", ", start);
            if (end == std::string::npos)
                end = keys.size();
            list.push_back(keys.substr(start, end - start));
            start = end + 2;
        }
        return list;
    }
}

TEST(DocsReference, EveryCommandIsDocumentedAsTheAppHasIt)
{
    Input::CommandRegistry commands;
    Input::RegisterBuiltInCommands(commands);
    const auto bindings = BuiltInBindings();
    ASSERT_TRUE(bindings.contains(std::string(Customization::kDefaultKeymap)));
    std::map<std::string, std::vector<std::string>> defaults; // command -> keys
    for (const auto& [keys, command] : bindings.at(std::string(Customization::kDefaultKeymap)))
        defaults[command].push_back(keys);

    const auto file = Website() / L"docs" / L"reference" / L"commands" / L"index.mdx";
    const auto read = Settings::ReadTextFile(file);
    ASSERT_TRUE(read.has_value()) << Relative(file) << " is missing";
    const auto text     = std::optional<std::string>(Prose(*read));
    const auto expected = [&](const Input::CommandInfo& info)
    {
        std::string keys;
        for (const auto& k : defaults[info.id])
            keys += (keys.empty() ? "" : ", ") + k;
        return "<Command id=\"" + info.id + "\" name=\"" + info.displayName + "\" scope=\"" +
               (info.scope == Input::CommandScope::Global ? "global" : "open") + "\"" +
               (keys.empty() ? "" : " keys=\"" + keys + "\"") + ">" + info.description + "</Command>";
    };

    std::set<std::string> documented;
    for (const auto& tag : FindTags(*text, "Command"))
    {
        const auto where = Where(file, tag);
        if (!tag.error.empty())
        {
            ADD_FAILURE() << where << ": <Command> can't be read: " << tag.error;
            continue;
        }
        const auto id    = tag.Get("id");
        const auto index = commands.Find(id);
        if (!index)
        {
            ADD_FAILURE() << where << ": <Command id=\"" << id
                          << "\"> isn't a built-in command (renamed or removed?). Fix the id or delete it.";
            continue;
        }
        if (!documented.insert(id).second)
            ADD_FAILURE() << where << ": " << id << " is documented twice. Keep one.";
        const auto& info  = commands.Info(*index);
        const auto scope  = info.scope == Input::CommandScope::Global ? "global" : "open";
        const auto actual = SplitKeys(tag.Get("keys"));
        if (tag.Get("name") != info.displayName || tag.Get("scope") != scope || actual != defaults[id])
            ADD_FAILURE() << where << ": <Command id=\"" << id
                          << "\"> doesn't match the app (name, scope or the Windows keymap's keys). Write: "
                          << expected(info);
    }
    for (Input::CommandIndex i = 0; i < commands.Count(); ++i)
    {
        const auto& info = commands.Info(i);
        if (!documented.contains(info.id))
            ADD_FAILURE() << info.id << " isn't documented. Add to " << Relative(file) << ", under "
                          << (info.scope == Input::CommandScope::Global ? "\"Anywhere\""
                                                                        : "\"While the switcher is open\"")
                          << ": " << expected(info);
    }
}

TEST(DocsReference, EveryBuiltInKeymapHasItsPage)
{
    Input::CommandRegistry commands;
    Input::RegisterBuiltInCommands(commands);
    for (const auto& [name, list] : BuiltInBindings())
    {
        if (name == Customization::kDefaultKeymap)
            continue; // its shortcuts are in the command reference
        const auto file = Website() / L"docs" / L"reference" / L"commands" / (name + ".mdx");
        const auto read = Settings::ReadTextFile(file);
        if (!read)
        {
            ADD_FAILURE() << "The built-in keymap \"" << name << "\" has no page: add " << Relative(file)
                          << " with a <Binding> per binding it adds.";
            continue;
        }
        std::multiset<std::pair<std::string, std::string>> written;
        for (const auto& tag : FindTags(Prose(*read), "Binding"))
        {
            if (!tag.error.empty())
                ADD_FAILURE() << Where(file, tag) << ": <Binding> can't be read: " << tag.error;
            written.emplace(tag.Get("keys"), tag.Get("command"));
        }
        const std::multiset<std::pair<std::string, std::string>> actual(list.begin(), list.end());
        for (const auto& [keys, command] : actual)
            if (!written.contains({keys, command}))
            {
                const auto index = commands.Find(command);
                ADD_FAILURE() << Relative(file) << " is missing a binding. Add: <Binding keys=\"" << keys
                              << "\" command=\"" << command << "\">"
                              << (index ? commands.Info(*index).displayName : std::string()) << "</Binding>";
            }
        for (const auto& [keys, command] : written)
            if (!actual.contains({keys, command}))
                ADD_FAILURE() << Relative(file) << ": <Binding keys=\"" << keys << "\" command=\"" << command
                              << "\"> isn't in the " << name << " keymap. Delete it or fix it.";
    }
}

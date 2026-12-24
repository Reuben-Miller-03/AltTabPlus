#include "Workspaces.h"

#include <algorithm>
#include <set>
#include <utility>

#include "JsonReader.h"
#include "Presets.h"

namespace AltTabPlus::Customization
{
    using Settings::Json;

    namespace
    {
        constexpr std::size_t kMaxTabs = 200;    // of one window
        constexpr int kLimit           = 100000; // pixels; far beyond any desktop, short of overflow

        void ReadWindow(JsonReader& read, const Json& json, const std::string& path, WorkspaceWindow& window)
        {
            read.CheckKnownKeys(json, path, {"app", "title", "x", "y", "width", "height", "state", "browser", "tabs"});
            read.String(json, "app", path, window.app);
            read.String(json, "title", path, window.title);
            read.Int(json, "x", path, window.x, -kLimit, kLimit);
            read.Int(json, "y", path, window.y, -kLimit, kLimit);
            read.Int(json, "width", path, window.width, 1, kLimit);
            read.Int(json, "height", path, window.height, 1, kLimit);
            std::string state = window.state;
            if (read.Enum(json, "state", path, state,
                          {{"normal", std::string("normal")},
                           {"maximized", std::string("maximized")},
                           {"minimized", std::string("minimized")}}))
                window.state = state;
            read.String(json, "browser", path, window.browser);
            if (read.RecordingSchema())
                read.Describe(path + "/tabs", Json{{"type", "array"}, {"items", {{"type", "string"}}}});
            else if (const auto tabs = json.find("tabs"); tabs != json.end())
            {
                if (!tabs->is_array())
                    read.Error(path + "/tabs", "must be a list of web addresses");
                else
                {
                    for (const auto& tab : *tabs)
                    {
                        if (tab.is_string() && window.tabs.size() < kMaxTabs)
                            window.tabs.push_back(tab.get<std::string>());
                    }
                }
            }
        }

        void ReadWorkspace(JsonReader& read, const Json& json, const std::string& path, Workspace& workspace)
        {
            read.CheckKnownKeys(json, path, {"name", "displayName", "windows"});
            read.Describe(path + "/name", Json{{"pattern", "^[A-Za-z0-9_.-]{1,40}$"}});
            read.String(json, "name", path, workspace.name);
            read.String(json, "displayName", path, workspace.displayName);
            if (read.RecordingSchema())
            {
                Json windowSchema = Json::object();
                JsonReader inner(nullptr, &windowSchema);
                WorkspaceWindow ignored;
                ReadWindow(inner, Json::object(), "", ignored);
                windowSchema["required"] = Json::array({"app", "x", "y", "width", "height"});
                read.Describe(path + "/windows", Json{{"type", "array"}, {"items", windowSchema}});
                return;
            }
            const auto windows = json.find("windows");
            if (windows == json.end())
                return;
            if (!windows->is_array())
            {
                read.Error(path + "/windows", "must be a list of windows");
                return;
            }
            for (std::size_t i = 0; i < windows->size(); ++i)
            {
                const std::string p = path + "/windows/" + std::to_string(i);
                if (!(*windows)[i].is_object())
                {
                    read.Error(p, "must be an object");
                    continue;
                }
                WorkspaceWindow window;
                ReadWindow(read, (*windows)[i], p, window);
                if (window.app.empty() || window.width <= 0 || window.height <= 0)
                {
                    read.Error(p, "needs an app and a size, so it's skipped");
                    continue;
                }
                workspace.windows.push_back(std::move(window));
            }
        }

        WorkspacesDocument ParseWith(const Json& json, JsonReader& read)
        {
            WorkspacesDocument document;
            if (!json.is_object())
            {
                read.Error("", "workspaces.json must be a JSON object");
                return document;
            }
            read.CheckKnownKeys(json, "", {"$schema", "version", "workspaces"});
            if (read.RecordingSchema())
            {
                Json item = Json::object();
                JsonReader inner(nullptr, &item);
                Workspace ignored;
                ReadWorkspace(inner, Json::object(), "", ignored);
                item["required"] = Json::array({"name"});
                read.Describe("/workspaces", Json{{"type", "array"}, {"items", item}});
                return document;
            }
            const auto workspaces = json.find("workspaces");
            if (workspaces == json.end())
                return document;
            if (!workspaces->is_array())
            {
                read.Error("/workspaces", "must be a list of workspaces");
                return document;
            }
            std::set<std::string> names;
            for (std::size_t i = 0; i < workspaces->size(); ++i)
            {
                const std::string path = "/workspaces/" + std::to_string(i);
                if (!(*workspaces)[i].is_object())
                {
                    read.Error(path, "must be an object");
                    continue;
                }
                Workspace workspace;
                ReadWorkspace(read, (*workspaces)[i], path, workspace);
                if (!IsValidPresetName(workspace.name))
                {
                    read.Error(path + "/name", "needs a name of letters, digits, '-', '_' or '.', so it's skipped");
                    continue;
                }
                if (!names.insert(workspace.name).second)
                {
                    read.Error(path + "/name", "\"" + workspace.name + "\" is used twice; this one is skipped");
                    continue;
                }
                document.workspaces.push_back(std::move(workspace));
            }
            return document;
        }
    }

    const Workspace* WorkspacesDocument::Find(std::string_view name) const
    {
        const auto found =
            std::find_if(workspaces.begin(), workspaces.end(), [name](const Workspace& w) { return w.name == name; });
        return found == workspaces.end() ? nullptr : &*found;
    }

    std::string WorkspacesDocument::UnusedName() const
    {
        for (int n = 1;; ++n)
        {
            std::string name = "workspace-" + std::to_string(n);
            if (!Find(name))
                return name;
        }
    }

    WorkspacesDocument ParseWorkspaces(const Json& json, std::vector<Settings::ValidationIssue>* issues)
    {
        JsonReader read(issues);
        return ParseWith(json, read);
    }

    Json WorkspacesJsonSchema()
    {
        Json schema = Json::object();
        JsonReader read(nullptr, &schema);
        ParseWith(Json::object(), read);
        return schema;
    }

    Json WorkspacesToJson(const WorkspacesDocument& document)
    {
        Json json;
        json["$schema"]    = "./workspaces.schema.json";
        json["version"]    = 1;
        json["workspaces"] = Json::array();
        for (const auto& workspace : document.workspaces)
        {
            Json item;
            item["name"] = workspace.name;
            if (!workspace.displayName.empty())
                item["displayName"] = workspace.displayName;
            item["windows"] = Json::array();
            for (const auto& window : workspace.windows)
            {
                Json w;
                w["app"] = window.app;
                if (!window.title.empty())
                    w["title"] = window.title;
                w["x"]      = window.x;
                w["y"]      = window.y;
                w["width"]  = window.width;
                w["height"] = window.height;
                if (window.state != "normal")
                    w["state"] = window.state;
                if (!window.tabs.empty())
                {
                    w["browser"] = window.browser;
                    w["tabs"]    = window.tabs;
                }
                item["windows"].push_back(w);
            }
            json["workspaces"].push_back(item);
        }
        return json;
    }
}

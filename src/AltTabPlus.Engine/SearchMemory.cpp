#include "SearchMemory.h"

#include <algorithm>
#include <cmath>

#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Search/Fold.h"

namespace AltTabPlus::Engine
{
    std::wstring SearchMemory::Normalize(std::wstring_view query)
    {
        std::wstring result;
        bool space = false;
        for (const wchar_t c : Search::FoldText(query, true))
        {
            if (c == L' ' || c == L'\t')
            {
                space = !result.empty();
                continue;
            }
            if (space)
                result.push_back(L' ');
            space = false;
            result.push_back(c);
        }
        return result;
    }

    std::wstring SearchMemory::TitlePattern(std::wstring_view title)
    {
        std::wstring pattern;
        for (const wchar_t c : title)
        {
            if (c < L'0' || c > L'9')
                pattern.push_back(c);
        }
        return pattern;
    }

    void SearchMemory::RememberChoice(std::wstring_view query, std::wstring appKey, std::wstring title)
    {
        std::wstring key = Normalize(query);
        if (key.empty() || appKey.empty())
            return;
        std::erase_if(m_choices, [&](const Choice& c) { return c.query == key; });
        m_choices.insert(m_choices.begin(), Choice{std::move(key), std::move(appKey), std::move(title)});
        if (m_choices.size() > kMaxChoices)
            m_choices.resize(kMaxChoices);
    }

    const SearchMemory::Choice* SearchMemory::ChoiceFor(std::wstring_view query) const
    {
        const std::wstring key = Normalize(query);
        for (const auto& choice : m_choices)
        {
            if (choice.query == key)
                return &choice;
        }
        return nullptr;
    }

    int SearchMemory::Fit(const Choice& choice, std::wstring_view appKey, std::wstring_view title)
    {
        if (choice.appKey != appKey)
            return 0;
        return TitlePattern(choice.title) == TitlePattern(title) ? 2 : 1;
    }

    double SearchMemory::Decay(TimePoint from, TimePoint to)
    {
        if (to <= from)
            return 1.0;
        const double halfLives = std::chrono::duration<double>(to - from) / std::chrono::duration<double>(kHalfLife);
        return std::pow(0.5, halfLives);
    }

    void SearchMemory::NoteActivation(const std::wstring& appKey, TimePoint now)
    {
        if (appKey.empty())
            return;
        auto& usage = m_usage[appKey];
        usage.score = usage.score * Decay(usage.at, now) + 1.0;
        usage.at    = now;
    }

    double SearchMemory::Frequency(const std::wstring& appKey, TimePoint now) const
    {
        const auto found = m_usage.find(appKey);
        if (found == m_usage.end() || now - found->second.at > kForgetAfter)
            return 0.0;
        return found->second.score * Decay(found->second.at, now);
    }

    double SearchMemory::FrequencyWeight(const std::wstring& appKey, TimePoint now, double strength) const
    {
        if (strength <= 0)
            return 1.0;
        const double f = Frequency(appKey, now);
        return 1.0 + strength * f / (f + 5.0); // saturates: 5 recent uses give half the boost
    }

    void SearchMemory::NoteSwitch(const std::wstring& from, const std::wstring& before, const std::wstring& to,
                                  TimePoint now)
    {
        if (from.empty() || to.empty() || from == to)
            return;
        const auto note = [&](const std::wstring& situation)
        {
            if (m_switches.size() >= kMaxSituations && !m_switches.contains(situation))
            {
                // Make room: the situation that hasn't come up for longest goes.
                const auto last = [](const auto& item)
                {
                    TimePoint at{};
                    for (const auto& [app, usage] : item.second)
                        at = std::max(at, usage.at);
                    return at;
                };
                m_switches.erase(std::min_element(m_switches.begin(), m_switches.end(),
                                                  [&](const auto& a, const auto& b) { return last(a) < last(b); }));
            }
            auto& usage = m_switches[situation][to];
            usage.score = usage.score * Decay(usage.at, now) + 1.0;
            usage.at    = now;
        };
        note(from);
        if (!before.empty())
            note(from + L'\n' + before);
    }

    std::wstring SearchMemory::PredictNext(const std::wstring& from, const std::wstring& before, TimePoint now) const
    {
        const auto best = [&](const std::wstring& situation) -> std::wstring
        {
            const auto found = m_switches.find(situation);
            if (found == m_switches.end())
                return {};
            double total = 0, most = 0;
            const std::wstring* app = nullptr;
            for (const auto& [to, usage] : found->second)
            {
                const double score = now - usage.at > kForgetAfter ? 0.0 : usage.score * Decay(usage.at, now);
                total += score;
                if (score > most)
                {
                    most = score;
                    app  = &to;
                }
            }
            // A little slack: three switches a few minutes ago have already decayed slightly.
            return app && total >= kPredictSwitches - 0.1 && most >= kPredictShare * total ? *app : std::wstring();
        };
        std::wstring next = before.empty() ? std::wstring() : best(from + L'\n' + before);
        return next.empty() ? best(from) : next;
    }

    void SearchMemory::Clear()
    {
        m_switches.clear();
        m_choices.clear();
        m_usage.clear();
    }

    Settings::Json SearchMemory::ToJson(TimePoint now) const
    {
        using Common::ToUtf8;
        Settings::Json choices = Settings::Json::array();
        for (const auto& c : m_choices)
            choices.push_back({{"query", ToUtf8(c.query)}, {"app", ToUtf8(c.appKey)}, {"title", ToUtf8(c.title)}});
        Settings::Json usage = Settings::Json::object();
        for (const auto& [app, u] : m_usage)
        {
            if (now - u.at > kForgetAfter)
                continue;
            const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(u.at.time_since_epoch()).count();
            usage[ToUtf8(app)] = {{"score", u.score}, {"at", seconds}};
        }
        Settings::Json switches = Settings::Json::object();
        for (const auto& [situation, next] : m_switches)
        {
            Settings::Json apps = Settings::Json::object();
            for (const auto& [app, u] : next)
            {
                if (now - u.at > kForgetAfter)
                    continue;
                const auto seconds = std::chrono::duration_cast<std::chrono::seconds>(u.at.time_since_epoch()).count();
                apps[ToUtf8(app)]  = {{"score", u.score}, {"at", seconds}};
            }
            if (!apps.empty())
                switches[ToUtf8(situation)] = std::move(apps);
        }
        return {{"version", 1}, {"choices", choices}, {"usage", usage}, {"switches", switches}};
    }

    SearchMemory SearchMemory::FromJson(const Settings::Json& json)
    {
        using Common::ToUtf16;
        SearchMemory memory;
        if (!json.is_object())
            return memory;
        if (const auto choices = json.find("choices"); choices != json.end() && choices->is_array())
        {
            for (const auto& c : *choices)
            {
                if (!c.is_object() || !c.value("query", Settings::Json()).is_string() ||
                    !c.value("app", Settings::Json()).is_string())
                    continue;
                Choice choice{Normalize(ToUtf16(c["query"].get<std::string>())), ToUtf16(c["app"].get<std::string>()),
                              ToUtf16(c.value("title", std::string()))};
                if (choice.query.empty() || choice.appKey.empty() ||
                    std::any_of(memory.m_choices.begin(), memory.m_choices.end(),
                                [&](const Choice& existing) { return existing.query == choice.query; }))
                    continue;
                memory.m_choices.push_back(std::move(choice));
                if (memory.m_choices.size() == kMaxChoices)
                    break;
            }
        }
        const auto readUsage = [](const Settings::Json& object, std::map<std::wstring, Usage>& into)
        {
            for (const auto& [app, u] : object.items())
            {
                if (!u.is_object() || !u.value("score", Settings::Json()).is_number() ||
                    !u.value("at", Settings::Json()).is_number_integer())
                    continue;
                Usage entry;
                entry.score        = std::clamp(u["score"].get<double>(), 0.0, 1e6);
                entry.at           = TimePoint(std::chrono::seconds(u["at"].get<long long>()));
                into[ToUtf16(app)] = entry;
            }
        };
        if (const auto usage = json.find("usage"); usage != json.end() && usage->is_object())
            readUsage(*usage, memory.m_usage);
        if (const auto switches = json.find("switches"); switches != json.end() && switches->is_object())
        {
            for (const auto& [situation, next] : switches->items())
            {
                if (memory.m_switches.size() >= kMaxSituations)
                    break;
                std::map<std::wstring, Usage> apps;
                if (next.is_object())
                    readUsage(next, apps);
                if (!apps.empty())
                    memory.m_switches[ToUtf16(situation)] = std::move(apps);
            }
        }
        return memory;
    }

    SearchMemory SearchMemory::Load(const std::filesystem::path& file)
    {
        const auto text = Settings::ReadTextFile(file);
        if (!text)
            return {};
        const auto parsed = Settings::ParseJson(*text);
        return parsed ? FromJson(*parsed.value) : SearchMemory{};
    }

    bool SearchMemory::Save(const std::filesystem::path& file, TimePoint now) const
    {
        return Settings::WriteTextFileAtomic(file, Settings::DumpJson(ToJson(now)));
    }
}

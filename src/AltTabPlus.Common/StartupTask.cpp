#include "StartupTask.h"

#include <Windows.h>

#include <WtsApi32.h>
#include <comdef.h>
#include <taskschd.h>
#include <wrl/client.h>

#include <vector>

#pragma comment(lib, "taskschd.lib")
#pragma comment(lib, "comsuppw.lib")
#pragma comment(lib, "wtsapi32.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "oleaut32.lib")

namespace AltTabPlus::Common
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        constexpr const wchar_t* kFolder = L"\\AltTabPlus";

        // COM for the length of a call; fine on a thread that already has it.
        struct ComScope
        {
            HRESULT hr = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
            ~ComScope()
            {
                if (SUCCEEDED(hr))
                    CoUninitialize();
            }
        };

        ComPtr<ITaskService> Connect()
        {
            ComPtr<ITaskService> service;
            if (FAILED(CoCreateInstance(CLSID_TaskScheduler, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&service))) ||
                FAILED(service->Connect(_variant_t(), _variant_t(), _variant_t(), _variant_t())))
                return nullptr;
            return service;
        }

        ComPtr<ITaskFolder> Folder(ITaskService* service, bool create)
        {
            ComPtr<ITaskFolder> folder;
            if (!service || SUCCEEDED(service->GetFolder(_bstr_t(kFolder), &folder)) || !create)
                return folder;
            ComPtr<ITaskFolder> root;
            if (SUCCEEDED(service->GetFolder(_bstr_t(L"\\"), &root)))
                root->CreateFolder(_bstr_t(kFolder), _variant_t(L""), &folder);
            return folder;
        }

        ComPtr<IRegisteredTask> Find(const std::wstring& name)
        {
            const auto service = Connect();
            const auto folder  = Folder(service.Get(), false);
            ComPtr<IRegisteredTask> task;
            if (folder)
                folder->GetTask(_bstr_t(name.c_str()), &task);
            return task;
        }

        ComPtr<ITrigger> SignInTrigger(IRegisteredTask* task, ComPtr<ITaskDefinition>& definition)
        {
            ComPtr<ITriggerCollection> triggers;
            ComPtr<ITrigger> trigger;
            if (task && SUCCEEDED(task->get_Definition(&definition)) && SUCCEEDED(definition->get_Triggers(&triggers)))
                triggers->get_Item(1, &trigger); // collections count from 1
            return trigger;
        }

        bool Save(ITaskFolder* folder, const std::wstring& name, ITaskDefinition* definition, const std::wstring& user)
        {
            ComPtr<IRegisteredTask> saved;
            return SUCCEEDED(folder->RegisterTaskDefinition(_bstr_t(name.c_str()), definition, TASK_CREATE_OR_UPDATE,
                                                            _variant_t(user.c_str()), _variant_t(),
                                                            TASK_LOGON_INTERACTIVE_TOKEN, _variant_t(L""), &saved));
        }
    }

    std::wstring StartupTask::SessionUser()
    {
        const auto query = [](WTS_INFO_CLASS what)
        {
            LPWSTR text = nullptr;
            DWORD size  = 0;
            std::wstring value;
            if (WTSQuerySessionInformationW(WTS_CURRENT_SERVER_HANDLE, WTS_CURRENT_SESSION, what, &text, &size))
            {
                value = text;
                WTSFreeMemory(text);
            }
            return value;
        };
        const std::wstring name = query(WTSUserName), domain = query(WTSDomainName);
        return name.empty() ? std::wstring() : domain.empty() ? name : domain + L"\\" + name;
    }

    StartupTask::StartupTask(std::wstring user) : m_user(user.empty() ? SessionUser() : std::move(user))
    {
        m_name = m_user;
        for (wchar_t& c : m_name)
        {
            if (std::wstring_view(L"\\/:*?\"<>|").find(c) != std::wstring_view::npos)
                c = L'-'; // not allowed in a task's name
        }
    }

    bool StartupTask::Register(const std::filesystem::path& exe, bool atSignIn) const
    {
        const ComScope com;
        const auto service = Connect();
        const auto folder  = Folder(service.Get(), true);
        if (!folder || m_user.empty())
            return false;
        ComPtr<ITaskDefinition> definition;
        ComPtr<IRegistrationInfo> about;
        ComPtr<IPrincipal> principal;
        ComPtr<ITaskSettings> settings;
        ComPtr<ITriggerCollection> triggers;
        ComPtr<ITrigger> trigger;
        ComPtr<ILogonTrigger> logon;
        ComPtr<IActionCollection> actions;
        ComPtr<IAction> action;
        ComPtr<IExecAction> start;
        const _bstr_t user(m_user.c_str());
        const bool built =
            SUCCEEDED(service->NewTask(0, &definition)) && SUCCEEDED(definition->get_RegistrationInfo(&about)) &&
            SUCCEEDED(about->put_Description(_bstr_t(L"Starts AltTabPlus as administrator, so Alt+Tab also works "
                                                     L"while an administrator's window is in front."))) &&
            SUCCEEDED(definition->get_Principal(&principal)) && SUCCEEDED(principal->put_UserId(user)) &&
            SUCCEEDED(principal->put_LogonType(TASK_LOGON_INTERACTIVE_TOKEN)) &&
            SUCCEEDED(principal->put_RunLevel(TASK_RUNLEVEL_HIGHEST)) &&
            // The defaults suit maintenance jobs: stop after three days, not on battery, low priority.
            SUCCEEDED(definition->get_Settings(&settings)) &&
            SUCCEEDED(settings->put_ExecutionTimeLimit(_bstr_t(L"PT0S"))) &&
            SUCCEEDED(settings->put_DisallowStartIfOnBatteries(VARIANT_FALSE)) &&
            SUCCEEDED(settings->put_StopIfGoingOnBatteries(VARIANT_FALSE)) &&
            SUCCEEDED(settings->put_AllowDemandStart(VARIANT_TRUE)) && SUCCEEDED(settings->put_Priority(4)) &&
            SUCCEEDED(settings->put_MultipleInstances(TASK_INSTANCES_PARALLEL)) &&
            SUCCEEDED(definition->get_Triggers(&triggers)) &&
            SUCCEEDED(triggers->Create(TASK_TRIGGER_LOGON, &trigger)) && SUCCEEDED(trigger.As(&logon)) &&
            SUCCEEDED(logon->put_UserId(user)) &&
            SUCCEEDED(logon->put_Enabled(atSignIn ? VARIANT_TRUE : VARIANT_FALSE)) &&
            SUCCEEDED(definition->get_Actions(&actions)) && SUCCEEDED(actions->Create(TASK_ACTION_EXEC, &action)) &&
            SUCCEEDED(action.As(&start)) &&
            SUCCEEDED(start->put_Path(_bstr_t((L"\"" + exe.wstring() + L"\"").c_str()))) &&
            SUCCEEDED(start->put_Arguments(_bstr_t(L"$(Arg0)"))) && // what Run passes
            SUCCEEDED(start->put_WorkingDirectory(_bstr_t(exe.parent_path().c_str())));
        return built && Save(folder.Get(), m_name, definition.Get(), m_user);
    }

    std::optional<std::filesystem::path> StartupTask::Target() const
    {
        const ComScope com;
        const auto task = Find(m_name);
        ComPtr<ITaskDefinition> definition;
        ComPtr<IActionCollection> actions;
        ComPtr<IAction> action;
        ComPtr<IExecAction> start;
        BSTR path = nullptr;
        if (!task || FAILED(task->get_Definition(&definition)) || FAILED(definition->get_Actions(&actions)) ||
            FAILED(actions->get_Item(1, &action)) || FAILED(action.As(&start)) || FAILED(start->get_Path(&path)))
            return std::nullopt;
        std::wstring text(path ? path : L"");
        SysFreeString(path);
        std::erase(text, L'"');
        return text;
    }

    bool StartupTask::StartsAtSignIn() const
    {
        const ComScope com;
        const auto task = Find(m_name);
        ComPtr<ITaskDefinition> definition;
        const auto trigger   = SignInTrigger(task.Get(), definition);
        VARIANT_BOOL enabled = VARIANT_FALSE;
        VARIANT_BOOL taskOn  = VARIANT_FALSE;
        return trigger && SUCCEEDED(trigger->get_Enabled(&enabled)) && enabled != VARIANT_FALSE &&
               SUCCEEDED(task->get_Enabled(&taskOn)) && taskOn != VARIANT_FALSE;
    }

    bool StartupTask::SetAtSignIn(bool on) const
    {
        const ComScope com;
        const auto task = Find(m_name);
        ComPtr<ITaskDefinition> definition;
        const auto trigger = SignInTrigger(task.Get(), definition);
        const auto service = Connect();
        const auto folder  = Folder(service.Get(), false);
        return trigger && folder && SUCCEEDED(trigger->put_Enabled(on ? VARIANT_TRUE : VARIANT_FALSE)) &&
               Save(folder.Get(), m_name, definition.Get(), m_user);
    }

    bool StartupTask::Run(const std::wstring& arguments) const
    {
        const ComScope com;
        const auto task = Find(m_name);
        ComPtr<IRunningTask> running;
        return task && SUCCEEDED(task->Run(_variant_t(arguments.c_str()), &running));
    }

    bool StartupTask::Remove() const
    {
        const ComScope com;
        const auto service = Connect();
        const auto folder  = Folder(service.Get(), false);
        return !folder || SUCCEEDED(folder->DeleteTask(_bstr_t(m_name.c_str()), 0)) || !Find(m_name);
    }

    bool StartupTask::RemoveAll()
    {
        const ComScope com;
        const auto service = Connect();
        if (!service)
            return false;
        const auto folder = Folder(service.Get(), false);
        if (!folder)
            return true;
        ComPtr<IRegisteredTaskCollection> tasks;
        LONG count = 0;
        if (FAILED(folder->GetTasks(TASK_ENUM_HIDDEN, &tasks)) || FAILED(tasks->get_Count(&count)))
            return false;
        std::vector<std::wstring> names;
        for (LONG i = 1; i <= count; ++i)
        {
            ComPtr<IRegisteredTask> task;
            BSTR name = nullptr;
            if (SUCCEEDED(tasks->get_Item(_variant_t(i), &task)) && SUCCEEDED(task->get_Name(&name)))
                names.emplace_back(name ? name : L"");
            SysFreeString(name);
        }
        bool ok = true;
        for (const auto& name : names)
            ok = SUCCEEDED(folder->DeleteTask(_bstr_t(name.c_str()), 0)) && ok;
        ComPtr<ITaskFolder> root;
        if (ok && SUCCEEDED(service->GetFolder(_bstr_t(L"\\"), &root)))
            root->DeleteFolder(_bstr_t(kFolder), 0);
        return ok;
    }
}

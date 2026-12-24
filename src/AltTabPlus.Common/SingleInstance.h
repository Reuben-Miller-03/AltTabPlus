#pragma once

#include <Windows.h>

#include <string>

namespace AltTabPlus::Common
{
    // Only one AltTabPlus may run per user session: two keyboard hooks would fight over
    // Alt+Tab. Holds a named mutex for as long as the object lives. The app and the TestBed
    // use the same name, so they exclude each other too.
    class SingleInstance
    {
    public:
        static constexpr const wchar_t* kDefaultName = L"Local\\AltTabPlus.SingleInstance";

        explicit SingleInstance(const std::wstring& name = kDefaultName);
        ~SingleInstance();

        SingleInstance(const SingleInstance&)            = delete;
        SingleInstance& operator=(const SingleInstance&) = delete;

        // False if another instance already holds the lock.
        bool Acquired() const noexcept { return m_acquired; }

    private:
        HANDLE m_mutex  = nullptr;
        bool m_acquired = false;
    };
}

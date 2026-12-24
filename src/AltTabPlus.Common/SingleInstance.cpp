#include "SingleInstance.h"

namespace AltTabPlus::Common
{
    SingleInstance::SingleInstance(const std::wstring& name)
    {
        m_mutex = CreateMutexW(nullptr, TRUE, name.c_str());
        // The same process opening it again also gets ERROR_ALREADY_EXISTS, which is what we want.
        m_acquired = m_mutex != nullptr && GetLastError() != ERROR_ALREADY_EXISTS;
    }

    SingleInstance::~SingleInstance()
    {
        if (m_mutex)
        {
            if (m_acquired)
            {
                ReleaseMutex(m_mutex);
            }
            CloseHandle(m_mutex);
        }
    }
}

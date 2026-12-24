#pragma once

#include <functional>
#include <memory>

namespace AltTabPlus::Engine
{
    class EngineCore;
}

namespace AltTabPlus::UI
{
    // The first-run experience: shown once, the first time the app
    // starts. Three steps: pick a layout and theme (with "Try it", which opens the real switcher
    // with your real windows), learn the main shortcuts, and choose whether to start with
    // Windows. Choices are saved to settings.json as they're made, so closing early keeps them;
    // finishing or closing marks first run as done ("general.firstRunDone"). Built in code with
    // the standard Windows look. UI thread only.
    class FirstRunWindow
    {
    public:
        FirstRunWindow(Engine::EngineCore* engine, std::function<void()> openSettings);
        ~FirstRunWindow();

        // True if first run hasn't been completed yet.
        static bool Needed();
        void Show();

    private:
        struct Ui;
        void ShowStep(int step);
        void Set(const char* key, const char* value);
        void Finish();

        std::unique_ptr<Ui> m_ui;
        Engine::EngineCore* m_engine = nullptr;
        std::function<void()> m_openSettings;
        int m_step = 0;
    };
}

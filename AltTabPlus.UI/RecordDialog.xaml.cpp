#include "pch.h"

#include "RecordDialog.xaml.h"
#if __has_include("RecordDialog.g.cpp")
#include "RecordDialog.g.cpp"
#endif

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"
#include "AltTabPlus.Customization/KeymapEditor.h"
#include "AltTabPlus.Engine/EngineCore.h"
#include "AltTabPlus.Input/KeyText.h"
#include "SettingsUi.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using Windows::Foundation::IInspectable;
namespace Keys = ::AltTabPlus::Input;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::Tr;
using ::AltTabPlus::Common::Localization::Format;

namespace winrt::AltTabPlus_UI::implementation
{
    void RecordDialog::Start(::AltTabPlus::Engine::EngineCore* engine,
                             const ::AltTabPlus::Customization::KeymapEditor& keymap, std::string command,
                             bool replacing)
    {
        m_engine             = engine;
        m_keymap             = &keymap;
        m_command            = std::move(command);
        const auto& registry = keymap.Commands();
        const auto index     = registry.Find(m_command);
        const std::wstring name =
            index ? Tr("command." + registry.Info(*index).id + ".name", ToUtf16(registry.Info(*index).displayName))
                  : ToUtf16(m_command);
        Title(box_value(Format(replacing ? Tr("shortcuts.changeTitle", L"Change the shortcut for “{0}”")
                                         : Tr("shortcuts.recordTitle", L"New shortcut for “{0}”"),
                               {name})));
        if (replacing)
            SecondaryButtonText(Tr("shortcuts.removeThis", L"Remove shortcut"));
        Record();
    }

    void RecordDialog::Stop()
    {
        if (m_engine)
            m_engine->StopRecording();
    }

    std::optional<Keys::KeyChord> RecordDialog::Result(ContentDialogResult result) const
    {
        if ((result == ContentDialogResult::Primary || m_accepted) && m_chord.IsValid())
            return m_chord;
        return std::nullopt;
    }

    void RecordDialog::Record()
    {
        IsPrimaryButtonEnabled(false);
        Prompt().Text(Tr("settings2.pressTheKeysYouWant", L"Press the keys you want to use…"));
        if (!m_engine)
        {
            Prompt().Text(Tr("settings3.recordingNeedsTheSwitcherTo", L"Recording needs the switcher to be running."));
            return;
        }
        // The engine reports on its own thread; show each chord on this one while the dialog lives.
        m_engine->StartRecording(
            [weak = get_weak(), queue = DispatcherQueue()](const Keys::KeyChord& chord, bool finished)
            {
                queue.TryEnqueue(
                    [weak, chord, finished]
                    {
                        if (auto self = weak.get())
                            self->Show(chord, finished);
                    });
            });
    }

    void RecordDialog::Show(const Keys::KeyChord& chord, bool finished)
    {
        if (!m_keymap)
            return;
        m_chord = chord;
        ChordText().Text(Keys::DisplayChord(chord, GetKeyboardLayout(0)));
        Problems().Children().Clear();
        bool error = false;
        for (const auto& problem : m_keymap->Check(chord, m_command))
        {
            TextBlock line;
            line.Style(::AltTabPlus::UI::AppStyle(L"BodyTextBlockStyle"));
            line.Text((problem.error ? L"⛔ " : L"⚠ ") + ToUtf16(problem.message));
            Problems().Children().Append(line);
            error |= problem.error;
        }
        IsPrimaryButtonEnabled(finished && !error);
        if (finished)
        {
            Prompt().Text(error ? Tr("shortcuts.recordChooseOther", L"Choose different keys: click Record again.")
                                : Tr("shortcuts.recordPressEnter", L"Press Enter to save it."));
            Stop();
        }
    }

    void RecordDialog::OnRecordAgain(IInspectable const&, RoutedEventArgs const&)
    {
        Record();
    }

    // Enter saves once a usable shortcut is recorded, wherever the dialog's focus is.
    void RecordDialog::OnDialogKeyDown(IInspectable const&, Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args)
    {
        if (args.Key() == Windows::System::VirtualKey::Enter && IsPrimaryButtonEnabled())
        {
            m_accepted = true;
            args.Handled(true);
            Hide();
        }
    }
}

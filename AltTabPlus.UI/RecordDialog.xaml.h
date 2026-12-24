#pragma once

#include "RecordDialog.g.h"

#include <string>

#include "AltTabPlus.Input/KeyChord.h"
#include "Loc.h"

namespace AltTabPlus::Customization
{
    class KeymapEditor;
}
namespace AltTabPlus::Engine
{
    class EngineCore;
}

namespace winrt::AltTabPlus_UI::implementation
{
    // See RecordDialog.idl and RecordDialog.xaml.
    struct RecordDialog : RecordDialogT<RecordDialog>
    {
        RecordDialog() = default;

        // Starts recording a chord for `command`. `engine` may be null (snapshots, no switcher):
        // the dialog then says recording needs it. Both must outlive the dialog.
        void Start(::AltTabPlus::Engine::EngineCore* engine, const ::AltTabPlus::Customization::KeymapEditor& keymap,
                   std::string command, bool replacing);
        // Ends recording; call once the dialog has closed.
        void Stop();
        // The chord to add: closed with Save or Enter, and usable.
        std::optional<::AltTabPlus::Input::KeyChord> Result(
            Microsoft::UI::Xaml::Controls::ContentDialogResult result) const;

        void OnRecordAgain(Windows::Foundation::IInspectable const&, Microsoft::UI::Xaml::RoutedEventArgs const&);
        void OnDialogKeyDown(Windows::Foundation::IInspectable const&,
                             Microsoft::UI::Xaml::Input::KeyRoutedEventArgs const& args);

    private:
        void Record();
        void Show(const ::AltTabPlus::Input::KeyChord& chord, bool finished);

        ::AltTabPlus::Engine::EngineCore* m_engine                = nullptr;
        const ::AltTabPlus::Customization::KeymapEditor* m_keymap = nullptr;
        std::string m_command;
        ::AltTabPlus::Input::KeyChord m_chord;
        bool m_accepted = false; // Enter pressed with a usable chord
    };
}

namespace winrt::AltTabPlus_UI::factory_implementation
{
    struct RecordDialog : RecordDialogT<RecordDialog, implementation::RecordDialog>
    {
    };
}

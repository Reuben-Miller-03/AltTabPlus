#include "pch.h"

#include "PositionDialog.xaml.h"
#if __has_include("PositionDialog.g.cpp")
#include "PositionDialog.g.cpp"
#endif

#include <algorithm>
#include <cmath>

#include "AltTabPlus.Common/Localization.h"
#include "AltTabPlus.Common/StringConvert.h"

using namespace winrt;
using namespace Microsoft::UI::Xaml;
using namespace Microsoft::UI::Xaml::Controls;
using ::AltTabPlus::Common::ToUtf16;
using ::AltTabPlus::Common::ToUtf8;
using ::AltTabPlus::Common::Tr;
using ::AltTabPlus::Common::Localization::Format;
using Windows::Foundation::IInspectable;
namespace Engine = ::AltTabPlus::Engine;

namespace winrt::AltTabPlus_UI::implementation
{
    void PositionDialog::Load(const Engine::CustomPosition& position, std::vector<std::string> taken, bool isNew)
    {
        m_position = position;
        m_taken    = std::move(taken);
        Title(box_value(isNew ? Tr("positions.new", L"New position") : Tr("positions.editTitle", L"Edit position")));
        NameBox().Text(hstring(ToUtf16(position.name)));
        Show();
        Check();
    }

    Engine::CustomPosition PositionDialog::Result()
    {
        m_position.name = ToUtf8(NameBox().Text());
        return m_position;
    }

    void PositionDialog::Show()
    {
        const double width  = Monitor().Width();
        const double height = Monitor().Height();
        Window().Width(m_position.width * width);
        Window().Height(m_position.height * height);
        Canvas::SetLeft(Window(), m_position.x * width);
        Canvas::SetTop(Window(), m_position.y * height);
        m_showing = true;
        LeftBox().Value(std::round(m_position.x * 100));
        TopBox().Value(std::round(m_position.y * 100));
        WidthBox().Value(std::round(m_position.width * 100));
        HeightBox().Value(std::round(m_position.height * 100));
        m_showing = false;
    }

    // Save works once it has a name of its own that the settings file can hold.
    void PositionDialog::Check()
    {
        const auto position = Engine::ParsePosition(Engine::FormatPosition(Result()));
        std::wstring problem;
        if (std::find(m_taken.begin(), m_taken.end(), m_position.name) != m_taken.end())
            problem = Tr("positions.taken", L"Another position has this name.");
        else if (!position && !m_position.name.empty())
            problem = Tr("positions.badSize", L"It has to fit on the monitor, at least 5% each way.");
        Problem().Text(problem);
        IsPrimaryButtonEnabled(position.has_value() && problem.empty());
    }

    void PositionDialog::OnNameChanged(IInspectable const&, TextChangedEventArgs const&)
    {
        Check();
    }

    void PositionDialog::OnNumber(NumberBox const&, NumberBoxValueChangedEventArgs const&)
    {
        if (m_showing)
            return;
        const auto percent = [](NumberBox const& box, double before)
        { return std::isnan(box.Value()) ? before : box.Value() / 100; };
        m_position.x      = percent(LeftBox(), m_position.x);
        m_position.y      = percent(TopBox(), m_position.y);
        m_position.width  = percent(WidthBox(), m_position.width);
        m_position.height = percent(HeightBox(), m_position.height);
        // Moving it right or down keeps it on the monitor by making it smaller.
        m_position.width  = std::min(m_position.width, 1 - m_position.x);
        m_position.height = std::min(m_position.height, 1 - m_position.y);
        Show();
        Check();
    }

    void PositionDialog::OnDown(IInspectable const&, Input::PointerRoutedEventArgs const& args)
    {
        const auto at = args.GetCurrentPoint(Monitor()).Position();
        m_from        = {static_cast<float>(at.X / Monitor().Width()), static_cast<float>(at.Y / Monitor().Height())};
        m_drawing     = Monitor().CapturePointer(args.Pointer());
        OnMove(nullptr, args);
        args.Handled(true);
    }

    void PositionDialog::OnMove(IInspectable const&, Input::PointerRoutedEventArgs const& args)
    {
        if (!m_drawing)
            return;
        const auto at = args.GetCurrentPoint(Monitor()).Position();
        m_position    = Engine::PositionFromDrag(m_position.name, m_from.X, m_from.Y, at.X / Monitor().Width(),
                                                 at.Y / Monitor().Height());
        Show();
        Check();
    }

    void PositionDialog::OnUp(IInspectable const&, Input::PointerRoutedEventArgs const& args)
    {
        m_drawing = false;
        Monitor().ReleasePointerCapture(args.Pointer());
    }
}

#pragma once

#include <Windows.h>

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

namespace AltTabPlus::Thumbnails
{
    // Last-frame pictures of windows: Windows stops drawing a
    // window once it's minimised, so neither a DWM thumbnail nor a capture can show it then. Like
    // Windows' own Alt+Tab, AltTab+ keeps the last frame it saw instead: a small copy taken when you
    // switch away from a window or start minimising it, kept in memory only (never written to
    // disk), for the most recently used windows.

    // A downscaled picture: premultiplied BGRA, `width * 4` bytes per row.
    struct SnapshotImage
    {
        int width  = 0;
        int height = 0;
        // The window's size when it was captured, in its pixels: the overlay fits the picture the
        // way it fits a live thumbnail of that window (Fit), so one lines up with the other.
        int sourceWidth  = 0;
        int sourceHeight = 0;
        std::vector<std::uint8_t> bgra;
        std::chrono::steady_clock::time_point taken;
    };

    // Shrinks a BGRA picture (rows `pitch` bytes apart) so its longer edge is at most `maxEdge`,
    // averaging each output pixel's area (a box filter). Never enlarges. Pure.
    SnapshotImage Downscale(const std::uint8_t* pixels, int width, int height, int pitch, int maxEdge);

    // Captured windows keep their real alpha (Windows 11's rounded corners are transparent), but
    // some older apps draw with alpha 0 everywhere and would vanish: when almost nothing is
    // opaque, the picture is made fully opaque. Pure.
    void MakeOpaqueIfAlphaIsMissing(SnapshotImage& image);

    // The cache: newest first, at most `capacity` windows; putting a window again moves it to the
    // front. Pure; not thread-safe on its own (WindowSnapshots locks it).
    class SnapshotStore
    {
    public:
        explicit SnapshotStore(std::size_t capacity) : m_capacity(capacity) {}

        void Put(HWND window, std::shared_ptr<const SnapshotImage> image);
        std::shared_ptr<const SnapshotImage> Get(HWND window) const;
        void Forget(HWND window);
        void Clear();
        std::size_t Size() const noexcept { return m_order.size(); }
        std::size_t Bytes() const noexcept;

    private:
        std::size_t m_capacity;
        std::list<HWND> m_order; // most recent first
        std::unordered_map<HWND, std::pair<std::list<HWND>::iterator, std::shared_ptr<const SnapshotImage>>> m_items;
    };

    // Takes one picture of a window (blocking, a few tens of ms at most). Behind an interface so
    // WindowSnapshots is tested without capturing anything.
    class ISnapshotCapturer
    {
    public:
        virtual ~ISnapshotCapturer() = default;
        // nullptr when the window can't be captured (minimised, closed, protected, elevated, …).
        // `full`, when given, gets the same frame in full size.
        virtual std::shared_ptr<const SnapshotImage> Capture(HWND window, int maxEdge, SnapshotImage* full) = 0;
    };

    // Reads the text in a picture (blocking, up to a few hundred ms). One thread.
    class ITextReader
    {
    public:
        virtual ~ITextReader()                                = default;
        virtual std::wstring Read(const SnapshotImage& image) = 0; // empty: none, or it can't
    };
    // Windows' text recognition, on this PC. Reads nothing when no Windows language has it installed.
    std::unique_ptr<ITextReader> MakeOcrTextReader();

    // Windows.Graphics.Capture, one frame per call, without the cursor and (where Windows allows
    // it) without the yellow capture border. Its own Direct3D device; any single thread.
    std::unique_ptr<ISnapshotCapturer> MakeGraphicsCaptureSnapshotter();

    // Requests come from the engine thread (Request never blocks or captures there); pictures
    // are taken on the "Snapshots" thread, one at a time, newest request first; Get is for any
    // thread (the overlay reads it on the UI thread). Idle: the thread sleeps on a condition
    // variable, so no CPU without requests.
    class WindowSnapshots
    {
    public:
        struct Options
        {
            std::size_t capacity = 24;  // windows kept
            int maxEdge          = 480; // pixels, the longer side of a picture
        };

        WindowSnapshots(std::unique_ptr<ISnapshotCapturer> capturer, Options options);
        ~WindowSnapshots();
        WindowSnapshots(const WindowSnapshots&)            = delete;
        WindowSnapshots& operator=(const WindowSnapshots&) = delete;

        void Request(HWND window);
        void Forget(HWND window);
        void Clear();
        // Off: requests are ignored and every picture is dropped (the setting was turned off).
        void SetEnabled(bool enabled);
        // Also read the text in each window as its picture is taken, and hand it to `sink` on the
        // Snapshots thread (setting search.fields.screenText). Null: off. The full-size picture is
        // dropped as soon as it's read.
        using TextSink = std::function<void(HWND window, std::wstring text)>;
        void SetTextReader(std::unique_ptr<ITextReader> reader, TextSink sink);
        bool ReadsText() const;
        // The longer side of pictures taken from now on: layouts that draw them large want more
        // pixels than a minimised window's small card.
        void SetMaxEdge(int pixels);
        // Called on the Snapshots thread after each new picture, under the lock: it must only post
        // a message. Null: nobody. After setting it, the old one is never called again.
        void SetArrived(std::function<void()> arrived);
        std::shared_ptr<const SnapshotImage> Get(HWND window) const;
        // Waits until every request so far has been handled (tests).
        void Flush();

    private:
        void Run();

        std::unique_ptr<ISnapshotCapturer> m_capturer;
        Options m_options;
        mutable std::mutex m_mutex;
        std::condition_variable m_wake;
        std::condition_variable m_idle;
        std::deque<HWND> m_queue;
        bool m_busy    = false;
        bool m_stop    = false;
        bool m_enabled = true;
        // Shared: the thread keeps the one it's using while it's replaced.
        std::shared_ptr<ITextReader> m_reader;
        TextSink m_textSink;
        std::function<void()> m_arrived;
        SnapshotStore m_store;
        std::thread m_thread;
    };
}

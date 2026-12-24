#include "WindowSnapshots.h"

#include <objbase.h>

#include <algorithm>
#include <cmath>

namespace AltTabPlus::Thumbnails
{
    SnapshotImage Downscale(const std::uint8_t* pixels, int width, int height, int pitch, int maxEdge)
    {
        SnapshotImage out;
        if (!pixels || width <= 0 || height <= 0 || maxEdge <= 0)
            return out;
        const double scale = std::min(1.0, static_cast<double>(maxEdge) / std::max(width, height));
        out.width          = std::max(1, static_cast<int>(std::lround(width * scale)));
        out.height         = std::max(1, static_cast<int>(std::lround(height * scale)));
        out.bgra.resize(static_cast<std::size_t>(out.width) * out.height * 4);
        for (int y = 0; y < out.height; ++y)
        {
            const int y0 = y * height / out.height;
            const int y1 = std::max(y0 + 1, (y + 1) * height / out.height);
            for (int x = 0; x < out.width; ++x)
            {
                const int x0         = x * width / out.width;
                const int x1         = std::max(x0 + 1, (x + 1) * width / out.width);
                std::uint32_t sum[4] = {};
                for (int sy = y0; sy < y1; ++sy)
                {
                    const std::uint8_t* row = pixels + static_cast<std::size_t>(sy) * pitch + x0 * 4;
                    for (int sx = x0; sx < x1; ++sx, row += 4)
                    {
                        sum[0] += row[0];
                        sum[1] += row[1];
                        sum[2] += row[2];
                        sum[3] += row[3];
                    }
                }
                const std::uint32_t count = static_cast<std::uint32_t>((y1 - y0) * (x1 - x0));
                std::uint8_t* target      = out.bgra.data() + (static_cast<std::size_t>(y) * out.width + x) * 4;
                for (int c = 0; c < 4; ++c)
                    target[c] = static_cast<std::uint8_t>((sum[c] + count / 2) / count);
            }
        }
        out.sourceWidth  = width;
        out.sourceHeight = height;
        out.taken        = std::chrono::steady_clock::now();
        return out;
    }

    void MakeOpaqueIfAlphaIsMissing(SnapshotImage& image)
    {
        const std::size_t pixels = image.bgra.size() / 4;
        if (pixels == 0)
            return;
        std::size_t clear = 0;
        for (std::size_t i = 3; i < image.bgra.size(); i += 4)
            clear += image.bgra[i] == 0 ? 1 : 0;
        if (clear * 10 < pixels * 9)
            return; // mostly opaque: a real window shape, keep it
        for (std::size_t i = 3; i < image.bgra.size(); i += 4)
            image.bgra[i] = 255;
    }

    void SnapshotStore::Put(HWND window, std::shared_ptr<const SnapshotImage> image)
    {
        Forget(window);
        if (!image || m_capacity == 0)
            return;
        m_order.push_front(window);
        m_items[window] = {m_order.begin(), std::move(image)};
        while (m_order.size() > m_capacity)
        {
            m_items.erase(m_order.back());
            m_order.pop_back();
        }
    }

    std::shared_ptr<const SnapshotImage> SnapshotStore::Get(HWND window) const
    {
        const auto found = m_items.find(window);
        return found == m_items.end() ? nullptr : found->second.second;
    }

    void SnapshotStore::Forget(HWND window)
    {
        const auto found = m_items.find(window);
        if (found == m_items.end())
            return;
        m_order.erase(found->second.first);
        m_items.erase(found);
    }

    void SnapshotStore::Clear()
    {
        m_order.clear();
        m_items.clear();
    }

    std::size_t SnapshotStore::Bytes() const noexcept
    {
        std::size_t bytes = 0;
        for (const auto& [window, item] : m_items)
            bytes += item.second->bgra.size();
        return bytes;
    }

    WindowSnapshots::WindowSnapshots(std::unique_ptr<ISnapshotCapturer> capturer, Options options)
        : m_capturer(std::move(capturer)), m_options(options), m_store(options.capacity)
    {
        m_thread = std::thread([this] { Run(); });
    }

    WindowSnapshots::~WindowSnapshots()
    {
        {
            std::lock_guard lock(m_mutex);
            m_stop = true;
        }
        m_wake.notify_all();
        m_thread.join();
    }

    void WindowSnapshots::Request(HWND window)
    {
        if (!window)
            return;
        {
            std::lock_guard lock(m_mutex);
            if (!m_enabled && !m_reader)
                return;
            // The newest request goes first; an older request for the same window is dropped.
            m_queue.erase(std::remove(m_queue.begin(), m_queue.end(), window), m_queue.end());
            m_queue.push_front(window);
            if (m_queue.size() > m_options.capacity)
                m_queue.pop_back(); // more than are kept: the oldest would be dropped anyway
        }
        m_wake.notify_one();
    }

    void WindowSnapshots::Forget(HWND window)
    {
        std::lock_guard lock(m_mutex);
        m_queue.erase(std::remove(m_queue.begin(), m_queue.end(), window), m_queue.end());
        m_store.Forget(window);
    }

    void WindowSnapshots::Clear()
    {
        std::lock_guard lock(m_mutex);
        m_queue.clear();
        m_store.Clear();
    }

    void WindowSnapshots::SetEnabled(bool enabled)
    {
        std::lock_guard lock(m_mutex);
        m_enabled = enabled;
        if (!enabled)
        {
            if (!m_reader)
                m_queue.clear();
            m_store.Clear();
        }
    }

    void WindowSnapshots::SetTextReader(std::unique_ptr<ITextReader> reader, TextSink sink)
    {
        std::lock_guard lock(m_mutex);
        m_reader   = std::move(reader);
        m_textSink = std::move(sink);
        if (!m_reader && !m_enabled)
            m_queue.clear();
    }

    bool WindowSnapshots::ReadsText() const
    {
        std::lock_guard lock(m_mutex);
        return m_reader != nullptr;
    }

    void WindowSnapshots::SetMaxEdge(int pixels)
    {
        std::lock_guard lock(m_mutex);
        m_options.maxEdge = std::max(1, pixels);
    }

    void WindowSnapshots::SetArrived(std::function<void()> arrived)
    {
        std::lock_guard lock(m_mutex);
        m_arrived = std::move(arrived);
    }

    std::shared_ptr<const SnapshotImage> WindowSnapshots::Get(HWND window) const
    {
        std::lock_guard lock(m_mutex);
        return m_store.Get(window);
    }

    void WindowSnapshots::Flush()
    {
        std::unique_lock lock(m_mutex);
        m_idle.wait(lock, [this] { return m_queue.empty() && !m_busy; });
    }

    void WindowSnapshots::Run()
    {
        SetThreadDescription(GetCurrentThread(), L"Snapshots");
        // Below normal: a picture is never more urgent than the app the user just switched to.
        SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
        const HRESULT com = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        std::unique_lock lock(m_mutex);
        while (true)
        {
            m_wake.wait(lock, [this] { return m_stop || !m_queue.empty(); });
            if (m_stop)
                break;
            const HWND window = m_queue.front();
            m_queue.pop_front();
            m_busy            = true;
            const auto reader = m_reader;
            const auto sink   = m_textSink;
            const int maxEdge = m_options.maxEdge;
            lock.unlock();
            SnapshotImage full;
            std::shared_ptr<const SnapshotImage> image;
            try
            {
                image = m_capturer ? m_capturer->Capture(window, maxEdge, reader ? &full : nullptr) : nullptr;
            }
            catch (...)
            {
                image = nullptr; // a window that went away mid-capture
            }
            lock.lock();
            // A failed capture keeps the older picture: a window that's minimising may no
            // longer be drawn, and the last good frame is still the best one.
            if (image && m_enabled)
            {
                m_store.Put(window, image);
                if (m_arrived)
                    m_arrived();
            }
            if (image && reader && sink)
            {
                // After the picture, which someone may be waiting to see.
                lock.unlock();
                try
                {
                    sink(window, reader->Read(full));
                }
                catch (...)
                {
                    // Out of memory for a huge window: it keeps the text it had.
                }
                lock.lock();
            }
            m_busy = false;
            if (m_queue.empty())
                m_idle.notify_all();
        }
        m_busy = false;
        m_idle.notify_all();
        lock.unlock();
        if (SUCCEEDED(com))
            CoUninitialize();
    }
}

#include "LoadingSpinner.h"

#if JUCE_WINDOWS

#ifndef NOMINMAX
 #define NOMINMAX
#endif
#include <windows.h>
#include <atomic>
#include <mutex>
#include <thread>

struct LoadingSpinner::Impl
{
    std::thread thread;
    HANDLE wake = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    std::mutex lock;               // guards base and centre
    juce::Image base;              // the box without the ring, drawn on the message thread
    POINT centre {};
    float scale = 1.0f;
    std::atomic<int> users { 0 };
    std::atomic<ULONGLONG> hideAt { 0 };
    std::atomic<bool> quit { false };

    ~Impl()
    {
        quit = true;
        SetEvent(wake);
        if (thread.joinable())
            thread.join();
        CloseHandle(wake);
    }

    void run()
    {
        // Layered and transparent: it never takes the focus or a click.
        HWND window = CreateWindowExW(WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
                                      L"STATIC", L"Loopcake loading", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
        bool visible = false;
        while (! quit)
        {
            const bool wanted = users > 0 || GetTickCount64() < hideAt;
            if (wanted)
            {
                draw(window);
                if (! visible)
                    ShowWindow(window, SW_SHOWNOACTIVATE);
            }
            else if (visible)
                ShowWindow(window, SW_HIDE);
            visible = wanted;

            MsgWaitForMultipleObjects(1, &wake, FALSE, visible ? 30 : INFINITE, QS_ALLINPUT);
            MSG m;
            while (PeekMessageW(&m, nullptr, 0, 0, PM_REMOVE))
                DispatchMessageW(&m);
        }
        DestroyWindow(window);
    }

    void draw(HWND window)
    {
        juce::Image frame;
        POINT middle;
        float s;
        {
            const std::lock_guard<std::mutex> guard(lock);
            frame = base.createCopy();
            middle = centre;
            s = scale;
        }
        const int w = frame.getWidth(), h = frame.getHeight();
        {
            juce::Graphics g(frame);
            const float angle = (float) (GetTickCount64() % 900) / 900.0f * juce::MathConstants<float>::twoPi;
            juce::Path ring;
            ring.addCentredArc((float) w * 0.5f, 40.0f * s, 20.0f * s, 20.0f * s, angle, 0.0f, 4.4f, true);
            g.setColour(juce::Colour(0xffff8a3d));
            g.strokePath(ring, juce::PathStrokeType(5.0f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

        BITMAPINFO info {};
        info.bmiHeader = { sizeof(BITMAPINFOHEADER), w, -h, 1, 32, BI_RGB };
        void* pixels = nullptr;
        HDC screen = GetDC(nullptr);
        HDC memory = CreateCompatibleDC(screen);
        if (HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &pixels, nullptr, 0))
        {
            {
                const juce::Image::BitmapData data(frame, juce::Image::BitmapData::readOnly);
                for (int y = 0; y < h; ++y)   // premultiplied BGRA in both
                    memcpy(static_cast<char*>(pixels) + (size_t) y * (size_t) w * 4, data.getLinePointer(y), (size_t) w * 4);
            }
            const auto previous = SelectObject(memory, bitmap);
            POINT position { middle.x - w / 2, middle.y - h / 2 }, origin {};
            SIZE size { w, h };
            BLENDFUNCTION blend { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
            UpdateLayeredWindow(window, screen, &position, &size, memory, &origin, 0, &blend, ULW_ALPHA);
            SelectObject(memory, previous);
            DeleteObject(bitmap);
        }
        DeleteDC(memory);
        ReleaseDC(nullptr, screen);
    }
};

void LoadingSpinner::show(juce::Component& over)
{
    if (muted)
    {
        ++impl->users;   // (balanced by hide)
        return;
    }
    {
        const std::lock_guard<std::mutex> guard(impl->lock);
        RECT r {};
        auto window = static_cast<HWND>(over.getWindowHandle());
        if (window == nullptr || ! IsWindowVisible(window) || ! GetWindowRect(window, &r))
            SystemParametersInfoW(SPI_GETWORKAREA, 0, &r, 0);   // still starting: the middle of the screen
        impl->centre = { (r.left + r.right) / 2, (r.top + r.bottom) / 2 };

        const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay();
        const float scale = display != nullptr ? (float) display->scale : 1.0f;
        if (impl->base.isNull() || scale != impl->scale)
        {
            impl->scale = scale;
            impl->base = juce::Image(juce::Image::ARGB, juce::roundToInt(140.0f * scale), juce::roundToInt(104.0f * scale), true,
                                     juce::SoftwareImageType());
            juce::Graphics g(impl->base);
            g.addTransform(juce::AffineTransform::scale(scale));
            g.setColour(juce::Colour(0xf01e2027));
            g.fillRoundedRectangle(0.0f, 0.0f, 140.0f, 104.0f, 12.0f);
            g.setColour(juce::Colours::white.withAlpha(0.12f));
            g.drawRoundedRectangle(0.5f, 0.5f, 139.0f, 103.0f, 12.0f, 1.0f);
            g.drawEllipse(50.0f, 20.0f, 40.0f, 40.0f, 5.0f);
            g.setColour(juce::Colours::white);
            g.setFont(juce::FontOptions(15.0f));
            g.drawText("Loading...", 0, 70, 140, 24, juce::Justification::centred);
        }
    }
    ++impl->users;
    if (! impl->thread.joinable())
        impl->thread = std::thread([p = impl.get()] { p->run(); });
    SetEvent(impl->wake);
}

void LoadingSpinner::hide()
{
    impl->hideAt = GetTickCount64() + 200;
    --impl->users;
}

#else

struct LoadingSpinner::Impl {};
void LoadingSpinner::show(juce::Component&) {}
void LoadingSpinner::hide() {}

#endif

LoadingSpinner::LoadingSpinner() : impl(std::make_unique<Impl>()) {}
LoadingSpinner::~LoadingSpinner() = default;

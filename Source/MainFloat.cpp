#include "MainComponent.h"

#if JUCE_WINDOWS
 #include <windows.h>
 #include <dwmapi.h>
#endif

void themeTitleBar(juce::Component& window)
{
   #if JUCE_WINDOWS
    if (auto* peer = window.getPeer())
    {
        auto hwnd = (HWND) peer->getNativeHandle();
        const BOOL dark = Palette::lightTheme ? FALSE : TRUE;
        DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
        auto rgb = [](juce::Colour c) { return RGB(c.getRed(), c.getGreen(), c.getBlue()); };
        const COLORREF caption = rgb(Palette::topBar), border = rgb(Palette::control), textCol = rgb(Palette::text);
        DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
        DwmSetWindowAttribute(hwnd, 34 /* DWMWA_BORDER_COLOR */, &border, sizeof(border));
        DwmSetWindowAttribute(hwnd, 36 /* DWMWA_TEXT_COLOR */, &textCol, sizeof(textCol));
    }
   #else
    juce::ignoreUnused(window);
   #endif
}

// The undocked views (instrument list, Sound view, Melodies / Beats) as windows of their own.

// Opens and closes the windows to match what is shown. Deferred: it is called from buttons that sit in those very views.
void MainComponent::syncFloating()
{
    if (floatSyncPending)
        return;
    floatSyncPending = true;
    juce::MessageManager::callAsync([safe = juce::Component::SafePointer<MainComponent>(this)]
    {
        if (safe == nullptr)
            return;
        safe->floatSyncPending = false;
        safe->applyFloating();
    });
}

void MainComponent::applyFloating()
{
    if (! isShowing())   // (still starting up: the windows need the main one to hang on to)
    {
        juce::Timer::callAfterDelay(200, [safe = juce::Component::SafePointer<MainComponent>(this)]
        {
            if (safe != nullptr)
                safe->syncFloating();
        });
        return;
    }
    bool returned = false;
    const auto apply = [&](std::unique_ptr<FloatWindow>& window, bool wanted, juce::Component& view, const juce::String& title,
                           juce::Rectangle<int>& place, int w, int h, std::function<void()> close, std::function<void()> fit)
    {
        if (wanted && window == nullptr)
        {
            const auto* screen = juce::Desktop::getInstance().getDisplays().getDisplayForRect(place);
            if (place.isEmpty() || screen == nullptr || ! screen->userArea.intersects(place.withHeight(30)))
                place = getScreenBounds().withSizeKeepingCentre(w, juce::jmin(h, getHeight() - 80));
            view.setVisible(true);
            window = std::make_unique<FloatWindow>(title, view, *this, floatKeys, place);
           #if JUCE_WINDOWS
            // Owned by the main window: stays above it without covering other programs.
            if (auto* mine = window->getPeer())
                if (auto* theirs = getPeer())
                    SetWindowLongPtr((HWND) mine->getNativeHandle(), GWLP_HWNDPARENT, (LONG_PTR) theirs->getNativeHandle());
           #endif
            themeTitleBar(*window);
            window->onClose = std::move(close);
            window->onResize = fit;
            if (fit)
                fit();
        }
        else if (! wanted && window != nullptr)
        {
            place = window->getBounds();
            window.reset();
            addChildComponent(view);
            view.toBack();
            returned = true;
        }
        else if (window != nullptr)
        {
            window->setName(title);
            view.setVisible(true);
            window->setBackgroundColour(Palette::rowWhite);   // (the theme may have changed)
            themeTitleBar(*window);
            window->repaint();
            if (fit)
                fit();
        }
    };
    apply(listWindow, instrumentDock && ! instrumentDockClosed && listFloat, dock, "Instruments", listPlace, 330, 620,
          [this] { closeInstrumentDock(); }, {});
    apply(soundWindow, soundOpen && soundPinned && soundSide && soundFloat, soundScroll, "Sound", soundPlace, 350, 720,
          [this] { toggleSound(); }, [this] { soundPanel.fitSide(true); });
    apply(melodyWindow, melodiesOpen && melodiesFloat, melodyPanel, melodyPanel.beats ? "Beats" : "Melodies", melodyPlace, 330, 560,
          [this] { showMelodies(false); }, {});
    if (returned)
    {
        melodyPanel.setVisible(melodiesOpen);
        soundScroll.setVisible(soundOpen && soundPinned && soundSide);
        resized();
        repaint();
    }
}

void MainComponent::closeFloating()
{
    for (auto* window : { &listWindow, &soundWindow, &melodyWindow })
        window->reset();
}

// Where the windows are now (or were last): kept in the settings.
juce::Rectangle<int> MainComponent::floatPlace(int which) const
{
    const auto* window = which == 0 ? listWindow.get() : which == 1 ? soundWindow.get() : melodyWindow.get();
    return window != nullptr ? window->getBounds() : which == 0 ? listPlace : which == 1 ? soundPlace : melodyPlace;
}

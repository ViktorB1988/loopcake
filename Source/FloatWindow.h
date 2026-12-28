#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "Palette.h"

// Windows 10/11: the title bar of a window in the colours of the theme instead of the white native one.
void themeTitleBar(juce::Component& window);

// An undocked view as a little window of its own: moved and resized freely, always above the main window (and gone with
// it when that is minimised). The view stays owned by its maker; keys it does not use go on to `keys`.
class FloatWindow : public juce::DocumentWindow
{
public:
    std::function<void()> onClose;    // the x of the window
    std::function<void()> onResize;   // after the view got its new size

    FloatWindow(const juce::String& title, juce::Component& view, juce::Component& mainView, juce::KeyListener& keys,
                juce::Rectangle<int> bounds)
        : juce::DocumentWindow(title, Palette::rowWhite, juce::DocumentWindow::closeButton, false), body(*this, view), keyTarget(keys)
    {
        setUsingNativeTitleBar(true);
        body.setLookAndFeel(&mainView.getLookAndFeel());
        setContentNonOwned(&body, false);
        setResizable(true, false);
        setResizeLimits(260, 220, 1600, 1600);
        addKeyListener(&keyTarget);
        setBounds(bounds);
        addToDesktop();
        setVisible(true);
    }

    ~FloatWindow() override
    {
        removeKeyListener(&keyTarget);
        clearContentComponent();
        body.setLookAndFeel(nullptr);
    }

    void closeButtonPressed() override
    {
        if (onClose)
            onClose();
    }

private:
    struct Body : juce::Component
    {
        Body(FloatWindow& w, juce::Component& v) : window(w), view(v)
        {
            addAndMakeVisible(view);
        }
        void paint(juce::Graphics& g) override { g.fillAll(Palette::rowWhite); }
        void resized() override
        {
            view.setBounds(getLocalBounds());
            if (window.onResize)
                window.onResize();
        }
        FloatWindow& window;
        juce::Component& view;
        juce::TooltipWindow tooltips { this, 600 };
    };

    Body body;
    juce::KeyListener& keyTarget;
};

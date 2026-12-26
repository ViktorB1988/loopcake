#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

// A small "Loading..." box with a turning ring in the middle of the window. Plugins can only be loaded on the message
// thread, which stands still meanwhile, so the spinner has a window and a thread of its own.
class LoadingSpinner
{
public:
    LoadingSpinner();
    ~LoadingSpinner();

    bool muted = true;   // nothing is shown while the program starts; set to false after that

    // Shown while one of these exists (and a moment longer, so that several loads in a row do not flicker).
    struct Scope
    {
        Scope(LoadingSpinner& s, juce::Component& over) : spinner(s) { spinner.show(over); }
        ~Scope() { spinner.hide(); }
        LoadingSpinner& spinner;
    };

private:
    void show(juce::Component& over);
    void hide();

    struct Impl;
    std::unique_ptr<Impl> impl;
};

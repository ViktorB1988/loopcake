#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

// Searchable list used for instruments and effects: type to filter, Up/Down to move,
// Enter to pick, Esc to cancel.
class InstrumentPicker : public juce::Component
{
public:
    struct Item
    {
        juce::String name, detail, keywords;
        int id = 0;
    };

    InstrumentPicker();

    std::function<void()> onClosed;

    // Shows the list; onChoose gets the picked item's id. The row with currentId starts highlighted.
    void open(std::vector<Item> newItems, int currentId, std::function<void(int id)> onChoose,
              const juce::String& placeholder = "Type to search...");
    void close();

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;

private:
    struct FilterEditor : juce::TextEditor
    {
        std::function<bool(const juce::KeyPress&)> onKey;
        bool keyPressed(const juce::KeyPress& k) override { return (onKey && onKey(k)) || juce::TextEditor::keyPressed(k); }
    };

    static constexpr int rowH = 38, headerH = 54;

    void refilter();
    void choose(int row);
    int rowAt(int y) const { return (y - headerH) / rowH; }

    std::vector<Item> items;
    std::vector<int> shown;   // indices into items
    int highlight = 0;
    std::function<void(int)> chooseCallback;
    FilterEditor editor;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(InstrumentPicker)
};

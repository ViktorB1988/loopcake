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
        juce::String group;   // optional heading the item is listed under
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
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    struct FilterEditor : juce::TextEditor
    {
        std::function<bool(const juce::KeyPress&)> onKey;
        bool keyPressed(const juce::KeyPress& k) override { return (onKey && onKey(k)) || juce::TextEditor::keyPressed(k); }
    };

    static constexpr int rowH = 38, groupH = 24, headerH = 54, maxHeight = 560;

    // One line of the list: a group heading (item < 0) or an entry (item = index into `shown`).
    struct Line { int item = -1; int y = 0, h = 0; juce::String title; };

    void refilter();
    void choose(int row);
    void layoutLines();
    void ensureHighlightVisible();
    int rowAt(int y) const;
    int listHeight() const { return getHeight() - headerH - 10; }

    std::vector<Line> lines;
    int contentH = 0, scrollY = 0;

    std::vector<Item> items;
    std::vector<int> shown;   // indices into items
    int highlight = 0;
    std::function<void(int)> chooseCallback;
    FilterEditor editor;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(InstrumentPicker)
};

#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

// Searchable list used for instruments and effects: type to filter, Up/Down to move,
// Enter to pick, Esc to cancel.
class InstrumentPicker : public juce::Component
{
public:
    void applyColours();   // (re)sets the widget colours from the current Palette theme
    struct Item
    {
        juce::String name, detail, keywords;
        int id = 0;
        juce::String group;   // optional heading the item is listed under
        bool chipEnv = false; // show a small "ENV" chip (the track has a custom envelope for this instrument)
    };

    InstrumentPicker();

    std::function<void()> onClosed;
    std::function<bool(int id)> onRightClick;   // true: the row has a menu of its own (else the click picks it)
    std::function<void()> onPin;   // set before open(): a button that docks the list at the right, or undocks it again
    std::function<void()> onCloseButton;   // set before open(): an x next to it
    bool docked = false;           // part of the window: stays open after a choice and takes the keyboard only when clicked
    static constexpr int dockWidth = 310, minDockWidth = 260, maxDockWidth = 640;
    std::function<void(int width)> onResize;   // docked: the left edge was dragged to make the list this wide
    bool onResizeEdge(int x) const { return docked && x < 8; }
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override { resizeFrom = 0; }
    void focusSearch() { editor.grabKeyboardFocus(); }
    std::function<void(int id)> onHighlight;   // the row under the mouse / cursor changed (-1: none or closed)

    // Shows the list; onChoose gets the picked item's id. The row with currentId starts highlighted.
    void open(std::vector<Item> newItems, int currentId, std::function<void(int id)> onChoose,
              const juce::String& placeholder = "Type to search...", bool twoColumns = false);
    void close();

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override
    {
        if (docked || hoverGroup >= 0)
        {
            hoverGroup = -1;
            repaint();
        }
    }
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    struct FilterEditor : juce::TextEditor
    {
        std::function<bool(const juce::KeyPress&)> onKey;
        bool keyPressed(const juce::KeyPress& k) override { return (onKey && onKey(k)) || juce::TextEditor::keyPressed(k); }
    };

    static constexpr int rowH = 38, compactH = 22, groupH = 24, headerH = 54, maxHeight = 560;

    // One line of the list: a group heading (item < 0) or an entry (item = index into `shown`).
    struct Line { int item = -1; int y = 0, h = 0; juce::String title; };

    void notifyHighlight(bool closing = false);
    int lastNotified = -2;
    void refilter();
    void choose(int row);
    void layoutLines();
    void ensureHighlightVisible();
    int rowAt(int x, int y) const;
    const juce::String& groupOf(int row) const { return items[(size_t) shown[(size_t) row]].group; }
    std::vector<juce::String> groups() const;   // of the shown entries, in order
    int groupAt(int x, int y) const;            // two columns: index of the type under the mouse, or -1
    void highlightGroup(const juce::String& group);

    // Two columns: the types on the left, the entries of the highlighted entry's type on the right.
    static constexpr int slimH = 20, leftW = 136;
    bool columns = false;
    int resizeFrom = 0;   // > 0 while the left edge is dragged: the width at the start
    int currentChoice = -1;
    juce::String listedGroup;
    int hoverGroup = -1;   // the type under the mouse: only a click chooses it, so the way to the right column cannot lose it
    int listLeft() const { return columns ? leftW : 0; }
    int listHeight() const { return getHeight() - headerH - 10; }

    std::vector<Line> lines;
    int contentH = 0, scrollY = 0;

    std::vector<Item> items;
    std::vector<int> shown;   // indices into items
    int highlight = 0;
    std::function<void(int)> chooseCallback;
    FilterEditor editor;
    juce::TextButton pinButton, closeButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(InstrumentPicker)
};

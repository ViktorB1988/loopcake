#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include "CategoryBlocks.h"
#include "DockButton.h"

// Searchable list used for instruments and effects: type to filter, Up/Down to move,
// Enter to pick, Esc to cancel.
class InstrumentPicker : public juce::Component,
                         private juce::Timer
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
    std::function<void()> onPinBottom;   // the same for the bottom of the window
    std::function<void()> onCloseButton;   // set before open(): an x next to it
    bool docked = false;           // part of the window: stays open after a choice and takes the keyboard only when clicked
    bool atBottom = false;         // docked there (else at the right)
    bool floating = false;         // docked in a window of its own
    static constexpr int dockWidth = 310, minDockWidth = 260, maxDockWidth = 640;
    std::function<void(int width)> onResize;   // docked: the left edge was dragged to make the list this wide
    bool onResizeEdge(int x) const { return docked && ! atBottom && ! floating && x < 8; }
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override { resizeFrom = 0; }
    void focusSearch() { editor.grabKeyboardFocus(); }
    std::function<void(int id)> onHighlight;   // the row under the mouse / cursor changed (-1: none or closed)

    // Instrument lists: a click only tries an instrument out (what is played sounds it), a double click or Enter picks it.
    bool searchable = true;   // false (a short list): no search field, the keys still move and pick
    bool auditions = false;
    std::function<bool(int id)> canTry;          // which entries can be tried out
    std::function<float()> level;                 // how loud the track sounds now: moves the bars of the tried row
    bool auditioning() const { return isVisible() && auditionId >= 0; }
    void cancelAudition();
    void reapplyAudition() { if (auditioning() && onHighlight) onHighlight(auditionId); }   // the engine was reset to the song
    void mouseDoubleClick(const juce::MouseEvent&) override;

    // Shows the list; onChoose gets the picked item's id. The row with currentId starts highlighted.
    void open(std::vector<Item> newItems, int currentId, std::function<void(int id)> onChoose,
              const juce::String& placeholder = "Type to search...", bool inColumns = false);
    void close();

    void paint(juce::Graphics&) override;
    void resized() override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    void mouseExit(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    struct FilterEditor : juce::TextEditor
    {
        std::function<bool(const juce::KeyPress&)> onKey;
        bool keyPressed(const juce::KeyPress& k) override { return (onKey && onKey(k)) || juce::TextEditor::keyPressed(k); }
    };

    static constexpr int rowH = 38, compactH = 22, groupH = 24, maxHeight = 560;
    int headerH = 54;   // (less without the search field)

    // One line of the list: a group heading (item < 0) or an entry (item = index into `shown`).
    struct Line { int item = -1; int y = 0, h = 0; juce::String title; int x = 0, w = 0; };   // (x, w: only in columns)

    void notifyHighlight(bool closing = false);
    // Instrument lists: repainted while the track sounds (and once when it stops), for the moving bars.
    void timerCallback() override
    {
        const bool now = sounding();
        if (now || wasSounding)
            repaint();
        wasSounding = now;
    }
    bool sounding() const { return level && level() > 0.01f; }
    void paintBars(juce::Graphics&, juce::Rectangle<int> row) const;   // at the right end of a row
    bool wasSounding = false;
    // Starts trying out the entry of this row (only a built-in instrument can be tried: a plugin or favourite is not loaded for it).
    void audition(int row);
    int auditionId = -1;
    int lastNotified = -2;
    void refilter();
    void choose(int row);
    void layoutLines();
    void ensureHighlightVisible();
    int rowAt(int x, int y) const;
    const juce::String& groupOf(int row) const { return items[(size_t) shown[(size_t) row]].group; }
    // Columns: every type at once, as blocks (CategoryBlocks.h).
    static constexpr int columnW = 138, popupColumnW = 140, columnsMaxH = 760, lowRow = 16, highRow = 21;
    int columnCount() const { return juce::jmax(1, (getWidth() - 12) / columnW); }
    void layoutBlocks(int rowHeight);    // sets the lines, the blocks and contentH
    struct Block { juce::Rectangle<int> area; juce::String name; int headingH = 0; };
    std::vector<Block> blocks;
    void moveSideways(int step);         // left / right: the entry beside the marked one
    bool columns = false;
    int resizeFrom = 0;   // > 0 while the left edge is dragged: the width at the start
    int currentChoice = -1;
    int listHeight() const { return getHeight() - headerH - 10; }

    std::vector<Line> lines;
    int contentH = 0, scrollY = 0;

    std::vector<Item> items;
    std::vector<int> shown;   // indices into items
    int highlight = 0;
    bool rowLit = false;   // is that entry drawn as marked?
    std::function<void(int)> chooseCallback;
    FilterEditor editor;
    DockButton pinButton, bottomButton;
    juce::TextButton closeButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(InstrumentPicker)
};

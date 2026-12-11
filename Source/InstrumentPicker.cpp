#include "InstrumentPicker.h"

namespace
{
    const juce::Colour panel   { 0xff3a2c4a };
    const juce::Colour edge    { 0xff6d5688 };
    const juce::Colour text    { 0xfffbeef8 };
    const juce::Colour dim     { 0xffb9a3c4 };
    const juce::Colour hilite  { 0xff7a2f55 };
}

InstrumentPicker::InstrumentPicker()
{
    setSize(380, 160);

    editor.setColour(juce::TextEditor::backgroundColourId, juce::Colour(0xff2b1f38));
    editor.setColour(juce::TextEditor::textColourId, text);
    editor.setColour(juce::TextEditor::outlineColourId, edge);
    editor.setColour(juce::TextEditor::focusedOutlineColourId, juce::Colour(0xffff85bd));
    editor.setFont(juce::FontOptions(16.0f));
    editor.onTextChange = [this] { refilter(); };
    editor.onKey = [this](const juce::KeyPress& k)
    {
        if (k == juce::KeyPress::escapeKey)  { close(); return true; }
        if (k == juce::KeyPress::returnKey)  { choose(highlight); return true; }
        if (k == juce::KeyPress::downKey)    { if (!shown.empty()) highlight = (highlight + 1) % (int) shown.size(); repaint(); return true; }
        if (k == juce::KeyPress::upKey)      { if (!shown.empty()) highlight = (highlight + (int) shown.size() - 1) % (int) shown.size(); repaint(); return true; }
        return false;
    };
    addAndMakeVisible(editor);
    setVisible(false);
}

void InstrumentPicker::open(std::vector<Item> newItems, int currentId, std::function<void(int)> onChoose,
                            const juce::String& placeholder)
{
    items = std::move(newItems);
    chooseCallback = std::move(onChoose);
    editor.setTextToShowWhenEmpty(placeholder, dim);
    editor.setText({}, false);
    refilter();
    for (int i = 0; i < (int) shown.size(); ++i)
        if (items[(size_t) shown[(size_t) i]].id == currentId)
            highlight = i;   // start on the current choice
    setVisible(true);
    toFront(false);
    editor.grabKeyboardFocus();
    repaint();
}

void InstrumentPicker::close()
{
    if (!isVisible())
        return;
    setVisible(false);
    if (onClosed)
        onClosed();
}

void InstrumentPicker::refilter()
{
    const auto words = juce::StringArray::fromTokens(editor.getText().toLowerCase(), " ", "");
    shown.clear();
    for (int i = 0; i < (int) items.size(); ++i)
    {
        const auto hay = (items[(size_t) i].name + " " + items[(size_t) i].keywords).toLowerCase();
        bool all = true;
        for (auto& w : words)
            if (!hay.contains(w)) { all = false; break; }
        if (all)
            shown.push_back(i);
    }
    highlight = 0;
    setSize(getWidth(), headerH + juce::jmax(1, (int) shown.size()) * rowH + 10);
    repaint();
}

void InstrumentPicker::choose(int row)
{
    if (row < 0 || row >= (int) shown.size())
        return;
    const int id = items[(size_t) shown[(size_t) row]].id;
    auto callback = chooseCallback;
    close();
    if (callback)
        callback(id);
}

void InstrumentPicker::resized()
{
    editor.setBounds(12, 12, getWidth() - 24, 30);
}

void InstrumentPicker::mouseMove(const juce::MouseEvent& e)
{
    const int row = rowAt(e.y);
    if (e.y >= headerH && row >= 0 && row < (int) shown.size() && row != highlight)
    {
        highlight = row;
        repaint();
    }
}

void InstrumentPicker::mouseDown(const juce::MouseEvent& e)
{
    if (e.y >= headerH)
        choose(rowAt(e.y));
}

void InstrumentPicker::paint(juce::Graphics& g)
{
    g.setColour(juce::Colours::black.withAlpha(0.35f));
    g.fillRoundedRectangle(getLocalBounds().toFloat().translated(0.0f, 3.0f), 8.0f);
    g.setColour(panel);
    g.fillRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), 8.0f);
    g.setColour(edge);
    g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(1.0f), 8.0f, 1.0f);

    if (shown.empty())
    {
        g.setColour(dim);
        g.setFont(14.0f);
        g.drawText("No match", 16, headerH, getWidth() - 32, rowH, juce::Justification::centredLeft);
        return;
    }

    for (int i = 0; i < (int) shown.size(); ++i)
    {
        const auto& item = items[(size_t) shown[(size_t) i]];
        const juce::Rectangle<int> r(6, headerH + i * rowH, getWidth() - 12, rowH - 2);
        if (i == highlight)
        {
            g.setColour(hilite);
            g.fillRoundedRectangle(r.toFloat(), 5.0f);
        }
        g.setColour(text);
        g.setFont(15.0f);
        g.drawText(item.name, r.getX() + 10, r.getY() + 3, r.getWidth() - 20, 18, juce::Justification::left);
        g.setColour(dim);
        g.setFont(11.5f);
        g.drawText(item.detail, r.getX() + 10, r.getY() + 20, r.getWidth() - 20, 14, juce::Justification::left);
    }
}

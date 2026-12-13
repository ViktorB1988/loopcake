#include <juce_gui_extra/juce_gui_extra.h>
#include "MainComponent.h"
#include "Palette.h"

#if JUCE_WINDOWS
 #include <windows.h>
 #include <dwmapi.h>
#endif

class CustomDAWApplication : public juce::JUCEApplication
{
public:
    const juce::String getApplicationName() override    { return "Loopcake"; }
    const juce::String getApplicationVersion() override { return "0.1.0"; }

    void initialise(const juce::String&) override
    {
        window = std::make_unique<MainWindow>(getApplicationName());
    }

    void shutdown() override { window.reset(); }

    void systemRequestedQuit() override
    {
        if (window != nullptr)
            window->requestQuit();   // asks about unsaved changes first
        else
            quit();
    }

private:
    class MainWindow : public juce::DocumentWindow
    {
    public:
        explicit MainWindow(const juce::String& name)
            : DocumentWindow(name, Palette::bg, DocumentWindow::allButtons)
        {
            setUsingNativeTitleBar(true);
            setContentOwned(new MainComponent(), true);
            setResizable(true, true);
            centreWithSize(getWidth(), getHeight());
            restoreWindowState();
            setVisible(true);
            applyDarkTitleBar();
        }

        // Windows 10/11: dark caption instead of the white native one.
        void applyDarkTitleBar()
        {
           #if JUCE_WINDOWS
            if (auto* peer = getPeer())
            {
                auto hwnd = (HWND) peer->getNativeHandle();
                const BOOL dark = TRUE;
                DwmSetWindowAttribute(hwnd, 20 /* DWMWA_USE_IMMERSIVE_DARK_MODE */, &dark, sizeof(dark));
                const COLORREF caption = RGB(0x2b, 0x1f, 0x38), border = RGB(0x47, 0x36, 0x59), textCol = RGB(0xfb, 0xee, 0xf8);
                DwmSetWindowAttribute(hwnd, 35 /* DWMWA_CAPTION_COLOR */, &caption, sizeof(caption));
                DwmSetWindowAttribute(hwnd, 34 /* DWMWA_BORDER_COLOR */, &border, sizeof(border));
                DwmSetWindowAttribute(hwnd, 36 /* DWMWA_TEXT_COLOR */, &textCol, sizeof(textCol));
            }
           #endif
        }

        ~MainWindow() override { saveWindowState(); }

        void closeButtonPressed() override { requestQuit(); }

        // Size, position and maximised state are remembered between sessions.
        static juce::File windowStateFile()
        {
            return juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/window.txt");
        }

        void restoreWindowState()
        {
            const auto file = windowStateFile();
            if (!file.existsAsFile())
                return;
            restoreWindowStateFromString(file.loadFileAsString());
            // A monitor that is gone would leave the window off-screen: fall back to the centre.
            const auto displays = juce::Desktop::getInstance().getDisplays();
            if (!displays.getTotalBounds(true).intersects(getBounds()))
                centreWithSize(1100, 700);
        }

        void saveWindowState()
        {
            const auto file = windowStateFile();
            file.getParentDirectory().createDirectory();
            file.replaceWithText(getWindowStateAsString());
        }

        void requestQuit()
        {
            if (auto* main = dynamic_cast<MainComponent*>(getContentComponent()))
                main->requestQuit();
            else
                juce::JUCEApplication::quit();
        }

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(MainWindow)
    };

    std::unique_ptr<MainWindow> window;
};

START_JUCE_APPLICATION(CustomDAWApplication)

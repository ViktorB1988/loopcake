#include <juce_gui_extra/juce_gui_extra.h>
#include "MainComponent.h"
#include "Palette.h"
#include "PluginSafety.h"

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
        if (PluginSafety::runScanHelper(getCommandLineParameterArray()))
        {
            quit();
            return;
        }
        PluginSafety::installCrashGuard();

        {
            // the saved theme must be active before any component is created
            const auto file = juce::File::getSpecialLocation(juce::File::userApplicationDataDirectory).getChildFile("CustomDAW/settings.xml");
            if (auto xml = juce::XmlDocument::parse(file))
            {
                Palette::setTheme(xml->getIntAttribute("theme", 0));
                Palette::applyUiScale(juce::jlimit(70, 200, xml->getIntAttribute("uiPercent", 90)));
                Palette::fontPercent = juce::jlimit(70, 150, xml->getIntAttribute("fontPercent", 100));
            }
        }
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
            auto* content = new MainComponent();
            setContentOwned(content, true);
            content->onThemeChanged = [this] { setBackgroundColour(Palette::bg); applyDarkTitleBar(); };
            setResizable(true, true);
            centreWithSize(getWidth(), getHeight());
            restoreWindowState();
            setVisible(true);
            applyDarkTitleBar();
            useDirect2D();
        }

        // Draw on the graphics card where possible: the software renderer is too slow for a big window with many animated lanes.
        void useDirect2D()
        {
           #if JUCE_WINDOWS
            if (auto* peer = getPeer())
            {
                const auto engines = peer->getAvailableRenderingEngines();
                const int idx = engines.indexOf("Direct2D");
                if (idx >= 0)
                    peer->setCurrentRenderingEngine(idx);
            }
           #endif
        }

        // Windows 10/11: dark caption instead of the white native one.
        void applyDarkTitleBar()
        {
           #if JUCE_WINDOWS
            if (auto* peer = getPeer())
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

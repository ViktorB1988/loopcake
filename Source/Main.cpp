#include <juce_gui_extra/juce_gui_extra.h>
#include "MainComponent.h"
#include "Palette.h"
#include "PluginSafety.h"

#if JUCE_WINDOWS
 #include <windows.h>
 #include <dwmapi.h>
#endif

#if JUCE_WINDOWS
namespace
{
    // Space is play / stop wherever the keyboard focus is: in a panel, a list, a dialog or a plugin's own window
    // (whose native controls never pass keys on). So it is taken from the message queue, before any window sees it.
    HHOOK spaceHook = nullptr;
    juce::Component::SafePointer<MainComponent> spaceTarget;

    // Is something being typed into a plugin's own window? Its text boxes are either native ones or, drawn by the plugin
    // itself (as JUCE does), show a system caret. Loopcake's own windows are judged by spaceBar().
    bool typingInPlugin(HWND target)
    {
        wchar_t name[64] = {};
        GetClassNameW(target, name, 63);
        if (wcsstr(name, L"Edit") != nullptr || wcsstr(name, L"EDIT") != nullptr)
            return true;
        for (int i = juce::ComponentPeer::getNumPeers(); --i >= 0;)
            if (juce::ComponentPeer::getPeer(i)->getNativeHandle() == target)
                return false;
        GUITHREADINFO info {};
        info.cbSize = sizeof(info);
        return GetGUIThreadInfo(GetCurrentThreadId(), &info) && info.hwndCaret != nullptr;
    }

    LRESULT CALLBACK spaceProc(int code, WPARAM wParam, LPARAM lParam)
    {
        auto* m = reinterpret_cast<MSG*>(lParam);
        if (code == HC_ACTION && wParam == PM_REMOVE && m->message == WM_KEYDOWN && m->wParam == VK_SPACE && spaceTarget != nullptr
            && GetKeyState(VK_CONTROL) >= 0 && GetKeyState(VK_SHIFT) >= 0 && GetKeyState(VK_MENU) >= 0)
        {
            if (! typingInPlugin(m->hwnd) && spaceTarget->spaceBar((m->lParam & (1 << 30)) != 0))
                m->message = WM_NULL;
        }
        return CallNextHookEx(spaceHook, code, wParam, lParam);
    }
}
#endif

namespace
{
   #if JUCE_WINDOWS
    void cloak(juce::Component& c, bool hidden)
    {
        if (auto* peer = c.getPeer())
        {
            const BOOL on = hidden ? TRUE : FALSE;
            DwmSetWindowAttribute((HWND) peer->getNativeHandle(), 13 /* DWMWA_CLOAK */, &on, sizeof(on));
        }
    }

    // Cloaked (there, but not on the screen) from the start; shown once it is visible and has painted.
    struct PaintedReveal : juce::ComponentListener
    {
        void componentParentHierarchyChanged(juce::Component& c) override { hold(c); }   // a new native window
        void componentVisibilityChanged(juce::Component& c) override      { hold(c); }

        static void hold(juce::Component& c)
        {
            cloak(c, true);
            if (! c.isVisible())
                return;
            juce::Component::SafePointer<juce::Component> safe(&c);
            juce::Timer::callAfterDelay(60, [safe]
            {
                if (safe == nullptr)
                    return;
                if (auto* peer = safe->getPeer())
                    peer->performAnyPendingRepaintsNow();
                cloak(*safe, false);
            });
        }
    };
   #endif
}

void revealWhenPainted(juce::Component& window)
{
   #if JUCE_WINDOWS
    static PaintedReveal reveal;
    window.addComponentListener(&reveal);
    PaintedReveal::hold(window);
   #else
    juce::ignoreUnused(window);
   #endif
}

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
       #if JUCE_WINDOWS
        spaceTarget = dynamic_cast<MainComponent*>(window->getContentComponent());
        spaceHook = SetWindowsHookExW(WH_GETMESSAGE, spaceProc, nullptr, GetCurrentThreadId());
       #endif
    }

    void shutdown() override
    {
       #if JUCE_WINDOWS
        if (spaceHook != nullptr)
            UnhookWindowsHookEx(spaceHook);
        spaceHook = nullptr;
       #endif
        if (window != nullptr)
        {
            window->vanish();
            // Without a native window before the content goes: the content resets the look and feel on its way out,
            // and JUCE answers that by building the window anew, which then stands there blank and white.
            window->saveWindowState();   // (asks the native window whether it is maximised)
            window->stateSaved = true;
            window->removeFromDesktop();
        }
        window.reset();
    }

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
            content->onClosing = [this] { vanish(); };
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

        bool stateSaved = false;
        ~MainWindow() override
        {
            if (! stateSaved)
                saveWindowState();
        }

        // Gone at once, with the last picture still in it: "cloaking" takes the window off the screen without hiding it,
        // so Windows neither fades it out nor finds it blank while the program saves and unloads.
        void vanish()
        {
           #if JUCE_WINDOWS
            if (auto* peer = getPeer())
            {
                const BOOL on = TRUE;
                if (SUCCEEDED(DwmSetWindowAttribute((HWND) peer->getNativeHandle(), 13 /* DWMWA_CLOAK */, &on, sizeof(on))))
                    return;
            }
           #endif
            setVisible(false);
        }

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

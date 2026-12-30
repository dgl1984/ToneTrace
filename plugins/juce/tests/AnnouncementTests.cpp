#include <JuceHeader.h>
#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "platform/ToneTraceAnnouncements.h"
#include <atomic>
#include <cstdlib>
#include <iostream>
#include <thread>
#if JUCE_WINDOWS
 #include <windows.h>
 #include <UIAutomation.h>
 #include <wrl/client.h>
 #include <wrl/implements.h>

namespace
{
class NotificationHandler final : public Microsoft::WRL::RuntimeClass<
    Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>,
    IUIAutomationNotificationEventHandler>
{
public:
    std::atomic<bool> received { false }, started { false }, cancelled { false };
    HRESULT STDMETHODCALLTYPE HandleNotificationEvent(IUIAutomationElement*,
        NotificationKind, NotificationProcessing processing, BSTR text, BSTR activity) override
    {
        if (text && activity && wcscmp(text, L"ToneTrace announcement regression") == 0
            && wcscmp(activity, L"ToneTrace.message") == 0
            && processing == NotificationProcessing_ImportantAll)
            received.store(true);
        if (text && activity && wcscmp(activity, L"ToneTrace.message") == 0
            && processing == NotificationProcessing_MostRecent)
        {
            if (wcscmp(text, L"Search started.") == 0) started.store(true);
            if (wcscmp(text, L"Search cancelled.") == 0) cancelled.store(true);
        }
        return S_OK;
    }
};
}
#endif

void testScreenReaderAnnouncements()
{
   #if JUCE_WINDOWS
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000, 512);
    ToneTraceEditor window(processor);
    window.setName("ToneTrace announcement test");
    window.setTopLeftPosition(0, 0);
    window.addToDesktop(0);
    window.setVisible(true);
    std::atomic<bool> ready { false }, done { false };
    auto handler = Microsoft::WRL::Make<NotificationHandler>();
    // UIA clients must run off the window thread, which stays free to dispatch.
    std::thread client([&]
    {
        const auto initialized = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        {
            Microsoft::WRL::ComPtr<IUIAutomation5> automation;
            Microsoft::WRL::ComPtr<IUIAutomationElement> desktop;
            if (SUCCEEDED(CoCreateInstance(CLSID_CUIAutomation8, nullptr, CLSCTX_INPROC_SERVER,
                                           IID_PPV_ARGS(&automation)))
                && SUCCEEDED(automation->GetRootElement(&desktop))
                && SUCCEEDED(automation->AddNotificationEventHandler(desktop.Get(),
                    TreeScope_Subtree, nullptr, handler.Get())))
            {
                ready.store(true);
                while (!done.load())
                    std::this_thread::sleep_for(std::chrono::milliseconds(10));
                automation->RemoveNotificationEventHandler(desktop.Get(), handler.Get());
            }
        }
        if (SUCCEEDED(initialized)) CoUninitialize();
    });
    for (int i = 0; i < 100 && !handler->received.load(); ++i)
    {
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        if (ready.load())
            tonetrace::platform::announce(window, "ToneTrace announcement regression",
                juce::AccessibilityHandler::AnnouncementPriority::high);
    }
    const auto press = [&](int code, const std::atomic<bool>& received)
    {
        window.keyPressed(juce::KeyPress(code));
        for (int i = 0; i < 40 && !received.load(); ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    };
    press('A', handler->started);
    press(juce::KeyPress::escapeKey, handler->cancelled);
    done.store(true);
    // UIA teardown may marshal back to this window thread.
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    client.join();
    window.removeFromDesktop();
    std::cout << "UIA regression=" << handler->received.load() << " start=" << handler->started.load()
              << " cancel=" << handler->cancelled.load() << "\n";
    if (!handler->received.load() || !handler->started.load() || !handler->cancelled.load())
    {
        std::cerr << "FAIL: Windows UIA client did not receive announcement\n";
        std::exit(1);
    }
   #endif
}

#include "ToneTraceAnnouncements.h"

#if JUCE_WINDOWS
 #ifndef NOMINMAX
  #define NOMINMAX
 #endif
 #include <windows.h>
 #include <UIAutomation.h>
 #include <wrl/client.h>
#endif

namespace tonetrace::platform
{
#if JUCE_WINDOWS
namespace
{
// Optional, signed NV Access client next to the plug-in binary. Do not search
// the host's working directory or load a controller from another application.
bool speakWithNvda(const juce::String& message)
{
    DWORD foregroundPid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &foregroundPid);
    if (foregroundPid != GetCurrentProcessId()) return false;
    const auto desktop = OpenInputDesktop(0, FALSE, DESKTOP_READOBJECTS);
    if (!desktop) return false;
    wchar_t name[128]{};
    DWORD needed = 0;
    const bool normal = GetUserObjectInformationW(desktop, UOI_NAME, name, sizeof(name), &needed)
                        && _wcsicmp(name, L"Default") == 0;
    CloseDesktop(desktop);
    if (!normal) return false;

    using Speak = DWORD (WINAPI*)(const wchar_t*);
    static const auto speak = []() -> Speak
    {
        const auto path = juce::File::getSpecialLocation(juce::File::currentExecutableFile)
                              .getSiblingFile("nvdaControllerClient.dll");
        if (!path.existsAsFile()) return nullptr;
        static juce::DynamicLibrary library(path.getFullPathName());
        return reinterpret_cast<Speak>(library.getFunction("nvdaController_speakText"));
    }();
    return speak && speak(message.toWideCharPointer()) == ERROR_SUCCESS;
}
}
#endif
void announce(juce::Component& source, const juce::String& text,
              juce::AccessibilityHandler::AnnouncementPriority priority)
{
    jassert(juce::MessageManager::getInstance()->isThisTheMessageThread());
    if (text.isEmpty()) return;
   #if JUCE_WINDOWS
    if (speakWithNvda(text)) return;
    // Use the peer's public HWND host provider, not JUCE's private COM layout.
    // JUCE 8.0.12 postAnnouncement uses SAPI on Windows, so do not call it here.
    if (!UiaClientsAreListening()) return;
    const auto* peer = source.getPeer();
    if (peer == nullptr) return;
    Microsoft::WRL::ComPtr<IRawElementProviderSimple> provider;
    if (FAILED(UiaHostProviderFromHwnd(static_cast<HWND>(peer->getNativeHandle()),
                                     provider.GetAddressOf()))) return;
    const auto message = SysAllocString(text.toWideCharPointer());
    const auto activity = SysAllocString(L"ToneTrace.message");
    if (message != nullptr && activity != nullptr)
        UiaRaiseNotificationEvent(provider.Get(), NotificationKind_Other,
            priority == juce::AccessibilityHandler::AnnouncementPriority::high
                ? NotificationProcessing_ImportantAll : NotificationProcessing_MostRecent,
            message, activity);
    SysFreeString(activity);
    SysFreeString(message);
   #elif JUCE_MAC || JUCE_IOS
    juce::ignoreUnused(source);
    // JUCE uses the native accessibility announcement notification on Apple OSes.
    juce::AccessibilityHandler::postAnnouncement(text, priority);
   #else
    juce::ignoreUnused(priority);
    if (auto* handler = source.getAccessibilityHandler())
        handler->notifyAccessibilityEvent(juce::AccessibilityEvent::textChanged);
   #endif
}
}

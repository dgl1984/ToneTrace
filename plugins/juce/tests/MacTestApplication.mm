#import <Cocoa/Cocoa.h>

// A command-line test host starts with a prohibited activation policy.
// Give only this process the window activation behaviour of a GUI host.
void initialiseMacTestApplication();
void initialiseMacTestApplication()
{
    @autoreleasepool
    {
        NSApplication* app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        [app finishLaunching];
        [app activateIgnoringOtherApps:YES];
    }
}

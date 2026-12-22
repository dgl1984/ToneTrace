// Use the real peer so the tests cover dispatch order, selection and focus traversal.
void testEditorAudit()
{
    using namespace tonetrace::product;
    using Key = juce::KeyPress;
    using Mods = juce::ModifierKeys;
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000, 256);
    ToneTraceEditor editor(processor);
    editor.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    editor.setVisible(true);
    editor.setSnapshotPage(2);
    const auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(50); };
    const auto key = [&](int code, int mods = 0)
    {
        require(editor.getPeer()->handleKeyPress(Key(code, Mods(mods), 0)), "editor audit key unhandled");
        pump();
    };
    ToneTraceParameterSlider* gain = nullptr;
    ToneTraceReadOnlyField* status = nullptr;
    ToneTraceReadOnlyField* readout = nullptr;
    juce::Button* options = nullptr;
    juce::Button* trace = nullptr;
    juce::Button* solo = nullptr;
    juce::Component* help = nullptr;
    juce::Component* workflow = nullptr;
    for (auto* child : editor.getChildren())
    {
        if (child->getTitle() == "Correction Gain") gain = dynamic_cast<ToneTraceParameterSlider*>(child);
        if (child->getTitle() == "Workflow status and progress") status = dynamic_cast<ToneTraceReadOnlyField*>(child);
        if (child->getTitle() == "Curve Readout") readout = dynamic_cast<ToneTraceReadOnlyField*>(child);
        if (child->getTitle() == "Keyboard help (H)") help = child;
        if (auto* button = dynamic_cast<juce::Button*>(child))
        {
            if (button->getButtonText() == "Options...") options = button;
            if (button->getButtonText() == "Trace Curve") trace = button;
            if (button->getButtonText() == "Solo selected band") solo = button;
            if (button->getButtonText().startsWith("Select mode - ")) workflow = button;
        }
    }
    require(gain && options && status && readout && trace && solo && help && workflow, "missing editor audit control");
    const auto open = [&](juce::Component& control)
    {
        control.grabKeyboardFocus();
        pump();
        require(control.hasKeyboardFocus(true), "editor audit requires foreground focus");
        key(Key::returnKey);
        auto* draft = dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent());
        require(draft && draft->getTitle().contains("exact value"), "missing focused exact editor");
        return draft;
    };
    auto& parameter = processor.continuousParameter(kCorrectionGainIndex);
    const auto automate = [&](float db)
    {
        parameter.setValueNotifyingHost(parameter.convertTo0to1(db));
        pump();
    };
    enum class Exit { enter, tab, backTab, escape, blur };
    for (const bool edited : { false, true })
        for (const auto action : { Exit::enter, Exit::tab, Exit::backTab, Exit::escape, Exit::blur })
        {
            automate(0);
            auto* draft = open(*gain);
            if (edited) draft->insertTextAtCaret("-3");
            automate(6);
            require(draft->getText() == (edited ? juce::String("-3") : gain->formatValue(6, false)),
                    "automation failed to refresh untouched value or clobbered draft");
            struct Counts final : juce::AudioProcessorParameter::Listener
            {
                int starts{}, ends{}, changes{};
                void parameterValueChanged(int, float) override { ++changes; }
                void parameterGestureChanged(int, bool start) override { if (start) ++starts; else ++ends; }
            } counts;
            parameter.addListener(&counts);
            switch (action)
            {
                case Exit::enter: key(Key::returnKey); break;
                case Exit::tab: key(Key::tabKey); break;
                case Exit::backTab: key(Key::tabKey, Mods::shiftModifier); break;
                case Exit::escape: key(Key::escapeKey); break;
                case Exit::blur: options->grabKeyboardFocus(); pump(); break;
            }
            parameter.removeListener(&counts);
            const bool commit = edited && action != Exit::blur && action != Exit::escape;
            require(near(processor.continuousValue(kCorrectionGainIndex), commit ? -3 : 6)
                    && counts.starts == int(commit) && counts.ends == int(commit) && counts.changes == int(commit),
                    "incorrect exact editor commit, automation gesture or cancellation");
            auto* focus = juce::Component::getCurrentlyFocusedComponent();
            require(focus && gain->isVisible()
                    && (action == Exit::tab ? focus->getTitle() == "Enable Emergency Clip Guard"
                      : action == Exit::backTab ? focus->getTitle() == "Correction Q / Sharpness"
                      : action == Exit::blur ? focus == options : focus == gain),
                    "exact editor exit lost navigation");
        }

    const auto readoutBeforeSolo = readout->getText();
    status->grabKeyboardFocus();
    key('S');
    const auto warns = [](const juce::String& text)
    {
        return text.containsIgnoreCase("solo") && text.containsIgnoreCase("playback") && text.containsIgnoreCase("render");
    };
    require(warns(solo->getDescription()) && warns(solo->getHelpText()) && warns(status->getText()),
            "missing Solo playback and rendering warning");
    require(readout->getText() == readoutBeforeSolo, "Solo obscured curve information");
    key('S');
    require(!warns(status->getText()) && status->hasKeyboardFocus(true), "stale Solo warning in focused status");

    readout->grabKeyboardFocus();
    for (const bool backwards : { false, true })
    {
        readout->setContent("0123456789", false);
        readout->setCaretPosition(backwards ? 7 : 2);
        readout->setHighlightedRegion({ 2, 7 });
        readout->setContent("abcdefghij", false);
        require(readout->getHighlightedText() == "cdefg" && readout->getCaretPosition() == (backwards ? 2 : 7),
                "readout lost selection direction on refresh");
        readout->setContent("abcd", false);
        require(readout->getHighlightedText() == "cd", "shorter readout failed to clamp selection");
    }

    editor.setSnapshotPage(1);
    trace->grabKeyboardFocus();
    key('T');
    key(Key::upKey);
    const auto expected = processor.manualGainsCopy();
    require(std::count(expected.begin(), expected.end(), 1.0) == 1, "Trace control did not edit selected band");
    for (juce::Component* control : { static_cast<juce::Component*>(options), help, workflow })
    {
        control->grabKeyboardFocus();
        require(control->hasKeyboardFocus(true), "ordinary control lacked focus");
        for (int code : { Key::upKey, Key::downKey, Key::pageUpKey, Key::pageDownKey, Key::homeKey, Key::endKey,
                          int('0'), int('N') })
        {
            editor.getPeer()->handleKeyPress(Key(code, Mods(), 0));
            require(processor.manualGainsCopy() == expected, "ordinary button changed EQ while Trace was on");
        }
    }
    key('T');
    editor.setSnapshotPage(3);
    ToneTraceBandSlider* band = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* b = dynamic_cast<ToneTraceBandSlider*>(child); b && b->bandIndex() == 2) band = b;
    require(band, "missing band editor");
    for (const bool edited : { false, true })
    {
        auto* draft = open(*band);
        if (edited) draft->insertTextAtCaret("-1");
        const double background = edited ? 4.0 : 2.0;
        processor.setBandValueDb(2, background);
        automate(0);
        require(draft->getText() == (edited ? juce::String("-1") : band->formatValue(background)),
                "incorrect refresh during band edit");
        key(Key::returnKey);
        require(band->hasKeyboardFocus(true) && near(processor.bandValueDb(2), edited ? -1 : background),
                "band commit lost focus or overwrote background change");
    }
    editor.setSnapshotPage(1);
    workflow->grabKeyboardFocus();
    key(Key::tabKey, Mods::shiftModifier);
    auto* page = juce::Component::getCurrentlyFocusedComponent();
    require(page && page->getExplicitFocusOrder() == 1, "Shift+Tab from Select mode must reach the page selector");
    key(Key::tabKey);
    require(workflow->hasKeyboardFocus(true), "Tab from the Capture selector must reach Select mode");
    require(workflow->getTitle() == "Select mode - Graphic EQ", "manual EQ workflow label");
   #if JUCE_WINDOWS
    const auto ownerThread = GetCurrentThreadId();
    const auto exerciseMenu = [&](bool accept)
    {
        std::thread keyboard([&]
        {
            HWND popup = nullptr;
            const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(4);
            while (!popup && std::chrono::steady_clock::now() < deadline)
            {
                EnumThreadWindows(ownerThread, [](HWND window, LPARAM result) -> BOOL
                {
                    wchar_t name[64] {};
                    GetClassNameW(window, name, 64);
                    if (std::wstring(name) != L"#32768" || !IsWindowVisible(window)) return TRUE;
                    *reinterpret_cast<HWND*>(result) = window;
                    return FALSE;
                }, reinterpret_cast<LPARAM>(&popup));
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
            require(popup != nullptr, "Windows did not expose a native workflow menu");
            const auto menu = reinterpret_cast<HMENU>(SendMessageW(popup, MN_GETHMENU, 0, 0));
            wchar_t label[64] {};
            GetMenuStringW(menu, 0, label, 64, MF_BYPOSITION);
            require(std::wstring(label) == L"Learn Reference" && GetMenuItemCount(menu) == 4
                    && (GetMenuState(menu, 1, MF_BYPOSITION) & MF_GRAYED),
                    "native menu lost its labels or prerequisites");
            PostMessageW(popup, WM_KEYDOWN, VK_DOWN, 0);
            for (int i = 0; i < 100 && !(GetMenuState(menu, 0, MF_BYPOSITION) & MF_HILITE); ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            require((GetMenuState(menu, 0, MF_BYPOSITION) & MF_HILITE) != 0,
                    "Down arrow did not highlight Learn Reference");
            PostMessageW(popup, WM_KEYDOWN, accept ? VK_RETURN : VK_ESCAPE, 0);
            for (int i = 0; i < 200 && IsWindow(popup); ++i)
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            require(!IsWindow(popup), "Windows workflow menu ignored keyboard input");
        });
        key(accept ? Key::returnKey : 'M', accept ? 0 : Mods::shiftModifier);
        keyboard.join();
        pump();
    };
    editor.setSnapshotPage(3);
    band->grabKeyboardFocus();
    exerciseMenu(false);
    require(workflow->hasKeyboardFocus(true) && !processor.captureActive(), "menu cancel changed focus or workflow");
    exerciseMenu(true);
   #else
    editor.setSnapshotPage(3);
    band->grabKeyboardFocus();
    key('M', Mods::shiftModifier);
    auto* menu = juce::Component::getCurrentlyModalComponent();
    require(menu && menu->getPeer(), "workflow popup did not open");
    require(menu->getPeer()->handleKeyPress(Key(Key::escapeKey)), "workflow menu ignored Escape");
    pump();
    require(workflow->hasKeyboardFocus(true) && !processor.captureActive(), "menu cancel changed focus or workflow");
    key(Key::returnKey);
    menu = juce::Component::getCurrentlyModalComponent();
    require(menu && menu->getPeer()->handleKeyPress(Key(Key::returnKey)), "workflow menu activation failed");
    pump();
   #endif
    require(processor.workflowStep() == 1 && workflow->hasKeyboardFocus(true), "Learn Reference failed from popup");
    require(processor.importModel(flatFrozenModel()).ok, "workflow learned model setup");
    pump();
    require(workflow->getTitle() == "Select mode - Graphic EQ (learned curve)", "learned mode accessible title");
    std::cout << "PASS native editor audit, exact transactions, Solo, selection and Trace dispatch\n";
}

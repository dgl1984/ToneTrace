// Use the real peer so the tests cover dispatch order, selection and focus traversal.
void testEditorAudit()
{
    using namespace tonetrace::product;
    using Key = juce::KeyPress;
    using Mods = juce::ModifierKeys;
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000, 256);
    ToneTraceEditor editor(processor);
    showTestEditor(editor);
    require(processor.statusSummary() == "Graphic EQ ready." && !editor.searching(), "misleading idle status");
    bool menuVisible = false;
    for (auto* child : editor.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*>(child))
            menuVisible |= button->isShowing() && button->getButtonText() == "Match and Analysis - Graphic EQ"
                           && button->getTitle() == button->getButtonText();
    require(menuVisible, "first page must expose the Match and Analysis menu");
    editor.setSnapshotPage(2);
    const auto pump = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil(50); };
    const auto waitForUi = [&](auto ready, const char* failure)
    {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(1);
        if (!ready()) std::cout << "Waiting for UI: " << failure << '\n';
        while (!ready() && std::chrono::steady_clock::now() < deadline) pump();
        require(ready(), failure);
    };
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
            if (button->getButtonText().startsWith("Match and Analysis - ")) workflow = button;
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
    const auto clickValue = [&](juce::Slider& slider, bool vertical)
    {
        const auto bounds = slider.getBounds();
        const auto position = vertical ? juce::Point<int>(bounds.getCentreX(), bounds.getBottom() + 12)
                                       : juce::Point<int>(bounds.getRight() + 40, bounds.getCentreY());
        auto* label = dynamic_cast<juce::Label*>(editor.getComponentAt(position));
        require(label && !label->getWantsKeyboardFocus(), "numeric value lacks a pointer shortcut");
        const auto point = label->getLocalPoint(&editor, position).toFloat();
        const auto release = [&](juce::Point<float> end)
        {
            const auto now = juce::Time::getCurrentTime();
            static_cast<juce::Component*>(label)->mouseUp({ juce::Desktop::getInstance().getMainMouseSource(), end,
                Mods(Mods::leftButtonModifier), 1.0f, 0, 0, 0, 0, label, label, now, point, now, 1, false });
        };
        slider.grabKeyboardFocus();
        waitForUi([&] { return slider.hasKeyboardFocus(true); }, "slider not active before pointer test");
        release({ -1.0f, point.y });
        require(slider.isVisible() && slider.hasKeyboardFocus(true), "release outside label opened exact entry");
        release(point);
        require(!slider.isVisible(), "numeric label did not replace slider with exact entry");
        waitForUi([] {
            return dynamic_cast<juce::TextEditor*>(juce::Component::getCurrentlyFocusedComponent()) != nullptr;
        }, "clicking numeric value did not open exact entry");
        key(Key::escapeKey);
        require(slider.hasKeyboardFocus(true), "cancel did not return focus to the slider");
    };
    clickValue(*gain, false);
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
            waitForUi([&] { return near(gain->getValue(), 0); }, "gain reset");
            juce::Component::SafePointer<juce::TextEditor> draft(open(*gain));
            if (edited) draft->insertTextAtCaret("-3");
            automate(6);
            waitForUi([&] { return near(gain->getValue(), 6); }, "host gain change");
            require(draft && draft->getText() == (edited ? juce::String("-3") : gain->formatValue(6, false)),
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
            waitForUi([&] { return draft == nullptr; }, "exact entry close");
            parameter.removeListener(&counts);
            const bool commit = edited && action != Exit::blur && action != Exit::escape;
            const auto actual = processor.continuousValue(kCorrectionGainIndex);
            const bool correct = near(actual, commit ? -3 : 6) && counts.starts == int(commit)
                && counts.ends == int(commit) && counts.changes == int(commit);
            if (!correct)
                std::cerr << "Gain exit " << int(action) << ", edited " << edited << ", host " << actual
                          << ", slider " << gain->getValue() << ", gestures " << counts.starts
                          << "/" << counts.ends << "/" << counts.changes << std::endl;
            require(correct, "incorrect exact editor commit, automation gesture or cancellation");
            auto* focus = juce::Component::getCurrentlyFocusedComponent();
            if (!focus || !gain->isVisible() || !editor.hasKeyboardFocus(true))
                std::cerr << "Exact exit " << int(action) << ", edited " << edited
                          << ", foreground " << juce::Process::isForegroundProcess()
                          << ", focus " << (focus ? focus->getTitle() : "none") << '\n';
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
    const auto beforeBypass = processor.soloSelection();
    key('B');
    require(status->getText().contains("Bypassed") && !status->getText().contains("Playback and rendering use"),
            "bypassed Solo described as audible");
    key('B');
    require(processor.soloSelection() == beforeBypass && warns(status->getText()), "bypass lost Solo or its warning");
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
    clickValue(*band, true);
    const auto original = band->getValue();
    auto* fractional = open(*band);
    fractional->insertTextAtCaret("-3.141");
    key(Key::returnKey);
    require(near(processor.bandValueDb(2), -3.141), "signed entry changed on commit");
    key(Key::upKey);
    key(Key::pageDownKey);
    require(near(processor.bandValueDb(2), -8.141), "fractional keyboard steps changed sign or precision");
    processor.setBandValueDb(2, original);
    pump();
    require(!editor.searching(), "spectrum collection started without a request");
    const auto beforeSearch = processor.manualGainsCopy();
    key('A');
    processor.setContinuousFromUi(kCorrectionResolutionIndex, 120);
    editor.advanceSearchForTest();
    require(!editor.searching(), "resolution change did not cancel analysis");
    processor.setContinuousFromUi(kCorrectionResolutionIndex, 30);
    key('A');
    require(editor.searching() && status->getText().contains("A finishes"), "missing search status");
    key('F');
    key(Key::escapeKey);
    require(editor.searching() && !editor.snapshotFrequency().isVisible(), "Escape in Find cancelled analysis");
    key(Key::escapeKey);
    require(!editor.searching() && !status->getText().contains("A finishes"), "stale search status");
    processor.setNonRealtime(true);
    key('A');
    require(editor.searching(), "offline setup alone disabled search");
    {
        juce::AudioBuffer<float> silent(2, 128);
        juce::MidiBuffer events;
        silent.clear();
        processor.processBlock(silent, events);
    }
    editor.advanceSearchForTest();
    require(!editor.searching(), "offline render left search running");
    processor.reset();
    require(!processor.renderingOffline(), "stopped render still blocks the editor");
    processor.setNonRealtime(false);
    const auto findPeak = [&](bool single = false, bool loseFocus = false)
    {
        key('A');
        require(editor.searching(), "peak search did not start");
        key('A', Mods::shiftModifier);
        require(editor.snapshotReadout() == "Searching.", "stale result during search");
        if (loseFocus) juce::Component::unfocusAllComponents();
        juce::AudioBuffer<float> audio(2, 4096);
        juce::MidiBuffer midi;
        for (int n = 0; editor.searching() && n < 240; ++n)
        {
            for (int i = 0; i < audio.getNumSamples(); ++i)
            {
                const auto t = (4096 * n + i) * juce::MathConstants<double>::twoPi / 48000;
                const double other = single ? 0 : 0.05 * std::sin(375 * t) + 0.02 * std::sin(3000 * t);
                const auto sample = float(0.2 * std::sin(1000 * t) + other);
                audio.setSample(0, i, sample);
                audio.setSample(1, i, -sample);
            }
            processor.processBlock(audio, midi);
            editor.advanceSearchForTest();
        }
        require(!editor.searching() && editor.snapshotReadout().contains("band 17")
                && beforeSearch == processor.manualGainsCopy(), "analysis changed EQ or chose wrong band");
    };
    key('S');
    key('L');
    const auto lockedRange = processor.soloSelection();
    findPeak(true);
    key('U');
    require(processor.soloSelection() == lockedRange && band->hasKeyboardFocus(true)
            && editor.snapshotReadout().contains("Band locked."), "single peak lost lock feedback");
    key('L');
    for (int code : { 'W', 'U' })
        for (int mods : { 0, int(Mods::shiftModifier) })
        {
            editor.setSnapshotPage(3);
            band->grabKeyboardFocus();
            key(code, mods);
            const auto* current = dynamic_cast<ToneTraceBandSlider*>(juce::Component::getCurrentlyFocusedComponent());
            require(current && current->bandIndex() == 16 && processor.soloSelection().first == 16
                    && editor.snapshotReadout().contains("1002 Hz") && !editor.searching()
                    && beforeSearch == processor.manualGainsCopy(), "single peak failed to recall fader and Solo");
        }
    key('S');
    editor.setSnapshotPage(3);
    band->grabKeyboardFocus();
    findPeak(true, true);
    require(!editor.hasKeyboardFocus(true), "automatic result stole external focus");
    band->grabKeyboardFocus();
    key('W');
    require(!processor.soloSelection().range.active() && !band->hasKeyboardFocus(true)
            && editor.snapshotReadout().contains("band 17"), "single peak did not move without Solo");
    editor.setSnapshotPage(3);
    band->grabKeyboardFocus();
    key('S');
    key('L');
    findPeak();
    require(processor.soloSelection() == lockedRange, "search moved locked Solo");
    require(band->hasKeyboardFocus(true), "search lost focus on locked band");
    require(editor.snapshotReadout().contains("Band locked."), "search omitted lock feedback");
    key('W');
    require(editor.snapshotReadout().contains("375 Hz") && processor.soloSelection() == lockedRange
            && band->hasKeyboardFocus(true), "browsing moved locked Solo");
    key('L');
    const auto* unlocked = dynamic_cast<ToneTraceBandSlider*>(juce::Component::getCurrentlyFocusedComponent());
    require(unlocked && unlocked->bandIndex() == 12 && processor.soloSelection().first == 12
            && !processor.soloSelection().locked, "unlock did not follow the browsed peak");
    findPeak();
    key('U');
    require(editor.snapshotReadout().contains("3000 Hz") && processor.soloSelection().first > 16, "higher peak");
    key('U', Mods::shiftModifier);
    key('W');
    require(editor.snapshotReadout().contains("375 Hz") && processor.soloSelection().first < 16, "weaker peak");
    key('W', Mods::shiftModifier);
    require(!editor.searching() && beforeSearch == processor.manualGainsCopy(), "browsing changed EQ or restarted");
    require(processor.soloSelection().first == 16 && processor.soloSelection().count == 1,
            "unlocked Solo did not follow peak");
    key('S');
    key('A', Mods::shiftModifier);
    require(!editor.searching() && editor.snapshotReadout().contains("band 17"), "repeat began a new search");
    editor.setSnapshotPage(3);
    band->grabKeyboardFocus();
    findPeak();
    const auto* found = dynamic_cast<ToneTraceBandSlider*>(juce::Component::getCurrentlyFocusedComponent());
    require(found && found->bandIndex() == 16 && !processor.soloSelection().range.active(),
            "peak search did not focus without Solo");
    require(editor.queuedSpeech() == editor.snapshotReadout() && editor.queuedSpeech().contains("1002 Hz"),
            "focus change lost detected frequency");
    key('U');
    key('U');
    require(editor.snapshotReadout().contains("375 Hz"), "frequency wrap");
    key('W', Mods::shiftModifier);
    require(editor.snapshotReadout().contains("band 17"), "strength order lost after frequency wrap");
    key('A');
    key(Key::escapeKey);
    key(Key::rightKey);
    key('A', Mods::shiftModifier);
    require(editor.queuedSpeech() == "1002 Hz, band 17", "cancel made repeat follow the fader");
    key(Key::leftKey);
    key('S');
    key('L');
    key('W');
    key(Key::rightKey);
    key('L');
    require(processor.soloSelection().first == 17 && !processor.soloSelection().locked,
            "an older browsed peak overrode subsequent band navigation");
    key('S');
    key('W', Mods::shiftModifier);
    require(editor.snapshotReadout().contains("1002 Hz"), "could not return to strongest peak");
    key(Key::upKey);
    key('N');
    require(processor.manualGainsCopy()[16] == 0.0, "neutral shortcut lost after analysis");
    processor.setBandValueDb(16, beforeSearch[16]);
    editor.setSnapshotPage(3);
    band->grabKeyboardFocus();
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
    for (int count : { 10, 120, 30 })
    {
        processor.setContinuousFromUi(kCorrectionResolutionIndex, count);
        pump();
        key('A', Mods::shiftModifier);
        const auto expectedBand = count == 10 ? 6 : count == 120 ? 68 : 17;
        require(editor.snapshotReadout() == "1002 Hz, band " + juce::String(expectedBand)
                && workflow->hasKeyboardFocus(true) && !editor.searching(), "repeat used a stale grid or moved focus");
    }
    band = nullptr;
    for (auto* child : editor.getChildren())
        if (auto* slider = dynamic_cast<ToneTraceBandSlider*>(child); slider && slider->bandIndex() == 2)
            band = slider;
    require(band, "missing rebuilt fader");
    editor.setSnapshotPage(3);
    const auto originalLow = processor.continuousValue(kCorrectionRangeLowIndex);
    processor.setContinuousFromUi(kCorrectionRangeLowIndex, 500);
    pump();
    require(band->getTitle().contains("outside correction range") && band->isEnabled(), "masked fader missing warning");
    processor.setContinuousFromUi(kCorrectionRangeLowIndex, originalLow);
    pump();
    require(!band->getTitle().contains("outside correction range"), "stale range warning");
    editor.setSnapshotPage(1);
    workflow->grabKeyboardFocus();
    key(Key::tabKey, Mods::shiftModifier);
    auto* page = juce::Component::getCurrentlyFocusedComponent();
    require(page && page->getExplicitFocusOrder() == 1, "Shift+Tab from Match and Analysis must reach the page selector");
    key(Key::tabKey);
    require(workflow->hasKeyboardFocus(true), "Tab from the Capture selector must reach Match and Analysis");
    require(workflow->getTitle() == "Match and Analysis - Graphic EQ", "manual EQ workflow label");
    // Dispatch to the editor window, never to a popup. Exercise the same
    // message translation and modal key routing as the embedded editor.
    const auto menuKey = [&](int code)
    {
       #if JUCE_WINDOWS
        const auto window = static_cast<HWND>(editor.getWindowHandle());
        require(GetFocus() == window, "workflow lost the editor keyboard focus");
        const int vk = code == Key::upKey ? VK_UP : code == Key::downKey ? VK_DOWN
                     : code == Key::rightKey ? VK_RIGHT : code == Key::leftKey ? VK_LEFT
                     : code == Key::escapeKey ? VK_ESCAPE : code == Key::spaceKey ? VK_SPACE : VK_RETURN;
        const auto flags = LPARAM(1 | (MapVirtualKeyW(vk, MAPVK_VK_TO_VSC) << 16));
        require(PostMessageW(window, WM_KEYDOWN, vk, flags) && PostMessageW(window, WM_KEYUP, vk, flags | 0xc0000000),
                "could not queue editor key");
        pump();
       #else
        key(code);
       #endif
    };
    const auto popup = [&]()
    {
        auto* menu = juce::Component::getCurrentlyModalComponent();
        require(menu && menu->isShowing() && editor.isParentOf(menu) && menu->getPeer() == editor.getPeer(),
                "workflow menu left the editor peer");
        return menu;
    };
    const auto item = [&](const juce::String& name, juce::AccessibilityActionType action)
    {
        for (auto* child : popup()->getChildren())
            if (auto* handler = child->getAccessibilityHandler(); handler && handler->getTitle() == name)
                return handler->getRole() == juce::AccessibilityRole::menuItem
                       && handler->getActions().contains(action);
        return false;
    };
    editor.setSnapshotPage(3);
    band->grabKeyboardFocus();
    key('M', Mods::shiftModifier);
    auto* rootHandler = popup()->getAccessibilityHandler();
    require(rootHandler && rootHandler->getRole() == juce::AccessibilityRole::popupMenu
            && rootHandler->getTitle() == "Match and Analysis menu", "unnamed workflow popup");
    using Action = juce::AccessibilityActionType;
    require(item("Match", Action::showMenu) && item("Analysis", Action::showMenu), "missing accessible submenus");
    menuKey(Key::escapeKey);
    require(workflow->hasKeyboardFocus(true) && !processor.captureActive(), "menu cancel changed focus or workflow");
    const auto chooseFirst = [&](bool analysis, int open)
    {
        menuKey(Key::returnKey);
        auto* root = popup();
        menuKey(analysis ? Key::upKey : Key::downKey);
        menuKey(open);
        require(popup() != root, "submenu did not open");
        saveEditorView(editor, analysis ? (editor.searching() ? "finish-menu" : "analysis-menu") : "match-menu");
        if (analysis)
            require(item(editor.searching() ? "Finish search (A)" : "Find sustained peak (A)", Action::press),
                    "missing accessible search command");
        else
            require(item("Learn Reference", Action::press) && !item("Learn Target", Action::press),
                    "capture prerequisites or accessible command incorrect");
        menuKey(Key::returnKey);
        require(!juce::Component::getCurrentlyModalComponent(), "menu remained open after Enter");
    };
    chooseFirst(true, Key::returnKey);
    require(editor.searching() && !processor.captureActive() && editor.queuedSpeech() == "Search started.",
            "Analysis menu failed to start or announce search");
    chooseFirst(true, Key::rightKey);
    require(!editor.searching() && editor.snapshotReadout() == "Too little audio.",
            "Analysis menu failed to finish search");
    // Manual finish should leave focus on the result, even when the
    // command was invoked from the menu on the first page.
    chooseFirst(true, Key::returnKey);
    juce::AudioBuffer<float> tone(2, 256);
    juce::MidiBuffer events;
    for (int n = 0; n < 48; ++n)
    {
        for (int i = 0; i < 256; ++i)
        {
            const float sample = float(0.1 * std::sin(juce::MathConstants<double>::twoPi * i / 64));
            tone.setSample(0, i, sample);
            tone.setSample(1, i, sample);
        }
        processor.processBlock(tone, events);
    }
    chooseFirst(true, Key::returnKey);
    auto* resultBand = dynamic_cast<ToneTraceBandSlider*>(juce::Component::getCurrentlyFocusedComponent());
    require(resultBand && editor.queuedSpeech().startsWith("750 Hz"), "menu finish lost peak focus or feedback");
    editor.setSnapshotPage(1);
    workflow->grabKeyboardFocus();
    dynamic_cast<juce::Button&>(*workflow).triggerClick();
    pump();
    popup();
    menuKey(Key::downKey);
    menuKey(Key::spaceKey);
    require(item("Learn Reference", Action::press), "Space did not open Match");
    menuKey(Key::leftKey);
    require(item("Analysis", Action::showMenu), "Left did not restore root menu");
    menuKey(Key::escapeKey);
    chooseFirst(false, Key::returnKey);
    require(processor.workflowStep() == 1 && workflow->hasKeyboardFocus(true), "Learn Reference failed from popup");
    require(editor.queuedSpeech() == "Learning Reference.", "missing menu capture announcement");
    const auto capture = [&](float treble)
    {
        juce::AudioBuffer<float> block(2, 256);
        juce::MidiBuffer midi;
        for (int n = 0; n < 48000 * 5; n += 256)
        {
            for (int i = 0; i < 256; ++i)
            {
                const double t = juce::MathConstants<double>::twoPi * (n + i) / 48000;
                const auto sample = float(0.1 * std::sin(180 * t) + treble * std::sin(4200 * t));
                for (int ch = 0; ch < 2; ++ch) block.setSample(ch, i, sample);
            }
            processor.processBlock(block, midi);
        }
        pump();
    };
    const auto matchCommand = [&](const char* title, int steps)
    {
        menuKey(Key::returnKey);
        menuKey(Key::downKey);
        menuKey(Key::returnKey);
        require(item(title, Action::press), title);
        while (steps-- > 0) menuKey(Key::downKey);
        menuKey(Key::returnKey);
        require(workflow->hasKeyboardFocus(true), "Match command lost keyboard focus");
    };
    matchCommand("Cancel Capture", 1);
    require(!processor.captureActive() && !processor.referenceReady()
            && editor.queuedSpeech() == "Capture cancelled.", "cancel before first audio block failed");
    chooseFirst(false, Key::returnKey);
    capture(0.05f);
    matchCommand("Learn Target", 1);
    capture(0.02f);
    matchCommand("Cancel Capture", 3);
    require(!processor.captureActive() && processor.referenceReady() && !processor.targetReady()
            && processor.exportableReference().has_value(), "Target cancel lost Reference or retained Target");
    matchCommand("Learn Target", 1);
    require(processor.workflowStep() == 2 && editor.queuedSpeech() == "Learning Target.", "Target command feedback");
    capture(0.02f);
    matchCommand("Correct Target", 2);
    waitForCorrection(processor);
    require(processor.profileActive() && processor.workflowStep() == 3, "Correct command failed");
    matchCommand("Freeze Correction", 2); // Correct is disabled in Preview.
    require(processor.workflowStep() == 4 && editor.queuedSpeech() == "Frozen correction", "Freeze command feedback");
    require(processor.importModel(flatFrozenModel()).ok, "workflow learned model setup");
    pump();
    key('A', Mods::shiftModifier);
    require(editor.snapshotReadout() == "No peak result.", "old peak survived model replacement");
    require(workflow->getTitle() == "Match and Analysis - Graphic EQ (learned curve)", "learned mode accessible title");
    {
        ToneTraceProcessor other;
        other.prepareToPlay(48000, 256);
        {
            ToneTraceEditor closing(other);
            showTestEditor(closing);
            closing.keyPressed(Key('M', Mods(Mods::shiftModifier), 0));
            pump();
            require(closing.isParentOf(juce::Component::getCurrentlyModalComponent()), "missing popup before close");
            closing.getPeer()->handleKeyPress(Key(Key::downKey));
            closing.getPeer()->handleKeyPress(Key(Key::returnKey));
            pump();
        }
        pump();
        require(!juce::Component::getCurrentlyModalComponent() && !other.captureActive(),
                "closing the editor left a modal menu or triggered capture");
    }
    std::cout << "PASS native editor audit, exact transactions, Solo, selection and Trace dispatch\n";
}

// Optional local listening fixture. The synthetic tests above run on every build.
void testPeakDemo(const juce::File& wav)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();
    std::unique_ptr<juce::AudioFormatReader> reader(formats.createReaderFor(wav));
    require(reader && reader->sampleRate == 48000 && reader->lengthInSamples == 104 * 48000,
            "expected the four-section Find the Peaks WAV");
    for (int count : { 30, 120 })
    {
        ToneTraceProcessor processor;
        processor.prepareToPlay(48000, 512);
        processor.setContinuousFromUi(tonetrace::product::kCorrectionResolutionIndex, count);
        ToneTraceEditor editor(processor);
        showTestEditor(editor);
        const auto press = [&](int code, bool shift = false)
        {
            require(editor.getPeer()->handleKeyPress(juce::KeyPress(code,
                juce::ModifierKeys(shift ? int(juce::ModifierKeys::shiftModifier) : 0), 0)), "demo shortcut");
            juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
        };
        const auto check = [&](int hz)
        {
            const auto* slider = dynamic_cast<ToneTraceBandSlider*>(juce::Component::getCurrentlyFocusedComponent());
            const auto text = editor.snapshotReadout();
            std::cout << count << " bands, demo " << text << "\n";
            require(slider && text == juce::String(hz) + " Hz, band " + juce::String(int(slider->bandIndex()) + 1)
                    && !editor.searching(), "demo result and focused band disagree");
        };
        juce::AudioBuffer<float> block(2, 512);
        juce::MidiBuffer midi;
        for (int part = 0; part < 5; ++part)
        {
            if (part == 4) processor.setPeakThresholds({ -45, 6 });
            press('A');
            require(editor.searching(), "demo did not start");
            const auto start = (std::min(part, 3) * 26 + 2) * 48000;
            // One pass at playback speed exercises actual timer dispatch and focus.
            const bool realtime = count == 30 && part == 0;
            const auto began = juce::Time::getMillisecondCounterHiRes();
            for (int pos = 0; editor.searching() && pos < 20 * 48000; pos += 512)
            {
                require(reader->read(&block, 0, 512, start + pos, true, true), "demo read failed");
                processor.processBlock(block, midi);
                if (realtime)
                {
                    const auto due = began + (pos + 512) * 1000.0 / 48000;
                    const int wait = juce::roundToInt(due - juce::Time::getMillisecondCounterHiRes());
                    if (wait > 0) juce::MessageManager::getInstance()->runDispatchLoopUntil(wait);
                }
                else editor.advanceSearchForTest();
            }
            if (realtime)
                std::cout << "Playback timer completed in "
                          << (juce::Time::getMillisecondCounterHiRes() - began) / 1000.0 << " seconds\n";
            switch (part)
            {
                case 0:
                    check(count == 30 ? 1002 : 999);
                    press('W');
                    check(count == 30 ? 1002 : 999);
                    break;
                case 1:
                    check(750);
                    press('W'); check(375);
                    press('W', true); check(750);
                    press('U'); check(3000);
                    press('U', true); check(750);
                    break;
                case 2:
                    check(count == 30 ? 223 : 220);
                    press('U', true); check(2625);
                    break;
                case 3: check(188); break;
                case 4:
                    press('W');
                    require(!editor.searching() && editor.snapshotReadout() == "No sustained peak.",
                            "fixed threshold retained a previous result");
                    break;
            }
        }
    }
}

void testPeakReopen()
{
    ToneTraceProcessor processor;
    processor.prepareToPlay(48000, 512);
    const auto open = [&]
    {
        auto editor = std::make_unique<ToneTraceEditor>(processor);
        showTestEditor(*editor);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
        return editor;
    };
    auto editor = open();
    const auto press = [&](int code, int mods = 0)
    {
        require(editor->getPeer()->handleKeyPress(juce::KeyPress(code, juce::ModifierKeys(mods), 0)),
                "peak recall key unhandled");
        juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
    };
    press('A');
    juce::AudioBuffer<float> audio(2, 512);
    juce::MidiBuffer midi;
    for (int pos = 0; editor->searching() && pos < 20 * 48000; pos += 512)
    {
        for (int i = 0; i < 512; ++i)
        {
            const auto t = (pos + i) * juce::MathConstants<double>::twoPi / 48000;
            const float value = float(0.1 * std::sin(750 * t) + 0.02 * std::sin(375 * t));
            for (int ch = 0; ch < 2; ++ch) audio.setSample(ch, i, value);
        }
        processor.processBlock(audio, midi);
        editor->advanceSearchForTest();
    }
    require(editor->snapshotReadout().startsWith("750 Hz"), "peak reopen fixture failed");
    press('W');
    const auto result = editor->snapshotReadout();
    require(result == "375 Hz, band 13", "weaker peak not selected");
    editor.reset();
    editor = open();
    auto* band = dynamic_cast<ToneTraceBandSlider*>(juce::Component::getCurrentlyFocusedComponent());
    require(!editor->searching() && editor->snapshotReadout() == result && band && band->bandIndex() == 12,
            "recreated editor lost peak readout or focused band");
    press('A', juce::ModifierKeys::shiftModifier);
    require(editor->snapshotReadout() == result, "reopened editor forgot selected peak");
    press('U');
    require(editor->snapshotReadout().startsWith("750 Hz"), "reopened editor lost peak order");
    press('A');
    require(editor->searching(), "replacement search failed");
    editor.reset();
    editor = open();
    press('A', juce::ModifierKeys::shiftModifier);
    require(!editor->searching() && editor->snapshotReadout().startsWith("750 Hz"),
            "closing mid-search lost previous completed result");
    const auto previous = editor->snapshotReadout();
    auto feed = [&](int blocks, bool silent = false)
    {
        for (int n = 0; n < blocks; ++n)
        {
            for (int i = 0; i < 512; ++i)
            {
                const auto value = silent ? 0.0f : float(0.1 * std::sin(juce::MathConstants<double>::twoPi
                                                    * 2625 * (512 * n + i) / 48000));
                for (int channel = 0; channel < 2; ++channel) audio.setSample(channel, i, value);
            }
            processor.processBlock(audio, midi);
        }
    };
    press('A');
    feed(5);
    press(juce::KeyPress::escapeKey);
    require(editor->snapshotReadout() == "Search cancelled.", "Escape did not discard buffered audio");
    press('A', juce::ModifierKeys::shiftModifier);
    require(editor->snapshotReadout() == previous, "Escape lost previous result");
    press('A');
    press('A');
    require(!editor->searching() && editor->snapshotReadout() == "Too little audio.", "empty finish");
    press('A', juce::ModifierKeys::shiftModifier);
    require(editor->snapshotReadout() == previous, "empty finish lost previous result");
    press('A');
    feed(5);
    press('A');
    require(!editor->searching() && editor->snapshotReadout() == "2625 Hz, band 21", "short search did not finish");
    auto* selected = dynamic_cast<ToneTraceBandSlider*>(juce::Component::getCurrentlyFocusedComponent());
    require(selected && selected->bandIndex() == 20, "short search did not focus peak");
    press('S');
    press('L');
    const auto locked = processor.soloSelection();
    press('A');
    feed(35);
    editor->advanceSearchForTest();
    press('A');
    require(editor->snapshotReadout().contains("Band locked.") && processor.soloSelection() == locked,
            "early search ignored locked Solo");
    press('S');
    processor.setContinuousFromUi(tonetrace::product::kCorrectionResolutionIndex, 120);
    juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
    press('A', juce::ModifierKeys::shiftModifier);
    require(editor->snapshotReadout().startsWith("2625 Hz, band ")
            && editor->snapshotReadout() != "2625 Hz, band 21" && !editor->searching(),
            "resolution change lost the measured peak or failed to remap it");
    press('A');
    feed(9, true);
    press('A');
    require(editor->snapshotReadout() == "No sustained peak.", "short silence qualified");
    std::cout << "PASS early finish, silence, locked Solo, Escape and empty input\n";
    ToneTraceProcessor other;
    ToneTraceEditor separate(other);
    separate.keyPressed(juce::KeyPress('A', juce::ModifierKeys::shiftModifier, 0));
    require(separate.snapshotReadout() == "No peak result.", "peak results leaked between instances");
    std::cout << "PASS peak list, selection, fader and readout after editor recreation and instance isolation\n";
}

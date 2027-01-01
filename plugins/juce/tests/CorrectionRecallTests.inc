// Included in ProcessorStateTests.cpp inside its anonymous namespace.
void waitForCorrection(ToneTraceProcessor& processor)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    // Timer delivery is not guaranteed within one dispatch interval. A host
    // write can still be queued before there is a rebuild to report.
    const auto settled = [&] {
        return !ToneTraceBandTestAccess::hasPendingBandWrites(processor)
            && !processor.analysisBusy() && processor.correctionNotice().isEmpty();
    };
    do juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
    while (!settled() && std::chrono::steady_clock::now() < deadline);
    require(settled(),
            "correction did not settle");
}

void testCorrectionAgreement()
{
    using namespace tonetrace::product;
    using namespace tonetrace::jucebridge;
    struct Listener final : juce::AudioProcessorListener
    {
        int edits = 0;
        void audioProcessorParameterChanged(juce::AudioProcessor*, int index, float) override
        {
            if (index == 11) ++edits;
        }
        void audioProcessorChanged(juce::AudioProcessor*, const ChangeDetails& d) override
        {
            if (d.nonParameterStateChanged) ++edits;
        }
    } listener;
    int failures = 0;
    const auto check = [&](bool ok, const char* name)
    {
        if (!ok) { ++failures; std::cerr << "Mismatch: " << name << '\n'; }
    };
    {
        auto model = flatFrozenModel();
        model.analysisLowHz = model.nodes.front().frequencyHz = 21;
        model.analysisHighHz = model.nodes.back().frequencyHz = 1009;
        model.resolution = 3;
        ToneTraceProcessor p;
        p.prepareToPlay(48000, 256);
        require(p.importModel(model).ok, "endpoint import");
        p.setContinuousFromUi(kMaximumCorrectionIndex, 30);
        waitForCorrection(p);
        check(p.setBandValueDb(2, 30).wasOk(), "endpoint edit");
        waitForCorrection(p);
        const auto state = p.bandDisplayState();
        check(state.frequenciesHz.back() == 1009 && !state.outsideRange(state.frequenciesHz.back())
              && near(p.bandValueDb(2), 30), "1009 Hz fader");
        const auto snapshot = p.profileSnapshotCopy();
        const auto settings = p.graphRenderSettings();
        check(near(tonetrace::ui::displayedCorrectionDb(snapshot.get(), settings, 30, 1009), 30), "endpoint graph");
        ToneTraceEditor view(p);
        view.setSnapshotPage(3);
        view.keyPressed(juce::KeyPress('T'));
        view.keyPressed(juce::KeyPress('F'));
        view.snapshotFrequency().setText("1009");
        view.snapshotFrequency().onReturnKey();
        // An offscreen component has no desktop peer to dispatch focus.
        for (auto* child : view.getChildren())
            if (auto* fader = dynamic_cast<ToneTraceBandSlider*>(child); fader && fader->bandIndex() == 2)
                fader->onFocus(2);
        check(view.snapshotReadout().contains("1009.000 Hz, Final 30.000 dB"), "endpoint Trace");
        p.setContinuousFromUi(kCorrectionRangeHighIndex, 900);
        waitForCorrection(p);
        check(p.bandDisplayState().outsideRange(1009) && p.bandValueDb(2) == 0, "masked endpoint");
        auto grid = *snapshot;
        for (const auto [low, high] : { std::pair{21., 1009.}, {37.125, 13892.7}, {92.3, 92.9} })
        {
            grid.uncappedModel.analysisLowHz = low;
            grid.uncappedModel.analysisHighHz = high;
            bool exact = bandFrequencyHz(&grid, 0, 1) == std::sqrt(low * high);
            for (size_t n = 2; n <= 120; ++n)
                exact &= bandFrequencyHz(&grid, 0, n) == low && bandFrequencyHz(&grid, n - 1, n) == high;
            check(exact, "grid endpoints");
        }
    }
    ToneTraceProcessor manual;
    manual.prepareToPlay(32000, 256);
    manual.addListener(&listener);
    manual.setBandValueDb(0, 12);
    waitForCorrection(manual);
    manual.setBandValueDb(0, 12);
    waitForCorrection(manual);
    manual.removeListener(&listener);
    std::cout << "Host notifications for one edit and repeat: " << listener.edits << '\n';
    check(listener.edits == 1, "host dirty");
    check(manual.bandDisplayState().outsideRange(20000), "Nyquist mask");
    for (int rate : { 32000, 48000 })
    {
        auto settings = manual.graphRenderSettings();
        settings.sampleRate = rate;
        settings.manualGains = { 12, -12 };
        for (double hz : { 10., 20., 1000., 15984., 16000., 20000., 22000. })
        {
            const auto plotted = tonetrace::ui::displayedCorrectionDb(nullptr, settings, 60, hz);
            const auto expected = tonetrace::evaluateCorrectionAt(manualBase(2), 60, settings, hz);
            if (!near(plotted, expected.outputDb))
                std::cerr << "Graph " << rate << " Hz rate, " << hz << " Hz: " << plotted << " vs " << expected.outputDb << '\n';
            check(near(plotted, expected.outputDb), "manual graph");
        }
    }
    for (int sign : { 1, -1 })
    {
        ToneTraceProcessor eq;
        eq.prepareToPlay(48000, 256);
        auto learned = flatFrozenModel();
        for (auto& node : learned.nodes) node.gainDb = 12 * sign;
        require(eq.importModel(learned).ok, "strength example import");
        require(eq.setBandValueDb(16, 8 * sign).wasOk(), "strength example edit");
        eq.setContinuousFromUi(kCorrectionStrengthIndex, 0.5);
        waitForCorrection(eq);
        check(near(eq.bandValueDb(16), 2 * sign, 0.001), "Strength must retain the signed manual adjustment");

        CorrectionEdits edits;
        edits.maximumCorrectionDb = 6;
        edits.manualGains.assign(30, 0);
        edits.manualGains[16] = 6 * sign;
        require(eq.importModel(learned, &edits).ok, "asymmetric fixture");
        waitForCorrection(eq);
        check(near(eq.bandValueDb(16), 12 * sign, 0.001), "extended initial gain");
        require(eq.setBandValueDb(16, 8 * sign).wasOk(), "inward edit");
        waitForCorrection(eq);
        juce::MemoryBlock state;
        eq.getStateInformation(state);
        ToneTraceProcessor recalled;
        require(recalled.restoreState(state.getData(), int(state.getSize())), "restore retained endpoints");
        recalled.prepareToPlay(48000, 256);
        waitForCorrection(recalled);
        for (auto* instance : { &eq, &recalled })
        {
            auto& host = dynamic_cast<juce::RangedAudioParameter&>(*instance->getParameters()[27]);
            const float end = sign > 0 ? 1.f : 0.f;
            check(near(host.convertFrom0to1(end), 12 * sign, 0.001)
                  && near(host.convertFrom0to1(1 - end), -6 * sign, 0.001), "retained host limits");
            host.setValueNotifyingHost(0.5f);
            waitForCorrection(*instance);
            check(near(instance->bandValueDb(16), 0, 0.001), "centre did not neutralize");
            host.setValueNotifyingHost(end);
            waitForCorrection(*instance);
            check(near(instance->bandValueDb(16), 12 * sign, 0.001), "host cannot return to original limit");
            require(instance->neutralizeBand(16).wasOk(), "clear before changing limit");
            instance->setContinuousFromUi(kMaximumCorrectionIndex, 9);
            waitForCorrection(*instance);
            check(near(host.convertFrom0to1(end), 9 * sign, 0.001), "stale extension after limit change");
        }
    }
    for (int sign : { 1, -1 })
    {
        ToneTraceProcessor p;
        p.prepareToPlay(48000, 256);
        auto model = flatFrozenModel();
        model.analysisLowHz = model.nodes.front().frequencyHz = 50;
        model.resolution = 3;
        for (auto& node : model.nodes) node.gainDb = sign * 18;
        require(p.importModel(model).ok, "agreement fixture");
        require(p.setBandValueDb(1, -18 * sign).wasOk(), "initial trim");
        waitForCorrection(p);
        const auto compare = [&](ToneTraceProcessor& processor)
        {
            const auto snapshot = processor.profileSnapshotCopy();
            const auto state = processor.bandDisplayState();
            for (std::size_t i = 0; i < state.finalDb.size(); ++i)
            {
                const auto at = tonetrace::evaluateCorrectionAt(snapshot->uncappedModel,
                    snapshot->matchSettings.maximumCorrectionDb, snapshot->renderSettings, state.frequenciesHz[i]);
                check(near(state.finalDb[i], at.tonalDb, 1e-6)
                      && near(processor.bandValueDb(i), at.tonalDb, 1e-6), "fader vs engine");
            }
        };
        for (const auto& [control, value] : std::vector<std::pair<std::size_t, double>> {
                 { kCorrectionStrengthIndex, -1 }, { kCorrectionSharpnessIndex, 1.5 },
                 { kMaximumCorrectionIndex, 6 }, { kCorrectionResolutionIndex, 5 } })
        {
            p.setContinuousFromUi(control, value);
            waitForCorrection(p);
            compare(p);
            if (control != kCorrectionStrengthIndex) continue;
            const auto ir = p.exportableImpulseResponse();
            require(ir && !ir->channels.empty(), "missing impulse");
            double re = 0, im = 0;
            std::uint64_t fingerprint = 0;
            int n = 0;
            for (double x : ir->channels.front())
            {
                const auto phase = juce::MathConstants<double>::twoPi * n++ / 48;
                re += x * std::cos(phase);
                im += x * std::sin(phase);
                std::uint64_t bits;
                std::memcpy(&bits, &x, sizeof(bits));
                fingerprint = fingerprint * 31 + bits;
            }
            const double db = 20 * std::log10(std::hypot(re, im));
            std::cout << "1 kHz fader " << p.bandValueDb(1) << ", trim " << p.manualGainsCopy()[1]
                      << ", IR " << db << ", fingerprint " << fingerprint << '\n';
            check(near(db, -54 * sign, 0.2), "IR response");
            auto& hostBand = dynamic_cast<juce::RangedAudioParameter&>(*p.getParameters()[12]);
            check(near(hostBand.convertFrom0to1(hostBand.getValue()), p.bandValueDb(1), 0.0005),
                  "automation does not reflect the learned total");
            const auto range = p.bandDisplayState().editRange(1);
            check(near(hostBand.convertFrom0to1(0), range.getStart(), 0.0005)
                  && near(hostBand.convertFrom0to1(1), range.getEnd(), 0.0005)
                  && near(hostBand.convertFrom0to1(0.25f), range.getStart() / 2, 0.0005)
                  && near(hostBand.convertFrom0to1(0.75f), range.getEnd() / 2, 0.0005)
                  && near(hostBand.convertFrom0to1(0.5f), 0), "learned host range or dB position");
            check(near(range.getStart(), sign > 0 ? -54 : -18)
                  && near(range.getEnd(), sign > 0 ? 18 : 54), "expanded fader end");
            check(describeEq(model, p.graphRenderSettings(), 18).find("54.00 dB") != std::string::npos,
                  "combined correction missing from report");
            ToneTraceEditor editor(p);
            editor.setSnapshotPage(3);
            int mapped = 0;
            for (auto* child : editor.getChildren())
                if (auto* fader = dynamic_cast<ToneTraceBandSlider*>(child); fader && fader->isVisible())
                {
                    ++mapped;
                    check(near(fader->valueToProportionOfLength(0), 0.5), "zero alignment");
                    check(near(fader->valueToProportionOfLength(fader->getMinimum()), 0)
                          && near(fader->valueToProportionOfLength(fader->getMaximum()), 1), "full travel");
                    check(near(fader->proportionOfLengthToValue(0.25), fader->getMinimum() / 2)
                          && near(fader->proportionOfLengthToValue(0.75), fader->getMaximum() / 2), "mouse scale");
                }
            check(mapped == 3, "missing fader geometry");
            editor.keyPressed(juce::KeyPress('T'));
            editor.keyPressed(juce::KeyPress('F'));
            editor.snapshotFrequency().setText("1k");
            editor.snapshotFrequency().onReturnKey();
            for (auto* child : editor.getChildren())
                if (auto* fader = dynamic_cast<ToneTraceBandSlider*>(child); fader && fader->bandIndex() == 1)
                {
                    check(near(fader->getValue(), -54 * sign), "visible slider value");
                    fader->onFocus(1);
                }
            check(editor.snapshotReadout().contains("trim " + juce::String(-36.0 * sign, 3) + " dB"),
                  "Trace lost the retained trim");
        }
        p.setToggleFromUi(kFullCorrectionRangeIndex, true);
        waitForCorrection(p);
        compare(p);
        juce::MemoryBlock saved;
        p.getStateInformation(saved);
        ToneTraceProcessor restored;
        restored.prepareToPlay(48000, 256);
        require(restored.restoreState(saved.getData(), int(saved.getSize())), "agreement recall");
        waitForCorrection(restored);
        compare(restored);
        require(restored.neutralizeBand(2).wasOk(), "neutralize");
        waitForCorrection(restored);
        check(near(restored.bandValueDb(2), 0), "neutralization");
    }
    require(!failures, "correction agreement");
}

void testResolutionRecall()
{
    using namespace tonetrace::jucebridge;
    const auto resize = [](ToneTraceProcessor& p, int count)
    {
        p.setContinuousFromUi(tonetrace::product::kCorrectionResolutionIndex, count);
        waitForCorrection(p);
        require(p.bandCount() == count, "resolution did not change");
    };
    for (bool learned : { false, true })
    {
        ToneTraceProcessor p;
        p.prepareToPlay(48000, 256);
        if (learned) require(p.importModel(flatFrozenModel()).ok, "learned fixture failed");
        resize(p, 120);
        for (const auto& [index, gain] : std::vector<std::pair<int, double>> {
                 { 1, 12 }, { 2, -12 }, { 67, -9 }, { 97, 6 } })
        {
            require(p.setBandValueDb(index, gain).wasOk(), "band edit failed");
            waitForCorrection(p);
        }
        const auto original = p.manualGainsCopy();
        resize(p, 80);
        const auto reduced = p.manualGainsCopy();
        require(reduced[1] == -12 && reduced[44] == -9 && reduced[64] == 6,
                "wrong collision or lost isolated edit");
        juce::MemoryBlock state;
        p.getStateInformation(state);
        const auto file = p.exportableModel(true);
        require(file && file->edits && file->edits->sourceBands == original, "missing source edits");
        const auto model = deserializeModelFile(serializeModelFile(*file));

        ToneTraceProcessor project, imported;
        require(project.restoreState(state.getData(), static_cast<int>(state.getSize())), "restore failed");
        project.prepareToPlay(48000, 256);
        imported.prepareToPlay(48000, 256);
        resize(imported, 80);
        auto& pending = dynamic_cast<juce::RangedAudioParameter&>(*imported.getParameters()[12]);
        pending.setValueNotifyingHost(pending.convertTo0to1(7.0f));
        require(imported.importModel(model.model, &*model.edits).ok, "model import failed");
        for (auto* instance : { &p, &project, &imported })
        {
            waitForCorrection(*instance);
            require(instance->manualGainsCopy() == reduced, "reduced EQ changed on recall");
            resize(*instance, 1);
            require(instance->manualGainsCopy().front() == -12, "tie at one band");
            resize(*instance, 80);
            require(instance->manualGainsCopy() == reduced, "intermediate change accumulated");
            resize(*instance, 120);
            require(instance->manualGainsCopy() == original, "original edits missing on return");
            resize(*instance, 80);
            require(instance->setBandValueDb(1, -3).wasOk(), "group edit failed");
            waitForCorrection(*instance);
            require(instance->bandValueDb(1) == -3, "losing edit resurfaced");
            resize(*instance, 120);
            auto expected = original;
            expected[1] = 0;
            expected[2] = -3;
            require(instance->manualGainsCopy() == expected, "group edit damaged other bands");
            resize(*instance, 80);
            require(instance->neutralizeBand(1).wasOk(), "group clear failed");
            waitForCorrection(*instance);
            resize(*instance, 120);
            expected[2] = 0;
            require(instance->manualGainsCopy() == expected, "group clear resurrected a hidden edit");
        }
    }
}

void testCorrectionRecallAudit()
{
    using namespace tonetrace::product;
    const tonetrace::monitor::Selection solo { { 600.0f, 900.0f }, 15, 1, true };
    const auto automate = [](ToneTraceProcessor& p, std::size_t index, float value)
    {
        auto& param = p.continuousParameter(index);
        param.setValueNotifyingHost(param.convertTo0to1(value));
    };
    const auto restore = [](ToneTraceProcessor& p, const juce::MemoryBlock& state)
    {
        require(p.restoreState(state.getData(), static_cast<int>(state.getSize())),
                "failed to load correction state");
    };
    const auto checkLive = [](ToneTraceProcessor& p, const std::vector<double>& expected)
    {
        // Run complete blocks to finish any queued convolution or monitor fades.
        juce::AudioBuffer<float> block(2, 256);
        juce::MidiBuffer midi;
        for (int i = 0; i < 64; ++i)
        {
            block.clear();
            p.processBlock(block, midi);
        }
        p.reset();
        for (std::size_t pos = 0; pos < expected.size() + 256; pos += 256)
        {
            block.clear();
            if (pos == 0) block.setSample(0, 0, 0.125f);
            p.processBlock(block, midi);
            for (int i = 0; i < 256; ++i)
            {
                const auto frame = pos + static_cast<std::size_t>(i);
                const auto value = frame < expected.size() ? expected[frame] : 0.0;
                if (!near(block.getSample(0, i), 0.125 * value, 3.0e-6))
                {
                    std::cerr << "Impulse frame " << frame << " expected " << 0.125 * value
                              << " got " << block.getSample(0, i) << " (" << p.correctionNotice() << ")\n";
                    require(false, "live impulse differs from accepted correction");
                }
            }
        }
    };
    const auto checkBlocked = [&solo](ToneTraceProcessor& p, bool learned)
    {
        juce::String error;
        const auto notice = p.correctionExportError();
        require(notice.isNotEmpty() && !p.exportableImpulseResponse(&error) && error == notice,
                "full IR ignored invalid or pending correction after preflight");
        p.setSoloSelection(solo);
        error.clear();
        require(!p.exportableImpulseResponse(&error, solo.range) && error == notice,
                "Solo IR ignored invalid or pending correction after preflight");
        p.setSoloSelection({});
        require(!p.exportableModel(true), "exported uncommitted model edits");
        const auto base = p.exportableModel(false);
        require(learned ? (base && !base->edits) : !base, "incorrect learned-only export eligibility");
    };

    for (bool learned : { false, true })
    {
        ToneTraceProcessor source;
        source.prepareToPlay(48000, 256);
        source.setToggleFromUi(kToneNotificationsIndex, false);
        if (learned)
        {
            auto model = flatFrozenModel();
            model.nodes[1].gainDb = 5.0;
            require(source.importModel(model).ok, "could not create learned recall fixture");
        }
        source.setBandValueDb(15, 9.0);
        waitForCorrection(source);
        source.setBandValueDb(22, -9.0);
        waitForCorrection(source);
        const auto low = source.continuousParameter(kCorrectionRangeLowIndex).get();
        const auto high = source.continuousParameter(kCorrectionRangeHighIndex).get();
        const auto full = source.exportableImpulseResponse();
        require(full && source.correctionExportError().isEmpty(), "valid export preflight failed");
        checkLive(source, full->channels.front());
        source.setNonRealtime(true);
        checkLive(source, full->channels.front());
        source.setNonRealtime(false);

        // Save on the same message-thread turn as the host change, before the
        // settings observer runs. The requested valid change must survive reload.
        automate(source, kCorrectionRangeHighIndex, 1000);
        checkBlocked(source, learned);
        juce::MemoryBlock pending;
        source.getStateInformation(pending);
        waitForCorrection(source);
        const auto limited = source.exportableImpulseResponse();
        require(limited && !sameAudio(*full, *limited), "range fixture did not change the correction");
        const auto& applied = limited->channels.front();
        require(!applied.empty()
                && std::any_of(applied.begin() + 1, applied.end(), [](double v) { return std::abs(v) > 1.0e-5; }),
                "range fixture is dry");
        checkLive(source, applied);
        const auto edits = source.exportableModel(true);
        require(edits && edits->edits && edits->edits->manualOnly == !learned
                && near(edits->edits->rangeHighHz, 1000, 0.01)
                && edits->edits->manualGains == source.manualGainsCopy(),
                "applied model edits differ from active settings");

        source.setSoloSelection(solo);
        juce::String error;
        const auto filtered = source.exportableImpulseResponse(&error, solo.range);
        require(filtered && !sameAudio(*limited, *filtered), "Solo export did not filter the correction");
        checkLive(source, filtered->channels.front());
        source.setNonRealtime(true);
        checkLive(source, filtered->channels.front());
        source.setNonRealtime(false);
        source.setSoloSelection({});
        require(!source.exportableImpulseResponse(&error, solo.range) && error.isNotEmpty(),
                "stale Solo selection survived final export");
        require(source.correctionExportError().isEmpty(), "valid limited export preflight failed");

        automate(source, kCorrectionRangeLowIndex, 2000);
        juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
        checkBlocked(source, learned);
        checkLive(source, applied);
        juce::MemoryBlock crossed;
        source.getStateInformation(crossed);
        for (bool prepared : { false, true })
        {
            ToneTraceProcessor reopened;
            if (prepared) reopened.prepareToPlay(48000, 256);
            restore(reopened, crossed);
            if (!prepared) reopened.prepareToPlay(48000, 256);
            juce::MessageManager::getInstance()->runDispatchLoopUntil(100);
            require(reopened.profileActive() == learned
                    && near(reopened.continuousValue(kCorrectionRangeLowIndex), 2000, 0.01)
                    && near(reopened.continuousValue(kCorrectionRangeHighIndex), 1000, 0.01)
                    && reopened.correctionNotice().isNotEmpty(),
                    "restore lost requested invalid range, profile type or notice");
            checkBlocked(reopened, learned);
            checkLive(reopened, applied);

            automate(reopened, kCorrectionRangeLowIndex, low);
            automate(reopened, kCorrectionRangeHighIndex, high);
            waitForCorrection(reopened);
            require(reopened.exportableImpulseResponse() && reopened.exportableModel(true),
                    "export remained blocked after repair");
            checkLive(reopened, full->channels.front());

            ToneTraceProcessor latest;
            if (prepared) latest.prepareToPlay(48000, 256);
            restore(latest, pending);
            if (!prepared) latest.prepareToPlay(48000, 256);
            waitForCorrection(latest);
            require(near(latest.continuousValue(kCorrectionRangeHighIndex), 1000, 0.01),
                    "valid pending range lost during save");
            checkLive(latest, applied);

            // A second edit can land before the message timer resamples the grid.
            // Doubling its 29 intervals preserves every original centre.
            const auto gains = latest.manualGainsCopy();
            automate(latest, kCorrectionResolutionIndex, 59);
            latest.setBandValueDb(5, -3.0);
            waitForCorrection(latest);
            const auto expanded = latest.manualGainsCopy();
            require(gains.size() == 30 && expanded.size() == 59
                    && near(expanded[30], gains[15]) && near(expanded[44], gains[22])
                    && near(latest.bandValueDb(5), -3.0),
                    "band edit before resolution timer moved or lost another band");
            const auto resized = latest.exportableModel(true);
            require(resized && resized->edits && resized->edits->manualGains == expanded,
                    "export used a stale grid after immediate band edit");
        }

        if (!learned)
        {
            // Pre-fix projects contain requests only. Valid requests still rebuild.
            // With crossed limits there is no prior kernel to reconstruct.
            for (const auto* state : { &pending, &crossed })
            {
                auto xml = juce::AudioProcessor::getXmlFromBinary(state->getData(), static_cast<int>(state->getSize()));
                require(xml && xml->hasAttribute("appliedManual"), "manual state lacks applied correction");
                xml->removeAttribute("appliedManual");
                juce::MemoryBlock legacy;
                juce::AudioProcessor::copyXmlToBinary(*xml, legacy);
                ToneTraceProcessor old;
                old.prepareToPlay(48000, 256);
                restore(old, legacy);
                if (state == &crossed)
                {
                    checkBlocked(old, false);
                    checkLive(old, { 1.0 });
                    automate(old, kCorrectionRangeLowIndex, low);
                }
                waitForCorrection(old);
                checkLive(old, applied);
            }

            automate(source, kCorrectionRangeLowIndex, low);
            waitForCorrection(source);
            source.neutralizeBand(15);
            waitForCorrection(source);
            require(source.neutralizeBand(22).wasOk(), "could not clear a masked trim");
            waitForCorrection(source);
            checkLive(source, { 1.0 });
            automate(source, kCorrectionRangeLowIndex, 1000);
            juce::MemoryBlock flat;
            source.getStateInformation(flat);
            ToneTraceProcessor dry;
            restore(dry, flat);
            dry.prepareToPlay(48000, 256);
            checkLive(dry, { 1.0 });
            automate(dry, kCorrectionRangeLowIndex, low);
            waitForCorrection(dry);
            require(!dry.exportableImpulseResponse() && !dry.exportableModel(true),
                    "flat manual state resurrected an old correction");
            checkLive(dry, { 1.0 });
        }
    }
}

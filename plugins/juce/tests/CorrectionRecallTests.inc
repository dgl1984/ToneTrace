// Included in ProcessorStateTests.cpp inside its anonymous namespace.
void waitForCorrection(ToneTraceProcessor& processor)
{
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
    do juce::MessageManager::getInstance()->runDispatchLoopUntil(60);
    while ((processor.analysisBusy() || processor.correctionNotice().isNotEmpty())
           && std::chrono::steady_clock::now() < deadline);
    require(!processor.analysisBusy() && processor.correctionNotice().isEmpty(),
            "correction did not settle");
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
            source.neutralizeBand(22);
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

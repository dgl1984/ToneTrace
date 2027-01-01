# Changelog

Changes to Tone Trace EQ, with the newest first.

## [2.1]

### Find a frequency by listening

In 2.0, you could press **F** and tell Tone Trace which frequency you wanted to work with. That's all well and good if you know what frequency you're looking for. What if you don't?

- Press **A** while playing audio to search for sustained peaks. If the search finds a peak, Tone Trace normally takes you to the band nearest the strongest one.
- Press **A** again to finish early and evaluate what Tone Trace has heard so far. Press **Escape** to cancel and keep your previous results.
- If the sound you're trying to find is particularly short, you can always grab a small sample of it and loop it.
- Peak search can follow modest drift and vibrato. It runs only when you ask and leaves your EQ settings alone.

### Explore your results

The loudest sound in a recording isn't necessarily the one you're interested in.

You can explore the peaks Tone Trace found in two ways. Press **W** to work your way from strongest to weakest, or **U** to work your way from lowest to highest frequency. Hold **Shift** with either key to reverse direction.

- Press **Shift+A** to repeat the current result without moving.
- If Solo is active, it follows you as you explore. If Solo is locked, you can browse results without changing what you hear. Unlock Solo to hear the last peak you chose.
- You can close the editor and pick up where you left off when you reopen it. Search results aren't saved with your project.

### Try a different band count

If a narrow cut rings, try fewer bands. Tone Trace keeps the strongest adjustment when several land on the same fader. A cut wins a tie with a boost. Return to the original band count to get your edits back. Moving a fader at a lower resolution replaces only the adjustments grouped on that fader.

### See what Tone Trace hears

- Zero stays in the middle of every fader. If a match puts a band beyond its usual limit, you can pull it back and still return to the original setting. Amber marks the extended end.
- A live spectrum display shows the incoming audio during a search.
- A separate marker shows where the measured peak falls in relation to the nearest EQ band.
- Press **F**, enter a frequency and choose **Inspect** to examine it without moving away from the band you're working on.

### Navigation and accessibility

- Two short dings tell you when Tone Trace has filled the Reference or Target capture. You can move on sooner.
- Screen readers now have a name for the **Match and Analysis** menu as soon as it opens.
- New instances open on the **Capture and transfer** page, ready to use as a graphic EQ.
- Click **Match and Analysis** on the first page or press **Shift+M** from any page to open the menu.
- In **Options**, you can adjust how prominent a peak must be and let Tone Trace determine the minimum input level automatically or specify your own in dBFS.
- Press **Enter** or **Right Arrow** to open either submenu. Press **Enter** to choose a command.
- Press **H** to open the revised keyboard guide.

### Automation and matching

You can automate individual bands and Correction Resolution. The parameter list starts with Correction, then the band pages, followed by the tone settings in Options. Match commands and status messages stay in the editor.

You can now turn **Confidence Tone Volume** up to **-6 dB**. It still starts at **-12 dB**. If you automated the volume in an earlier build, check the envelope before playback. The same point can now play louder.

**Check your envelopes when changing resolution.** Band 17 stays Band 17, even when its frequency changes. At 16 bands, it disappears from the EQ. Check what your host does with that envelope before you rely on it. [More about automation](MANUAL.md#automation-and-processing-cost).

To stop learning without resetting the EQ, choose **Match → Cancel Capture**. If you were learning the Target, you can use the same Reference and try again.

### Other changes and fixes

- If you use several copies of Tone Trace, they now spread out some of the work during playback. This can help at small buffer sizes.
- When a host loads a match and starts rendering straight away, band automation now uses the learned fader range from the first block.
- A new offline render could start with a little of the previous EQ. Tone Trace now starts the render with the current settings and still fades between changes during the render.
- A fast offline render could miss band changes. Tone Trace now checks for them as it processes the audio, even when the editor is closed.
- If you saved a project immediately after an edit, playback could start with the previous EQ. Tone Trace now finishes preparing the saved correction before playback starts.

- Faders and Trace now show the full effect of a match and your edits together, even when the total goes past Maximum Correction.
- The manual EQ graph respects the frequency limits of the rendered EQ. The Correction page gives the graph more room in smaller windows.
- Tone Trace tells your host when you edit a band. Models saved on another computer can tolerate tiny rounding differences when restoring your edits.
- Emergency Clip Guard now has a separate on/off switch. You can automate both the switch and the ceiling. The guard stays on by default, including when you open an older project.
- Imported Models no longer report capture confidence when the measurements needed to determine it aren't available.

## [2.0]

### Save a manual graphic EQ

- Build an EQ with up to 120 bands without capturing a Reference or Target. Press **E** to save it as a Model (`.ttm`) and **M** to reopen it. You can keep editing individual bands in another session.
- Press **R** to focus **Correction Resolution** without changing the band count. From Capture, this opens Correction. On a Bands page, you stay on that page.

### Find and hear what changed

- Press **F**, type a frequency such as `1k` or `127.1 Hz`, and press **Enter** to focus the nearest band.
- Press **P** for the greatest boost or **C** for the deepest cut. Both commands compare band values before Correction Gain.
- **Curve Description** now lists each boost and cut separately, including the frequency range it covers and where it reaches its strongest point.

### Solo a band or a whole page

- Focus a band and press **S** to hear it in isolation. To solo the whole page, start from the page selector with Trace off. Press **L** to lock the listening range while you explore other bands.
- **Solo affects renders and stays active when you close the editor.** Your project remembers both Solo and Lock. Press **S** again to return to the full mix.
- Press **I** while Solo is active to export either the soloed range or the full Correction as a WAV impulse response.

### Keyboard and screen-reader access

- Press **H** for keyboard help and **Escape** to close it. Use the arrow keys to read help, Workflow Status, Curve Readout and Curve Description. You can also select and copy text.
- On Windows, Tone Trace can speak directly through NVDA. If the controller library is unavailable, it uses Windows accessibility notifications.
- The new controls expose names, roles and states through the accessibility framework used by [Victor Tsaran](https://github.com/vick08) for the Mac port. The universal macOS build passed automated checks. **VoiceOver has not been manually tested for 2.0.**

### Save a match with your edits

- Choose **Include edits** to save a version 2 Model with your band edits, Correction Strength, Q / Sharpness, Correction Gain, correction limits and frequency range. Reopening the Model restores those settings.
- For Tone Trace 1.3 and earlier, choose **Learned only** to save the original match as a version 1 Model. Unedited matches still save in that format automatically. Tone Trace 2.0 opens both versions.

### Take a match into Tonal Alloy

[Nick](https://github.com/Nick6489) added [Tone Trace curve import](https://github.com/Nick6489/TonalAlloy/blob/main/docs/tone-trace.md) to Tonal Alloy. It approximates the match with EQ bands you can edit and automate in your DAW. For example, you can soften a few sharp consonants without changing the rest of a matched narration take.

Version 2 Models include the finished curve. Choose **Include edits** or save a manual EQ, then press **Ctrl+O** in Tonal Alloy to open the `.ttm`. For older builds that only read version 1, export a WAV impulse response to carry over your adjustments.

## [1.3]

- Renamed Capture Reference to Learn Reference in the editor, spoken button label, and host workflow text to match Learn Target. Capture behavior is unchanged.

- Restored host automation and REAPER/OSARA exposure for Maximum Correction, Strength, frequency range, Q / Sharpness, and Full Correction Range. Background correction updates remain asynchronous.
- Match Mode, Resolution, and Workflow Step remain excluded from automation.
- Preserved Victor Tsaran's macOS port and VoiceOver implementation as the base.
- Added shared parameter-exposure regression coverage and a macOS VoiceOver verification checklist.

## [1.2]

Tone Trace 1.2 makes the editor easier to read and navigate, brings spectrum reports into the capture workflow, and reduces unnecessary work while the plug-in is open. The matching engine is unchanged.

### Capture and reports

- **Curve Description** can report a usable Reference before you start the Target. During correction analysis it can also show the Target report, then the full comparison when the match is ready. Reports are prepared in the background and describe spectral shape without making judgments about how the recording sounds.
- A full capture stops accepting and processing new capture audio. This fixes repeated fragments and periodic CPU spikes after Capture Full.
- Reports refresh after imports and completed corrections. A failed report says it is unavailable instead of remaining on “being prepared.”
- Restarting capture, resetting, restoring a project, or importing a curve prevents an unfinished older analysis from replacing the new result.
- Pressing the current workflow button again restarts that step. A failed live Reference export reports the failure instead of silently exporting an older Reference.

### Editor and accessibility

- The graph has frequency and dB axes, a legend, and a dashed Target curve. **Correction + gain** includes the output trim in both the graph and readout. Reference and Target levels are shown relative to their own averages.
- The editor fits down to 720 × 640. Band pages adapt to the available width, Bypass remains visible across pages, and ready workflow actions are emphasized.
- Spoken announcements go through the screen reader's accessibility system. Tone Trace does not use a separate Windows SAPI voice.
- The README and manual now follow the working order: introduction, capture, adjustment, and the advice needed for each task. Keyboard and graph descriptions match the current controls.

### Reliability and efficiency

- Fixed a crash when the host changed parameters while a correction was completing. The plug-in now takes the tail duration from the correction it actually committed, without rendering a second IR to measure it.
- Background reports can copy accepted audio while capture continues. Capture storage is allocated when needed, and unchanged graphs and reports are reused.
- Restoring a project releases the busy state if an error occurs. Imported curves and models are checked against project-state limits before acceptance.
- Manual-only EQ reports its active filter tail to the host. This does not add plug-in latency.
- Build checks verify the matching engine against the released source, pin the JUCE dependency, and verify package hashes.

### Automation compatibility

In 1.2, Correction Gain, Emergency Clip Guard, notification level and enable, and Bypass supported automation. Version 1.3 restored automation for Maximum Correction, Strength, both frequency limits, Q / Sharpness and Full Correction Range. See the manual for current parameter support.

## [1.1.0] - 2026-10-03

Tone Trace EQ 1.1.0 moves to JUCE, a cross-platform foundation that makes future
support for additional operating systems more practical. This release brings
Windows VST3 alongside CLAP, with both formats sharing the same editor and
processing implementation.

The familiar matching engine and workflow are preserved. Achieving that
continuity required substantial engineering: bringing keyboard navigation,
screen-reader behavior, audio processing, saved projects, and host integration
across to the new framework, then testing those pieces together. Much of that
work is deliberately invisible in everyday use—the goal was for Tone Trace to
keep feeling like Tone Trace.

This release supports Windows x64. The new foundation prepares the project for
future platform work.

### Supporting infrastructure

- Added reusable JUCE keyboard/accessibility controls, processor-state round-trip coverage, and an offscreen visual snapshot harness for layout regression testing.
- Both plug-in formats ship in one Windows ZIP with user documentation, licenses, and a per-file build manifest.

### Verification

- A clean Windows 10 build from an empty folder completed successfully with VST3 and CLAP and passed all 14 registered tests.
- Both formats were manually verified in REAPER with NVDA.

## [1.0.5] - 2026-09-08

### Fixed

- Host state restoration now accepts a validated frozen model when the
  destination CLAP instance is already activated, addressing a state-load
  failure relevant to moving or copying effects between REAPER tracks.
- Incoming models, manual band trims, and parameters remain available to
  subsequent host saves while a safe restart is pending. Deactivation cannot
  overwrite the incoming state with the destination's previous model.
- Explicit restoration cancels unfinished learning; ordinary transport
  stop/start continues to preserve in-progress capture.

### Verification

- Added active stopped/processing restore tests, repeated pending loads,
  malformed-load protection, saves before/during restart, rendered correction
  comparisons, manual-only restoration, and capture cancellation coverage.
- Final REAPER cut/paste verification remains a manual release check.

## [1.0.4] - 2026-09-01

### Added

- **Custom Max Capture** can now retain up to about 60 seconds of accepted
  audio per Reference or Target. Standard modes retain their 30-second limit.
- Added a compact **Options...** dialog to the Windows editor for Full
  Correction Range, tone settings, Bypass, and Reset.
- Added an improved multiline **Status** display that keeps workflow state,
  Capture Time, confidence, Curve Drift, and the last action together.

### Improved

- **Curve Description** now uses clearer, frequency-specific language.
  Reference and Target measurements are described as higher or lower, while
  boost and cut terminology is reserved for the EQ correction Tone Trace
  actually applies.
- Curve descriptions now report when **Maximum Correction** has limited a
  larger learned correction.
- Returning to **Learn Target** after Preview or Freeze now allows the Target
  to be captured again without throwing away the existing Reference.
- Tone Trace keeps the previous known-good correction available while a new
  capture or correction is being prepared.

### Fixed

- Fixed edge cases where REAPER users with OSARA could not use the FX
  parameters dialog to move to the next step in the match process.
- Stopping playback no longer causes Tone Trace to forget a captured Reference
  or Target.
- Fixed cases where Tone Trace could unnecessarily require a full capture
  before allowing the workflow to continue.
- Improved keyboard navigation through the new Status display and reduced
  unnecessary repeated status announcements for screen-reader users.
- The Curve Readout now explains its purpose when a new instance opens instead
  of appearing as a blank read-only field.
- Improved reliability when changing Correction Resolution or moving between
  capture and correction stages.

## [1.0.3] - 2026-08-30

### Added

- Impulse-response export now supports curves created manually with the band
  controls or Correction Gain before a match has been learned. Tone Trace asks
  for confirmation before exporting a manual curve. A learned match exports
  without the warning, while a completely flat unmatched instance retains the
  existing error.
- Correction Resolution is now available through a labeled native control on
  the Bands pages while remaining available through the host parameter view.

### Fixed

- Band values now report the same dB value in the painted control, exact-value
  editor, readout, NVDA, and Narrator, retaining up to three meaningful decimal
  places instead of losing detail after 0.1 dB.
- Narrator no longer reports band values as percentages and now announces the
  updated dB value after Up or Down.
- One- and six-dB keyboard adjustments preserve the existing fractional value.
- Band-page tabs now keep complete **Bands N-M** names at every resolution,
  redraw immediately when Resolution changes, and refresh cached screen-reader
  labels at the same time.
- Nearby high-resolution bands no longer share the same rounded frequency
  label.
- Match Mode now has a visible native label, and Bands pages use the lower area
  previously reserved for hidden Match-page controls.
- Emergency Clip Guard now appears immediately after Correction Gain, with its
  visible label aligned to the correct value field and keyboard position.

## [1.0.2] - 2026-08-29

### Added

- Holding Shift while turning the mouse wheel over a band fader now moves 6 dB
  per notch, the same coarse step as Page Up / Page Down; the plain wheel keeps
  its 1 dB step.
- Hovering the Match graph now shows the frequency under the cursor in a small
  label beside the cursor line, matching the existing readout below the graph.
- Added a Windows UI regression harness for the known-good keyboard order,
  pointer gestures, native band controls, and minimum-size layout at 100%,
  125%, and 150% display scales.

### Fixed

- New plug-in instances now start in Voice Match Mode. Saved projects continue
  to restore the mode stored in their project state.
- The read-only curve summary now has a real native **Curve Description** label
  instead of allowing NVDA to borrow an unrelated neighboring label.
- Bands can now be edited as a standalone graphic EQ before a Reference/Target
  match exists; the native editor no longer masks those manual values at 0 dB.
- The editor's declared minimum is now 740 x 500 at 100% scale. This keeps the
  seven Match-page value fields at their existing 64 px minimum width and leaves
  about 66 px of usable painted fader travel on Bands pages.
- In Trace Curve mode the graph's +/- dB range label no longer overdraws the
  TRACE badge in the top corner.

## [1.0.1] - 2026-08-22

### Fixed

- Fixed band sliders not moving reliably with laptop trackpads.
- Made the window and its text scale together, so hosts using Windows display
  scaling do not crowd or clip the controls.
- Kept the 20 kHz label inside the Match graph so the Curve Description panel
  cannot cover it.
- Tightened the handoff between the first audio block and a newly prepared
  correction, and kept an unusually long or failed correction from disturbing
  the last one that worked.
- Pressing Enter now applies a value typed into one of the Match-page boxes.
- Copy Curve Description now copies the whole description instead of relying
  on a fixed-size buffer.
- Improved Voice mode's protection against very short, ringy corrections while
  leaving normal Voice matches and every other mode unchanged.
- Released temporary recording memory when a host deactivates the plug-in;
  saved corrections still restore normally when it is activated again.

## [1.0.0] - 2026-08-21

### Added

- First stable CLAP release with the complete Reference → Target → Correct →
  Freeze workflow.
- Native Windows editor with NVDA/OSARA-friendly controls and concise band
  navigation.
- Editable graphic-EQ band pages, curve descriptions, trace tones, and curve,
  model, and impulse-response import/export.
- Validated project-state restore, zero reported correction latency, and
  real-time-safe correction swaps.
- Reproducible Windows x64 release builder and automated engine, renderer,
  layout, state, and CLAP-host tests.

### Release polish

- Added visible Match-graph hover tracking, pointer cursor feedback, mouse-wheel
  band adjustment, and clearer hover/focus/active visuals.
- Added numbered, visually grouped workflow buttons without changing their
  native button roles, accessible names, parameter routing, or tab order.
- Kept every action caption fully visible at the design size and made native
  tooltips register reliably with both legacy and current Windows Common
  Controls hosts.
- Reduced the public release to one ZIP containing the CLAP plug-in,
  documentation, licenses, and an internal build manifest.

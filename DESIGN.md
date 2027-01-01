# Independent engine design boundary

## Separation

This codebase implements the requested behavior from a neutral product
specification. No prior JSFX implementation or third-party UI library is part of
the build, repository, tests, or data format.

## Model first

Tone Trace capture produces a portable correction model. A node contains a
frequency in Hz, a correction in dB, and a confidence value. It is not tied to a
host, plug-in API, FFT length, or sample rate.

This separation gives the project three consumers of the same match result:

1. a live plug-in renderer;
2. direct minimum-phase impulse responses for convolution hosts such as ReaVerb;
3. offline renders and automated regression tests.

The host project state will retain the model and editable settings. Exported IRs
are deliberately final audio assets rather than the only saved representation.

## Current analysis path

1. Reject audio substantially below the capture's useful peak level.
2. Analyze accepted audio in overlapping 85 ms windows.
3. Average left and right channel power without summing the channels, avoiding
   cancellation from stereo phase differences.
4. Combine repeated measurements according to the selected mode. Voice favors
   recurring speech energy over quiet frames without allowing one loud pitched
   phrase to dominate the capture.
5. Measure how consistent each frequency region is and turn that into a
   confidence value.
6. Sample the result on a perceptually spaced frequency grid.
7. Remove broad level difference so matching cannot create an alarming global
   volume jump; Correction Gain remains a separate control.
8. Subtract Target from Reference and build the broad tonal correction.
9. Build a separate fine-difference layer. Only stable, locally supported
   detail may modify the broad curve, allowing a narrow source resonance to be
   attenuated without converting a one-off room event into permanent EQ.
10. In Voice mode, test the full-detail result for suspicious dense narrow
    structure. Benign curves pass unchanged. A suspicious curve is compared
    with the broad-only result by checking how quickly the forward and reverse
    impulse responses decay after 1, 2, 5, and 10 ms. The check runs at both
    44.1 and 48 kHz so it behaves consistently across the two common sample-rate
    families. Only the narrow resonant detail is progressively reduced until
    every checkpoint passes. Other modes keep their full-detail matching
    behavior.
11. Recenter broad level, confidence-shape the result, and enforce the
    correction ceiling. The conservative default is 18 dB, while an explicit
    opt-in value up to 60 dB supports extreme restoration curves. It limits
    tonal correction but is not output protection.

The plug-in exposes that choice rather than silently imposing the default. A
normal 18 dB starting point serves routine material; a clearly named
Full Correction Range setting bypasses the user-set Maximum Correction ceiling and permits the entire supported learned curve up to the
60 dB numerical guard. The guard keeps model and impulse-response calculations valid. It is
not a limiter, a recommended boost, or permission to hide downstream gain.

Correction Range Low and High are non-destructive render masks over the learned
band grid. They never move or renumber manual bands. Auto-match and manual trim
contributions outside either boundary are 0 dB, while their stored values remain
available immediately if the range is reopened. Low and high limits are
symmetrical by design.

## Live capture status boundary

Capture confidence describes the statistical reliability of material already
heard; it does not prove that the passage represents future vowels, pitches,
instruments, or room excitations. The plug-in must therefore keep confidence
and curve drift as separate status inputs. The editor reports Low, Medium or High according to accepted audio time and stability thresholds for the selected mode. See `calculateConfidence` in `plugins/juce/src/capture/ToneTraceCaptureModel.cpp`. Freeze remains manual.

## Deliberate dynamics boundary

Tone Trace does not perform hidden gain reduction or pretend to be a mastering
limiter. The plug-in does provide an explicit `Emergency Clip Guard` as a final
hard ceiling for catastrophic profile/output cases. It defaults to +6 dBFS and
is user adjustable from -12 to +20 dBFS. This nonlinear safety control is
applied after correction and notification tones, and is bypassed with the
plug-in. Direct IR exports remain linear and therefore cannot include it.
Routine headroom and transparent peak control remain the user's responsibility.

## Binding accessible workflow

The editor owns workflow commands and status. Correction controls, fixed groups of ten ordinal band IDs and tone options form the host parameter tree. Both formats list active bands before Options and keep parameter IDs stable. The VST3 controller publishes the band count with its titles before requesting a host refresh. The twelve category IDs remain available throughout. A host may cache the previous list. Offline setup can persist while editing, so resolution changes still publish on the control thread. Live capture, analysis input and generated tones stay suspended during offline processing. VST3 and the editor map each half of the fader to its own endpoint. The centre is 0 dB. The processor retains extended endpoints across inward edits and saves them with project state. CLAP uses dB and requests a restart before changing an active parameter list or its bounds. During playback the 20 Hz control timer combines band writes. During offline processing each block consumes its own changes. The processor waits for the existing worker only during preparation or offline processing. The first offline block settles pending changes and initializes the output controls. If the renderer has processed audio, the controller replaces it from the accepted snapshot or manual settings to discard any previous crossfade. Once a bounce has started a filter transition, it applies edits to the source grid and defers the next rebuild until the previous kernel retires. This keeps the latest shape without building filters the renderer would discard. The host’s offline flag always gates capture and generated audio. The editor suspends display work only after an offline block arrives and resumes on reset or return to realtime. The stored source grid remains authoritative for project recall.

Save Reference and Learn Target ends Reference capture before Target capture
begins. A minimally valid Reference can be saved after the released short
saveability gate (about 0.35 seconds of accepted audio plus analysis updates);
it does **not** need to fill the capture buffer or reach Low confidence. A normal
Target still needs Low confidence before Correct Target, with Capture Full as the
deliberate zero-confidence escape hatch. A rejected Save returns to Capture
Reference, a rejected Correct returns to Learn Target, and a rejected Freeze
returns to Correct Target so no command can trap the user in an unusable state.

Recapture follows the workflow hierarchy. Starting a new Reference clears the
current Reference/Target capture chain. Returning to Learn Target after Preview
or Freeze preserves the valid Reference and starts a fresh Target capture. The
last-known-good correction remains available as a safety fallback until a new
correction validates successfully. Reset remains the explicit whole-instance
wipe and still requires protected confirmation.

Saved project state never contains live learning. A valid last-known-good
profile is stored as Frozen; otherwise it is Ready, and loading never resumes
capture. Raw live capture remains wrapper-owned across a same-sample-rate
deactivate/reactivate so a host that suspends the plug-in on transport Stop
cannot silently erase a Reference or Target. A real sample-rate change resets
raw capture because those samples cannot be reinterpreted safely. A generic host state-save callback cannot distinguish an explicit user
save from host undo/autosave bookkeeping, so taking a snapshot must not mutate
or cancel the live instance. The explicit Freeze command ends live learning.
Capture and analysis may take all needed time, while Frozen reports zero
latency and performs no capture analysis. Invalid or contaminated work must
never replace the last-known-good profile.

Standard modes retain up to about 30 seconds of accepted audio per capture;
Custom Max Capture extends that logical ceiling to about 60 seconds. Buffer
growth is prepared off the realtime audio path, and switching back to a standard
mode restores the 30-second logical Capture Full point even if larger storage is
already available.

Capture always analyzes the full supported 10 Hz-30 kHz range. Range Low and
Range High restrict only the rendered correction delta. Most post-capture
controls rerender the retained high-resolution model without rematching. Match
Mode is the intentional exception: after Correct/Freeze it rematches the retained
Reference and Target spectra under the newly selected mode, so users can compare
mode-specific smoothing, point density and Voice safety without recording the pair
again. Raw capture audio is not stored, so a restored project performs this
comparison from the retained spectra rather than replaying a different capture
gate over the original recording.

## Current rendering path

The renderer turns the learned frequency curve into a minimum-phase impulse
response at the requested sample rate. This avoids pre-ringing and lets Tone
Trace export an impulse response directly at every supported rate rather than
resampling a 48 kHz master.
An exported IR never extrapolates correction beyond the highest frequency that
the original captures could analyze.

The exported 32-bit impulse-response samples are the same samples used by the
live processor, not a lower-quality copy. Saving and reloading a direct impulse
response therefore preserves every sample exactly. Comparing the live filter
with the saved impulse response should cancel to silence in the reference
implementation. Real-time processing may introduce insignificant rounding
differences, but it must preserve the same latency and gain.

The plug-in uses this same filter data so a direct impulse response and the live
processor agree. A more compact filter may be evaluated later, but it must pass
the same audio and CPU tests before replacing or supplementing the current path.

Initial filter preparation and the first audio block use an explicit handoff.
If they arrive at exactly the same time, the audio thread never waits: that one
block passes through unchanged and the prepared correction takes over on the
next block. Later corrections continue to use the normal click-free crossfade.
The live renderer also has a separate practical length limit from offline IR
export; an oversized live request is rejected without replacing the last good
profile.

## Quality gate before plug-in wrappers

- A self-match must remain essentially flat.
- A known colored fixture must become substantially closer to its reference and
  meet the recorded RMS spectral-error threshold.
- Models must survive save and reload without changing their response.
- IRs must render without invalid samples at 44.1, 48, 88.2, 96, 176.4, and
  192 kHz.
- Real voice and music fixtures must meet or beat the accepted Tone Trace JSFX
  in blind listening before this engine is treated as a replacement.

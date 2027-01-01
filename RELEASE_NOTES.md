# Tone Trace EQ 2.1

If you hear a whistle behind a voice, how do you find it? Play the passage and press **A**. If it finds a sustained peak, Tone Trace normally takes you to the band nearest the strongest one. Press **S** to hear the band, then **S** again to hear the whole recording. You decide what to change.

If the whistle lasts only a moment, select that little bit of audio and loop it. Press **A** to start the search and **A** again to finish it. **Escape** cancels the search and keeps your previous results.

## Finding the sound you want

- Press **W** to try a weaker peak or **U** to move up in frequency. Hold **Shift** to go the other way. **Shift+A** repeats the current result without moving you.
- With a mouse, open **Match and Analysis** on the first page and choose **Analysis**. **Shift+M** opens the same menu from any page.
- The graph shows the incoming signal during a search. A violet triangle marks the last result so you can see where it falls relative to the nearest fader.
- Try 30 bands first for a wandering tone. You can increase the band count for finer adjustments. You can return to your original band count to recover your edits.
- If several adjustments share a fader, the strongest wins. A cut wins a tie with a boost. Moving that fader replaces only the adjustments grouped there.
- Peak search follows modest drift and vibrato. Options lets you adjust prominence and switch between an automatic minimum level and a fixed level in dBFS.

Tone Trace opens as a graphic EQ. You can adjust it and read Curve Description without running a search. The last completed search stays available when you reopen the editor in the same instance. Search results aren't saved with the project.

## Automation and matching

You can automate individual bands and Correction Resolution. The parameter list starts with Correction, then the band pages, followed by the tone settings in Options. Match commands and status messages stay in the editor.

**Check your envelopes when changing resolution.** Band 17 stays Band 17, even when its frequency changes. At 16 bands, it disappears from the EQ. Check what your host does with that envelope before you rely on it. [More about automation](https://github.com/dgl1984/ToneTrace/blob/main/MANUAL.md#automation-and-processing-cost).

If you automated **Confidence Tone Volume** in an earlier version, check it before playback. You can now turn it up to **−6 dB**. The default is still **−12 dB**, but an existing envelope point can play louder.

To stop learning without resetting the EQ, choose **Match → Cancel Capture**. If you were learning the Target, you can use the same Reference and try again.

## Before you render

Solo follows the selected peak unless you lock it. Solo stays on when you close the editor and affects renders. Turn it off to hear the full mix.

## Other changes

- If you use several copies of Tone Trace, they now spread out some of the work during playback. This can help at small buffer sizes.
- When a host loads a match and starts rendering straight away, band automation now uses the learned fader range from the first block.
- You can automate the Emergency Clip Guard switch separately from its ceiling. The guard starts on when you reopen a project saved before the switch was added.
- When you unlock Solo, you hear the band or peak you moved to.
- The first page makes the Match and Analysis menu easier to find. The keyboard guide opens with navigation commands.
- Imported Models no longer show high capture confidence without a measurement.
- The manual covers short samples, quieter peaks and changing resolution after a search.

## Installation

Windows x64 includes VST3 and CLAP. Copy the entire VST3 bundle. For CLAP, keep the supplied NVDA controller DLL beside the plug-in.

On a Mac, open the disk image and run **Install Tone Trace EQ.pkg**. Choose Audio Unit, VST3 or CLAP. The installer works with Apple Silicon and Intel Macs. It’s unsigned and hasn’t been notarized. We haven’t tested it in a Mac DAW or with VoiceOver yet.

[Mac build source](https://github.com/dgl1984/ToneTrace/tree/4884966c8e0d20349f546e1e571698868d220ee9) (plug-in code)

[Read the 2.1 manual](https://github.com/dgl1984/ToneTrace/blob/main/MANUAL.md) or [see the changelog](https://github.com/dgl1984/ToneTrace/blob/v2.1.0/CHANGELOG.md#21).

Derek, Lanes Audio

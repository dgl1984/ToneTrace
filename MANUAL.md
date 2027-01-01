# Tone Trace EQ 2.1

Tone Trace is a graphic EQ. It opens flat with 30 bands. You can use as few as one or as many as 120, with a mouse, a keyboard or a screen reader.

If you know which frequency you want to adjust, press **F** and type it in. What if all you know is that you’d like to get rid of that whistle behind the guitar? Play the passage and press **A**. Tone Trace can help you find it. You decide what to do with it.

Tone Trace started out as a matching EQ. You can have it learn the sound of one recording and apply a correction to another. If you’d like to change something about the match, you can use the same faders you’ve been using all along.

The keyboard walkthroughs in this manual cover Windows VST3 and CLAP. Press **H** in the editor for [keyboard help](#keyboard-help).

## Contents

1. [Getting started](#getting-started) and [finding your way around](#finding-your-way-around)
2. [Using Tone Trace as a graphic EQ](#editing-individual-bands)
3. [Finding a troublesome frequency](#find-a-sustained-peak)
4. [Matching two recordings](#your-first-match)
5. [Refining a match](#adjusting-the-correction)
6. [Automation](#automation-and-processing-cost), [saving your project](#saving-your-project) and [exporting your EQ](#saving-and-reusing-curves)
7. [Troubleshooting](#troubleshooting), [parameter reference](#parameter-reference) and [keyboard help](#keyboard-help)

[Credits](#credits) · [Contact and support](#contact-and-support)

## Getting started

### Install the format your host uses

The universal macOS package includes AU, VST3 and CLAP for Apple Silicon and Intel Macs. **Version 2.1 has not been tested by hand on a Mac or with VoiceOver.**

The Windows package supports Windows 10/11 x64. Extract it, then copy either or both formats:

- **CLAP** — Copy `Tone Trace EQ.clap` and the supplied `nvdaControllerClient.dll` together into `C:\Program Files\Common Files\CLAP\`. Keep the DLL beside the plug-in for NVDA announcements.
- **VST3** — Copy the entire `Tone Trace EQ.vst3` folder into `C:\Program Files\Common Files\VST3\`. Keep the files inside it together.

Rescan plug-ins in your host if necessary. Both formats provide the same editor and processing. The package also includes documentation, licenses, and per-file hashes in `docs\BUILD_MANIFEST.txt`.

### Updating an existing project

Still using 2.0.0? [Read the 2.0.0 manual](https://github.com/dgl1984/ToneTrace/blob/v2.0.0/MANUAL.md). The Match and Analysis menu and peak search are new in 2.1.

When updating, replace the copy in the folder your host already scans. Installing another copy elsewhere can leave your host loading the old one.

Save a backup of your project before upgrading. Keep using the format you inserted in that project. A VST3 installation cannot replace a CLAP instance.

Tone Trace EQ 2.1 opens version 1 and 2 Models. If you share Models with someone using an older release, see [Which file should I send?](#which-file-should-i-send). A Model file and the settings your host saves with a project are separate things.

If your project uses automation, review [Automation and processing cost](#automation-and-processing-cost) before rendering.

## Finding your way around

### Editor pages

If Tone Trace is a graphic EQ, why aren’t the bands on the first page?

Matching was Tone Trace’s original job, and the pages follow the order you’d use to [match two recordings](#your-first-match). You tell Tone Trace what to listen to, decide how much of the correction you want, then make any adjustments you’d like to individual bands.

- **Capture and transfer:** the Match and Analysis workflow menu, Match Mode, Status, Curve Description, Import, and Export.
- **Correction controls:** the settings used to shape and level the Correction.
- **Bands:** individual frequency adjustments, with a Correction Resolution control on each page.

You may never have any interest in matching two recordings. Even if matching is what brought you to Tone Trace, I’d suggest [starting with the bands](#try-it-on-a-recording). Once you know your way around the EQ, you’ll also know how to make changes to a match.

The graph, Bypass, Options and Workflow Status are available on every page. You can operate the plug-in without using the graph. Your host’s parameter list includes Correction controls, band gains and the two tone settings. Open the editor for matching, analysis, reports and file commands.

### Keyboard navigation

Click **Match and Analysis** on the first page or press **Shift+M** from any page to [find a peak](#find-a-sustained-peak) or [start a match](#your-first-match).

Use **Tab** and **Shift+Tab** to move between controls. **Ctrl+Tab** and **Ctrl+Shift+Tab** change pages. When the page selector has focus, **Left/Right** changes pages, **Home/End** selects the first or last page, and **Down** opens the page menu.

If all page buttons do not fit, **All pages...** opens the complete list. The page selector occupies one Tab stop, so you do not have to tab through every page to reach its controls.

### Reading text and hearing feedback

Use the arrow keys in Keyboard help, Workflow Status, Curve Readout and Curve Description. Home and End move to line boundaries. Hold Shift to select text. On Windows, Ctrl+Left or Right moves by word, Ctrl+Home or End jumps to the start or end, Ctrl+A selects all and Ctrl+C copies. On macOS use Option for word movement and Command for selection, copying and document navigation. Use Tab to leave a field.

On Windows the release package includes the official NV Access 64-bit controller library beside each plug-in binary. Keep it there for direct NVDA speech. If it is unavailable, Tone Trace uses Windows accessibility notifications. On macOS it uses native accessibility announcements.

### Using single keys in REAPER

To use Tone Trace shortcuts while the editor has focus, select Tone Trace EQ in the track FX chain. In the FX menu, check **Send all keyboard input to plug-in**. For a floating effect, open the context menu on its title bar to find the same option.

- **Windows with OSARA:** From the track, press F to open the FX chain. Select Tone Trace EQ with the arrow keys. Press Alt to reach the menu, check the option above if needed, then press F6 to move into the editor. On a new instance, press **Ctrl+Tab** twice to reach the first Bands page. Tab past Correction Resolution to the first fader. You can also press **F**, type **1k** and press **Enter** to go straight to a band.
- **macOS:** Use the FX menu or the floating window's title-bar context menu. Move focus into a band control. The exact VoiceOver keystrokes have not been verified.

**Check focus in a test project.** Adjust a band slightly, then press the number-row **0** or **N** to set the band to 0 dB. This changes the Correction. If REAPER jumps to a marker instead, check keyboard focus and the menu setting. A selected effect in the FX list is different from a focused band in its editor.

**Ignore FX chain keyboard shortcuts (send to main window)** routes chain shortcuts toward REAPER. Leave that separate option off while troubleshooting. If you need a REAPER shortcut and the editor receives it, move focus back to the arrange view. Host-global shortcuts and screen reader commands can still take priority.

[REAPER User Guide, FX Window and Keyboard Shortcuts and floating FX options](https://dlx.reaper.fm/userguide/html/) · [Windows keyboard walkthrough from the REAPER accessibility community](https://groups.io/g/rwp/topic/keyboard_shortcuts_in/91965877)

### Entering values

On a global numeric slider, arrows make a small adjustment and **Page Up/Down** makes a larger one. **Home** selects the minimum and **End** the maximum. The vertical band faders use different navigation keys; see [Editing individual bands](#editing-individual-bands).

Press **Enter** on a numeric slider or band to enter an exact value. Press **Enter** to apply it, **Tab** or **Shift+Tab** to apply and move forward or back, or **Escape** to cancel. Invalid entries keep the previous value and return focus to the control. Finish the entry before using Ctrl+Tab. Resizing the window keeps what you've typed, even if the band moves to a different page. Changing the number of bands cancels the entry and moves focus to the nearest band.

### Status and feedback

The labeled **Status** field gives the workflow state and capture measurements. Read it when you need to know whether a capture is ready or why a command was refused. Routine updates do not automatically speak every change. Spoken announcements go through the screen reader's accessibility system.

Tone notifications are enabled by default. **Options...** contains **Tone Notifications**, **Confidence Tone Volume**, [peak search settings](#adjust-peak-search-settings) and a separately confirmed Reset. OK applies only settings you edited. Cancel discards your edits and preserves host changes. You can adjust the volume of the generated tones or turn them off.

## Editing individual bands

A lot of professional graphic EQs have 31 bands, so 30 should feel fairly familiar. Tone Trace spreads them out from 20 Hz to 20 kHz. Nothing starts searching for peaks or learning a match until you ask.

### Try it on a recording

Pick something you know well. A recording of your own voice will do nicely.

1. Start playback. Click the first **Bands** page or press **Ctrl+Tab** twice from **Capture and transfer**. With the keyboard, Tab past **Correction Resolution** to the first fader.
2. Click the handles of a few different faders or use **Right Arrow** to move through the bands. Listen to the little tone you hear as you select each one. That’s the centre frequency of the band. When you move the fader, you’ll also be adjusting the sounds on either side of that frequency.
3. Try one in the middle of the range. Press **F** or click **Find Hz (F)**, type **1k** and press **Enter** or choose **Go**. With 30 bands you’ll land on Band 17, about 904 Hz. That’s the nearest band to 1 kHz.
4. Press **S** or check **Solo selected band**. This time you’re hearing the part of your recording that falls in that band. Turn Solo off to hear the whole recording again.
5. With the fader focused, press **Down** three times or drag it down to **−3 dB**. Press **B** or click **Bypass** to hear the original recording. Turn Bypass off to hear the cut again.
6. Press **0** on the fader or double-click it to put it back at 0 dB.

**Having trouble hearing the difference?** Try fewer bands. Press **R** to go to [Correction Resolution](#correction-resolution), press **Enter**, type **10** and press **Enter** again. Use **F** to find **1k** again and try the same cut. Each fader now covers a wider range of frequencies, so the change should be easier to hear. When you’re done, put the fader back at 0 dB and try 30 bands again.

If you don’t hear the selection tones, turn off Solo and Bypass. Press **O** and check [Tone Notifications and Confidence Tone Volume](#notification-settings). Try a few bands in the middle of the range. You may not hear the tones at either extreme.

Want to keep an EQ you’ve made? [Save your project](#saving-your-project) or [save the EQ as a Model](#save-and-reopen-manual-eq) to use it elsewhere. You can also [automate any active band](#automate-a-band).

### Adjust a band

| Key | Action |
| --- | --- |
| **Left / Right** | Previous / next band |
| **Up / Down** | Raise / lower final band level by 1 dB |
| **Page Up / Page Down** | Raise / lower by 6 dB |
| **Home / End** | Maximum boost / maximum cut for the selected band |
| **0** (or **N**) | Center the selected band at 0 dB |
| **T** or **F2** | Toggle Trace Curve mode |
| **Enter** | Edit the focused band using an exact value |

Each band has a vertical fader, with its frequency above it and its value in dB below. Click or drag to adjust it, scroll for 1 dB steps, or hold **Shift** while scrolling for 6 dB steps. Double-click to center the band at 0 dB. Screen readers announce the band's frequency and dB value.

Values retain up to three decimal places in the display, exact entry, and screen-reader output. Keyboard adjustments preserve that precision: raising `-6.234 dB` by 1 dB gives `-5.234 dB`.

Each page holds ten bands until you run out of bands. With 31 bands, for example, Band 31 has a page to itself. Resizing the editor leaves the page boundaries alone.

Closely spaced bands show enough frequency detail to tell them apart, both visually and through screen readers.

### Find the nearest band

Press **F** anywhere in the main editor outside a text entry field, or choose **Find Hz (F)**. Type a frequency and press **Enter** or choose **Go**. For example, `1k`, `1000` and `1000 Hz` all mean 1 kHz.

Tone Trace opens the page containing the nearest band and focuses its gain control. The readout gives the band number, actual centre frequency and gain. The spacing follows the logarithmic frequency scale of the graph. If you enter a frequency beyond the available bands, you land on the first or last band. The jump leaves all gains unchanged.

Solo follows the jump unless you have locked it. Choose **Inspect** to read the graph at the frequency you typed without moving. **Escape** closes Find.

### Correction Resolution

Press **R** to focus the Correction Resolution slider without changing its value. From Capture, Tone Trace opens Correction. On a band page, you stay on that page. Use the arrow keys to adjust the band count or press **Enter** to type a value. The shortcut is inactive during frequency search and exact entry.

Range: **1 to 120 bands**. Default: **30**.

**Using automation?** An envelope follows the band number. Changing the resolution changes the frequency and width of that band. [Read this before changing the band count](#automation-and-processing-cost).

#### What happens to my edits when I change the band count?

Suppose you find a whistle and cut it by 12 dB at 120 bands. You like the amount of cut, but you hear a little ringing. Try 80 bands. The cut moves to the nearest band and stays at 12 dB, assuming nothing stronger lands there. The band covers a wider range, so listen to what happens to the sound around the whistle as well.

When two or more adjustments land on the same fader, the strongest one wins. Tone Trace never adds them together.

- A 12 dB cut and a 6 dB cut give you a 12 dB cut.
- A 9 dB boost and a 6 dB cut give you a 9 dB boost.
- A 6 dB boost and a 6 dB cut give you a 6 dB cut. The cut wins a tie.

As long as you leave the faders alone, you can try several band counts and return to 120 to get all your original adjustments back. Your project and a Model saved with edits keep them, even if you save at 80 bands.

What if you move a fader at 80 bands? Say two cuts landed on that fader and you change it to a 3 dB cut. When you go back to 120 bands, you'll have one 3 dB cut at the nearest band in place of those two cuts. Your other adjustments come back as you left them. With manual EQ alone, setting that fader to 0 dB clears both cuts.

At one band, a single fader covers the whole range. Moving it replaces all the grouped adjustments. If you want to compare different edits, save a Model before moving the fader.

When you add bands beyond the number you edited, Tone Trace fills in the extra faders between your adjustments. Once you edit at that finer resolution, Tone Trace uses that grid for future changes.

### Solo selected band

**Solo selected band** lets you hear the audio within a frequency range. Solo is post-EQ, so you'll hear the effect of your band adjustments as you make them.

1. Start playback. Focus a band or select a Bands page.
2. Press **S** or check **Solo selected band**. A single band plays when its gain control has focus. With Trace off, selecting a Bands page plays the range covered by that page. With Trace on, it selects the first band on that page.
3. Move to another band or page to change the frequency range. The header shows the frequency limits and reminds you that Solo affects renders. An amber strip marks the range on the graph.
4. Press **L** or check **Lock solo** to keep listening to the same range while navigating. Press **L** again to hear the band or page you moved to. If you were browsing peaks, unlocking takes you straight to the band nearest the last peak you chose.
5. Press **S** again or uncheck **Solo selected band** to hear the full mix.

**Solo stays on when you close the plug-in window.** The project saves the range and lock setting for each instance. Bypass temporarily passes the full signal. Reset Tone Trace clears solo.

**Before recording the output or rendering a full mix**, turn solo off in every instance. If you want to save the bandpass effect as an impulse response, press **I** and choose **Soloed IR**. Choose **Full IR** to export the entire Correction without solo. Both options require a learned match or manual EQ. Reference, Target and Model files do not store the solo filter.

### Trace Curve mode

Press **T** or **F2** to turn Trace Curve on or off. You can use it to work through the bands without leaving **Capture and transfer** or **Correction controls**. Tab to **Trace Curve** and make sure it’s checked. With focus on that checkbox, use Left and Right to move between bands and Up and Down to adjust them. On a Bands page, Left or Right takes you to the selected fader. Solo follows unless you lock it.

For a breakdown of the match and your own adjustments, see [Editing a match](#editing-a-match). With Trace on, the highlighted fader and graph marker follow your selection. Click the graph to focus the nearest band, then drag the fader or use the keyboard. Clicking the graph alone leaves the gain unchanged.

With Solo off, focusing a fader can play its centre frequency even with Trace off or the correction frozen. Turn on Tone Notifications and raise Confidence Tone Volume above Off to hear it. Bypass and offline rendering silence these tones.

### Page sweeps

Selecting a band page can play a short frequency sweep across that page. Notification tones and trace tones are injected after the capture tap, so they do not contaminate the Reference or Target capture.

During offline rendering, Tone Trace suppresses its generated tones so they are not printed into the render.

### Notification settings

**Tone Notifications** turns generated feedback tones on or off, including confidence tones, the double ding when capture is full, warning sweeps, page sweeps, and Trace Curve navigation tones. Default: **On**.

**Confidence Tone Volume** controls notification and trace-tone level, from **-60 to -6 dB**. **-60 dB** is shown as **Off** in the accessible host text. The default is **-12 dB**. Both settings are in **Options...** on every page.

On Windows, if your host stops processing audio, you may hear a system beep as you move between bands. Windows controls its volume. Choosing **Off** silences it too.

### Curve Description

On **Capture and transfer**, Curve Description is a labeled, read-only text report. **Copy Curve Description** copies it to the clipboard.

With manual EQ alone, Curve Description lists each boost and cut separately. It gives the frequency range and the strongest point within it. A cut reaching 60 dB at 712 Hz is deepest there. Its depth varies across the stated range. Overall gain appears separately. These same details apply to a learned Correction with your edits.

The graph shows the shape of your EQ, including **Correction Gain**. Press **F** and choose **Inspect** to read a point on the graph without moving to a different band.

### Correction Gain

Range: **-24 to +12 dB**. Default: **0 dB**.

If the EQ sounds better but the track is louder, turn **Correction Gain** down a little. Compare with Bypass at about the same volume. The band settings stay where you put them.

### Emergency Clip Guard

Open **Correction controls**, then find **Output**. After **Correction Gain**, Tab reaches **Enable Emergency Clip Guard**, then **Emergency Clip Guard Ceiling**. The guard starts on, including in older sessions that have no switch setting. The ceiling ranges from **-12 to +20 dBFS** and defaults to **+6 dBFS**.

The guard clamps the processed signal, including during bypass fades. The dry signal passes unchanged. Even +20 dBFS is a ceiling. Turn the switch off to remove the clamp entirely. This can allow very high peaks through. The ceiling setting is retained when disabled.

This is a blunt, low-resource last-resort clip guard. It exists to stop an extreme Correction from running away; it is not supposed to replace a good limiter. If you are leaning on it regularly, fix the gain structure or put a limiter you trust after Tone Trace.

The guard is plug-in-only. Exported impulse responses remain linear and do not contain it.

### Bypass

Default: **Off**.

Bypass crossfades Tone Trace to the **dry input**. It does not mute the track. While bypassed, the Correction, notification tones, and Emergency Clip Guard are not applied to the output.

## Find a sustained peak

[Find Hz](#find-the-nearest-band) is all well and good if you know the frequency. What if all you know is that there’s a whistle behind a voice? Play that section and press **A**. With a mouse, open **Capture and transfer**, click **Match and Analysis**, then choose **Analysis → Find sustained peak**. Leave the editor open while Tone Trace listens.

Tone Trace listens to the input before EQ and Solo. It looks for frequencies that repeatedly stand out above the sound on either side. A search leaves your gains alone and runs only when you ask. Finish capturing or matching before you start.

### Use a short sample to find a frequency

Suppose a microphone feeds back for a split second in the middle of a speech. You can hear it plain as day, but Tone Trace says “No sustained peak.” Over the whole passage, it's right. Give it just the part you want it to hear.

1. In your recording software, select the little bit of audio that contains the squeal. If you're looking for a motor whine, try a pause between words where you can hear the motor by itself. There's no need to save a separate file.
2. Press **A** just before the sound and **A** again just after it. The second press finishes the search using what Tone Trace heard. With a mouse, choose **Analysis → Finish search**.
3. If the sound goes by too quickly to catch, loop the selection. Once it's repeating, start the search and let it hear a few passes. Finish the search before you stop the loop.
4. Turn looping off and play the original passage. With Solo off and the result band focused, press **S** to listen to that band, then **S** again to hear it in context. Make sure you've found the sound you meant to change before you cut anything.

A short sample can help you find a frequency. It doesn't tell you whether that frequency needs cutting throughout the recording. If the squeal happens only once, you may want to limit the correction to that spot.

### Finish or cancel a search

Left to finish on its own, a search takes about 18 seconds in Voice, 12 in Drums, 14 in Bass/Synth and 16 in Full Mix or Custom Max Capture. Pauses count if your host keeps sending silence. Workflow Status tells you when the search is running.

Press **A** again or choose **Analysis → Finish search** to use the audio collected so far.

Press **Escape** or choose **Analysis → Cancel search** to discard the unfinished search and keep your previous results. If you're typing a value or using Find, Escape closes that entry first. “Too little audio” means Tone Trace received less than 20 milliseconds. Your previous results are still available.

Closing the editor, changing the band resolution or starting an offline render stops an unfinished search.

### Read the graph and listen to the result

During a peak search the violet line shows the incoming signal on its own scale, from −130 dBFS at the bottom to 0 dBFS at the top. The numbered ticks don't measure that line. Use **Inspect** for an exact input reading.

During the search, press **F**, enter a frequency and choose **Inspect** to read the nearest measured frequency and its input level without jumping. You might ask for 1000 Hz and get a reading at 1002 Hz. At the edge of the search range, a measurement can straddle the limit. Inspect gives the measurement centre, while the reported peak stays within the search range. The graph groups nearby readings to keep narrow peaks visible. Inspect reads the individual measurement.

If the search finds a sustained peak, Tone Trace reports the strongest one and normally focuses the nearest fader. The fader's centre frequency can differ from the peak. If the sound drifts, Tone Trace reports a representative frequency rounded to the measurement grid. The violet triangle and **Last peak** label mark that result while you inspect other frequencies.

If the fader says **Out of range**, you can still listen to the band. Widen the correction range to adjust it. If Solo is on, you hear that band. If Solo is locked, you hear “Band locked.” You can still browse results. Focus and the sound stay put until you unlock Solo. Tone Trace also leaves you in place while you type, use a dialog or work outside the editor.

Press **Shift+A** or choose **Analysis → Last result** to repeat the result without moving. If you change resolution after the search, this gives you the new band number for the same frequency.

### Find a quieter peak

You can explore the peaks Tone Trace found in two ways. Press **W** to work your way from strongest to weakest, or **U** to work your way from lowest to highest frequency. Hold **Shift** with either key to reverse direction.

Say the strongest peak is the note a violinist is playing, and you're trying to find a quieter whistle from the bow. If you can hear that the whistle is higher than the note, try **U**. If all you know is that it's quieter, try **W**.

Suppose the strongest peak is at 250 Hz, the next strongest at 4 kHz and the weakest at 1 kHz. Starting at 250 Hz, **W** takes you to 4 kHz. Starting at the same 250 Hz, **U** takes you to 1 kHz.

**Tab** and **Shift+Tab** move through the controls on the page, including each band fader. **W** and **U** take you straight to the next search result, even if it's several bands away. Two peaks can also share a fader. In that case the reported frequency changes while Solo continues to play the same band.

Both orders wrap around. You can switch between them at any time or use the same commands in **Analysis**. With one peak, press **W** or **U** or choose **Analysis → Go to peak** to return to its band.

A little drift or vibrato can still qualify. A wider vibrato may produce several peaks, and a pitch that travels too far may never qualify. See [The whistle or motor noise keeps changing pitch](#the-whistle-or-motor-noise-keeps-changing-pitch).

You can stop playback and browse the results. Closing and reopening the editor keeps your last completed search and your place in the list for this instance. Results aren't saved with the project.

### Adjust peak search settings

Press **O** for **Options**. Both settings are saved with this instance and take effect on your next search.

* **Peak minimum (dBFS)** defaults to **Auto**. This follows the input level so you can search a quiet track without turning it up. To use a fixed minimum, enter a number from **-120** to **0**. For example, **-80** ignores individual peaks below -80 dBFS. This measures each frequency, so the reading can be much lower than your track meter. Type **Auto** to switch back.
* **Peak prominence (dB)** controls how far a peak has to stand above the sound on either side. The default is **6**. Lower it to include less distinct peaks or raise it to narrow the list. The range is **1** to **30**. Lowering this below 6 can help you find a steady tone. Tone Trace still needs at least 6 dB of prominence to follow a moving peak.

## Your first match

Suppose you’ve replaced a line of narration and you can hear exactly where you made the edit. Let Tone Trace learn the sound of the original recording, then play it the new line. Here’s what the controls mean.

### Terms used in this manual

- **Reference** — The recording you want to match.
- **Target** — The recording you want to change.
- **Correction** — The EQ Tone Trace applies to the Target.
- **Model** — A saved Correction, with or without your edits, or a manually configured EQ. The file extension is `.ttm`.

A Model saves the EQ. To save the Reference or Target for another match, export each one separately as a `.tts` file.

For this example, the original recording is your **Reference** and the replacement line is your **Target**. Use two takes of the same person speaking at a similar level and with a similar delivery.

Place the recordings one after the other on the same track and insert Tone Trace on that track. Play only one recording at a time.

### 1. Choose the mode

On **Capture and transfer**, choose **Match Mode** before you start playback. A new instance starts in **Voice**, suitable for speech and vocals. **Full Mix** is a starting point for complete mixes and many pitched instruments. The other choices are described under [Choosing material and a mode](#choosing-material-and-a-mode).

### 2. Learn the Reference

Press **Shift+M** to open **Match and Analysis**. On Capture and transfer, it is also the first Tab stop after the page selector. A new instance displays **Graphic EQ** and can be used immediately without a capture. Use the arrow keys to highlight **Match**. Press **Enter** or **Right Arrow** to open it. Use Up or Down to choose a command and Enter to activate it. Left Arrow returns to the main menu. Escape closes the menu. Unavailable commands are disabled. Match Mode controls how the material is analyzed.

Choose **Learn Reference**, then play the Reference recording. Read Status as audio is collected. Once it says **Reference capture ready**, you can continue.

In standard modes, Tone Trace can use up to about 30 seconds of audio. You can move on as soon as the Reference is ready. Silence and very quiet gaps may not count toward Capture Time.

You can stop playback now to prepare the Target. Stopping the transport does not discard the Reference.

### 3. Learn the Target

Choose **Learn Target**, then play the Target recording. This command first saves the Reference and then starts Target capture.

Watch **Workflow status** or read it with your screen reader. You can choose **Correct Target** as soon as it's available. For your first match, try to wait for **High** confidence. With notifications on, you'll hear rising sweeps for Low, Medium and High.

### 4. Correct the Target

Choose **Correct Target**. Status reports **Analyzing** while Tone Trace builds the match, then **Preview correction** when it is active. Wait for Preview before you start adjusting bands. If you try to move a fader in the editor during analysis, you’ll need to try again when it finishes.

Play the Target and listen. Press **B** to toggle **Bypass** and compare the original Target with the corrected version. Match the listening levels as closely as possible. If the tonal direction is useful but the change is too strong, lower **Correction Strength**. Use **Correction Gain** to manage the output level. [Adjusting the Correction](#adjusting-the-correction) explains the other controls.

### 5. Freeze the Correction

Choose **Freeze Correction** when you are satisfied. Match and Analysis now displays **Graphic EQ (learned curve)**. The Correction stays active and you can still edit it. Preview and Frozen playback use no lookahead and report zero samples of plug-in latency.

Before you render, make sure only the replacement line goes through Tone Trace. If you put both takes on one track, move the original to a track without the correction or mute it if you only needed it for comparison. Turn Solo off and listen across the edit.

Save your project to retain the Correction and your edits. You can also [export a Reference, Target, Model or impulse response](#saving-and-reusing-curves).

### Redoing a capture

To replace only the Target, return to **Learn Target**. Tone Trace keeps the valid Reference and starts a fresh Target capture. **Learn Reference** starts a new Reference/Target pair.

While a replacement is being prepared, the previous valid Correction remains available until the new one is successfully built. You normally do not need Reset just to redo a capture.

### Starting over with Reset

Choose **Options... → Reset Tone Trace...**. Choose **Cancel** at the warning to keep everything as it is.

If you only want to stop learning, press **Shift+M**, open **Match** and choose **Cancel Capture**. Cancelling a Reference discards the new recording. Cancelling a Target keeps the Reference so you can choose **Learn Target** again. Your EQ stays in place. Closing the editor leaves capture running.

## Choosing material and a mode

The quality of the match depends more on the material you give Tone Trace than on chasing a particular confidence number. A technically stable capture can still describe the wrong thing very accurately.

The Reference and Target do not need to be sample-aligned or contain the exact same performance, but they should represent reasonably comparable sounds. Tone Trace can measure a tonal difference; it cannot know whether that difference came from a microphone, an instrument, a room, a performer, or the way something was played.

### Voice and vocals

Using the same speaker or singer for both recordings is ideal. If that is not possible, use people whose voices are reasonably similar and have them perform at similar intensities. Comparing a quiet, dark delivery with a forceful, bright delivery can make part of the performance difference look like a difference between microphones or signal chains.

Use enough material to include a representative spread of vowels, consonants, pitch, and tone rather than one unusually dark or bright phrase. For example, if you are trying to make one narration microphone resemble another, a few representative sentences from the same reader will usually tell Tone Trace more than one sustained vowel or one short phrase.

### Instruments

Compare similar playing whenever possible. Intensity, register, articulation, and playing technique can change the tone of an instrument dramatically.

A muted trumpet, for example, can sound almost like a different instrument compared with an intense open trumpet performance. The same problem can occur when comparing a softly played guitar with an aggressive one, different piano registers, different pickups, or substantially different bowing or picking techniques. If the goal is to match microphones, rooms, or processing chains, try to keep the instrument and the way it is being played as comparable as possible.

### Full mixes

Choose sections with reasonably similar instrumentation and overall tonal character. A sparse verse and a dense, bright chorus may be part of the same song, but much of their spectral difference belongs to the arrangement rather than the recording or processing chain.

If you are trying to match one mix, mastering chain, recording period, or transfer to another, longer representative sections usually tell Tone Trace more than one unusual passage. When in doubt, try another part of the material before assuming the Correction itself is wrong.

Avoid captures that are mostly silence or badly clipped. Tone Trace rejects very low-level material from the accepted capture and rejects captures with excessive clipping or invalid samples.

### Choose the mode for the material

Choosing an appropriate **Match Mode before capture** gives Tone Trace the best starting assumptions about the kind of material it is hearing. A new instance starts in **Voice**. The modes are not simply different numbers of EQ bands. They change how Tone Trace evaluates repeated spectral information, smoothing, stability, and detail.

- **Voice** — start here for spoken narration, podcast voices, sung vocals, and microphone-to-microphone vocal matching. Voice also includes an automatic safeguard that backs away from unusually narrow detail when that detail would create an excessively ringy Correction.
- **Full Mix** — the general starting point for complete songs, mixed program material, and pitched instruments that do not fit one of the specialized modes. Guitar, piano, brass, strings, and complete mixes will often make more sense here than in Voice or Drums.
- **Drums** — start here for drum kits, percussion, loops, and other material where attacks and repeated percussive energy dominate the comparison.
- **Bass or Synth** — start here for bass guitar, synth bass, strongly synthesized material, and bass-heavy recordings whose useful spectral relationship may be quite different from speech or a complete mix.
- **Custom Max Capture** — useful for unusually varied material, difficult restoration work, or comparisons that benefit from a longer observation window. It can retain up to about 60 seconds of accepted audio per Reference or Target instead of the standard 30 seconds. It is not an automatic higher-quality mode; representative material matters more than filling the buffer.

## Understanding capture status

### Accepted audio and capture limits

Capture Time counts audio accepted by Tone Trace, not elapsed playback time. Very quiet material and gaps can be rejected. Standard modes hold about **30 seconds** per Reference or Target; **Custom Max Capture** holds about **60 seconds**.

With Tone Notifications on, you’ll hear two short dings when the Reference or Target is full. This tells you Tone Trace has stopped collecting audio. You can move on as soon as you’re happy with the confidence level. There’s no need to wait for the dings.

At the limit, Status says **Capture full; continue workflow** and the capture stops adding samples. Continue to the next step. A full Target is allowed to proceed even if confidence is still zero; the confidence reading stays honest, and Preview is where you decide whether the result is useful.

Reference readiness and confidence are different checks. A ready Reference can be saved even if its confidence has not reached Low. If Learn Target is refused with **Cannot save yet; keep capturing**, return to Reference playback and gather more useful audio. If Correct Target is refused, continue Target capture.

### Capture Confidence

**Capture Confidence** is a read-only reliability indicator for the material accepted so far. Tone Trace reports four practical levels: none, low, medium, and high. Some hosts display the same information as values between 0 and 1. Importing a Model supplies no capture measurement, so Workflow status omits confidence and the host value returns to zero.

The rising sweeps mark low, medium, and high confidence; the high-confidence sweep rises highest and lasts longest. If confidence falls, a descending sweep signals the change. Listen for the high-confidence cue rather than simply counting every sweep you hear.

Confidence is not a promise that the capture represents the full range of the recording. A highly repetitive few seconds can become statistically stable without being representative of the whole voice, instrument, or mix.

### Curve Drift

**Curve Drift** is a read-only stability indicator. Lower values mean the current spectral estimate is changing less from one update to the next. Treat it as a comparative stability meter rather than a literal measurement of EQ error.

### Useful status messages

| Status | Meaning |
| --- | --- |
| `Ready` | No capture is in progress. You can start a match or use manual EQ. |
| `... no valid audio` | Nothing above the capture gate has been accepted yet. |
| `... audio detected` | Useful input has started arriving. |
| `... collecting` | Tone Trace is gathering accepted material. |
| `... unstable audio` | The running estimate is still moving significantly. |
| low / medium / high confidence | Increasing reliability of the accepted material. |
| `Reference capture ready` | The Reference can be saved. |
| `Target capture ready` | The Target is usable for matching. |
| `Cannot save yet; keep capturing` | Reference capture is still insufficient. |
| `Analyzing` | Tone Trace is calculating or updating the Correction. |
| `Preview correction` | A Correction is active but not frozen. |
| `Frozen correction` | Learning is stopped; the saved Correction is active. |
| **Channel count changed. Restart capture** | The input changed between mono and stereo. Choose **Cancel Capture**, check the routing and start that capture again. |
| **Non-finite audio. Restart capture** | The input contained invalid sample values. Check the audio and any effects before Tone Trace, then cancel and restart that capture. |
| `Capture full; continue workflow` | The accepted-audio buffer is full: about 30 seconds in standard modes or 60 seconds in Custom Max Capture. Continue to the next workflow step. |
| `Invalid or contaminated capture` | A requested operation could not use the current audio or imported data. |
| `Correction update still completing` | Tone Trace is still finishing the previous Correction change. This should be brief; wait for it to settle before making another correction-changing edit. |
| `Frozen; setup changed; relearn recommended` | Tone Trace keeps the current Correction, but a setup change means a new capture may be more appropriate. |
| `Setup locked; reset or restart capture` | A protected setup control was changed during capture and was refused. |

## Reading the curves

### Reading the match report

Once a Reference is usable, Tone Trace prepares a report of its spectrum and refreshes it periodically as more audio is accepted. You can stop playback and read or copy the report without starting the Target. The Reference report remains available during Target capture.

Correct Target also requests a Target report while the match is being analyzed. Reports are prepared in the background, so a new one may take a moment to appear. A quick analysis can reach the completed comparison before you have time to read the Target report.

When the Correction is ready, the field describes the Reference, Target, and applied Correction together. Reference and Target descriptions use **higher** and **lower** for spectral shape; **boost** and **cut** describe the applied EQ. When Maximum Correction limits a learned move, the report gives both the learned and applied values.

The report describes what was measured. It does not decide whether the recording sounds good or whether a peak needs fixing.

### Reading the Match graph

With both recordings measured, the graph shows three curves:

- **Reference** — the sound you want to match, shown as a thin warm-colored line.
- **Target** — the sound being corrected, shown as a thin dashed blue line.
- **Correction + gain** — the EQ response including Correction Gain, shown as the thick light line.

Reference and Target are displayed relative to their own broad level so the graph emphasizes **tonal shape rather than loudness difference**. The Correction + gain curve shows Correction dB including the global output trim.

The graph's vertical range adapts to the curves. The dB axis shows the current levels and the legend indicates automatic scaling. This changes the drawing scale, not the learned match. Exact values are available in Curve Readout.

With Trace Curve off, moving the pointer across the graph places a dashed cursor line. **Curve Readout** gives the frequency, Reference and Target levels relative to their respective means, and Correction + gain at that point. Trace Curve also updates the readout. A new instance briefly explains these ways of inspecting the curve.

## Adjusting the Correction

Once a match is active, open **Correction controls**. Start with the change you hear: too much overall Correction, too much narrow detail, an unwanted frequency range, or a level difference.

Tone Trace separates tonal shape from overall level. A louder Reference does not automatically become a broadband boost. Correction Gain controls the output level separately.

### Changing modes after a match

Match Mode is locked during active capture so the capture rules cannot change halfway through. After Correct or Freeze, you can switch modes and compare their interpretations of the same saved spectra. Your strength, range, gain, resolution, and manual trims remain in place.

This reuses the spectral information; it does not replay the original recordings through a different capture process. Choose the starting mode to suit the material, then use later mode changes to compare results.

### Correction Strength

Range: **-1.0 to +1.0**. Default: **+1.0**.

- `+1.0` = full learned Correction.
- `0.0` = no learned tonal Correction.
- Values between 0 and 1 reduce the match.
- Negative values reverse the direction of the match. At **−1.0**, a learned cut becomes a boost of the same size. Your own adjustments keep their direction.

If the match sounds a bit heavy-handed, try lowering Strength before you start over. Strength controls how much of the match you hear. Your own adjustments stay in place.

**Why did a band I set to 0 dB turn into a boost?** Say the match puts Band 17 at −4.331 dB. With the band inside the Correction Range, you press **0** to bring it back to 0 dB. You’ve just added 4.331 dB to cancel the cut.

Turn Strength down to **0.0** and the cut disappears. Your adjustment is still there, so Band 17 reads **+4.331 dB**. Turn Strength back up to **+1.0** and the band returns to **0 dB**.

The curve report describes the combined result. **Trace Curve** lets you check how much came from the match and how much you changed.

### Correction Q / Sharpness

Range: **0.5 to 1.5**. Default: **1.0**.

Changes how strongly local detail stands out in a learned match. This control has no effect on cuts and boosts you make by hand.

- Below 1.0 = smoother.
- 1.0 = learned shape.
- Above 1.0 = sharper local contrast.

This is the first control to try when the broad tonal direction is useful but the finished Correction sounds too narrow, boxy, hollow, or resonant. Moving from 1.0 toward 0.8 or 0.7 can soften local detail without throwing away the entire match.

### Correction Range Low / High

Low must be below High. The editor rejects crossed limits. If host automation crosses them, both requested values remain visible and the last valid correction stays audible. Check Workflow Status for invalid or pending changes. Wait for the pending message to clear before judging the match. When you reopen a project saved by this build, a crossed range retains the last applied manual EQ as well as the requested limits. Older manual-only project states stored just the requested settings. If those limits are crossed, repair the range to hear the manual bands again.

The range limits where the Correction is rendered. Capture still analyzes the supported full range, so you can narrow or reopen either end later without recapturing or running Correct Target again.

The editable band frequencies **do not move** when either range limit changes. Instead, the range acts as a non-destructive mask over the existing grid:

- Bands whose center frequencies fall below **Correction Range Low** contribute **0 dB** to the active Correction.
- Bands whose center frequencies fall above **Correction Range High** behave the same way and contribute **0 dB**.
- The learned match and any manual trims in those masked bands remain stored. Moving the boundary back restores them when the updated Correction is ready. If you press **0** or **N** on an out-of-range band, you clear its stored trim. Widening the range then restores only the learned value for that band.

This is useful when the captured material contains little or no meaningful content at one end of the spectrum. For example, if a recording has no useful content below about 60 Hz, raising Correction Range Low can prevent Tone Trace from spending large amounts of gain trying to match that absent sub-bass. The same principle applies at the high-frequency end.

### Maximum Correction

Range: **1 to 60 dB**. Default: **18 dB**.

This limits the learned curve before Q / Sharpness and Strength take effect. Tone Trace then adds your band adjustments. The faders and your host’s parameter list show the result.

**Lowering Maximum Correction can raise a band.** If the match cut a frequency and you brought it back up, lowering the limit can take away some of the cut. Your adjustment stays in place. [Here’s how that works](#why-did-a-band-go-up-when-i-lowered-maximum-correction).

Eighteen dB is a sensible starting ceiling for ordinary matching. Larger values are intended for deliberate restoration or unusually severe tonal differences.

### Full Correction Range

Default: **Off**.

Turn this on to use a 60 dB limit for the learned curve. Turn it off to use your **Maximum Correction** setting again. If you already have Maximum Correction set to 60 dB, you won't hear a difference. The switch leaves the original analysis and your band edits alone.

**Full Correction Range** doesn't protect the output from clipping. Large boosts can use up your headroom quickly. Check the output level and turn down **Correction Gain** as needed.

### Editing a match

You can change **Correction Resolution** after a match. Tone Trace uses the existing Correction to calculate the new band values. Increasing the resolution from 30 to 60 bands gives you more points to edit. You do not need to repeat the captures or choose **Correct Target** again.

The [rules for changing the band count](#what-happens-to-my-edits-when-i-change-the-band-count) apply to your manual adjustments. The learned curve stays in place, so the total shown on a fader can change when its centre frequency moves.

To find out how much of what you hear came from the match and how much you changed yourself, turn on [Trace Curve](#trace-curve-mode).

Suppose Tone Trace boosted a band by 6 dB and you pulled it down to 2 dB. The fader reads +2 dB. Now read **Curve Readout**. You'll find the original +6 dB match, your -4 dB trim and the +2 dB result. The output figure also includes Correction Gain.

### Why did a band go up when I lowered Maximum Correction?

Say **Full Correction Range** is off and **Maximum Correction** is set to 18 dB. The match puts Band 17 at −4.331 dB. You listen and decide you’d like that band at +6 dB. You’ve just raised it by 10.331 dB. That’s the adjustment Tone Trace remembers.

Now lower **Maximum Correction** to 3 dB. The match can only cut that band by 3 dB, but you’re still adding 10.331 dB. That puts Band 17 at **+7.331 dB**. Turn the limit back up to 18 dB without touching the fader and you’re back at **+6 dB**.

If you want to keep the band at +6 dB with the new limit, set the limit first, then enter +6 dB on the fader.

### Why does a fader sometimes go past Maximum Correction?

The fader shows the learned correction and your adjustment added together. If the total falls outside the usual range, Tone Trace extends that end of the fader.

Say Maximum Correction is 6 dB and a band is already at +12 dB. You can move it from −6 to +12 dB. Pull it down to +8 dB and you can still go back to +12 dB. That range stays with the project. A new match, a different band count or a change to Maximum Correction sets the limits again.

**Home** takes you to the upper limit and **End** to the lower one. Press **0** or **N** to bring the band back to 0 dB. Zero stays in the middle. In this example the top half covers 12 dB and the bottom half covers 6 dB. Amber marks the extended end. Check the gain below each fader or the graph when comparing bands with different ranges.

While **Workflow status** says a change is pending, the controls show what you've requested. Wait for the update to finish before judging the sound. With crossed range limits, the last valid graph and audio stay in place until you correct the limits.

## Automation and processing cost

### Automate a band

Suppose a guitar sounds fine until the chorus, where one note jumps out at you. You’ve found the band and pulled it down a few dB. Now the chorus sounds right, but what about the rest of the song?

1. Check what the fader reads with the cut you like. Put it back where it was before you made the cut.
2. Open your host’s automation list for Tone Trace. You’ll find **Correction** first, then the bands in groups of ten, followed by **Options**. Look for the band number and check the frequency.
3. Set the envelope to the original fader value before the chorus, the lower value during it and the original value again afterward. If the match had that band at −4 dB and you took it down another 3 dB, use **−4, −7 and −4 dB**. Going back to 0 dB would take out the original cut as well.

**Why did the fader move back when I let go?** If you’ve already automated that band, your host may have picked up where the envelope left off. Check the track’s automation mode. Your host decides when to read the envelope and when to write your changes in modes such as Touch and Latch.

In REAPER with OSARA, press **P** with the track focused to check the parameter name and value. Inside the Tone Trace editor, **P** takes you to the biggest boost.

If you hear “Band 2 gain, 25.4 Hz, −3 dB”, you’re adjusting the gain. The frequency tells you which part of the sound you’re changing. If the fader reads −3 dB, the value you automate is −3 dB, even if you started with a match.

**Options** in the parameter list contains **Tone Notifications** and **Confidence Tone Volume**. Open the editor for Match Mode, captures, searches, Solo, Lock solo, Trace Curve and status messages.

### What happens to an envelope if I change the EQ?

**Choose your resolution before writing envelopes.** Suppose you automate Band 17 to take a whistle out of a recording. Change the resolution and the envelope still follows Band 17. The whistle may now be somewhere else. If you drop below 17 bands, that envelope has nothing to control. Tone Trace lists only active bands. After changing resolution, reopen your host’s parameter list and check the band numbers and frequencies before editing. Some hosts may retain the previous list. Check your envelopes after changing resolution or opening an older project. Restoring a fader setting and restoring a host envelope are separate things.

**Check your envelopes after changing Maximum Correction.** In Graphic EQ the range is −60 to +60 dB. After a match the faders use [the limits for each band](#why-does-a-fader-sometimes-go-past-maximum-correction). VST3 stores fader positions. A point halfway from zero to −18 dB gives you −9 dB. If you change that limit to −6 dB, the same point gives you −3 dB.

CLAP sends gains in dB. The host needs to restart processing to refresh the band list or limits. Give it time to catch up before writing automation.

**What if the band is outside the [Correction Range](#correction-range-low--high)?** Tone Trace ignores automation for that band while it’s outside the range. Bring the band back into range and you’ll get your previous setting back. If your host sends another value, that value takes effect. Pressing **0** or **N** yourself on an out-of-range fader clears the adjustment you made to that band.

### How quickly will I hear a change?

If you need to change the overall level, automate **Correction Gain**. Tone Trace smooths those changes over 20 milliseconds.

Even if you draw a square step on a band envelope, you’ll hear a short fade. Tone Trace normally takes about 180 milliseconds to fade from one EQ setting to the next. If you change the band every tenth of a second, some of those changes can go by before the first fade finishes. Tone Trace then picks up the latest available setting.

When you render offline, Tone Trace waits for the new EQ when it needs it. During playback, the audio keeps going while Tone Trace does the calculation. A fast sweep can sound different in the render. If the timing matters, listen to the rendered passage before you commit to it.

### Running several instances

Bypass lets you hear the dry input and switch straight back to the Correction. Tone Trace keeps processing while bypassed. To free up CPU, deactivate the plug-in or freeze the track in your host.

If you're running several instances, each one sets aside memory when you start a capture. A standard stereo capture uses about 23 MB at 48 kHz or 92 MB at 192 kHz. Custom Max Capture doubles those figures. Tone Trace can keep that memory for the next capture until the host prepares the idle plug-in again or removes it. Analysis and reports can temporarily use more.

## Saving your project

Your project stores the Correction, settings and manual band adjustments, along with any available Reference and Target measurements. You can reopen the project without the original `.tts`, `.ttm` or exported impulse response files.

The project leaves out the raw recordings and peak search results. You can close and reopen the editor to revisit a completed search while the instance stays loaded.

A saved learned Correction reopens as **Frozen**. A manual EQ remains editable. An unfinished capture does not resume when you reopen the project.

Host undo and autosave state requests do not intentionally interrupt a live capture.

## Saving and reusing curves

Use **Import** and **Export** on Capture and transfer to save or load a Reference, Target or Model.

### Save and reopen manual EQ

After moving a band or adjusting Correction Gain without a learned match, press **E** or choose **Export → Correction Model**. Save the `.ttm` file. Tone Trace includes the band settings and gain automatically. There is no learned curve to choose from.

Press **M** to import the file. This replaces the current match and edits. Save any captures you want to keep first. The restored bands remain editable. Manual EQ uses the version 2 Model format. Tone Trace 1.3 and earlier cannot open it. For older versions, export a WAV impulse response for use in a convolution processor.

### File types

| Extension | Contains |
| --- | --- |
| `.tts` | A saved Reference or Target spectrum capture |
| `.ttm` | A Model containing a learned Correction or manual EQ |
| `.wav` | A direct minimum-phase impulse response |

### Which file should I send?

- **Reference Curve** (`.tts`) lets someone match their recording to yours.
- **Target Curve** (`.tts`) lets someone apply a different Reference to your Target. They must learn or import a Reference first.
- **Correction Model** (`.ttm`) lets someone keep working on your EQ. Choose **Include edits** if prompted. Manual EQ saves directly. Tone Trace 2.0 opens the EQ at the saved band count. To recover the original adjustments after changing the band count, use 2.1 or later.
- **Impulse response** (`.wav`) lets someone use the EQ in a convolution processor. They can hear the result but cannot adjust the individual bands in the file.

To share a learned match with someone using Tone Trace 1.3 or earlier, choose **Learned only**. This saves a version 1 Model without your adjustments. An unedited match already saves in that format.

A Model contains neither the Reference nor the Target. To let someone redo the match, send both curve files. Use names such as `Narration Reference.tts` and `Narration Target.tts` so the recipient can tell them apart.

### Export a curve or impulse response

For a Correction Model or impulse response, repair crossed frequency limits and wait for any pending correction to finish. Tone Trace checks the correction again when you confirm the destination. If the selected Solo range changes during a soloed IR export, choose the range again.

The editor can export:

- Reference Curve (`.tts`)
- Target Curve (`.tts`)
- Correction Model (`.ttm`)
- an impulse response (`.wav`) at the current project sample rate

A Reference does **not** require a completed match before it can be exported. After a live Reference is usable, choosing **Learn Target** commits it; **Export → Reference Curve** can then save it even while Tone Trace is waiting for Target material. This is useful for building a library of microphone, voice, room, or processing-chain References.

The exported IR is a mono 32-bit floating point WAV. **Full IR** contains the linear Correction. **Soloed IR** also includes the selected listening range. It does not contain the Emergency Clip Guard.

The IR reflects the Correction that is active when you export it, including the currently selected Match Mode and rendering choices such as Correction Strength, Q / Sharpness, Correction Gain, Correction Range, and manual band trims. If you change those settings afterward, export a new IR to capture the new version of the Correction.

You can also export an IR before learning a match when you have created a curve with the band controls or Correction Gain. Tone Trace asks you to confirm that you want to export a manually created curve. Once a learned match exists, export proceeds normally without this warning. If no match exists and neither the bands nor Correction Gain has changed the flat response, export retains the **No matching curve is available to export yet** error. Strength, Sharpness, and other match-only controls do not make an otherwise flat unmatched instance exportable.

### A Model with your edits

When you have changed a learned Correction, **Export → Correction Model** asks whether to include your edits:

- **Include edits** saves the learned Correction with your band edits, Correction Strength, Q / Sharpness, Correction Gain, Maximum Correction or Full Correction Range, and the Correction Range. Importing the file brings all of it back. Tone Trace 1.3 and earlier cannot open it.
- **Learned only** saves a version 1 Model without your edits. Choose this for Tone Trace 1.3 and earlier or the current tonetrace-match command-line tool.
- **Cancel** closes the prompt without saving.

Even a change to a limit that you cannot hear can trigger the prompt. Without edits, Tone Trace saves the learned Correction directly.

Before importing a Model, export any Reference or Target you want to keep. When an original capture is unavailable, Export explains how to supply one.

### Import Reference

After importing a Reference, choose **Learn Target** or import a Target. **Curve Description** describes the imported Reference just as it would a Reference you recorded.

### Import Target

A Target import requires a usable Reference. Once both exist, Tone Trace analyzes the Correction. During that analysis, Tone Trace prepares a Target report for Curve Description. When the match is ready, the field shows the completed comparison.

### Import Correction Model

Importing a Model replaces the current EQ. What happens next depends on what the Model contains.

- **Learned Correction with edits** — Tone Trace restores the saved settings and band adjustments. The Correction opens as **Frozen**.
- **Learned Correction without edits** — Tone Trace clears the manual band adjustments and applies the current settings to the imported Correction. It opens as **Frozen**.
- **Manual EQ** — Tone Trace restores the band adjustments and settings. You can edit the bands immediately. No Reference or Target is required.

### Different sample rates

Tone Trace stores curves and Models using absolute frequency values. Material from another sample rate can be used when its frequency range overlaps the current session's usable range. Frequencies above the current Nyquist limit are not synthesized.

### Using an exported impulse response

An impulse response (IR) stores the EQ response in a WAV file for use in a convolution processor, such as ReaVerb. Tone Trace renders it directly from the current Correction at the project sample rate, rather than recording its audio output. The response is minimum-phase.

For a ReaVerb setup that reproduces the Correction by itself, see [An exported IR does not sound like Tone Trace in ReaVerb](#an-exported-ir-does-not-sound-like-tone-trace-in-reaverb).

### Using a Tone Trace Model in Tonal Alloy

You can [automate individual bands in Tone Trace](#automate-a-band). If you’d rather work with a handful of bands in another EQ, [Tonal Alloy](https://github.com/Nick6489/TonalAlloy) can approximate the curve you made in Tone Trace.

1. In Tone Trace, choose the file that suits your goal.
   - **Start with the learned match.** Press **E** or choose **Export → Correction Model**. Choose **Learned only** if prompted. An unedited match saves directly. This gives Tonal Alloy a version 1 `.ttm` file without your manual adjustments or Correction Strength setting.
   - **Start with your edited match or manual EQ.** Press **E** and choose **Include edits** if prompted. Manual EQ saves directly. Tonal Alloy reads the finished curve from the version 2 `.ttm` and fits its own bands to it.
   - **For older builds that cannot open version 2**, press **I** to export a WAV impulse response. If Solo is on, choose **Full IR** to include the entire Correction.
2. Open Tonal Alloy on the Target track. Start with a flat EQ if you want to compare the two plug-ins directly. Tonal Alloy adds the imported bands to any already in use.
3. Press **Ctrl+O** in Tonal Alloy and select the file. Compare the offered band counts and their reported differences from the original curve. Fewer bands give you fewer controls to manage. More bands can follow finer details.
4. Bypass Tone Trace before listening through Tonal Alloy so you apply the correction only once. To compare, switch between the two plug-ins with only one active at a time. Adjust or automate the bands you want to change.

Tonal Alloy approximates the curve, even when you import a WAV. Keep Tone Trace active and bypass Tonal Alloy if you need the exact response. Nick's [Curves of Tone Trace](https://github.com/Nick6489/TonalAlloy/blob/main/docs/tone-trace.md) guide explains how the fit works and reports his measurements.

## Troubleshooting

### Why is the boost at 20 Hz smaller than the fader says?

The fader shows the adjustment you asked for. A very narrow boost or cut at the bottom of the EQ can measure several dB less than that. The filter has a limited length, so it rounds off very sharp changes. This applies to playback and to the exported impulse response. Try fewer bands if you want a broader adjustment, and listen to the result before adding more gain.

### I hear ringing after cutting a frequency by hand

Try reducing **Correction Resolution** a little. Press **R** and adjust the band count while listening to the same passage. If the wider cut takes too much of the surrounding sound with it, go back to the original band count and try a shallower cut. See [what happens to your edits when you change the band count](#what-happens-to-my-edits-when-i-change-the-band-count).

### I heard feedback but the search found nothing

A brief squeal can get lost in a long search. [Select a short sample and loop it](#use-a-short-sample-to-find-a-frequency), then press **A** to start and **A** again to finish. **Escape** discards the attempt.

### The whistle or motor noise keeps changing pitch

Try finding it with **30 bands** first. Tone Trace uses a shorter listening window for each measurement at 60 bands or fewer. That can make it easier to follow a wandering tone. Above 60 bands it can separate frequencies that are closer together.

1. Press **R**, then **Enter**. Type **30**, press **Enter** and search with **A** while the sound plays.
2. Once you've found it, use **R** and **Enter** again to try **90** or **120** bands for finer adjustments.
3. Press **Shift+A** to hear the same frequency and its new band number. To move there, press **F**, type the frequency and press **Enter**. Listen with **S** and turn Solo off when you're done.

Changing resolution won't remeasure the recording. To see whether there are two tones close together, replay the passage and run a fresh search at the higher resolution. Search before making narrow edits when possible.

### Status stays on "no valid audio"

Check the signal reaching the plug-in. Tone Trace only increments Capture Time for audio that passes its input gate. A playing transport by itself does not mean audio is being accepted.

If meters elsewhere in the DAW move but Tone Trace still reports no valid audio, verify that the audio is actually routed through the track or bus containing Tone Trace and is not arriving only on another path.

### Capture Time moves very slowly or stops

Capture Time is **accepted** time. Quiet gaps can be rejected. The 30-second standard limit and 60-second Custom Max Capture limit are maximum capacities, not targets you need to reach. If the status eventually becomes `Capture full`, the current capture has reached its mode-specific accepted-audio limit. Continue the workflow rather than waiting for the timer to move again.

### I hear a descending sweep and the workflow moves backward

That is the warning tone for a rejected command. Read **Status**. Common cases are trying to save the Reference before it is usable or trying to calculate a Correction before the Target is usable. A Target that has actually reached `Capture full; continue workflow` is allowed to proceed even if confidence remains zero.

### I need to stop between Reference and Target

That is fine. Once the Reference is usable, you can stop playback, prepare or load the Target, choose **Learn Target**, and then resume playback. Stopping the transport does not clear the captured Reference.

### The match sounds like the opposite of what I wanted

Check the capture order. **Reference is the sound you want. Target is the sound you are correcting.** Reversing them creates the inverse Correction.

### The finished match sounds boxy, hollow, echoey, or ringy

First check that the recordings make a useful comparison. Differences in performance, room sound, or arrangement can become part of the Correction. Try another representative passage; [Choosing material and a mode](#choosing-material-and-a-mode) gives examples.

If the comparison is sound, try another Match Mode using the retained captures. You can also lower **Correction Q / Sharpness** toward 0.8 or 0.7 to soften narrow detail. Reduce Strength if the whole match is too strong, or edit an individual band if one area is the problem.

Lowering Correction Resolution does not smooth the automatic match. It changes the number of manual editing points.

### The match is valid but simply feels too strong

Reduce **Correction Strength** while listening in Preview or Frozen. This keeps the learned tonal relationship but applies less of it. If one frequency area is the real problem, use the manual band editor instead of weakening the entire Correction.

If unusually large boosts or cuts are involved, also check **Maximum Correction** and whether **Full Correction Range** is enabled.

### An exported IR does not sound like Tone Trace in ReaVerb

Make sure ReaVerb is reproducing the IR by itself rather than mixing it with the original signal:

- Set **Dry** to **-inf dB**.
- Set **Wet** to **0.0 dB**.

If Dry is left audible, ReaVerb mixes the uncorrected signal with the corrected signal, so the result will not match what you heard in Tone Trace.

Also make sure the IR was exported after the Match Mode and Correction settings you wanted were selected. An older IR does not change when you later adjust Tone Trace; export a new one for the new Correction.

The exported IR contains the linear Correction only. It does not contain the Emergency Clip Guard or other nonlinear output protection.

### Output clips after a large Correction

Lower **Correction Gain** to turn down the whole EQ. If you’ve edited a match, [lowering Maximum Correction can raise some bands](#why-did-a-band-go-up-when-i-lowered-maximum-correction). You can also leave more upstream headroom or use a suitable limiter after Tone Trace. The Emergency Clip Guard is only a hard backstop.

### Bypass makes the effect disappear but audio remains

That is correct. Bypass passes the dry input; it does not mute the track.

### Playback breaks up when I use several instances

If your audio interface is set to a very small buffer, try the next larger size and play the same passage again. That gives the computer more time to finish each block of audio. It can also make live monitoring feel less immediate.

If you’re happy with the sound of a track, try freezing it in your host. **Freeze Correction** inside Tone Trace keeps the EQ running.

### I changed Match Mode during capture and it was refused

That is intentional while capture is actively running. Finish the Reference/Target pair under one starting mode. After Tone Trace has calculated a Correction, you can switch Match Mode freely in Preview or Frozen to compare other interpretations without recapturing.

### My saved project reopened Frozen

Tone Trace reopens a saved learned Correction as **Frozen**. You can adjust the EQ without starting a new capture.

## Parameter reference

| Parameter | Range | Default | Editor location | Host automation |
| --- | --- | --- | --- | --- |
| Match Mode | [Five modes](#choose-the-mode-for-the-material) | Voice | Capture and transfer | No |
| Maximum Correction | 1–60 dB | 18 dB | Correction | Yes |
| Full Correction Range | Off/On | Off | Correction | Yes |
| Correction Strength | -1 to +1 | +1 | Correction | Yes |
| Correction Resolution | 1–120 bands | 30 | Correction and Bands (R) | Yes |
| Correction Range Low | 10–18000 Hz | 10 Hz | Correction | Yes |
| Correction Range High | 20–30000 Hz | 30000 Hz | Correction | Yes |
| Correction Q / Sharpness | 0.5–1.5 | 1.0 | Correction | Yes |
| Correction Gain | -24 to +12 dB | 0 dB | Correction, Output | Yes |
| Enable Emergency Clip Guard | Off/On | On | Correction, Output | Yes |
| Emergency Clip Guard Ceiling | -12 to +20 dBFS | +6 dBFS | Correction, Output | Yes |
| Bypass | Off/On | Off | Every page (B) | Yes |
| Band gain | See [fader limits](#why-does-a-fader-sometimes-go-past-maximum-correction) | 0 dB before matching | Bands | Yes |
| Tone Notifications | Off/On | On | Options (O) | Yes |
| Confidence Tone Volume | −60 dB (Off) to −6 dB | -12 dB | Options (O) | Yes |

## Keyboard help

Press **H** or select **Keys (H)** to read the shortcut list. Use Escape to close it. Commands apply inside the editor. Finish or cancel a typed value before using shortcuts.

| Key | Action |
| --- | --- |
| S | Toggle solo. With a band focused, listen to that band. On the page selector, listen to the whole band page with Trace off or the selected band with Trace on. |
| L | Lock or unlock the frequency range while solo is on. Changing focus while locked leaves the sound and soloed IR range unchanged. Unlock to hear the band, page or peak you moved to. |
| B | Toggle bypass. Switch it off again to resume monitoring. |
| R | Focus Correction Resolution. From Capture, this opens the Correction page. |
| F | Find the nearest band by frequency. Enter a value such as `1000`, `1k` or `1.5 kHz` and press Enter to move. Choose Inspect to read the graph without moving. Escape cancels. |
| A | Find a sustained peak in the incoming audio. Press A again to finish early. Escape discards the unfinished search. |
| Shift+A | Repeat the current result without running another search. |
| W / Shift+W | Browse search results by strength. W goes to the next weaker peak. Shift+W goes to the next stronger one. |
| U / Shift+U | Browse the same results by frequency. U goes to the next higher frequency. Shift+U goes to the next lower one. |
| P | Jump to the band with the greatest positive boost. |
| C | Jump to the band with the greatest negative cut. |
| I | Export an impulse response. If solo is on, choose **Soloed IR**, **Full IR** or **Cancel**. |
| E | Export a Model, including manual EQ. |
| M | Import a Model. |
| Shift+M | Open Match and Analysis from any editor page. |
| O | Open Options. |
| H | Open keyboard help. |
| T | Toggle Trace Curve. |
| F2 | Toggle Trace Curve. |
| Space | Toggle the focused checkbox. |
| Shift+Space | Toggle the focused checkbox. |
| Enter | Toggle the focused checkbox. |

**P** and **C** compare band values before Correction Gain. A peak between bands may differ from the value at the nearest band.

## Credits

**[Victor Tsaran (vick08)](https://github.com/vick08)** contributed the macOS port, including universal Audio Unit, VST3, and CLAP builds for Apple Silicon and Intel Macs, installer packaging, and macOS build and validation checks in GitHub Actions. His VoiceOver work established the accessibility patterns used by the editor, including native macOS announcements.

Thanks to **[Nick (Nick6489)](https://github.com/Nick6489)** for adding Tone Trace curve import to **[Tonal Alloy](https://github.com/Nick6489/TonalAlloy)**. See the [Tonal Alloy guide](https://github.com/Nick6489/TonalAlloy/blob/main/docs/tone-trace.md) for import instructions.

Tone Trace was inspired by **[Spectrum Matcher](https://geraintluff.github.io/jsfx/)**, a REAPER JSFX by **Geraint Luff** that analyzes the spectral difference between an input and a reference and can apply an EQ correction from that comparison. Using Spectrum Matcher planted the seed for Tone Trace’s original match-EQ concept. Tone Trace later grew in its own direction because I wanted a more accessible capture workflow, an editable correction model, and tools for importing/exporting curves created by Tone Trace.

Development also benefited from studying **Surge XT** and other mature open-source audio projects. Surge was especially useful as a practical reference for where JUCE already provides solid behavior, where accessibility or host integration needs explicit attention, and where our own early solutions were becoming more complicated than they needed to be. That kind of open source visibility helped Tone Trace, and it is one reason the project's own accessibility and regression-testing infrastructure is kept readable for other developers to study and adapt.

### Design and AI-written code

Finally, if a program does more than say “Hello, world!” and/or looks well-designed visually, every line responsible for such elevated standards was coded by AI—but the design is mine.

## Contact and support

Questions, bug reports, and accessibility feedback: `info@lanesaudio.com`. Include the plug-in format, host and version, operating system, and what you were doing when the problem occurred. For screen-reader issues, include the screen reader and what you expected to hear.

Tone Trace is free for audio work. If it helps your music, restoration, production, or broadcasting, donations are welcome but never required. I would rather people actually use Tone Trace than put it behind a checkout page.

[Donate via PayPal](http://paypal.me/dgl1984)

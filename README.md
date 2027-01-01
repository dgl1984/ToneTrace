# Tone Trace EQ 2.1

Tone Trace is a free graphic EQ from **Lanes Audio** that can also match the sound of two recordings. You can use it with a mouse, a keyboard or a screen reader.

It opens flat with 30 bands. You can use as few as one or as many as 120. [Try it on a recording](MANUAL.md#try-it-on-a-recording). As you move through the bands, you’ll hear a short tone at each band’s centre frequency. **Curve Description** tells you what you’ve boosted or cut.

Hear a whistle behind a voice? Press **A** just before you hear it and **A** again when it stops. The search runs only when you ask. If Tone Trace finds a peak, it reports the frequency and normally moves to the nearest band. Press **S** to listen to that band and **S** again to hear the whole recording. You decide whether to cut it.

Suppose you've replaced a line of narration and the new take sounds a little different. Let Tone Trace learn the original as the **Reference** and the replacement as the **Target**. Listen to the correction on the new take. If it's a little too dark, back off **Correction Strength** or adjust the high end yourself. You can save the result as a Model and use it again.

## Download and install

[Download Tone Trace EQ](https://github.com/dgl1984/ToneTrace/releases/latest). Check the version on the release page. This [manual](MANUAL.md) covers 2.1. If you're using 2.0.0, see the [2.0 manual](https://github.com/dgl1984/ToneTrace/blob/v2.0.0/MANUAL.md).

The universal macOS package includes AU, VST3 and CLAP for Apple Silicon and Intel Macs. **Version 2.1 has not been tested by hand on a Mac or with VoiceOver.**

On Windows 10 or 11 (x64), extract the Windows ZIP and copy the format your host uses:

- **CLAP** — Copy `Tone Trace EQ.clap` and the supplied `nvdaControllerClient.dll` together into `C:\Program Files\Common Files\CLAP\`. Keep the DLL beside the plug-in for NVDA announcements.
- **VST3** — Copy the entire `Tone Trace EQ.vst3` folder into `C:\Program Files\Common Files\VST3\`. Keep the files inside it together.

If you're updating, replace the copy in the folder your host already scans. Rescan plug-ins in your host if needed. Both formats have the same matching features and editor.

## Where to start

- [Adjust a band](MANUAL.md#editing-individual-bands) by ear or enter an exact value.
- [Find a sustained peak](MANUAL.md#find-a-sustained-peak) and explore quieter peaks in the same passage.
- [Match two recordings](MANUAL.md#your-first-match) and listen to the difference.
- [Automate a band](MANUAL.md#automate-a-band) to make a change for just part of a recording.

Press **H** in the editor for keyboard help. The [manual](MANUAL.md) covers the controls, file formats and troubleshooting. If you're upgrading, check the [release notes](RELEASE_NOTES.md) and [changelog](CHANGELOG.md) before playing a project with automation.

To build Tone Trace or work on the source, see [Contributing](CONTRIBUTING.md).

## License

Tone Trace EQ v1.0.0 and later are **source-available** under the Apache License 2.0 with the Commons Clause License Condition v1.0. See **[LICENSE](LICENSE)**.

You are explicitly welcome to use Tone Trace for personal or commercial **audio work**. This includes paid production and mastering, commercial radio and broadcasting, monetized streams and podcasts, released music, and similar work. Lanes Audio claims no royalty or ownership interest in audio merely because Tone Trace processed it.

The source may be inspected, studied, modified, and redistributed subject to the license. However, the license does **not** permit selling Tone Trace itself, a rebranded or lightly modified version of it, or another product or service whose value derives entirely or substantially from Tone Trace's software functionality. Contact `info@lanesaudio.com` to discuss a separate commercial software license.

## Credits

**[Victor Tsaran (vick08)](https://github.com/vick08)** contributed the macOS port, including universal Audio Unit, VST3, and CLAP builds for Apple Silicon and Intel Macs, installer packaging, and macOS build and validation checks in GitHub Actions. His VoiceOver work established the accessibility patterns used by the editor, including native macOS announcements.

Thanks to **[Nick (Nick6489)](https://github.com/Nick6489)** for adding Tone Trace curve import to **[Tonal Alloy](https://github.com/Nick6489/TonalAlloy)**. See the [Tonal Alloy guide](https://github.com/Nick6489/TonalAlloy/blob/main/docs/tone-trace.md) for import instructions.

Tone Trace was inspired by **[Spectrum Matcher](https://geraintluff.github.io/jsfx/)**, a REAPER JSFX by **Geraint Luff** that analyzes the spectral difference between an input and a reference and can apply an EQ correction from that comparison. Using Spectrum Matcher planted the seed for Tone Trace’s original match-EQ concept. Tone Trace later grew in its own direction because I wanted a more accessible capture workflow, an editable correction model, and tools for importing/exporting curves created by Tone Trace.

Development also benefited from studying **Surge XT** and other mature open-source audio projects. Surge was especially useful as a practical reference for where JUCE already provides solid behavior, where accessibility or host integration needs explicit attention, and where our own early solutions were becoming more complicated than they needed to be. That kind of open source visibility helped Tone Trace, and it is one reason the project's own accessibility and regression-testing infrastructure is kept readable for other developers to study and adapt.

### Design and AI-written code

Finally, if a program does more than say “Hello, world!” and/or looks well-designed visually, every line responsible for such elevated standards was coded by AI—but the design is mine.

## Contact and support

Questions, bug reports, accessibility feedback, and commercial software licensing: `info@lanesaudio.com`.

If Tone Trace saves you time and you would like to support its development, [donations are welcome](http://paypal.me/dgl1984), but never required.

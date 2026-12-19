# Tone Trace EQ 2.0

Tone Trace EQ is a free matching EQ and graphic equalizer from **Lanes Audio** for Windows (VST3 and CLAP) and macOS (AU, VST3 and CLAP). Use up to 120 bands to adjust a recording manually, match it to another recording, or edit the result of a match.

For example, when replacing a line of narration, use the original recording as the **Reference** and the replacement line as the **Target**. The **Correction** is the EQ Tone Trace applies to the Target. Save it as a **Model** (`.ttm`) to use it in another project. You can also save a manual EQ as a Model. See [Your first match](MANUAL.md#your-first-match) for step-by-step instructions.

## Working with the result

If the new take sounds closer but a little too dark, ease back **Correction Strength**. If only the top end needs work, limit the Correction to that range. You can try another matching mode with the same captures or adjust individual frequencies with up to 120 bands. Those bands also work as a graphic EQ on their own.

Press **R** to focus **Correction Resolution**. Use the arrow keys to adjust the number of bands, or press **Enter** to type a value.

To go straight to a frequency, press **F**, type **1k** and press **Enter**. Press **S** to solo the nearest band while audio plays. Press **S** again to hear the full mix. Solo stays active when you close the editor and affects renders.

The graph shows what Tone Trace measured and where it applied EQ. **Curve Description** gives you the comparison in words. With **Trace Curve** on, moving from band to band plays a tone at each band's frequency. You can capture both recordings, read the results, and enter exact adjustments using a keyboard and screen reader.

When the match sounds right, choose **Freeze Correction**. You can still edit it later, and your project saves the curve and your adjustments. A finished Correction works live with no lookahead and zero reported plug-in latency. You can also save the Reference for the next session, save the Model, or export an impulse response to use in a convolution processor.

## Take a match into Tonal Alloy

You can open a learned Tone Trace Model in [Tonal Alloy](https://github.com/Nick6489/TonalAlloy). It turns the curve into EQ bands you can edit and automate. For example, if a replacement line of narration matches the original except for a few sharp consonants, you can ease back the high frequencies just for those words.

Export a **Correction Model** (`.ttm`) and choose **Learned only** if prompted. Tonal Alloy plans to support version 2 Models at release. With a compatible build, choose **Include edits** or save your manual EQ directly. For builds that only read version 1, export an **impulse response** (`.wav`) to carry over your adjustments. In Tonal Alloy, press **Ctrl+O** to open the file. See [Using a Tone Trace Model in Tonal Alloy](MANUAL.md#using-a-tone-trace-model-in-tonal-alloy) for the steps and how to compare the result.

## Download and install

Get the public packages from [GitHub Releases](https://github.com/dgl1984/ToneTrace/releases). This guide covers **Tone Trace EQ 2.0** for **Windows 10/11 x64**. The package version is **2.0.0**. See the [release notes](RELEASE_NOTES.md) for package details and upgrade information.

The universal macOS package includes AU, VST3 and CLAP for Apple Silicon and Intel Macs. **Version 2.0 has not been tested by hand on a Mac or with VoiceOver.**

Extract the Windows ZIP and copy the format your host uses:

- **CLAP** — Copy `Tone Trace EQ.clap` and the supplied `nvdaControllerClient.dll` together into `C:\Program Files\Common Files\CLAP\`. Keep the DLL beside the plug-in for NVDA announcements.
- **VST3** — Copy the entire `Tone Trace EQ.vst3` folder into `C:\Program Files\Common Files\VST3\`. Keep the files inside it together.

Rescan plug-ins in your host if needed. Both formats have the same matching features and editor. For your first session, follow [Your first match](MANUAL.md#your-first-match).

## Documentation

- [User manual](MANUAL.md): installation, capture, editing, keyboard operation, and troubleshooting.
- [Changelog](CHANGELOG.md) and [release notes](RELEASE_NOTES.md): changes and upgrade information, including automation compatibility.
- [Contributing](CONTRIBUTING.md): building, testing, and working on the source.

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

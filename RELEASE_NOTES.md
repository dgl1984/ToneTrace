# Tone Trace EQ 2.0

An early Christmas present from Lanes Audio.

[Read the full Tone Trace 2.0 changelog](https://github.com/dgl1984/ToneTrace/blob/main/CHANGELOG.md#20)

## Finding and adjusting bands

- Press **R** to focus Correction Resolution without changing its value. From Capture, R opens the Correction page. On a Bands page, you stay on that page.
- Press **F**, type a frequency such as **1k** or **127.1**, and press **Enter** to move to the nearest band.
- Press **P** for the greatest positive boost or **C** for the greatest negative cut.
- **Curve Description** lists each boost and cut, its frequency range and where it reaches its maximum.
- Press **H** for keyboard help.

## Accessibility and platform support

Windows users can hear announcements directly through NVDA. Keep the supplied controller DLL beside the CLAP plug-in and copy the entire VST3 bundle.

The universal macOS package includes AU, VST3 and CLAP for Apple Silicon and Intel Macs. **Version 2.0 has not been tested by hand on a Mac or with VoiceOver.** Thanks to [Victor Tsaran](https://github.com/vick08) for the Mac port and VoiceOver work. If you encounter a problem, please [report it](https://github.com/dgl1984/ToneTrace/issues) with your macOS version, host and plug-in format.

## Listening to bands

With audio playing, press **S** to solo a band or a Bands page. Press **L** to lock the range while you move around the plug-in. Press **S** again to turn solo off.

**Solo affects renders and stays on when you close the editor.** Your project saves the solo and lock settings. When exporting an impulse response with **I**, choose **Soloed IR** to include the bandpass filter or **Full IR** to export the entire Correction.

## Saving manual EQ

You can now save and reopen a manual EQ without capturing a Reference or Target. Press **E** to export a Model and **M** to import it. Press **Shift+M** to open Select mode. The individual bands remain editable.

See [Terms used in the manual](https://github.com/dgl1984/ToneTrace/blob/v2.0.0/MANUAL.md#terms-used-in-this-manual) for the definitions of Reference, Target, Correction and Model.

## Sharing Models with earlier versions

Tone Trace EQ 2.0 reads version 1 and version 2 Models. The extension is still `.ttm`.

- **Include edits** saves a version 2 Model with your settings. Manual EQ also uses version 2.
- **Learned only** saves a version 1 Model for Tone Trace 1.3 and earlier. If you haven't edited the match, Tone Trace saves version 1 automatically.

For manual EQ, a WAV impulse response lets someone use your settings in a convolution processor. To keep editing the bands, they'll need the Model and Tone Trace EQ 2.0.

## Taking a match into Tonal Alloy

Thanks to [Nick](https://github.com/Nick6489) for [Tonal Alloy](https://github.com/Nick6489/TonalAlloy), which converts a Tone Trace curve into EQ bands you can edit and automate. Tonal Alloy now [reads version 2 Models](https://github.com/Nick6489/TonalAlloy/blob/main/docs/tone-trace.md). Choose **Include edits** to transfer your adjusted curve. For builds that read only version 1, choose **Learned only** or export a WAV impulse response to carry over your adjustments.

See [installation and upgrades](https://github.com/dgl1984/ToneTrace/blob/v2.0.0/MANUAL.md#getting-started) and [which file to send](https://github.com/dgl1984/ToneTrace/blob/v2.0.0/MANUAL.md#which-file-should-i-send).

Derek, Lanes Audio

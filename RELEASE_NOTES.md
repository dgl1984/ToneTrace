# Tone Trace EQ 2.0

An early Christmas present from Lanes Audio.

## Finding and adjusting bands

- Press **F**, type a frequency such as **1k** or **127.1**, and press **Enter** to move to the nearest band.
- Press **P** for the greatest positive boost or **C** for the greatest negative cut.
- **Curve Description** lists each boost and cut, its frequency range and where it reaches its maximum.
- Press **H** for keyboard help.

## Listening to bands

With audio playing, press **S** to solo a band or a Bands page. Press **L** to lock the range while you move around the plug-in. Press **S** again to turn solo off.

**Solo affects renders and stays on when you close the editor.** Your project saves the solo and lock settings. When exporting an impulse response with **I**, choose **Soloed IR** to include the bandpass filter or **Full IR** to export the entire Correction.

## Saving manual EQ

You can now save and reopen a manual EQ without capturing a Reference or Target. Press **E** to export a Model and **M** to import it. The individual bands remain editable.

See [Terms used in the manual](MANUAL.md#terms-used-in-this-manual) for the definitions of Reference, Target, Correction and Model.

## Sharing Models with earlier versions

Tone Trace EQ 2.0 reads version 1 and version 2 Models. The extension is still `.ttm`.

- **Include edits** saves a version 2 Model with your settings. Manual EQ also uses version 2.
- **Learned only** saves a version 1 Model for Tone Trace 1.3 and earlier. If you haven't edited the match, Tone Trace saves version 1 automatically.

For manual EQ, a WAV impulse response lets someone use your settings in a convolution processor. To keep editing the bands, they'll need the Model and Tone Trace EQ 2.0.

See [installation and upgrades](MANUAL.md#getting-started) and [which file to send](MANUAL.md#which-file-should-i-send).

Derek, Lanes Audio

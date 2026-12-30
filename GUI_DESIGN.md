# Tone Trace JUCE editor

The Windows VST3 and CLAP formats share one editor and the unchanged released
1.0.5 DSP engine. Default size is 960x780; minimum is 720x640. Compact layouts
reduce spacing and row height without shrinking the type. Bypass is the same
accessible control on every page, beside Options in the global focus order. The header
also shows workflow status and output gain. Match and Analysis follows the page selector in the Capture tab order. Press Shift+M from any page to open the same workflow menu.

New instances open on Capture and transfer with the graphic EQ ready. The first controls are Match and Analysis and Match Mode. The Analysis submenu starts, finishes or cancels a peak search and recalls or browses the results. The menu offers Learn Reference, Learn Target, Correct Target and Freeze Correction as their prerequisites become available. The page also provides status, transfers and Curve Description. Status is reachable on every page. Correction
groups Gain, the guard switch and its dBFS ceiling under Output. Bands use fixed groups of ten faders except for a partial last page,
with frequency labels, a neutral-position mark, and exact dB values. Resolution
remains available on Bands pages. Bypass is in the bottom row on every page. When tabs
would be too narrow, All pages opens the complete page menu; Down on the
selected tab opens the same menu. Left/Right and Ctrl+Tab still reach every page.
Invalid exact-entry messages have a dedicated row, never an overlay on controls.

The graph spans 10 Hz to 30 kHz with labeled frequency and dB axes. Its legend
identifies Reference (warm solid), Target (blue dashed), and Correction + gain
(thicker mint line). The shared auto scale is explicitly labeled. Reference and
Target show levels relative to each spectrum's mean; the pointer readout uses
the same normalization, with nearest measured spectrum values. Correction is
output dB including Correction Gain in both the plot and pointer readout. Trace
Curve highlights the selected fader and marks its position on the output curve.
Clicking the graph in Trace mode uses the same nearest-band selection as Find.
The graph stays outside the accessibility tree. Keyboard users can use Find,
the band faders and Curve Readout to select and edit the same values.

During a requested peak search the live input uses a fixed −130 to 0 dBFS scale independent of the auto-scaled curves. Retain both units in compact and Trace views. After a search the violet triangle marks the last measured peak independently of Trace and hover. Shift+A reads the same result. Solo replaces the ordinary header with frequency limits and render or bypass status.

Graph paths and completed descriptions are cached until profile revision or
render inputs change. Pointer movement reuses the cached profile and paths.
Telemetry still updates Status and contextual reporting, without rebuilding
unchanged curves. Reference reports read an immutable published capture prefix;
ongoing audio can append while a report copies earlier samples. Reader pins
protect against reset and storage replacement. Capture storage is provisioned
on the control thread when capture is requested, not for idle/frozen instances.

Curve Description describes a ready Reference, then the finalized Target while
matching runs, then the completed Reference/Target/Correction relationship.
Reports describe measurements rather than artistic intent. The field retains
its name, copying behavior and keyboard position. Status changes are throttled
while focused. Band values expose a string Value interface with dB units;
adjacent frequency names remain distinct.

Left/Right navigates bands, Up/Down changes 1 dB, Page Up/Down changes 6 dB,
Home/End selects limits, and 0/N neutralizes. Enter opens exact entry. Return commits, Escape cancels and Tab commits before moving focus. Finish entry before changing pages. T/F2
toggles Trace Curve. Ctrl+Tab/Ctrl+Shift+Tab changes pages. Ordinary controls and
text entry retain their keys. Wheel steps are 1 dB or 6 dB with Shift;
double-click neutralizes. Notification tones are suppressed when disabled,
bypassed, or offline. Frozen navigation and stopped-transport policy are retained.

Tests render the actual editor at minimum/default/wide/maximum sizes in empty,
learned, and bypassed states, including nonzero gain, 120 bands, and invalid entry. They check focusable bounds,
names, order and overlap. These software renders do not replace packaged-binary
DAW, screen-reader, listening, or physical-DPI acceptance.

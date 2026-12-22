#include "ToneTraceReadOnlyField.h"
#include "platform/ToneTraceAnnouncements.h"

ToneTraceReadOnlyField::ToneTraceReadOnlyField(const juce::String& name,
                                               const juce::String& description,
                                               bool multiLine)
{
    setName(name);
    setTitle(name);
    setDescription(description);
    setHelpText(description);
    setTooltip(description);
    setAccessible(true);
    setWantsKeyboardFocus(true);
    setReadOnly(true);
    setMultiLine(multiLine, true);
    setReturnKeyStartsNewLine(false);
    // Keep Tab/Shift+Tab as focus navigation even if JUCE defaults change.
    // This field is a readable telemetry stop, not an editable text surface.
    setTabKeyUsedAsCharacter(false);
    setScrollbarsShown(multiLine);
}

bool ToneTraceReadOnlyField::keyPressed(const juce::KeyPress& key)
{
    // JUCE suppresses navigation in read-only mode. Move the real text
    // selection so UI Automation and VoiceOver see caret and range changes.
    const auto mods = key.getModifiers();
    const bool select = mods.isShiftDown();
    const bool command = mods.isCommandDown();
   #if JUCE_MAC
    if (mods.isCtrlDown()) return false;
    const bool word = mods.isAltDown();
   #else
    if (mods.isAltDown()) return false;
    const bool word = command;
   #endif
    const int code = key.getKeyCode();
    if (command && code == 'A') return selectAll();
    if (command && code == 'C') return copyToClipboard();
   #if JUCE_MAC
    if (command && code == juce::KeyPress::leftKey) return moveCaretToStartOfLine(select);
    if (command && code == juce::KeyPress::rightKey) return moveCaretToEndOfLine(select);
   #endif
    if (code == juce::KeyPress::leftKey) return moveCaretLeft(word, select);
    if (code == juce::KeyPress::rightKey) return moveCaretRight(word, select);
    if (code == juce::KeyPress::upKey) return command ? moveCaretToTop(select) : moveCaretUp(select);
    if (code == juce::KeyPress::downKey) return command ? moveCaretToEnd(select) : moveCaretDown(select);
    if (code == juce::KeyPress::homeKey) return command ? moveCaretToTop(select) : moveCaretToStartOfLine(select);
    if (code == juce::KeyPress::endKey) return command ? moveCaretToEnd(select) : moveCaretToEndOfLine(select);
    if (code == juce::KeyPress::pageUpKey) return pageUp(select);
    if (code == juce::KeyPress::pageDownKey) return pageDown(select);
    return false;
}

void ToneTraceReadOnlyField::setContent(
    const juce::String& text,
    bool announce,
    juce::AccessibilityHandler::AnnouncementPriority priority)
{
    if (getText() != text)
    {
        const auto highlighted = hasKeyboardFocus(false) ? getHighlightedRegion() : juce::Range<int>{};
        const int first = std::min(highlighted.getStart(), text.length());
        const int last = std::min(highlighted.getEnd(), text.length());
        const bool backwards = getCaretPosition() == highlighted.getStart();
        setText(text, false);
        // JUCE anchors a new selection at the existing caret.
        setCaretPosition(backwards ? last : first);
        if (first != last) setHighlightedRegion({ first, last });
    }
    if (announce && text.isNotEmpty() && text != lastAnnouncement_)
    {
        lastAnnouncement_ = text;
        tonetrace::platform::announce(*this, text, priority);
    }
}

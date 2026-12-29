#include "A11yKeys.h"
#include "A11yParameters.h"
#include "AccessibleDialog.h"
#include "AccessibleListCell.h"
#include "AccessibleOverlay.h"
#include "AccessibleParameterList.h"
#include "AccessibleToggleButton.h"
#include "ModalKeySurface.h"
#include "ScreenReaderAnnouncer.h"
#include "TextValueSlider.h"

#include <clocale>
#include <cmath>
#include <iostream>
#include <memory>

namespace
{
using Key = juce::KeyPress;
using Mods = juce::ModifierKeys;
using Range = juce::NormalisableRange<float>;
using ID = juce::ParameterID;
constexpr int ctrl = Mods::ctrlModifier | Mods::commandModifier;
constexpr int alt = Mods::altModifier;
constexpr int shift = Mods::shiftModifier;

struct Failure {};

void require (bool cond, const char* msg)
{
    if (! cond)
    {
        std::cerr << "FAILED: " << msg << std::endl;
        throw Failure {};
    }
}

bool nearValue (float actual, float expected)
{
    return std::abs (actual - expected) < 1.0e-6f;
}

[[maybe_unused]] void compileCheckDialogs()
{
    juce::Component host;
    a11y::askForText ("Save", "Name", "Preset", [] (bool, juce::String) {});
    a11y::confirm ("Replace", "Replace slot? Press Y or N.", [] (bool) {});
    (void) a11y::announce (host, "Ready", a11y::Speech::interrupt);
    a11y::notifyToggleChanged (host, true);
}

void testKeys()
{
    const Key shortcut ('A', ctrl, 'a');
    require (a11y::modsAre (shortcut.getModifiers(), true, false, false), "Ctrl is command on Windows");
    require (a11y::is (shortcut, 'a', true) && ! a11y::is (shortcut, 'A'), "Ctrl+A exact modifiers and case");
    require (a11y::isContextMenuKey (Key (Key::F10Key, shift, 0)), "Shift+F10");
    require (a11y::isContextMenuKey (Key (0x5D, 0, 0)), "Applications key");
    require (! a11y::isContextMenuKey (Key (']', 0, ']')), "Closing bracket is not Applications");
    require (a11y::searchCharacter (Key ('B', 0, 'B')) == 'b', "ASCII search");
    require (a11y::searchCharacter (Key ('A', shift, L'\u0424')) == L'\u0444', "Cyrillic Shift search");
    require (a11y::searchCharacter (Key ('1', shift, '!')) == '1', "Shift+1 search");
    for (int code : { Key::F1Key, Key::F24Key, Key::deleteKey, Key::insertKey, Key::rightKey, Key::upKey })
        require (a11y::searchCharacter (Key (code)) == 0, "Non-printable key started search");

    const juce::StringArray names { "Alpha", juce::String (L"\u0424\u0430"), "alto" };
    const auto name = [&] (int i) { return names[i]; };
    require (a11y::findByInitial (3, 2, 1, 'a', name) == 0, "Forward search wrap");
    require (a11y::findByInitial (3, 0, -1, 'A', name) == 2, "Backward search wrap");
    require (a11y::findByInitial (3, 0, 1, L'\u0444', name) == 1, "Cyrillic initial");
}

struct FiveSteps final : juce::AudioParameterFloat
{
    FiveSteps() : AudioParameterFloat (ID { "steps", 1 }, "Steps", Range (0, 1), 0) {}
    bool isDiscrete() const override { return true; }
    int getNumSteps() const override { return 5; }
};

void testParameters()
{
    const auto db = juce::AudioParameterFloatAttributes().withLabel ("dB");
    juce::AudioParameterFloat gain (ID { "gain", 1 }, "Gain", Range (-12, 12), -3,
        db.withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1); }));
    juce::AudioParameterFloat labelled (ID { "label", 1 }, "Label", Range (-12, 12), -3,
        db.withStringFromValueFunction ([] (float v, int) { return juce::String (v, 1) + " dB"; }));
    require (a11y::valueText (gain) == "-3.0 dB", "Append unit");
    require (a11y::valueText (labelled) == "-3.0 dB", "Do not repeat unit");

    FiveSteps discrete;
    require (nearValue (a11y::steppedValue (discrete, 1, a11y::StepSize::normal), 0.25f), "Zero-interval discrete step");
    juce::AudioParameterFloat mix (ID { "mix", 1 }, "Mix", Range (0, 100, 0.25f), 0,
                                   juce::AudioParameterFloatAttributes().withLabel ("%"));
    require (nearValue (a11y::steppedValue (mix, 1, a11y::StepSize::fine), 0.0025f), "Fine step snaps to next interval");

    juce::AudioParameterChoice mode (ID { "mode", 1 }, "Mode", juce::StringArray { "Low", "High" }, 0);
    juce::AudioParameterBool bypass (ID { "bypass", 1 }, "Bypass", false);
    const auto accepts = [] (const juce::RangedAudioParameter& p, const char* text, float expected)
    {
        float value = -1;
        require (a11y::parseTypedValue (p, text, value) && nearValue (value, expected), text);
    };
    accepts (gain, "3.5", 15.5f / 24);
    accepts (gain, "-3dB", 9.0f / 24);
    accepts (gain, "-3,5", 8.5f / 24);
    accepts (mix, "50%", 0.5f);
    accepts (mode, "lOw", 0);
    accepts (mode, "HIGH", 1);
    accepts (bypass, "on", 1);
    accepts (bypass, "off", 0);
    accepts (bypass, "1", 1);
    accepts (bypass, "0", 0);
    float value = 0;
    for (auto text : { "1..2", "--5", "12-3", "10 garbage", "0x10", "-13", "13" })
        require (! a11y::parseTypedValue (gain, text, value), text);
    require (! a11y::parseTypedValue (mode, "1", value), "Numeric choice");
    require (! a11y::parseTypedValue (mode, "Hi", value), "Partial choice");
    require (! a11y::parseTypedValue (bypass, "maybe", value), "Invalid boolean");
}

struct TestProcessor final : juce::AudioProcessor
{
    TestProcessor()
    {
        using Group = juce::AudioProcessorParameterGroup;
        auto parent = std::make_unique<Group> ("parent", "Parent", " / ");
        auto child = std::make_unique<Group> ("child", "Child", " / ");
        for (auto name : { "Gain", "Pan" })
            child->addChild (std::make_unique<juce::AudioParameterFloat> (ID { name, 1 }, name, Range (0, 4, 1), 2));
        parent->addChild (std::move (child));
        for (auto name : { "Mix", "Rate" })
            parent->addChild (std::make_unique<juce::AudioParameterFloat> (ID { name, 1 }, name, Range (0, 4, 1), 2));
        addParameterGroup (std::move (parent));
    }

    const juce::String getName() const override { return "Test"; }
    void prepareToPlay (double, int) override {}
    void releaseResources() override {}
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override {}
    double getTailLengthSeconds() const override { return 0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool hasEditor() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}
    void getStateInformation (juce::MemoryBlock&) override {}
    void setStateInformation (const void*, int) override {}
};

void testParameterList()
{
    TestProcessor processor;
    auto entries = AccessibleParameterList::fromProcessor (processor);
    require (entries.size() == 4 && entries[0].group == "Parent / Child" && entries[1].group == "Parent / Child"
             && entries[2].group == "Parent" && entries[3].group == "Parent", "Nested parameter paths");
    auto& gain = *entries.front().parameter;
    require (a11y::setByUser (gain, 0) && ! a11y::setByUser (gain, 0), "Silent lower edge");
    require (a11y::setByUser (gain, 1) && ! a11y::setByUser (gain, 1), "Silent upper edge");
    require (a11y::setByUser (gain, 0.5f), "Changed spoken value");
   #if ! JUCE_DEBUG
    // Debug deliberately asserts on invalid entries before filtering them.
    entries.insert (entries.begin(), AccessibleParameterList::Entry { nullptr, "Invalid", {} });
   #endif
    AccessibleParameterList list (std::move (entries));
    require (list.currentLine() == "Gain, 2", "Initial parameter line");
    const auto press = [&] (int code, int mods, const char* line)
    {
        require (list.keyPressed (Key (code, mods, 0)) && list.currentLine() == line, line);
    };
    press (Key::endKey, 0, "Pan, 2");
    press (Key::rightKey, 0, "Rate, 2");
    press (Key::homeKey, 0, "Mix, 2");
    press (Key::leftKey, 0, "Gain, 2");
    press (Key::endKey, ctrl, "Rate, 2");
    press (Key::homeKey, ctrl, "Gain, 2");
    press (Key::homeKey, alt, "Gain, 0");
    require (gain.getValue() == 0, "Minimum");
    press (Key::upKey, alt, "Gain, 1");
    press (Key::endKey, alt, "Gain, 4");
    require (gain.getValue() == 1, "Maximum");
    press (Key::downKey, alt, "Gain, 3");
    press (Key::backspaceKey, 0, "Gain, 2");
    require (gain.getValue() == gain.getDefaultValue(), "Default");
}

// JUCE requires a focused peer even for in-process keyboard traversal. No HWND or rendering.
class HeadlessPeer final : public juce::ComponentPeer
{
public:
    HeadlessPeer (juce::Component& owner, int flags) : ComponentPeer (owner, flags) {}
    void* getNativeHandle() const override { return nullptr; }
    void setVisible (bool on) override { visible = on; }
    bool isShowing() const override { return visible && ! minimised; }
    void setBounds (const juce::Rectangle<int>& r, bool full) override { bounds = r; fullscreen = full; }
    juce::Rectangle<int> getBounds() const override { return bounds; }
    juce::Point<float> localToGlobal (juce::Point<float> p) override { return p + bounds.getPosition().toFloat(); }
    juce::Point<float> globalToLocal (juce::Point<float> p) override { return p - bounds.getPosition().toFloat(); }
    bool contains (juce::Point<int> p, bool) const override { return bounds.withZeroOrigin().contains (p); }
    void setMinimised (bool on) override { minimised = on; }
    bool isMinimised() const override { return minimised; }
    void setFullScreen (bool on) override { fullscreen = on; }
    bool isFullScreen() const override { return fullscreen; }
    OptionalBorderSize getFrameSizeIfPresent() const override { return {}; }
    juce::BorderSize<int> getFrameSize() const override { return {}; }
    bool setAlwaysOnTop (bool) override { return false; }
    void toFront (bool focus) override { if (focus) grabFocus(); }
    void toBehind (juce::ComponentPeer*) override {}
    bool isFocused() const override { return focused; }
    void grabFocus() override { focused = true; }
    void setTitle (const juce::String&) override {}
    void setIcon (const juce::Image&) override {}
    void repaint (const juce::Rectangle<int>&) override {}
    void performAnyPendingRepaintsNow() override {}
    void setAlpha (float) override {}
    juce::StringArray getAvailableRenderingEngines() override { return {}; }
    void textInputRequired (juce::Point<int>, juce::TextInputTarget&) override {}

private:
    juce::Rectangle<int> bounds;
    bool visible = false, minimised = false, fullscreen = false, focused = false;
};

struct HeadlessParent final : juce::Component
{
   #if JUCE_MAJOR_VERSION >= 9
    juce::ComponentPeer* createNewPeer (const juce::DesktopWindowOptions& options) override
    {
        return new HeadlessPeer (*this, options.getStyleFlags());
    }
   #else
    juce::ComponentPeer* createNewPeer (int flags, void*) override
    {
        return new HeadlessPeer (*this, flags);
    }
   #endif
};

void testModal()
{
    HeadlessParent parent;
    parent.setSize (320, 200);
    parent.addToDesktop (0);
    parent.setVisible (true);
    juce::Component outside, inside;
    outside.setWantsKeyboardFocus (true);
    inside.setWantsKeyboardFocus (true);
    parent.addAndMakeVisible (outside);
    ModalKeySurface modal ("Properties");
    modal.addAndMakeVisible (inside);
    modal.open (parent);
    require (modal.isShowingModal() && modal.getBounds() == parent.getLocalBounds(), "Modal open");
    parent.setSize (640, 480);
    require (modal.getBounds() == parent.getLocalBounds(), "Modal resize");
    require (! modal.keyPressed (Key (Key::F4Key, alt, 0)), "Allow Alt+F4");
    require (! modal.keyPressed (Key (Key::tabKey, alt, 0)), "Allow Alt+Tab");
    require (modal.keyPressed (Key ('z')) && modal.keyPressed (Key (Key::spaceKey)), "Consume modal keys");
    modal.grabKeyboardFocus();
    require (modal.hasKeyboardFocus (false), "Initial modal focus");
    require (modal.keyPressed (Key (Key::tabKey)) && modal.hasKeyboardFocus (true), "Tab escaped modal");
}

void testListCell()
{
    int menu = -2, activated = -2, changes = 0;
    AccessibleListCell cell ("Slots");
    cell.getCount = [] { return 0; };
    cell.onContextMenu = [&] (int row) { menu = row; };
    cell.onActivate = [&] (int row) { activated = row; };
    require (cell.keyPressed (Key (Key::F10Key, shift, 0)) && menu == -1, "Empty context menu");
    require (cell.keyPressed (Key (Key::returnKey)) && activated == -1, "Empty activation");
    cell.getCount = [] { return 3; };
    cell.getLine = [] (int i) { return "Slot " + juce::String (i + 1); };
    cell.onCursorChanged = [&] (int) { ++changes; };
    auto handler = cell.createAccessibilityHandler();
    const auto move = [&] (int code, int row, int expectedChanges)
    {
        require (cell.keyPressed (Key (code)) && cell.getCursor() == row && changes == expectedChanges, "List navigation or edge");
        require (handler->getTitle() == cell.currentLine() && cell.currentLine() == cell.getLine (row), "Live list title");
    };
    move (Key::upKey, 0, 0);
    move (Key::downKey, 1, 1);
    move (Key::endKey, 2, 2);
    move (Key::downKey, 2, 2);
    move (Key::upKey, 1, 3);
    move (Key::homeKey, 0, 4);
}

void testControls()
{
    int changes = 0;
    TextValueSlider slider ("Gain");
    slider.setRange (-12, 12, 1);
    slider.onUserValue = [&] (double) { ++changes; };
    slider.setFromHost (5);
    require (slider.getValue() == 5 && changes == 0, "Host echo");
    require (slider.keyPressed (Key (Key::homeKey)) && slider.getValue() == -12, "Slider minimum");
    require (slider.keyPressed (Key (Key::endKey)) && slider.getValue() == 12 && changes == 2, "Slider maximum");
    require (std::isnan (slider.defaultValue) && slider.keyPressed (Key (Key::backspaceKey))
             && slider.keyPressed (Key (Key::deleteKey)) && changes == 2, "Consume reset without default");

    a11y::AccessibleToggleButton radio ("Loop");
    radio.setRadioGroupId (1);
    radio.setToggleState (true, juce::dontSendNotification);
    auto handler = radio.createAccessibilityHandler();
    require (handler->getActions().invoke (juce::AccessibilityActionType::toggle) && radio.getToggleState(), "Radio deselected");
    a11y::AccessibleTextToggle text ("Solo");
    text.setClickingTogglesState (true);
    require (text.createAccessibilityHandler()->getValueInterface() == nullptr, "Redundant toggle value");

    a11y::Announcer announcer (slider);
    announcer.say ("Done");
    announcer.sayLatest ("Fast");
    announcer.sayIfChanged ("Status");
    announcer.sayIfChanged ("Status");
    announcer.clear();
}

void testOverlays()
{
    juce::Component parent, widget;
    parent.addAndMakeVisible (widget);
    widget.setBounds (5, 6, 100, 30);
    juce::AudioParameterFloat param (ID { "volume", 1 }, "Volume", Range (0, 1), 0);
    a11y::ParameterOverlay overlay (param);
    overlay.attachTo (widget);
    require (overlay.getParentComponent() == &parent && overlay.getBounds() == widget.getBounds(), "Attach overlay");
    widget.setBounds (10, 15, 50, 20);
    require (overlay.getBounds() == widget.getBounds(), "Overlay resize");
    auto handler = overlay.createAccessibilityHandler();
    auto* value = handler->getValueInterface();
    require (value != nullptr && ! value->isReadOnly(), "Writable overlay");
    for (bool on : { false, true })
    {
        widget.setVisible (on);
        require (overlay.isVisible() == on, "Overlay visibility");
        widget.setEnabled (on);
        require (overlay.isEnabled() == on && value->isReadOnly() == ! on, "Overlay enablement");
    }
    overlay.detach();
    require (overlay.getParentComponent() == nullptr, "Detach overlay");
    for (int code : { Key::spaceKey, Key::returnKey })
    {
        auto action = std::make_unique<a11y::ActionOverlay> ("Load", "Alt+O");
        action->attachTo (widget);
        action->onPress = [&action] { action.reset(); };
        require (action->keyPressed (Key (code)) && ! action, "Self-destroying overlay");
    }
}
} // namespace

int main()
{
    // JUCE uses wide C character classification; keep numeric parsing in the C locale.
   #if JUCE_WINDOWS
    std::setlocale (LC_CTYPE, ".UTF8");
   #else
    std::setlocale (LC_CTYPE, "");
   #endif
    juce::ScopedJuceInitialiser_GUI gui;
    try
    {
        testKeys();
        testParameters();
        testParameterList();
        testModal();
        testListCell();
        testControls();
        testOverlays();
    }
    catch (const Failure&)
    {
        return 1;
    }
    return 0;
}

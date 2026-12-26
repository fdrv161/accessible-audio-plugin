// Compile-and-link check for every template in assets/templates/.
// Never runs a GUI; instantiates each class and helper so C++ checks all templates.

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

namespace
{
class DummyModal final : public ModalKeySurface
{
public:
    DummyModal() : ModalKeySurface ("Test Modal") {}
};

// Keep everything referenced without executing GUI calls in headless CI.
void touchAllTemplates (juce::AudioProcessor& processor, juce::RangedAudioParameter& param)
{
    juce::Component host;

    (void) a11y::announce (host, "Ready", a11y::Speech::interrupt);
    a11y::notifyToggleChanged (host, true);
    a11y::Announcer announcer (host);
    announcer.say ("Done");
    announcer.sayLatest ("Fast");
    announcer.sayIfChanged ("Status");
    announcer.clear();

    const juce::KeyPress key ('a', juce::ModifierKeys::commandModifier, 'a');
    (void) a11y::is (key, 'a', true);
    (void) a11y::isContextMenuKey (key);
    (void) a11y::searchCharacter (key);
    (void) a11y::findByInitial (2, 0, 1, 'a', [] (int) { return juce::String ("Alpha"); });

    (void) a11y::valueText (param);
    (void) a11y::steppedValue (param, 1, a11y::StepSize::normal);
    (void) a11y::setByUser (param, 0.5f);
    float parsed = 0.0f;
    (void) a11y::parseTypedValue (param, "0.5", parsed);

    AccessibleListCell listCell ("Slots");
    listCell.setCursor (0, false);

    auto entries = AccessibleParameterList::fromProcessor (processor);
    AccessibleParameterList paramList (std::move (entries));
    (void) paramList.currentLine();

    a11y::ParameterOverlay paramOverlay (param);
    paramOverlay.attachTo (host);
    a11y::ActionOverlay actionOverlay ("Load", "Alt+O");
    actionOverlay.attachTo (host);

    TextValueSlider slider ("Gain");
    slider.setFromHost (0.0);

    a11y::AccessibleToggleButton checkBox ("Loop");
    a11y::AccessibleTextToggle textToggle ("Solo");
    (void) checkBox.createAccessibilityHandler();
    (void) textToggle.createAccessibilityHandler();

    DummyModal modal;
    modal.requestClose();

    a11y::askForText ("Save", "Name", "Preset", [] (bool, juce::String) {});
    a11y::confirm ("Replace", "Replace slot? Press Y or N.", [] (bool) {});
}
} // namespace

int main()
{
    volatile bool run = false;
    if (run)
    {
        juce::AudioProcessor* p = nullptr;
        juce::RangedAudioParameter* param = nullptr;
        touchAllTemplates (*p, *param);
    }
    return 0;
}

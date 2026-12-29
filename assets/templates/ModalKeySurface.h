#pragma once
#include <juce_gui_basics/juce_gui_basics.h>
#include <functional>
#include "A11yKeys.h"
#include "ScreenReaderAnnouncer.h"

// Base for a modal screen inside the plugin window (browser, editor, properties, About).
// - Remembers where focus was and returns it on close (to the opening button if opened
//   by a button, or to a target you pass, e.g. the main list when opened by a hotkey).
// - Tab/Shift+Tab cycle only inside the screen.
// - Escape closes asynchronously (never delete or hide a component inside its own
//   keyPressed: defect RT-03).
// - Every other key, including key releases, is consumed: nothing leaks to the DAW
//   (REAPER would run its own actions). Alt+F4 and Alt+Tab/Cmd+Tab are left to the system.
// - Covers the parent (blocking mouse clicks to background controls) and follows parent
//   resizes. If the editor has a central key router, check isShowingModal() so editor
//   shortcuts do not run behind the modal screen.
// - Exposed as a named group: when focus enters, NVDA says the screen name once
//   ("Properties grouping"), so usually no extra entry announcement is needed.
// Subclasses override handleSurfaceKey() and firstFocusTarget().
class ModalKeySurface : public juce::Component, private juce::ComponentListener
{
public:
    std::function<void()> onClosed; // after close and focus return

    explicit ModalKeySurface (const juce::String& screenName)
    {
        setTitle (screenName);
        setWantsKeyboardFocus (true);
        setFocusContainerType (FocusContainerType::keyboardFocusContainer);
    }

    ~ModalKeySurface() override
    {
        if (observedParent != nullptr)
            observedParent->removeComponentListener (this);
    }

    // Show on top of `parent`. `returnTo` = where focus goes on close (default: the
    // component focused right now). `entryText` = optional extra phrase spoken after the
    // focus lands ("5 loaded slots"); do not repeat what the focused element says itself.
    void open (juce::Component& parent, juce::Component* returnTo = nullptr, const juce::String& entryText = {})
    {
        if (observedParent != nullptr)
            observedParent->removeComponentListener (this);
        observedParent = &parent;
        observedParent->addComponentListener (this);

        returnFocus = returnTo != nullptr ? returnTo : juce::Component::getCurrentlyFocusedComponent();
        parent.addAndMakeVisible (*this);
        setBounds (parent.getLocalBounds());
        toFront (false);
        isOpen = true;

        // Let JUCE and the host finish their own focus change first, then set ours.
        juce::MessageManager::callAsync ([safeThis = juce::Component::SafePointer<ModalKeySurface> (this), entryText]
        {
            if (safeThis == nullptr || ! safeThis->isOpen)
                return;
            auto* target = safeThis->firstFocusTarget();
            moveFocusTo (target != nullptr ? *target : *safeThis);
            if (entryText.isNotEmpty())
                a11y::announce (*safeThis, entryText, a11y::Speech::queue); // after the focus speech
        });
    }

    void requestClose()
    {
        juce::MessageManager::callAsync ([safeThis = juce::Component::SafePointer<ModalKeySurface> (this)]
        {
            if (safeThis != nullptr)
                safeThis->closeNow();
        });
    }

    bool isShowingModal() const noexcept { return isOpen; }

    bool keyPressed (const juce::KeyPress& key) override
    {
        if (handleSurfaceKey (key))
            return true;

        if (a11y::is (key, juce::KeyPress::escapeKey))
        {
            requestClose();
            return true;
        }

        // System window/app switching must never be swallowed (KEY-08).
        if (a11y::is (key, juce::KeyPress::F4Key, false, true))
            return false;
        if (key.getKeyCode() == juce::KeyPress::tabKey && (key.getModifiers().isAltDown() || key.getModifiers().isCommandDown())) // a11y-ignore: KEY-05 both Alt+Tab and Shift+Alt+Tab belong to the OS
            return false;

        if (key.getKeyCode() == juce::KeyPress::tabKey
            && ! key.getModifiers().isCtrlDown() && ! key.getModifiers().isAltDown()
            && ! key.getModifiers().isCommandDown())
        {
            const bool forwards = ! key.getModifiers().isShiftDown();
            auto* focused = juce::Component::getCurrentlyFocusedComponent();
            if (focused != nullptr && isParentOf (focused))
            {
                // Focused child inside this focus container: wraps inside this container.
                focused->moveKeyboardFocusToSibling (forwards);
            }
            else
            {
                // When `this` itself (or nothing inside) has focus, calling
                // moveKeyboardFocusToSibling() on `this` would escape into the parent
                // container because JUCE searches from getParentComponent().
                juce::Component* target = nullptr;
                if (auto traverser = createFocusTraverser())
                {
                    auto all = traverser->getAllComponents (this);
                    if (! all.empty())
                        target = forwards ? all.front() : all.back();
                }
                if (target == nullptr)
                    target = firstFocusTarget();
                if (target != nullptr && target != this && isParentOf (target))
                    moveFocusTo (*target);
            }
            return true;
        }

        return true; // the modal screen owns the whole keyboard
    }

    // Key releases must not reach the DAW either.
    bool keyStateChanged (bool) override { return isOpen; }

protected:
    // Screen-specific keys. Return true if handled.
    virtual bool handleSurfaceKey (const juce::KeyPress&) { return false; }

    // Component that receives focus on open (first useful control).
    virtual juce::Component* firstFocusTarget() { return nullptr; }

    static void moveFocusTo (juce::Component& target)
    {
        target.grabKeyboardFocus();
        // Explicit UIA focus event: in REAPER NVDA sometimes misses the move without it.
        if (auto* handler = target.getAccessibilityHandler())
            handler->grabFocus();
    }

    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override
    {
        return std::make_unique<juce::AccessibilityHandler> (*this, juce::AccessibilityRole::group);
    }

private:
    void componentMovedOrResized (juce::Component& component, bool, bool) override
    {
        if (&component == observedParent && isOpen)
            setBounds (component.getLocalBounds());
    }

    void componentBeingDeleted (juce::Component& component) override
    {
        if (&component == observedParent)
            observedParent = nullptr;
    }

    juce::Component* findFallbackFocusTarget (juce::Component* parent) const
    {
        if (parent == nullptr)
            return nullptr;
        if (auto traverser = parent->createFocusTraverser())
        {
            for (auto* c : traverser->getAllComponents (parent))
                if (c != nullptr && c != this && ! isParentOf (c) && c->isShowing() && c->isEnabled())
                    return c;
        }
        return parent->getWantsKeyboardFocus() && parent->isShowing() && parent->isEnabled() ? parent : nullptr;
    }

    void closeNow()
    {
        if (! isOpen)
            return;
        isOpen = false;

        if (observedParent != nullptr)
        {
            observedParent->removeComponentListener (this);
            observedParent = nullptr;
        }

        auto target = returnFocus;
        returnFocus = nullptr;
        auto* parent = getParentComponent();

        // Move focus BEFORE hiding: a hidden focused component means silence and keys
        // going to the DAW (defect FOC-02).
        juce::Component* focusDest = nullptr;
        if (target != nullptr && target->isShowing() && target->isEnabled()
            && target != this && ! isParentOf (target))
            focusDest = target.getComponent();
        else
            focusDest = findFallbackFocusTarget (parent);

        if (focusDest != nullptr)
        {
            // JUCE may think focus "did not change" and skip the UIA event; clear it first.
            juce::AccessibilityHandler::clearCurrentlyFocusedHandler();
            moveFocusTo (*focusDest);
        }

        setVisible (false);
        if (parent != nullptr)
            parent->removeChildComponent (this);

        if (onClosed)
            onClosed();
    }

    juce::Component::SafePointer<juce::Component> returnFocus;
    juce::Component::SafePointer<juce::Component> observedParent;
    bool isOpen = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ModalKeySurface)
};

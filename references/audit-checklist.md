# Defect catalog

Every known accessibility defect of JUCE plugins, with one stable ID. The audit
script prints these IDs; reports and fixes should cite them.

Each entry has: severity (critical = unusable, major = confusing or costly,
minor = comfort), how it is found (script rule, uia_inspect.ps1, grep, manual),
what the user hears, the cause, the fix, and how to verify. "Seen in" names the
real project where it happened (LSampler-24 iteration TESTnnn, ToneTrace, Surge XT,
OSARA).

Areas: SPK speech, FOC focus, KEY keyboard, CTL controls, DLG dialogs and menus,
PAR host parameters, RT threads and lifetime, BLD build.

Quick audit order: BLD, then FOC, KEY, SPK, CTL, DLG, PAR, RT. Critical items of
every area first.

## SPK: speech

### SPK-01
**postAnnouncement on Windows.** Critical. Script.
- Hears: a separate Windows voice (sounds like Narrator) at its own speed and
  volume; NVDA and JAWS say nothing, nothing on braille.
- Cause: on Windows JUCE implements AccessibilityHandler::postAnnouncement with
  SAPI ISpVoice, not with UI Automation (still true in JUCE 9.0.7, December 2026).
- Fix: a11y::announce (templates/ScreenReaderAnnouncer). Keep postAnnouncement only
  in a macOS branch, where VoiceOver handles it.
- Verify: NVDA Speech Viewer shows the message; no second voice.
- Seen in: ToneTrace.

### SPK-02
**Announcement raised from a JUCE element provider.** Major. Script.
- Hears: sometimes nothing, typically right after a screen closes or while controls
  are disabled.
- Cause: the UIA notification is raised from the provider of a component
  (getNativeImplementation, an internal JUCE API). A hidden, disabled or
  setAccessible(false) source gives no provider or one NVDA ignores.
- Fix: the hidden notification window of ScreenReaderAnnouncer.cpp (OSARA and
  Surge XT technique). One call from anywhere, no choice of source element.
- Exception: a toggle state event (a11y::notifyToggleChanged, CTL-07) is not a message and
  must come from the check box itself, so it uses the provider, with a suppression comment.
- Seen in: LSampler-24 announcer.

### SPK-03
**Double or cut-off speech.** Major. Script (info) for some cases.
- Hears: the same phrase twice, or the start of a phrase cut by another.
- Cause: two channels for one event: focus change plus announcement,
  titleChanged plus announcement, valueChanged of a focused slider plus an
  announcement of the value.
- Fix: one channel per event. Focus moves speak by themselves; value changes of
  real sliders speak by themselves (JUCE raises valueChanged), but ONLY while that
  slider has focus. Announce only what no focus or value change says. After a focus
  move use Announcer::say (delayed), and never put a manual announcement over the
  native focus speech of a control (it hides the role, state and shortcut NVDA reads).
- Opposite case, also SPK-03 territory: a hotkey changes a value while focus is on a
  list, grid or entry field, not on the slider: nothing is spoken. Announce the new
  value text explicitly, once, only if it really changed (LB-303 TEST1.5:
  announceSelectedValueChanged).
- Seen in: LSampler-24 TEST39, TEST55, TEST125; LB-303 TEST1.5, TEST2.4.6.

### SPK-04
**Message stuck in title or description.** Major. Script.
- Hears: an old message ("Loop On", "Help file unavailable") every time the user
  returns to an element.
- Cause: the announcer writes the text into setDescription/setTitle/setHelpText
  of the source.
- Fix: never store messages in properties. Description = shortcut only ("Alt+O");
  title = current state. Live titles: override getTitle() in a handler.
- Seen in: LSampler-24 TEST103, TEST108, TEST146.

### SPK-05
**Results of actions are not announced.** Critical. Manual.
- Hears: nothing after load, save, delete, mode toggle or error.
- Fix: one short result phrase per action ("Bank loaded: Salamander",
  "Cannot load Kick.wav: file not found. Choose another file."). Errors say what
  happened and what to do.

### SPK-06
**Verbose or unclear phrases.** Minor. Manual.
- Hears: "Cutoff parameter button has value 1200.00 hertz", indexes instead of
  option names, "C#4".
- Fix: main word first; navigation "Name, value"; change "value" only; options
  by label; trim zeros ("10%"); sign for bipolar values ("+3 dB"); notes as
  "61 C sharp 4"; no role words (the screen reader adds them). Rules:
  announcements-and-focus.md section 3.

### SPK-07
**Noisy edges or unexplained impossible actions.** Minor. Manual.
- Hears: "end of list", wrap-around to the first item, or silence when an
  action is impossible.
- Fix: edges are silent and do not wrap (exception: page switchers). An
  impossible action says why once ("Only one loaded slot", "No sample loaded").

### SPK-08
**Garbage characters.** Major. Script.
- Hears and sees: mojibake instead of "—", "•", "×", or Cyrillic.
- Cause: non-ASCII literals without UTF-8; juce::String(const char*) expects ASCII.
- Fix: `juce::String::fromUTF8 ("...")` (with `/utf-8` on MSVC; avoid `u8"..."` in C++20
  where it has type `const char8_t*`), `juce::String (L"...")`, or plain ASCII ("-"
  instead of "—").
- Seen in: LSampler-24 TEST47.

### SPK-09
**Speech spam.** Major. Manual.
- Hears: every automation point, meter level or progress percent.
- Fix: host automation and meters are never announced; their values are readable on
  demand (live title, properties). Progress at most every 4 seconds and only while
  focus is in the plugin (Announcer::sayIfChanged plus a time check).

### SPK-10
**Announcement lost after a focus move.** Major. Manual.
- Hears: the focus phrase, but not the result message sent just before it.
- Cause: screen readers cancel speech when focus changes.
- Fix: send the message after the focus move: a11y::Announcer::say (default 150 ms
  delay, queued), the way Surge XT delays announcements by a few idle ticks.

### SPK-11
**JAWS or Dolphin silent.** Major. Manual (needs JAWS).
- Cause: per OSARA, these screen readers ignore UIA notification events.
- Fix: ScreenReaderAnnouncer detects jhook.dll / dolwinhk.dll and uses OSARA's MSAA
  name-change fallback (unverified inside JUCE windows: test with JAWS; if silent,
  report it honestly as a limitation).

### SPK-12
**Window name read twice on entry.** Minor. Manual.
- Hears: the plugin name twice when focus enters the plugin window.
- Cause: REAPER already names the FX window; a named editor root repeats it.
- Fix: return `createIgnoredAccessibilityHandler (*this)` from the editor's
  `createAccessibilityHandler()`: children stay accessible, the root is not announced
  (LJuno-116, LB-303). Check that initial focus lands on a real child control rather
  than resting on the ignored root itself (otherwise it conflicts with FOC-01 / FOC-07).

## FOC: focus

### FOC-01
**No focus inside the plugin when the window opens.** Critical. Script (BLD-01) plus manual.
- Hears: nothing, or REAPER's FX chain; keys run REAPER actions.
- Fix: EDITOR_WANTS_KEYBOARD_FOCUS TRUE; after the editor is showing, focus the first
  working element with callAsync + SafePointer, grabKeyboardFocus() and
  getAccessibilityHandler()->grabFocus(); one entry phrase at most.
- Verify: open the plugin from the FX chain and as a floating window; NVDA names the
  first element.
- Open question: when REAPER opens the editor by itself (FX just added), grabbing focus
  pulls the user out of the FX list. LB-303 (TEST2.4.5) does not grab in the
  constructor: the editor is a keyboardFocusContainer that wants focus, and only when
  REAPER gives it focus (focusGained) does it move focus to the remembered element
  about 110 ms later. LJuno-116 moves focus on visibilityChanged. Not decided by
  testing yet: ask the user which behaviour they prefer.

### FOC-02
**Focus left on a hidden, disabled or removed element.** Critical. Manual, grep.
- Hears: silence; the next keys go to the DAW.
- Find: `rg -n "setVisible\s*\(\s*false|setEnabled\s*\(\s*false|removeChildComponent" Source`
  and check what had focus.
- Fix: move focus to the new place BEFORE hiding or disabling. Remember where focus came
  from; check isShowing() && isEnabled() of the return target.
- Seen in: LSampler-24 several iterations; template ModalKeySurface closes this way.

### FOC-03
**Focus not returned after closing a screen, dialog or menu.** Critical. Manual.
- Hears: "pane", the DAW, or nothing after Escape or menu cancel (result 0).
- Fix: return to the element that opened it (a button) or to the main element (when
  opened by a hotkey); do it asynchronously (callAsync / callAfterDelay 50 ms) with a
  SafePointer; handle menu result 0.
- Stubborn case: after a ComboBox popup or a list hidden while handling Enter, NVDA
  says the grid has focus but arrows still go to the closed list. Fix (LB-303): call
  hidePopup(), restore focus, then once more about 65 ms later, but only if the user
  has not moved on meanwhile (same screen and item, no Tab away); use a generation
  counter so a newer restore cancels an older one; clearCurrentlyFocusedHandler,
  grabKeyboardFocus, grabFocus, then announce the restored item.
- Seen in: LSampler-24 TEST108; LB-303 commits dd818a4, d0722b9.

### FOC-04
**grabKeyboardFocus in a constructor.** Major. Script.
- Cause: the component is not on screen yet, the call is ignored.
- Fix: defer until isShowing() (callAsync, or visibilityChanged/parentHierarchyChanged).

### FOC-05
**UIA focus event missing in REAPER.** Major. Manual.
- Hears: NVDA keeps reading the old element although JUCE moved focus.
- Fix: after grabKeyboardFocus() call getAccessibilityHandler()->grabFocus(); when
  returning to an element JUCE may think is still focused, call
  AccessibilityHandler::clearCurrentlyFocusedHandler() first. A 1 ms deferred
  grabFocus() in focusGained helped LSampler-24 when entering from REAPER.
- A component that was just shown or changed its purpose (a field renamed from
  "Rename preset" to "New folder"): call invalidateAccessibilityHandler() before
  grabFocus(), so UIA gets the current role and title (LJuno-116).

### FOC-06
**Tab order wrong or broken.** Major. Manual, uia_inspect.ps1.
- Cases: order differs from the visual order; a modal screen lets Tab escape; a
  hand-written list of Tab stops misses newly added buttons (LSampler-24 TEST134).
- Fix: setExplicitFocusOrder or a focus container (FocusContainerType::
  keyboardFocusContainer) on modal screens; derive Tab cycles from one list of
  components; multi-cell widgets get one Tab stop (roving focus).
- Extra stops: buttons that only duplicate a hotkey (previous/next preset) do not need
  a Tab stop (setWantsKeyboardFocus(false), keep the hotkey); a button shown only on
  some pages breaks the Tab chain: keep it visible on all pages or handle its Tab
  neighbours explicitly (LR-608, LJuno-116 TEST85).

### FOC-07
**Focusable element hidden from screen readers.** Critical. Script.
- Cause: setAccessible(false) with setWantsKeyboardFocus(true).
- Fix: either accessible with a title, or not focusable (purely visual).

### FOC-08
**Preview keeps sounding after focus leaves the plugin.** Minor. Manual.
- Fix: in the editor timer watch hasKeyboardFocus(true) of the editor; stop all
  previews when it becomes false, and in the destructor.
- Seen in: LSampler-24 TEST70.

### FOC-09
**Accessibility tree not refreshed after rebuilding the UI.** Major. Manual.
- Hears: old elements, or NVDA cannot find new ones after a page or mode switch.
- Fix: after rebuilding children call
  getAccessibilityHandler()->notifyAccessibilityEvent(AccessibilityEvent::structureChanged)
  on the container, deferred by a tick (Surge XT does this after layout changes).

## KEY: keyboard

### KEY-01
**Ctrl test that never matches on Windows.** Critical. Script.
- Cause: on Windows isCommandDown() is true whenever Ctrl is held, so
  `isCtrlDown() && !isCommandDown()` is always false.
- Fix: drop `!isCommandDown()`, or a11y::modsAre / a11y::is from A11yKeys.h.
- Seen in: LSampler-24 TEST114 (Ctrl+Shift+A); the same pattern survived in other
  handlers, so search the whole project, not only the reported shortcut.

### KEY-02
**Keys leak to the DAW.** Critical. Script (modal classes) plus manual.
- Hears: REAPER actions start (R records, Space plays, Ctrl+Z undoes the project).
- Cause: keyPressed returns false for keys the plugin screen owns; modal screens do
  not consume key releases (keyStateChanged).
- Fix: route keys through one entry point; the editor consumes everything it does not
  pass to the DAW on purpose; modal screens return true from keyStateChanged while open
  (ModalKeySurface). Tell users about REAPER's "Send all keyboard input to plug-in".

### KEY-03
**Mouse-only control.** Critical. Script.
- Fix: keyboard focus, title and keys for the same action; for custom-painted
  widgets without touching them: a11y::ParameterOverlay / ActionOverlay.

### KEY-04
**Right-click menu without Shift+F10.** Critical. Script.
- Fix: a11y::isContextMenuKey (Shift+F10 and the Applications key) on the focused
  element opens the same menu via showMenuAsync(...withTargetComponent(element)); also
  add AccessibilityActionType::showMenu (VoiceOver VO+Shift+M). If REAPER also opens its
  own menu, consume the F10 release in keyStateChanged.

### KEY-05
**Incomplete modifier checks, wrong precedence.** Major. Script (info).
- Hears: Shift+Alt+Up changes the value instead of switching the sub-loop.
- Cause: a generic `isAltDown() && key == up` branch runs before the specific
  Shift+Alt branch and does not exclude Shift.
- Fix: match modifiers exactly (a11y::is(key, code, cmd, alt, shift)); test specific
  combinations first.
- Seen in: LSampler-24 TEST155 to TEST157.

### KEY-06
**First-letter search broken.** Major. Script.
- Cases: arrows, Page keys or F-keys start a search (codes overlap ASCII: Up is '&',
  F1 is 'p'); digits and punctuation never match because the host sends no text
  character; Shift+1 searches for "!".
- Fix: a11y::searchCharacter (typed character first, key-code fallback only for digits
  and punctuation, F-keys excluded). Search the name the user hears, without repeated
  prefixes.
- Seen in: LSampler-24 TEST40, TEST129, TEST134, TEST135.

### KEY-07
**Space taken from the DAW.** Major. Manual.
- Cases: the plugin eats Space on lists, sliders or the main surface so transport cannot
  start; a focused ComboBox opens its popup on Space/Enter.
- Fix: on the main screen pass Space to the DAW (`return false`) from lists, grids and
  sliders (unless an explicit preview mode is on). Text fields always keep Space. On
  buttons and check boxes either follow the Windows convention (Space activates/toggles)
  or keep Space for DAW transport everywhere outside text fields and activate controls
  with Enter (Surge XT's choice); keep one rule across the plugin. A ComboBox that must
  not open on Space gets a key handler that returns false for Space.
- Seen in: LSampler-24 TEST50, TEST51, TEST146; Surge XT.

### KEY-08
**System or screen-reader keys swallowed.** Critical. Manual.
- Never consume Alt+F4, Alt+Tab, Insert/CapsLock combinations, or bind actions to Ctrl
  alone (it stops speech).

### KEY-09
**Long lists without fast navigation.** Minor. Manual.
- Fix: Home/End, Ctrl+Home/End, Page Up/Down, letter search forward, Shift+letter
  backward (AccessibleListCell).

### KEY-10
**Shortcuts not discoverable.** Minor. Manual.
- Fix: shortcut in the button's description ("Alt+O"), in the help (F1), and in a
  spoken short help inside complex screens.

### KEY-11
**Key handled twice.** Major. Manual.
- Cause: addKeyListener(editor) on children plus their own keyPressed.
- Fix: one entry point (handleKeyPress(key, source)) called first by every control.

### KEY-12
**Different key models on different screens.** Major. Manual.
- Fix: one model for the whole plugin (keyboard-model.md): navigation separate from
  editing, Escape always goes one level up, same keys for the same actions.

### KEY-13
**Arrow on a button moves focus into REAPER.** Major. Manual.
- Hears: after Right or Down on a plugin button, REAPER's FX list or a track.
- Cause: a button does not use arrows; the unconsumed key reaches REAPER, which uses it
  for its own navigation.
- Fix: in the editor's fallback branch consume plain arrows (no Alt, no Ctrl) when the
  source is a juce::Button; specific and modal handlers stay above it (LR-608 commit
  81efb2b, LJuno-116 0658d82). ActionOverlay consumes arrows itself.

### KEY-14
**Selection of a single item ignored.** Major. Manual.
- Hears: Ctrl+C, Ctrl+X or Delete act on the cursor row instead of the one item the user
  explicitly selected (or do nothing).
- Cause: code treats the selection as active only when it has more than one item.
- Fix: any non-empty explicit selection wins, otherwise the focused row. Speech:
  Shift+Space says "Selected P2, 12 of 64" / "Deselected ..."; returning to a selected
  row says "Selected" again; Tab out says "1 selected". Do not put selection on
  Ctrl+Space (conflicts with Space). A key that clears the selection says "All steps
  deselected" and keeps focus (LJuno-116 TEST103 to TEST106, LB-303).

### KEY-15
**Home and End reversed or inconsistent on a value.** Minor. Manual.
- Hears: Home gives 100% and End gives 0%, or different controls disagree.
- Fix: follow the platform standard (Windows trackbars, WAI-ARIA) on every value control:
  Home sets the minimum (0%) and End sets the maximum (100%) on sliders, overlays, the
  Value field and Alt+Home/End in a grid. List navigation keeps first/last. To find it:
  `rg -n "homeKey|endKey" Source`.
- Verify: Home says the bottom of the range, End the top.

## CTL: controls and names

### CTL-01
**Focusable element without a name.** Critical. Script, uia_inspect.ps1.
- Hears: "button", "unknown", "pane".
- Cause: no setTitle (setName is not read by screen readers; buttons fall back to
  their text, image buttons have none).
- Fix: setTitle("action or name"); live titles via a handler's getTitle().

### CTL-02
**Slider value without text or units.** Major. Script (info), uia_inspect.ps1.
- Hears: "0.53" or a percentage instead of "-3 dB".
- Cause: no textFromValueFunction; or a screen reader that reads the UIA RangeValue
  number (current NVDA prefers the text Value, older versions and other readers may
  not).
- Fix: TextValueSlider.h or ParameterOverlay (text-only value); at least a
  textFromValueFunction with units.

### CTL-03
**Custom-painted control not exposed at all.** Critical. Script (KEY-03), uia_inspect.ps1.
- Fix (retrofit without touching the GUI): ParameterOverlay / ActionOverlay over each
  widget, or an AccessibleParameterList page with all parameters.

### CTL-04
**Elements that sound the same.** Minor. uia_inspect.ps1.
- Fix: unique names; raise display precision until names differ ("1.02 kHz",
  "1.05 kHz"; ToneTrace).

### CTL-05
**Read-only text that cannot be read by line.** Major. Script.
- Fix: setReadOnly(true) + setCaretVisible(true); arrows, Home/End, Page keys stay in
  the field; Tab moves focus (setTabKeyUsedAsCharacter(false)); Ctrl+A and Ctrl+C work
  (LSampler-24 TEST159).
- Only for text meant to be read. A navigation element with a caret makes NVDA read
  characters on every arrow at an edge (LReaParams TEST11): no caret there.

### CTL-06
**Graphics exposed, or information only graphical.** Major. Manual, uia_inspect.ps1.
- Fix: VisualOnly components (setAccessible(false), no focus, no mouse); everything
  they show is available as text (properties, status line).

### CTL-07
**Toggle state never reported.** Major. Script.
- Hears: always "not checked", or nothing after Space.
- Fix: in a custom handler override getCurrentState() with withCheckable() and
  withChecked() (Surge XT hit this). After toggling raise valueChanged and call
  a11y::notifyToggleChanged.
- JUCE versions: on Windows valueChanged raises the toggle state event only from JUCE
  9.0.2. All of 8.x (8.0.17-security too), 9.0.0 and 9.0.1 raise it only inside
  UIAToggleProvider::Toggle(), that is for a toggle made through UI Automation; a toggle
  from the keyboard or mouse stays silent. notifyToggleChanged closes this gap and compiles
  to nothing on 9.0.2 and later.

### CTL-08
**ComboBox without Home/End.** Minor. Manual.
- Fix: handle Home/End (first/last option) in a ComboBox subclass or key listener.

### CTL-09
**Check box read as "read only", silent on Space.** Major. Script.
- Hears: "check box, checked, read only" on every check box; with JUCE below 9.0.2 also
  nothing after Space, or the new state only after moving away and back.
- Cause: JUCE gives every toggleable button detail::ButtonAccessibilityHandler with a
  text value "On"/"Off" and isReadOnly() = true (still so in 9.0.7). That adds a read-only
  UIA ValuePattern next to the TogglePattern, and NVDA shows READONLY. The silence is
  CTL-07.
- Fix: templates/AccessibleToggleButton.h: `a11y::AccessibleToggleButton` for ToggleButton,
  `a11y::AccessibleTextToggle` for a TextButton with setClickingTogglesState(true). Their
  handler has no value interface, keeps the radio button role, and the screen reader
  speaks the state itself, in its own language. Check the whole project: every toggleable
  button has this handler.
- Do not combine it with a11y::announce for the same click (SPK-03). If the plugin already
  announces the state itself, keep one of the two. Removing the value interface also
  removes the value change event, so check that speech is still there afterwards.
- Verify: NVDA+F1 on the check box shows no READONLY and no ValuePattern (TogglePattern and
  InvokePattern stay); Space says "checked" or "not checked" once; a button of a radio
  group is still read as a radio button.
- Seen in: OpenTune (JUCE 8.0.12) preferences and EQ popup; a second JUCE plugin kept
  READONLY even though it already spoke the state.

### CTL-10
**Viewport is an unnamed Tab stop.** Major. Script.
- Hears: "unknown" between controls when tabbing through a scrolling page or dialog.
- Cause: juce::Viewport calls setWantsKeyboardFocus(true) in its constructor. NVDA gets a
  focusable element with an empty name and role UNKNOWN, the size of the whole viewport.
  ListBox and TreeView turn this off for their own viewports: only a bare Viewport has it.
- Fix: viewport.setWantsKeyboardFocus(false), hide the scroll bars from accessibility
  (getVerticalScrollBar().setAccessible(false)), and scroll the focused child into view in
  focusOfChildComponentChanged of the parent.
- Exception: with nothing focusable inside, that fix leaves no way to scroll from the
  keyboard. Put text into a read-only TextEditor (CTL-05), or keep the focus and give the
  viewport a title.
- Verify: Tab goes round the dialog with no "unknown"; every control scrolls into view.
- Seen in: OpenTune About dialog.

## DLG: dialogs and menus

### DLG-01
**Synchronous dialog or menu.** Critical. Script.
- Fix: AlertWindow::enterModalState with a callback, showMessageBoxAsync,
  PopupMenu::showMenuAsync, FileChooser::launchAsync.

### DLG-02
**AlertWindow: wrong first focus or prompt read twice.** Major. Script (info).
- Cause: addButton gives buttons focus order 1 (OK gets focus first); the prompt is
  exposed by the window description and by internal Labels; an extra
  grabKeyboardFocus after enterModalState adds a second focus announcement.
- Fix: templates/AccessibleDialog.h (askForText, confirm).
- Seen in: LSampler-24 TEST124, TEST125.

### DLG-03
**Unsafe confirmations.** Major. Manual.
- Fix: Y/N/Escape keys; first focus on "No"; text names what will be lost and ends
  with "Press Y or N."; decide before any background work starts.

### DLG-04
**Menus without a title.** Minor. Script (info).
- Fix: LookAndFeel::preparePopupMenuWindow sets window.setTitle("Preset menu"); menus
  open at the element (withTargetComponent); cancel returns focus; disabled items stay
  visible with a reason ("D:\Library (unavailable)"). Note: JUCE 9.0.6 improved `PopupMenu`
  accessibility; still verify the title and focus return with NVDA on your JUCE version.

### DLG-05
**Menu opened while the host owns focus.** Major. Manual.
- Hears: the menu is visible but keys and NVDA stay in REAPER's FX chain.
- Fix: open menus only when the editor hasKeyboardFocus(true); otherwise defer.

### DLG-06
**Save dialog overwrites silently.** Minor. Manual.
- Cause: the final path changes after the system dialog (prefix, extension).
- Fix: check the final path yourself and confirm.

## PAR: host parameters and automation

### PAR-01
**Parameter IDs unstable, duplicated or colliding.** Critical. Script (+ --param-ids).
- Fix: string IDs independent of UI, language and order; new parameters only at the
  end; never reuse or re-range an ID; check the 31-bit hash (VST3 and CLAP) for
  collisions; freeze a manifest.
- Multi-slot plugins: "at the end" means after ALL parameters of ALL slots registered
  so far, one frozen batch per release, never at the end of each slot; guard the batch
  boundary with a static_assert (LSampler-24 TEST160, TEST161: legacyParameterCount).
  When a guard script legitimately changes, update it in the same commit, or CI blocks
  the build (TEST160.1).
- Parameter groups (`AudioProcessorParameterGroup`, parameters-automation.md section 11):
  grouping existing parameters preserves their `ParameterID` and hash, but group IDs must
  also be explicit, unique and permanent (JUCE hashes them into VST3 `unitID`). Check with
  Steinberg's VST3 `validator`.

### PAR-02
**Host parameters unreadable.** Major. Manual (REAPER parameter list or OSARA).
- Fix: names understandable out of context ("Slot 2 - Filter Cutoff"), even when grouped
  into VST3/CLAP submenus (parameters-automation.md section 11); getText = editor text;
  getValueForText parses option names and numbers; correct getNumSteps/isBoolean; units in
  the label.

### PAR-03
**No gestures.** Major. Script.
- Fix: begin/end gesture per key press, one gesture per mouse drag
  (a11y::setByUser).

### PAR-04
**Echo and spoken automation.** Major. Manual.
- Cause: a host change updates the control, whose onValueChange sends the value back
  with a gesture (and may announce it).
- Fix: syncingFromHost guard (TextValueSlider::setFromHost); never announce host
  changes.

### PAR-05
**UI state exposed as automatable parameters.** Major. Manual.
- Fix: no parameters for selection, page, cursor, focus, file operations or
  destructive commands; per-slot parameters are tied to the slot, not "current".

### PAR-06
**Invented host state.** Major. Manual.
- Hears: "Auto" while no envelope is active, or "automation on" without effect.
- Fix: say only what the host confirmed (REAPER ACTIVE=1 or one unambiguous menu item).

### PAR-07
**Heavy work in state calls.** Critical. Script.
- Hears: REAPER and NVDA freeze for many seconds when closing or saving.
- Fix: cache hashes by path+size+date; keep get/setStateInformation fast.
- Seen in: LSampler-24 TEST104.

### PAR-08
**REAPER API misuse.** Major. Script (IID macros) plus manual.
- Cases: DEF_CLASS_IID without DECLARE_CLASS_IID (TEST117 compile error); acting on
  another plugin instance; toggling envelope visibility instead of ACTIVE (TEST116).
- Fix: parameters-automation.md section 8.

## RT: threads and lifetime

### RT-01
**Forbidden call on the audio thread.** Critical. Script.
- Fix: only atomics and pre-allocated memory in processBlock; commands to the audio
  thread through atomics; results back through a timer that polls atomics.

### RT-02
**Async callback with raw this.** Critical. Script.
- Fix: capture juce::Component::SafePointer and return if null.

### RT-03
**Component deleted or rebuilt inside keyPressed.** Critical. Script.
- Fix: defer with callAsync + SafePointer.
- Seen in: LSampler-24 slice editor Escape crash; TEST152 (Bank Macro view rebuilt
  during key dispatch).

### RT-04
**Owner hidden while its TextEditor has focus.** Critical. Manual.
- Hears: REAPER crashes on Escape from an entry field.
- Fix: apply text, move focus away, hide the text box, then callAsync the next step.

### RT-05
**ComboBox repopulated with notifications.** Major. Script (info).
- Fix: dontSendNotification while rebuilding; a re-entrancy guard; reset auxiliary
  indexes before leaving a mode and bounds-check them (TEST152).

### RT-06
**LookAndFeel not reset.** Major. Script.
- Fix: setLookAndFeel(nullptr) in destructors before the LookAndFeel dies.

### RT-07
**Heavy work on the message thread.** Major. Manual.
- Fix: decoding, hashing, copying in a background ThreadPool job with text progress;
  one job at a time.

### RT-08
**UI-only state saved in presets or projects.** Minor. Manual.
- Fix: cursor positions, preview modes and pages live in processor memory or user
  settings, not in the plugin state (unless the user asks).
- Seen in: LB-303 TEST2.4.5 moved editor memory to the processor; LR-608 still stores
  UI position in the parameter state.

### RT-09
**resized() before the children exist.** Critical. Script.
- Hears: REAPER crashes when the plugin window opens.
- Cause: setResizable()/setResizeLimits() (or setSize()) in the editor constructor
  trigger resized() at once, while child components are still null.
- Fix: create and add all children first, then setResizable, setResizeLimits, setSize;
  null checks in resized() (LB-303 TEST1.2).

## BLD: build

### BLD-01
**Editor does not ask for keyboard focus.** Major. Script.
- Fix: CMake `EDITOR_WANTS_KEYBOARD_FOCUS TRUE`; Projucer "Plugin Editor Requires
  Keyboard Focus" (pluginEditorRequiresKeys).

### BLD-02
**JUCE without accessibility.** Critical. Script.
- JUCE before 6.1 has no accessibility API. Upgrading changes behaviour: ask first.

### BLD-03
**UIA called without linking.** Critical. Script.
- Fix: run-time loading as in ScreenReaderAnnouncer.cpp (also keeps the plugin
  loadable on Windows older than 10 1709).

### BLD-04
**VST3 and CLAP behave differently.** Minor. Manual.
- Fix: one editor and one parameter list for both; test both formats in REAPER (they
  are separate FX with separate parameter lists).

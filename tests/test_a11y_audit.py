import codecs
from contextlib import redirect_stderr, redirect_stdout
import io
import json
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

from scripts import a11y_audit as audit


SCRIPT = Path(audit.__file__).resolve()


class AuditTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)

    def write(self, name, text):
        path = self.root / name
        path.write_text(text, encoding="utf-8")
        return path

    def cli(self, *args):
        return subprocess.run(
            [sys.executable, str(SCRIPT), "--format", "json", *map(str, args)],
            cwd=self.root, capture_output=True, encoding="utf-8", check=False,
        )

    def report(self, exit_code, *args):
        result = self.cli(*args)
        self.assertEqual(result.returncode, exit_code, result.stdout + result.stderr)
        self.assertEqual(result.stderr, "")
        return json.loads(result.stdout)

    def findings(self, rule, text, facts=None):
        path = self.write("Example.cpp", text)
        result = []
        audit.FileChecker(path, path.name, text, audit.blank_code(text, False),
                          facts or audit.ProjectFacts(), result).run()
        return [finding for finding in result if finding.rule == rule]

    def test_windows_announcement_with_unrelated_negation(self):
        conditions = (("JUCE_WINDOWS && !JUCE_DEBUG", [2, 4]), ("!!JUCE_WINDOWS", [2]),
                      ("!(JUCE_WINDOWS && JUCE_DEBUG)", [2, 4]))
        for condition, expected in conditions:
            with self.subTest(condition=condition):
                text = f"#if {condition}\npostAnnouncement();\n#else\npostAnnouncement();\n#endif"
                self.assertEqual([f.line for f in self.findings("SPK-01", text)], expected)

    def test_announcement_in_non_windows_branches(self):
        for condition in ("if !JUCE_WINDOWS", "if ! JUCE_WINDOWS", "if !defined(_WIN32)",
                          "if !defined(JUCE_WINDOWS)", "if !(JUCE_WINDOWS)", "ifndef JUCE_WINDOWS", "if JUCE_MAC"):
            with self.subTest(condition=condition):
                self.assertFalse(self.findings("SPK-01", f"#{condition}\npostAnnouncement();\n#endif"))

    def test_non_ascii_narrow_strings(self):
        for literal in ('"Привет"', 'R"tag(\nПривет " // comment-like)tag"'):
            with self.subTest(literal=literal):
                self.assertEqual(len(self.findings("SPK-08", f"auto text = {literal};")), 1)

    def test_safe_string_literals_and_cxx20_recommendation(self):
        for literal in ('L"Привет"', 'u"Привет"', 'U"Привет"', 'u8"Привет"',
                        'LR"tag(Привет " inside)tag"', 'u8R"(Привет)"', 'uR"(Привет)"', 'UR"(Привет)"',
                        '"ASCII"', 'juce::String::fromUTF8("Привет")'):
            with self.subTest(literal=literal):
                self.assertFalse(self.findings("SPK-08", f"auto text = {literal};"))
        fix = audit.RULES["SPK-08"].fix
        self.assertNotIn("fromUTF8(u8", fix.replace(" ", ""))
        self.assertIn('fromUTF8("...")', fix)
        self.assertIn("/utf-8", fix)
        self.assertIn('juce::String(L"...")', fix)

    def test_audio_callbacks_reject_speech_and_host_notification(self):
        callbacks = {
            "processSample(float sample)": 'announcer.say("hello");',
            "processStereo(float& l, float& r)": "parameter->setValueNotifyingHost(l);",
            "renderNextBlock()": "announcer->sayLatest(text);",
            "processBlock()": "announcer.sayIfChanged(text);",
            "processBlockBypassed()": "setValueNotifyingHost(0.0f);",
            "process(const juce::dsp::ProcessContextReplacing<float>& ctx)": "announcer.say(text);",
        }
        for signature, call in callbacks.items():
            with self.subTest(signature=signature):
                hits = self.findings("RT-01", f"void {signature} {{ {call} }}")
                self.assertEqual([f.level for f in hits], ["error"])

    def test_audio_thread_rule_ignores_non_audio_functions_and_comments(self):
        text = """void handleClick() { announcer.say(text); setValueNotifyingHost(1); }
void process() { sayLatest(text); }
float processSample(float v) { /* sayIfChanged(text); */ return v; }"""
        self.assertFalse(self.findings("RT-01", text))

    def test_async_captures_after_subscript_and_raw_this_variants(self):
        for capture in ("this", "this, safeChild", "self = this", "self{this}", "&", "=", "safeChild, this"):
            with self.subTest(capture=capture):
                text = f"juce::Timer::callAfterDelay(delays[0], [{capture}] {{ work(); }});"
                self.assertEqual(len(self.findings("RT-02", text)), 1)
        text = "callAsync([this]() noexcept(false) -> Widget* { return child; });"
        self.assertEqual(len(self.findings("RT-02", text)), 1)

    def test_safe_async_captures_and_unrelated_brackets(self):
        text = """callAsync([safe = juce::Component::SafePointer<Editor>(this)] { work(safe); });
callAsync([child = children[0]] { work(child); });
launchAsync(options[0], callbacks[0]);
runSynchronously([this] { work(); });"""
        self.assertFalse(self.findings("RT-02", text))

    def test_combobox_clear_through_pointer_or_object(self):
        for op in ("->", "."):
            with self.subTest(operator=op):
                text = f"void fill() {{ combo{op}clear(); combo{op}addItem(name, 1); combo{op}setSelectedId(1); }}"
                self.assertEqual(len(self.findings("RT-05", text)), 1)
                quiet = text.replace("setSelectedId(1)", "setSelectedId(1, juce::dontSendNotification)")
                self.assertFalse(self.findings("RT-05", quiet))

    def test_editor_resize_uses_companion_source_even_for_explicit_header(self):
        header = self.write("PluginEditor.h", """class PluginEditor : public juce::AudioProcessorEditor {
    PluginEditor() {
        setSize(320, 240);
        child = std::make_unique<Widget>();
    }
    void resized() override;
};""")
        self.write("PluginEditor.cpp", "void PluginEditor::resized() { child->setBounds(getLocalBounds()); }")
        for path in (header, self.root):
            with self.subTest(path=path):
                report = self.report(1, path, "--only", "RT-09", "--strict")
                self.assertEqual([(f["path"], f["line"]) for f in report["findings"]], [(header.name, 3)])

    def test_editor_resize_ignores_other_classes_or_already_created_children(self):
        self.write("PluginEditor.h", """class PluginEditor {
    PluginEditor() { child = new Widget; setSize(320, 240); late = new Widget; }
};""")
        self.write("PluginEditor.cpp", """void PluginEditor::resized() { child->setBounds(bounds); }
void OtherEditor::resized() { late->setBounds(bounds); }""")
        self.assertFalse(self.report(0, self.root, "--only", "RT-09", "--strict")["findings"])

    def test_focus_visibility_same_receiver(self):
        for receiver in ("display.", "display -> ", "widgets[i].", "panel.display.", ""):
            with self.subTest(receiver=receiver):
                text = f"void setup() {{\n{receiver}setAccessible(false);\n{receiver}setWantsKeyboardFocus(true);\n}}"
                self.assertEqual([f.line for f in self.findings("FOC-07", text)], [2])
        text = "void setup() { setAccessible(false); this->setWantsKeyboardFocus(true); }"
        self.assertEqual(len(self.findings("FOC-07", text)), 1)

    def test_focus_visibility_unrelated_receivers_or_scopes(self):
        for hidden, focus in (("display.", "button."), ("widgets[0].", "widgets[1]."),
                              ('widgets["a b"].', 'widgets["ab"].'),
                              ("panel.display.", "other.display."), ("", "button.")):
            with self.subTest(hidden=hidden, focus=focus):
                text = f"void setup() {{ {hidden}setAccessible(false);\n{focus}setWantsKeyboardFocus(true); }}"
                self.assertFalse(self.findings("FOC-07", text))
        text = "void A::setup() { setAccessible(false); }\nvoid B::setup() { setWantsKeyboardFocus(true); }"
        self.assertFalse(self.findings("FOC-07", text))

    def test_empty_and_duplicate_parameter_ids(self):
        path = self.write("Params.cpp", 'ParameterID{"", 1};\nParameterID("");\n'
                          'ParameterID{"gain", 1};\nParameterID("gain", 1);\n')
        findings = self.report(1, path, "--only", "PAR-01")["findings"]
        self.assertEqual([f["line"] for f in findings], [1, 2, 4])
        self.assertTrue(all(f["level"] == "error" for f in findings))
        self.assertIn("Empty", findings[0]["detail"])
        self.assertIn("Params.cpp:3", findings[-1]["detail"])

    def test_dynamic_ids_not_counted_as_literal_ids(self):
        path = self.write("Params.cpp", '''ParameterID{"slot_" + i, 1};
ParameterID("slot_" + j, 1);
new AudioParameterFloat("slot_" + suffix, name);
std::make_unique<AudioParameterFloat>("slot_" + suffix, name);
AudioProcessorParameterGroup("123" + suffix, name, separator);
ParameterID{"slot_", 1};''')
        report = self.report(0, path, "--only", "PAR-01")
        self.assertEqual(report["parameter_ids_found_in_source"], 1)
        self.assertFalse(report["findings"])

    def test_group_ids_reject_numeric_and_root_hash(self):
        root_hash_id = "ASD[IWW"
        self.assertEqual(audit.juce_hash(root_hash_id), 0)
        path = self.write("Params.cpp", f'''AudioProcessorParameterGroup numbers("123", name, sep);
std::make_unique<AudioProcessorParameterGroup>("{root_hash_id}", name, sep);
AudioProcessorParameterGroup fine("osc123", name, sep);''')
        findings = self.report(1, path, "--only", "PAR-01")["findings"]
        self.assertEqual([f["line"] for f in findings], [1, 2])
        self.assertIn("digits", findings[0]["detail"])
        self.assertIn("kRootUnitId", findings[1]["detail"])

    def test_manifest_bom_cross_file_conflicts_and_actual_lines(self):
        self.write("Params.cpp", "")
        first = self.write("first.txt", "# comment\n\nAa\n\nshared\n")
        second = self.root / "second.json"
        second.write_bytes(codecs.BOM_UTF8 + (
            '{\n  "parameters": [\n    {"name": "BB", "paramID":\n      "BB"},\n'
            '    {"parameterID":\n      "shared"},\n    "pan"\n  ]\n}\n'
        ).encode("utf-8"))
        report = self.report(1, self.root, "--param-ids", first, "--param-ids", second, "--only", "PAR-01")
        self.assertEqual(report["parameter_ids_from_files"], 5)
        findings = report["findings"]
        self.assertEqual([(f["path"], f["line"]) for f in findings], [(second.name, 4), (second.name, 6)])
        self.assertIn("same VST3/CLAP hash", findings[0]["detail"])
        self.assertIn("first.txt:3", findings[0]["detail"])
        self.assertIn("first.txt:5", findings[1]["detail"])

    def assert_cli_error(self, result, message):
        self.assertEqual(result.returncode, 2)
        self.assertEqual(result.stdout, "")
        self.assertIn(message, result.stderr)

    def test_invalid_json_manifest_is_not_read_as_plain_text(self):
        src = self.write("Params.cpp", "")
        manifest = self.write("broken.json", '{"id":')
        self.assert_cli_error(self.cli(src, "--param-ids", manifest), manifest.name)

    def test_overlapping_paths_and_repeated_manifest_are_deduplicated(self):
        src = self.write("Params.cpp", 'ParameterID{"gain", 1};')
        manifest = self.write("ids.txt", "gain\npan")
        report = self.report(0, ".", src, "./Params.cpp", "--only", "PAR-01",
                             "--param-ids", manifest, "--param-ids", "./ids.txt")
        self.assertEqual(report["files_checked"], 1)
        self.assertEqual(report["parameter_ids_found_in_source"], 1)
        self.assertEqual(report["parameter_ids_from_files"], 2)
        self.assertFalse(report["findings"])

    def test_unreadable_source_and_manifest_are_reported_on_stderr(self):
        src = self.write("Params.cpp", "")
        manifest = self.write("ids.json", '[]')
        original = Path.read_text
        for path, args in ((src, [str(src)]), (manifest, [str(src), "--param-ids", str(manifest)])):
            with self.subTest(path=path):
                def read_text(file, *args, **kwargs):
                    if file == path:
                        raise PermissionError("permission denied for test")
                    return original(file, *args, **kwargs)

                stdout, stderr = io.StringIO(), io.StringIO()
                with patch.object(Path, "read_text", read_text), redirect_stdout(stdout), redirect_stderr(stderr):
                    result = audit.main(["--format", "json", *args])
                self.assertEqual(result, 2)
                self.assertEqual(stdout.getvalue(), "")
                self.assertIn(path.name, stderr.getvalue())
                self.assertIn("permission denied for test", stderr.getvalue())

    def test_cli_errors_do_not_write_to_stdout(self):
        self.assert_cli_error(self.cli(), "No paths given")
        self.assert_cli_error(self.cli("missing.cpp"), "missing.cpp")
        src = self.write("Params.cpp", "")
        self.assert_cli_error(self.cli(src, "--only", "INVALID"), "Unknown rule ID")
        self.assert_cli_error(self.cli(src, "--param-ids", "missing.txt"), "missing.txt")

    def test_juce_patch_detection_and_toggle_threshold(self):
        text = """class ToggleHandler : public juce::AccessibilityHandler {
    ToggleHandler() : AccessibilityHandler(button, juce::AccessibilityRole::toggleButton) {}
    auto getCurrentState() { return state.withCheckable().withChecked(); }
};"""
        for patch_version in (0, 1, 2, 7):
            with self.subTest(patch=patch_version):
                cmake = f"FetchContent_Declare(JUCE GIT_REPOSITORY repo GIT_TAG v9.0.{patch_version})"
                path = self.write("CMakeLists.txt", cmake)
                facts = audit.ProjectFacts()
                audit.detect_juce_version(path, path.name, cmake, facts)
                self.assertEqual(facts.juce_version, (9, 0, patch_version))
                self.assertEqual(len(self.findings("CTL-07", text, facts)), int(patch_version < 2))
                notified = text.replace("return state", "notifyToggleChanged(); return state")
                self.assertFalse(self.findings("CTL-07", notified, facts))

    def test_juce_tag_from_cmake_variable(self):
        cmake = 'set(JUCE_TAG "9.0.7")\nFetchContent_Declare(JUCE GIT_REPOSITORY repo GIT_TAG ${JUCE_TAG})'
        path = self.write("CMakeLists.txt", cmake)
        facts = audit.ProjectFacts()
        audit.detect_juce_version(path, path.name, cmake, facts)
        self.assertEqual(facts.juce_version, (9, 0, 7))

    def test_juce_header_version_and_bld_threshold(self):
        header = self.root / "juce" / "juce_StandardHeader.h"
        header.parent.mkdir()
        header.write_text("#define JUCE_MAJOR_VERSION 6\n#define JUCE_MINOR_VERSION 1\n#define JUCE_BUILD_VERSION 3\n",
                          encoding="utf-8")
        self.write("Example.cpp", "")
        report = self.report(0, self.root, "--only", "BLD-02")
        self.assertTrue(report["juce_version"].startswith("6.1.3 "))
        self.assertFalse(report["findings"])

    def test_widget_getters_are_not_instances(self):
        for rule, widget in (("CTL-02", "Slider"), ("CTL-09", "ToggleButton"), ("CTL-10", "Viewport")):
            with self.subTest(widget=widget):
                text = f"""juce::{widget}* getWidget();
juce::{widget}& Owner::getWidget(int index) {{ return widget; }}
const juce::{widget} & getConstWidget();
const std::unique_ptr<juce::{widget}>& getWrappedWidget() const;"""
                self.assertFalse(self.findings(rule, text))
                self.assertEqual(len(self.findings(rule, f"juce::{widget} widget;")), 1)
                self.assertEqual(len(self.findings(rule, f"std::unique_ptr<juce::{widget}> widget;")), 1)

    def test_key_state_checked_per_modal_class(self):
        text = """class FirstDialog : public juce::Component {
    bool keyPressed(const KeyPress&) override { return true; }
    bool keyStateChanged(bool) override;
};
class SecondDialog : public juce::Component {
    bool keyPressed(const KeyPress&) override { return true; }
    struct Nested { bool keyStateChanged(bool) { return true; } };
};
bool FirstDialog::keyStateChanged(bool) { return true; }"""
        self.assertEqual([f.line for f in self.findings("KEY-02", text)], [5])
        complete = text.replace("struct Nested", "bool keyStateChanged(bool) override;\n    struct Nested")
        self.assertFalse(self.findings("KEY-02", complete))

    def test_find_constructor_with_template_initializers(self):
        for initializers in ("Base<int, float>()", "ns::Base<Wrapper<int, float>, double>{}, value(1, 2)", "value(1)"):
            with self.subTest(initializers=initializers):
                code = f"Foo::Foo() : {initializers} {{ work(); }}"
                functions = audit.find_functions(code)
                self.assertEqual([f.qualified for f in functions], ["Foo::Foo"])
                function = functions[0]
                self.assertEqual(code[function.body_start:function.body_end + 1], "{ work(); }")
        self.assertEqual(audit.find_functions("Foo::Foo();"), [])


if __name__ == "__main__":
    unittest.main()

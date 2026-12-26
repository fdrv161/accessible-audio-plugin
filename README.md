# accessible-audio-plugin

An agent skill (compatible with Claude Code, Antigravity, Codex, Cursor, and other AI coding agents that support `SKILL.md`) that helps build, fix and audit JUCE audio plugins (VST3, CLAP, AU) so blind musicians can use them with NVDA, JAWS, Narrator, VoiceOver and REAPER with OSARA.

It grew out of real work with a blind REAPER user: focus that jumps away, silent controls, keys that trigger the DAW, a Windows voice speaking instead of NVDA, and so on.

## What is inside

- `SKILL.md`: the main instructions and ground rules.
- `references/`: what usually goes wrong and how to fix it. Start with `pitfalls.md` (symptom to cause) and `audit-checklist.md` (all defects with fixes).
- `assets/templates/`: drop-in JUCE helpers: screen reader announcements that NVDA actually hears, an accessible parameter list, overlays for custom-drawn knobs, modal screens, dialogs.
- `scripts/a11y_audit.py`: static check of plugin sources for common accessibility mistakes.
- `scripts/uia_inspect.ps1`: shows what a screen reader sees in a running plugin window (Windows, nothing to install).

## How to use

With an AI coding agent: copy this folder into your agent's skills directory (for example, `~/.claude/skills/accessible-audio-plugin/` for Claude Code, or the skills folder of Antigravity / Codex / Cursor) and ask, for example, "NVDA is silent in my plugin, check the code".

Without an AI agent: read `references/pitfalls.md`, then run the audit on your sources:

```
python scripts/a11y_audit.py Source CMakeLists.txt
```

## Status

The templates follow the JUCE 8/9 API and are compile- and link-checked on Windows (MSVC, JUCE 9.0.7) in GitHub Actions CI; expect small fixes for older JUCE versions. Built and tested on Windows (NVDA + REAPER/OSARA); macOS / VoiceOver support follows JUCE's NSAccessibility bridge but has not been compiled or tested on a Mac (see `SKILL.md` for macOS notes). Always check the result with a real screen reader.

## License

MIT, see `LICENSE`. Use the templates in free or commercial plugins.

---

Навык для ИИ-агентов (Claude Code, Antigravity, Codex, Cursor и других инструментов с поддержкой `SKILL.md`), который помогает делать плагины на JUCE доступными для незрячих: NVDA, JAWS, Экранный диктор, REAPER с OSARA. Лицензия MIT, шаблоны можно брать в любые проекты.

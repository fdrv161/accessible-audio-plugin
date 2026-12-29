#pragma once
#include <juce_audio_processors/juce_audio_processors.h>
#include <cmath>
#include <cstdlib>

// Host-parameter helpers shared by AccessibleParameterList and AccessibleOverlay.
// Rules behind them: references/parameters-automation.md.
namespace a11y
{
enum class StepSize { fine, normal, coarse };

// Value as the user should hear it: the parameter's own text plus its unit label
// ("-3.0 dB", "Round Robin"). The same text the host and OSARA show.
inline juce::String valueText (const juce::RangedAudioParameter& p)
{
    auto text = p.getCurrentValueAsText().trim();
    const auto unit = p.getLabel().trim();
    if (unit.isNotEmpty() && ! text.endsWithIgnoreCase (unit))
        text << " " << unit;
    return text;
}

// Next normalised value for one key press.
// "Few steps" (discrete, or a short list of values such as 0..100 % or semitones):
// step through real values (or equal normalised steps when interval == 0). Otherwise
// step in the normalised scale, which follows the parameter's skew: a 0.01 Hz interval
// on a 20..20000 Hz cutoff would be inaudible.
inline float steppedValue (const juce::RangedAudioParameter& p, int direction, StepSize size)
{
    const auto& range = p.getNormalisableRange();
    const float now = p.getValue();
    const int numSteps = p.getNumSteps();
    const bool fewSteps = p.isDiscrete() || (numSteps > 1 && numSteps <= 201);

    if (fewSteps)
    {
        const int count = size == StepSize::coarse ? juce::jmax (1, (numSteps - 1) / 10) : 1;
        if (range.interval > 0.0f)
        {
            const float real = range.convertFrom0to1 (now) + (float) (direction * count) * range.interval;
            return range.convertTo0to1 (range.snapToLegalValue (juce::jlimit (range.start, range.end, real)));
        }
        if (numSteps > 1)
        {
            const float next01 = juce::jlimit (0.0f, 1.0f, now + (float) (direction * count) / (float) (numSteps - 1));
            return range.convertTo0to1 (range.snapToLegalValue (range.convertFrom0to1 (next01)));
        }
    }

    const float delta = size == StepSize::fine ? 0.001f : (size == StepSize::coarse ? 0.1f : 0.01f);
    const float next = juce::jlimit (0.0f, 1.0f, now + (float) direction * delta);
    if (range.interval > 0.0f) // keep values legal and readable ("1200 Hz", not "1200.0371 Hz")
    {
        const float snapped = range.convertTo0to1 (range.snapToLegalValue (range.convertFrom0to1 (next)));
        if (snapped != now)
            return snapped;
        // Fine step was smaller than one interval: step by one legal interval instead of
        // returning an unsnapped value.
        const float byInterval = range.convertFrom0to1 (now) + (float) direction * range.interval;
        return range.convertTo0to1 (range.snapToLegalValue (juce::jlimit (range.start, range.end, byInterval)));
    }
    return next;
}

// A change made by the user: one host gesture per key press, so the DAW records
// automation and knows the "last touched" parameter (defect PAR-03).
// Does not start a host gesture if the target equals the current value (edges stay silent).
// Returns true if the spoken value text changed.
inline bool setByUser (juce::RangedAudioParameter& p, float normalised)
{
    const auto& range = p.getNormalisableRange();
    const float clamped = juce::jlimit (0.0f, 1.0f, normalised);
    const float legal = range.convertTo0to1 (range.snapToLegalValue (range.convertFrom0to1 (clamped)));
    if (std::abs (legal - p.getValue()) <= 1.0e-7f)
        return false;

    const auto before = valueText (p);
    p.beginChangeGesture();
    p.setValueNotifyingHost (legal);
    p.endChangeGesture();
    return valueText (p) != before;
}

// getValueForText() silently returns 0 (or the first option) for rubbish text.
// Accept only an exact option name (for choice/bool/labelled params) or a strict finite
// number within range, optionally followed by the parameter's unit ("50%", "-3dB", "-3,5 dB").
inline bool parseTypedValue (const juce::RangedAudioParameter& p, const juce::String& text, float& normalised)
{
    const auto t = text.trim();
    if (t.isEmpty())
        return false;

    // 1. Exact option-name match (AudioParameterChoice, AudioParameterBool, custom labels).
    const auto allStrings = p.getAllValueStrings();
    if (! allStrings.isEmpty())
    {
        for (int i = 0; i < allStrings.size(); ++i)
        {
            if (allStrings[i].trim().equalsIgnoreCase (t))
            {
                normalised = allStrings.size() > 1 ? (float) i / (float) (allStrings.size() - 1) : 0.0f;
                return true;
            }
        }
    }

    if (p.isBoolean())
    {
        if (t.equalsIgnoreCase ("on") || t.equalsIgnoreCase ("yes") || t.equalsIgnoreCase ("true") || t == "1")
        {
            normalised = 1.0f;
            return true;
        }
        if (t.equalsIgnoreCase ("off") || t.equalsIgnoreCase ("no") || t.equalsIgnoreCase ("false") || t == "0")
        {
            normalised = 0.0f;
            return true;
        }
        return false;
    }

    // Choice parameters only accept option names, never arbitrary numbers that would reset to 0.
    if (! allStrings.isEmpty())
        return false;

    // Allow custom text tokens that the parameter maps cleanly back to themselves (e.g. "-inf").
    const float textCandidate = p.getValueForText (t);
    if (p.getText (textCandidate, 128).trim().equalsIgnoreCase (t))
    {
        normalised = juce::jlimit (0.0f, 1.0f, textCandidate);
        return true;
    }

    // 2. Strict numeric parse: allow a single decimal comma (locale input) when no dot is present.
    auto numericInput = t;
    if (numericInput.containsChar (',') && ! numericInput.containsChar ('.')
        && numericInput.indexOfChar (',') == numericInput.lastIndexOfChar (','))
        numericInput = numericInput.replaceCharacter (',', '.');

    const auto utf8 = numericInput.toRawUTF8();
    // Reject hex ("0x10") and non-numeric prefixes ("inf", "nan").
    const char* pStart = utf8;
    if (*pStart == '+' || *pStart == '-')
        ++pStart;
    if (! ((*pStart >= '0' && *pStart <= '9') || (*pStart == '.' && pStart[1] >= '0' && pStart[1] <= '9')))
        return false;
    if (*pStart == '0' && (pStart[1] == 'x' || pStart[1] == 'X'))
        return false;

    char* endPtr = nullptr;
    const double parsed = std::strtod (utf8, &endPtr);
    if (endPtr == utf8 || ! std::isfinite (parsed))
        return false;

    const auto suffix = juce::String::fromUTF8 (endPtr).trim();
    if (suffix.isNotEmpty())
    {
        const auto labelUnit = p.getLabel().trim();
        // Also extract any trailing unit baked into getCurrentValueAsText() (e.g. "-3.0 dB").
        const auto sample = p.getCurrentValueAsText().trim();
        const auto sampleUtf8 = sample.toRawUTF8();
        char* sampleEnd = nullptr;
        std::strtod (sampleUtf8, &sampleEnd);
        const auto embeddedUnit = sampleEnd != sampleUtf8 ? juce::String::fromUTF8 (sampleEnd).trim() : juce::String();

        const bool matchesUnit = (labelUnit.isNotEmpty() && suffix.equalsIgnoreCase (labelUnit))
                              || (embeddedUnit.isNotEmpty() && suffix.equalsIgnoreCase (embeddedUnit));
        if (! matchesUnit)
            return false;
    }

    const auto& range = p.getNormalisableRange();
    const double eps = 1.0e-5;
    if (parsed < (double) range.start - eps || parsed > (double) range.end + eps)
        return false;

    const float clamped = juce::jlimit (range.start, range.end, (float) parsed);
    normalised = juce::jlimit (0.0f, 1.0f, range.convertTo0to1 (range.snapToLegalValue (clamped)));
    return true;
}
} // namespace a11y

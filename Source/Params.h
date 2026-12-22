// Parameter list shared by the instrument and the effect.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "SirenEngine.h"

namespace dubsiren
{

inline juce::NormalisableRange<float> logRange (float lo, float hi)
{
    return { lo, hi,
             [] (float s, float e, float n) { return s * std::pow (e / s, n); },
             [] (float s, float e, float v) { return std::log (v / s) / std::log (e / s); },
             nullptr };
}

inline const juce::StringArray syncChoices { "Free", "1/16", "1/8T", "1/8", "1/8D", "1/4T", "1/4", "1/4D", "1/2", "1/2D", "1 bar" };
inline constexpr double syncBeats[] { 0, 0.25, 1.0 / 3, 0.5, 0.75, 2.0 / 3, 1, 1.5, 2, 3, 4 };

inline juce::AudioProcessorValueTreeState::ParameterLayout createLayout (bool fx)
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout l;
    int v = 1;

    auto num = [&] (const char* id, const char* name, NormalisableRange<float> r, float def, const char* unit,
                    std::function<String (float)> text)
    {
        l.add (std::make_unique<AudioParameterFloat> (ParameterID { id, v }, name, r, def,
                                                      AudioParameterFloatAttributes().withLabel (unit)
                                                          .withStringFromValueFunction ([text] (float x, int) { return text (x); })));
    };

    auto hz = [] (float x) { return x < 1000 ? String (roundToInt (x)) + " Hz" : String (x / 1000, 1) + " kHz"; };
    auto pc = [] (float x) { return String (roundToInt (x * 100)) + "%"; };
    auto sec = [] (float x) { return x < 1 ? String (roundToInt (x * 1000)) + " ms" : String (x, 1) + " s"; };

    num ("pitch", "Pitch", logRange (60, 2000), 520, "Hz", hz);
    num ("rate", "LFO speed", logRange (0.1f, 25), 3.2f, "Hz", [] (float x) { return String (x, 1) + " Hz"; });
    num ("depth", "LFO depth", { 0, 2400 }, 700, "st", [] (float x) { return String (x / 100, 1) + " st"; });
    num ("drop", "Drop", { 0, 4 }, 1, "oct", [] (float x) { return String (x, 1) + " oct"; });
    num ("time", "Echo time", logRange (0.04f, 1.5f), 0.375f, "s", sec);
    num ("fb", "Repeats", { 0, 1.15f }, 0.68f, "%", pc);
    num ("tone", "Echo tone", logRange (300, 8000), 2200, "Hz", hz);
    num ("echo", "Echo level", { 0, 1 }, 0.6f, "%", pc);
    num ("cut", "Cutoff", logRange (150, 12000), 4500, "Hz", hz);
    num ("res", "Resonance", { 0, 20 }, 3, "dB", [] (float x) { return String (roundToInt (x)) + " dB"; });
    num ("tail", "Release", logRange (0.03f, 4), 0.25f, "s", sec);
    num ("verb", "Reverb", { 0, 1 }, 0.2f, "%", pc);
    num ("vol", fx ? "Effect level" : "Volume", { 0, 1 }, 0.7f, "%", pc);
    if (fx)
        num ("send", "Input to echo", { 0, 1 }, 0.5f, "%", pc);

    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "wave", v }, "Siren wave", StringArray { "Square", "Saw", "Triangle", "Sine" }, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "lfo", v }, "LFO shape", StringArray { "Triangle", "Sine", "Square", "Rising saw", "Falling saw" }, 0));
    l.add (std::make_unique<AudioParameterChoice> (ParameterID { "sync", v }, "Echo sync", syncChoices, 0));
    l.add (std::make_unique<AudioParameterBool> (ParameterID { "trigger", v }, "Siren on", false));
    if (! fx)
        l.add (std::make_unique<AudioParameterBool> (ParameterID { "keyfollow", v }, "MIDI sets pitch", false));
    return l;
}

} // namespace dubsiren

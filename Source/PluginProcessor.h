#pragma once

#include "Params.h"
#include "SirenEngine.h"

// DUBSIREN_FX is 1 for "Dub Siren FX" (audio in, echo on the track) and 0 for the instrument.
#ifndef DUBSIREN_FX
 #define DUBSIREN_FX 0
#endif

class DubSirenProcessor : public juce::AudioProcessor
{
public:
    static constexpr bool isFx = DUBSIREN_FX != 0;

    DubSirenProcessor();

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout&) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return ! isFx; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 10.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock&) override;
    void setStateInformation (const void*, int) override;

    void killEcho() { engine.kill(); }
    bool isSounding() const { return sounding.load(); }
    void readScope (float* dest, int n) const { engine.readScope (dest, n); }

    juce::AudioProcessorValueTreeState state;

    // Set and read by the editor on the message thread: the chosen preset and the "Mine" slot (JSON).
    juce::String uiPreset { "Classic" }, uiMine;

private:
    dubsiren::Settings readSettings();
    void handleMidi (const juce::MidiMessage&, bool trig);

    dubsiren::SirenEngine engine;
    juce::AudioBuffer<float> monoScratch;
    std::vector<int> notes;
    bool lastTrigger = false;
    std::atomic<bool> sounding { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DubSirenProcessor)
};

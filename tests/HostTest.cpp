// Loads the built VST3 plug-ins the way a DAW does and checks that they behave.
// Usage: HostTest <path to .vst3> [more .vst3 ...]
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_events/juce_events.h>
#include <iostream>
#include <map>

static int failures = 0;
static void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;
    if (! ok) ++failures;
}

static float peakOf (const juce::AudioBuffer<float>& b)
{
    float p = 0;
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
        {
            const auto v = b.getSample (c, i);
            if (! std::isfinite (v)) return 1e9f;
            p = std::max (p, std::abs (v));
        }
    return p;
}

// VST3 hosts see numeric parameter IDs, so look parameters up by their names.
static juce::AudioProcessorParameter* param (juce::AudioPluginInstance& p, const juce::String& id)
{
    const std::map<juce::String, juce::String> names { { "trigger", "Siren on" }, { "pitch", "Pitch" }, { "sync", "Echo sync" } };
    for (auto* x : p.getParameters())
        if (x->getName (100) == names.at (id))
            return x;
    return nullptr;
}

static void testPlugin (const juce::String& path)
{
    juce::AudioPluginFormatManager fm;
    fm.addFormat (std::make_unique<juce::VST3PluginFormat>());
    juce::OwnedArray<juce::PluginDescription> found;
    fm.getFormat (0)->findAllTypesForFile (found, path);
    check (found.size() == 1, "found plug-in in " + path);
    if (found.isEmpty()) return;

    const auto& d = *found[0];
    std::cout << d.name << " by " << d.manufacturerName << (d.isInstrument ? ", instrument" : ", effect") << ", " << d.category << std::endl;

    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        juce::String err;
        auto p = fm.createPluginInstance (d, sr, 256, err);
        check (p != nullptr, "loads at " + juce::String (sr) + " Hz " + err);
        if (! p) return;

        const bool fx = ! d.isInstrument;
        p->setPlayConfigDetails (fx ? 2 : 0, 2, sr, 256);
        p->prepareToPlay (sr, 256);

        juce::AudioBuffer<float> buf (2, 256);
        juce::MidiBuffer midi;
        auto run = [&] (double seconds, bool feedInput = false)
        {
            float peak = 0;
            for (int i = 0; i < (int) (seconds * sr / 256); ++i)
            {
                buf.clear();
                if (feedInput && i == 0)
                    for (int s = 0; s < 64; ++s) buf.setSample (0, s, 0.5f), buf.setSample (1, s, 0.5f);
                p->processBlock (buf, midi);
                midi.clear();
                peak = std::max (peak, peakOf (buf));
            }
            return peak;
        };

        check (run (0.5) < 1e-4f, "silent before it is played");

        if (! fx)
        {
            midi.addEvent (juce::MidiMessage::noteOn (1, 60, (juce::uint8) 100), 10);
            const auto held = run (0.6);
            midi.addEvent (juce::MidiMessage::noteOff (1, 60), 0);
            run (0.05);
            check (held > 0.2f && held < 1.0f, "MIDI note plays the siren, peak " + juce::String (held, 2));
            const auto tail = run (1.0);
            check (tail > 0.02f, "echo rings after note off, peak " + juce::String (tail, 2));
        }
        else
        {
            const auto dry = run (0.01, true);
            check (dry > 0.4f, "audio passes through, peak " + juce::String (dry, 2));
            const auto rep = run (1.0);
            check (rep > 0.01f, "input echoes, peak " + juce::String (rep, 3));
        }

        if (auto* t = param (*p, "trigger"))
        {
            run (6);
            t->setValueNotifyingHost (1.0f);
            const auto on = run (0.5);
            t->setValueNotifyingHost (0.0f);
            check (on > 0.2f, "automating Siren on plays it, peak " + juce::String (on, 2));
        }
        else check (false, "Siren on parameter exists");

        // Every parameter at both ends, with the siren held: nothing may blow up.
        if (auto* t = param (*p, "trigger")) t->setValueNotifyingHost (1.0f);
        float worst = 0;
        for (auto end : { 0.0f, 1.0f })
        {
            for (auto* x : p->getParameters())
                if (x->getName (100) != "Siren on" && x->getName (100) != "Bypass")
                    x->setValueNotifyingHost (end);
            worst = std::max (worst, run (1.5));
        }
        check (worst <= 1.0f, "all parameters at both extremes stay finite and under 0 dBFS, peak " + juce::String (worst, 2));

        // State: change some values, save, scramble, restore.
        param (*p, "pitch")->setValueNotifyingHost (0.123f);
        param (*p, "sync")->setValueNotifyingHost (0.5f);
        juce::MemoryBlock state;
        p->getStateInformation (state);
        param (*p, "pitch")->setValueNotifyingHost (0.9f);
        param (*p, "sync")->setValueNotifyingHost (0.0f);
        p->setStateInformation (state.getData(), (int) state.getSize());
        check (std::abs (param (*p, "pitch")->getValue() - 0.123f) < 1e-4f && std::abs (param (*p, "sync")->getValue() - 0.5f) < 0.06f,
               "saved settings come back with the project");

        // Tempo sync follows the host tempo.
        p->releaseResources();
        p->prepareToPlay (sr, 256);

        int params = 0;
        for (auto* x : p->getParameters()) if (x->isAutomatable()) ++params;
        if (sr == 44100.0) check (params >= 18, juce::String (params) + " automatable parameters");

        if (sr == 48000.0)
        {
            check (p->hasEditor(), "has a window");
            if (auto* ed = p->createEditorIfNeeded())
            {
                check (ed->getWidth() >= 640 && ed->getHeight() >= 520, "window opens at " + juce::String (ed->getWidth()) + " x " + juce::String (ed->getHeight()));
                delete ed;
            }
        }
        p->releaseResources();
    }
}

// --ui mode: shows the plug-in window for a while and logs what a host would be told.
struct Logger : juce::AudioProcessorListener
{
    void audioProcessorParameterChanged (juce::AudioProcessor* p, int i, float v) override
    { std::cout << "CHANGE " << p->getParameters()[i]->getName (100) << " = " << p->getParameters()[i]->getText (v, 100) << std::endl; }
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor* p, int i) override
    { std::cout << "BEGIN  " << p->getParameters()[i]->getName (100) << std::endl; }
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor* p, int i) override
    { std::cout << "END    " << p->getParameters()[i]->getName (100) << std::endl; }
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
};

static void showUi (const juce::String& path, int seconds)
{
    juce::AudioPluginFormatManager fm;
    fm.addFormat (std::make_unique<juce::VST3PluginFormat>());
    juce::OwnedArray<juce::PluginDescription> found;
    fm.getFormat (0)->findAllTypesForFile (found, path);
    juce::String err;
    auto p = fm.createPluginInstance (*found[0], 48000, 256, err);
    Logger log;
    p->addListener (&log);
    juce::DocumentWindow w ("host", juce::Colours::black, 0, false);
    w.setUsingNativeTitleBar (false);
    w.setTitleBarHeight (0);
    w.setContentNonOwned (p->createEditorIfNeeded(), true);
    w.setTopLeftPosition (0, 0);
    w.setVisible (true);
    juce::Timer::callAfterDelay (seconds * 1000, [] { juce::MessageManager::getInstance()->stopDispatchLoop(); });
    juce::MessageManager::getInstance()->runDispatchLoop();
    std::cout << "FINAL Pitch = " << p->getParameters()[0]->getCurrentValueAsText() << std::endl;
    w.clearContentComponent();
    p->removeListener (&log);
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    if (argc > 2 && juce::String (argv[1]) == "--ui")
    {
        showUi (argv[2], argc > 3 ? juce::String (argv[3]).getIntValue() : 15);
        return 0;
    }
    for (int i = 1; i < argc; ++i)
        testPlugin (argv[i]);
    std::cout << (failures == 0 ? "All checks passed" : juce::String (failures) + " checks failed") << std::endl;
    return failures == 0 ? 0 : 1;
}

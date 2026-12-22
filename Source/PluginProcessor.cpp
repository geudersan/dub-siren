#include "PluginProcessor.h"
#include "PluginEditor.h"

using namespace dubsiren;

DubSirenProcessor::DubSirenProcessor()
    : AudioProcessor (isFx ? BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                              .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                           : BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      state (*this, nullptr, "DubSiren", createLayout (isFx))
{
}

bool DubSirenProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::stereo() && out != juce::AudioChannelSet::mono())
        return false;
    return ! isFx || layouts.getMainInputChannelSet() == out;
}

void DubSirenProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, std::max (samplesPerBlock, 32));
    engine.setSettings (readSettings(), true);
    monoScratch.setSize (1, std::max (samplesPerBlock, 32));
    notes.clear();
    lastTrigger = false;
}

Settings DubSirenProcessor::readSettings()
{
    auto p = [this] (const char* id) { return state.getRawParameterValue (id)->load(); };
    Settings s;
    s.pitch = p ("pitch"); s.rate = p ("rate"); s.depth = p ("depth"); s.drop = p ("drop");
    s.time = p ("time"); s.feedback = p ("fb"); s.tone = p ("tone"); s.echo = p ("echo");
    s.cutoff = p ("cut"); s.resonance = p ("res"); s.release = p ("tail"); s.reverb = p ("verb");
    s.volume = p ("vol");
    s.send = isFx ? p ("send") : 0.0f;
    s.wave = (Wave) (int) p ("wave");
    s.lfo = (LfoShape) (int) p ("lfo");

    // Tempo sync replaces Echo time with a note length at the host's tempo.
    const auto sync = (int) p ("sync");
    if (sync > 0)
        if (auto* ph = getPlayHead())
            if (auto pos = ph->getPosition())
                if (auto bpm = pos->getBpm(); bpm.hasValue() && *bpm > 1)
                    s.time = (float) juce::jlimit (0.01, 4.4, syncBeats[sync] * 60.0 / *bpm);
    return s;
}

void DubSirenProcessor::handleMidi (const juce::MidiMessage& m, bool trig)
{
    const bool follow = ! isFx && state.getRawParameterValue ("keyfollow")->load() > 0.5f;
    auto freqOf = [follow] (int note) { return follow ? (float) juce::MidiMessage::getMidiNoteInHertz (note) : 0.0f; };

    if (m.isNoteOn())
    {
        notes.erase (std::remove (notes.begin(), notes.end(), m.getNoteNumber()), notes.end());
        notes.push_back (m.getNoteNumber());
        engine.start (freqOf (m.getNoteNumber()));
    }
    else if (m.isNoteOff())
    {
        const bool wasLast = ! notes.empty() && notes.back() == m.getNoteNumber();
        notes.erase (std::remove (notes.begin(), notes.end(), m.getNoteNumber()), notes.end());

        if (notes.empty())
        {
            if (! trig)
                engine.stop();
        }
        else if (wasLast && follow)
        {
            engine.start (freqOf (notes.back()));
        }
    }
    else if (m.isAllNotesOff() || m.isAllSoundOff())
    {
        notes.clear();
        if (! trig)
            engine.stop();
    }
}

void DubSirenProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;
    const auto n = buffer.getNumSamples();
    const auto chans = buffer.getNumChannels();

    for (auto ch = getTotalNumInputChannels(); ch < chans; ++ch)
        buffer.clear (ch, 0, n);
    if (! isFx)
        buffer.clear();

    engine.setSettings (readSettings());

    const bool trig = state.getRawParameterValue ("trigger")->load() > 0.5f;
    if (trig != lastTrigger)
    {
        if (trig)
            engine.start();
        else if (notes.empty())
            engine.stop();
        lastTrigger = trig;
    }

    auto* l = buffer.getWritePointer (0);
    auto* r = chans > 1 ? buffer.getWritePointer (1) : nullptr;

    // Mono output: render into a scratch right channel, then fold down.
    if (r == nullptr)
    {
        if (monoScratch.getNumSamples() < n)
            monoScratch.setSize (1, n, false, false, true);
        r = monoScratch.getWritePointer (0);
        std::copy (l, l + n, r);
    }

    int pos = 0;
    auto render = [&] (int end)
    {
        if (end <= pos) return;
        const float* inL = isFx ? l + pos : nullptr;
        const float* inR = isFx ? (chans > 1 ? r + pos : l + pos) : nullptr;
        engine.process (l + pos, r + pos, inL, inR, end - pos);
        pos = end;
    };

    for (const auto meta : midi)
    {
        render (std::min (meta.samplePosition, n));
        handleMidi (meta.getMessage(), trig);
    }
    render (n);

    if (chans == 1)
        for (int i = 0; i < n; ++i)
            l[i] = 0.5f * (l[i] + r[i]);

    sounding.store (engine.isSounding());
}

void DubSirenProcessor::getStateInformation (juce::MemoryBlock& dest)
{
    auto s = state.copyState();
    s.setProperty ("preset", uiPreset, nullptr);
    s.setProperty ("mine", uiMine, nullptr);
    if (auto xml = s.createXml())
        copyXmlToBinary (*xml, dest);
}

void DubSirenProcessor::setStateInformation (const void* data, int size)
{
    if (auto xml = getXmlFromBinary (data, size))
        if (xml->hasTagName (state.state.getType()))
        {
            auto s = juce::ValueTree::fromXml (*xml);
            uiPreset = s.getProperty ("preset", "Classic").toString();
            uiMine = s.getProperty ("mine", "").toString();
            state.replaceState (s);
        }
}

juce::AudioProcessorEditor* DubSirenProcessor::createEditor() { return new DubSirenEditor (*this); }

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DubSirenProcessor(); }

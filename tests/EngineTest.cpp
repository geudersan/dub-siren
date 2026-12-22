// Renders the siren engine offline, writes WAV files and checks levels against the browser version.
#include <juce_audio_formats/juce_audio_formats.h>
#include "../Source/SirenEngine.h"
#include <iostream>

using namespace dubsiren;

static int failures = 0;
static void check (bool ok, const juce::String& what)
{
    std::cout << (ok ? "  ok    " : "  FAIL  ") << what << std::endl;
    if (! ok) ++failures;
}

struct Render
{
    double sr;
    SirenEngine e;
    juce::AudioBuffer<float> out;
    int pos = 0;

    Render (double rate, Settings s, int seconds) : sr (rate), out (2, (int) (rate * seconds))
    {
        out.clear();
        e.prepare (sr, 512);
        e.setSettings (s, true);
        juce::Thread::sleep (300); // the reverb impulse loads in the background
        float l[512] = {}, r[512] = {};
        e.process (l, r, nullptr, nullptr, 512);
    }

    // Renders up to time t; returns the peak in that stretch.
    float to (double t, const float* in = nullptr)
    {
        const auto end = std::min (out.getNumSamples(), (int) (t * sr));
        float peak = 0;
        while (pos < end)
        {
            const auto n = std::min (512, end - pos);
            auto* l = out.getWritePointer (0, pos);
            auto* r = out.getWritePointer (1, pos);
            if (in != nullptr) { std::copy (in + pos, in + pos + n, l); std::copy (in + pos, in + pos + n, r); }
            e.process (l, r, in ? in + pos : nullptr, in ? in + pos : nullptr, n);
            for (int i = 0; i < n; ++i)
            {
                if (! std::isfinite (l[i]) || ! std::isfinite (r[i])) return 1e9f;
                peak = std::max ({ peak, std::abs (l[i]), std::abs (r[i]) });
            }
            pos += n;
        }
        return peak;
    }

    void save (const juce::String& name)
    {
        juce::File f = juce::File::getCurrentWorkingDirectory().getChildFile (name);
        f.deleteFile();
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::AudioFormatWriter> w (wav.createWriterFor (new juce::FileOutputStream (f), sr, 2, 16, {}, 0));
        w->writeFromAudioSampleBuffer (out, 0, pos);
    }
};

int main (int argc, char** argv)
{
    if (argc > 1) // compare mode: Classic with the given reverb amount, held 0.7 s, to compare.wav
    {
        Settings s; s.volume = 1; s.reverb = (float) std::atof (argv[1]);
        Render r (44100, s, 3);
        r.e.bypassLimiter = argc > 2;
        r.e.start(); r.to (0.7); r.e.stop(); r.to (3);
        r.save ("compare.wav");
        return 0;
    }


    for (double sr : { 44100.0, 48000.0, 96000.0 })
    {
        std::cout << "Sample rate " << sr << std::endl;
        Settings s;            // Classic preset
        s.volume = 1;          // the browser test measured before the volume
        Render r (sr, s, 12);

        r.e.start();
        const auto held = r.to (0.7);
        r.e.stop();
        const auto tailPeak = r.to (1.4);
        const auto echoPeak = r.to (2.0);
        r.e.kill();
        r.to (2.05);
        const auto killed = r.to (3.5);

        check (held > 0.5f && held < 1.0f, "siren level while held " + juce::String (held, 2) + " (browser about 0.62)");
        check (echoPeak > 0.15f && echoPeak < 0.7f, "echo after release " + juce::String (echoPeak, 2) + " (browser about 0.34)");
        check (killed < 0.03f, "after Kill echo " + juce::String (killed, 3));

        s.feedback = 1.15f;
        r.e.setSettings (s);
        r.e.start();
        r.to (3.8);
        r.e.stop();
        r.to (8);
        const auto selfOsc = r.to (12);
        check (selfOsc > 0.2f && selfOsc < 1.0f, "repeats 115% keeps building but stays bounded " + juce::String (selfOsc, 2));
        if (sr == 44100.0) r.save ("classic.wav");
    }

    {
        std::cout << "Each wave and LFO shape, at every preset extreme" << std::endl;
        float worst = 0;
        bool finite = true;
        for (int w = 0; w < 4; ++w)
            for (int lf = 0; lf < 5; ++lf)
            {
                Settings s;
                s.wave = (Wave) w; s.lfo = (LfoShape) lf;
                s.pitch = 2000; s.depth = 2400; s.rate = 25; s.resonance = 20; s.cutoff = 12000; s.time = 0.04f; s.feedback = 1.15f; s.reverb = 1;
                Render r (48000, s, 3);
                r.e.start();
                auto p = r.to (1.5);
                r.e.stop();
                p = std::max (p, r.to (3));
                finite = finite && p < 1e8f;
                worst = std::max (worst, p);
            }
        check (finite && worst <= 1.0f, "no blow-ups, peak " + juce::String (worst, 2));
    }

    {
        std::cout << "Effect input" << std::endl;
        Settings s;
        s.volume = 1; s.send = 1; s.reverb = 0; s.time = 0.25f; s.feedback = 0.5f;
        const double sr = 48000;
        std::vector<float> in ((size_t) (sr * 2), 0.0f);
        for (int i = 0; i < 2400; ++i) in[(size_t) i] = 0.5f * std::sin (i * 0.05f) * (1 - i / 2400.0f);
        Render r (sr, s, 2);
        r.to (2, in.data());
        auto rms = [&] (double a, double b)
        {
            double acc = 0; int n = 0;
            for (int i = (int) (a * sr); i < (int) (b * sr); ++i, ++n) acc += (double) r.out.getSample (0, i) * r.out.getSample (0, i);
            return std::sqrt (acc / std::max (1, n));
        };
        check (rms (0, 0.05) > 0.1, "dry signal passes through");
        check (rms (0.24, 0.31) > 0.03, "first repeat at 250 ms");
        check (rms (0.1, 0.2) < 0.01, "quiet between hit and repeat");
        r.save ("fx.wav");
    }

    std::cout << (failures == 0 ? "All checks passed" : juce::String (failures) + " checks failed") << std::endl;
    return failures == 0 ? 0 : 1;
}

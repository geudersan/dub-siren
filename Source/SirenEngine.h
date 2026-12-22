// Dub Siren sound engine: siren voice, filter, tape echo, spring reverb and limiter.
// A port of the Web Audio graph from the original browser version, kept free of
// JUCE GUI code so it can be tested on its own.
#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <cmath>
#include <random>

namespace dubsiren
{

enum class Wave { square, saw, triangle, sine };
enum class LfoShape { triangle, sine, square, rise, fall };

struct Settings
{
    float pitch = 520, rate = 3.2f, depth = 700, drop = 1;           // Hz, Hz, cents, octaves
    float time = 0.375f, feedback = 0.68f, tone = 2200, echo = 0.6f;  // s, gain, Hz, gain
    float cutoff = 4500, resonance = 3, release = 0.25f, reverb = 0.2f;
    float volume = 0.7f, send = 0.5f;                                  // send: FX input into echo
    Wave wave = Wave::square;
    LfoShape lfo = LfoShape::triangle;
};

//==============================================================================
struct Smoothed
{
    float value = 0, target = 0, coef = 0;
    void setTime (double tau, double sr) { coef = (float) std::exp (-1.0 / (tau * sr)); }
    void reset (float v) { value = target = v; }
    float next() { value = target + (value - target) * coef; return value; }
};

// Biquad with the same coefficient formulas as Web Audio's BiquadFilterNode,
// where Q for low- and high-pass filters is given in dB.
struct Biquad
{
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;

    void set (bool highpass, double freq, double qDb, double sr)
    {
        const auto w = juce::MathConstants<double>::twoPi * juce::jlimit (10.0, 0.49 * sr, freq) / sr;
        const auto cs = std::cos (w);
        const auto alpha = std::sin (w) / (2.0 * std::pow (10.0, qDb / 20.0));
        const auto a0 = 1.0 + alpha;
        const auto k = highpass ? (1.0 + cs) / 2.0 : (1.0 - cs) / 2.0;
        b0 = (float) (k / a0);
        b1 = (float) ((highpass ? -(1.0 + cs) : 1.0 - cs) / a0);
        b2 = b0;
        a1 = (float) (-2.0 * cs / a0);
        a2 = (float) ((1.0 - alpha) / a0);
    }

    float tick (float x)
    {
        const auto y = b0 * x + z1;
        z1 = b1 * x - a1 * y + z2;
        z2 = b2 * x - a2 * y;
        return y;
    }

    void reset() { z1 = z2 = 0; }
};

//==============================================================================
class SirenEngine
{
public:
    void prepare (double sampleRate, int maxBlock)
    {
        sr = sampleRate;
        delay.assign ((size_t) (sr * 4.5) + 8, 0.0f);
        scratch.setSize (2, maxBlock);
        reverbIn.setSize (2, maxBlock);

        for (auto* s : { &cutS, &resS, &fbS, &toneS, &echoS, &verbS, &volS, &rateS, &depthS, &pitchS, &sendS })
            s->setTime (0.015, sr);
        timeS.setTime (0.09, sr);

        conv.prepare ({ sr, (juce::uint32) maxBlock, 2 });
        conv.loadImpulseResponse (makeSpring(), sr, juce::dsp::Convolution::Stereo::yes,
                                  juce::dsp::Convolution::Trim::no, juce::dsp::Convolution::Normalise::no);
        hp.set (true, 140, 0, sr);
        attackCoef = (float) std::exp (-1.0 / (0.002 * sr));
        releaseCoef = (float) std::exp (-1.0 / (0.15 * sr));
        attack = (float) std::exp (-1.0 / (0.004 * sr));
        dyingCoef = (float) std::exp (-1.0 / (0.006 * sr));
        resetAll (true);
    }

    void setSettings (const Settings& s, bool snap = false)
    {
        set = s;
        cutS.target = s.cutoff; resS.target = s.resonance; fbS.target = s.feedback;
        toneS.target = s.tone; echoS.target = s.echo; verbS.target = s.reverb * 1.6f;
        volS.target = s.volume * s.volume; timeS.target = s.time; rateS.target = s.rate;
        depthS.target = s.depth * (s.lfo == LfoShape::fall ? -1.0f : 1.0f);
        pitchS.target = s.pitch; sendS.target = s.send;

        if (snap)
            for (auto* x : { &cutS, &resS, &fbS, &toneS, &echoS, &verbS, &volS, &timeS, &rateS, &depthS, &pitchS, &sendS })
                x->reset (x->target);
    }

    /** Sound the siren. freqOverride > 0 plays that pitch instead of the Pitch knob. */
    void start (float freqOverride = 0)
    {
        auto& old = voices[(size_t) current];
        if (old.state == Voice::held || old.state == Voice::releasing)
        {
            old.state = Voice::dying;
            old.dyingLeft = (int) (0.05 * sr);
        }

        current ^= 1;
        auto& v = voices[(size_t) current];
        v = {};
        v.state = Voice::held;
        v.override = freqOverride;
        v.freq = freqOverride > 0 ? freqOverride : set.pitch;
        v.ampTarget = (set.wave == Wave::sine || set.wave == Wave::triangle) ? 0.5f : 0.3f;
        gate = true;
    }

    /** Let go: the pitch drops by Drop octaves over Release while it fades. */
    void stop()
    {
        auto& v = voices[(size_t) current];
        gate = false;
        if (v.state != Voice::held)
            return;

        v.state = Voice::releasing;
        v.relPos = 0;
        v.relLen = std::max (1.0, set.release * sr);
        v.relF0 = v.override > 0 ? v.override : set.pitch;
        v.relF1 = std::max (10.0f, v.relF0 * std::pow (2.0f, -set.drop));
        v.relAmp = v.amp;
    }

    /** Clear the echo and reverb tails at once. */
    void kill() { killPending = true; }

    bool isSounding() const { return gate; }

    bool bypassLimiter = false; // for tests only

    /** Renders n samples, adding the effect into out (stereo). input may be null. */
    void process (float* outL, float* outR, const float* inL, const float* inR, int n)
    {
        if (killPending.exchange (false))
            resetAll (false);

        auto* xs = scratch.getWritePointer (0);   // siren after filter
        auto* wet = scratch.getWritePointer (1);  // echo return
        auto* rvL = reverbIn.getWritePointer (0);
        auto* rvR = reverbIn.getWritePointer (1);

        for (int i = 0; i < n; ++i)
        {
            const auto rate = rateS.next(), depth = depthS.next(), pitch = pitchS.next();
            float x = 0;

            for (auto& v : voices)
                x += renderVoice (v, rate, depth, pitch);

            if ((filterCounter++ & 15) == 0)
                filter.set (false, cutS.next(), resS.next(), sr);
            else
                cutS.next(), resS.next();

            x = filter.tick (x);

            const auto in = inL != nullptr ? 0.5f * (inL[i] + (inR != nullptr ? inR[i] : inL[i])) * sendS.next() : 0.0f;
            const auto src = x + in;

            // Tape echo: the loop saturates, then a high-pass and the Tone low-pass shape the repeats.
            const auto fb = fbS.next();
            delay[(size_t) writePos] = std::tanh (src + fb * loop);
            const auto d = juce::jlimit (1.0, (double) delay.size() - 3, (double) timeS.next() * sr);
            auto rp = (double) writePos - d;
            if (rp < 0) rp += (double) delay.size();
            const auto i0 = (int) rp;
            const auto frac = (float) (rp - i0);
            const auto i1 = (i0 + 1) % (int) delay.size();
            const auto delayed = delay[(size_t) i0] + frac * (delay[(size_t) i1] - delay[(size_t) i0]);
            if (++writePos >= (int) delay.size())
                writePos = 0;

            if ((filterCounter & 15) == 1)
                lp.set (false, toneS.next(), 0, sr);
            else
                toneS.next();

            loop = lp.tick (hp.tick (delayed));
            wet[i] = loop * echoS.next();
            xs[i] = x;

            const auto send = (src + wet[i]) * verbS.next();
            rvL[i] = rvR[i] = send;
        }

        juce::dsp::AudioBlock<float> block (reverbIn.getArrayOfWritePointers(), 2, (size_t) n);
        conv.process (juce::dsp::ProcessContextReplacing<float> (block));

        for (int i = 0; i < n; ++i)
        {
            auto l = xs[i] + wet[i] + rvL[i];
            auto r = xs[i] + wet[i] + rvR[i];

            // Limiter like Web Audio's DynamicsCompressorNode: -12 dB, 16:1, 30 dB knee, auto makeup.
            const auto peak = std::max (std::abs (l), std::abs (r));
            const auto inDb = juce::Decibels::gainToDecibels (peak, -120.0f);
            const auto want = curve (inDb) - inDb;
            reduction = want < reduction ? want + (reduction - want) * attackCoef
                                         : want + (reduction - want) * releaseCoef;
            const auto g = bypassLimiter ? 1.0f : juce::Decibels::decibelsToGain (reduction + makeup);
            l = std::tanh (l * g);
            r = std::tanh (r * g);

            scope[(size_t) (scopePos++ & (scopeSize - 1))] = l;

            const auto vol = volS.next();
            outL[i] += l * vol;
            outR[i] += r * vol;
        }

        scopeWrite.store (scopePos, std::memory_order_release);
    }

    /** Copies the latest scope samples (post-limiter, pre-volume) for drawing. */
    void readScope (float* dest, int count) const
    {
        const auto end = scopeWrite.load (std::memory_order_acquire);
        for (int i = 0; i < count; ++i)
            dest[i] = scope[(size_t) ((end - count + i) & (scopeSize - 1))];
    }

private:
    struct Voice
    {
        enum State { off, held, releasing, dying } state = off;
        double phase = 0, lfoPhase = 0, relPos = 0, relLen = 1;
        float amp = 0, ampTarget = 0, freq = 0, override = 0, relF0 = 0, relF1 = 0, relAmp = 0;
        int dyingLeft = 0;
    };

    static float blep (double t, double dt)
    {
        if (t < dt) { t /= dt; return (float) (t + t - t * t - 1.0); }
        if (t > 1.0 - dt) { t = (t - 1.0) / dt; return (float) (t * t + t + t + 1.0); }
        return 0.0f;
    }

    float lfoValue (double t) const
    {
        switch (set.lfo)
        {
            case LfoShape::sine:     return (float) std::sin (juce::MathConstants<double>::twoPi * t);
            case LfoShape::square:   return t < 0.5 ? 1.0f : -1.0f;
            case LfoShape::rise:
            case LfoShape::fall:     return (float) (2.0 * (t < 0.5 ? t + 0.5 : t - 0.5) - 1.0); // starts at 0
            case LfoShape::triangle: break;
        }
        const auto u = t < 0.25 ? t + 0.75 : t - 0.25;                                          // starts at 0
        return (float) (1.0 - 4.0 * std::abs (u - 0.5));
    }

    float renderVoice (Voice& v, float rate, float depth, float pitch)
    {
        if (v.state == Voice::off)
            return 0;

        if (v.state == Voice::held)
        {
            v.amp = v.ampTarget + (v.amp - v.ampTarget) * attack;
            v.freq = v.override > 0 ? v.override : pitch;
        }
        else if (v.state == Voice::dying)
        {
            v.amp *= dyingCoef;
            if (--v.dyingLeft <= 0) { v.state = Voice::off; return 0; }
        }
        else
        {
            const auto t = v.relPos / v.relLen;
            v.freq = (float) (v.relF0 * std::pow ((double) v.relF1 / v.relF0, t));
            v.amp = (float) (t < 0.6 ? v.relAmp * (1.0 - 0.4 * t / 0.6)
                                     : v.relAmp * 0.6 * (1.0 - (t - 0.6) / 0.4));
            if (++v.relPos >= v.relLen) { v.state = Voice::off; return 0; }
        }

        const auto f = v.freq * std::pow (2.0f, lfoValue (v.lfoPhase) * depth / 1200.0f);
        v.lfoPhase += rate / sr;
        v.lfoPhase -= std::floor (v.lfoPhase);

        const auto dt = juce::jlimit (0.0, 0.5, (double) f / sr);
        const auto t = v.phase;
        float s = 0;

        switch (set.wave)
        {
            // Scaled like Web Audio's band-limited waves, which are normalised to a peak of 1.
            case Wave::square:   s = 0.85f * ((t < 0.5 ? 1.0f : -1.0f) + blep (t, dt) - blep (std::fmod (t + 0.5, 1.0), dt)); break;
            case Wave::saw:      s = 0.92f * ((float) (2.0 * t - 1.0) - blep (t, dt)); break;
            case Wave::triangle: s = (float) (1.0 - 4.0 * std::abs (t - 0.5)); break;
            case Wave::sine:     s = (float) std::sin (juce::MathConstants<double>::twoPi * t); break;
        }

        v.phase += dt;
        v.phase -= std::floor (v.phase);
        return s * v.amp;
    }

    // Static curve of Chromium's DynamicsCompressorNode: linear up to the threshold, then an
    // exponential knee whose slope reaches 1/ratio at threshold + knee, then the ratio.
    struct Curve
    {
        static constexpr double thresholdDb = -12, kneeDb = 30, ratio = 16;
        double lt = 0, k = 1, kneeEndLin = 1, kneeEndOutDb = 0, makeupDb = 0;

        double knee (double x) const { return x < lt ? x : lt + (1.0 - std::exp (-k * (x - lt))) / k; }

        double slopeAt (double x) const
        {
            const auto y = knee (x);
            return x < lt ? 1.0 : (x / y) * std::exp (-k * (x - lt));
        }

        Curve()
        {
            lt = std::pow (10.0, thresholdDb / 20);
            kneeEndLin = std::pow (10.0, (thresholdDb + kneeDb) / 20);
            double lo = 0.1, hi = 10000;          // find k so the slope at the knee end is 1/ratio
            for (int i = 0; i < 200; ++i)
            {
                k = std::sqrt (lo * hi);
                (slopeAt (kneeEndLin) > 1.0 / ratio ? lo : hi) = k;
            }
            kneeEndOutDb = 20 * std::log10 (knee (kneeEndLin));
            makeupDb = -0.6 * outDb (0.0);
        }

        double outDb (double inDb) const
        {
            if (inDb >= thresholdDb + kneeDb)
                return kneeEndOutDb + (inDb - thresholdDb - kneeDb) / ratio;
            return 20 * std::log10 (std::max (1e-9, knee (std::pow (10.0, inDb / 20))));
        }
    };

    float curve (float x) const { return (float) comp.outDb (x); }

    juce::AudioBuffer<float> makeSpring() const
    {
        // Same impulse as the browser version: noise plus a repeating chirp, decaying over 2.2 s.
        const auto n = (int) (sr * 2.2);
        juce::AudioBuffer<float> b (2, n);
        std::mt19937 rng (1234);
        std::uniform_real_distribution<float> noise (-1.0f, 1.0f);
        double power = 0;

        for (int ch = 0; ch < 2; ++ch)
        {
            auto* d = b.getWritePointer (ch);
            const auto gap = (ch ? 0.041 : 0.037) * sr;
            for (int i = 0; i < n; ++i)
            {
                const auto t = i / sr, u = std::fmod ((double) i, gap) / sr;
                d[i] = (float) ((noise (rng) * 0.35 + std::sin (juce::MathConstants<double>::twoPi * (3800 * u - 42000 * u * u)) * 0.6) * std::exp (-2.6 * t));
                power += (double) d[i] * d[i];
            }
        }

        // Web Audio's ConvolverNode normalisation, so the reverb sits at the same level.
        power = std::max (0.000125, std::sqrt (power / (2.0 * n)));
        b.applyGain ((float) (1.0 / power * 0.00125 * 44100.0 / sr));
        return b;
    }

    void resetAll (bool everything)
    {
        std::fill (delay.begin(), delay.end(), 0.0f);
        loop = 0;
        hp.reset(); lp.reset();
        conv.reset();
        if (everything)
        {
            filter.reset();
            voices = {};
            reduction = 0;
            setSettings (set, true);
            lp.set (false, set.tone, 0, sr);
            filter.set (false, set.cutoff, set.resonance, sr);
        }
    }

    static constexpr int scopeSize = 1024;

    double sr = 44100;
    Settings set;
    std::array<Voice, 2> voices {};
    int current = 0;
    bool gate = false;
    std::atomic<bool> killPending { false };
    float attack = 0, dyingCoef = 0;

    Smoothed cutS, resS, fbS, toneS, echoS, verbS, volS, timeS, rateS, depthS, pitchS, sendS;
    Biquad filter, hp, lp;
    unsigned filterCounter = 0;

    std::vector<float> delay;
    int writePos = 0;
    float loop = 0;

    juce::dsp::Convolution conv;
    juce::AudioBuffer<float> scratch, reverbIn;

    float reduction = 0, attackCoef = 0, releaseCoef = 0;
    const Curve comp;
    const float makeup = (float) comp.makeupDb;

    std::array<float, scopeSize> scope {};
    int scopePos = 0;
    std::atomic<int> scopeWrite { 0 };
};

} // namespace dubsiren

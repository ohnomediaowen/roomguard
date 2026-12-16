// Offline tests for the RoomGuard DSP engine.
// Build target: RoomGuardTests (console app). Returns non-zero on failure.
#include "../Source/dsp/RoomGuardEngine.h"
#include <cstdio>
#include <random>

using namespace roomguard;

static int failures = 0;
static void check (bool ok, const char* what)
{
    std::printf ("  [%s] %s\n", ok ? "PASS" : "FAIL", what);
    if (! ok) ++failures;
}

static double goertzelDb (const std::vector<float>& x, size_t start, size_t len, double f, double fs)
{
    const double w = 2.0 * juce::MathConstants<double>::pi * f / fs, c = 2.0 * std::cos (w);
    double s1 = 0, s2 = 0;
    for (size_t i = start; i < start + len; ++i)
    {
        const double win = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * (double) (i - start) / (double) len);
        const double s0 = x[i] * win + c * s1 - s2; s2 = s1; s1 = s0;
    }
    const double p = s1 * s1 + s2 * s2 - c * s1 * s2;
    return 10.0 * std::log10 (p / (len * len / 16.0) + 1e-30);   // ~dBFS for a sine
}

static double peakDbInBand (const std::vector<float>& x, size_t start, size_t len, double f0, double f1, double fs)
{
    double m = -300; for (double f = f0; f <= f1; f += 1.0) m = std::max (m, goertzelDb (x, start, len, f, fs));
    return m;
}

static double rmsDb (const std::vector<float>& x, size_t start, size_t len)
{
    double a = 0; for (size_t i = start; i < start + len; ++i) a += (double) x[i] * x[i];
    return 10.0 * std::log10 (a / (double) len + 1e-30);
}

// A talker-ish source: harmonic "syllables" with pauses, plus steady room noise.
struct Source
{
    double fs; std::mt19937 rng { 1234 }; std::normal_distribution<float> nd { 0.0f, 1.0f };
    float pinkState[3] {};
    double phase = 0; float noiseDb;
    explicit Source (double f, float nDb) : fs (f), noiseDb (nDb) {}
    float noise()
    {
        const float w = nd (rng);
        pinkState[0] = 0.99765f * pinkState[0] + w * 0.0990460f;
        pinkState[1] = 0.96300f * pinkState[1] + w * 0.2965164f;
        pinkState[2] = 0.57000f * pinkState[2] + w * 1.0526913f;
        return (pinkState[0] + pinkState[1] + pinkState[2] + w * 0.1848f) * 0.11f * dbToGain (noiseDb);
    }
    float voice (int64_t n, bool on)
    {
        const double t = (double) n / fs;
        const double env = on ? std::max (0.0, std::sin (juce::MathConstants<double>::pi * std::fmod (t, 0.35) / 0.35)) : 0.0;
        const double f0 = 140.0 + 25.0 * std::sin (t * 3.1);
        phase += f0 / fs;
        double v = 0; for (int h = 1; h <= 12; ++h) v += std::sin (2 * juce::MathConstants<double>::pi * h * phase) / h;
        return (float) (0.15 * env * v);
    }
};

// Simulated room: speaker -> resonant path -> delay -> microphone
struct Room
{
    double fs; Biquad r1, r2; std::vector<float> line; size_t w = 0; float g;
    Room (double f, float loopGain) : fs (f), g (loopGain)
    {
        r1.setPeak (fs, 2700.0, 8.0, 12.0);   // loop gain 0.35*3.98 = 1.39  -> howls
        r2.setPeak (fs, 820.0, 6.0, 10.0);    // loop gain 0.35*3.16 = 1.11  -> howls slowly
        line.assign ((size_t) (0.012 * fs), 0.0f);   // 12 ms acoustic + converter delay
    }
    float tap() const { return line[w]; }
    void feed (float spk) { line[w] = g * r2.process (r1.process (spk, 0), 0); w = (w + 1) % line.size(); }
};

static std::vector<float> runClosedLoop (bool feedbackOn, double fs, int seconds, int* notchesOut)
{
    Engine e; Settings s; Telemetry tel;
    s.nrOn = false; s.hpfOn = true; s.fbOn = feedbackOn; s.fbSensitivity = 60.0f;
    e.prepare (fs, 64, 1);
    Source src (fs, -60.0f); Room room (fs, 0.35f);
    std::vector<float> out; out.reserve ((size_t) (fs * seconds));
    juce::AudioBuffer<float> buf (1, 64);
    int64_t n = 0;
    while (out.size() < (size_t) (fs * seconds))
    {
        auto* d = buf.getWritePointer (0);
        // room delay (12 ms) > block (64) so the acoustic path is causal per block
        std::vector<float> spk (64);
        for (int i = 0; i < 64; ++i, ++n)
        {
            const bool talking = (n / (int64_t) fs) % 3 != 2;
            d[i] = src.voice (n, talking) + src.noise() + room.line[(room.w + (size_t) i) % room.line.size()];
        }
        e.process (buf, s, tel);
        for (int i = 0; i < 64; ++i)
        {
            const float sp = std::tanh (d[i]);      // amplifier clips
            out.push_back (sp);
            room.feed (sp);
        }
    }
    int active = 0; for (auto& v : tel.notchDepth) if (v.load() > 0.5f) ++active;
    if (notchesOut) *notchesOut = active;
    if (feedbackOn)
    {
        std::printf ("    notches:");
        for (int i = 0; i < Telemetry::maxNotches; ++i)
            if (tel.notchDepth[(size_t) i].load() > 0.5f)
                std::printf (" %.0f Hz (-%.1f dB)", tel.notchFreq[(size_t) i].load(), tel.notchDepth[(size_t) i].load());
        std::printf ("\n");
    }
    return out;
}

int main()
{
    const double fs = 48000.0;

    std::printf ("1) Transparency (all processing neutral)\n");
    {
        Engine e; Settings s; Telemetry tel;
        s.hpfOn = false; s.fbOn = false; s.nrOn = false; s.gateOn = false;
        e.prepare (fs, 256, 2);
        const int L = e.getLatencySamples();
        std::vector<float> in, out;
        std::mt19937 rng (7); std::uniform_real_distribution<float> u (-0.5f, 0.5f);
        juce::AudioBuffer<float> b (2, 256);
        for (int blk = 0; blk < 200; ++blk)
        {
            for (int i = 0; i < 256; ++i) { const float x = u (rng); in.push_back (x); b.setSample (0, i, x); b.setSample (1, i, x); }
            e.process (b, s, tel);
            for (int i = 0; i < 256; ++i) out.push_back (b.getSample (0, i));
        }
        double err = 0, sig = 0;
        for (size_t i = 4096; i < in.size(); ++i) { const double d = out[i] - in[i - (size_t) L]; err += d * d; sig += (double) in[i - (size_t) L] * in[i - (size_t) L]; }
        const double snr = 10 * std::log10 (sig / (err + 1e-30));
        std::printf ("    latency %d samples (%.1f ms), reconstruction SNR %.1f dB\n", L, 1000.0 * L / fs, snr);
        check (snr > 80.0, "STFT path reconstructs input exactly (>80 dB)");
        check (L <= 1024, "latency <= 1024 samples");
    }

    std::printf ("2) Closed-loop feedback (mic -> plugin -> PA -> room -> mic, loop gain >1 at 820 Hz and 2.7 kHz)\n");
    {
        int notchCount = 0;
        auto off = runClosedLoop (false, fs, 12, nullptr);
        auto on  = runClosedLoop (true,  fs, 12, &notchCount);
        const size_t st = (size_t) (fs * 8), len = (size_t) (fs * 4);
        const double offRms = rmsDb (off, st, len), onRms = rmsDb (on, st, len);
        const double off27 = peakDbInBand (off, st, len, 2500, 2950, fs), on27 = peakDbInBand (on, st, len, 2500, 2950, fs);
        // seconds 11..12 are a pause in the talker: a stable system rings down to the room-noise floor
        const size_t qs = (size_t) (fs * 11.2), ql = (size_t) (fs * 0.7);
        const double offQuiet = rmsDb (off, qs, ql), onQuiet = rmsDb (on, qs, ql);
        std::printf ("    output RMS   off %.1f dBFS  | on %.1f dBFS\n", offRms, onRms);
        std::printf ("    2.5-2.95 kHz peak off %.1f dB | on %.1f dB\n", off27, on27);
        std::printf ("    during talker pause: off %.1f dBFS | on %.1f dBFS (room noise alone is ~-60)\n", offQuiet, onQuiet);
        check (offRms > -6.0, "without RoomGuard the loop runs away into clipping (sanity check)");
        check (on27 < off27 - 25.0, "2.7 kHz howl suppressed by >25 dB");
        check (onQuiet < -50.0, "with RoomGuard the loop is stable: no ringing in the pauses");
        check (notchCount >= 2 && notchCount <= 6, "used a small number of notches (2..6)");
    }

    std::printf ("3) Room-noise reduction\n");
    {
        for (int pass = 0; pass < 2; ++pass)
        {
            Engine e; Settings s; Telemetry tel;
            s.fbOn = false; s.hpfOn = false; s.nrOn = true; s.nrAmount = 15.0f; s.nrSensitivity = 50.0f;
            s.nrUseLearned = (pass == 1);
            e.prepare (fs, 256, 1);
            Source src (fs, -50.0f);
            std::vector<float> in, out;
            juce::AudioBuffer<float> b (1, 256);
            int64_t n = 0;
            if (pass == 1) e.getDenoiser().startLearning();
            for (int blk = 0; blk < (int) (fs * 10 / 256); ++blk)
            {
                for (int i = 0; i < 256; ++i, ++n)
                {
                    const double t = (double) n / fs;
                    const bool talk = t > 3.0 && std::fmod (t, 2.0) < 1.0;  // voice in odd seconds after 3 s
                    const float x = src.voice (n, talk) + src.noise();
                    in.push_back (x); b.setSample (0, i, x);
                }
                if (pass == 1 && n >= (int64_t) (fs * 2.0) && e.getDenoiser().isLearning())
                    e.getDenoiser().stopLearning();
                e.process (b, s, tel);
                for (int i = 0; i < 256; ++i) out.push_back (b.getSample (0, i));
            }
            const int L = e.getLatencySamples();
            // voice segment 8.2..8.9 s, noise-only segment 7.2..7.9 s (output is delayed by L)
            auto seg = [&] (const std::vector<float>& v, double a, int lat) { return rmsDb (v, (size_t) (a * fs) + (size_t) lat, (size_t) (0.7 * fs)); };
            const double nIn = seg (in, 7.2, 0), nOut = seg (out, 7.2, L);
            const double vIn = seg (in, 8.2, 0), vOut = seg (out, 8.2, L);
            std::printf ("    %s: noise floor %.1f -> %.1f dB (%.1f dB less), voice %.1f -> %.1f dB (%.1f dB change)\n",
                         pass ? "learned " : "adaptive", nIn, nOut, nOut - nIn, vIn, vOut, vOut - vIn);
            check (nOut - nIn < -9.0, pass ? "learned profile removes >9 dB of room noise" : "adaptive mode removes >9 dB of room noise");
            check (vOut - vIn > -2.0, "voice level kept within 2 dB");
        }
    }

    std::printf ("4) Music guard (sustained chord with harmonics, no feedback path)\n");
    {
        Engine e; Settings s; Telemetry tel;
        s.nrOn = false; s.fbOn = true; s.fbSensitivity = 60.0f;
        e.prepare (fs, 256, 2);
        juce::AudioBuffer<float> b (2, 256);
        int64_t n = 0;
        for (int blk = 0; blk < (int) (fs * 8 / 256); ++blk)
        {
            for (int i = 0; i < 256; ++i, ++n)
            {
                double v = 0;
                for (double f0 : { 220.0, 277.18, 329.63 })   // A major, sawtooth-ish
                    for (int h = 1; h <= 10; ++h) v += std::sin (2 * juce::MathConstants<double>::pi * f0 * h * n / fs) / h;
                b.setSample (0, i, (float) (0.08 * v)); b.setSample (1, i, (float) (0.08 * v));
            }
            e.process (b, s, tel);
        }
        int active = 0; for (auto& v : tel.notchDepth) if (v.load() > 0.5f) ++active;
        std::printf ("    notches placed on sustained chord: %d\n", active);
        check (active <= 1, "no (or at most one) false notch on a sustained harmonic chord");
    }

    std::printf ("\n%s (%d failure%s)\n", failures ? "TESTS FAILED" : "ALL TESTS PASSED", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}

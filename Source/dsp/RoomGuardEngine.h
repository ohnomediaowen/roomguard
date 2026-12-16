/*
  RoomGuard — live room-noise and feedback suppressor
  ---------------------------------------------------
  Signal chain (per block):

    in ─► Rumble HPF ─► Feedback notch bank ─┬─► Spectral noise reducer ─► Expander ─► out gain ─► dry/wet ─► out
                                             └─► (analysis tap) feedback detector drives the notch bank

  * Rumble HPF        : 24 dB/oct high-pass for turntable rumble, stage thump, low-frequency howl.
  * Feedback notches  : automatic-notch technique (as used by hardware suppressors). A 4096-point FFT
                        looks for narrow peaks that stand far above their neighbours (PNPR), have no
                        strong harmonics (music guard), and keep holding or growing (run-up) for a
                        persistence window. Each detection drops or deepens a very narrow peaking-EQ cut.
                        "Live" notches lift slowly after a hold time; "Fixed" notches stay put.
  * Noise reducer     : STFT spectral gain (Wiener-style) with either an adaptive minimum-tracking noise
                        floor or a learned room profile, time/frequency smoothing to avoid "musical noise",
                        and a floor so it never removes more than the Amount setting.
  * Expander          : gentle 1:4 downward expander to sink what is left between phrases.

  Header-only; depends only on juce_dsp (for the FFT). Real-time safe after prepare().
*/
#pragma once

#include <juce_dsp/juce_dsp.h>
#include <array>
#include <atomic>
#include <cmath>
#include <vector>

namespace roomguard
{

static inline float dbToGain (float db) noexcept { return std::pow (10.0f, db * 0.05f); }
static inline float gainToDb (float g) noexcept  { return 20.0f * std::log10 (std::max (g, 1.0e-9f)); }

//==============================================================================
struct Biquad
{
    double b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1[2] {}, z2[2] {};

    inline float process (float x, int ch) noexcept
    {
        const double y = b0 * x + z1[ch];
        z1[ch] = b1 * x - a1 * y + z2[ch];
        z2[ch] = b2 * x - a2 * y;
        return (float) y;
    }

    void reset() noexcept { z1[0] = z1[1] = z2[0] = z2[1] = 0.0; }

    void setPeak (double fs, double f, double q, double gainDb) noexcept
    {
        const double A = std::pow (10.0, gainDb / 40.0);
        const double w = juce::MathConstants<double>::twoPi * f / fs;
        const double alpha = std::sin (w) / (2.0 * q);
        const double c = std::cos (w);
        const double a0 = 1.0 + alpha / A;
        b0 = (1.0 + alpha * A) / a0;
        b1 = (-2.0 * c) / a0;
        b2 = (1.0 - alpha * A) / a0;
        a1 = (-2.0 * c) / a0;
        a2 = (1.0 - alpha / A) / a0;
    }

    void setHighPass (double fs, double f, double q) noexcept
    {
        const double w = juce::MathConstants<double>::twoPi * f / fs;
        const double alpha = std::sin (w) / (2.0 * q);
        const double c = std::cos (w);
        const double a0 = 1.0 + alpha;
        b0 = ((1.0 + c) * 0.5) / a0;
        b1 = (-(1.0 + c)) / a0;
        b2 = b0;
        a1 = (-2.0 * c) / a0;
        a2 = (1.0 - alpha) / a0;
    }
};

//==============================================================================
struct Settings
{
    // Rumble filter
    bool  hpfOn = true;
    float hpfFreq = 35.0f;            // Hz

    // Feedback suppressor
    bool  fbOn = true;
    float fbSensitivity = 60.0f;      // 0..100
    float fbMaxDepth = 18.0f;         // dB
    float fbQ = 40.0f;                // notch Q
    float fbHoldSeconds = 15.0f;      // how long a live notch is held before it starts lifting
    bool  fbFixed = false;            // true = notches never lift
    int   fbMaxNotches = 12;          // 1..maxNotches
    float fbMinFreq = 60.0f;          // Hz
    float fbMaxFreq = 12000.0f;       // Hz
    bool  fbMusicGuard = true;        // ignore peaks with strong harmonics

    // Noise reducer
    bool  nrOn = true;
    float nrAmount = 12.0f;           // max reduction, dB
    float nrSensitivity = 50.0f;      // 0..100
    bool  nrUseLearned = false;       // false = adaptive tracking

    // Expander
    bool  gateOn = false;
    float gateThreshold = -55.0f;     // dBFS

    // Output
    float outGainDb = 0.0f;
    float mix = 1.0f;                 // 0..1
};

//==============================================================================
/** Lock-free values the editor can read for metering. */
struct Telemetry
{
    static constexpr int numSpectrumPoints = 192;
    static constexpr int maxNotches = 16;

    std::array<std::atomic<float>, numSpectrumPoints> spectrumDb;
    std::array<std::atomic<float>, maxNotches> notchFreq;
    std::array<std::atomic<float>, maxNotches> notchDepth;   // positive dB of cut, 0 = inactive
    std::atomic<float> nrReductionDb { 0.0f };
    std::atomic<float> gateReductionDb { 0.0f };
    std::atomic<float> inputDb { -100.0f };
    std::atomic<float> outputDb { -100.0f };
    std::atomic<float> learnProgress { 0.0f };               // seconds learned so far (0 when idle)
    std::atomic<bool>  hasLearnedProfile { false };

    Telemetry()
    {
        for (auto& v : spectrumDb) v.store (-120.0f);
        for (auto& v : notchFreq)  v.store (0.0f);
        for (auto& v : notchDepth) v.store (0.0f);
    }

    static float spectrumPointFrequency (int i) noexcept
    {
        // 20 Hz .. 20 kHz, log spaced
        return 20.0f * std::pow (1000.0f, (float) i / (float) (numSpectrumPoints - 1));
    }
};

//==============================================================================
class FeedbackSuppressor
{
public:
    static constexpr int maxNotches = Telemetry::maxNotches;

    void prepare (double sampleRate, int numChannels)
    {
        fs = sampleRate;
        channels = juce::jlimit (1, 2, numChannels);
        order = fs > 64000.0 ? 13 : 12;            // ~85 ms analysis window at any rate
        size = 1 << order;
        hop = size / 4;
        fft = std::make_unique<juce::dsp::FFT> (order);
        window.resize ((size_t) size);
        for (int i = 0; i < size; ++i)
            window[(size_t) i] = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size);
        fifo.assign ((size_t) size, 0.0f);
        fftData.assign ((size_t) size * 2, 0.0f);
        levelDb.assign ((size_t) size / 2 + 1, -120.0f);
        smoothDb.assign ((size_t) size / 2 + 1, -120.0f);
        fifoPos = 0;
        hopCounter = 0;
        frameIndex = 0;
        candidates.clear();
        candidates.reserve (32);
        resetNotches();
    }

    void resetNotches() noexcept
    {
        for (auto& n : notches)
        {
            n = Notch {};
            n.filter.reset();
        }
    }

    /** Process audio in place. Notches run on every channel; detection uses the mono sum. */
    void process (float* const* data, int numChannels, int numSamples, const Settings& s, Telemetry& tel) noexcept
    {
        if (! s.fbOn)
        {
            // Still keep telemetry spectrum alive.
            for (int i = 0; i < numSamples; ++i)
            {
                float m = 0.0f;
                for (int ch = 0; ch < numChannels; ++ch) m += data[ch][i];
                pushAnalysis (m / (float) numChannels, s, tel, false);
            }
            publishNotches (tel);
            return;
        }

        constexpr int chunk = 32;   // coefficient update rate
        for (int start = 0; start < numSamples; start += chunk)
        {
            const int n = std::min (chunk, numSamples - start);
            updateNotchCoefficients (s, (double) n);

            for (int i = start; i < start + n; ++i)
            {
                float mono = 0.0f;
                for (int ch = 0; ch < std::min (numChannels, channels); ++ch)
                {
                    float x = data[ch][i];
                    for (auto& nt : notches)
                        if (nt.active)
                            x = nt.filter.process (x, ch);
                    data[ch][i] = x;
                    mono += x;
                }
                pushAnalysis (mono / (float) numChannels, s, tel, true);
            }
        }
        publishNotches (tel);
    }

private:
    struct Notch
    {
        bool   active = false;
        double freq = 1000.0;
        double targetDepth = 0.0;   // dB of cut (positive)
        double depth = 0.0;
        double appliedDepth = -1.0;
        double appliedQ = -1.0;
        int64_t lastHitFrame = 0;
        int64_t createdFrame = 0;
        Biquad filter;
    };

    struct Candidate
    {
        float bin = 0;
        int   count = 0;
        float startLevel = 0;
        float lastLevel = 0;
        bool  seen = false;
    };

    void pushAnalysis (float x, const Settings& s, Telemetry& tel, bool detect) noexcept
    {
        fifo[(size_t) fifoPos] = x;
        fifoPos = (fifoPos + 1) & (size - 1);
        if (++hopCounter >= hop)
        {
            hopCounter = 0;
            analyseFrame (s, tel, detect);
        }
    }

    void analyseFrame (const Settings& s, Telemetry& tel, bool detect) noexcept
    {
        ++frameIndex;
        std::fill (fftData.begin(), fftData.end(), 0.0f);
        for (int i = 0; i < size; ++i)
            fftData[(size_t) i] = fifo[(size_t) ((fifoPos + i) & (size - 1))] * window[(size_t) i];

        fft->performFrequencyOnlyForwardTransform (fftData.data(), true);

        const int nBins = size / 2 + 1;
        const float norm = 4.0f / (float) size;     // Hann: full-scale sine -> 0 dBFS
        for (int k = 0; k < nBins; ++k)
        {
            const float l = gainToDb (fftData[(size_t) k] * norm);
            levelDb[(size_t) k] = l;
            smoothDb[(size_t) k] = 0.6f * smoothDb[(size_t) k] + 0.4f * l;
        }

        publishSpectrum (tel);

        if (detect)
            detectFeedback (s);

        // Release / lift live notches.
        const double framesPerSecond = fs / (double) hop;
        const auto holdFrames = (int64_t) (s.fbHoldSeconds * framesPerSecond);
        const double liftPerFrame = 1.5 / framesPerSecond;   // 1.5 dB per second lift
        for (auto& n : notches)
        {
            if (! n.active || s.fbFixed) continue;
            if (frameIndex - n.lastHitFrame > holdFrames)
            {
                n.targetDepth -= liftPerFrame;
                if (n.targetDepth <= 0.5)
                {
                    n.active = false;
                    n.targetDepth = n.depth = 0.0;
                    n.appliedDepth = -1.0;
                    n.filter.reset();
                }
            }
        }
    }

    void detectFeedback (const Settings& s) noexcept
    {
        const float sens = juce::jlimit (0.0f, 100.0f, s.fbSensitivity) / 100.0f;
        const float pnprThresh  = juce::jmap (sens, 26.0f, 10.0f);     // dB above neighbours
        const float absThresh   = juce::jmap (sens, -36.0f, -66.0f);   // dBFS
        const double secPerFrame = (double) hop / fs;
        const int persistFrames = juce::jmax (2, (int) std::round (juce::jmap (sens, 0.45f, 0.12f) / secPerFrame));
        const float harmonicRel = 28.0f;                               // harmonic within this many dB = music

        const float binHz = (float) (fs / size);
        const int nBins = size / 2 + 1;
        const int kMin = juce::jlimit (12, nBins - 13, (int) (s.fbMinFreq / binHz));
        const int kMax = juce::jlimit (kMin + 1, nBins - 13, (int) (s.fbMaxFreq / binHz));

        for (auto& c : candidates) c.seen = false;

        // Find qualifying peaks.
        struct Peak { int k; float pnpr; float level; };
        std::array<Peak, 8> peaks {};
        int numPeaks = 0;

        for (int k = kMin; k <= kMax; ++k)
        {
            const float l = levelDb[(size_t) k];
            if (l < absThresh) continue;
            if (l < levelDb[(size_t) k - 1] || l < levelDb[(size_t) k + 1]
                || l < levelDb[(size_t) k - 2] || l < levelDb[(size_t) k + 2])
                continue;

            // Peak-to-neighbour power ratio: compare to mean power 4..12 bins away on both sides.
            double acc = 0.0;
            int cnt = 0;
            for (int d = 4; d <= 12; ++d)
            {
                acc += std::pow (10.0, levelDb[(size_t) (k - d)] / 10.0);
                acc += std::pow (10.0, levelDb[(size_t) (k + d)] / 10.0);
                cnt += 2;
            }
            const float neighbourDb = (float) (10.0 * std::log10 (acc / cnt + 1.0e-20));
            const float pnpr = l - neighbourDb;
            if (pnpr < pnprThresh) continue;

            // Music guard: real feedback is close to a pure sine; notes have harmonics.
            if (s.fbMusicGuard)
            {
                bool harmonic = false;
                for (int h = 2; h <= 3 && ! harmonic; ++h)
                {
                    const int hk = k * h;
                    if (hk + 2 >= nBins) break;
                    float hmax = -200.0f;
                    for (int d = -2; d <= 2; ++d) hmax = std::max (hmax, levelDb[(size_t) (hk + d)]);
                    // harmonic must itself be a peak above its surroundings to count
                    if (hmax > l - harmonicRel && hmax > levelDb[(size_t) (hk + 6)] + 6.0f)
                        harmonic = true;
                }
                // Sub-harmonic (this peak may be the 2nd/3rd harmonic of a note).
                for (int h = 2; h <= 3 && ! harmonic; ++h)
                {
                    const int sk = k / h;
                    if (sk < 8) break;
                    float smax = -200.0f;
                    for (int d = -1; d <= 1; ++d) smax = std::max (smax, levelDb[(size_t) (sk + d)]);
                    if (smax > l - 12.0f && smax > levelDb[(size_t) (sk + 5)] + 6.0f)
                        harmonic = true;
                }
                if (harmonic) continue;
            }

            Peak p { k, pnpr, l };
            if (numPeaks < (int) peaks.size())
                peaks[(size_t) numPeaks++] = p;
            else
            {
                int worst = 0;
                for (int i = 1; i < numPeaks; ++i)
                    if (peaks[(size_t) i].pnpr < peaks[(size_t) worst].pnpr) worst = i;
                if (p.pnpr > peaks[(size_t) worst].pnpr) peaks[(size_t) worst] = p;
            }
            k += 2;
        }

        // Track candidates over time.
        for (int i = 0; i < numPeaks; ++i)
        {
            const auto& p = peaks[(size_t) i];
            const float bin = (float) p.k + parabolicOffset (p.k);
            Candidate* match = nullptr;
            for (auto& c : candidates)
                if (std::abs (c.bin - bin) < 1.5f) { match = &c; break; }

            if (match == nullptr)
            {
                if (candidates.size() < candidates.capacity())
                    candidates.push_back ({ bin, 1, p.level, p.level, true });
                continue;
            }

            match->seen = true;
            match->bin = 0.7f * match->bin + 0.3f * bin;
            match->count++;
            match->lastLevel = p.level;

            if (match->count >= persistFrames)
            {
                // Run-up check: feedback holds or grows; a decaying note does not.
                if (match->lastLevel >= match->startLevel - 2.0f)
                    triggerNotch ((double) match->bin * binHz, s);
                match->count = 0;
                match->startLevel = match->lastLevel;
            }
        }

        // Drop candidates not seen this frame.
        candidates.erase (std::remove_if (candidates.begin(), candidates.end(),
                                          [] (const Candidate& c) { return ! c.seen; }),
                          candidates.end());
    }

    float parabolicOffset (int k) const noexcept
    {
        const float a = levelDb[(size_t) k - 1], b = levelDb[(size_t) k], c = levelDb[(size_t) k + 1];
        const float den = a - 2.0f * b + c;
        if (std::abs (den) < 1.0e-6f) return 0.0f;
        return juce::jlimit (-0.5f, 0.5f, 0.5f * (a - c) / den);
    }

    void triggerNotch (double freq, const Settings& s) noexcept
    {
        const int limit = juce::jlimit (1, maxNotches, s.fbMaxNotches);
        const double step = std::max (3.0, s.fbMaxDepth / 3.0);

        // Existing notch close by (within 1/24 octave)? Deepen and re-centre it.
        for (int i = 0; i < limit; ++i)
        {
            auto& n = notches[(size_t) i];
            if (n.active && std::abs (std::log2 (freq / n.freq)) < 1.0 / 24.0)
            {
                n.targetDepth = std::min ((double) s.fbMaxDepth, std::max (n.targetDepth, n.depth) + step);
                n.freq = 0.8 * n.freq + 0.2 * freq;
                n.lastHitFrame = frameIndex;
                return;
            }
        }

        // Free slot?
        Notch* slot = nullptr;
        for (int i = 0; i < limit && slot == nullptr; ++i)
            if (! notches[(size_t) i].active) slot = &notches[(size_t) i];

        // Otherwise recycle the shallowest live notch (fixed mode keeps what it has).
        if (slot == nullptr && ! s.fbFixed)
        {
            for (int i = 0; i < limit; ++i)
                if (slot == nullptr || notches[(size_t) i].targetDepth < slot->targetDepth)
                    slot = &notches[(size_t) i];
        }
        if (slot == nullptr) return;

        slot->active = true;
        slot->freq = freq;
        slot->depth = 0.0;
        slot->targetDepth = std::min ((double) s.fbMaxDepth, step * 1.5);
        slot->appliedDepth = -1.0;
        slot->lastHitFrame = frameIndex;
        slot->createdFrame = frameIndex;
        slot->filter.reset();
    }

    void updateNotchCoefficients (const Settings& s, double samplesInChunk) noexcept
    {
        // Attack: reach target in ~5 ms. Release follows targetDepth's own slow lift.
        const double attackCoef = 1.0 - std::exp (-samplesInChunk / (0.005 * fs));
        for (auto& n : notches)
        {
            if (! n.active) continue;
            if (n.depth < n.targetDepth) n.depth += (n.targetDepth - n.depth) * attackCoef;
            else                         n.depth = n.targetDepth;

            if (std::abs (n.depth - n.appliedDepth) > 0.02 || std::abs (n.appliedQ - s.fbQ) > 0.01)
            {
                const double f = juce::jlimit (20.0, fs * 0.45, n.freq);
                n.filter.setPeak (fs, f, s.fbQ, -n.depth);
                n.appliedDepth = n.depth;
                n.appliedQ = s.fbQ;
            }
        }
    }

    void publishSpectrum (Telemetry& tel) const noexcept
    {
        const float binHz = (float) (fs / size);
        const int nBins = size / 2 + 1;
        for (int i = 0; i < Telemetry::numSpectrumPoints; ++i)
        {
            const float f0 = Telemetry::spectrumPointFrequency (i) / std::pow (2.0f, 1.0f / 24.0f);
            const float f1 = Telemetry::spectrumPointFrequency (i) * std::pow (2.0f, 1.0f / 24.0f);
            int k0 = juce::jlimit (1, nBins - 1, (int) (f0 / binHz));
            int k1 = juce::jlimit (k0, nBins - 1, (int) (f1 / binHz));
            float m = -140.0f;
            for (int k = k0; k <= k1; ++k) m = std::max (m, smoothDb[(size_t) k]);
            tel.spectrumDb[(size_t) i].store (m, std::memory_order_relaxed);
        }
    }

    void publishNotches (Telemetry& tel) const noexcept
    {
        for (int i = 0; i < maxNotches; ++i)
        {
            const auto& n = notches[(size_t) i];
            tel.notchFreq[(size_t) i].store (n.active ? (float) n.freq : 0.0f, std::memory_order_relaxed);
            tel.notchDepth[(size_t) i].store (n.active ? (float) n.depth : 0.0f, std::memory_order_relaxed);
        }
    }

    double fs = 48000.0;
    int channels = 2, order = 12, size = 4096, hop = 1024;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, fifo, fftData, levelDb, smoothDb;
    int fifoPos = 0, hopCounter = 0;
    int64_t frameIndex = 0;
    std::vector<Candidate> candidates;
    std::array<Notch, maxNotches> notches;
};

//==============================================================================
class SpectralDenoiser
{
public:
    void prepare (double sampleRate, int numChannels)
    {
        fs = sampleRate;
        channels = juce::jlimit (1, 2, numChannels);
        order = fs > 64000.0 ? 10 : 9;              // ~11 ms window/latency
        size = 1 << order;
        hop = size / 4;
        bins = size / 2 + 1;
        fft = std::make_unique<juce::dsp::FFT> (order);

        window.resize ((size_t) size);
        for (int i = 0; i < size; ++i)   // sqrt-Hann analysis & synthesis -> Hann overall, sums to 2 at 75% overlap
            window[(size_t) i] = std::sqrt (0.5f - 0.5f * std::cos (juce::MathConstants<float>::twoPi * (float) i / (float) size));

        for (auto& c : ch)
        {
            c.in.assign ((size_t) size, 0.0f);
            c.out.assign ((size_t) size, 0.0f);
            c.noise.assign ((size_t) bins, 1.0e-10f);
            c.smoothPow.assign ((size_t) bins, 0.0f);
            c.gain.assign ((size_t) bins, 1.0f);
            c.learned.assign ((size_t) bins, 0.0f);
            c.learnAcc.assign ((size_t) bins, 0.0);
            c.learnFrames = 0;
        }
        rawGain.assign ((size_t) bins, 1.0f);
        fftData.assign ((size_t) size * 2, 0.0f);
        pos = 0;
        hopCounter = 0;
        framesSinceStart = 0;
        learning = false;
        if (pendingProfile.size() == (size_t) bins * 2)
            applyProfile (pendingProfile);
    }

    int getLatencySamples() const noexcept { return size; }
    int getNumBins() const noexcept { return bins; }

    void startLearning() noexcept
    {
        for (auto& c : ch) { std::fill (c.learnAcc.begin(), c.learnAcc.end(), 0.0); c.learnFrames = 0; }
        learning = true;
    }

    /** Ends learning; returns true if a usable profile was captured. */
    bool stopLearning() noexcept
    {
        learning = false;
        if (ch[0].learnFrames < 8) return false;
        for (auto& c : ch)
            for (int k = 0; k < bins; ++k)
                c.learned[(size_t) k] = (float) (c.learnAcc[(size_t) k] / std::max (1, c.learnFrames));
        hasProfile = true;
        return true;
    }

    bool isLearning() const noexcept { return learning; }
    float learnedSeconds() const noexcept { return (float) ch[0].learnFrames * (float) hop / (float) fs; }
    bool hasLearnedProfile() const noexcept { return hasProfile; }

    /** Copy of the learned profile (both channels, bins each) for saving with the session. */
    std::vector<float> getProfile() const
    {
        std::vector<float> p;
        if (! hasProfile) return p;
        p.insert (p.end(), ch[0].learned.begin(), ch[0].learned.end());
        p.insert (p.end(), ch[1].learned.begin(), ch[1].learned.end());
        return p;
    }

    /** Must be called from a non-audio thread only while not processing, or before prepare(). */
    void setProfile (const std::vector<float>& p)
    {
        pendingProfile = p;
        if (bins > 0 && p.size() == (size_t) bins * 2)
            applyProfile (p);
    }

    void process (float* const* data, int numChannels, int numSamples, const Settings& s, Telemetry& tel) noexcept
    {
        const int nc = std::min (numChannels, channels);
        for (int i = 0; i < numSamples; ++i)
        {
            for (int c = 0; c < nc; ++c)
            {
                auto& st = ch[(size_t) c];
                st.in[(size_t) pos] = data[c][i];
                data[c][i] = st.out[(size_t) pos];
                st.out[(size_t) pos] = 0.0f;
            }
            pos = (pos + 1) & (size - 1);

            if (++hopCounter >= hop)
            {
                hopCounter = 0;
                ++framesSinceStart;
                float redSum = 0.0f;
                for (int c = 0; c < nc; ++c)
                    redSum += processFrame (ch[(size_t) c], s);
                lastReduction = redSum / (float) nc;
            }
        }
        tel.nrReductionDb.store (s.nrOn ? lastReduction : 0.0f, std::memory_order_relaxed);
        tel.learnProgress.store (learning ? learnedSeconds() : 0.0f, std::memory_order_relaxed);
        tel.hasLearnedProfile.store (hasProfile, std::memory_order_relaxed);
    }

private:
    struct Chan
    {
        std::vector<float> in, out, noise, smoothPow, gain, learned;
        std::vector<double> learnAcc;
        int learnFrames = 0;
    };

    void applyProfile (const std::vector<float>& p)
    {
        for (int c = 0; c < 2; ++c)
            for (int k = 0; k < bins; ++k)
                ch[(size_t) c].learned[(size_t) k] = p[(size_t) (c * bins + k)];
        hasProfile = true;
    }

    /** Returns energy reduction for this frame in dB (<= 0). */
    float processFrame (Chan& c, const Settings& s) noexcept
    {
        std::fill (fftData.begin(), fftData.end(), 0.0f);
        for (int i = 0; i < size; ++i)
            fftData[(size_t) i] = c.in[(size_t) ((pos + i) & (size - 1))] * window[(size_t) i];

        fft->performRealOnlyForwardTransform (fftData.data());

        const double framesPerSec = fs / (double) hop;
        const float riseFactor = std::pow (10.0f, 2.5f / 10.0f / (float) framesPerSec);   // noise floor may rise 2.5 dB/s
        const float sens = juce::jlimit (0.0f, 100.0f, s.nrSensitivity) / 100.0f;
        const float overSub = juce::jmap (sens, 1.0f, 4.0f);
        const float floorGain = dbToGain (-juce::jlimit (0.0f, 60.0f, s.nrAmount));

        double eIn = 0.0, eOut = 0.0;
        for (int k = 0; k < bins; ++k)
        {
            const float re = fftData[(size_t) (2 * k)], im = fftData[(size_t) (2 * k + 1)];
            const float p = re * re + im * im;

            // short smoothing of the periodogram
            float& sp = c.smoothPow[(size_t) k];
            sp = (framesSinceStart < 3) ? p : 0.7f * sp + 0.3f * p;

            // adaptive noise floor: follows the minimum quickly, rises slowly
            float& nz = c.noise[(size_t) k];
            if (framesSinceStart < 3)      nz = sp;
            else if (sp < nz)              nz = 0.85f * nz + 0.15f * sp;
            else                           nz *= riseFactor;

            if (learning)
                c.learnAcc[(size_t) k] += p;

            const float noiseEst = (s.nrUseLearned && hasProfile) ? c.learned[(size_t) k] : nz * 2.0f;
            const float denom = 0.35f * p + 0.65f * sp + 1.0e-20f;
            rawGain[(size_t) k] = juce::jlimit (floorGain, 1.0f, 1.0f - overSub * noiseEst / denom);
            eIn += p;
        }
        if (learning) c.learnFrames++;

        // frequency smoothing + asymmetric time smoothing (fast open, slower close)
        for (int k = 0; k < bins; ++k)
        {
            const float l = rawGain[(size_t) std::max (0, k - 1)];
            const float r = rawGain[(size_t) std::min (bins - 1, k + 1)];
            const float target = s.nrOn ? (0.25f * l + 0.5f * rawGain[(size_t) k] + 0.25f * r) : 1.0f;
            float& g = c.gain[(size_t) k];
            g = (target > g) ? 0.4f * g + 0.6f * target : 0.8f * g + 0.2f * target;
        }

        for (int k = 0; k < bins; ++k)
        {
            const float g = c.gain[(size_t) k];
            const float re = fftData[(size_t) (2 * k)], im = fftData[(size_t) (2 * k + 1)];
            eOut += (re * re + im * im) * g * g;
            fftData[(size_t) (2 * k)] *= g;
            fftData[(size_t) (2 * k + 1)] *= g;
            if (k > 0 && k < size / 2)
            {
                const int m = size - k;
                fftData[(size_t) (2 * m)] *= g;
                fftData[(size_t) (2 * m + 1)] *= g;
            }
        }

        fft->performRealOnlyInverseTransform (fftData.data());

        // overlap-add (sqrt-Hann^2 = Hann; Hann at 75% overlap sums to 2)
        for (int i = 0; i < size; ++i)
            c.out[(size_t) ((pos + i) & (size - 1))] += fftData[(size_t) i] * window[(size_t) i] * 0.5f;

        if (eIn < 1.0e-12) return 0.0f;
        return (float) (10.0 * std::log10 (std::max (eOut, 1.0e-20) / eIn));
    }

    double fs = 48000.0;
    int channels = 2, order = 9, size = 512, hop = 128, bins = 257;
    std::unique_ptr<juce::dsp::FFT> fft;
    std::vector<float> window, fftData, rawGain, pendingProfile;
    std::array<Chan, 2> ch;
    int pos = 0, hopCounter = 0;
    int64_t framesSinceStart = 0;
    bool learning = false, hasProfile = false;
    float lastReduction = 0.0f;
};

//==============================================================================
class Engine
{
public:
    void prepare (double sampleRate, int maxBlock, int numChannels)
    {
        fs = sampleRate;
        channels = juce::jlimit (1, 2, numChannels);
        feedback.prepare (fs, channels);
        denoiser.prepare (fs, channels);
        for (auto& h : hpf) h.reset();
        appliedHpf = -1.0f;
        latency = denoiser.getLatencySamples();
        dryDelay.setSize (2, latency + std::max (maxBlock, 8192) + 1);
        dryDelay.clear();
        dryWrite = 0;
        gateEnv = 0.0f;
        gateGain = 1.0f;
        smoothedOutGain = 1.0f;
        smoothedMix = 1.0f;
    }

    int getLatencySamples() const noexcept { return latency; }
    FeedbackSuppressor& getFeedback() noexcept { return feedback; }
    SpectralDenoiser& getDenoiser() noexcept { return denoiser; }

    void process (juce::AudioBuffer<float>& buffer, const Settings& s, Telemetry& tel) noexcept
    {
        const int nc = std::min (buffer.getNumChannels(), channels);
        const int n = buffer.getNumSamples();
        if (nc == 0 || n == 0) return;
        auto* const* data = buffer.getArrayOfWritePointers();

        tel.inputDb.store (gainToDb (peak (buffer, nc)), std::memory_order_relaxed);

        // Keep a latency-aligned dry copy for the mix control.
        const int dlen = dryDelay.getNumSamples();
        for (int c = 0; c < nc; ++c)
        {
            int w = dryWrite;
            auto* d = dryDelay.getWritePointer (c);
            for (int i = 0; i < n; ++i) { d[w] = data[c][i]; w = (w + 1) % dlen; }
        }

        // 1) Rumble high-pass (2 cascaded Butterworth sections = 24 dB/oct)
        if (s.hpfOn)
        {
            if (std::abs (appliedHpf - s.hpfFreq) > 0.01f)
            {
                hpf[0].setHighPass (fs, s.hpfFreq, 0.5412);
                hpf[1].setHighPass (fs, s.hpfFreq, 1.3066);
                appliedHpf = s.hpfFreq;
            }
            for (int c = 0; c < nc; ++c)
                for (int i = 0; i < n; ++i)
                    data[c][i] = hpf[1].process (hpf[0].process (data[c][i], c), c);
        }

        // 2) Feedback notch bank (+ detector)
        feedback.process (data, nc, n, s, tel);

        // 3) Spectral noise reduction (always runs so latency stays constant)
        denoiser.process (data, nc, n, s, tel);

        // 4) Downward expander, 5) output gain, 6) dry/wet
        const float atk = 1.0f - std::exp (-1.0f / (0.002f * (float) fs));
        const float rel = 1.0f - std::exp (-1.0f / (0.150f * (float) fs));
        const float envRel = 1.0f - std::exp (-1.0f / (0.050f * (float) fs));
        const float targetOut = dbToGain (s.outGainDb);
        const float paramSmooth = 1.0f - std::exp (-1.0f / (0.02f * (float) fs));
        float minGate = 1.0f;

        int r = (dryWrite - latency + dlen) % dlen;
        for (int i = 0; i < n; ++i)
        {
            float g = 1.0f;
            if (s.gateOn)
            {
                float a = 0.0f;
                for (int c = 0; c < nc; ++c) a = std::max (a, std::abs (data[c][i]));
                gateEnv = a > gateEnv ? a : gateEnv + (a - gateEnv) * envRel;
                const float envDb = gainToDb (gateEnv);
                const float target = envDb < s.gateThreshold
                                       ? dbToGain (std::max (-60.0f, (envDb - s.gateThreshold) * 3.0f))
                                       : 1.0f;
                gateGain += (target - gateGain) * (target > gateGain ? atk : rel);
                g = gateGain;
                minGate = std::min (minGate, gateGain);
            }
            else
            {
                gateGain = 1.0f;
            }

            smoothedOutGain += (targetOut - smoothedOutGain) * paramSmooth;
            smoothedMix += (s.mix - smoothedMix) * paramSmooth;

            for (int c = 0; c < nc; ++c)
            {
                const float wet = data[c][i] * g;
                const float dry = dryDelay.getSample (c, r);
                data[c][i] = (dry + (wet - dry) * smoothedMix) * smoothedOutGain;
            }
            r = (r + 1) % dlen;
        }
        dryWrite = (dryWrite + n) % dlen;

        tel.gateReductionDb.store (s.gateOn ? gainToDb (minGate) : 0.0f, std::memory_order_relaxed);
        tel.outputDb.store (gainToDb (peak (buffer, nc)), std::memory_order_relaxed);
    }

private:
    static float peak (const juce::AudioBuffer<float>& b, int nc) noexcept
    {
        float m = 0.0f;
        for (int c = 0; c < nc; ++c) m = std::max (m, b.getMagnitude (c, 0, b.getNumSamples()));
        return m;
    }

    double fs = 48000.0;
    int channels = 2, latency = 0;
    FeedbackSuppressor feedback;
    SpectralDenoiser denoiser;
    std::array<Biquad, 2> hpf;
    float appliedHpf = -1.0f;
    juce::AudioBuffer<float> dryDelay;
    int dryWrite = 0;
    float gateEnv = 0.0f, gateGain = 1.0f, smoothedOutGain = 1.0f, smoothedMix = 1.0f;
};

} // namespace roomguard

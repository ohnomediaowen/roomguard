#include "PluginProcessor.h"
#include "PluginEditor.h"

using APVTS = juce::AudioProcessorValueTreeState;

namespace ids
{
    static constexpr const char* hpfOn = "hpfOn";       static constexpr const char* hpfFreq = "hpfFreq";
    static constexpr const char* fbOn = "fbOn";         static constexpr const char* fbSens = "fbSens";
    static constexpr const char* fbDepth = "fbDepth";   static constexpr const char* fbQ = "fbQ";
    static constexpr const char* fbHold = "fbHold";     static constexpr const char* fbFixed = "fbFixed";
    static constexpr const char* fbCount = "fbCount";   static constexpr const char* fbMin = "fbMin";
    static constexpr const char* fbMax = "fbMax";       static constexpr const char* fbMusic = "fbMusic";
    static constexpr const char* nrOn = "nrOn";         static constexpr const char* nrAmount = "nrAmount";
    static constexpr const char* nrSens = "nrSens";     static constexpr const char* nrMode = "nrMode";
    static constexpr const char* gateOn = "gateOn";     static constexpr const char* gateThresh = "gateThresh";
    static constexpr const char* outGain = "outGain";   static constexpr const char* mix = "mix";
}

static juce::NormalisableRange<float> freqRange (float lo, float hi)
{
    juce::NormalisableRange<float> r (lo, hi);
    r.setSkewForCentre (std::sqrt (lo * hi));
    return r;
}

APVTS::ParameterLayout RoomGuardAudioProcessor::createLayout()
{
    using namespace juce;
    std::vector<std::unique_ptr<RangedAudioParameter>> p;
    auto hz = AudioParameterFloatAttributes().withLabel ("Hz")
                .withStringFromValueFunction ([] (float v, int) { return v >= 1000.0f ? String (v / 1000.0f, 2) + " kHz" : String (roundToInt (v)) + " Hz"; })
                .withValueFromStringFunction ([] (const String& t) { auto v = t.getFloatValue(); return t.containsIgnoreCase ("k") ? v * 1000.0f : v; });
    auto db = AudioParameterFloatAttributes().withLabel ("dB")
                .withStringFromValueFunction ([] (float v, int) { return String (v, 1) + " dB"; });
    auto pct = AudioParameterFloatAttributes().withLabel ("%")
                .withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)) + " %"; });
    auto plain = AudioParameterFloatAttributes()
                .withStringFromValueFunction ([] (float v, int) { return String (roundToInt (v)); });
    auto secs = AudioParameterFloatAttributes().withLabel ("s")
                .withStringFromValueFunction ([] (float v, int) { return String (v, v < 10.0f ? 1 : 0) + " s"; });

    p.push_back (std::make_unique<AudioParameterBool>  (ParameterID { ids::hpfOn, 1 }, "Rumble Filter", true));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::hpfFreq, 1 }, "Rumble Freq", freqRange (15.0f, 300.0f), 35.0f, hz));

    p.push_back (std::make_unique<AudioParameterBool>  (ParameterID { ids::fbOn, 1 }, "Feedback Suppressor", true));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::fbSens, 1 }, "FB Sensitivity", NormalisableRange<float> (0.0f, 100.0f), 60.0f, pct));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::fbDepth, 1 }, "FB Max Depth", NormalisableRange<float> (3.0f, 30.0f), 18.0f, db));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::fbQ, 1 }, "FB Notch Q", NormalisableRange<float> (5.0f, 120.0f, 0.0f, 0.5f), 40.0f, plain));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::fbHold, 1 }, "FB Hold", NormalisableRange<float> (1.0f, 120.0f, 0.0f, 0.4f), 15.0f, secs));
    p.push_back (std::make_unique<AudioParameterBool>  (ParameterID { ids::fbFixed, 1 }, "FB Fixed Notches", false));
    p.push_back (std::make_unique<AudioParameterInt>   (ParameterID { ids::fbCount, 1 }, "FB Max Notches", 1, roomguard::Telemetry::maxNotches, 12));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::fbMin, 1 }, "FB Low Limit", freqRange (40.0f, 2000.0f), 60.0f, hz));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::fbMax, 1 }, "FB High Limit", freqRange (1000.0f, 18000.0f), 12000.0f, hz));
    p.push_back (std::make_unique<AudioParameterBool>  (ParameterID { ids::fbMusic, 1 }, "FB Music Guard", true));

    p.push_back (std::make_unique<AudioParameterBool>  (ParameterID { ids::nrOn, 1 }, "Noise Reduction", true));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::nrAmount, 1 }, "NR Amount", NormalisableRange<float> (0.0f, 40.0f), 12.0f, db));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::nrSens, 1 }, "NR Sensitivity", NormalisableRange<float> (0.0f, 100.0f), 50.0f, pct));
    p.push_back (std::make_unique<AudioParameterChoice>(ParameterID { ids::nrMode, 1 }, "NR Mode", StringArray { "Adaptive", "Learned Profile" }, 0));

    p.push_back (std::make_unique<AudioParameterBool>  (ParameterID { ids::gateOn, 1 }, "Expander", false));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::gateThresh, 1 }, "Expander Threshold", NormalisableRange<float> (-90.0f, -20.0f), -55.0f, db));

    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::outGain, 1 }, "Output", NormalisableRange<float> (-24.0f, 12.0f), 0.0f, db));
    p.push_back (std::make_unique<AudioParameterFloat> (ParameterID { ids::mix, 1 }, "Mix", NormalisableRange<float> (0.0f, 100.0f), 100.0f, pct));

    return { p.begin(), p.end() };
}

const std::vector<RoomGuardAudioProcessor::Preset>& RoomGuardAudioProcessor::factoryPresets()
{
    static const std::vector<Preset> presets {
        { "Default", {} },
        { "Mic - MC / Hype", {
            { ids::hpfOn, 1 }, { ids::hpfFreq, 90 }, { ids::fbOn, 1 }, { ids::fbSens, 70 }, { ids::fbDepth, 18 },
            { ids::fbQ, 40 }, { ids::fbMin, 100 }, { ids::fbMax, 10000 }, { ids::fbMusic, 0 },
            { ids::nrOn, 1 }, { ids::nrAmount, 14 }, { ids::nrSens, 55 }, { ids::gateOn, 1 }, { ids::gateThresh, -50 } } },
        { "Mic - Loud Club", {
            { ids::hpfOn, 1 }, { ids::hpfFreq, 120 }, { ids::fbOn, 1 }, { ids::fbSens, 85 }, { ids::fbDepth, 24 },
            { ids::fbQ, 30 }, { ids::fbCount, 16 }, { ids::fbMin, 120 }, { ids::fbMax, 9000 }, { ids::fbMusic, 0 },
            { ids::nrOn, 1 }, { ids::nrAmount, 18 }, { ids::nrSens, 65 }, { ids::gateOn, 1 }, { ids::gateThresh, -42 } } },
        { "DJ Master - Turntable Howl Guard", {
            { ids::hpfOn, 1 }, { ids::hpfFreq, 28 }, { ids::fbOn, 1 }, { ids::fbSens, 45 }, { ids::fbDepth, 12 },
            { ids::fbQ, 60 }, { ids::fbCount, 6 }, { ids::fbMin, 40 }, { ids::fbMax, 400 }, { ids::fbMusic, 1 },
            { ids::nrOn, 0 }, { ids::gateOn, 0 } } },
        { "Booth Monitor", {
            { ids::hpfOn, 1 }, { ids::hpfFreq, 45 }, { ids::fbOn, 1 }, { ids::fbSens, 55 }, { ids::fbDepth, 15 },
            { ids::fbQ, 50 }, { ids::fbCount, 8 }, { ids::fbMin, 40 }, { ids::fbMax, 2000 }, { ids::fbMusic, 1 },
            { ids::nrOn, 0 }, { ids::gateOn, 0 } } },
        { "Recording - Clean Room Noise", {
            { ids::hpfOn, 1 }, { ids::hpfFreq, 30 }, { ids::fbOn, 0 },
            { ids::nrOn, 1 }, { ids::nrAmount, 20 }, { ids::nrSens, 50 }, { ids::gateOn, 0 } } },
    };
    return presets;
}

RoomGuardAudioProcessor::RoomGuardAudioProcessor()
    : AudioProcessor (BusesProperties()
                        .withInput  ("Input",  juce::AudioChannelSet::stereo(), true)
                        .withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "RoomGuard", createLayout())
{
    startTimerHz (10);
}

void RoomGuardAudioProcessor::timerCallback()
{
    if (switchToLearnedRequested.exchange (false))
        if (auto* mode = apvts.getParameter (ids::nrMode))
            mode->setValueNotifyingHost (1.0f);   // use the profile that was just learned
}

bool RoomGuardAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    if (out != juce::AudioChannelSet::mono() && out != juce::AudioChannelSet::stereo()) return false;
    return layouts.getMainInputChannelSet() == out;
}

void RoomGuardAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    engine.prepare (sampleRate, samplesPerBlock, getTotalNumOutputChannels());
    setLatencySamples (engine.getLatencySamples());
}

roomguard::Settings RoomGuardAudioProcessor::readSettings() const
{
    auto f = [this] (const char* id) { return apvts.getRawParameterValue (id)->load(); };
    roomguard::Settings s;
    s.hpfOn = f (ids::hpfOn) > 0.5f;       s.hpfFreq = f (ids::hpfFreq);
    s.fbOn = f (ids::fbOn) > 0.5f;         s.fbSensitivity = f (ids::fbSens);
    s.fbMaxDepth = f (ids::fbDepth);       s.fbQ = f (ids::fbQ);
    s.fbHoldSeconds = f (ids::fbHold);     s.fbFixed = f (ids::fbFixed) > 0.5f;
    s.fbMaxNotches = (int) f (ids::fbCount);
    s.fbMinFreq = f (ids::fbMin);          s.fbMaxFreq = std::max (f (ids::fbMax), s.fbMinFreq + 100.0f);
    s.fbMusicGuard = f (ids::fbMusic) > 0.5f;
    s.nrOn = f (ids::nrOn) > 0.5f;         s.nrAmount = f (ids::nrAmount);
    s.nrSensitivity = f (ids::nrSens);     s.nrUseLearned = f (ids::nrMode) > 0.5f;
    s.gateOn = f (ids::gateOn) > 0.5f;     s.gateThreshold = f (ids::gateThresh);
    s.outGainDb = f (ids::outGain);        s.mix = f (ids::mix) / 100.0f;
    return s;
}

void RoomGuardAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;
    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, buffer.getNumSamples());

    if (resetRequested.exchange (false))
        engine.getFeedback().resetNotches();

    if (learnToggleRequested.exchange (false))
    {
        auto& dn = engine.getDenoiser();
        if (dn.isLearning())
        {
            if (dn.stopLearning())
                switchToLearnedRequested.store (true);   // flipped on the message thread (timerCallback)
        }
        else
        {
            dn.startLearning();
        }
    }

    const auto settings = readSettings();

    // Engine is sized for blocks up to 8192; split anything larger.
    const int total = buffer.getNumSamples();
    constexpr int maxChunk = 4096;
    for (int start = 0; start < total; start += maxChunk)
    {
        const int n = std::min (maxChunk, total - start);
        juce::AudioBuffer<float> view (buffer.getArrayOfWritePointers(), buffer.getNumChannels(), start, n);
        engine.process (view, settings, telemetry);
    }
}

void RoomGuardAudioProcessor::setCurrentProgram (int index)
{
    const auto& presets = factoryPresets();
    if (! juce::isPositiveAndBelow (index, (int) presets.size())) return;
    currentPreset = index;

    // Reset everything to defaults, then apply the preset's values.
    for (auto* p : getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            rp->setValueNotifyingHost (rp->getDefaultValue());

    for (const auto& [id, value] : presets[(size_t) index].values)
        if (auto* rp = apvts.getParameter (id))
            rp->setValueNotifyingHost (rp->convertTo0to1 (value));
}

const juce::String RoomGuardAudioProcessor::getProgramName (int index)
{
    const auto& presets = factoryPresets();
    return juce::isPositiveAndBelow (index, (int) presets.size()) ? presets[(size_t) index].name : "";
}

void RoomGuardAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.setProperty ("preset", currentPreset, nullptr);

    const auto profile = engine.getDenoiser().getProfile();
    if (! profile.empty())
    {
        juce::MemoryBlock mb (profile.data(), profile.size() * sizeof (float));
        state.setProperty ("noiseProfile", mb.toBase64Encoding(), nullptr);
        state.setProperty ("noiseProfileBins", (int) profile.size() / 2, nullptr);
    }

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void RoomGuardAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);
    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType())) return;

    auto state = juce::ValueTree::fromXml (*xml);
    currentPreset = state.getProperty ("preset", 0);

    if (state.hasProperty ("noiseProfile"))
    {
        juce::MemoryBlock mb;
        if (mb.fromBase64Encoding (state["noiseProfile"].toString()))
        {
            std::vector<float> profile (mb.getSize() / sizeof (float));
            std::memcpy (profile.data(), mb.getData(), profile.size() * sizeof (float));
            suspendProcessing (true);
            engine.getDenoiser().setProfile (profile);
            suspendProcessing (false);
        }
        state.removeProperty ("noiseProfile", nullptr);
        state.removeProperty ("noiseProfileBins", nullptr);
    }

    apvts.replaceState (state);
}

juce::AudioProcessorEditor* RoomGuardAudioProcessor::createEditor()
{
    return new RoomGuardAudioProcessorEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new RoomGuardAudioProcessor();
}

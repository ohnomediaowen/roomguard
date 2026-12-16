#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "dsp/RoomGuardEngine.h"

class RoomGuardAudioProcessor : public juce::AudioProcessor,
                                private juce::Timer
{
public:
    RoomGuardAudioProcessor();
    ~RoomGuardAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return (int) factoryPresets().size(); }
    int getCurrentProgram() override { return currentPreset; }
    void setCurrentProgram (int index) override;
    const juce::String getProgramName (int index) override;
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    // UI actions (message thread -> audio thread, lock-free)
    void requestResetNotches()  { resetRequested.store (true); }
    void requestLearnToggle()   { learnToggleRequested.store (true); }

    juce::AudioProcessorValueTreeState apvts;
    roomguard::Telemetry telemetry;

    struct Preset { const char* name; std::vector<std::pair<const char*, float>> values; };
    static const std::vector<Preset>& factoryPresets();

    static juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

private:
    roomguard::Settings readSettings() const;
    void timerCallback() override;

    roomguard::Engine engine;
    std::atomic<bool> resetRequested { false }, learnToggleRequested { false }, switchToLearnedRequested { false };
    int currentPreset = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoomGuardAudioProcessor)
};

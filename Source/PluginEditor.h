#pragma once

#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"

namespace rgui
{
    namespace colours
    {
        const juce::Colour bg       { 0xff12151a };
        const juce::Colour panel    { 0xff1b2028 };
        const juce::Colour panelHi  { 0xff242b35 };
        const juce::Colour text     { 0xffe6e9ee };
        const juce::Colour dim      { 0xff8a93a3 };
        const juce::Colour accent   { 0xff3ad6a0 };   // clean / reduction
        const juce::Colour warn     { 0xffff6b4a };   // feedback notches
        const juce::Colour amber    { 0xffffc147 };
    }

    class LookAndFeel : public juce::LookAndFeel_V4
    {
    public:
        LookAndFeel();
        void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                               float start, float end, juce::Slider&) override;
        void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    };

    /** Rotary knob + caption, bound to a parameter. */
    struct Knob : public juce::Component
    {
        Knob (juce::AudioProcessorValueTreeState& s, const juce::String& id, const juce::String& caption);
        void resized() override;
        juce::Slider slider;
        juce::Label label;
        std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
    };

    class Spectrum : public juce::Component
    {
    public:
        explicit Spectrum (roomguard::Telemetry& t) : tel (t) {}
        void paint (juce::Graphics&) override;
    private:
        float xForFreq (float f) const;
        float yForDb (float db) const;
        roomguard::Telemetry& tel;
        std::array<float, roomguard::Telemetry::numSpectrumPoints> display {};
        bool first = true;
    public:
        void tick();
    };

    class Meter : public juce::Component
    {
    public:
        Meter (juce::String name, bool reduction) : caption (std::move (name)), isReduction (reduction) {}
        void setValue (float db);
        void paint (juce::Graphics&) override;
    private:
        juce::String caption;
        bool isReduction;
        float value = -100.0f, held = -100.0f;
        int holdCount = 0;
    };
}

class RoomGuardAudioProcessorEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit RoomGuardAudioProcessorEditor (RoomGuardAudioProcessor&);
    ~RoomGuardAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void timerCallback() override;
    juce::ToggleButton& addToggle (const juce::String& id, const juce::String& text);

    RoomGuardAudioProcessor& proc;
    rgui::LookAndFeel lnf;

    rgui::Spectrum spectrum;
    rgui::Meter inMeter { "IN", false }, outMeter { "OUT", false }, nrMeter { "NR", true }, gateMeter { "EXP", true };

    juce::ComboBox presetBox;
    juce::Label notchReadout;

    // Rumble
    rgui::Knob hpfFreq;
    // Feedback
    rgui::Knob fbSens, fbDepth, fbQ, fbHold, fbCount, fbMin, fbMax;
    juce::TextButton resetButton { "Reset Notches" };
    // Noise
    rgui::Knob nrAmount, nrSens;
    juce::ComboBox nrMode;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> nrModeAttachment;
    juce::TextButton learnButton { "Learn Room" };
    // Gate / output
    rgui::Knob gateThresh, outGain, mix;

    std::vector<std::unique_ptr<juce::ToggleButton>> toggles;
    std::vector<std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment>> toggleAttachments;
    juce::ToggleButton *hpfOn = nullptr, *fbOn = nullptr, *fbFixed = nullptr, *fbMusic = nullptr, *nrOn = nullptr, *gateOn = nullptr;

    juce::Rectangle<int> rumbleArea, fbArea, nrArea, outArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RoomGuardAudioProcessorEditor)
};

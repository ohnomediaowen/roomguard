#include "PluginEditor.h"

using namespace rgui;

//==============================================================================
LookAndFeel::LookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, colours::text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, colours::dim);
    setColour (juce::ComboBox::backgroundColourId, colours::panelHi);
    setColour (juce::ComboBox::outlineColourId, colours::panelHi);
    setColour (juce::ComboBox::textColourId, colours::text);
    setColour (juce::ComboBox::arrowColourId, colours::dim);
    setColour (juce::PopupMenu::backgroundColourId, colours::panel);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, colours::panelHi);
    setColour (juce::TextButton::buttonColourId, colours::panelHi);
    setColour (juce::TextButton::buttonOnColourId, colours::amber);
    setColour (juce::TextButton::textColourOffId, colours::text);
    setColour (juce::TextButton::textColourOnId, colours::bg);
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                    float start, float end, juce::Slider& s)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (6.0f);
    const float radius = std::min (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const float angle = start + pos * (end - start);
    const float lineW = 4.0f;
    const auto arcColour = s.isEnabled() ? colours::accent : colours::dim;

    juce::Path track;
    track.addCentredArc (centre.x, centre.y, radius - lineW, radius - lineW, 0.0f, start, end, true);
    g.setColour (colours::panelHi.brighter (0.15f));
    g.strokePath (track, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path value;
    value.addCentredArc (centre.x, centre.y, radius - lineW, radius - lineW, 0.0f, start, angle, true);
    g.setColour (arcColour);
    g.strokePath (value, juce::PathStrokeType (lineW, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float knobR = radius - lineW * 2.5f;
    g.setColour (colours::panelHi);
    g.fillEllipse (centre.x - knobR, centre.y - knobR, knobR * 2.0f, knobR * 2.0f);
    juce::Point<float> tip (centre.x + (knobR - 4.0f) * std::sin (angle), centre.y - (knobR - 4.0f) * std::cos (angle));
    g.setColour (colours::text);
    g.drawLine ({ centre.getPointOnCircumference (knobR * 0.25f, angle), tip }, 2.0f);
}

void LookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const bool on = b.getToggleState();
    g.setColour (on ? colours::accent.withAlpha (0.18f) : colours::panelHi);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (on ? colours::accent : (highlighted ? colours::dim : colours::panelHi.brighter (0.2f)));
    g.drawRoundedRectangle (r, 5.0f, 1.0f);
    auto dot = r.removeFromLeft (r.getHeight()).reduced (r.getHeight() * 0.32f);
    g.setColour (on ? colours::accent : colours::dim.withAlpha (0.5f));
    g.fillEllipse (dot);
    g.setColour (on ? colours::text : colours::dim);
    g.setFont (juce::FontOptions (12.5f));
    g.drawText (b.getButtonText(), r.withTrimmedRight (4.0f), juce::Justification::centredLeft);
}

//==============================================================================
Knob::Knob (juce::AudioProcessorValueTreeState& s, const juce::String& id, const juce::String& caption)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);
    slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    slider.setColour (juce::Slider::textBoxTextColourId, colours::text);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    addAndMakeVisible (slider);
    label.setText (caption, juce::dontSendNotification);
    label.setJustificationType (juce::Justification::centred);
    label.setFont (juce::FontOptions (12.0f));
    addAndMakeVisible (label);
    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (s, id, slider);
}

void Knob::resized()
{
    auto r = getLocalBounds();
    label.setBounds (r.removeFromTop (16));
    slider.setBounds (r);
}

//==============================================================================
float Spectrum::xForFreq (float f) const
{
    return (float) getWidth() * std::log (f / 20.0f) / std::log (1000.0f);
}

float Spectrum::yForDb (float db) const
{
    return juce::jmap (juce::jlimit (-100.0f, 0.0f, db), 0.0f, -100.0f, 0.0f, (float) getHeight());
}

void Spectrum::tick()
{
    for (size_t i = 0; i < display.size(); ++i)
    {
        const float v = tel.spectrumDb[i].load (std::memory_order_relaxed);
        display[i] = first ? v : (v > display[i] ? v : display[i] * 0.85f + v * 0.15f);
    }
    first = false;
    repaint();
}

void Spectrum::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (colours::panel);
    g.fillRoundedRectangle (r, 8.0f);

    // grid
    g.setFont (juce::FontOptions (10.5f));
    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const float x = xForFreq (f);
        g.setColour (colours::panelHi);
        g.drawVerticalLine ((int) x, 0.0f, r.getHeight());
        g.setColour (colours::dim.withAlpha (0.7f));
        g.drawText (f >= 1000.0f ? juce::String (f / 1000.0f, 0) + "k" : juce::String ((int) f),
                    (int) x + 3, (int) r.getHeight() - 15, 40, 12, juce::Justification::left);
    }
    for (float db : { -20.0f, -40.0f, -60.0f, -80.0f })
    {
        const float y = yForDb (db);
        g.setColour (colours::panelHi);
        g.drawHorizontalLine ((int) y, 0.0f, r.getWidth());
        g.setColour (colours::dim.withAlpha (0.6f));
        g.drawText (juce::String ((int) db), 4, (int) y - 12, 40, 12, juce::Justification::left);
    }

    // spectrum
    juce::Path line, fill;
    for (int i = 0; i < roomguard::Telemetry::numSpectrumPoints; ++i)
    {
        const float x = xForFreq (roomguard::Telemetry::spectrumPointFrequency (i));
        const float y = yForDb (display[(size_t) i]);
        if (i == 0) { line.startNewSubPath (x, y); fill.startNewSubPath (x, r.getHeight()); fill.lineTo (x, y); }
        else        { line.lineTo (x, y); fill.lineTo (x, y); }
    }
    fill.lineTo (r.getWidth(), r.getHeight());
    fill.closeSubPath();
    g.setGradientFill (juce::ColourGradient (colours::accent.withAlpha (0.35f), 0, 0,
                                             colours::accent.withAlpha (0.02f), 0, r.getHeight(), false));
    g.fillPath (fill);
    g.setColour (colours::accent);
    g.strokePath (line, juce::PathStrokeType (1.5f));

    // notches
    for (int i = 0; i < roomguard::Telemetry::maxNotches; ++i)
    {
        const float f = tel.notchFreq[(size_t) i].load (std::memory_order_relaxed);
        const float d = tel.notchDepth[(size_t) i].load (std::memory_order_relaxed);
        if (f <= 0.0f || d < 0.5f) continue;
        const float x = xForFreq (f);
        const float depthPx = juce::jmap (d, 0.0f, 30.0f, 6.0f, r.getHeight() * 0.45f);
        juce::Path tri;
        tri.addTriangle (x - 6.0f, 2.0f, x + 6.0f, 2.0f, x, 2.0f + depthPx);
        g.setColour (colours::warn.withAlpha (0.85f));
        g.fillPath (tri);
        g.drawVerticalLine ((int) x, 2.0f + depthPx, r.getHeight());
    }
}

//==============================================================================
void Meter::setValue (float db)
{
    value = db;
    const bool worse = isReduction ? db < held : db > held;
    if (worse) { held = db; holdCount = 30; }
    else if (--holdCount < 0) held = isReduction ? std::min (0.0f, held + 1.0f) : held - 1.0f;
    repaint();
}

void Meter::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    auto capArea = r.removeFromBottom (14.0f);
    g.setColour (colours::dim);
    g.setFont (juce::FontOptions (10.5f));
    g.drawText (caption, capArea, juce::Justification::centred);

    g.setColour (colours::panel);
    g.fillRoundedRectangle (r, 3.0f);

    if (isReduction)
    {
        // 0 at top, -30 dB at bottom
        const float frac = juce::jlimit (0.0f, 1.0f, -value / 30.0f);
        g.setColour (colours::amber);
        g.fillRoundedRectangle (r.withHeight (r.getHeight() * frac), 3.0f);
        const float hy = r.getY() + r.getHeight() * juce::jlimit (0.0f, 1.0f, -held / 30.0f);
        g.setColour (colours::text.withAlpha (0.7f));
        g.drawHorizontalLine ((int) hy, r.getX(), r.getRight());
    }
    else
    {
        const float frac = juce::jlimit (0.0f, 1.0f, (value + 60.0f) / 60.0f);
        auto bar = r.withTrimmedTop (r.getHeight() * (1.0f - frac));
        g.setColour (value > -1.0f ? colours::warn : colours::accent);
        g.fillRoundedRectangle (bar, 3.0f);
        const float hy = r.getY() + r.getHeight() * (1.0f - juce::jlimit (0.0f, 1.0f, (held + 60.0f) / 60.0f));
        g.setColour (colours::text.withAlpha (0.7f));
        g.drawHorizontalLine ((int) hy, r.getX(), r.getRight());
    }
}

//==============================================================================
RoomGuardAudioProcessorEditor::RoomGuardAudioProcessorEditor (RoomGuardAudioProcessor& p)
    : AudioProcessorEditor (&p), proc (p), spectrum (p.telemetry),
      hpfFreq (p.apvts, "hpfFreq", "Cutoff"),
      fbSens (p.apvts, "fbSens", "Sensitivity"), fbDepth (p.apvts, "fbDepth", "Max Depth"),
      fbQ (p.apvts, "fbQ", "Notch Q"), fbHold (p.apvts, "fbHold", "Hold"),
      fbCount (p.apvts, "fbCount", "Notches"), fbMin (p.apvts, "fbMin", "Low Limit"), fbMax (p.apvts, "fbMax", "High Limit"),
      nrAmount (p.apvts, "nrAmount", "Amount"), nrSens (p.apvts, "nrSens", "Sensitivity"),
      gateThresh (p.apvts, "gateThresh", "Threshold"), outGain (p.apvts, "outGain", "Output"), mix (p.apvts, "mix", "Mix")
{
    setLookAndFeel (&lnf);

    addAndMakeVisible (spectrum);
    for (auto* m : { &inMeter, &outMeter, &nrMeter, &gateMeter }) addAndMakeVisible (*m);

    for (int i = 0; i < proc.getNumPrograms(); ++i)
        presetBox.addItem (proc.getProgramName (i), i + 1);
    presetBox.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);
    presetBox.onChange = [this] { proc.setCurrentProgram (presetBox.getSelectedId() - 1); };
    addAndMakeVisible (presetBox);

    notchReadout.setFont (juce::FontOptions (12.0f));
    notchReadout.setColour (juce::Label::textColourId, colours::dim);
    addAndMakeVisible (notchReadout);

    for (auto* k : { &hpfFreq, &fbSens, &fbDepth, &fbQ, &fbHold, &fbCount, &fbMin, &fbMax,
                     &nrAmount, &nrSens, &gateThresh, &outGain, &mix })
        addAndMakeVisible (*k);

    hpfOn   = &addToggle ("hpfOn", "On");
    fbOn    = &addToggle ("fbOn", "On");
    fbFixed = &addToggle ("fbFixed", "Fixed");
    fbMusic = &addToggle ("fbMusic", "Music Guard");
    nrOn    = &addToggle ("nrOn", "On");
    gateOn  = &addToggle ("gateOn", "Expander");

    resetButton.onClick = [this] { proc.requestResetNotches(); };
    addAndMakeVisible (resetButton);

    nrMode.addItemList ({ "Adaptive", "Learned Profile" }, 1);
    nrModeAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, "nrMode", nrMode);
    addAndMakeVisible (nrMode);

    learnButton.setClickingTogglesState (false);
    learnButton.onClick = [this] { proc.requestLearnToggle(); };
    learnButton.setTooltip ("Click, let the room run with no talking/music for 3-5 seconds, click again.");
    addAndMakeVisible (learnButton);

    setResizable (true, true);
    setResizeLimits (900, 560, 1600, 1000);
    setSize (960, 600);
    startTimerHz (30);
}

RoomGuardAudioProcessorEditor::~RoomGuardAudioProcessorEditor()
{
    setLookAndFeel (nullptr);
}

juce::ToggleButton& RoomGuardAudioProcessorEditor::addToggle (const juce::String& id, const juce::String& text)
{
    auto t = std::make_unique<juce::ToggleButton> (text);
    addAndMakeVisible (*t);
    toggleAttachments.push_back (std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, id, *t));
    toggles.push_back (std::move (t));
    return *toggles.back();
}

void RoomGuardAudioProcessorEditor::timerCallback()
{
    auto& t = proc.telemetry;
    spectrum.tick();
    inMeter.setValue (t.inputDb.load());
    outMeter.setValue (t.outputDb.load());
    nrMeter.setValue (t.nrReductionDb.load());
    gateMeter.setValue (t.gateReductionDb.load());

    // Notch list
    juce::StringArray items;
    for (int i = 0; i < roomguard::Telemetry::maxNotches; ++i)
    {
        const float f = t.notchFreq[(size_t) i].load(), d = t.notchDepth[(size_t) i].load();
        if (f > 0.0f && d >= 0.5f)
            items.add ((f >= 1000.0f ? juce::String (f / 1000.0f, 2) + " kHz" : juce::String (juce::roundToInt (f)) + " Hz")
                       + " -" + juce::String (d, 1) + " dB");
    }
    notchReadout.setText (items.isEmpty() ? "Feedback notches: none active"
                                          : "Feedback notches (" + juce::String (items.size()) + "):  " + items.joinIntoString ("   "),
                          juce::dontSendNotification);

    // Learn button state
    const float secs = t.learnProgress.load();
    if (secs > 0.0f)
    {
        learnButton.setButtonText ("Learning " + juce::String (secs, 1) + "s - click to stop");
        learnButton.setToggleState (true, juce::dontSendNotification);
    }
    else
    {
        learnButton.setButtonText (t.hasLearnedProfile.load() ? "Re-learn Room" : "Learn Room");
        learnButton.setToggleState (false, juce::dontSendNotification);
    }

    if (presetBox.getSelectedId() != proc.getCurrentProgram() + 1)
        presetBox.setSelectedId (proc.getCurrentProgram() + 1, juce::dontSendNotification);

    // Grey out sections that are switched off
    hpfFreq.setEnabled (hpfOn->getToggleState());
    for (auto* k : { &fbSens, &fbDepth, &fbQ, &fbHold, &fbCount, &fbMin, &fbMax })
        k->setEnabled (fbOn->getToggleState());
    nrAmount.setEnabled (nrOn->getToggleState());
    nrSens.setEnabled (nrOn->getToggleState());
    gateThresh.setEnabled (gateOn->getToggleState());
}

void RoomGuardAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (colours::bg);

    g.setColour (colours::text);
    g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
    g.drawText ("ROOMGUARD", 16, 10, 200, 28, juce::Justification::centredLeft);
    g.setColour (colours::dim);
    g.setFont (juce::FontOptions (12.5f));
    g.drawText ("Live room-noise & feedback suppressor  |  latency " + juce::String (proc.getLatencySamples()) + " samples",
                170, 10, 440, 28, juce::Justification::centredLeft);

    auto drawPanel = [&g] (juce::Rectangle<int> r, const juce::String& title)
    {
        g.setColour (colours::panel);
        g.fillRoundedRectangle (r.toFloat(), 8.0f);
        g.setColour (colours::text);
        g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
        g.drawText (title, r.reduced (12, 0).removeFromTop (28), juce::Justification::centredLeft);
    };
    drawPanel (rumbleArea, "RUMBLE");
    drawPanel (fbArea, "FEEDBACK");
    drawPanel (nrArea, "ROOM NOISE");
    drawPanel (outArea, "OUTPUT");
}

void RoomGuardAudioProcessorEditor::resized()
{
    auto r = getLocalBounds().reduced (12);
    auto header = r.removeFromTop (36);
    presetBox.setBounds (header.removeFromRight (260).reduced (0, 4));

    r.removeFromTop (6);
    auto bottomH = 286;
    auto top = r.removeFromTop (r.getHeight() - bottomH);
    auto meters = top.removeFromRight (150);
    top.removeFromRight (10);
    notchReadout.setBounds (top.removeFromBottom (22));
    spectrum.setBounds (top.withTrimmedBottom (4));
    const int mw = (meters.getWidth() - 3 * 8) / 4;
    for (auto* m : { &inMeter, &nrMeter, &gateMeter, &outMeter })
    {
        m->setBounds (meters.removeFromLeft (mw));
        meters.removeFromLeft (8);
    }

    r.removeFromTop (10);
    const int totalW = r.getWidth() - 3 * 10;
    rumbleArea = r.removeFromLeft (juce::roundToInt (totalW * 0.13f));  r.removeFromLeft (10);
    fbArea     = r.removeFromLeft (juce::roundToInt (totalW * 0.42f));  r.removeFromLeft (10);
    nrArea     = r.removeFromLeft (juce::roundToInt (totalW * 0.22f));  r.removeFromLeft (10);
    outArea    = r;

    const int knobH = 100;
    auto content = [] (juce::Rectangle<int> a) { return a.reduced (10, 0).withTrimmedTop (30).withTrimmedBottom (8); };

    // Rumble
    {
        auto c = content (rumbleArea);
        hpfOn->setBounds (c.removeFromTop (26));
        c.removeFromTop (16);
        hpfFreq.setBounds (c.removeFromTop (knobH));
    }
    // Feedback
    {
        auto c = content (fbArea);
        auto row = c.removeFromTop (26);
        const int unit = (row.getWidth() - 3 * 6) / 9;
        fbOn->setBounds (row.removeFromLeft (unit * 2));      row.removeFromLeft (6);
        fbFixed->setBounds (row.removeFromLeft (unit * 2));   row.removeFromLeft (6);
        fbMusic->setBounds (row.removeFromLeft (unit * 3));   row.removeFromLeft (6);
        resetButton.setBounds (row);
        c.removeFromTop (8);
        auto row1 = c.removeFromTop (knobH);
        auto row2 = c.removeFromTop (knobH);
        const int kw1 = row1.getWidth() / 4;
        for (auto* k : { &fbSens, &fbDepth, &fbQ, &fbHold }) k->setBounds (row1.removeFromLeft (kw1));
        const int kw2 = row2.getWidth() / 4;
        for (auto* k : { &fbCount, &fbMin, &fbMax }) k->setBounds (row2.removeFromLeft (kw2));
    }
    // Noise
    {
        auto c = content (nrArea);
        auto row = c.removeFromTop (26);
        nrOn->setBounds (row.removeFromLeft (60));
        row.removeFromLeft (6);
        nrMode.setBounds (row);
        c.removeFromTop (8);
        auto row1 = c.removeFromTop (knobH);
        const int kw = row1.getWidth() / 2;
        nrAmount.setBounds (row1.removeFromLeft (kw));
        nrSens.setBounds (row1);
        c.removeFromTop (14);
        learnButton.setBounds (c.removeFromTop (34));
    }
    // Output
    {
        auto c = content (outArea);
        gateOn->setBounds (c.removeFromTop (26));
        c.removeFromTop (8);
        auto row1 = c.removeFromTop (knobH);
        gateThresh.setBounds (row1.removeFromLeft (row1.getWidth() / 2));
        auto row2 = c.removeFromTop (knobH);
        const int kw = row2.getWidth() / 2;
        outGain.setBounds (row2.removeFromLeft (kw));
        mix.setBounds (row2);
    }
}

// Dev tool: runs the processor on a simulated howling room and saves a PNG of the editor.
#include "../Source/PluginProcessor.h"
#include "../Source/PluginEditor.h"
#include <random>

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    RoomGuardAudioProcessor proc;
    const double fs = 48000.0; const int bs = 128;
    proc.setPlayConfigDetails (2, 2, fs, bs);
    proc.prepareToPlay (fs, bs);

    roomguard::Biquad r1, r2; r1.setPeak (fs, 2700, 8, 12); r2.setPeak (fs, 820, 6, 10);
    std::vector<float> line ((size_t) (0.012 * fs)); size_t w = 0;
    std::mt19937 rng (3); std::normal_distribution<float> nd (0, 0.003f);
    juce::AudioBuffer<float> buf (2, bs); juce::MidiBuffer midi; double ph = 0;
    for (int b = 0; b < (int) (fs * 10 / bs); ++b)
    {
        for (int i = 0; i < bs; ++i)
        {
            const double t = (b * bs + i) / fs; ph += (150 + 20 * std::sin (t * 3)) / fs;
            double v = 0; for (int h = 1; h <= 10; ++h) v += std::sin (6.283185 * h * ph) / h;
            const float x = (float) (0.1 * v * std::max (0.0, std::sin (3.14159 * std::fmod (t, 0.4) / 0.4))) + nd (rng) + line[(w + (size_t) i) % line.size()];
            buf.setSample (0, i, x); buf.setSample (1, i, x);
        }
        proc.processBlock (buf, midi);
        for (int i = 0; i < bs; ++i) { const float s = std::tanh (buf.getSample (0, i)); line[w] = 0.35f * (float) r2.process ((float) r1.process (s, 0), 0); w = (w + 1) % line.size(); }
    }

    std::unique_ptr<juce::AudioProcessorEditor> ed (proc.createEditor());
    ed->setSize (960, 600);
    for (int i = 0; i < 40; ++i) { juce::MessageManager::getInstance()->runDispatchLoopUntil (30); }
    auto img = ed->createComponentSnapshot (ed->getLocalBounds(), true, 2.0f);
    juce::File out (argc > 1 ? argv[1] : "snapshot.png");
    out.deleteFile();
    juce::FileOutputStream os (out); juce::PNGImageFormat png; png.writeImageToStream (img, os);
    std::printf ("wrote %s\n", out.getFullPathName().toRawUTF8());
    ed.reset();
    return 0;
}

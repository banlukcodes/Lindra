// Plug-in level tests: processor behaviour (mix, delta, bypass, state, presets,
// layouts, sidechain, resolution changes) plus screenshots of the editor.
//
//   LindraPluginTests [outputDir]

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginEditor.h"
#include "PluginProcessor.h"

#include <cmath>
#include <cstdio>

namespace
{
int failures = 0;

void check (bool ok, const juce::String& what)
{
    std::printf ("  [%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}

void setParam (LindraAudioProcessor& p, const juce::String& id, float realValue)
{
    auto* param = p.apvts.getParameter (id);
    param->setValueNotifyingHost (param->convertTo0to1 (realValue));
}

float getParam (LindraAudioProcessor& p, const juce::String& id)
{
    auto* param = p.apvts.getParameter (id);
    return param->convertFrom0to1 (param->getValue());
}

/** Pink-ish noise with a resonance and a harmonic tone: something that looks like music. */
struct TestSignal
{
    explicit TestSignal (double sampleRate) : fs (sampleRate) {}

    float next (int channel)
    {
        const double w = rng.nextFloat() * 2.0 - 1.0;
        auto& s = state[(size_t) channel];
        s[0] = 0.99765 * s[0] + w * 0.0990460;
        s[1] = 0.96300 * s[1] + w * 0.2965164;
        s[2] = 0.57000 * s[2] + w * 1.0526913;
        double pink = (s[0] + s[1] + s[2] + w * 0.1848) * 0.05;

        // resonance at 3 kHz (simple two-pole resonator on the noise)
        const double r = 0.995, th = 2.0 * juce::MathConstants<double>::pi * 3000.0 / fs;
        const double y = pink + 2.0 * r * std::cos (th) * s[3] - r * r * s[4];
        s[4] = s[3];
        s[3] = y;

        phase[(size_t) channel] += 220.0 / fs;
        double tone = 0.0;
        for (int h = 1; h < 30; ++h)
            tone += std::sin (2.0 * juce::MathConstants<double>::pi * h * phase[(size_t) channel]) / (h * h * 0.5 + 1.0);

        return (float) (pink * 0.6 + y * 0.012 + tone * 0.04);
    }

    double fs;
    juce::Random rng { 42 };
    std::array<std::array<double, 5>, 4> state {};
    std::array<double, 4> phase {};
};

void processSeconds (LindraAudioProcessor& p, TestSignal& sig, double seconds, int block, int numChannels,
                     std::function<void (const juce::AudioBuffer<float>&)> onBlock = {})
{
    juce::AudioBuffer<float> buffer (juce::jmax (numChannels, p.getTotalNumInputChannels()), block);
    juce::MidiBuffer midi;
    const int total = (int) (seconds * sig.fs);

    for (int pos = 0; pos < total; pos += block)
    {
        buffer.clear();
        for (int c = 0; c < buffer.getNumChannels(); ++c)
            for (int i = 0; i < block; ++i)
                buffer.setSample (c, i, sig.next (c));

        p.processBlock (buffer, midi);

        if (onBlock)
            onBlock (buffer);
    }
}

bool allFinite (const juce::AudioBuffer<float>& b)
{
    for (int c = 0; c < b.getNumChannels(); ++c)
        for (int i = 0; i < b.getNumSamples(); ++i)
            if (! std::isfinite (b.getSample (c, i)))
                return false;
    return true;
}

/** Runs an impulse through the processor and returns the output of channel 0. */
std::vector<float> impulseResponse (LindraAudioProcessor& p, int length)
{
    juce::AudioBuffer<float> buffer (p.getTotalNumInputChannels(), length);
    buffer.clear();
    buffer.setSample (0, 100, 1.0f);
    if (buffer.getNumChannels() > 1) buffer.setSample (1, 100, 1.0f);
    juce::MidiBuffer midi;
    p.processBlock (buffer, midi);
    return std::vector<float> (buffer.getReadPointer (0), buffer.getReadPointer (0) + length);
}

void writePng (const juce::Image& img, const juce::File& file)
{
    file.deleteFile();
    juce::FileOutputStream os (file);
    juce::PNGImageFormat png;
    png.writeImageToStream (img, os);
}

void snapshot (LindraAudioProcessor& p, TestSignal& sig, int w, int h, const juce::File& file,
               const lindra::update::Service::Status* update = nullptr)
{
    std::unique_ptr<juce::AudioProcessorEditor> ed (p.createEditor());
    auto* editor = dynamic_cast<LindraAudioProcessorEditor*> (ed.get());
    editor->setSize (w, h);

    // Interleave audio and GUI ticks, like a real host would.
    for (int i = 0; i < 150; ++i)
    {
        processSeconds (p, sig, 1.0 / 60.0, 800, 2);
        editor->settleForSnapshot (1);
    }

    editor->previewGhostForSnapshot ({ 0.42f, 0.36f });   // show what a click would create

    if (update != nullptr)
        editor->showUpdateForSnapshot (*update);
    writePng (editor->createComponentSnapshot (editor->getLocalBounds(), true, 2.0f), file);
    std::printf ("  wrote %s\n", file.getFullPathName().toRawUTF8());
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    auto outDir = argc > 1 ? juce::File (juce::String (argv[1])) : juce::File::getCurrentWorkingDirectory().getChildFile ("test-output");
    outDir.createDirectory();
    const double fs = 48000.0;

    std::printf ("Lindra plug-in tests\n\n1. Basics\n");
    {
        LindraAudioProcessor p;
        check (p.getParameters().size() >= 39, "parameters created (" + juce::String (p.getParameters().size()) + ")");
        check (p.getBypassParameter() != nullptr, "host bypass parameter exposed");

        juce::AudioProcessor::BusesLayout mono, stereo, withSc, bad;
        mono.inputBuses.add (juce::AudioChannelSet::mono());   mono.outputBuses.add (juce::AudioChannelSet::mono());
        mono.inputBuses.add (juce::AudioChannelSet::disabled());
        stereo.inputBuses.add (juce::AudioChannelSet::stereo()); stereo.outputBuses.add (juce::AudioChannelSet::stereo());
        stereo.inputBuses.add (juce::AudioChannelSet::disabled());
        withSc = stereo; withSc.inputBuses.set (1, juce::AudioChannelSet::stereo());
        bad.inputBuses.add (juce::AudioChannelSet::mono()); bad.outputBuses.add (juce::AudioChannelSet::stereo());
        bad.inputBuses.add (juce::AudioChannelSet::disabled());
        check (p.checkBusesLayoutSupported (mono) && p.checkBusesLayoutSupported (stereo) && p.checkBusesLayoutSupported (withSc),
               "mono, stereo and stereo + sidechain layouts supported");
        check (! p.checkBusesLayoutSupported (bad), "mono-in / stereo-out rejected");
    }

    std::printf ("\n2. Signal path (48 kHz, 512-sample blocks)\n");
    {
        LindraAudioProcessor p;
        p.prepareToPlay (fs, 512);
        const int latency = p.getLatencySamples();
        check (latency == 2048, "latency reported to host: " + juce::String (latency) + " samples");

        setParam (p, "depth", 12.0f);
        TestSignal sig (fs);
        bool finite = true;
        processSeconds (p, sig, 2.0, 512, 2, [&] (const auto& b) { finite &= allFinite (b); });
        check (finite, "output finite while processing");

        // Bypass: must be a pure, latency-compensated delay
        setParam (p, "bypass", 1.0f);
        processSeconds (p, sig, 0.5, 512, 2);
        p.getEngine().reset();
        const auto ir = impulseResponse (p, 8192);
        check (std::abs (ir[(size_t) (100 + latency)] - 1.0f) < 1.0e-4f, "bypass = clean delay of exactly the latency");
        setParam (p, "bypass", 0.0f);

        // Mix 0: dry only
        setParam (p, "mix", 0.0f);
        processSeconds (p, sig, 0.5, 512, 2);
        p.getEngine().reset();
        const auto irMix = impulseResponse (p, 8192);
        check (std::abs (irMix[(size_t) (100 + latency)] - 1.0f) < 1.0e-4f, "mix 0 % = dry signal, phase aligned");
        setParam (p, "mix", 100.0f);

        // Delta + depth 0: silence
        setParam (p, "depth", 0.0f);
        setParam (p, "delta", 1.0f);
        float peak = 0.0f;
        processSeconds (p, sig, 1.0, 512, 2);
        processSeconds (p, sig, 1.0, 512, 2, [&] (const auto& b) { peak = juce::jmax (peak, b.getMagnitude (0, b.getNumSamples())); });
        check (peak < 1.0e-5f, "delta at depth 0 is silent (" + juce::String (juce::Decibels::gainToDecibels (peak + 1e-12f), 1) + " dBFS)");
        setParam (p, "delta", 0.0f);

        // Oversized and tiny host blocks
        finite = true;
        processSeconds (p, sig, 0.5, 4096, 2, [&] (const auto& b) { finite &= allFinite (b); });
        processSeconds (p, sig, 0.2, 1, 2, [&] (const auto& b) { finite &= allFinite (b); });
        processSeconds (p, sig, 0.2, 37, 2, [&] (const auto& b) { finite &= allFinite (b); });
        check (finite, "block sizes 4096 (larger than prepared), 1 and 37 samples work");
    }

    std::printf ("\n3. Mono and sidechain layouts\n");
    {
        LindraAudioProcessor p;
        juce::AudioProcessor::BusesLayout mono;
        mono.inputBuses.add (juce::AudioChannelSet::mono());
        mono.inputBuses.add (juce::AudioChannelSet::disabled());
        mono.outputBuses.add (juce::AudioChannelSet::mono());
        check (p.setBusesLayout (mono), "switch to mono");
        p.prepareToPlay (fs, 256);
        TestSignal sig (fs);
        bool finite = true;
        processSeconds (p, sig, 1.0, 256, 1, [&] (const auto& b) { finite &= allFinite (b); });
        check (finite && p.getEngine().getNumChannels() == 1, "mono processing");

        LindraAudioProcessor s;
        juce::AudioProcessor::BusesLayout sc;
        sc.inputBuses.add (juce::AudioChannelSet::stereo());
        sc.inputBuses.add (juce::AudioChannelSet::stereo());
        sc.outputBuses.add (juce::AudioChannelSet::stereo());
        check (s.setBusesLayout (sc), "enable stereo sidechain bus");
        s.prepareToPlay (fs, 512);
        setParam (s, "sidechain", 1.0f);
        finite = true;
        processSeconds (s, sig, 1.0, 512, 4, [&] (const auto& b) { finite &= allFinite (b); });
        check (finite && s.isSidechainConnected(), "sidechain input detected and processed");
    }

    std::printf ("\n4. Resolution changes and sample rates\n");
    {
        LindraAudioProcessor p;
        for (double rate : { 44100.0, 48000.0, 96000.0, 192000.0 })
            for (int res = 0; res < 4; ++res)
            {
                setParam (p, "resolution", (float) res);
                p.prepareToPlay (rate, 512);
                const int expected = lindra::MultiResolutionEngine::fftSizeFor ((lindra::Resolution) res, rate);
                if (p.getLatencySamples() != expected)
                    check (false, "latency at " + juce::String (rate) + " Hz, resolution " + juce::String (res));
            }
        check (true, "latency follows resolution and sample rate (16 combinations)");
        juce::ignoreUnused (getParam);
    }

    std::printf ("\n5. State save / restore\n");
    {
        LindraAudioProcessor a;
        setParam (a, "depth", 9.5f);
        setParam (a, "sharpness", 72.0f);
        setParam (a, "stereo", 2.0f);
        setParam (a, "b3_gain", 4.5f);
        setParam (a, "hc_on", 1.0f);
        a.editorWidth = 1300;
        juce::MemoryBlock mb;
        a.getStateInformation (mb);

        LindraAudioProcessor b;
        b.setStateInformation (mb.getData(), (int) mb.getSize());
        bool same = true;
        for (int i = 0; i < a.getParameters().size(); ++i)
            same &= std::abs (a.getParameters()[i]->getValue() - b.getParameters()[i]->getValue()) < 1.0e-6f;
        check (same, "all parameters restored");
        check (b.editorWidth == 1300, "editor size restored");
        check (mb.getSize() < 20000, "state size " + juce::String ((int) mb.getSize()) + " bytes");
    }

    std::printf ("\n6. Presets and A/B\n");
    {
        LindraAudioProcessor p;
        p.prepareToPlay (fs, 512);
        TestSignal sig (fs);
        bool finite = true;
        const auto& list = lindra::PresetManager::factoryPresets();

        for (int i = 0; i < (int) list.size(); ++i)
        {
            p.presets.loadFactoryPreset (i);
            p.prepareToPlay (fs, 512);   // resolution may change with the preset
            processSeconds (p, sig, 0.25, 512, 2, [&] (const auto& b) { finite &= allFinite (b); });
        }
        check (finite, juce::String ((int) list.size()) + " factory presets load and process cleanly");

        p.presets.loadFactoryPreset (0);
        const float depthA = getParam (p, "depth");
        p.presets.selectSlot (1);
        setParam (p, "depth", 15.0f);
        p.presets.selectSlot (0);
        const bool backToA = std::abs (getParam (p, "depth") - depthA) < 0.01f;
        p.presets.selectSlot (1);
        const bool backToB = std::abs (getParam (p, "depth") - 15.0f) < 0.01f;
        check (backToA && backToB, "A/B slots keep separate settings");

        const auto name = juce::String ("Lindra Test Preset ") + juce::String (juce::Random::getSystemRandom().nextInt (100000));
        check (p.presets.saveUserPreset (name), "user preset saved");
        setParam (p, "depth", 1.0f);
        const auto file = p.presets.getUserPresetFolder().getChildFile (name + ".lindrapreset");
        check (p.presets.loadUserPreset (file) && std::abs (getParam (p, "depth") - 15.0f) < 0.01f, "user preset loaded back");
        file.deleteFile();

        // Presets a host saved in the folder of the maker's old name move to the new one. The test works in a
        // temporary folder, not in ~/Library/Audio/Presets.
        {
            const auto root = juce::File::getSpecialLocation (juce::File::tempDirectory).getNonexistentChildFile ("LindraHostPresets", "");
            const auto oldFolder = root.getChildFile ("Lindra Audio").getChildFile ("Lindra");
            const auto newFolder = root.getChildFile ("Kompass").getChildFile ("Lindra");
            const auto otherPlugin = root.getChildFile ("Lindra Audio").getChildFile ("Slitage").getChildFile ("Theirs.aupreset");
            const bool made = oldFolder.createDirectory() && newFolder.createDirectory() && otherPlugin.create()
                              && oldFolder.getChildFile ("Mine.aupreset").replaceWithText ("mine")
                              && oldFolder.getChildFile ("Taken.vstpreset").replaceWithText ("old")
                              && newFolder.getChildFile ("Taken.vstpreset").replaceWithText ("new");

            LindraAudioProcessor::moveHostPresetsToNewMakerName (root);
            const bool moved = newFolder.getChildFile ("Mine.aupreset").loadFileAsString() == "mine"
                               && ! oldFolder.getChildFile ("Mine.aupreset").exists();
            const bool takenKept = newFolder.getChildFile ("Taken.vstpreset").loadFileAsString() == "new"
                                   && oldFolder.getChildFile ("Taken.vstpreset").loadFileAsString() == "old";

            oldFolder.getChildFile ("Taken.vstpreset").deleteFile();
            LindraAudioProcessor::moveHostPresetsToNewMakerName (root);
            const bool emptyGone = ! oldFolder.exists() && otherPlugin.existsAsFile();
            root.deleteRecursively();

            check (made && moved && takenKept && emptyGone,
                   "presets a host saved under the maker's old name (Lindra Audio) move to Kompass; a taken name and "
                   "another plug-in's presets stay");
        }
    }

    std::printf ("\n7. Undo / redo\n");
    {
        LindraAudioProcessor p;
        p.undoHistory.beginEdit();
        setParam (p, "depth", 11.0f);
        p.undoHistory.poll (false);
        p.undoHistory.undo();
        const bool undone = std::abs (getParam (p, "depth") - 6.0f) < 0.01f;
        p.undoHistory.redo();
        check (undone && std::abs (getParam (p, "depth") - 11.0f) < 0.01f, "undo and redo of a knob change");
    }

    std::printf ("\n8. Editor screenshots\n");
    {
        LindraAudioProcessor p;
        p.prepareToPlay (fs, 800);
        setParam (p, "depth", 9.0f);
        setParam (p, "b3_on", 1.0f);
        setParam (p, "b3_gain", 4.0f);    // listen harder around 3 kHz
        setParam (p, "b3_freq", 3200.0f);
        setParam (p, "b1_on", 1.0f);
        setParam (p, "b1_type", 1.0f);    // low shelf
        setParam (p, "b1_freq", 150.0f);
        setParam (p, "b1_gain", -5.0f);   // leave the low end more alone
        setParam (p, "lc_on", 1.0f);
        setParam (p, "lc_freq", 45.0f);
        TestSignal sig (fs);
        snapshot (p, sig, 1080, 680, outDir.getChildFile ("editor_default.png"));
        snapshot (p, sig, 860, 560, outDir.getChildFile ("editor_small.png"));

        lindra::update::Service::Status update;   // as it looks when a new version is out
        update.state = lindra::update::Service::State::available;
        update.release.version = "1.8.0";   // newer than this version
        snapshot (p, sig, 1080, 680, outDir.getChildFile ("editor_update.png"), &update);
        snapshot (p, sig, 860, 560, outDir.getChildFile ("editor_update_small.png"), &update);

        p.presets.copyActiveToOther();   // the same setting in B, so only the colour differs
        p.presets.selectSlot (1);
        snapshot (p, sig, 1080, 680, outDir.getChildFile ("editor_slot_b.png"));
        check (p.presets.getActiveSlot() == 1, "editor opens and renders at two sizes and in slot B");
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}

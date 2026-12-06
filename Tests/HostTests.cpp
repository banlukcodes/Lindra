// Loads the installed Lindra AU and VST3 the same way a DAW does and checks that
// they behave: instantiation, latency, processing, parameters, state, editor.
//
//   LindraHostTests

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_audio_utils/juce_audio_utils.h>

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

/** Band energy around f0 (dB) using a simple band-pass biquad. */
double bandEnergyDb (const std::vector<float>& x, double fs, double f0, size_t skip)
{
    const double w0 = 2.0 * juce::MathConstants<double>::pi * f0 / fs, q = 8.0;
    const double alpha = std::sin (w0) / (2.0 * q), a0 = 1.0 + alpha;
    const double b0 = alpha / a0, b2 = -alpha / a0, a1 = -2.0 * std::cos (w0) / a0, a2 = (1.0 - alpha) / a0;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0, e = 0.0;

    for (size_t i = 0; i < x.size(); ++i)
    {
        const double y = b0 * x[i] + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = x[i]; y2 = y1; y1 = y;
        if (i >= skip) e += y * y;
    }

    return 10.0 * std::log10 (e + 1e-30);
}

void testInstance (juce::AudioPluginFormatManager& fm, const juce::PluginDescription& desc)
{
    const double fs = 48000.0;
    const int block = 512;
    juce::String error;
    auto plugin = fm.createPluginInstance (desc, fs, block, error);
    check (plugin != nullptr, desc.pluginFormatName + ": instantiated " + desc.name + (error.isNotEmpty() ? " (" + error + ")" : juce::String()));

    if (plugin == nullptr)
        return;

    plugin->setPlayConfigDetails (2, 2, fs, block);
    plugin->prepareToPlay (fs, block);
    const int latency = plugin->getLatencySamples();
    check (latency == 2048, desc.pluginFormatName + ": reports latency " + juce::String (latency) + " samples");
    check (plugin->getParameters().size() >= 39, desc.pluginFormatName + ": " + juce::String (plugin->getParameters().size()) + " parameters visible to the host");

    // Find depth and push it up a little
    for (auto* p : plugin->getParameters())
        if (p->getName (64) == "Depth")
            p->setValue (p->getValueForText ("12"));

    // Pink-ish noise with a strong resonance at 3 kHz
    juce::Random rng (3);
    const int total = (int) fs * 6;
    std::vector<float> in ((size_t) total), out ((size_t) total);
    double b0 = 0, b1 = 0, b2 = 0, r1 = 0, r2 = 0;
    const double rr = 0.996, th = 2.0 * juce::MathConstants<double>::pi * 3000.0 / fs;

    for (auto& s : in)
    {
        const double w = rng.nextFloat() * 2.0 - 1.0;
        b0 = 0.99765 * b0 + w * 0.0990460; b1 = 0.96300 * b1 + w * 0.2965164; b2 = 0.57000 * b2 + w * 1.0526913;
        const double pink = (b0 + b1 + b2 + w * 0.1848) * 0.03;
        const double y = pink * 0.02 + 2.0 * rr * std::cos (th) * r1 - rr * rr * r2;
        r2 = r1; r1 = y;
        s = (float) (pink + y);
    }

    // Like a DAW: the buffer holds every input channel the plug-in has (main + sidechain).
    const int numChannels = juce::jmax (plugin->getTotalNumInputChannels(), plugin->getTotalNumOutputChannels(), 2);
    juce::AudioBuffer<float> buffer (numChannels, block);
    juce::MidiBuffer midi;
    bool finite = true;

    for (int pos = 0; pos + block <= total; pos += block)
    {
        buffer.clear();

        for (int c = 0; c < 2; ++c)
            buffer.copyFrom (c, 0, in.data() + pos, block);

        plugin->processBlock (buffer, midi);

        for (int i = 0; i < block; ++i)
        {
            finite &= std::isfinite (buffer.getSample (0, i));
            out[(size_t) (pos + i)] = buffer.getSample (0, i);
        }
    }

    check (finite, desc.pluginFormatName + ": output is finite");

    // Compare the resonance band (latency compensated) with the input
    std::vector<float> aligned ((size_t) (total - latency));
    std::copy (out.begin() + latency, out.end(), aligned.begin());
    std::vector<float> ref (in.begin(), in.begin() + (total - latency));
    const double red = bandEnergyDb (ref, fs, 3000.0, (size_t) fs) - bandEnergyDb (aligned, fs, 3000.0, (size_t) fs);
    const double side = bandEnergyDb (ref, fs, 800.0, (size_t) fs) - bandEnergyDb (aligned, fs, 800.0, (size_t) fs);
    check (red > 3.0 && std::abs (side) < 1.0, desc.pluginFormatName + ": resonance at 3 kHz reduced " + juce::String (red, 1)
                                               + " dB, 800 Hz changed " + juce::String (side, 2) + " dB");

    // State round trip through the host interface
    juce::MemoryBlock state;
    plugin->getStateInformation (state);
    auto second = fm.createPluginInstance (desc, fs, block, error);

    if (second != nullptr)
    {
        second->setStateInformation (state.getData(), (int) state.getSize());
        bool same = true;
        for (int i = 0; i < plugin->getParameters().size(); ++i)
            same &= std::abs (plugin->getParameters()[i]->getValue() - second->getParameters()[i]->getValue()) < 1.0e-5f;
        check (same, desc.pluginFormatName + ": state restores in a new instance");
    }

    // Editor
    if (plugin->hasEditor())
    {
        std::unique_ptr<juce::AudioProcessorEditor> editor (plugin->createEditorIfNeeded());
        check (editor != nullptr && editor->getWidth() > 500, desc.pluginFormatName + ": editor opens ("
                                                              + juce::String (editor != nullptr ? editor->getWidth() : 0) + " x "
                                                              + juce::String (editor != nullptr ? editor->getHeight() : 0) + ")");
        editor.reset();
    }

    plugin->releaseResources();
}
} // namespace

int main()
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::AudioPluginFormatManager fm;
    juce::addDefaultFormatsToManager (fm);

    std::printf ("Lindra host tests\n\n");
    const auto home = juce::File::getSpecialLocation (juce::File::userHomeDirectory);

    for (auto* format : fm.getFormats())
    {
        juce::OwnedArray<juce::PluginDescription> found;
        const auto name = format->getName();

        if (name == "VST3")
            format->findAllTypesForFile (found, home.getChildFile ("Library/Audio/Plug-Ins/VST3/Lindra.vst3").getFullPathName());
        else if (name == "AudioUnit")
            format->findAllTypesForFile (found, "AudioUnit:Effects/aufx,Lndr,Lnda");
        else
            continue;

        check (! found.isEmpty(), name + ": plug-in found");

        for (auto* d : found)
        {
            check (d->manufacturerName == "Kompass", name + ": listed under the maker " + d->manufacturerName.quoted());
            testInstance (fm, *d);
        }

        std::printf ("\n");
    }

    std::printf ("%s (%d failure%s)\n", failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}

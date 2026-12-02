#include "Parameters.h"

namespace lindra::params
{
namespace
{
    using Float = juce::AudioParameterFloat;
    using Choice = juce::AudioParameterChoice;
    using Bool = juce::AudioParameterBool;
    using FloatAttr = juce::AudioParameterFloatAttributes;

    constexpr int version = 1;

    /** Logarithmic range. Values are rounded to `precision` so that a value always survives
        a round trip through the normalised 0..1 range exactly (hosts check this). */
    juce::NormalisableRange<float> logRange (float minValue, float maxValue, float precision = 0.01f)
    {
        auto snap = [precision] (float start, float end, float v)
        {
            return juce::jlimit (start, end, std::round (v / precision) * precision);
        };

        return { minValue, maxValue,
                 [snap] (float start, float end, float t)   { return snap (start, end, start * std::pow (end / start, t)); },
                 [] (float start, float end, float v)       { return std::log (v / start) / std::log (end / start); },
                 snap };
    }

    float parseNumber (const juce::String& text)
    {
        auto t = text.trim().toLowerCase();
        float scale = 1.0f;

        if (t.containsChar ('k'))       scale = 1000.0f;
        else if (t.endsWith ("ms"))     scale = 1.0f;
        else if (t.endsWith ("s"))      scale = 1000.0f;   // seconds -> ms

        return t.retainCharacters ("0123456789.-+").getFloatValue() * scale;
    }

    FloatAttr hzAttr()  { return FloatAttr().withLabel ("Hz").withStringFromValueFunction ([] (float v, int) { return formatHz (v); })
                                              .withValueFromStringFunction ([] (const juce::String& s) { return parseNumber (s); }); }
    FloatAttr msAttr()  { return FloatAttr().withLabel ("ms").withStringFromValueFunction ([] (float v, int) { return formatMs (v); })
                                              .withValueFromStringFunction ([] (const juce::String& s) { return parseNumber (s); }); }
    FloatAttr dbAttr (bool sign) { return FloatAttr().withLabel ("dB").withStringFromValueFunction ([sign] (float v, int) { return formatDb (v, sign); })
                                                       .withValueFromStringFunction ([] (const juce::String& s) { return s.retainCharacters ("0123456789.-+").getFloatValue(); }); }
    FloatAttr pctAttr() { return FloatAttr().withLabel ("%").withStringFromValueFunction ([] (float v, int) { return juce::String (juce::roundToInt (v)) + " %"; })
                                              .withValueFromStringFunction ([] (const juce::String& s) { return s.retainCharacters ("0123456789.-").getFloatValue(); }); }
}

juce::StringArray modeChoices()        { return { "Soft", "Hard" }; }
juce::StringArray stereoChoices()      { return { "Stereo Linked", "Left / Right", "Mid / Side", "Mid Only", "Side Only" }; }
juce::StringArray resolutionChoices()  { return { "Low Latency", "Normal", "High", "Max" }; }
juce::StringArray phaseChoices()       { return { "Minimum", "Linear" }; }
juce::StringArray slopeChoices()       { return { "6 dB/oct", "12 dB/oct", "24 dB/oct", "48 dB/oct" }; }
juce::StringArray bandTypeChoices()    { return { "Bell", "Low Shelf", "High Shelf" }; }

BandDefault bandDefault (int band)
{
    switch (band)
    {
        case 0:  return { BandType::LowShelf, 150.0f, 0.71f };
        case 1:  return { BandType::Bell, 500.0f, 1.0f };
        case 2:  return { BandType::Bell, 2500.0f, 1.0f };
        case 3:  return { BandType::HighShelf, 8000.0f, 0.71f };
        default: return { BandType::Bell, 1000.0f, 1.0f };
    }
}

juce::AudioProcessorValueTreeState::ParameterLayout createLayout()
{
    juce::AudioProcessorValueTreeState::ParameterLayout layout;
    auto id = [] (const juce::String& s) { return juce::ParameterID { s, version }; };

    auto depthRange = juce::NormalisableRange<float> (0.0f, 24.0f, 0.01f);
    depthRange.setSkewForCentre (7.0f);

    layout.add (std::make_unique<Float> (id (depth), "Depth", depthRange, 6.0f, dbAttr (false)));
    layout.add (std::make_unique<Float> (id (sharpness), "Sharpness", juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 50.0f, pctAttr()));
    layout.add (std::make_unique<Float> (id (selectivity), "Selectivity", juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 40.0f, pctAttr()));
    layout.add (std::make_unique<Float> (id (attack), "Attack", logRange (0.5f, 200.0f), 5.0f, msAttr()));
    layout.add (std::make_unique<Float> (id (release), "Release", logRange (5.0f, 2000.0f), 80.0f, msAttr()));
    layout.add (std::make_unique<Choice> (id (mode), "Mode", modeChoices(), 0));
    layout.add (std::make_unique<Float> (id (mix), "Mix", juce::NormalisableRange<float> (0.0f, 100.0f, 0.1f), 100.0f, pctAttr()));
    layout.add (std::make_unique<Float> (id (trim), "Trim", juce::NormalisableRange<float> (-12.0f, 12.0f, 0.01f), 0.0f, dbAttr (true)));
    layout.add (std::make_unique<Bool> (id (delta), "Delta", false));
    layout.add (std::make_unique<Bool> (id (bypass), "Bypass", false));
    layout.add (std::make_unique<Choice> (id (stereo), "Stereo Mode", stereoChoices(), 0));
    layout.add (std::make_unique<Bool> (id (sidechain), "External Sidechain", false));
    layout.add (std::make_unique<Choice> (id (resolution), "Resolution", resolutionChoices(), 1,
                                          juce::AudioParameterChoiceAttributes().withAutomatable (false)));
    layout.add (std::make_unique<Choice> (id (phase), "Phase", phaseChoices(), 0));

    layout.add (std::make_unique<Bool> (id (lowCutOn), "Low Cut On", false));
    layout.add (std::make_unique<Float> (id (lowCutFreq), "Low Cut Freq", logRange (10.0f, 2000.0f), 60.0f, hzAttr()));
    layout.add (std::make_unique<Choice> (id (lowCutSlope), "Low Cut Slope", slopeChoices(), 1));
    layout.add (std::make_unique<Float> (id (lowCutQ), "Low Cut Q", logRange (0.3f, 4.0f, 0.001f), CurveSettings::neutralQ,
                                         FloatAttr().withStringFromValueFunction ([] (float x, int) { return juce::String (x, 2); })));
    layout.add (std::make_unique<Bool> (id (highCutOn), "High Cut On", false));
    layout.add (std::make_unique<Float> (id (highCutFreq), "High Cut Freq", logRange (1000.0f, 22000.0f), 20000.0f, hzAttr()));
    layout.add (std::make_unique<Choice> (id (highCutSlope), "High Cut Slope", slopeChoices(), 1));
    layout.add (std::make_unique<Float> (id (highCutQ), "High Cut Q", logRange (0.3f, 4.0f, 0.001f), CurveSettings::neutralQ,
                                         FloatAttr().withStringFromValueFunction ([] (float x, int) { return juce::String (x, 2); })));

    for (int b = 0; b < CurveSettings::numBands; ++b)
    {
        const auto def = bandDefault (b);
        const auto name = "Band " + juce::String (b + 1) + " ";
        layout.add (std::make_unique<Bool> (id (bandId (b, "on")), name + "On", false));
        layout.add (std::make_unique<Choice> (id (bandId (b, "type")), name + "Type", bandTypeChoices(), (int) def.type));
        layout.add (std::make_unique<Float> (id (bandId (b, "freq")), name + "Freq", logRange (20.0f, 20000.0f), def.freq, hzAttr()));
        layout.add (std::make_unique<Float> (id (bandId (b, "gain")), name + "Sensitivity",
                                             juce::NormalisableRange<float> (-CurveSettings::maxBandDb, CurveSettings::maxBandDb, 0.01f), 0.0f, dbAttr (true)));
        layout.add (std::make_unique<Float> (id (bandId (b, "q")), name + "Q", logRange (0.1f, 10.0f, 0.001f), def.q,
                                             FloatAttr().withStringFromValueFunction ([] (float v, int) { return juce::String (v, 2); })));
    }

    return layout;
}

//==============================================================================
void Pointers::init (juce::AudioProcessorValueTreeState& s)
{
    auto get = [&s] (const juce::String& pid)
    {
        auto* p = s.getRawParameterValue (pid);
        jassert (p != nullptr);
        return p;
    };

    depth = get (params::depth);           sharpness = get (params::sharpness);
    selectivity = get (params::selectivity); attack = get (params::attack);
    release = get (params::release);       mode = get (params::mode);
    mix = get (params::mix);               trim = get (params::trim);
    delta = get (params::delta);           bypass = get (params::bypass);
    stereo = get (params::stereo);         sidechain = get (params::sidechain);
    resolution = get (params::resolution);
    phase = get (params::phase);
    lcOn = get (lowCutOn);  lcFreq = get (lowCutFreq);  lcSlope = get (lowCutSlope);  lcQ = get (lowCutQ);
    hcOn = get (highCutOn); hcFreq = get (highCutFreq); hcSlope = get (highCutSlope); hcQ = get (highCutQ);

    for (int b = 0; b < CurveSettings::numBands; ++b)
    {
        const auto bs = (size_t) b;
        bOn[bs] = get (bandId (b, "on"));
        bType[bs] = get (bandId (b, "type"));
        bFreq[bs] = get (bandId (b, "freq"));
        bGain[bs] = get (bandId (b, "gain"));
        bQ[bs] = get (bandId (b, "q"));
    }
}

CurveSettings Pointers::readCurve() const noexcept
{
    CurveSettings c;
    c.lowCutOn = lcOn->load() > 0.5f;
    c.lowCutFreq = lcFreq->load();
    c.lowCutSlope = juce::roundToInt (lcSlope->load());
    c.lowCutQ = lcQ->load();
    c.highCutOn = hcOn->load() > 0.5f;
    c.highCutFreq = hcFreq->load();
    c.highCutSlope = juce::roundToInt (hcSlope->load());
    c.highCutQ = hcQ->load();

    for (size_t b = 0; b < c.bands.size(); ++b)
    {
        auto& band = c.bands[b];
        band.enabled = bOn[b]->load() > 0.5f;
        band.type = (BandType) juce::jlimit (0, 2, juce::roundToInt (bType[b]->load()));
        band.freq = bFreq[b]->load();
        band.gainDb = bGain[b]->load();
        band.q = bQ[b]->load();
    }

    return c;
}

//==============================================================================
juce::String formatHz (float hz)
{
    if (hz >= 10000.0f) return juce::String (hz / 1000.0f, 1) + " kHz";
    if (hz >= 1000.0f)  return juce::String (hz / 1000.0f, 2) + " kHz";
    return juce::String (juce::roundToInt (hz)) + " Hz";
}

juce::String formatMs (float ms)
{
    if (ms >= 1000.0f) return juce::String (ms / 1000.0f, 2) + " s";
    if (ms < 10.0f)    return juce::String (ms, 1) + " ms";
    return juce::String (juce::roundToInt (ms)) + " ms";
}

juce::String formatDb (float db, bool withSign)
{
    const auto s = juce::String (std::abs (db) < 0.005f ? 0.0f : db, 1);
    return (withSign && db >= 0.005f ? "+" : "") + s + " dB";
}

juce::String noteName (float hz)
{
    if (hz <= 0.0f)
        return {};

    static const char* names[] = { "C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B" };
    const double midi = 69.0 + 12.0 * std::log2 ((double) hz / 440.0);
    const int nearest = (int) std::lround (midi);
    const int cents = (int) std::lround ((midi - nearest) * 100.0);
    const int octave = nearest / 12 - 1;
    auto s = juce::String (names[((nearest % 12) + 12) % 12]) + juce::String (octave);

    if (cents != 0)
        s << " " << (cents > 0 ? "+" : "") << cents << "c";

    return s;
}
} // namespace lindra::params

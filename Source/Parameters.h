#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "dsp/SensitivityCurve.h"

namespace lindra::params
{
inline constexpr const char* versionString = LINDRA_VERSION_STRING;   // from project() in CMakeLists.txt

// Main
inline constexpr const char* depth       = "depth";
inline constexpr const char* sharpness   = "sharpness";
inline constexpr const char* selectivity = "selectivity";
inline constexpr const char* attack      = "attack";
inline constexpr const char* release     = "release";
inline constexpr const char* mode        = "mode";
inline constexpr const char* mix         = "mix";
inline constexpr const char* trim        = "trim";
inline constexpr const char* delta       = "delta";
inline constexpr const char* bypass      = "bypass";
inline constexpr const char* stereo      = "stereo";
inline constexpr const char* sidechain   = "sidechain";
inline constexpr const char* resolution  = "resolution";
inline constexpr const char* phase       = "phase";

// Band section
inline constexpr const char* lowCutOn     = "lc_on";
inline constexpr const char* lowCutFreq   = "lc_freq";
inline constexpr const char* lowCutSlope  = "lc_slope";
inline constexpr const char* lowCutQ      = "lc_q";
inline constexpr const char* highCutOn    = "hc_on";
inline constexpr const char* highCutFreq  = "hc_freq";
inline constexpr const char* highCutSlope = "hc_slope";
inline constexpr const char* highCutQ     = "hc_q";

inline juce::String bandId (int band, const char* suffix)   { return "b" + juce::String (band + 1) + "_" + suffix; }

juce::AudioProcessorValueTreeState::ParameterLayout createLayout();

/** Choice lists, shared by the parameters and the GUI. */
juce::StringArray modeChoices();
juce::StringArray stereoChoices();
juce::StringArray resolutionChoices();
juce::StringArray phaseChoices();
juce::StringArray slopeChoices();
juce::StringArray bandTypeChoices();

/** Default frequencies/types of the four bands. */
struct BandDefault { BandType type; float freq; float q; };
BandDefault bandDefault (int band);

/** Fast, allocation-free access to the raw parameter values from the audio thread. */
struct Pointers
{
    void init (juce::AudioProcessorValueTreeState& state);
    CurveSettings readCurve() const noexcept;

    std::atomic<float>* depth = nullptr;
    std::atomic<float>* sharpness = nullptr;
    std::atomic<float>* selectivity = nullptr;
    std::atomic<float>* attack = nullptr;
    std::atomic<float>* release = nullptr;
    std::atomic<float>* mode = nullptr;
    std::atomic<float>* mix = nullptr;
    std::atomic<float>* trim = nullptr;
    std::atomic<float>* delta = nullptr;
    std::atomic<float>* bypass = nullptr;
    std::atomic<float>* stereo = nullptr;
    std::atomic<float>* sidechain = nullptr;
    std::atomic<float>* resolution = nullptr;
    std::atomic<float>* phase = nullptr;
    std::atomic<float>* lcOn = nullptr;
    std::atomic<float>* lcFreq = nullptr;
    std::atomic<float>* lcSlope = nullptr;
    std::atomic<float>* lcQ = nullptr;
    std::atomic<float>* hcOn = nullptr;
    std::atomic<float>* hcFreq = nullptr;
    std::atomic<float>* hcSlope = nullptr;
    std::atomic<float>* hcQ = nullptr;
    std::array<std::atomic<float>*, CurveSettings::numBands> bOn {}, bType {}, bFreq {}, bGain {}, bQ {};
};

// Formatting helpers (also used by the GUI)
juce::String formatHz (float hz);
juce::String formatMs (float ms);
juce::String formatDb (float db, bool withSign);
juce::String noteName (float hz);
} // namespace lindra::params

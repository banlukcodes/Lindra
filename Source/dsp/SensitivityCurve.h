#pragma once

#include <array>

namespace lindra
{
/** Exact float comparison without tripping -Wfloat-equal (used to detect changed settings). */
constexpr bool sameValue (float a, float b) noexcept   { return ! (a < b) && ! (a > b); }

enum class BandType { Bell = 0, LowShelf, HighShelf };

/** One band of the sensitivity curve ("where should Lindra listen harder or softer"). */
struct BandSettings
{
    bool enabled = false;   // bands are created by clicking in the display
    BandType type = BandType::Bell;
    float freq = 1000.0f;
    float gainDb = 0.0f;   // + = more processing, - = less
    float q = 1.0f;

    bool operator== (const BandSettings& o) const noexcept
    {
        return enabled == o.enabled && type == o.type && sameValue (freq, o.freq)
            && sameValue (gainDb, o.gainDb) && sameValue (q, o.q);
    }
};

struct CurveSettings
{
    static constexpr int numBands = 8;
    static constexpr float maxBandDb = 48.0f;

    static constexpr float neutralQ = 0.70710678f;   // Butterworth: no resonance at the corner

    bool lowCutOn = false;
    float lowCutFreq = 60.0f;
    int lowCutSlope = 1;          // 0 = 6, 1 = 12, 2 = 24, 3 = 48 dB/oct
    float lowCutQ = neutralQ;
    bool highCutOn = false;
    float highCutFreq = 20000.0f;
    int highCutSlope = 1;
    float highCutQ = neutralQ;
    std::array<BandSettings, numBands> bands {};

    bool operator== (const CurveSettings& o) const noexcept
    {
        return lowCutOn == o.lowCutOn && sameValue (lowCutFreq, o.lowCutFreq) && lowCutSlope == o.lowCutSlope
            && sameValue (lowCutQ, o.lowCutQ)
            && highCutOn == o.highCutOn && sameValue (highCutFreq, o.highCutFreq) && highCutSlope == o.highCutSlope
            && sameValue (highCutQ, o.highCutQ)
            && bands == o.bands;
    }
};

/** Gain (dB) of one band at frequency hz (analogue prototype magnitude). */
float bandGainDb (const BandSettings& band, float hz) noexcept;

/** Magnitude of a low cut (isHighCut == false) or high cut at frequency hz, including its
    resonance at the corner: the value at the cutoff equals q (0.707 = the usual -3 dB). */
float cutWeight (bool enabled, float cutoffHz, int slopeIndex, float q, bool isHighCut, float hz) noexcept;

/** Sum of all bands in dB at frequency hz. */
float totalOffsetDb (const CurveSettings& curve, float hz) noexcept;

/** The whole curve in dB, exactly as drawn: bands plus low and high cut. */
float curveDb (const CurveSettings& curve, float hz) noexcept;

/** Fills the threshold offset (dB) and processing weight (0..1) for n frequencies.
    What you see is what you get: both come from curveDb(). */
void computeCurve (const CurveSettings& curve, const float* freqs, int n, float* offsetDb, float* weight) noexcept;
} // namespace lindra

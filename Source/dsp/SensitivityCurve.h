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
    bool enabled = true;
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
    static constexpr int numBands = 4;

    bool lowCutOn = true;
    float lowCutFreq = 60.0f;
    int lowCutSlope = 1;          // 0 = 6, 1 = 12, 2 = 24, 3 = 48 dB/oct
    bool highCutOn = false;
    float highCutFreq = 20000.0f;
    int highCutSlope = 1;
    std::array<BandSettings, numBands> bands {};

    bool operator== (const CurveSettings& o) const noexcept
    {
        return lowCutOn == o.lowCutOn && sameValue (lowCutFreq, o.lowCutFreq) && lowCutSlope == o.lowCutSlope
            && highCutOn == o.highCutOn && sameValue (highCutFreq, o.highCutFreq) && highCutSlope == o.highCutSlope
            && bands == o.bands;
    }
};

/** Gain (dB) of one band at frequency hz (analogue prototype magnitude). */
float bandGainDb (const BandSettings& band, float hz) noexcept;

/** 0..1 weight of a low cut (isHighCut == false) or high cut at frequency hz. */
float cutWeight (bool enabled, float cutoffHz, int slopeIndex, bool isHighCut, float hz) noexcept;

/** Sum of all bands in dB at frequency hz. */
float totalOffsetDb (const CurveSettings& curve, float hz) noexcept;

/** Fills the threshold offset (dB) and processing weight (0..1) for n frequencies. */
void computeCurve (const CurveSettings& curve, const float* freqs, int n, float* offsetDb, float* weight) noexcept;
} // namespace lindra

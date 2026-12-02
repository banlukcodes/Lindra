#include "SensitivityCurve.h"

#include <algorithm>
#include <cmath>
#include <complex>

namespace lindra
{
float bandGainDb (const BandSettings& b, float hz) noexcept
{
    if (! b.enabled || std::abs (b.gainDb) < 1.0e-4f || b.freq <= 0.0f || hz <= 0.0f)
        return 0.0f;

    using C = std::complex<double>;
    const double u = (double) hz / (double) b.freq;
    const double q = std::max (0.05, (double) b.q);
    const double A = std::pow (10.0, (double) b.gainDb / 40.0);
    const C s (0.0, u);
    C h;

    switch (b.type)
    {
        case BandType::Bell:
            h = (s * s + s * (A / q) + 1.0) / (s * s + s / (A * q) + 1.0);
            break;

        case BandType::LowShelf:
        {
            const double sa = std::sqrt (A);
            h = A * (s * s + s * (sa / q) + A) / (A * s * s + s * (sa / q) + 1.0);
            break;
        }

        case BandType::HighShelf:
        {
            const double sa = std::sqrt (A);
            h = A * (A * s * s + s * (sa / q) + 1.0) / (s * s + s * (sa / q) + A);
            break;
        }
    }

    return (float) (20.0 * std::log10 (std::max (1.0e-12, std::abs (h))));
}

float cutWeight (bool enabled, float cutoffHz, int slopeIndex, float q, bool isHighCut, float hz) noexcept
{
    if (! enabled || cutoffHz <= 0.0f || hz <= 0.0f)
        return 1.0f;

    static constexpr int orders[] = { 1, 2, 4, 8 };
    const int order = orders[std::clamp (slopeIndex, 0, 3)];
    const double u = isHighCut ? (double) cutoffHz / (double) hz : (double) hz / (double) cutoffHz;
    const double u2n = std::pow (u, 2.0 * order);
    double w = std::sqrt (u2n / (1.0 + u2n));

    // Resonance at the corner, like the Q of a cut filter in an EQ: the ratio between a
    // resonant and a Butterworth second-order section (1 far from the corner, q / 0.707 at it).
    const double Q = std::clamp ((double) q, 0.1, 10.0);

    if (std::abs (Q - (double) CurveSettings::neutralQ) > 1.0e-4)
    {
        const double a = 1.0 - u * u;
        const double num = a * a + 2.0 * u * u;
        const double den = a * a + (u / Q) * (u / Q);
        w *= std::sqrt (num / std::max (den, 1.0e-12));
    }

    return (float) w;
}

float totalOffsetDb (const CurveSettings& curve, float hz) noexcept
{
    float sum = 0.0f;

    for (const auto& b : curve.bands)
        sum += bandGainDb (b, hz);

    return std::clamp (sum, -CurveSettings::maxBandDb, CurveSettings::maxBandDb);
}

float curveDb (const CurveSettings& curve, float hz) noexcept
{
    const float cut = cutWeight (curve.lowCutOn, curve.lowCutFreq, curve.lowCutSlope, curve.lowCutQ, false, hz)
                    * cutWeight (curve.highCutOn, curve.highCutFreq, curve.highCutSlope, curve.highCutQ, true, hz);
    return totalOffsetDb (curve, hz) + 20.0f * std::log10 (std::max (cut, 1.0e-6f));
}

void computeCurve (const CurveSettings& curve, const float* freqs, int n, float* offsetDb, float* weight) noexcept
{
    for (int i = 0; i < n; ++i)
    {
        // Above 0 dB the curve lowers the threshold (Lindra listens harder there). Below 0 dB it
        // raises the threshold and also scales the amount, so -12 dB really leaves a region mostly
        // alone and the outside of a low/high cut is not processed at all.
        const float total = curveDb (curve, freqs[i]);
        offsetDb[i] = std::clamp (total, -CurveSettings::maxBandDb, CurveSettings::maxBandDb);
        weight[i] = total < 0.0f ? std::pow (10.0f, std::max (total, -120.0f) / 20.0f) : 1.0f;
    }
}
} // namespace lindra

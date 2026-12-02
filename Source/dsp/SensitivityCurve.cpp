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

float cutWeight (bool enabled, float cutoffHz, int slopeIndex, bool isHighCut, float hz) noexcept
{
    if (! enabled || cutoffHz <= 0.0f || hz <= 0.0f)
        return 1.0f;

    static constexpr int orders[] = { 1, 2, 4, 8 };
    const int order = orders[std::clamp (slopeIndex, 0, 3)];
    const double u = isHighCut ? (double) cutoffHz / (double) hz : (double) hz / (double) cutoffHz;
    const double u2n = std::pow (u, 2.0 * order);
    return (float) std::sqrt (u2n / (1.0 + u2n));
}

float totalOffsetDb (const CurveSettings& curve, float hz) noexcept
{
    float sum = 0.0f;

    for (const auto& b : curve.bands)
        sum += bandGainDb (b, hz);

    return std::clamp (sum, -24.0f, 24.0f);
}

void computeCurve (const CurveSettings& curve, const float* freqs, int n, float* offsetDb, float* weight) noexcept
{
    for (int i = 0; i < n; ++i)
    {
        const float f = freqs[i];
        const float offset = totalOffsetDb (curve, f);
        float w = cutWeight (curve.lowCutOn, curve.lowCutFreq, curve.lowCutSlope, false, f)
                * cutWeight (curve.highCutOn, curve.highCutFreq, curve.highCutSlope, true, f);

        // Negative sensitivity both raises the threshold (via the offset) and scales
        // the amount, so a band at -12 dB really does leave that region mostly alone.
        if (offset < 0.0f)
            w *= std::pow (10.0f, offset / 20.0f);

        offsetDb[i] = offset;
        weight[i] = w;
    }
}
} // namespace lindra

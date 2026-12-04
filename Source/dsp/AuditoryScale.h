#pragma once

#include <algorithm>
#include <cmath>

namespace lindra::auditory
{
/** The auditory frequency scale of Glasberg & Moore (1990), "Derivation of auditory
    filter shapes from notched-noise data", Hearing Research 47, 103-138.

    erbHz (f) is the equivalent rectangular bandwidth of the ear's own filter centred
    at f: about 35 Hz at 100 Hz, 133 Hz at 1 kHz and 890 Hz at 8 kHz.
    The ERB-number scale (unit: Cam) counts how many ERBs lie below a frequency, so
    equal steps in Cam are equal steps along the basilar membrane. */
inline double erbHz (double hz) noexcept        { return 24.7 * (4.37 * hz / 1000.0 + 1.0); }
inline double camFromHz (double hz) noexcept    { return 21.4 * std::log10 (4.37 * std::max (0.0, hz) / 1000.0 + 1.0); }
inline double hzFromCam (double cam) noexcept   { return (std::pow (10.0, cam / 21.4) - 1.0) * 1000.0 / 4.37; }

/** The frequency at which the auditory filter is `bandwidthHz` wide (0 if it is wider everywhere). */
inline double hzWhereErbIs (double bandwidthHz) noexcept
{
    return std::max (0.0, (bandwidthHz / 24.7 - 1.0) * 1000.0 / 4.37);
}

/** Smooth step on the ERB-number scale: 0 below centreHz - halfWidthCam, 1 above
    centreHz + halfWidthCam, a raised cosine in between. */
inline double camStep (double hz, double centreHz, double halfWidthCam) noexcept
{
    const double x = (camFromHz (hz) - camFromHz (centreHz)) / (2.0 * halfWidthCam) + 0.5;

    if (x <= 0.0) return 0.0;
    if (x >= 1.0) return 1.0;
    return 0.5 - 0.5 * std::cos (x * 3.14159265358979323846);
}

//==============================================================================
/** Excitation patterns (Moore & Glasberg 1983, 1987): how much power the auditory filter
    centred at each point of a frequency grid passes.

    The filters are the roex(p) shape of Glasberg & Moore (1990), W(g) = (1 + p g) e^(-p g)
    with g = |f - fc| / fc and p = 4 fc / ERB(fc). On the Cam scale that is the same shape
    at every frequency: W(dz) = (1 + 4 |dz|) e^(-4 |dz|). The filters' shape at a moderate
    level is used (a plug-in does not know the playback level).

    W(dz) is, up to a factor 4, the convolution of two Laplace kernels e^(-4 |dz|). Each
    Laplace kernel is a forward plus a backward one-pole pass along the grid, exact on an
    uneven grid. Between the two passes each point is weighted with its Cam width (the
    integral). Cost: four passes over the grid. */
constexpr double roexSlopePerCam = 4.0;

/** Per point of a grid of increasing frequencies: the decay of the Laplace kernel from the
    previous point and the point's Cam width. */
inline void prepareExcitation (const float* hz, int n, float* decay, float* width) noexcept
{
    for (int i = 0; i < n; ++i)
    {
        const double z = camFromHz (hz[i]);
        const double zPrev = i > 0 ? camFromHz (hz[i - 1]) : z;
        const double zNext = i + 1 < n ? camFromHz (hz[i + 1]) : z;
        decay[i] = i > 0 ? (float) std::exp (-roexSlopePerCam * (z - zPrev)) : 0.0f;
        width[i] = (float) (0.5 * (zNext - zPrev));
    }
}

/** out[i] = sum over j of power[j] W(cam[i] - cam[j]) / 4 (approximately; power is the
    power in each grid cell). fwd and mid are work buffers of n floats. */
inline void excitationPattern (const float* power, const float* decay, const float* width, int n,
                               float* out, float* fwd, float* mid) noexcept
{
    auto laplace = [n, decay, fwd] (const float* x, float* y)
    {
        float acc = 0.0f;

        for (int i = 0; i < n; ++i)
        {
            acc = x[i] + (i > 0 ? decay[i] * acc : 0.0f);
            fwd[i] = acc;
        }

        acc = 0.0f;

        for (int i = n - 1; i >= 0; --i)
        {
            acc = x[i] + (i + 1 < n ? decay[i + 1] * acc : 0.0f);
            y[i] = fwd[i] + acc - x[i];
        }
    };

    laplace (power, mid);

    for (int i = 0; i < n; ++i)
        mid[i] *= width[i];

    laplace (mid, out);
}
} // namespace lindra::auditory

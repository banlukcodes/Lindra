#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace lindra
{
/** Allocation-free smoothing helpers for curves on the log-frequency grid.

    Edges are handled with zero padding plus renormalisation, so a smoothed
    curve never droops towards zero at the ends of the grid. */
class GridSmoother
{
public:
    void prepare (int maxPoints)
    {
        const auto n = (size_t) std::max (1, maxPoints);
        prefix.assign (n + 1, 0.0);
        tmpA.assign (n, 0.0);
        tmpB.assign (n, 0.0);
        work.assign (n, 0.0);
        workOut.assign (n, 0.0);
        ones.assign (n, 1.0);
        norm.assign (n, 1.0);
        kernel.assign ((size_t) (2 * maxDirectRadius + 1), 0.0f);
        kernelPrefix.assign ((size_t) (2 * maxDirectRadius + 2), 0.0f);
        cachedSigma = -1.0;
        cachedNormRadius = -1;
        cachedNormSize = -1;
    }

    /** Radius of one box so that three cascaded boxes have the given standard deviation. */
    static int boxRadiusForSigma (double sigma) noexcept
    {
        return std::max (1, (int) std::lround ((std::sqrt (4.0 * sigma * sigma + 1.0) - 1.0) * 0.5));
    }

    /** out[i] = sum of in[j] for |i - j| <= r (zero outside). in and out may alias. */
    void boxSum (const double* in, double* out, int n, int r) noexcept
    {
        double* p = prefix.data();
        p[0] = 0.0;

        for (int j = 0; j < n; ++j)
            p[j + 1] = p[j] + in[j];

        for (int i = 0; i < n; ++i)
            out[i] = p[std::min (n, i + r + 1)] - p[std::max (0, i - r)];
    }

    /** Three cascaded box sums: an unnormalised, nearly Gaussian window. */
    void tripleBoxSum (const double* in, double* out, int n, int r) noexcept
    {
        boxSum (in, tmpA.data(), n, r);
        boxSum (tmpA.data(), tmpB.data(), n, r);
        boxSum (tmpB.data(), out, n, r);
    }

    /** Normalised Gaussian smoothing with standard deviation sigma (in grid points).
        in and out must not alias. */
    void gaussian (const float* in, float* out, int n, double sigma) noexcept
    {
        if (sigma < 0.35)
        {
            std::copy (in, in + n, out);
            return;
        }

        if (sigma <= 3.0)
        {
            direct (in, out, n, sigma);
            return;
        }

        const int r = boxRadiusForSigma (sigma);

        if (r != cachedNormRadius || n != cachedNormSize)
        {
            tripleBoxSum (ones.data(), norm.data(), n, r);
            cachedNormRadius = r;
            cachedNormSize = n;
        }

        for (int i = 0; i < n; ++i)
            work[(size_t) i] = (double) in[i];

        tripleBoxSum (work.data(), workOut.data(), n, r);

        for (int i = 0; i < n; ++i)
            out[i] = (float) (workOut[(size_t) i] / norm[(size_t) i]);
    }

private:
    static constexpr int maxDirectRadius = 12;

    void direct (const float* in, float* out, int n, double sigma) noexcept
    {
        const int R = std::min (maxDirectRadius, (int) std::ceil (3.0 * sigma));

        if (std::abs (sigma - cachedSigma) > 1.0e-12)
        {
            const double inv = 1.0 / (2.0 * sigma * sigma);
            kernelPrefix[0] = 0.0f;

            for (int t = -R; t <= R; ++t)
            {
                kernel[(size_t) (t + R)] = (float) std::exp (-(double) (t * t) * inv);
                kernelPrefix[(size_t) (t + R + 1)] = kernelPrefix[(size_t) (t + R)] + kernel[(size_t) (t + R)];
            }

            cachedSigma = sigma;
            cachedRadius = R;
        }

        const int Rc = cachedRadius;
        const float* k = kernel.data();
        const float* kp = kernelPrefix.data();

        for (int i = 0; i < n; ++i)
        {
            const int tlo = std::max (-Rc, -i);
            const int thi = std::min (Rc, n - 1 - i);
            float s = 0.0f;

            for (int t = tlo; t <= thi; ++t)
                s += k[t + Rc] * in[i + t];

            out[i] = s / (kp[thi + Rc + 1] - kp[tlo + Rc]);
        }
    }

    std::vector<double> prefix, tmpA, tmpB, work, workOut, ones, norm;
    std::vector<float> kernel, kernelPrefix;
    double cachedSigma = -1.0;
    int cachedRadius = 0, cachedNormRadius = -1, cachedNormSize = -1;
};
} // namespace lindra

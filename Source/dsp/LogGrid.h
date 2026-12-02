#pragma once

#include <algorithm>
#include <cmath>
#include <vector>

namespace lindra
{
/** Logarithmic frequency grid. Detection, smoothing, the reduction curve and the
    analyser all live on this grid, so every operation has a constant width in
    octaves regardless of the FFT size or the sample rate. */
struct LogGrid
{
    static constexpr int pointsPerOctave = 64;
    static constexpr int maxSize = 720;

    float fLo = 20.0f;
    float fHi = 20000.0f;
    int size = 0;
    std::vector<float> freq;

    void build (double sampleRate)
    {
        fLo = 20.0f;
        fHi = (float) std::min (22000.0, 0.47 * sampleRate);
        size = std::min (maxSize, (int) std::floor (std::log2 (fHi / fLo) * (float) pointsPerOctave) + 1);
        freq.resize ((size_t) size);

        for (int i = 0; i < size; ++i)
            freq[(size_t) i] = freqForIndex ((float) i);
    }

    float freqForIndex (float index) const noexcept   { return fLo * std::exp2 (index / (float) pointsPerOctave); }
    float indexForFreq (float hz) const noexcept      { return std::log2 (hz / fLo) * (float) pointsPerOctave; }
};
} // namespace lindra

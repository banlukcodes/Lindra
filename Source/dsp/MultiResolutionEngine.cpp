#include "MultiResolutionEngine.h"

#include "AuditoryScale.h"

#include <algorithm>
#include <cmath>

namespace lindra
{
namespace
{
    inline float dbToGain (float db) noexcept     { return std::exp (db * 0.11512925464970229f); }
    inline float powerToDb (float p) noexcept     { return 10.0f * std::log10 (std::max (p, 1.0e-30f)); }
}

//==============================================================================
MultiResolutionEngine::Layout MultiResolutionEngine::layoutFor (Resolution res, double fs) noexcept
{
    fs = fs > 0.0 ? fs : 48000.0;

    Layout l;
    const int n0 = SpectralEngine::fftSizeFor (res, fs);
    const int nNormal = SpectralEngine::fftSizeFor (Resolution::Normal, fs);
    const int hop0 = n0 / SpectralEngine::defaultOverlap;

    l.fftSize[0] = n0;
    l.overlap[0] = SpectralEngine::defaultOverlap;
    l.crossoverHz[0] = 0.0;
    l.numLayers = 1;

    // A hand-over needs room on the analysis grid (20 Hz .. min (22 kHz, 0.47 fs)).
    const double halfWidth = SpectralEngine::crossoverHalfWidthCam;
    const double lowest = auditory::hzFromCam (auditory::camFromHz (25.0) + halfWidth);
    const double highest = auditory::hzFromCam (auditory::camFromHz (std::min (22000.0, 0.47 * fs)) - halfWidth);
    double previousCam = -1.0e9;

    for (int k = 1; k < maxLayers; ++k)
    {
        const int n = n0 >> k;

        // Where the auditory filter is twice as wide as the Normal-mode layer's
        // resolution: the equivalent noise bandwidth of a Hann window is 1.5 bins.
        const double enbwHz = 1.5 * fs / (double) (nNormal >> k);
        const double hz = auditory::hzWhereErbIs (2.0 * enbwHz);
        const double cam = auditory::camFromHz (hz);

        if (hz < lowest || hz > highest || n < 64 || cam - previousCam < 2.0 * halfWidth)
            continue;

        // Hop: never longer than layer 0's (gains follow at least as fast) and at most
        // a quarter window, the least overlap that keeps Hann x Hann resynthesis smooth.
        const int hop = std::min (hop0, n / 4);
        const int i = l.numLayers++;
        l.fftSize[(size_t) i] = n;
        l.overlap[(size_t) i] = n / hop;
        l.crossoverHz[(size_t) i] = hz;
        previousCam = cam;
    }

    return l;
}

//==============================================================================
void MultiResolutionEngine::prepare (double newSampleRate, Resolution newResolution, int numMainChannels)
{
    prepared = false;
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    resolution = newResolution;
    numChannels = std::clamp (numMainChannels, 1, maxChannels);
    layout = layoutFor (resolution, sampleRate);

    const int L = layout.numLayers;
    const int n0 = layout.fftSize[0];

    for (int i = 0; i < L; ++i)
    {
        const auto is = (size_t) i;
        SpectralEngine::Layer setup;
        setup.fftSize = layout.fftSize[is];
        setup.overlap = layout.overlap[is];
        setup.bandLoHz = layout.crossoverHz[is];
        setup.bandHiHz = i + 1 < L ? layout.crossoverHz[is + 1] : 0.0;
        setup.referenceFftSize = n0;
        setup.ownAnalyzer = false;
        setup.analyzerSpectrum = i == 0;     // the display shows layer 0's input spectrum
        layers[is].prepare (sampleRate, resolution, numChannels, setup);
    }

    for (int i = 0; i < maxLayers; ++i)
        for (auto& d : delayLine[(size_t) i])
            d.assign (i > 0 && i < L ? (size_t) (n0 - layout.fftSize[(size_t) i]) : 0, 0.0f);

    for (int c = 0; c < maxChannels; ++c)
    {
        const auto cs = (size_t) c;
        layerIo[cs].assign ((size_t) blockSize, 0.0f);
        layerDry[cs].assign ((size_t) blockSize, 0.0f);
        removed[cs].assign ((size_t) blockSize, 0.0f);
    }

    const auto& grid = getGrid();
    const auto M = (size_t) grid.size;

    for (int i = 0; i < maxLayers; ++i)
    {
        auto& w = gridWeight[(size_t) i];
        w.assign (M, 0.0f);

        if (i < L)
        {
            const double lo = layout.crossoverHz[(size_t) i];
            const double hi = i + 1 < L ? layout.crossoverHz[(size_t) i + 1] : 0.0;

            for (size_t j = 0; j < M; ++j)
                w[j] = (float) SpectralEngine::crossoverWeight ((double) grid.freq[j], lo, hi);
        }
    }

    sensWeight.assign (M, 1.0f);
    mergedReduction.assign (M, 0.0f);

    // Publish at about 60 Hz, counted in layer 0's frames (like a single engine).
    analyzerEvery = std::max (1, (int) std::lround (sampleRate / (double) (n0 / SpectralEngine::defaultOverlap) / 60.0));

    reset();
    prepared = true;
}

void MultiResolutionEngine::reset() noexcept
{
    for (int i = 0; i < layout.numLayers; ++i)
        layers[(size_t) i].reset();

    for (auto& perLayer : delayLine)
        for (auto& d : perLayer)
            std::fill (d.begin(), d.end(), 0.0f);

    delayPos.fill (0);
}

void MultiResolutionEngine::setParams (const EngineParams& p) noexcept
{
    for (int i = 0; i < layout.numLayers; ++i)
        layers[(size_t) i].setParams (p);
}

void MultiResolutionEngine::setSensitivity (const float* offsetDb, const float* weight, int numPoints) noexcept
{
    for (int i = 0; i < layout.numLayers; ++i)
        layers[(size_t) i].setSensitivity (offsetDb, weight, numPoints);

    const int n = std::min (numPoints, (int) sensWeight.size());
    std::copy (weight, weight + n, sensWeight.begin());
}

//==============================================================================
void MultiResolutionEngine::process (float* const* io, int numIoChannels,
                                     const float* const* key, int numKeyChannels,
                                     float* const* dryOut, int numSamples) noexcept
{
    const int nCh = std::min (numIoChannels, numChannels);

    if (! prepared || nCh <= 0)
        return;

    const int L = layout.numLayers;
    const int nKey = key != nullptr ? std::clamp (numKeyChannels, 0, maxChannels) : 0;

    for (int pos = 0; pos < numSamples; pos += blockSize)
    {
        const int n = std::min (blockSize, numSamples - pos);
        const float* keyBlock[maxChannels] = { nullptr, nullptr };

        for (int c = 0; c < nKey; ++c)
            keyBlock[c] = key[c] + pos;

        for (int c = 0; c < nCh; ++c)
            std::fill_n (removed[(size_t) c].data(), n, 0.0f);

        // ---- the shorter layers: each gets a copy of the input --------------------
        for (int i = 1; i < L; ++i)
        {
            const auto is = (size_t) i;
            float* lio[maxChannels] = { layerIo[0].data(), layerIo[1].data() };
            float* ldry[maxChannels] = { layerDry[0].data(), layerDry[1].data() };

            for (int c = 0; c < nCh; ++c)
                std::copy_n (io[c] + pos, n, lio[c]);

            layers[is].process (lio, nCh, nKey > 0 ? keyBlock : nullptr, nKey, ldry, n);

            // What this layer removes, delayed to line up with layer 0.
            const int D = (int) delayLine[is][0].size();
            const int start = delayPos[is];

            for (int c = 0; c < nCh; ++c)
            {
                float* d = delayLine[is][(size_t) c].data();
                float* acc = removed[(size_t) c].data();
                const float* wet = lio[c];
                const float* dry = ldry[c];
                int p = start;

                for (int s = 0; s < n; ++s)
                {
                    acc[s] += d[p];
                    d[p] = dry[s] - wet[s];

                    if (++p == D)
                        p = 0;
                }
            }

            delayPos[is] = (start + n) % D;
        }

        // ---- layer 0 works in place, then the other layers' share is taken out ----
        float* io0[maxChannels] = { io[0] + pos, nCh > 1 ? io[1] + pos : nullptr };
        float* dry0[maxChannels] = { dryOut[0] + pos, nCh > 1 ? dryOut[1] + pos : nullptr };
        layers[0].process (io0, nCh, nKey > 0 ? keyBlock : nullptr, nKey, dry0, n);

        if (L > 1)
        {
            for (int c = 0; c < nCh; ++c)
            {
                float* y = io0[c];
                const float* r = removed[(size_t) c].data();

                for (int s = 0; s < n; ++s)
                    y[s] -= r[s];
            }
        }

        if (layers[0].getAnalyzerData().frames >= analyzerEvery)
            publishAnalyzer();
    }
}

//==============================================================================
void MultiResolutionEngine::publishAnalyzer() noexcept
{
    const auto& grid = getGrid();
    const int M = std::min (grid.size, AnalyzerFrame::maxPoints);
    float* red = mergedReduction.data();
    std::fill (mergedReduction.begin(), mergedReduction.end(), 0.0f);

    // Each layer's average reduction since the last frame, weighted by its share.
    for (int i = 0; i < layout.numLayers; ++i)
    {
        const auto d = layers[(size_t) i].getAnalyzerData();

        if (d.frames <= 0)
            continue;

        const float inv = 1.0f / (float) d.frames;
        const float* w = gridWeight[(size_t) i].data();

        for (int j = std::max (0, d.first); j <= std::min (M - 1, d.last); ++j)
            red[j] += w[j] * d.reductionSum[j] * inv;
    }

    const auto input = layers[0].getAnalyzerData();
    auto& f = analyzer.beginWrite();
    f.numPoints = M;
    f.fLo = grid.fLo;
    f.pointsPerOctave = LogGrid::pointsPerOctave;
    f.fftSize = layout.fftSize[0];
    f.sampleRate = sampleRate;

    float maxRed = 0.0f;
    double sumRed = 0.0, sumW = 0.0;

    for (int j = 0; j < M; ++j)
    {
        const auto js = (size_t) j;
        const float pin = input.inputPower[j];
        const float g = dbToGain (-red[j]);
        f.inputDb[js] = powerToDb (pin) + input.calibrationDb;
        f.outputDb[js] = powerToDb (pin * g * g) + input.calibrationDb;
        f.reductionDb[js] = red[j];
        maxRed = std::max (maxRed, red[j]);
        sumRed += (double) (red[j] * sensWeight[js]);
        sumW += (double) sensWeight[js];
    }

    f.maxReductionDb = maxRed;
    f.averageReductionDb = sumW > 0.0 ? (float) (sumRed / sumW) : 0.0f;
    analyzer.endWrite();

    for (int i = 0; i < layout.numLayers; ++i)
        layers[(size_t) i].clearAnalyzerData();
}
} // namespace lindra

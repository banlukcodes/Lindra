#include "SpectralEngine.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace lindra
{
namespace
{
    constexpr float dbToGainFactor = 0.11512925464970229f; // ln(10) / 20

    inline float dbToGain (float db) noexcept     { return std::exp (db * dbToGainFactor); }
    inline float powerToDb (float p) noexcept     { return 10.0f * std::log10 (std::max (p, 1.0e-30f)); }

    /** All the voicing constants of the detector in one place. */
    struct Tuning
    {
        float thresholdMinDb = -1.0f;   // threshold above the envelope at selectivity 0 %
        float thresholdMaxDb = 7.0f;    // ... and at selectivity 100 %
        float kneeSoftDb = 4.0f;
        float kneeHardDb = 2.0f;
        float refSoftDb = 3.0f;         // excess (above threshold) that Depth fully removes
        float refHardDb = 2.0f;
        float overshoot = 1.6f;         // a cut never goes deeper than this times the excess
                                        // above the envelope: Lindra smooths, it doesn't carve holes
        float noiseK = 0.6f;            // multiplier on the expected random fluctuation (dB)
        float fineMaxOct = 1.0f;        // detection width at sharpness 0 %
        float fineMinOct = 1.0f / 24.0f;// ... and at sharpness 100 %
        float coarseFactor = 5.0f;      // envelope window relative to the detection width
        float coarseMinOct = 0.6f;
        float coarseMaxOct = 3.0f;
        float redSmoothSoft = 0.8f;     // smoothing of the reduction curve (relative to detection width)
        float redSmoothHard = 0.45f;
        float detTimeMs = 3.0f;         // light temporal smoothing of the detection spectrum
        float fitPositiveDb = 6.0f;     // envelope fit ignores points this far above it (resonances)
        float fitNegativeDb = 4.0f;     // ... or this far below (gaps between harmonics, roll-offs),
                                        // so the envelope rides on the peaks of harmonic sounds
        float maxSlopeDbPerOct = 30.0f;
        float envelopePercentile = 0.75f; // starting point of the envelope fit
        float floorLoDb = -130.0f;      // calibrated level where processing fades out completely
        float floorHiDb = -110.0f;
        float maxReductionDb = 40.0f;
    };

    constexpr Tuning tuning;
}

//==============================================================================
int SpectralEngine::fftSizeFor (Resolution r, double fs) noexcept
{
    int base = 2048;

    switch (r)
    {
        case Resolution::LowLatency: base = 1024; break;
        case Resolution::Normal:     base = 2048; break;
        case Resolution::High:       base = 4096; break;
        case Resolution::Max:        base = 8192; break;
    }

    const int factor = fs > 100000.0 ? 4 : (fs > 50000.0 ? 2 : 1);
    return std::min (base * factor, 32768);
}

void SpectralEngine::prepare (double newSampleRate, Resolution newResolution, int numMainChannels)
{
    prepared = false;
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    resolution = newResolution;
    numChannels = std::clamp (numMainChannels, 1, maxChannels);
    fftSize = fftSizeFor (resolution, sampleRate);
    fftOrder = (int) std::lround (std::log2 ((double) fftSize));
    hopSize = fftSize / overlap;
    numBins = fftSize / 2 + 1;
    fft = std::make_unique<juce::dsp::FFT> (fftOrder);

    const auto N = (size_t) fftSize;
    analysisWindow.resize (N);
    synthesisWindow.resize (N);

    // Hann analysis * Hann synthesis sums to 0.375 * overlap for overlap >= 3.
    const double olaNorm = 1.0 / (0.375 * (double) overlap);

    for (size_t n = 0; n < N; ++n)
    {
        const double w = 0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * (double) n / (double) N);
        analysisWindow[n] = (float) w;
        synthesisWindow[n] = (float) (w * olaNorm);
    }

    // A full-scale sine has a peak bin magnitude of N/4 with a Hann window.
    calibrationDb = -20.0f * std::log10 ((float) fftSize * 0.25f);

    for (int c = 0; c < maxChannels; ++c)
    {
        const auto cs = (size_t) c;
        inBuf[cs].assign (N, 0.0f);
        outAcc[cs].assign (N, 0.0f);
        dryBuf[cs].assign ((size_t) hopSize, 0.0f);
        keyBuf[cs].assign (N, 0.0f);
        fftMain[cs].assign (2 * N, 0.0f);
        fftKey[cs].assign (2 * N, 0.0f);
        binPower[cs].assign ((size_t) numBins, 0.0f);
        binGain[cs].assign ((size_t) numBins, 1.0f);
        binGainIm[cs].assign ((size_t) numBins, 0.0f);
    }

    cepstrum.assign (2 * N, 0.0f);
    unityGain.assign ((size_t) numBins, 1.0f);
    zeroGain.assign ((size_t) numBins, 0.0f);
    displayBinPower.assign ((size_t) numBins, 0.0f);

    // ---- grid and mapping tables -------------------------------------------
    grid.build (sampleRate);
    const int M = grid.size;
    const auto Ms = (size_t) M;
    const double df = sampleRate / (double) fftSize;
    const double halfStep = std::exp2 (0.5 / (double) LogGrid::pointsPerOctave);

    bandMap.assign (Ms, {});

    for (int i = 0; i < M; ++i)
    {
        const double f = grid.freq[(size_t) i];
        const int k0 = std::max (1, (int) std::ceil ((f / halfStep) / df));
        const int k1 = std::min (numBins - 1, (int) std::floor ((f * halfStep) / df));
        auto& e = bandMap[(size_t) i];

        if (k1 >= k0)
        {
            e.k0 = k0;
            e.k1 = k1;
            e.interpolate = false;
        }
        else
        {
            const double kf = f / df;
            e.k0 = std::clamp ((int) std::floor (kf), 0, numBins - 2);
            e.k1 = e.k0 + 1;
            e.frac = (float) std::clamp (kf - (double) e.k0, 0.0, 1.0);
            e.interpolate = true;
        }
    }

    binGridIndex.assign ((size_t) numBins, 0);
    binGridFrac.assign ((size_t) numBins, 0.0f);
    binEdgeWeight.assign ((size_t) numBins, 0.0f);

    for (int k = 1; k < numBins; ++k)
    {
        const double f = (double) k * df;
        const double idx = (double) grid.indexForFreq ((float) f);
        const int i0 = std::clamp ((int) std::floor (idx), 0, M - 2);
        binGridIndex[(size_t) k] = i0;
        binGridFrac[(size_t) k] = (float) std::clamp (idx - (double) i0, 0.0, 1.0);

        double w = 1.0;
        if (f < grid.fLo) w = std::clamp (1.0 + std::log2 (f / grid.fLo), 0.0, 1.0);
        if (f > grid.fHi) w = std::clamp (1.0 - 2.0 * std::log2 (f / grid.fHi), 0.0, 1.0);
        binEdgeWeight[(size_t) k] = (float) w;
    }

    for (auto* b : { &bands, &fine, &levelDb, &envelope, &target, &gridGain, &noiseThreshold,
                     &displayBands, &anaIn, &anaOut, &anaRed })
        b->assign (Ms, 0.0f);

    sensOffset.assign (Ms, 0.0f);
    sensWeight.assign (Ms, 1.0f);

    for (int c = 0; c < maxChannels; ++c)
    {
        detPower[(size_t) c].assign (Ms, 0.0f);
        redState[(size_t) c].assign (Ms, 0.0f);
        redSmoothed[(size_t) c].assign (Ms, 0.0f);
    }

    for (auto* b : { &fitW, &fitA0, &fitA1, &fitA2, &fitB0, &fitB1, &fitS0, &fitS1, &fitS2, &fitT0, &fitT1 })
        b->assign (Ms, 0.0);

    for (auto* b : { &envDecimated, &envPercentile, &envScratch })
        b->assign (Ms / (size_t) envelopeDecimation + 2, 0.0f);

    fineSmoother.prepare (M);
    redSmoother.prepare (M);
    coarseSmoother.prepare (M);

    anaPublishEvery = std::max (1, (int) std::lround (sampleRate / (double) hopSize / 60.0));
    derivedDirty = true;
    activeMode = StereoMode::Linked;

    reset();
    prepared = true;
}

void SpectralEngine::reset() noexcept
{
    for (int c = 0; c < maxChannels; ++c)
    {
        const auto cs = (size_t) c;
        std::fill (inBuf[cs].begin(), inBuf[cs].end(), 0.0f);
        std::fill (outAcc[cs].begin(), outAcc[cs].end(), 0.0f);
        std::fill (dryBuf[cs].begin(), dryBuf[cs].end(), 0.0f);
        std::fill (keyBuf[cs].begin(), keyBuf[cs].end(), 0.0f);
    }

    hopPos = 0;
    clearDetectorState();

    std::fill (anaIn.begin(), anaIn.end(), 0.0f);
    std::fill (anaOut.begin(), anaOut.end(), 0.0f);
    std::fill (anaRed.begin(), anaRed.end(), 0.0f);
    anaCount = 0;
}

void SpectralEngine::clearDetectorState() noexcept
{
    for (int c = 0; c < maxChannels; ++c)
    {
        const auto cs = (size_t) c;
        std::fill (detPower[cs].begin(), detPower[cs].end(), 0.0f);
        std::fill (redState[cs].begin(), redState[cs].end(), 0.0f);
        std::fill (redSmoothed[cs].begin(), redSmoothed[cs].end(), 0.0f);
        std::fill (binGain[cs].begin(), binGain[cs].end(), 1.0f);
        std::fill (binGainIm[cs].begin(), binGainIm[cs].end(), 0.0f);
    }
}

void SpectralEngine::setSensitivity (const float* offsetDb, const float* weight, int numPoints) noexcept
{
    const int n = std::min (numPoints, (int) sensOffset.size());
    std::copy (offsetDb, offsetDb + n, sensOffset.begin());
    std::copy (weight, weight + n, sensWeight.begin());
}

//==============================================================================
void SpectralEngine::process (float* const* io, int numIoChannels,
                              const float* const* key, int numKeyChannels,
                              float* const* dryOut, int numSamples) noexcept
{
    const int nCh = std::min (numIoChannels, numChannels);

    if (! prepared || nCh <= 0)
        return;

    keyChannelsThisBlock = key != nullptr ? std::min (numKeyChannels, maxChannels) : 0;
    const auto bytes = [] (int n) { return (size_t) n * sizeof (float); };

    int pos = 0;

    while (pos < numSamples)
    {
        const int n = std::min (hopSize - hopPos, numSamples - pos);
        const int tail = fftSize - hopSize + hopPos;

        for (int c = 0; c < nCh; ++c)
        {
            const auto cs = (size_t) c;
            float* x = io[c] + pos;
            std::memcpy (inBuf[cs].data() + tail, x, bytes (n));
            std::memcpy (x, outAcc[cs].data() + hopPos, bytes (n));
            std::memcpy (dryOut[c] + pos, dryBuf[cs].data() + hopPos, bytes (n));
        }

        for (int c = 0; c < maxChannels; ++c)
        {
            float* dst = keyBuf[(size_t) c].data() + tail;

            if (keyChannelsThisBlock > 0)
                std::memcpy (dst, key[std::min (c, keyChannelsThisBlock - 1)] + pos, bytes (n));
            else
                std::memset (dst, 0, bytes (n));
        }

        hopPos += n;
        pos += n;

        if (hopPos == hopSize)
        {
            advanceFrame();
            hopPos = 0;
        }
    }
}

void SpectralEngine::advanceFrame() noexcept
{
    const int N = fftSize, H = hopSize;
    const auto bytes = [] (int n) { return (size_t) n * sizeof (float); };

    for (int c = 0; c < numChannels; ++c)
    {
        const auto cs = (size_t) c;
        std::memmove (outAcc[cs].data(), outAcc[cs].data() + H, bytes (N - H));
        std::memset (outAcc[cs].data() + (N - H), 0, bytes (H));
        std::memcpy (dryBuf[cs].data(), inBuf[cs].data(), bytes (H));
    }

    processFrame();

    for (int c = 0; c < numChannels; ++c)
        std::memmove (inBuf[(size_t) c].data(), inBuf[(size_t) c].data() + H, bytes (N - H));

    for (int c = 0; c < maxChannels; ++c)
        std::memmove (keyBuf[(size_t) c].data(), keyBuf[(size_t) c].data() + H, bytes (N - H));
}

//==============================================================================
void SpectralEngine::updateDerived() noexcept
{
    if (! derivedDirty && std::abs (params.sharpness - derivedSharpness) < 1.0e-7f && params.hardMode == derivedHard)
        return;

    derivedDirty = false;
    derivedSharpness = params.sharpness;
    derivedHard = params.hardMode;

    const double s = std::clamp ((double) params.sharpness, 0.0, 1.0);
    const double l0 = std::log2 ((double) tuning.fineMaxOct), l1 = std::log2 ((double) tuning.fineMinOct);
    const double fineOct = std::exp2 (l0 + s * (l1 - l0));
    const double coarseOct = std::clamp ((double) tuning.coarseFactor * fineOct,
                                         (double) tuning.coarseMinOct, (double) tuning.coarseMaxOct);
    const double ppo = (double) LogGrid::pointsPerOctave;

    sigmaFine = fineOct / 2.3548 * ppo;
    sigmaCoarse = coarseOct / 2.3548 * ppo;
    coarseRadius = GridSmoother::boxRadiusForSigma (sigmaCoarse);
    sigmaRed = std::max (0.75, (params.hardMode ? (double) tuning.redSmoothHard
                                                : (double) tuning.redSmoothSoft) * sigmaFine);

    // Expected random fluctuation (dB) of the smoothed spectrum of a noise-like signal:
    // a single Hann-windowed bin fluctuates by ~5.6 dB; averaging n independent bins
    // reduces that by sqrt(n). Resonances must stand out more than this to be treated.
    const double df = sampleRate / (double) fftSize;
    const double bwFactor = std::exp2 (fineOct * 0.5) - std::exp2 (-fineOct * 0.5);

    for (int i = 0; i < grid.size; ++i)
    {
        const double bwHz = (double) grid.freq[(size_t) i] * bwFactor;
        const double nEff = std::max (1.0, bwHz / (1.5 * df));
        noiseThreshold[(size_t) i] = (float) ((double) tuning.noiseK * 5.57 / std::sqrt (nEff));
    }
}

void SpectralEngine::binsToBands (const float* p, float* out) const noexcept
{
    for (int i = 0; i < grid.size; ++i)
    {
        const auto& e = bandMap[(size_t) i];

        if (e.interpolate)
        {
            out[i] = p[e.k0] + (p[e.k1] - p[e.k0]) * e.frac;
        }
        else
        {
            float s = 0.0f;
            for (int k = e.k0; k <= e.k1; ++k)
                s += p[k];
            out[i] = s / (float) (e.k1 - e.k0 + 1);
        }
    }
}

//==============================================================================
void SpectralEngine::processFrame() noexcept
{
    updateDerived();

    const int N = fftSize, K = numBins;
    const bool useKey = params.useSidechain && keyChannelsThisBlock > 0;
    const int numKey = useKey ? std::min (keyChannelsThisBlock, maxChannels) : 0;

    for (int c = 0; c < numChannels; ++c)
    {
        float* buf = fftMain[(size_t) c].data();
        juce::FloatVectorOperations::multiply (buf, inBuf[(size_t) c].data(), analysisWindow.data(), N);
        std::fill (buf + N, buf + 2 * N, 0.0f);
        fft->performRealOnlyForwardTransform (buf, true);
    }

    for (int c = 0; c < numKey; ++c)
    {
        float* buf = fftKey[(size_t) c].data();
        juce::FloatVectorOperations::multiply (buf, keyBuf[(size_t) c].data(), analysisWindow.data(), N);
        std::fill (buf + N, buf + 2 * N, 0.0f);
        fft->performRealOnlyForwardTransform (buf, true);
    }

    const auto mode = numChannels == 2 ? params.stereoMode : StereoMode::Linked;

    if (mode != activeMode)
    {
        clearDetectorState();
        activeMode = mode;
    }

    auto detSpec = [&] (int c) -> const float*
    {
        if (useKey)
            return fftKey[(size_t) std::min (c, numKey - 1)].data();

        return fftMain[(size_t) std::min (c, numChannels - 1)].data();
    };

    // Input spectrum for the analyser (always the main signal).
    {
        float* dp = displayBinPower.data();
        const float scale = 1.0f / (float) numChannels;

        for (int k = 0; k < K; ++k)
        {
            float s = 0.0f;

            for (int c = 0; c < numChannels; ++c)
            {
                const float* x = fftMain[(size_t) c].data();
                s += x[2 * k] * x[2 * k] + x[2 * k + 1] * x[2 * k + 1];
            }

            dp[k] = s * scale;
        }
    }

    int detectors[2] = { 0, 1 };
    int numDet = 0;

    switch (mode)
    {
        case StereoMode::Linked:
        {
            const int sources = useKey ? numKey : numChannels;
            const float scale = 1.0f / (float) sources;
            float* bp = binPower[0].data();

            for (int k = 0; k < K; ++k)
            {
                float s = 0.0f;

                for (int c = 0; c < sources; ++c)
                {
                    const float* x = detSpec (c);
                    s += x[2 * k] * x[2 * k] + x[2 * k + 1] * x[2 * k + 1];
                }

                bp[k] = s * scale;
            }

            numDet = 1;
            break;
        }

        case StereoMode::LeftRight:
        {
            for (int c = 0; c < 2; ++c)
            {
                const float* x = detSpec (c);
                float* bp = binPower[(size_t) c].data();

                for (int k = 0; k < K; ++k)
                    bp[k] = x[2 * k] * x[2 * k] + x[2 * k + 1] * x[2 * k + 1];
            }

            numDet = 2;
            break;
        }

        case StereoMode::MidSide:
        case StereoMode::MidOnly:
        case StereoMode::SideOnly:
        {
            const float* a = detSpec (0);
            const float* b = detSpec (1);
            float* pm = binPower[0].data();
            float* ps = binPower[1].data();

            for (int k = 0; k < K; ++k)
            {
                const float mr = 0.5f * (a[2 * k] + b[2 * k]),     mi = 0.5f * (a[2 * k + 1] + b[2 * k + 1]);
                const float sr = 0.5f * (a[2 * k] - b[2 * k]),     si = 0.5f * (a[2 * k + 1] - b[2 * k + 1]);
                pm[k] = mr * mr + mi * mi;
                ps[k] = sr * sr + si * si;
            }

            if (mode == StereoMode::MidSide)       { detectors[0] = 0; detectors[1] = 1; numDet = 2; }
            else if (mode == StereoMode::MidOnly)  { detectors[0] = 0; numDet = 1; }
            else                                   { detectors[0] = 1; numDet = 1; }
            break;
        }
    }

    for (int j = 0; j < numDet; ++j)
    {
        const auto d = (size_t) detectors[j];
        computeGains (detectors[j], binPower[d].data(), binGain[d].data());

        if (params.minimumPhase)
            makeMinimumPhase (binGain[d].data(), binGainIm[d].data());
        else
            std::fill (binGainIm[d].begin(), binGainIm[d].end(), 0.0f);
    }

    // ---- apply the (complex) gains ------------------------------------------------
    switch (mode)
    {
        case StereoMode::Linked:
        case StereoMode::LeftRight:
        {
            for (int c = 0; c < numChannels; ++c)
            {
                float* x = fftMain[(size_t) c].data();
                const auto d = mode == StereoMode::Linked ? (size_t) 0 : (size_t) c;
                const float* gr = binGain[d].data();
                const float* gi = binGainIm[d].data();

                for (int k = 0; k < K; ++k)
                {
                    const float re = x[2 * k], im = x[2 * k + 1];
                    x[2 * k]     = re * gr[k] - im * gi[k];
                    x[2 * k + 1] = re * gi[k] + im * gr[k];
                }
            }
            break;
        }

        case StereoMode::MidSide:
        case StereoMode::MidOnly:
        case StereoMode::SideOnly:
        {
            const bool sideOnly = mode == StereoMode::SideOnly, midOnly = mode == StereoMode::MidOnly;
            const float* gMr = sideOnly ? unityGain.data() : binGain[0].data();
            const float* gMi = sideOnly ? zeroGain.data()  : binGainIm[0].data();
            const float* gSr = midOnly  ? unityGain.data() : binGain[1].data();
            const float* gSi = midOnly  ? zeroGain.data()  : binGainIm[1].data();
            float* L = fftMain[0].data();
            float* R = fftMain[1].data();

            for (int k = 0; k < K; ++k)
            {
                const float m0r = 0.5f * (L[2 * k] + R[2 * k]), m0i = 0.5f * (L[2 * k + 1] + R[2 * k + 1]);
                const float s0r = 0.5f * (L[2 * k] - R[2 * k]), s0i = 0.5f * (L[2 * k + 1] - R[2 * k + 1]);
                const float mr = m0r * gMr[k] - m0i * gMi[k], mi = m0r * gMi[k] + m0i * gMr[k];
                const float sr = s0r * gSr[k] - s0i * gSi[k], si = s0r * gSi[k] + s0i * gSr[k];
                L[2 * k] = mr + sr;     L[2 * k + 1] = mi + si;
                R[2 * k] = mr - sr;     R[2 * k + 1] = mi - si;
            }
            break;
        }
    }

    // ---- back to the time domain, overlap-add -------------------------------
    for (int c = 0; c < numChannels; ++c)
    {
        float* buf = fftMain[(size_t) c].data();
        fft->performRealOnlyInverseTransform (buf);
        float* acc = outAcc[(size_t) c].data();
        const float* sw = synthesisWindow.data();

        for (int n = 0; n < N; ++n)
            acc[n] += buf[n] * sw[n];
    }

    accumulateAnalyzer (numDet, detectors);
}

//==============================================================================
void SpectralEngine::makeMinimumPhase (float* gainRe, float* gainIm) noexcept
{
    // Turns the zero-phase gain curve into the minimum-phase filter with the same
    // magnitude (folded real cepstrum). A minimum-phase cut rings only *after* a
    // transient, where it is masked, never before it.
    const int N = fftSize, K = numBins;
    float minGain = 1.0f;

    for (int k = 0; k < K; ++k)
        minGain = std::min (minGain, gainRe[k]);

    if (minGain > 0.99999f)
    {
        std::fill (gainIm, gainIm + K, 0.0f);
        return;
    }

    float* c = cepstrum.data();

    for (int k = 0; k < K; ++k)
    {
        c[2 * k] = std::log (std::max (gainRe[k], 1.0e-5f));
        c[2 * k + 1] = 0.0f;
    }

    fft->performRealOnlyInverseTransform (c);    // real cepstrum in c[0..N-1]

    const int half = N / 2;
    for (int n = 1; n < half; ++n)
        c[n] *= 2.0f;

    std::fill (c + half + 1, c + 2 * N, 0.0f);
    fft->performRealOnlyForwardTransform (c, true);

    for (int k = 0; k < K; ++k)
    {
        const float mag = std::exp (c[2 * k]);
        const float phase = c[2 * k + 1];
        gainRe[k] = mag * std::cos (phase);
        gainIm[k] = mag * std::sin (phase);
    }
}

void SpectralEngine::computeGains (int d, const float* bp, float* gains) noexcept
{
    const int M = grid.size;
    const auto ds = (size_t) d;
    binsToBands (bp, bands.data());

    const float hopSec = (float) hopSize / (float) sampleRate;
    const float aDet = std::exp (-hopSec / (tuning.detTimeMs * 0.001f));
    float* dp = detPower[ds].data();

    for (int i = 0; i < M; ++i)
        dp[i] = bands[(size_t) i] + (dp[i] - bands[(size_t) i]) * aDet;

    fineSmoother.gaussian (dp, fine.data(), M, sigmaFine);

    for (int i = 0; i < M; ++i)
        levelDb[(size_t) i] = powerToDb (fine[(size_t) i]);

    computeEnvelope (levelDb.data(), envelope.data(), M);

    // ---- excess -> target reduction ---------------------------------------------
    const float depth = std::clamp (params.depthDb, 0.0f, 48.0f);
    const float threshold = tuning.thresholdMinDb
                          + (tuning.thresholdMaxDb - tuning.thresholdMinDb) * std::clamp (params.selectivity, 0.0f, 1.0f);
    const bool hard = params.hardMode;
    const float knee = hard ? tuning.kneeHardDb : tuning.kneeSoftDb;
    const float halfKnee = 0.5f * knee;
    const float ratio = depth / (hard ? tuning.refHardDb : tuning.refSoftDb);
    const float invDepth = depth > 1.0e-4f ? 1.0f / depth : 0.0f;
    const float floorRange = 1.0f / (tuning.floorHiDb - tuning.floorLoDb);

    for (int i = 0; i < M; ++i)
    {
        const auto is = (size_t) i;
        float reduction = 0.0f;

        if (depth > 1.0e-4f)
        {
            const float excess = (levelDb[is] - envelope[is]) + sensOffset[is];
            const float x = excess - threshold - noiseThreshold[is];
            float y;

            if (x <= -halfKnee)      y = 0.0f;
            else if (x >= halfKnee)  y = x;
            else                     { const float t = x + halfKnee; y = t * t / (2.0f * knee); }

            const float r = ratio * y;
            const float u = r * invDepth;

            // Smooth saturation towards Depth (the maximum reduction).
            if (hard) { const float u2 = u * u; reduction = r / std::sqrt (std::sqrt (1.0f + u2 * u2)); }
            else      { reduction = r / std::sqrt (1.0f + u * u); }

            reduction = std::min (reduction, tuning.overshoot * std::max (0.0f, excess));

            const float floorW = std::clamp ((levelDb[is] + calibrationDb - tuning.floorLoDb) * floorRange, 0.0f, 1.0f);
            reduction *= sensWeight[is] * floorW;
        }

        target[is] = reduction;
    }

    // ---- attack / release per grid point -----------------------------------------
    const float aAtt = std::exp (-hopSec / std::max (1.0e-4f, params.attackMs * 0.001f));
    const float aRel = std::exp (-hopSec / std::max (1.0e-4f, params.releaseMs * 0.001f));
    float* rs = redState[ds].data();

    for (int i = 0; i < M; ++i)
    {
        const float t = target[(size_t) i], s = rs[i];
        rs[i] = t + (s - t) * (t > s ? aAtt : aRel);
    }

    // ---- smooth across frequency: limits how narrow a cut can be ----------------
    float* sm = redSmoothed[ds].data();
    redSmoother.gaussian (rs, sm, M, sigmaRed);

    for (int i = 0; i < M; ++i)
    {
        sm[i] = std::clamp (sm[i], 0.0f, tuning.maxReductionDb);
        gridGain[(size_t) i] = dbToGain (-sm[i]);
    }

    gains[0] = 1.0f;

    for (int k = 1; k < numBins; ++k)
    {
        const auto ks = (size_t) k;
        const auto i0 = (size_t) binGridIndex[ks];
        const float g = gridGain[i0] + (gridGain[i0 + 1] - gridGain[i0]) * binGridFrac[ks];
        gains[k] = 1.0f + (g - 1.0f) * binEdgeWeight[ks];
    }
}

void SpectralEngine::computeEnvelope (const float* y, float* env, int n) noexcept
{
    // The envelope is the "expected" level at each frequency: the upper contour of the
    // spectrum (it rides on the harmonics of a tonal sound and on the top of noise),
    // following its natural tilt, but NOT the resonances that stick out above it.
    //
    // 1. Start: a running upper percentile on a decimated grid. A resonance that only
    //    covers a small part of the window does not move it; harmonic peaks do.
    // 2. Robust locally-linear regression (dB vs log-frequency) with a near-Gaussian
    //    window, re-weighted with an asymmetric biweight: points far above the fit
    //    (resonances) and points below it (gaps between harmonics, roll-offs) are
    //    ignored, so the fit settles on the upper contour.
    const double xc = 0.5 * (double) (n - 1);
    const int r = coarseRadius;
    const double maxSlope = (double) tuning.maxSlopeDbPerOct / (double) LogGrid::pointsPerOctave;
    double* w = fitW.data();

    auto floorWeight = [this] (float level) { return level + calibrationDb > tuning.floorLoDb ? 1.0 : 0.02; };

    auto biweight = [] (double residual)
    {
        const double u = residual > 0.0 ? std::min (1.0, residual / (double) tuning.fitPositiveDb)
                                        : std::min (1.0, -residual / (double) tuning.fitNegativeDb);
        const double wt = 1.0 - u * u;
        return std::max (wt * wt, 1.0e-3);
    };

    // ---- 1. percentile start ------------------------------------------------------
    {
        constexpr int step = envelopeDecimation;
        const int nd = (n + step - 1) / step;
        float* dec = envDecimated.data();
        float* pct = envPercentile.data();
        float* tmp = envScratch.data();

        for (int j = 0; j < nd; ++j)
        {
            const int a = j * step, b = std::min (n, a + step);
            float s = 0.0f;
            for (int i = a; i < b; ++i) s += y[i];
            dec[j] = s / (float) (b - a);
        }

        const int rd = std::max (2, (int) std::lround (1.5 * sigmaCoarse / step));

        for (int j = 0; j < nd; ++j)
        {
            const int a = std::max (0, j - rd), b = std::min (nd - 1, j + rd);
            const int count = b - a + 1;
            std::copy (dec + a, dec + b + 1, tmp);
            const int k = (int) std::lround (tuning.envelopePercentile * (float) (count - 1));
            std::nth_element (tmp, tmp + k, tmp + count);
            pct[j] = tmp[k];
        }

        for (int i = 0; i < n; ++i)
        {
            const float pos = ((float) i + 0.5f) / (float) step - 0.5f;
            const int j0 = std::clamp ((int) std::floor (pos), 0, std::max (0, nd - 2));
            const float frac = std::clamp (pos - (float) j0, 0.0f, 1.0f);
            const float e0 = nd > 1 ? pct[j0] + (pct[j0 + 1] - pct[j0]) * frac : pct[0];
            w[i] = biweight ((double) y[i] - (double) e0) * floorWeight (y[i]);
        }
    }

    // ---- 2. robust locally-linear regression ------------------------------------------
    constexpr int iterations = 3;

    for (int iter = 0; iter < iterations; ++iter)
    {
        for (int i = 0; i < n; ++i)
        {
            const double x = (double) i - xc, wi = w[i], yi = (double) y[i];
            fitA0[(size_t) i] = wi;
            fitA1[(size_t) i] = wi * x;
            fitA2[(size_t) i] = wi * x * x;
            fitB0[(size_t) i] = wi * yi;
            fitB1[(size_t) i] = wi * x * yi;
        }

        coarseSmoother.tripleBoxSum (fitA0.data(), fitS0.data(), n, r);
        coarseSmoother.tripleBoxSum (fitA1.data(), fitS1.data(), n, r);
        coarseSmoother.tripleBoxSum (fitA2.data(), fitS2.data(), n, r);
        coarseSmoother.tripleBoxSum (fitB0.data(), fitT0.data(), n, r);
        coarseSmoother.tripleBoxSum (fitB1.data(), fitT1.data(), n, r);

        for (int i = 0; i < n; ++i)
        {
            const auto is = (size_t) i;
            const double s0 = fitS0[is];

            if (s0 <= 1.0e-12)
            {
                env[i] = y[i];
                continue;
            }

            const double mx = fitS1[is] / s0, my = fitT0[is] / s0;
            const double vx = fitS2[is] / s0 - mx * mx;
            double slope = vx > 1.0e-6 ? (fitT1[is] / s0 - mx * my) / vx : 0.0;
            slope = std::clamp (slope, -maxSlope, maxSlope);
            env[i] = (float) (my + slope * (((double) i - xc) - mx));
        }

        if (iter == iterations - 1)
            break;

        for (int i = 0; i < n; ++i)
            w[i] = biweight ((double) y[i] - (double) env[i]) * floorWeight (y[i]);
    }
}

//==============================================================================
void SpectralEngine::accumulateAnalyzer (int numDet, const int* det) noexcept
{
    const int M = grid.size;
    binsToBands (displayBinPower.data(), displayBands.data());
    const float inv = 1.0f / (float) std::max (1, numDet);

    for (int i = 0; i < M; ++i)
    {
        const auto is = (size_t) i;
        float red = 0.0f;

        for (int j = 0; j < numDet; ++j)
            red += redSmoothed[(size_t) det[j]][is];

        red *= inv;
        const float pin = displayBands[is];
        const float g = dbToGain (-red);
        anaIn[is] = std::max (anaIn[is], pin);
        anaOut[is] = std::max (anaOut[is], pin * g * g);
        anaRed[is] += red;
    }

    if (++anaCount >= anaPublishEvery)
        publishAnalyzer();
}

void SpectralEngine::publishAnalyzer() noexcept
{
    auto& f = analyzer.beginWrite();
    const int M = std::min (grid.size, AnalyzerFrame::maxPoints);
    f.numPoints = M;
    f.fLo = grid.fLo;
    f.pointsPerOctave = LogGrid::pointsPerOctave;
    f.fftSize = fftSize;
    f.sampleRate = sampleRate;

    const float inv = 1.0f / (float) std::max (1, anaCount);
    float maxRed = 0.0f;
    double sumRed = 0.0, sumW = 0.0;

    for (int i = 0; i < M; ++i)
    {
        const auto is = (size_t) i;
        f.inputDb[is] = powerToDb (anaIn[is]) + calibrationDb;
        f.outputDb[is] = powerToDb (anaOut[is]) + calibrationDb;
        const float red = anaRed[is] * inv;
        f.reductionDb[is] = red;
        maxRed = std::max (maxRed, red);
        sumRed += (double) (red * sensWeight[is]);
        sumW += (double) sensWeight[is];
        anaIn[is] = anaOut[is] = anaRed[is] = 0.0f;
    }

    f.maxReductionDb = maxRed;
    f.averageReductionDb = sumW > 0.0 ? (float) (sumRed / sumW) : 0.0f;
    analyzer.endWrite();
    anaCount = 0;
}
} // namespace lindra

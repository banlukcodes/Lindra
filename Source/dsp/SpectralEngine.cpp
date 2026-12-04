#include "SpectralEngine.h"

#include "AuditoryScale.h"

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
        float spreadTimeMs = 100.0f;    // how long the measured spread of the excess is averaged
        float noiseSpreadRatio = 0.3f;  // measured spread / time-bandwidth estimate that still
                                        // counts as noise-like. Calibrated with white and pink
                                        // noise (0.36..0.63 at every window and sharpness); a
                                        // held harmonic tone measures 0.01..0.13 in the shorter layers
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

        // Masking: a peak only matters if it raises the ear's own excitation (see
        // auditory::excitationPattern). These set when that rise counts as audible.
        float audibleLoDb = 0.5f;       // excitation rise below which a peak is inaudible ...
        float audibleHiDb = 1.5f;       // ... and above which it is fully treated. About 1 dB
                                        // change in excitation is just noticeable (Zwicker & Fastl)

        // Source and filter (Fant 1960): a fixed resonance belongs to the filter (body, room,
        // microphone) and stays put while the notes change; the source's partials move with the
        // melody. The ear itself separates a fixed colouration from the sound by what has stayed
        // the same over about the last second (Kiefte & Kluender 2008; Stilp et al. 2010).
        float learnTimeSec = 2.0f;      // long-term spectrum: how far back Lindra remembers
        float learnBinHz = 8.0f;        // ... measured through a window long enough for bins this narrow:
                                        // its main lobe (+-2 bins) is then within half a Cam down to
                                        // ~60 Hz, so a bass resonance is resolved as finely as the ear does
        float persistTimeSec = 1.0f;    // how long a peak has to keep showing up at the same frequency
        float trendSigmaCam = 1.5f;     // long-term reference curve: local-linear on the ERB-number
        float trendGapCam = 0.5f;       // scale, leaving out the point's own neighbourhood (at least
                                        // as far as the analysis window spreads a narrow resonance).
                                        // A bump needs this reference on both sides (not at the very
                                        // bottom or top of the spectrum):
        float sideCoverCam = 0.75f;     // ... this much measured spectrum beyond the gap
        float trendPositiveDb = 3.0f;   // ... ignoring other bumps
        float trendNegativeDb = 6.0f;   // ... and dips
        float roughInnerCam = 1.5f;     // where around a point (beyond the bump itself) the long-term
        float roughOuterCam = 4.0f;     // spectrum must be smooth
        float roughLoDb = 1.5f;         // median deviation from the reference there: as smooth as
        float roughHiDb = 2.5f;         // dense sound, or shaped by notes (then nothing is learned)
        float steadyLo = 0.3f;          // measured / expected level fluctuation: a held tone ...
        float steadyHi = 0.6f;          // ... or noise-like excitation (calibrated with noise: ~1)
        float fixedMinDb = 1.0f;        // a learned bump counts from here (and from 3 standard
        float fixedRampDb = 1.0f;       // errors), fully this much higher
        float fixedScale = 0.65f;       // the share of a learned bump that counts: calibrated so that
                                        // the long-term path cuts a steady resonance in noise as much
                                        // as the per-frame path does where it sees it (above ~700 Hz)
        float fixedOffDb = 20.0f;       // without confidence the long-term path stays this far below
        float flatReachCam = 1.5f;      // learning: noise-like or tonal excitation, by the spectral
        float flatTonalDb = -6.0f;      // flatness (geometric / arithmetic mean power, Johnston 1988)
        float flatNoiseDb = -3.0f;      // within +-1.5 Cam in the analysis' own resolution, the lowest
                                        // of the last three looks: noise -3.6..0 dB, partials around
                                        // -15 dB, briefly higher where a note changes (calibrated)
        float onsetRiseDb = 6.0f;       // a look whose level there rose this much contains an onset: it
                                        // is not stationary (the partials spread), so it does not teach
                                        // until the onset has left the window
        float gapDb = 10.0f;            // a point this far below the envelope lies between partials
        float sparseLo = 0.2f;          // share of such points around a peak: a dense spectrum ...
        float sparseHi = 0.5f;          // ... or isolated partials
        float occupancyLo = 0.25f;      // share of the time a peak shows up at a point: a partial
        float occupancyHi = 0.6f;       // that follows the melody ... or a fixed peak
    };

    inline float smoothstep (float x) noexcept
    {
        const float t = std::clamp (x, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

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

double SpectralEngine::crossoverWeight (double hz, double loHz, double hiHz) noexcept
{
    const double fromBelow = loHz > 0.0 ? auditory::camStep (hz, loHz, crossoverHalfWidthCam) : 1.0;
    const double toAbove = hiHz > 0.0 ? auditory::camStep (hz, hiHz, crossoverHalfWidthCam) : 0.0;
    return std::clamp (fromBelow - toAbove, 0.0, 1.0);
}

void SpectralEngine::prepare (double newSampleRate, Resolution newResolution, int numMainChannels)
{
    prepare (newSampleRate, newResolution, numMainChannels, Layer {});
}

void SpectralEngine::prepare (double newSampleRate, Resolution newResolution, int numMainChannels, const Layer& layer)
{
    prepared = false;
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;
    resolution = newResolution;
    numChannels = std::clamp (numMainChannels, 1, maxChannels);
    fftSize = layer.fftSize > 0 ? layer.fftSize : fftSizeFor (resolution, sampleRate);
    fftOrder = std::clamp ((int) std::lround (std::log2 ((double) fftSize)), 6, 15);
    fftSize = 1 << fftOrder;
    hopSize = fftSize / std::clamp (layer.overlap, 4, 64);
    overlap = fftSize / hopSize;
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
    buildBandMap (bandMap, grid, df, numBins);

    binGridIndex.assign ((size_t) numBins, 0);
    binGridFrac.assign ((size_t) numBins, 0.0f);
    binEdgeWeight.assign ((size_t) numBins, 0.0f);
    binCellFirst.assign ((size_t) numBins, 1);
    binCellLast.assign ((size_t) numBins, 0);

    for (int k = 1; k < numBins; ++k)
    {
        // The grid points nearer to this bin than to its neighbours (none where the grid is
        // coarser than the bins).
        const double lo = grid.indexForFreq ((float) (((double) k - 0.5) * df));
        const double hi = grid.indexForFreq ((float) (((double) k + 0.5) * df));
        binCellFirst[(size_t) k] = std::max (0, (int) std::ceil (lo));
        binCellLast[(size_t) k] = std::min (M - 1, (int) std::ceil (hi) - 1);
    }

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

    for (auto* b : { &bands, &fine, &levelDb, &envelope, &target, &noiseThreshold,
                     &displayBands, &anaIn, &anaOut, &anaRed })
        b->assign (Ms, 0.0f);

    gridGain.assign (Ms, 1.0f);

    sensOffset.assign (Ms, 0.0f);
    sensWeight.assign (Ms, 1.0f);

    // ---- the ear's frequency scale on the grid (masking model) ----------------------
    for (auto* b : { &camDecay, &camWidth, &cellHz, &finePower, &basePower,
                     &excFine, &excBase, &excForward, &excScratch, &audible })
        b->assign (Ms, 0.0f);

    auditory::prepareExcitation (grid.freq.data(), M, camDecay.data(), camWidth.data());

    for (int i = 0; i < M; ++i)
        cellHz[(size_t) i] = grid.freq[(size_t) i];     // each grid cell is the same fraction of an octave wide

    // ---- source and filter: the long-term spectrum and its map --------------------------
    // The lowest layer measures the long-term spectrum through a long window when its own one
    // is shorter. A fixed resonance does not change, so this costs no latency.
    {
        const int wantLong = juce::nextPowerOfTwo ((int) std::ceil (sampleRate / (double) tuning.learnBinHz));
        longSize = (layer.bandLoHz <= 0.0 && wantLong > fftSize) ? std::min (wantLong, 1 << 15) : 0;
    }

    const int learnSize = longSize > 0 ? longSize : fftSize;
    const double learnDf = sampleRate / (double) learnSize;
    learnWindowSec = (float) ((double) learnSize / (1.5 * sampleRate));

    camOfPoint.assign (Ms, 0.0f);
    lobeBelowCam.assign (Ms, 0.0f);
    lobeAboveCam.assign (Ms, 0.0f);

    for (int i = 0; i < M; ++i)
    {
        // The analysis window spreads a single frequency over its main lobe (+-2 bins for Hann):
        // that is how far a narrow resonance reaches in the long-term spectrum.
        const double f = (double) grid.freq[(size_t) i], z = auditory::camFromHz (f);
        camOfPoint[(size_t) i] = (float) z;
        lobeBelowCam[(size_t) i] = (float) (z - auditory::camFromHz (std::max (0.0, f - 2.0 * learnDf)));
        lobeAboveCam[(size_t) i] = (float) (auditory::camFromHz (f + 2.0 * learnDf) - z);
    }

    gapFlag.assign (Ms, 0.0f);
    gapShare.assign (Ms, 0.0f);
    learnTarget.assign (Ms, 0.0f);
    learnExpectedSd.assign (Ms, 1.0f);
    rawLevel.assign (Ms, 0.0f);
    noiseLike.assign (Ms, 0.0f);

    for (auto* b : { &flatDb, &flatPower, &flatZ, &flatScratchLevel })
        b->assign (Ms / (size_t) envelopeDecimation + 2, 0.0f);

    for (int c = 0; c < maxChannels; ++c)
    {
        flatPrev1[(size_t) c].assign (Ms / (size_t) envelopeDecimation + 2, -100.0f);
        flatPrev2[(size_t) c].assign (Ms / (size_t) envelopeDecimation + 2, -100.0f);
        flatLevel[(size_t) c].assign (Ms / (size_t) envelopeDecimation + 2, -300.0f);
        onsetHold[(size_t) c].assign (Ms / (size_t) envelopeDecimation + 2, 0.0f);
    }

    // The frames teach about 100 times a second (more would only repeat the same look).
    learnEveryFrames = longSize > 0 ? 1 : std::max (1, (int) std::lround (0.01 * sampleRate / (double) hopSize));
    learnStepSec = longSize > 0 ? (float) (std::max (hopSize, (longSize / 4) / hopSize * hopSize)) / (float) sampleRate
                                : (float) (learnEveryFrames * hopSize) / (float) sampleRate;

    if (longSize > 0)
    {
        longFft = std::make_unique<juce::dsp::FFT> ((int) std::lround (std::log2 ((double) longSize)));
        longNumBins = longSize / 2 + 1;
        longHop = std::max (hopSize, (longSize / 4) / hopSize * hopSize);   // 75 % overlap
        longFramesPerHop = longHop / hopSize;
        longCalibrationDb = -20.0f * std::log10 ((float) longSize * 0.25f);
        longWindow.resize ((size_t) longSize);

        for (int k = 0; k < longSize; ++k)
            longWindow[(size_t) k] = (float) (0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * (double) k / (double) longSize));

        for (int c = 0; c < maxChannels; ++c)
        {
            const auto cs = (size_t) c;
            longMainRing[cs].assign ((size_t) longSize, 0.0f);
            longKeyRing[cs].assign ((size_t) longSize, 0.0f);
            longSpectrum[cs].assign (2 * (size_t) longSize, 0.0f);
            longPower[cs].assign ((size_t) longNumBins, 0.0f);
        }

        buildBandMap (longBandMap, grid, learnDf, longNumBins);

        for (auto* b : { &longBands, &longFine, &longLevel, &longEnvelope })
            b->assign (Ms, 0.0f);
    }
    else
    {
        longFft.reset();
        longNumBins = longHop = 0;
        longFramesPerHop = 1;
        longBandMap.clear();

        for (auto* b : { &longWindow, &longBands, &longFine, &longLevel, &longEnvelope })
            b->clear();

        for (int c = 0; c < maxChannels; ++c)
            for (auto* b : { &longMainRing[(size_t) c], &longKeyRing[(size_t) c], &longSpectrum[(size_t) c], &longPower[(size_t) c] })
                b->clear();
    }

    // How many looks an onset stays inside the analysis window.
    onsetHoldLooks = longSize > 0 ? (longSize + longHop - 1) / std::max (1, longHop)
                                  : (fftSize + learnEveryFrames * hopSize - 1) / (learnEveryFrames * hopSize);

    for (auto* b : { &mapMean, &mapStd, &mapWeight, &mapZ, &mapFit, &mapW, &mapExcess, &mapConf, &mapScratch })
        b->assign (Ms / (size_t) envelopeDecimation + 2, 0.0f);

    for (int c = 0; c < maxChannels; ++c)
    {
        const auto cs = (size_t) c;

        for (auto* b : { &ltSum[cs], &ltSquare[cs], &ltWeight[cs], &occupancy[cs], &fixedExcess[cs], &fixedConfidence[cs], &learnState[cs] })
            b->assign (Ms, 0.0f);

        ltTrend[cs].assign (Ms / (size_t) envelopeDecimation + 2, 0.0f);
    }

    mapUpdateFrames = std::max (1, (int) std::lround (0.025 * sampleRate / (double) hopSize));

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

    // ---- this layer's share of the spectrum ---------------------------------------
    bandLoHz = std::max (0.0, layer.bandLoHz);
    bandHiHz = std::max (0.0, layer.bandHiHz);
    hasCrossover = bandLoHz > 0.0 || bandHiHz > 0.0;
    ownAnalyzer = layer.ownAnalyzer;
    analyzerSpectrum = layer.analyzerSpectrum;
    binWeight.assign ((size_t) numBins, 1.0f);

    for (int k = 0; k < numBins; ++k)
        binWeight[(size_t) k] = (float) crossoverWeight ((double) k * df, bandLoHz, bandHiHz);

    // Grid points that carry weight, plus one on each side (bins between two grid points
    // take their gain from both).
    supportFirst = M;
    supportLast = -1;

    for (int i = 0; i < M; ++i)
    {
        if (crossoverWeight ((double) grid.freq[(size_t) i], bandLoHz, bandHiHz) > 0.0)
        {
            supportFirst = std::min (supportFirst, i);
            supportLast = i;
        }
    }

    if (supportLast < supportFirst)
    {
        supportFirst = 0;
        supportLast = M - 1;
    }

    supportFirst = std::max (0, supportFirst - 1);
    supportLast = std::min (M - 1, supportLast + 1);
    regionFirst = 0;     // the whole grid until updateDerived() narrows it
    regionLast = M - 1;

    referenceFftSize = layer.referenceFftSize;
    adaptiveNoise = referenceFftSize > fftSize;
    noiseThresholdSteady.assign (Ms, 0.0f);

    for (int c = 0; c < maxChannels; ++c)
    {
        excessMean[(size_t) c].assign (Ms, 0.0f);
        excessSquare[(size_t) c].assign (Ms, 0.0f);
    }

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
        std::fill (longMainRing[cs].begin(), longMainRing[cs].end(), 0.0f);
        std::fill (longKeyRing[cs].begin(), longKeyRing[cs].end(), 0.0f);
    }

    hopPos = 0;
    longWritePos = 0;
    longCountdown = 0;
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

    primeSpread.fill (true);
    clearLearned (0, grid.size - 1);
}

void SpectralEngine::clearLearned (int first, int last) noexcept
{
    // Forget what was learned between first and last. Peaks count as fixed until it has
    // been seen that they move (the per-frame behaviour), and the map starts empty.
    if (last < first || ltSum[0].empty())
        return;

    for (int c = 0; c < maxChannels; ++c)
    {
        const auto cs = (size_t) c;
        std::fill (ltSum[cs].begin() + first, ltSum[cs].begin() + last + 1, 0.0f);
        std::fill (ltSquare[cs].begin() + first, ltSquare[cs].begin() + last + 1, 0.0f);
        std::fill (ltWeight[cs].begin() + first, ltWeight[cs].begin() + last + 1, 0.0f);
        std::fill (occupancy[cs].begin() + first, occupancy[cs].begin() + last + 1, 1.0f);
        std::fill (fixedExcess[cs].begin() + first, fixedExcess[cs].begin() + last + 1, 0.0f);
        std::fill (fixedConfidence[cs].begin() + first, fixedConfidence[cs].begin() + last + 1, 0.0f);
        std::fill (learnState[cs].begin() + first, learnState[cs].begin() + last + 1, 0.0f);
        trendValid[cs] = false;
        mapCountdown[cs] = 0;
        learnCountdown[cs] = 0;
        std::fill (flatPrev1[cs].begin(), flatPrev1[cs].end(), -100.0f);
        std::fill (flatPrev2[cs].begin(), flatPrev2[cs].end(), -100.0f);
        std::fill (flatLevel[cs].begin(), flatLevel[cs].end(), -300.0f);
        std::fill (onsetHold[cs].begin(), onsetHold[cs].end(), 0.0f);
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

    if (longSize > 0)
    {
        // The long look keeps the detection inputs of the last longSize samples (a ring).
        const int head = std::min (H, longSize - longWritePos);

        auto feed = [&] (Buffer& ring, const float* src)
        {
            std::memcpy (ring.data() + longWritePos, src, bytes (head));
            std::memcpy (ring.data(), src + head, bytes (H - head));
        };

        for (int c = 0; c < numChannels; ++c)
            feed (longMainRing[(size_t) c], inBuf[(size_t) c].data() + (N - H));

        for (int c = 0; c < maxChannels; ++c)
            feed (longKeyRing[(size_t) c], keyBuf[(size_t) c].data() + (N - H));

        longWritePos = (longWritePos + H) % longSize;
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

    // The part of the grid to analyse: where this layer has weight, plus room for the
    // widest smoothing (the envelope window, ~2 sigma, and the detection width), so the
    // result where it counts is the same as if the whole grid had been analysed.
    if (hasCrossover)
    {
        const int margin = (int) std::ceil (2.0 * sigmaCoarse + 3.0 * sigmaFine);
        setRegion (std::max (0, supportFirst - margin), std::min (grid.size - 1, supportLast + margin));
    }
    else
    {
        setRegion (0, grid.size - 1);
    }

    // Expected random fluctuation (dB) of the smoothed spectrum of a noise-like signal.
    // One Hann-windowed bin fluctuates by ~5.6 dB; averaging n independent estimates
    // reduces that by sqrt(n). n is the time-bandwidth product (Bendat & Piersol, Random
    // Data): the detection bandwidth times the window's effective length 1/ENBW gives the
    // independent bins (at least one), and the light temporal smoothing adds 2 tau / T
    // independent looks on top. Resonances must stand out more than this to be treated.
    const double bwFactor = std::exp2 (fineOct * 0.5) - std::exp2 (-fineOct * 0.5);

    auto expectedFluctuation = [&] (int windowSize, Buffer& out)
    {
        const double windowSec = (double) windowSize / (1.5 * sampleRate);
        const double looks = 1.0 + 2.0 * (double) tuning.detTimeMs * 0.001 / windowSec;

        for (int i = 0; i < grid.size; ++i)
        {
            const double bwHz = (double) grid.freq[(size_t) i] * bwFactor;
            const double nEff = std::max (1.0, bwHz * windowSec) * looks;
            out[(size_t) i] = (float) ((double) tuning.noiseK * 5.57 / std::sqrt (nEff));
        }
    };

    expectedFluctuation (fftSize, noiseThreshold);

    // A shorter layer sees more random fluctuation than the longest one. That is real
    // for noise-like sounds, but a steady sound (a held note) does not fluctuate, and the
    // ear combines many short looks at it (Viemeister & Wakefield 1991). So the threshold
    // follows the measured spread of the excess (a constant-false-alarm-rate detector),
    // between the longest window's value (steady) and this window's (noise-like).
    if (adaptiveNoise)
        expectedFluctuation (referenceFftSize, noiseThresholdSteady);

    // The long-term spectrum's own expected fluctuation for noise-like sound (one look): the
    // frames' value, or for the long look its window's time-bandwidth product (it has no
    // temporal smoothing).
    for (int i = 0; i < grid.size; ++i)
    {
        const auto is = (size_t) i;

        if (longSize > 0)
        {
            const double bwHz = (double) grid.freq[is] * bwFactor;
            learnExpectedSd[is] = (float) (5.57 / std::sqrt (std::max (1.0, bwHz * (double) learnWindowSec)));
        }
        else
        {
            learnExpectedSd[is] = noiseThreshold[is] / tuning.noiseK;
        }
    }

    primeSpread.fill (true);
}

void SpectralEngine::setRegion (int first, int last) noexcept
{
    if (first == regionFirst && last == regionLast)
        return;

    regionFirst = first;
    regionLast = last;

    // Outside the region: no reduction and no stale detector state.
    auto clearOutside = [first, last] (Buffer& b, float value)
    {
        std::fill (b.begin(), b.begin() + first, value);
        std::fill (b.begin() + last + 1, b.end(), value);
    };

    clearOutside (gridGain, 1.0f);

    for (int c = 0; c < maxChannels; ++c)
    {
        clearOutside (detPower[(size_t) c], 0.0f);
        clearOutside (redState[(size_t) c], 0.0f);
        clearOutside (redSmoothed[(size_t) c], 0.0f);
    }

    // What was learned inside the region stays valid; the rest is stale. The reference curve
    // is laid out on the region, so it is worked out afresh.
    clearLearned (0, first - 1);
    clearLearned (last + 1, grid.size - 1);
    trendValid.fill (false);
}

void SpectralEngine::buildBandMap (std::vector<BandMapEntry>& map, const LogGrid& g, double df, int bins)
{
    // Each grid point averages the bins inside its own cell, or interpolates between the two
    // nearest bins where the cell is narrower than a bin.
    const double halfStep = std::exp2 (0.5 / (double) LogGrid::pointsPerOctave);
    map.assign ((size_t) g.size, {});

    for (int i = 0; i < g.size; ++i)
    {
        const double f = g.freq[(size_t) i];
        const int k0 = std::max (1, (int) std::ceil ((f / halfStep) / df));
        const int k1 = std::min (bins - 1, (int) std::floor ((f * halfStep) / df));
        auto& e = map[(size_t) i];

        if (k1 >= k0)
        {
            e.k0 = k0;
            e.k1 = k1;
            e.interpolate = false;
        }
        else
        {
            const double kf = f / df;
            e.k0 = std::clamp ((int) std::floor (kf), 0, bins - 2);
            e.k1 = e.k0 + 1;
            e.frac = (float) std::clamp (kf - (double) e.k0, 0.0, 1.0);
            e.interpolate = true;
        }
    }
}

void SpectralEngine::detectorPowers (StereoMode mode, const float* const* x, int numSources, int K,
                                     float* p0, float* p1) noexcept
{
    // The detection signals' power per bin: the mean of the sources (linked), each channel, or
    // mid and side. x holds two spectra (the second may repeat the first).
    switch (mode)
    {
        case StereoMode::Linked:
        {
            const float scale = 1.0f / (float) std::max (1, numSources);

            for (int k = 0; k < K; ++k)
            {
                float s = 0.0f;

                for (int c = 0; c < numSources; ++c)
                    s += x[c][2 * k] * x[c][2 * k] + x[c][2 * k + 1] * x[c][2 * k + 1];

                p0[k] = s * scale;
            }
            break;
        }

        case StereoMode::LeftRight:
        {
            for (int c = 0; c < 2; ++c)
            {
                const float* a = x[c];
                float* p = c == 0 ? p0 : p1;

                for (int k = 0; k < K; ++k)
                    p[k] = a[2 * k] * a[2 * k] + a[2 * k + 1] * a[2 * k + 1];
            }
            break;
        }

        case StereoMode::MidSide:
        case StereoMode::MidOnly:
        case StereoMode::SideOnly:
        {
            const float* a = x[0];
            const float* b = x[1];

            for (int k = 0; k < K; ++k)
            {
                const float mr = 0.5f * (a[2 * k] + b[2 * k]),     mi = 0.5f * (a[2 * k + 1] + b[2 * k + 1]);
                const float sr = 0.5f * (a[2 * k] - b[2 * k]),     si = 0.5f * (a[2 * k + 1] - b[2 * k + 1]);
                p0[k] = mr * mr + mi * mi;
                p1[k] = sr * sr + si * si;
            }
            break;
        }
    }
}

void SpectralEngine::binsToBands (const float* p, float* out, int first, int last,
                                  const std::vector<BandMapEntry>& map) const noexcept
{
    for (int i = first; i <= last; ++i)
    {
        const auto& e = map[(size_t) i];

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
    if (analyzerSpectrum)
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

    {
        const float* spectra[2] = { detSpec (0), detSpec (1) };
        detectorPowers (mode, spectra, useKey ? numKey : numChannels, K, binPower[0].data(), binPower[1].data());
    }

    switch (mode)
    {
        case StereoMode::Linked:    numDet = 1; break;
        case StereoMode::LeftRight: numDet = 2; break;
        case StereoMode::MidSide:   numDet = 2; break;
        case StereoMode::MidOnly:   detectors[0] = 0; numDet = 1; break;
        case StereoMode::SideOnly:  detectors[0] = 1; numDet = 1; break;
    }

    // ---- the long look: the long-term spectrum of the lowest layer ----------------------
    const bool learnNow = params.sourceFilter && params.depthDb > 1.0e-4f;

    if (learnNow && ! learning)
        clearLearned (0, grid.size - 1);

    learning = learnNow;

    if (learnNow && longSize > 0 && --longCountdown <= 0)
    {
        longCountdown = longFramesPerHop;
        analyseLong (mode, useKey, numKey, detectors, numDet);
    }

    for (int j = 0; j < numDet; ++j)
    {
        const auto d = (size_t) detectors[j];
        computeGains (detectors[j], binPower[d].data(), binGain[d].data());

        if (params.minimumPhase)
            makeMinimumPhase (binGain[d].data(), binGainIm[d].data());
        else
            std::fill (binGainIm[d].begin(), binGainIm[d].end(), 0.0f);

        if (hasCrossover)
            applyCrossover (binGain[d].data(), binGainIm[d].data());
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

void SpectralEngine::applyCrossover (float* gainRe, float* gainIm) const noexcept
{
    // This layer does only its share of the work: G' = 1 - w + w G. It is applied after
    // the minimum-phase step, so the shares of two adjacent layers (w and 1 - w) add up
    // to exactly the full complex gain G when they measure the same thing.
    const float* w = binWeight.data();

    for (int k = 0; k < numBins; ++k)
    {
        gainRe[k] = 1.0f + w[k] * (gainRe[k] - 1.0f);
        gainIm[k] *= w[k];
    }
}

void SpectralEngine::computeGains (int d, const float* bp, float* gains) noexcept
{
    // Only the region of the grid this layer answers for is analysed (all of it for a
    // single-resolution engine). Outside it gridGain stays 1.
    const int first = regionFirst, last = regionLast, n = last - first + 1;
    const auto ds = (size_t) d;
    binsToBands (bp, bands.data(), first, last, bandMap);

    const float hopSec = (float) hopSize / (float) sampleRate;
    const float aDet = std::exp (-hopSec / (tuning.detTimeMs * 0.001f));
    float* dp = detPower[ds].data();

    for (int i = first; i <= last; ++i)
        dp[i] = bands[(size_t) i] + (dp[i] - bands[(size_t) i]) * aDet;

    fineSmoother.gaussian (dp + first, fine.data() + first, n, sigmaFine);

    for (int i = first; i <= last; ++i)
        levelDb[(size_t) i] = powerToDb (fine[(size_t) i]);

    computeEnvelope (levelDb.data() + first, envelope.data() + first, n);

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

    // Excess above the threshold -> reduction: soft knee, ratio, smooth saturation towards
    // Depth (the maximum reduction), never deeper than overshoot times the excess.
    auto reductionFor = [&] (float x, float excess) noexcept
    {
        float y;

        if (x <= -halfKnee)      y = 0.0f;
        else if (x >= halfKnee)  y = x;
        else                     { const float t = x + halfKnee; y = t * t / (2.0f * knee); }

        const float r = ratio * y;
        const float u = r * invDepth;
        float red;

        if (hard) { const float u2 = u * u; red = r / std::sqrt (std::sqrt (1.0f + u2 * u2)); }
        else      { red = r / std::sqrt (1.0f + u * u); }

        return std::min (red, tuning.overshoot * std::max (0.0f, excess));
    };

    // ---- source and filter: what stays put, and what follows the melody ---------------
    const bool separate = params.sourceFilter && depth > 1.0e-4f;
    const float* fixedEx = fixedExcess[ds].data();
    const float* fixedConf = fixedConfidence[ds].data();
    float* occ = occupancy[ds].data();

    if (separate)
    {
        // Sparse or dense: the share of points around each point that lie between partials (far
        // below the envelope), over the envelope's own window.
        for (int i = first; i <= last; ++i)
            gapFlag[(size_t) i] = levelDb[(size_t) i] < envelope[(size_t) i] - tuning.gapDb ? 1.0f : 0.0f;

        coarseSmoother.gaussian (gapFlag.data() + first, gapShare.data() + first, n, sigmaCoarse);

        // Without a long look this layer learns from its own frames.
        if (longSize == 0)
        {
            if (--learnCountdown[ds] <= 0)
            {
                learnCountdown[ds] = learnEveryFrames;

                for (int i = first; i <= last; ++i)
                    rawLevel[(size_t) i] = powerToDb (dp[i]);

                measureNoiseLikeness (d, rawLevel.data(), envelope.data(), calibrationDb, noiseLike.data());
                learnSpectrum (d, levelDb.data(), calibrationDb, learnStepSec, noiseLike.data());
            }

            if (--mapCountdown[ds] <= 0)
            {
                mapCountdown[ds] = mapUpdateFrames;
                updateFixedMap (d);
            }
        }
    }

    // ---- masking: how much the peaks raise the ear's excitation ---------------------
    // The excitation pattern of the detection spectrum is compared with the one it would
    // have without its peaks (everything above the envelope taken down to it). A peak
    // narrower than one auditory filter, detail the ear cannot resolve, or a peak right
    // next to louder sound raises the excitation little. The ear does not hear it as a
    // resonance, so Lindra leaves it alone.
    const bool masking = params.auditoryMasking && depth > 1.0e-4f;

    if (masking)
    {
        for (int i = first; i <= last; ++i)
        {
            const auto is = (size_t) i;
            float env = envelope[is];

            // A learned fixed resonance sticks out by at least what was learned, also where a
            // single frame's envelope rides on it (in the bass).
            if (separate)
                env = std::min (env, levelDb[is] - fixedConf[i] * tuning.fixedScale * std::max (0.0f, fixedEx[i]));

            const float envPower = std::exp (env * 0.23025850929940458f);   // 10^(dB / 10)
            finePower[is] = fine[is] * cellHz[is];
            basePower[is] = std::min (fine[is], envPower) * cellHz[is];
        }

        auditory::excitationPattern (finePower.data() + first, camDecay.data() + first, camWidth.data() + first, n,
                                     excFine.data() + first, excForward.data() + first, excScratch.data() + first);
        auditory::excitationPattern (basePower.data() + first, camDecay.data() + first, camWidth.data() + first, n,
                                     excBase.data() + first, excForward.data() + first, excScratch.data() + first);

        for (int i = first; i <= last; ++i)
        {
            const auto is = (size_t) i;
            audible[is] = 10.0f * std::log10 (std::max (excFine[is], 1.0e-30f) / std::max (excBase[is], 1.0e-30f));
        }
    }

    const float bSpread = 1.0f - std::exp (-hopSec / (tuning.spreadTimeMs * 0.001f));
    float* m1 = excessMean[ds].data();
    float* m2 = excessSquare[ds].data();

    if (adaptiveNoise && primeSpread[ds])
    {
        // Start from the noise-like assumption: steadiness has to be measured first.
        for (int i = first; i <= last; ++i)
        {
            const float s = noiseThreshold[(size_t) i] / tuning.noiseK * tuning.noiseSpreadRatio;
            m1[i] = 0.0f;
            m2[i] = s * s;
        }

        primeSpread[ds] = false;
    }

    const float aPersist = 1.0f - std::exp (-hopSec / tuning.persistTimeSec);

    for (int i = first; i <= last; ++i)
    {
        const auto is = (size_t) i;
        const float raw = levelDb[is] - envelope[is];
        float noise = noiseThreshold[is];

        if (adaptiveNoise)
        {
            m1[i] += (raw - m1[i]) * bSpread;
            m2[i] += (raw * raw - m2[i]) * bSpread;
            const float spread = std::sqrt (std::max (0.0f, m2[i] - m1[i] * m1[i]));
            noise = std::clamp (tuning.noiseK * spread / tuning.noiseSpreadRatio, noiseThresholdSteady[is], noiseThreshold[is]);
        }

        float reduction = 0.0f, learned = 0.0f;

        if (depth > 1.0e-4f)
        {
            const float excess = raw + sensOffset[is];
            reduction = reductionFor (excess - threshold - noise, excess);
            const float floorW = std::clamp ((levelDb[is] + calibrationDb - tuning.floorLoDb) * floorRange, 0.0f, 1.0f);

            if (separate)
            {
                // A partial that follows the melody: in a sparse spectrum (isolated partials, where
                // a single frame's envelope lies between them) a peak counts as far as it keeps
                // showing up at the same frequency. How often it does is measured while there is
                // sound, over about a second.
                const float peakHere = std::clamp ((raw - noise - 0.5f) * 0.5f, 0.0f, 1.0f);
                occ[i] += aPersist * floorW * (peakHere - occ[i]);
                const float keep = smoothstep ((occ[i] - tuning.occupancyLo) / (tuning.occupancyHi - tuning.occupancyLo));
                const float sparse = smoothstep ((gapShare[is] - tuning.sparseLo) / (tuning.sparseHi - tuning.sparseLo));
                reduction *= 1.0f - sparse * (1.0f - keep);

                // A fixed resonance learned from the long-term spectrum. It has passed its own test
                // of significance, so the per-frame noise allowance does not apply. Lindra cuts at
                // least this much (after attack/release, below); where a single frame sees more, it
                // cuts more. In the bass a single frame cannot see it at all.
                const float c = fixedConf[i];

                if (c > 0.0f)
                {
                    const float fixedDb = tuning.fixedScale * fixedEx[i] + sensOffset[is];
                    learned = reductionFor (fixedDb - threshold - (1.0f - c) * tuning.fixedOffDb, fixedDb);
                }
            }

            // Only as much as the ear can hear (the band curve moves this limit too).
            float weight = sensWeight[is] * floorW;

            if (masking)
            {
                const float t = std::clamp ((audible[is] + sensOffset[is] - tuning.audibleLoDb)
                                              / (tuning.audibleHiDb - tuning.audibleLoDb), 0.0f, 1.0f);
                weight *= t * t * (3.0f - 2.0f * t);
            }

            reduction *= weight;
            learned *= weight;
        }

        target[is] = reduction;
        learnTarget[is] = learned;
    }

    // ---- attack / release per grid point -----------------------------------------
    const float aAtt = std::exp (-hopSec / std::max (1.0e-4f, params.attackMs * 0.001f));
    const float aRel = std::exp (-hopSec / std::max (1.0e-4f, params.releaseMs * 0.001f));
    float* rs = redState[ds].data();
    float* ls = learnState[ds].data();

    for (int i = first; i <= last; ++i)
    {
        const auto is = (size_t) i;
        const float t = target[is], s = rs[i];
        rs[i] = t + (s - t) * (t > s ? aAtt : aRel);
        const float tl = learnTarget[is], sl = ls[i];
        ls[i] = tl + (sl - tl) * (tl > sl ? aAtt : aRel);
        target[is] = std::max (rs[i], ls[i]);     // at least what was learned
    }

    // ---- smooth across frequency: limits how narrow a cut can be ----------------
    float* sm = redSmoothed[ds].data();
    redSmoother.gaussian (target.data() + first, sm + first, n, sigmaRed);

    for (int i = first; i <= last; ++i)
    {
        sm[i] = std::clamp (sm[i], 0.0f, tuning.maxReductionDb);
        gridGain[(size_t) i] = dbToGain (-sm[i]);
    }

    // A learned resonance can be narrower than this layer's bins (in the bass). Each bin then
    // cuts as deep as the learned cut within its own width, so the resonance is cut as much as
    // one the bins resolve. From Normal up the bins are still narrower than the ear's filters
    // there; at Low Latency they are wider, and so is the cut.
    float* learnedSmoothed = learnTarget.data();

    if (separate)
        redSmoother.gaussian (ls + first, learnedSmoothed + first, n, sigmaRed);

    gains[0] = 1.0f;

    for (int k = 1; k < numBins; ++k)
    {
        const auto ks = (size_t) k;
        const auto i0 = (size_t) binGridIndex[ks];
        float g = gridGain[i0] + (gridGain[i0 + 1] - gridGain[i0]) * binGridFrac[ks];

        if (separate)
        {
            const int a = std::max (first, binCellFirst[ks]), b = std::min (last, binCellLast[ks]);
            float deepest = 0.0f;

            for (int i = a; i <= b; ++i)
                deepest = std::max (deepest, learnedSmoothed[i]);

            if (deepest > 0.01f)
                g = std::min (g, dbToGain (-std::min (deepest, tuning.maxReductionDb)));
        }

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
void SpectralEngine::learnSpectrum (int d, const float* level, float levelCalibrationDb, float stepSec,
                                    const float* noiseLikeness) noexcept
{
    // Source and filter (Fant 1960). Dense excitation (noise-like: breath, cymbals, distortion,
    // room tone, a full mix) samples the fixed filter (body, room, microphone) at every
    // frequency in every frame, so its long-term spectrum shows the filter. Isolated partials
    // only sample it at the notes: their long-term spectrum shows where the notes were (most of
    // all the fundamentals), not the filter. So only dense parts of the spectrum teach. The
    // level is taken relative to the frame's mean level, so louder and softer passages count
    // alike.
    const int first = regionFirst, last = regionLast;
    const auto ds = (size_t) d;
    const float floorRange = 1.0f / (tuning.floorHiDb - tuning.floorLoDb);
    auto presence = [&] (int i) { return std::clamp ((level[i] + levelCalibrationDb - tuning.floorLoDb) * floorRange, 0.0f, 1.0f); };

    double sum = 0.0, weight = 0.0;

    for (int i = supportFirst; i <= supportLast; ++i)
    {
        const float w = presence (i);
        sum += (double) (w * level[i]);
        weight += (double) w;
    }

    if (weight <= 0.5)   // a (nearly) silent frame teaches nothing
        return;

    const float frameMean = (float) (sum / weight);
    const float a = 1.0f - std::exp (-stepSec / tuning.learnTimeSec);
    float* s1 = ltSum[ds].data();
    float* s2 = ltSquare[ds].data();
    float* sw = ltWeight[ds].data();

    // Presence-weighted running means: sum / weight is the mean of what was heard.
    for (int i = first; i <= last; ++i)
    {
        const float alpha = a * presence (i) * noiseLikeness[i];
        const float q = level[i] - frameMean;
        s1[i] += alpha * (q - s1[i]);
        s2[i] += alpha * (q * q - s2[i]);
        sw[i] += alpha * (1.0f - sw[i]);
    }
}

void SpectralEngine::analyseLong (StereoMode mode, bool useKey, int numKey, const int* det, int numDet) noexcept
{
    // The long look: the detection inputs of the last longSize samples through a Hann window,
    // the detectors' power, then per detector the same grid and detection width as the frames.
    const int L = longSize, head = L - longWritePos;   // the oldest sample is at longWritePos
    const int sources = useKey ? numKey : numChannels;

    for (int c = 0; c < sources; ++c)
    {
        const float* ring = (useKey ? longKeyRing : longMainRing)[(size_t) c].data();
        float* buf = longSpectrum[(size_t) c].data();
        juce::FloatVectorOperations::multiply (buf, ring + longWritePos, longWindow.data(), head);
        juce::FloatVectorOperations::multiply (buf + head, ring, longWindow.data() + head, longWritePos);
        std::fill (buf + L, buf + 2 * L, 0.0f);
        longFft->performRealOnlyForwardTransform (buf, true);
    }

    const float* spectra[2] = { longSpectrum[0].data(), longSpectrum[(size_t) std::min (1, sources - 1)].data() };
    detectorPowers (mode, spectra, sources, longNumBins, longPower[0].data(), longPower[1].data());

    const int first = regionFirst, last = regionLast, n = last - first + 1;
    const float stepSec = (float) longHop / (float) sampleRate;

    for (int j = 0; j < numDet; ++j)
    {
        const int d = det[j];
        binsToBands (longPower[(size_t) d].data(), longBands.data(), first, last, longBandMap);
        fineSmoother.gaussian (longBands.data() + first, longFine.data() + first, n, sigmaFine);

        for (int i = first; i <= last; ++i)
            longLevel[(size_t) i] = powerToDb (longFine[(size_t) i]);

        // Sparse or dense, as the long look sees it (it resolves partials the frames do not).
        computeEnvelope (longLevel.data() + first, longEnvelope.data() + first, n);

        for (int i = first; i <= last; ++i)
            rawLevel[(size_t) i] = powerToDb (longBands[(size_t) i]);

        measureNoiseLikeness (d, rawLevel.data(), longEnvelope.data(), longCalibrationDb, noiseLike.data());
        learnSpectrum (d, longLevel.data(), longCalibrationDb, stepSec, noiseLike.data());
        updateFixedMap (d);
    }
}

void SpectralEngine::measureNoiseLikeness (int d, const float* raw, const float* env, float levelCalibrationDb,
                                           float* out) noexcept
{
    // Noise-like or tonal excitation, for the learning: the spectral flatness (geometric over
    // arithmetic mean power, the tonality measure of Johnston 1988 and MPEG-7) within about one
    // and a half auditory filters, of the spectrum relative to its envelope, in the analysis' own
    // resolution before any smoothing (which would fill the gaps between partials). Noise is
    // nearly flat; partials, even several notes at once, leave deep gaps. Where a note changes
    // inside the window the gaps fill for a moment, so noise-like has to hold for three looks.
    // A look with an onset in it is not stationary (a starting note's partials spread out), and
    // silence says nothing: neither counts as noise-like.
    constexpr int step = envelopeDecimation;
    constexpr float ln10over10 = 0.23025850929940458f;
    const int first = regionFirst, last = regionLast;
    const int nd = (last - first) / step + 1;
    float* fdb = flatDb.data();
    float* fp = flatPower.data();
    float* z = flatZ.data();
    float* lv = flatScratchLevel.data();

    for (int k = 0; k < nd; ++k)
    {
        const int a = first + k * step, b = std::min (last + 1, a + step);
        float sDb = 0.0f, sP = 0.0f, zz = 0.0f, sL = 0.0f;

        for (int i = a; i < b; ++i)
        {
            const float rel = std::clamp (raw[i] - env[i], -40.0f, 20.0f);
            sDb += rel;
            sP += std::exp (rel * ln10over10);
            sL += std::exp (std::max (raw[i], -200.0f) * ln10over10);
            zz += camOfPoint[(size_t) i];
        }

        const float count = (float) (b - a);
        fdb[k] = sDb / count;
        fp[k] = sP / count;
        lv[k] = sL / count;
        z[k] = zz / count;
    }

    const float reach = tuning.flatReachCam, invReach2 = 1.0f / (reach * reach);
    float* res = mapScratch.data();

    for (int k = 0; k < nd; ++k)
    {
        // A smooth bell (triweight) over +-reach.
        float w0 = 0.0f, wDb = 0.0f, wP = 0.0f, wL = 0.0f;

        auto add = [&] (int j)
        {
            const float u = 1.0f - (z[j] - z[k]) * (z[j] - z[k]) * invReach2, w = u * u * u;
            w0 += w;
            wDb += w * fdb[j];
            wP += w * fp[j];
            wL += w * lv[j];
        };

        for (int j = k; j >= 0 && z[k] - z[j] < reach; --j)    add (j);
        for (int j = k + 1; j < nd && z[j] - z[k] < reach; ++j) add (j);

        const auto ks = (size_t) k;
        const auto ds = (size_t) d;
        const float level = 10.0f * std::log10 (std::max (wL / w0, 1.0e-30f));
        const bool silent = level + levelCalibrationDb < tuning.floorLoDb;

        if (level - flatLevel[ds][ks] > tuning.onsetRiseDb)
            onsetHold[ds][ks] = (float) onsetHoldLooks;

        flatLevel[ds][ks] = level;

        const float now = silent ? -100.0f : wDb / w0 - 10.0f * std::log10 (std::max (wP / w0, 1.0e-12f));
        const float flatness = std::min (now, std::min (flatPrev1[ds][ks], flatPrev2[ds][ks]));
        flatPrev2[ds][ks] = flatPrev1[ds][ks];
        flatPrev1[ds][ks] = now;
        res[k] = onsetHold[ds][ks] > 0.0f ? 0.0f
                                          : smoothstep ((flatness - tuning.flatTonalDb) / (tuning.flatNoiseDb - tuning.flatTonalDb));
        onsetHold[ds][ks] = std::max (0.0f, onsetHold[ds][ks] - 1.0f);
    }

    for (int i = first; i <= last; ++i)
    {
        const float pos = ((float) (i - first) + 0.5f) / (float) step - 0.5f;
        const int k0 = std::clamp ((int) std::floor (pos), 0, std::max (0, nd - 2));
        const int k1 = std::min (nd - 1, k0 + 1);
        const float frac = std::clamp (pos - (float) k0, 0.0f, 1.0f);
        out[i] = res[k0] + (res[k1] - res[k0]) * frac;
    }
}

void SpectralEngine::updateFixedMap (int d) noexcept
{
    constexpr int step = envelopeDecimation;
    const int first = regionFirst, last = regionLast;
    const int nd = (last - first) / step + 1;
    const auto ds = (size_t) d;
    const float* s1 = ltSum[ds].data();
    const float* s2 = ltSquare[ds].data();
    const float* sw = ltWeight[ds].data();
    float* mean = mapMean.data();
    float* sd = mapStd.data();
    float* wt = mapWeight.data();
    float* z = mapZ.data();
    float* fit = mapFit.data();
    float* rw = mapW.data();
    float* T = ltTrend[ds].data();
    constexpr float minWeight = 0.2f;   // points heard for less than about half a second are not used

    // ---- 1. every 4th point: the long-term level, its spread, how much has been learned ----
    for (int k = 0; k < nd; ++k)
    {
        const int a = first + k * step, b = std::min (last + 1, a + step);
        float m1 = 0.0f, v = 0.0f, w = 0.0f, zz = 0.0f;

        for (int i = a; i < b; ++i)
        {
            // The spread over time at each point (not across the points: a line in the
            // spectrum would count as fluctuation).
            if (sw[i] > 1.0e-6f)
            {
                const float mu = s1[i] / sw[i];
                v += std::max (0.0f, s2[i] - sw[i] * mu * mu);
            }

            m1 += s1[i];
            w += sw[i];
            zz += camOfPoint[(size_t) i];
        }

        const float count = (float) (b - a);
        wt[k] = w / count;
        z[k] = zz / count;
        mean[k] = w > 1.0e-6f ? m1 / w : 0.0f;
        sd[k] = w > 1.0e-6f ? std::sqrt (v / w) : 0.0f;
    }

    // ---- 2. the reference: local-linear on the ERB-number scale, leaving out each point's own
    //         neighbourhood (so it does not ride on a bump there), robust against other bumps
    //         and dips. Kept between updates, so two passes refine it.
    const float sigma = tuning.trendSigmaCam, gap = tuning.trendGapCam, reach = 3.0f * sigma;
    const float inv2s2 = 1.0f / (2.0f * sigma * sigma);

    auto biweight = [] (float residual)
    {
        const float u = residual > 0.0f ? std::min (1.0f, residual / tuning.trendPositiveDb)
                                         : std::min (1.0f, -residual / tuning.trendNegativeDb);
        const float w = 1.0f - u * u;
        return std::max (w * w, 1.0e-3f);
    };

    int passes = 2;

    if (! trendValid[ds])
    {
        for (int k = 0; k < nd; ++k)
        {
            T[k] = mean[k];
            rw[k] = wt[k] > minWeight ? 1.0f : 0.0f;
        }

        passes = 4;
    }
    else
    {
        for (int k = 0; k < nd; ++k)
            rw[k] = wt[k] > minWeight ? biweight (mean[k] - T[k]) : 0.0f;
    }

    for (int pass = 0; pass < passes; ++pass)
    {
        for (int k = 0; k < nd; ++k)
        {
            double s0 = 0.0, sx = 0.0, sxx = 0.0, sy = 0.0, sxy = 0.0;

            const int centre = std::min (last, first + k * step + step / 2);
            const float gapBelow = std::max (gap, lobeBelowCam[(size_t) centre]);
            const float gapAbove = std::max (gap, lobeAboveCam[(size_t) centre]);
            const float reachBelow = gapBelow + 2.0f * sigma, reachAbove = gapAbove + 2.0f * sigma;

            auto add = [&] (int j)
            {
                const float dz = z[j] - z[k];

                if ((dz < 0.0f ? -dz < gapBelow : dz < gapAbove) || rw[j] <= 0.0f)
                    return;

                const double g = (double) (std::exp (-dz * dz * inv2s2) * rw[j]);
                s0 += g;
                sx += g * dz;
                sxx += g * dz * dz;
                sy += g * mean[j];
                sxy += g * dz * mean[j];
            };

            for (int j = k - 1; j >= 0 && z[k] - z[j] <= std::max (reach, reachBelow); --j)  add (j);
            for (int j = k + 1; j < nd && z[j] - z[k] <= std::max (reach, reachAbove); ++j)  add (j);

            if (s0 <= 1.0e-9)
            {
                fit[k] = T[k];
                continue;
            }

            const double mx = sx / s0, my = sy / s0, vx = sxx / s0 - mx * mx;
            const double slope = vx > 1.0e-6 ? (sxy / s0 - mx * my) / vx : 0.0;
            fit[k] = (float) (my - slope * mx);
        }

        for (int k = 0; k < nd; ++k)
        {
            T[k] = fit[k];
            rw[k] = wt[k] > minWeight ? biweight (mean[k] - T[k]) : 0.0f;
        }
    }

    trendValid[ds] = true;

    // ---- 3. per point: the bump over the reference and how sure Lindra is that it is a fixed
    //         resonance: the long-term spectrum around it is as smooth as dense sound (not
    //         shaped by notes), the excitation fluctuates like dense sound (not a held tone),
    //         the bump is significant, it has measured spectrum on both sides to stand out
    //         from (not the very bottom or top), and enough has been heard.
    const float looks = 2.0f * tuning.learnTimeSec / std::max (learnWindowSec, learnStepSec);   // independent looks in the running mean
    float zLo = 0.0f, zHi = -1.0f;

    for (int k = 0; k < nd; ++k)
    {
        if (wt[k] > minWeight)
        {
            if (zHi < zLo) zLo = z[k];
            zHi = z[k];
        }
    }

    for (int k = 0; k < nd; ++k)
    {
        int count = 0;
        const int centre = std::min (last, first + k * step + step / 2);
        const float gapBelow = std::max (gap, lobeBelowCam[(size_t) centre]);
        const float gapAbove = std::max (gap, lobeAboveCam[(size_t) centre]);
        const float coverBelow = (z[k] - gapBelow - zLo) / tuning.sideCoverCam;
        const float coverAbove = (zHi - z[k] - gapAbove) / tuning.sideCoverCam;
        const float sides = smoothstep (std::min (coverBelow, coverAbove));

        // A resonance also stands out against each side on its own (the robust mean level just
        // beyond its neighbourhood). Where the spectrum falls off on one side (a roll-off, the end
        // of a series of partials) the other side is as high as the point: a shoulder, not a bump.
        float sideSum[2] = {}, sideLevel[2] = {};
        float sideWeight[2] = {};

        for (int j = k - 1; j >= 0 && z[k] - z[j] <= gapBelow + 2.0f * sigma; --j)
        {
            const float dz = z[j] - z[k];

            if (-dz >= gapBelow && rw[j] > 0.0f)
            {
                const float g = std::exp (-dz * dz * inv2s2) * rw[j];
                sideSum[0] += g * mean[j];
                sideWeight[0] += g;
            }
        }

        for (int j = k + 1; j < nd && z[j] - z[k] <= gapAbove + 2.0f * sigma; ++j)
        {
            const float dz = z[j] - z[k];

            if (dz >= gapAbove && rw[j] > 0.0f)
            {
                const float g = std::exp (-dz * dz * inv2s2) * rw[j];
                sideSum[1] += g * mean[j];
                sideWeight[1] += g;
            }
        }

        for (int side = 0; side < 2; ++side)
            sideLevel[side] = sideWeight[side] > 1.0e-6f ? mean[k] - sideSum[side] / sideWeight[side] : 1.0e6f;

        const float standsOut = smoothstep (std::min (sideLevel[0], sideLevel[1]) / tuning.fixedRampDb);
        const float innerBelow = std::max (tuning.roughInnerCam, lobeBelowCam[(size_t) centre]);
        const float innerAbove = std::max (tuning.roughInnerCam, lobeAboveCam[(size_t) centre]);
        const float spanCam = tuning.roughOuterCam - tuning.roughInnerCam;

        for (int j = k - 1; j >= 0 && z[k] - z[j] <= innerBelow + spanCam; --j)
            if (wt[j] > minWeight && z[k] - z[j] >= innerBelow) mapScratch[(size_t) count++] = std::abs (mean[j] - T[j]);

        for (int j = k + 1; j < nd && z[j] - z[k] <= innerAbove + spanCam; ++j)
            if (wt[j] > minWeight && z[j] - z[k] >= innerAbove) mapScratch[(size_t) count++] = std::abs (mean[j] - T[j]);

        float rough = 1.0e6f;

        if (count > 0)
        {
            std::nth_element (mapScratch.begin(), mapScratch.begin() + count / 2, mapScratch.begin() + count);
            rough = mapScratch[(size_t) (count / 2)];
        }

        const float expectedSd = std::max (0.1f, learnExpectedSd[(size_t) centre]);
        const float excess = mean[k] - T[k];
        const float se = sd[k] / std::sqrt (std::max (1.0f, looks * wt[k]));

        const float sure = smoothstep ((excess - std::max (tuning.fixedMinDb, 3.0f * se)) / tuning.fixedRampDb);
        const float smooth = 1.0f - smoothstep ((rough - tuning.roughLoDb) / (tuning.roughHiDb - tuning.roughLoDb));
        const float dense = smoothstep ((sd[k] / expectedSd - tuning.steadyLo) / (tuning.steadyHi - tuning.steadyLo));
        const float heard = smoothstep ((wt[k] - minWeight) / 0.3f);

        mapExcess[(size_t) k] = excess;
        mapConf[(size_t) k] = wt[k] > minWeight ? sure * smooth * dense * heard * sides * standsOut : 0.0f;
    }

    // ---- 4. back to every grid point ------------------------------------------------
    float* fe = fixedExcess[ds].data();
    float* fc = fixedConfidence[ds].data();

    for (int i = first; i <= last; ++i)
    {
        const float pos = ((float) (i - first) + 0.5f) / (float) step - 0.5f;
        const int k0 = std::clamp ((int) std::floor (pos), 0, std::max (0, nd - 2));
        const int k1 = std::min (nd - 1, k0 + 1);
        const float frac = std::clamp (pos - (float) k0, 0.0f, 1.0f);
        fe[i] = mapExcess[(size_t) k0] + (mapExcess[(size_t) k1] - mapExcess[(size_t) k0]) * frac;
        fc[i] = mapConf[(size_t) k0] + (mapConf[(size_t) k1] - mapConf[(size_t) k0]) * frac;
    }
}

//==============================================================================
void SpectralEngine::accumulateAnalyzer (int numDet, const int* det) noexcept
{
    const float inv = 1.0f / (float) std::max (1, numDet);

    if (analyzerSpectrum)
    {
        const int M = grid.size;
        binsToBands (displayBinPower.data(), displayBands.data(), 0, M - 1, bandMap);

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
    }
    else
    {
        for (int i = regionFirst; i <= regionLast; ++i)
        {
            const auto is = (size_t) i;
            float red = 0.0f;

            for (int j = 0; j < numDet; ++j)
                red += redSmoothed[(size_t) det[j]][is];

            anaRed[is] += red * inv;
        }
    }

    ++anaCount;

    if (ownAnalyzer && anaCount >= anaPublishEvery)
        publishAnalyzer();
}

SpectralEngine::AnalyzerData SpectralEngine::getAnalyzerData() const noexcept
{
    AnalyzerData d;
    d.inputPower = analyzerSpectrum ? anaIn.data() : nullptr;
    d.reductionSum = anaRed.data();
    d.frames = anaCount;
    d.first = analyzerSpectrum ? 0 : regionFirst;
    d.last = analyzerSpectrum ? grid.size - 1 : regionLast;
    d.calibrationDb = calibrationDb;
    return d;
}

void SpectralEngine::clearAnalyzerData() noexcept
{
    std::fill (anaIn.begin(), anaIn.end(), 0.0f);
    std::fill (anaOut.begin(), anaOut.end(), 0.0f);
    std::fill (anaRed.begin(), anaRed.end(), 0.0f);
    anaCount = 0;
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

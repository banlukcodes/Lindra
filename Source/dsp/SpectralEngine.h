#pragma once

#include <juce_dsp/juce_dsp.h>

#include <array>
#include <memory>
#include <vector>

#include "AnalyzerData.h"
#include "GridSmoother.h"
#include "LogGrid.h"

namespace lindra
{
enum class StereoMode { Linked = 0, LeftRight, MidSide, MidOnly, SideOnly };
enum class Resolution { LowLatency = 0, Normal, High, Max };

struct EngineParams
{
    float depthDb     = 6.0f;   // 0..24 dB
    float sharpness   = 0.5f;   // 0..1
    float selectivity = 0.4f;   // 0..1
    float attackMs    = 5.0f;
    float releaseMs   = 80.0f;
    bool  hardMode    = false;
    StereoMode stereoMode = StereoMode::Linked;
    bool  useSidechain = false;
    bool  minimumPhase = true;  // false = linear (zero) phase
    bool  auditoryMasking = true; // false = treat peaks the ear cannot hear too (for comparisons)
    bool  sourceFilter = true;    // false = no separation of fixed resonances from moving partials (for comparisons)
};

/** Dynamic resonance suppressor.

    Signal flow per STFT frame (Hann analysis + Hann synthesis, 16x overlap by default):
      1. Power spectrum of the detection signal (main or sidechain, linked/LR/MS).
      2. Mapped onto a 1/64-octave grid and lightly smoothed in time.
      3. "Fine" spectrum: Gaussian smoothing whose width (octaves) is set by Sharpness.
      4. "Envelope": robust, locally linear fit of the fine spectrum (in dB) over a
         wider window. Peaks and roll-offs are down-weighted, so the envelope follows
         the natural tilt of the sound instead of the resonances themselves.
      5. Excess = fine - envelope (+ band sensitivity). A soft-knee curve turns the
         excess above the Selectivity threshold into a reduction, scaled by Depth.
         A statistical threshold stops random noise fluctuations from being treated
         as resonances.
      6. Masking: a peak counts only as far as it raises the ear's excitation pattern.
      7. Source and filter (Fant 1960): a fixed resonance stays at the same frequency while
         the notes change. A long-term spectrum learns fixed resonances that a single frame
         cannot see (the bass). It is measured through a long window: a fixed resonance does
         not change, so that costs no latency and resolves the bass as finely as the ear.
         Only noise-like excitation teaches (spectral flatness, Johnston 1988): it samples
         the filter at every frequency, while notes only show where they were. Silence and
         onsets do not teach. Lindra cuts at least what it has learned. In a sparse spectrum
         a peak that does not keep showing up at the same frequency (a partial that follows
         the melody) is spared.
      8. Per-point attack/release, Gaussian smoothing across frequency (limits how
         narrow a cut can be), then applied as a zero-phase gain to every bin.

    Latency equals the FFT size. All processing after prepare() is allocation-free.

    The engine can also run as one layer of MultiResolutionEngine: then it has its own
    FFT size and only answers for part of the spectrum (see Layer). */
class SpectralEngine
{
public:
    static constexpr int maxChannels = 2;
    static constexpr int defaultOverlap = 16;

    /** Width of the hand-over between two layers: +-1.5 Cam, i.e. three auditory filters. */
    static constexpr double crossoverHalfWidthCam = 1.5;

    /** Set-up of one layer of a multi-resolution engine. The defaults give the classic
        single-resolution engine that covers the whole spectrum. */
    struct Layer
    {
        int fftSize = 0;                    // 0 = fftSizeFor (resolution, sampleRate)
        int overlap = defaultOverlap;       // hop = fftSize / overlap (at least 4)
        double bandLoHz = 0.0;              // crossover to the next longer layer (0 = none)
        double bandHiHz = 0.0;              // crossover to the next shorter layer (0 = none)
        int referenceFftSize = 0;           // the longest layer: a steady sound may use its confidence
        bool ownAnalyzer = true;            // false: the owner merges the analyser data
        bool analyzerSpectrum = true;       // false: only the reduction is collected
    };

    void prepare (double sampleRate, Resolution resolution, int numMainChannels);
    void prepare (double sampleRate, Resolution resolution, int numMainChannels, const Layer& layer);
    void reset() noexcept;

    bool isPrepared() const noexcept            { return prepared; }
    int getLatencySamples() const noexcept      { return fftSize; }
    int getFftSize() const noexcept             { return fftSize; }
    int getHopSize() const noexcept             { return hopSize; }
    int getNumChannels() const noexcept         { return numChannels; }
    Resolution getResolution() const noexcept   { return resolution; }
    double getSampleRate() const noexcept       { return sampleRate; }
    const LogGrid& getGrid() const noexcept     { return grid; }

    void setParams (const EngineParams& p) noexcept   { params = p; }
    const EngineParams& getParams() const noexcept    { return params; }

    /** Band-section curve on the grid: threshold offset (dB) and processing weight (0..1). */
    void setSensitivity (const float* offsetDb, const float* weight, int numPoints) noexcept;

    /** io holds the main input and is replaced by the wet signal, delayed by the latency.
        dryOut receives the latency-aligned dry signal. key may be nullptr. */
    void process (float* const* io, int numIoChannels,
                  const float* const* key, int numKeyChannels,
                  float* const* dryOut, int numSamples) noexcept;

    AnalyzerExchange& getAnalyzer() noexcept    { return analyzer; }

    /** Analyser data collected since the last clearAnalyzerData(), for an owner that
        merges several layers (Layer::ownAnalyzer = false). */
    struct AnalyzerData
    {
        const float* inputPower = nullptr;   // max-hold input power per grid point (if collected)
        const float* reductionSum = nullptr; // sum of the reduction (dB) per frame and grid point
        int frames = 0;
        int first = 0, last = -1;            // grid points where the reduction is valid
        float calibrationDb = 0.0f;          // add to 10 log10 (power) to get dBFS
    };

    AnalyzerData getAnalyzerData() const noexcept;
    void clearAnalyzerData() noexcept;

    /** How much of the work a layer with these crossovers does at a frequency (0..1).
        The weights of adjacent layers add up to exactly 1. */
    static double crossoverWeight (double hz, double bandLoHz, double bandHiHz) noexcept;

    static int fftSizeFor (Resolution resolution, double sampleRate) noexcept;

private:
    void advanceFrame() noexcept;
    void processFrame() noexcept;
    void computeGains (int detector, const float* binPowerIn, float* gainsOut) noexcept;
    void makeMinimumPhase (float* gainRe, float* gainIm) noexcept;
    void applyCrossover (float* gainRe, float* gainIm) const noexcept;
    void computeEnvelope (const float* level, float* env, int n) noexcept;
    void learnSpectrum (int detector, const float* level, float levelCalibrationDb, float stepSec,
                        const float* noiseLike) noexcept;
    void measureNoiseLikeness (int detector, const float* rawLevelDb, const float* envelopeDb, float levelCalibrationDb,
                               float* noiseLikeOut) noexcept;
    void analyseLong (StereoMode mode, bool useKey, int numKey, const int* detectors, int numDetectors) noexcept;
    void updateFixedMap (int detector) noexcept;
    void clearLearned (int first, int last) noexcept;
    void updateDerived() noexcept;
    void setRegion (int first, int last) noexcept;
    struct BandMapEntry { int k0 = 0, k1 = 0; float frac = 0.0f; bool interpolate = false; };
    static void buildBandMap (std::vector<BandMapEntry>& map, const LogGrid& grid, double binHz, int numBins);
    static void detectorPowers (StereoMode mode, const float* const* spectra, int numSources, int numBins,
                                float* power0, float* power1) noexcept;
    void binsToBands (const float* binPowerIn, float* bandsOut, int first, int last,
                      const std::vector<BandMapEntry>& map) const noexcept;
    void accumulateAnalyzer (int numDetectors, const int* detectors) noexcept;
    void publishAnalyzer() noexcept;
    void clearDetectorState() noexcept;

    using Buffer = std::vector<float>;

    EngineParams params;
    double sampleRate = 48000.0;
    Resolution resolution = Resolution::Normal;
    int numChannels = 2, fftOrder = 11, fftSize = 2048, overlap = defaultOverlap, hopSize = 128, numBins = 1025;
    bool prepared = false;

    // Layer set-up: the crossovers, the weight of this layer per bin, and the part of
    // the grid that has to be analysed (the weighted part plus room for the smoothing).
    double bandLoHz = 0.0, bandHiHz = 0.0;
    bool hasCrossover = false, ownAnalyzer = true, analyzerSpectrum = true;
    Buffer binWeight;
    int supportFirst = 0, supportLast = 0, regionFirst = 0, regionLast = 0;

    // Measured spread of the excess per grid point (running mean and mean square), for
    // the steadiness-adaptive noise threshold of a shorter layer.
    int referenceFftSize = 0;
    bool adaptiveNoise = false;
    Buffer noiseThresholdSteady;
    std::array<Buffer, maxChannels> excessMean, excessSquare;
    std::array<bool, maxChannels> primeSpread {};

    // Masking model: per grid point the decay of the auditory filter skirt from the previous
    // point and the Cam width (auditory::prepareExcitation), the Hz width (relative), the
    // work buffers and the result: how much the peaks raise the excitation (dB).
    Buffer camDecay, camWidth, cellHz, finePower, basePower, excFine, excBase, excForward, excScratch, audible;

    // Source and filter: per detector the long-term spectrum (presence-weighted running means of
    // the level relative to the frame's mean level, of its square, and of the presence itself),
    // how often a peak shows up at each point, the learned fixed-resonance excess with its
    // confidence, and the learned reduction after attack/release. The map is worked out on every
    // 4th grid point, 25..40 times a second; the reference curve is kept between updates.
    std::array<Buffer, maxChannels> ltSum, ltSquare, ltWeight, occupancy, fixedExcess, fixedConfidence, ltTrend, learnState;
    std::array<int, maxChannels> mapCountdown {};
    std::array<bool, maxChannels> trendValid {};
    Buffer camOfPoint, lobeBelowCam, lobeAboveCam, gapFlag, gapShare, learnTarget, learnExpectedSd, rawLevel, noiseLike;
    Buffer flatDb, flatPower, flatZ, flatScratchLevel;
    std::array<Buffer, maxChannels> flatPrev1, flatPrev2, flatLevel, onsetHold;   // the last two looks' flatness, level, onsets
    int onsetHoldLooks = 4;
    Buffer mapMean, mapStd, mapWeight, mapZ, mapFit, mapW, mapExcess, mapConf, mapScratch;
    int mapUpdateFrames = 8, learnEveryFrames = 1;
    std::array<int, maxChannels> learnCountdown {};
    float learnWindowSec = 0.03f, learnStepSec = 0.01f;
    bool learning = false;

    // The long look (lowest layer, when its own window is shorter): the detection inputs of the
    // last longSize samples, analysed every longHop samples for the long-term spectrum only.
    int longSize = 0, longHop = 0, longNumBins = 0, longWritePos = 0, longFramesPerHop = 1, longCountdown = 0;
    float longCalibrationDb = 0.0f;
    std::unique_ptr<juce::dsp::FFT> longFft;
    std::vector<BandMapEntry> longBandMap;
    Buffer longWindow, longBands, longFine, longLevel, longEnvelope;
    std::array<Buffer, maxChannels> longMainRing, longKeyRing, longSpectrum, longPower;
    std::unique_ptr<juce::dsp::FFT> fft;

    Buffer analysisWindow, synthesisWindow;
    std::array<Buffer, maxChannels> inBuf, outAcc, dryBuf, keyBuf, fftMain, fftKey;
    int hopPos = 0, keyChannelsThisBlock = 0;

    LogGrid grid;
    std::vector<BandMapEntry> bandMap;
    std::vector<int> binGridIndex, binCellFirst, binCellLast;   // grid points nearest to each bin
    Buffer binGridFrac, binEdgeWeight;

    std::array<Buffer, maxChannels> detPower, redState, redSmoothed, binPower, binGain, binGainIm;
    Buffer unityGain, zeroGain, cepstrum, displayBinPower, displayBands;
    Buffer bands, fine, levelDb, envelope, target, gridGain, noiseThreshold, sensOffset, sensWeight;
    std::vector<double> fitW, fitA0, fitA1, fitA2, fitB0, fitB1, fitS0, fitS1, fitS2, fitT0, fitT1;
    static constexpr int envelopeDecimation = 4;
    Buffer envDecimated, envPercentile, envScratch;
    GridSmoother fineSmoother, redSmoother, coarseSmoother;

    float derivedSharpness = -1.0f;
    bool derivedHard = false, derivedDirty = true;
    double sigmaFine = 5.0, sigmaCoarse = 27.0, sigmaRed = 4.0;
    int coarseRadius = 27;
    float calibrationDb = 0.0f;
    StereoMode activeMode = StereoMode::Linked;

    Buffer anaIn, anaOut, anaRed;
    int anaCount = 0, anaPublishEvery = 6;
    AnalyzerExchange analyzer;
};
} // namespace lindra

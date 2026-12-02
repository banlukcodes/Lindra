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
};

/** Dynamic resonance suppressor.

    Signal flow per STFT frame (Hann analysis + Hann synthesis, 16x overlap):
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
      6. Per-point attack/release, Gaussian smoothing across frequency (limits how
         narrow a cut can be), then applied as a zero-phase gain to every bin.

    Latency equals the FFT size. All processing after prepare() is allocation-free. */
class SpectralEngine
{
public:
    static constexpr int maxChannels = 2;
    static constexpr int overlap = 16;

    void prepare (double sampleRate, Resolution resolution, int numMainChannels);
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

    static int fftSizeFor (Resolution resolution, double sampleRate) noexcept;

private:
    void advanceFrame() noexcept;
    void processFrame() noexcept;
    void computeGains (int detector, const float* binPowerIn, float* gainsOut) noexcept;
    void makeMinimumPhase (float* gainRe, float* gainIm) noexcept;
    void computeEnvelope (const float* level, float* env, int n) noexcept;
    void updateDerived() noexcept;
    void binsToBands (const float* binPowerIn, float* bandsOut) const noexcept;
    void accumulateAnalyzer (int numDetectors, const int* detectors) noexcept;
    void publishAnalyzer() noexcept;
    void clearDetectorState() noexcept;

    using Buffer = std::vector<float>;

    EngineParams params;
    double sampleRate = 48000.0;
    Resolution resolution = Resolution::Normal;
    int numChannels = 2, fftOrder = 11, fftSize = 2048, hopSize = 128, numBins = 1025;
    bool prepared = false;
    std::unique_ptr<juce::dsp::FFT> fft;

    Buffer analysisWindow, synthesisWindow;
    std::array<Buffer, maxChannels> inBuf, outAcc, dryBuf, keyBuf, fftMain, fftKey;
    int hopPos = 0, keyChannelsThisBlock = 0;

    LogGrid grid;
    struct BandMapEntry { int k0 = 0, k1 = 0; float frac = 0.0f; bool interpolate = false; };
    std::vector<BandMapEntry> bandMap;
    std::vector<int> binGridIndex;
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

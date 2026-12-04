#pragma once

#include <array>
#include <vector>

#include "SpectralEngine.h"

namespace lindra
{
/** Ear-matched analysis: several SpectralEngine layers with different window lengths.

    The ear's own frequency resolution, the equivalent rectangular bandwidth (ERB) of
    the auditory filters, is about 35 Hz at 100 Hz but 890 Hz at 8 kHz (Glasberg & Moore
    1990). One FFT size for the whole spectrum is therefore either too coarse in the
    bass or needlessly slow in the treble, where the ear follows changes within a few
    milliseconds. This engine runs up to four layers in parallel, each with half the
    window of the one below it. A layer takes over where the auditory filter has become
    twice as wide as the resolution of the corresponding Normal-mode layer (the
    equivalent noise bandwidth of its Hann window), so Lindra measures at least twice as
    sharply as the ear everywhere above the lowest crossover:

        48 kHz, Normal:  2048 points below ~1.07 kHz, 1024 up to ~2.4 kHz,
                         512 up to ~5 kHz and 256 above (43 / 21 / 11 / 5 ms windows)

    The other resolutions scale every window by the same factor. They keep the same
    crossovers and change how much sharper than the ear Lindra measures (Low latency
    1x, Normal 2x, High 4x, Max 8x), and the latency, which is the longest window's.

    Two layers hand over with a raised-cosine weight that spans three auditory filters
    (+-1.5 Cam). There both work, each with its share w of the reduction:
    G' = 1 - w + w G. The signals the layers remove (dry - wet) are aligned to the
    longest layer's latency and subtracted from its output. With nothing to reduce the
    output is therefore exactly the input, and where two layers measure the same, their
    shares add up to exactly the full reduction.

    Same latency and interface as SpectralEngine. All processing after prepare() is
    allocation-free. */
class MultiResolutionEngine
{
public:
    static constexpr int maxLayers = 4;
    static constexpr int maxChannels = SpectralEngine::maxChannels;

    struct Layout
    {
        int numLayers = 1;
        std::array<int, maxLayers> fftSize {};
        std::array<int, maxLayers> overlap {};
        std::array<double, maxLayers> crossoverHz {};   // where layer i takes over from layer i - 1 (0 for i = 0)
    };

    /** The layers used for a resolution at a sample rate. */
    static Layout layoutFor (Resolution resolution, double sampleRate) noexcept;
    static int fftSizeFor (Resolution resolution, double sampleRate) noexcept
    {
        return SpectralEngine::fftSizeFor (resolution, sampleRate);
    }

    void prepare (double sampleRate, Resolution resolution, int numMainChannels);
    void reset() noexcept;

    bool isPrepared() const noexcept            { return prepared; }
    int getLatencySamples() const noexcept      { return layout.fftSize[0]; }
    int getFftSize() const noexcept             { return layout.fftSize[0]; }
    int getNumChannels() const noexcept         { return numChannels; }
    Resolution getResolution() const noexcept   { return resolution; }
    double getSampleRate() const noexcept       { return sampleRate; }
    const LogGrid& getGrid() const noexcept     { return layers[0].getGrid(); }
    const Layout& getLayout() const noexcept    { return layout; }

    void setParams (const EngineParams& p) noexcept;
    const EngineParams& getParams() const noexcept    { return layers[0].getParams(); }

    /** Band-section curve on the grid: threshold offset (dB) and processing weight (0..1). */
    void setSensitivity (const float* offsetDb, const float* weight, int numPoints) noexcept;

    /** io holds the main input and is replaced by the wet signal, delayed by the latency.
        dryOut receives the latency-aligned dry signal. key may be nullptr. */
    void process (float* const* io, int numIoChannels,
                  const float* const* key, int numKeyChannels,
                  float* const* dryOut, int numSamples) noexcept;

    AnalyzerExchange& getAnalyzer() noexcept    { return analyzer; }

private:
    void publishAnalyzer() noexcept;

    static constexpr int blockSize = 512;
    using Buffer = std::vector<float>;

    std::array<SpectralEngine, maxLayers> layers;
    Layout layout;
    double sampleRate = 48000.0;
    Resolution resolution = Resolution::Normal;
    int numChannels = 2;
    bool prepared = false;

    // The signal layer i removes, delayed by fftSize[0] - fftSize[i] to line up with layer 0.
    std::array<std::array<Buffer, maxChannels>, maxLayers> delayLine;
    std::array<int, maxLayers> delayPos {};
    std::array<Buffer, maxChannels> layerIo, layerDry, removed;

    std::array<Buffer, maxLayers> gridWeight;   // each layer's share per grid point (for the analyser)
    Buffer sensWeight, mergedReduction;
    int analyzerEvery = 6;
    AnalyzerExchange analyzer;
};
} // namespace lindra

#pragma once

#include <array>
#include <atomic>

namespace lindra
{
/** One analyser snapshot, published by the audio thread roughly 60 times per second. */
struct AnalyzerFrame
{
    static constexpr int maxPoints = 720;

    int numPoints = 0;
    float fLo = 20.0f;
    int pointsPerOctave = 64;
    int fftSize = 2048;
    double sampleRate = 48000.0;
    float maxReductionDb = 0.0f;
    float averageReductionDb = 0.0f;

    std::array<float, maxPoints> inputDb {};      // input spectrum (dB, a full-scale sine reads 0 dB)
    std::array<float, maxPoints> outputDb {};     // output spectrum estimate
    std::array<float, maxPoints> reductionDb {};  // applied reduction, >= 0
};

/** Lock-free single-producer / single-consumer triple buffer. The audio thread
    never waits and the GUI always gets the most recent complete frame. */
class AnalyzerExchange
{
public:
    AnalyzerFrame& beginWrite() noexcept    { return frames[(size_t) back]; }

    void endWrite() noexcept
    {
        const int previous = middle.exchange (back | newFlag, std::memory_order_acq_rel);
        back = previous & indexMask;
    }

    /** Returns the newest frame if one arrived since the last call, otherwise nullptr. */
    const AnalyzerFrame* read() noexcept
    {
        if ((middle.load (std::memory_order_acquire) & newFlag) == 0)
            return nullptr;

        const int previous = middle.exchange (front, std::memory_order_acq_rel);
        front = previous & indexMask;
        return &frames[(size_t) front];
    }

private:
    static constexpr int newFlag = 4, indexMask = 3;
    std::array<AnalyzerFrame, 3> frames {};
    std::atomic<int> middle { 1 };
    int front = 0, back = 2;
};
} // namespace lindra

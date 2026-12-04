// Objective tests for the Lindra DSP engine.
//
//   LindraDspTests [outputDir] [--quick] [--file input.wav]
//
// Prints measurements and writes example WAV files (input / output / delta)
// so the processing can also be judged by ear.

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_core/juce_core.h>
#include <juce_dsp/juce_dsp.h>

#include "dsp/AuditoryScale.h"
#include "dsp/MultiResolutionEngine.h"
#include "dsp/SensitivityCurve.h"
#include "dsp/SpectralEngine.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <numeric>
#include <vector>

using namespace lindra;

namespace
{
using Vec = std::vector<float>;
int failures = 0;

void check (bool ok, const juce::String& what)
{
    std::printf ("  [%s] %s\n", ok ? "PASS" : "FAIL", what.toRawUTF8());
    if (! ok) ++failures;
}

//==============================================================================
Vec whiteNoise (int n, int seed, float rms)
{
    juce::Random r (seed);
    Vec x ((size_t) n);
    for (auto& s : x) s = r.nextFloat() * 2.0f - 1.0f;
    const double cur = std::sqrt (std::inner_product (x.begin(), x.end(), x.begin(), 0.0) / n);
    for (auto& s : x) s = (float) (s * rms / cur);
    return x;
}

Vec pinkNoise (int n, int seed, float rms)
{
    juce::Random r (seed);
    Vec x ((size_t) n);
    double b0 = 0, b1 = 0, b2 = 0, b3 = 0, b4 = 0, b5 = 0, b6 = 0;
    for (auto& s : x)
    {
        const double w = r.nextFloat() * 2.0 - 1.0;
        b0 = 0.99886 * b0 + w * 0.0555179;  b1 = 0.99332 * b1 + w * 0.0750759;
        b2 = 0.96900 * b2 + w * 0.1538520;  b3 = 0.86650 * b3 + w * 0.3104856;
        b4 = 0.55000 * b4 + w * 0.5329522;  b5 = -0.7616 * b5 - w * 0.0168980;
        s = (float) (b0 + b1 + b2 + b3 + b4 + b5 + b6 + w * 0.5362);
        b6 = w * 0.115926;
    }
    const double cur = std::sqrt (std::inner_product (x.begin(), x.end(), x.begin(), 0.0) / n);
    for (auto& s : x) s = (float) (s * rms / cur);
    return x;
}

/** RBJ peaking EQ applied in place. */
void peakFilter (Vec& x, double fs, double f0, double gainDb, double q)
{
    const double A = std::pow (10.0, gainDb / 40.0), w0 = 2.0 * juce::MathConstants<double>::pi * f0 / fs;
    const double alpha = std::sin (w0) / (2.0 * q), c = std::cos (w0);
    const double a0 = 1.0 + alpha / A;
    const double b0 = (1.0 + alpha * A) / a0, b1 = -2.0 * c / a0, b2 = (1.0 - alpha * A) / a0;
    const double a1 = -2.0 * c / a0, a2 = (1.0 - alpha / A) / a0;
    double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
    for (auto& s : x)
    {
        const double in = s, out = b0 * in + b1 * x1 + b2 * x2 - a1 * y1 - a2 * y2;
        x2 = x1; x1 = in; y2 = y1; y1 = out;
        s = (float) out;
    }
}

Vec harmonicTone (int n, double fs, double f0, float rms)
{
    // Band-limited sawtooth with gentle vibrato: a voice/string-like test tone.
    Vec x ((size_t) n);
    double phase = 0.0;
    for (int i = 0; i < n; ++i)
    {
        const double f = f0 * (1.0 + 0.006 * std::sin (2.0 * juce::MathConstants<double>::pi * 5.5 * i / fs));
        phase += f / fs;
        double s = 0.0;
        for (int h = 1; h * f < fs * 0.45; ++h)
            s += std::sin (2.0 * juce::MathConstants<double>::pi * h * phase) / h;
        x[(size_t) i] = (float) s;
    }
    const double cur = std::sqrt (std::inner_product (x.begin(), x.end(), x.begin(), 0.0) / n);
    for (auto& s : x) s = (float) (s * rms / cur);
    return x;
}

//==============================================================================
struct RunResult
{
    Vec wetL, wetR, dryL, dryR;   // latency-compensated, same length as the input
    int latency = 0;
    double seconds = 0.0;
};

/** Runs a signal through an engine: by default the ear-matched MultiResolutionEngine
    that the plug-in uses, or run<SpectralEngine> (...) for the single-resolution one. */
template <typename Engine = MultiResolutionEngine>
RunResult run (const Vec& inL, const Vec& inR, double fs, const EngineParams& p, Resolution res,
               const CurveSettings& curve = {}, const Vec* keyL = nullptr, const Vec* keyR = nullptr,
               int block = 512, std::function<void (int, EngineParams&)> automation = {},
               std::function<void (Engine&)> afterBlock = {})
{
    Engine e;
    e.prepare (fs, res, 2);
    e.setParams (p);

    const auto& g = e.getGrid();
    std::vector<float> off ((size_t) g.size), w ((size_t) g.size);
    computeCurve (curve, g.freq.data(), g.size, off.data(), w.data());
    e.setSensitivity (off.data(), w.data(), g.size);

    const int lat = e.getLatencySamples();
    const int n = (int) inL.size();
    const int total = n + lat;
    Vec L ((size_t) total, 0.0f), R ((size_t) total, 0.0f), dL ((size_t) total), dR ((size_t) total);
    std::copy (inL.begin(), inL.end(), L.begin());
    std::copy (inR.begin(), inR.end(), R.begin());
    Vec kL ((size_t) total, 0.0f), kR ((size_t) total, 0.0f);
    if (keyL != nullptr) std::copy (keyL->begin(), keyL->end(), kL.begin());
    if (keyR != nullptr) std::copy (keyR->begin(), keyR->end(), kR.begin());

    const auto t0 = std::chrono::steady_clock::now();
    EngineParams cur = p;

    for (int pos = 0; pos < total; pos += block)
    {
        const int len = std::min (block, total - pos);
        if (automation) { automation (pos, cur); e.setParams (cur); }
        float* io[2] = { L.data() + pos, R.data() + pos };
        float* dry[2] = { dL.data() + pos, dR.data() + pos };
        const float* key[2] = { kL.data() + pos, kR.data() + pos };
        e.process (io, 2, keyL != nullptr ? key : nullptr, keyL != nullptr ? 2 : 0, dry, len);
        if (afterBlock) afterBlock (e);
    }

    const auto t1 = std::chrono::steady_clock::now();
    RunResult r;
    r.latency = lat;
    r.seconds = std::chrono::duration<double> (t1 - t0).count();
    r.wetL.assign (L.begin() + lat, L.begin() + lat + n);
    r.wetR.assign (R.begin() + lat, R.begin() + lat + n);
    r.dryL.assign (dL.begin() + lat, dL.begin() + lat + n);
    r.dryR.assign (dR.begin() + lat, dR.begin() + lat + n);
    return r;
}

//==============================================================================
/** Welch power spectrum (Hann, 50 % overlap), skipping the first `skip` samples. */
std::vector<double> welch (const Vec& x, int order = 13, int skip = 0)
{
    const int N = 1 << order;
    juce::dsp::FFT fft (order);
    std::vector<float> win ((size_t) N), buf ((size_t) (2 * N));
    for (int i = 0; i < N; ++i) win[(size_t) i] = 0.5f - 0.5f * std::cos (2.0f * juce::MathConstants<float>::pi * i / N);
    std::vector<double> psd ((size_t) (N / 2 + 1), 0.0);
    int frames = 0;
    for (int start = skip; start + N <= (int) x.size(); start += N / 2)
    {
        std::fill (buf.begin(), buf.end(), 0.0f);
        for (int i = 0; i < N; ++i) buf[(size_t) i] = x[(size_t) (start + i)] * win[(size_t) i];
        fft.performRealOnlyForwardTransform (buf.data(), true);
        for (int k = 0; k <= N / 2; ++k)
            psd[(size_t) k] += (double) buf[(size_t) (2 * k)] * buf[(size_t) (2 * k)] + (double) buf[(size_t) (2 * k + 1)] * buf[(size_t) (2 * k + 1)];
        ++frames;
    }
    for (auto& v : psd) v /= std::max (1, frames);
    return psd;
}

double bandDb (const std::vector<double>& psd, double fs, double f, double widthOct)
{
    const int N = (int) (psd.size() - 1) * 2;
    const double df = fs / N;
    const int k0 = std::max (1, (int) std::ceil (f * std::exp2 (-widthOct / 2) / df));
    const int k1 = std::min ((int) psd.size() - 1, (int) std::floor (f * std::exp2 (widthOct / 2) / df));
    double s = 0.0; int c = 0;
    for (int k = k0; k <= k1; ++k) { s += psd[(size_t) k]; ++c; }
    if (c == 0) s = psd[(size_t) std::clamp ((int) std::lround (f / df), 1, (int) psd.size() - 1)], c = 1;
    return 10.0 * std::log10 (s / c + 1e-30);
}

struct ReductionProfile
{
    std::vector<double> freqs, red;   // positive = reduction in dB
    double at (double f) const
    {
        size_t best = 0;
        for (size_t i = 0; i < freqs.size(); ++i) if (std::abs (std::log2 (freqs[i] / f)) < std::abs (std::log2 (freqs[best] / f))) best = i;
        return red[best];
    }
};

ReductionProfile profile (const Vec& in, const Vec& out, double fs, int skip)
{
    const auto a = welch (in, 13, skip), b = welch (out, 13, skip);
    ReductionProfile p;
    for (double f = 60.0; f <= 16000.0; f *= std::exp2 (1.0 / 12.0))
    {
        p.freqs.push_back (f);
        p.red.push_back (bandDb (a, fs, f, 1.0 / 12.0) - bandDb (b, fs, f, 1.0 / 12.0));
    }
    return p;
}

/** Median and 95th percentile of |reduction| outside [fLo, fHi]. */
std::pair<double, double> offBandStats (const ReductionProfile& p, double fLo, double fHi, double from = 100.0, double to = 14000.0)
{
    std::vector<double> v;
    for (size_t i = 0; i < p.freqs.size(); ++i)
        if (p.freqs[i] >= from && p.freqs[i] <= to && (p.freqs[i] < fLo || p.freqs[i] > fHi))
            v.push_back (std::abs (p.red[i]));
    if (v.empty()) return { 0.0, 0.0 };
    std::sort (v.begin(), v.end());
    return { v[v.size() / 2], v[(size_t) (0.95 * (double) (v.size() - 1))] };
}

double rmsDb (const Vec& x, int skip = 0)
{
    double s = 0.0;
    for (size_t i = (size_t) skip; i < x.size(); ++i) s += (double) x[i] * x[i];
    return 10.0 * std::log10 (s / std::max<size_t> (1, x.size() - (size_t) skip) + 1e-30);
}

void writeWav (const juce::File& file, const Vec& L, const Vec& R, double fs)
{
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::OutputStream> os (file.createOutputStream().release());
    if (os == nullptr) return;
    auto writer = wav.createWriterFor (os, juce::AudioFormatWriterOptions().withSampleRate (fs)
                                                                         .withNumChannels (2)
                                                                         .withBitsPerSample (24));
    if (writer == nullptr) return;
    juce::AudioBuffer<float> b (2, (int) L.size());
    b.copyFrom (0, 0, L.data(), (int) L.size());
    b.copyFrom (1, 0, R.data(), (int) R.size());
    writer->writeFromAudioSampleBuffer (b, 0, b.getNumSamples());
}

Vec diff (const Vec& a, const Vec& b) { Vec d (a.size()); for (size_t i = 0; i < a.size(); ++i) d[i] = a[i] - b[i]; return d; }

/** Two cascaded RBJ band-pass filters (0 dB at f0), applied in place. */
void bandPass (Vec& x, double fs, double f0, double q)
{
    const double w0 = 2.0 * juce::MathConstants<double>::pi * f0 / fs;
    const double alpha = std::sin (w0) / (2.0 * q), a0 = 1.0 + alpha;
    const double b0 = alpha / a0, b2 = -alpha / a0, a1 = -2.0 * std::cos (w0) / a0, a2 = (1.0 - alpha) / a0;

    for (int pass = 0; pass < 2; ++pass)
    {
        double x1 = 0, x2 = 0, y1 = 0, y2 = 0;
        for (auto& v : x)
        {
            const double in = v, out = b0 * in + b2 * x2 - a1 * y1 - a2 * y2;
            x2 = x1; x1 = in; y2 = y1; y1 = out;
            v = (float) out;
        }
    }
}

/** Snare-like hits (noise + 190 Hz body, 40 ms decay) every 500 ms with silence between,
    through a ringing resonance at resHz that gives Lindra work. */
Vec resonantHits (double fs, int len, double resHz, std::vector<int>& onsets)
{
    Vec hits ((size_t) len, 0.0f);
    juce::Random rng (9);
    onsets.clear();
    for (int t0 = (int) (fs * 0.5); t0 + (int) fs / 4 < len; t0 += (int) (fs / 2))
    {
        onsets.push_back (t0);
        for (int i = 0; i < (int) fs / 4; ++i)
        {
            const double env = std::exp (-i / (fs * 0.04));
            const double s = (rng.nextFloat() * 2.0 - 1.0) * 0.5 + std::sin (2.0 * juce::MathConstants<double>::pi * 190.0 * i / fs) * 0.6;
            hits[(size_t) (t0 + i)] = (float) (s * env * 0.5);
        }
    }
    peakFilter (hits, fs, resHz, 12.0, 6.0);
    return hits;
}

/** Worst pre-echo (energy 20..1 ms before a hit relative to the hit's first 20 ms, dB)
    and worst drop of the attack peak (first 5 ms, dB). */
std::pair<double, double> transientStats (const Vec& in, const Vec& out, const std::vector<int>& onsets, double fs)
{
    double worstPre = -200.0, worstPeakLoss = 0.0;
    for (int t0 : onsets)
    {
        double pre = 0.0, body = 0.0, pin = 0.0, pout = 0.0;
        for (int i = t0 - (int) (fs * 0.02); i < t0 - (int) (fs * 0.001); ++i) pre += (double) out[(size_t) i] * out[(size_t) i];
        for (int i = t0; i < t0 + (int) (fs * 0.02); ++i) body += (double) in[(size_t) i] * in[(size_t) i];
        for (int i = t0; i < t0 + (int) (fs * 0.005); ++i) { pin = std::max (pin, (double) std::abs (in[(size_t) i])); pout = std::max (pout, (double) std::abs (out[(size_t) i])); }
        worstPre = std::max (worstPre, 10.0 * std::log10 (pre / body + 1e-30));
        worstPeakLoss = std::max (worstPeakLoss, 20.0 * std::log10 (pin / std::max (pout, 1e-9)));
    }
    return { worstPre, worstPeakLoss };
}

/** How calm the reduction curve on the display is for a steady sound: the published
    analyser frames go through the same ballistics as SpectrumView::advance (rise 20 ms,
    fall 120 ms); returns the mean change per display frame (dB) at the 95th percentile
    of the grid points, and the largest mean reduction shown. */
template <typename Engine>
std::pair<double, double> displayCalm (const Vec& x, double fs)
{
    std::vector<std::vector<float>> frames;
    run<Engine> (x, x, fs, EngineParams(), Resolution::Normal, {}, nullptr, nullptr, 512, {},
                 [&frames] (Engine& e)
                 {
                     if (const auto* f = e.getAnalyzer().read())
                         frames.emplace_back (f->reductionDb.begin(), f->reductionDb.begin() + f->numPoints);
                 });
    if (frames.size() < 8) return { 0.0, 0.0 };

    const size_t M = frames[0].size(), warm = frames.size() / 4;
    const double dt = (double) x.size() / fs / (double) frames.size();
    const float up = 1.0f - (float) std::exp (-dt / 0.02), down = 1.0f - (float) std::exp (-dt / 0.12);
    std::vector<float> shown (M, 0.0f);
    std::vector<double> change (M, 0.0), level (M, 0.0);

    for (size_t t = 0; t < frames.size(); ++t)
        for (size_t i = 0; i < M; ++i)
        {
            const float prev = shown[i], target = frames[t][i];
            shown[i] += (target - shown[i]) * (target > shown[i] ? up : down);
            if (t >= warm) { change[i] += std::abs (shown[i] - prev); level[i] += shown[i]; }
        }

    const double frameCount = (double) (frames.size() - warm);
    for (size_t i = 0; i < M; ++i) { change[i] /= frameCount; level[i] /= frameCount; }
    const double peak = *std::max_element (level.begin(), level.end());
    std::sort (change.begin(), change.end());
    return { change[(size_t) (0.95 * (double) (M - 1))], peak };
}

const char* resName (Resolution r)
{
    switch (r) { case Resolution::LowLatency: return "LowLatency"; case Resolution::Normal: return "Normal";
                 case Resolution::High: return "High"; case Resolution::Max: return "Max"; }
    return "?";
}

/** A melody of harmonic notes picked at random from notesHz: band-limited tones with 1/h^tilt
    partials, 5 ms attack, exponential decay (0 = held) and optional vibrato (cents, 5.5 Hz). */
Vec melody (double fs, int n, const std::vector<double>& notesHz, double noteSec, double tilt,
            double decaySec, double vibratoCents, int seed)
{
    Vec x ((size_t) n, 0.0f);
    juce::Random rng (seed);
    const int noteLen = (int) (noteSec * fs);
    const double twoPi = 2.0 * juce::MathConstants<double>::pi;
    double phase = 0.0;

    for (int start = 0; start < n; start += noteLen)
    {
        const double f0 = notesHz[(size_t) rng.nextInt ((int) notesHz.size())];
        const int hMax = std::min (40, (int) (fs * 0.45 / (f0 * 1.03)));

        for (int i = 0; i < noteLen && start + i < n; ++i)
        {
            const double t = i / fs;
            phase += f0 * std::exp2 (vibratoCents / 1200.0 * std::sin (twoPi * 5.5 * t)) / fs;
            phase -= std::floor (phase);
            double s = 0.0;
            for (int h = 1; h <= hMax; ++h)
                s += std::sin (twoPi * h * phase) / std::pow ((double) h, tilt);
            const double env = std::min (1.0, t / 0.005) * (decaySec > 0.0 ? std::exp (-t / decaySec) : 1.0);
            x[(size_t) (start + i)] = (float) (s * env);
        }
    }

    const double rms = std::sqrt (std::inner_product (x.begin(), x.end(), x.begin(), 0.0) / n);
    for (auto& s : x) s = (float) (s * 0.1 / rms);
    return x;
}

/** The formants of the vowel /a/. */
void vowelA (Vec& x, double fs)
{
    peakFilter (x, fs, 700.0, 10.0, 4.0);
    peakFilter (x, fs, 1220.0, 8.0, 5.0);
    peakFilter (x, fs, 2600.0, 6.0, 6.0);
}

/** Adds pink noise relDb below the signal's level (a noise floor, breath). */
void addNoise (Vec& x, int seed, float relDb)
{
    const double rms = std::sqrt (std::inner_product (x.begin(), x.end(), x.begin(), 0.0) / (double) x.size());
    const auto noise = pinkNoise ((int) x.size(), seed, (float) (rms * std::pow (10.0, relDb / 20.0)));
    for (size_t i = 0; i < x.size(); ++i) x[i] += noise[i];
}

/** Reduction (dB, positive = reduced) per 1/3 octave from fromHz up to 8 kHz. */
std::vector<std::pair<double, double>> thirdOctaves (const Vec& in, const Vec& out, double fs, int skip, double fromHz)
{
    const auto a = welch (in, 14, skip), b = welch (out, 14, skip);
    std::vector<std::pair<double, double>> bands;
    for (double f = fromHz; f < 8100.0; f *= std::exp2 (1.0 / 3.0))
        bands.emplace_back (f, bandDb (a, fs, f, 1.0 / 3.0) - bandDb (b, fs, f, 1.0 / 3.0));
    return bands;
}

Vec slice (const Vec& x, double fs, double fromSec, double toSec)
{
    return Vec (x.begin() + (std::ptrdiff_t) (fromSec * fs), x.begin() + (std::ptrdiff_t) (toSec * fs));
}
} // namespace

//==============================================================================
int main (int argc, char** argv)
{
    juce::File outDir = juce::File::getCurrentWorkingDirectory().getChildFile ("test-output");
    bool quick = false;
    juce::File inputFile;

    for (int i = 1; i < argc; ++i)
    {
        const auto a = juce::String::fromUTF8 (argv[i]);
        if (a == "--quick") quick = true;
        else if (a == "--file" && i + 1 < argc) inputFile = juce::File (juce::String::fromUTF8 (argv[++i]));
        else outDir = juce::File (juce::String::fromUTF8 (argv[i]));
    }

    outDir.createDirectory();
    const double fs = 48000.0;

    const int seconds = quick ? 6 : 12;
    const int n = (int) fs * seconds;
    const int skip = (int) fs;   // ignore the first second when measuring (attack, buffers)

    std::printf ("Lindra DSP tests  (output: %s)\n\n", outDir.getFullPathName().toRawUTF8());

    // ---------------------------------------------------------------------------
    std::printf ("1. Transparency: depth 0 must be a pure delay\n");
    {
        const auto x = pinkNoise (n / 4, 1, 0.1f);
        for (auto res : { Resolution::LowLatency, Resolution::Normal, Resolution::High, Resolution::Max })
        {
            EngineParams p; p.depthDb = 0.0f;
            const auto r = run (x, x, fs, p, res);
            double maxErr = 0.0;
            for (size_t i = 0; i < x.size(); ++i) maxErr = std::max (maxErr, (double) std::abs (r.wetL[i] - x[i]));
            const double errDb = 20.0 * std::log10 (maxErr + 1e-30);
            check (errDb < -100.0, juce::String (resName (res)) + ": max error " + juce::String (errDb, 1)
                                   + " dBFS, latency " + juce::String (r.latency) + " samples");
            double dryErr = 0.0;
            for (size_t i = 0; i < x.size(); ++i) dryErr = std::max (dryErr, (double) std::abs (r.dryL[i] - x[i]));
            check (dryErr == 0.0, juce::String (resName (res)) + ": dry path is sample-exact");
        }
    }

    // ---------------------------------------------------------------------------
    std::printf ("\n2. Latency: impulse response peak position\n");
    {
        Vec imp ((size_t) 20000, 0.0f);
        imp[5000] = 1.0f;
        EngineParams p; p.depthDb = 12.0f;
        const auto r = run (imp, imp, fs, p, Resolution::Normal);
        const auto peak = std::max_element (r.wetL.begin(), r.wetL.end(), [] (float a, float b) { return std::abs (a) < std::abs (b); });
        check (std::distance (r.wetL.begin(), peak) == 5000, "impulse lands at the reported latency (" + juce::String (r.latency) + " samples)");
    }

    // ---------------------------------------------------------------------------
    std::printf ("\n3. Resonance suppression: pink noise with a +9 dB resonance at 3 kHz (Q 4)\n");
    const auto basePink = pinkNoise (n, 7, 0.1f);
    auto resonant = basePink;
    peakFilter (resonant, fs, 3000.0, 9.0, 4.0);
    {
        for (float depth : { 3.0f, 6.0f, 12.0f, 24.0f })
        {
            EngineParams p; p.depthDb = depth;
            const auto r = run (resonant, resonant, fs, p, Resolution::Normal);
            const auto prof = profile (resonant, r.wetL, fs, skip);
            const auto [med, p95] = offBandStats (prof, 2000.0, 4500.0);
            std::printf ("     depth %4.1f dB: at 3 kHz -%.2f dB | elsewhere median %.2f, 95%% %.2f dB\n", depth, prof.at (3000.0), med, p95);
            if (depth == 6.0f)
            {
                check (prof.at (3000.0) > 2.0, "default depth reduces the resonance noticeably (> 2 dB)");
                check (p95 < 1.0, "default depth leaves the rest of the spectrum alone (95% < 1 dB)");
                writeWav (outDir.getChildFile ("resonance_in.wav"), resonant, resonant, fs);
                writeWav (outDir.getChildFile ("resonance_out.wav"), r.wetL, r.wetR, fs);
                writeWav (outDir.getChildFile ("resonance_delta.wav"), diff (resonant, r.wetL), diff (resonant, r.wetR), fs);
            }
            if (depth == 12.0f)
                check (prof.at (3000.0) > 4.0, "depth 12 dB removes most of a 9 dB resonance (> 4 dB)");
        }

        std::printf ("     sharpness / selectivity sweep (depth 6):\n");
        for (float sharp : { 0.0f, 0.5f, 1.0f })
            for (float sel : { 0.0f, 0.4f, 1.0f })
            {
                EngineParams p; p.sharpness = sharp; p.selectivity = sel;
                const auto r = run (resonant, resonant, fs, p, Resolution::Normal);
                const auto prof = profile (resonant, r.wetL, fs, skip);
                const auto [med, p95] = offBandStats (prof, 2000.0, 4500.0);
                std::printf ("       sharp %3.0f%% sel %3.0f%%: 3k -%.2f dB | elsewhere median %.2f, 95%% %.2f\n", sharp * 100, sel * 100, prof.at (3000.0), med, p95);
            }

        EngineParams hard; hard.hardMode = true;
        const auto rh = run (resonant, resonant, fs, hard, Resolution::Normal);
        const auto ph = profile (resonant, rh.wetL, fs, skip);
        std::printf ("     hard mode (depth 6): 3k -%.2f dB\n", ph.at (3000.0));
    }

    // ---------------------------------------------------------------------------
    std::printf ("\n3b. Harmonic tone (G3 saw) with a +9 dB resonance at 2.5 kHz (Q 4)\n");
    {
        auto tone = harmonicTone (n, fs, 196.0, 0.1f);
        auto toneRes = tone;
        peakFilter (toneRes, fs, 2500.0, 9.0, 4.0);
        for (float depth : { 6.0f, 12.0f })
        {
            EngineParams p; p.depthDb = depth;
            const auto r = run (toneRes, toneRes, fs, p, Resolution::Normal);
            const auto a = welch (toneRes, 13, skip), b = welch (r.wetL, 13, skip);
            const double atRes = bandDb (a, fs, 2500.0, 1.0 / 3.0) - bandDb (b, fs, 2500.0, 1.0 / 3.0);
            double worst = 0.0;
            for (double f : { 200.0, 400.0, 800.0, 1200.0, 5000.0, 8000.0 })
                worst = std::max (worst, std::abs (bandDb (a, fs, f, 1.0 / 3.0) - bandDb (b, fs, f, 1.0 / 3.0)));
            std::printf ("     depth %4.1f: at 2.5 kHz -%.2f dB | worst other band %.2f dB | level change %.2f dB\n",
                         depth, atRes, worst, rmsDb (toneRes, skip) - rmsDb (r.wetL, skip));
            if (depth == 6.0f)
            {
                // How much of a resonance a harmonic sound shows depends on where its few
                // harmonics fall in the resonance, so the check averages over positions.
                double sum = 0.0, sum1 = 0.0;
                juce::String row;
                const double positions[] = { 1000.0, 1500.0, 2000.0, 2500.0, 3000.0, 3500.0, 4500.0, 6000.0, 8000.0 };
                for (double fr : positions)
                {
                    auto t = tone;
                    peakFilter (t, fs, fr, 9.0, 4.0);
                    const auto ta = welch (t, 13, skip);
                    const double red = bandDb (ta, fs, fr, 1.0 / 3.0) - bandDb (welch (run (t, t, fs, p, Resolution::Normal).wetL, 13, skip), fs, fr, 1.0 / 3.0);
                    const double red1 = bandDb (ta, fs, fr, 1.0 / 3.0) - bandDb (welch (run<SpectralEngine> (t, t, fs, p, Resolution::Normal).wetL, 13, skip), fs, fr, 1.0 / 3.0);
                    row << " " << juce::String (fr / 1000.0, 1) << "k:" << juce::String (red, 2) << "/" << juce::String (red1, 2);
                    sum += red;
                    sum1 += red1;
                }
                const double mean = sum / (double) std::size (positions), mean1 = sum1 / (double) std::size (positions);
                std::printf ("     resonance at other positions (ear-matched / one resolution):%s\n", row.toRawUTF8());
                check (mean > 2.0, "resonance on a harmonic sound is reduced (> 2 dB): " + juce::String (mean, 2) + " dB on average over 1-8 kHz (one resolution: "
                                   + juce::String (mean1, 2) + ")");
                check (worst < 1.5, "the harmonics elsewhere are left alone (< 1.5 dB)");
                writeWav (outDir.getChildFile ("tone_resonance_in.wav"), toneRes, toneRes, fs);
                writeWav (outDir.getChildFile ("tone_resonance_out.wav"), r.wetL, r.wetR, fs);
            }
        }
    }

    // ---------------------------------------------------------------------------
    std::printf ("\n4. No false positives on material without resonances (defaults)\n");
    {
        EngineParams p;
        const auto pink = run (basePink, basePink, fs, p, Resolution::Normal);
        const auto pp = profile (basePink, pink.wetL, fs, skip);
        const auto [pm, p95] = offBandStats (pp, 0, 0);
        std::printf ("     pink noise : median %.2f dB, 95%% %.2f dB, level change %.2f dB\n", pm, p95, rmsDb (basePink, skip) - rmsDb (pink.wetL, skip));
        check (p95 < 1.0, "pink noise: 95% of bands change < 1 dB");

        const auto white = whiteNoise (n, 3, 0.05f);
        const auto rw = run (white, white, fs, p, Resolution::Normal);
        const auto pw = profile (white, rw.wetL, fs, skip);
        const auto [wm, w95] = offBandStats (pw, 0, 0);
        std::printf ("     white noise: median %.2f dB, 95%% %.2f dB\n", wm, w95);
        check (w95 < 1.0, "white noise: 95% of bands change < 1 dB");

        const auto tone = harmonicTone (n, fs, 196.0, 0.1f);
        const auto rt = run (tone, tone, fs, p, Resolution::Normal);
        const double toneChange = rmsDb (tone, skip) - rmsDb (rt.wetL, skip);
        std::printf ("     harmonic tone (G3 saw + vibrato): level change %.2f dB\n", toneChange);
        {
            const auto a = welch (tone, 13, skip), b = welch (rt.wetL, 13, skip);
            std::printf ("       per 1/3 octave:");
            for (double f = 125.0; f < 16000.0; f *= std::exp2 (1.0 / 3.0))
                std::printf (" %.0f:%.1f", f, bandDb (a, fs, f, 1.0 / 3.0) - bandDb (b, fs, f, 1.0 / 3.0));
            std::printf ("\n");
        }
        check (std::abs (toneChange) < 1.0, "harmonic tone keeps its level (< 1 dB)");
    }

    // ---------------------------------------------------------------------------
    std::printf ("\n5. Band section and cuts\n");
    {
        EngineParams p; p.depthDb = 9.0f;
        CurveSettings c;
        c.highCutOn = true; c.highCutFreq = 1000.0f; c.highCutSlope = 3;
        const auto r = run (resonant, resonant, fs, p, Resolution::Normal, c);
        const auto prof = profile (resonant, r.wetL, fs, skip);
        check (prof.at (3000.0) < 0.5, "a 1 kHz high cut keeps the 3 kHz resonance unprocessed (" + juce::String (prof.at (3000.0), 2) + " dB)");

        CurveSettings boost;
        boost.bands[2] = { true, BandType::Bell, 3000.0f, 6.0f, 1.0f };    // raised = listen harder
        EngineParams p6;
        const auto r0 = run (resonant, resonant, fs, p6, Resolution::Normal);
        const auto r1 = run (resonant, resonant, fs, p6, Resolution::Normal, boost);
        const double a0 = profile (resonant, r0.wetL, fs, skip).at (3000.0), a1 = profile (resonant, r1.wetL, fs, skip).at (3000.0);
        check (a1 > a0 + 0.5, "raising band 3 by 6 dB at 3 kHz increases processing there (" + juce::String (a0, 2) + " -> " + juce::String (a1, 2) + " dB)");

        CurveSettings plainCut, resonantCut;
        plainCut.lowCutOn = resonantCut.lowCutOn = true;
        plainCut.lowCutFreq = resonantCut.lowCutFreq = 3000.0f;
        resonantCut.lowCutQ = 2.0f;
        const auto rp = run (resonant, resonant, fs, p6, Resolution::Normal, plainCut);
        const auto rr = run (resonant, resonant, fs, p6, Resolution::Normal, resonantCut);
        const double ap = profile (resonant, rp.wetL, fs, skip).at (3000.0), ar = profile (resonant, rr.wetL, fs, skip).at (3000.0);
        check (ar > ap + 0.5, "a resonant low cut (Q 2) works harder at its corner (" + juce::String (ap, 2) + " -> " + juce::String (ar, 2) + " dB)");

        CurveSettings protect;
        protect.bands[2] = { true, BandType::Bell, 3000.0f, -12.0f, 1.0f };  // lowered = leave alone
        const auto r2 = run (resonant, resonant, fs, p6, Resolution::Normal, protect);
        const double a2 = profile (resonant, r2.wetL, fs, skip).at (3000.0);
        check (a2 < 0.5 * a0, "lowering band 3 by 12 dB at 3 kHz protects that region (" + juce::String (a0, 2) + " -> " + juce::String (a2, 2) + " dB)");
    }

    // ---------------------------------------------------------------------------
    std::printf ("\n6. Stereo modes and sidechain\n");
    {
        EngineParams p; p.depthDb = 9.0f;
        const auto flat = pinkNoise (n, 11, 0.1f);

        p.stereoMode = StereoMode::Linked;
        const auto lk = run (resonant, flat, fs, p, Resolution::Normal);
        const double linkedR = profile (flat, lk.wetR, fs, skip).at (3000.0);
        p.stereoMode = StereoMode::LeftRight;
        const auto lr = run (resonant, flat, fs, p, Resolution::Normal);
        const double lrL = profile (resonant, lr.wetL, fs, skip).at (3000.0), lrR = profile (flat, lr.wetR, fs, skip).at (3000.0);
        check (linkedR > 1.0, "linked: the clean channel follows the resonant one (" + juce::String (linkedR, 2) + " dB)");
        check (lrL > 2.0 && lrR < 0.5, "left/right: only the resonant channel is processed (" + juce::String (lrL, 2) + " / " + juce::String (lrR, 2) + " dB)");

        p.stereoMode = StereoMode::SideOnly;
        const auto so = run (resonant, resonant, fs, p, Resolution::Normal);
        double maxErr = 0.0;
        for (size_t i = 0; i < resonant.size(); ++i) maxErr = std::max (maxErr, (double) std::abs (so.wetL[i] - resonant[i]));
        check (20.0 * std::log10 (maxErr + 1e-30) < -100.0, "side only: a mono signal passes untouched");

        p.stereoMode = StereoMode::MidSide;
        const auto ms = run (resonant, resonant, fs, p, Resolution::Normal);
        double lrDiff = 0.0;
        for (size_t i = 0; i < resonant.size(); ++i) lrDiff = std::max (lrDiff, (double) std::abs (ms.wetL[i] - ms.wetR[i]));
        check (20.0 * std::log10 (lrDiff + 1e-30) < -100.0, "mid/side: a mono signal stays mono");

        EngineParams sc; sc.depthDb = 9.0f; sc.useSidechain = true;
        const auto rs = run (flat, flat, fs, sc, Resolution::Normal, {}, &resonant, &resonant);
        const double scRed = profile (flat, rs.wetL, fs, skip).at (3000.0);
        check (scRed > 1.0, "sidechain: resonances in the key signal drive the reduction (" + juce::String (scRed, 2) + " dB)");
    }

    // ---------------------------------------------------------------------------
    std::printf ("\n7. Robustness: fast automation, silence, extreme levels\n");
    {
        EngineParams p;
        const auto r = run (resonant, resonant, fs, p, Resolution::Normal, {}, nullptr, nullptr, 256,
                            [] (int pos, EngineParams& e)
                            {
                                const int step = pos / 4800;
                                e.depthDb = (step % 2) ? 24.0f : 0.0f;
                                e.sharpness = (float) ((step * 37) % 100) / 100.0f;
                                e.selectivity = (float) ((step * 53) % 100) / 100.0f;
                                e.hardMode = (step % 3) == 0;
                                e.stereoMode = (StereoMode) (step % 5);
                            });
        bool finite = true; float peak = 0.0f;
        for (auto v : r.wetL) { finite &= std::isfinite (v); peak = std::max (peak, std::abs (v)); }
        float inPeak = 0.0f;
        for (auto v : resonant) inPeak = std::max (inPeak, std::abs (v));
        check (finite, "output stays finite under fast parameter changes");
        check (peak <= inPeak * 1.05f, "processing never adds level (peak " + juce::String (peak, 3) + " vs input " + juce::String (inPeak, 3) + ")");

        Vec silent ((size_t) n / 4, 0.0f);
        const auto rs = run (silent, silent, fs, EngineParams(), Resolution::Normal);
        bool allZero = std::all_of (rs.wetL.begin(), rs.wetL.end(), [] (float v) { return v == 0.0f; });
        check (allZero, "silence in -> silence out");

        auto loud = resonant;
        for (auto& v : loud) v *= 8.0f;
        auto quiet = resonant;
        for (auto& v : quiet) v *= 0.001f;
        const auto rl = run (loud, loud, fs, EngineParams(), Resolution::Normal);
        const auto rq = run (quiet, quiet, fs, EngineParams(), Resolution::Normal);
        const double redLoud = profile (loud, rl.wetL, fs, skip).at (3000.0), redQuiet = profile (quiet, rq.wetL, fs, skip).at (3000.0);
        check (std::abs (redLoud - redQuiet) < 0.5, "level independent: +18 dBFS-ish and -60 dB give the same result ("
                                                     + juce::String (redLoud, 2) + " / " + juce::String (redQuiet, 2) + " dB)");
    }

    // ---------------------------------------------------------------------------
    std::printf ("\n7b. Transients: no pre-echo, attacks stay intact\n");
    {
        std::vector<int> onsets;
        const auto hits = resonantHits (fs, (int) fs * 6, 3000.0, onsets);

        for (int variant = 0; variant < 4; ++variant)
        {
            EngineParams p;
            const bool extreme = variant >= 2;
            p.minimumPhase = (variant % 2) == 0;
            if (extreme) { p.depthDb = 24.0f; p.hardMode = true; p.attackMs = 0.5f; p.sharpness = 1.0f; p.selectivity = 0.0f; }
            const auto r = run (hits, hits, fs, p, Resolution::Normal);
            const auto [worstPre, worstPeakLoss] = transientStats (hits, r.wetL, onsets, fs);
            const auto name = juce::String (p.minimumPhase ? "minimum phase, " : "linear phase,  ")
                            + (extreme ? "extreme (depth 24, hard, 0.5 ms, sharp 100 %, sel 0 %)" : "defaults");
            std::printf ("     %s: pre-echo %.1f dB below the hit, attack peak drop %.2f dB\n", name.toRawUTF8(), -worstPre, worstPeakLoss);
            if (variant == 0)
            {
                check (worstPre < -60.0, "minimum phase: no pre-echo before hits (< -60 dB)");
                check (worstPeakLoss < 1.5, "attack peaks preserved (< 1.5 dB)");
                writeWav (outDir.getChildFile ("hits_in.wav"), hits, hits, fs);
                writeWav (outDir.getChildFile ("hits_out.wav"), r.wetL, r.wetR, fs);
            }
            else if (variant == 2)
                check (worstPre < -45.0, "minimum phase: even extreme settings stay clean (< -45 dB)");
        }
    }

    // ---------------------------------------------------------------------------
    std::printf ("\n8. Other sample rates\n");
    for (double rate : { 44100.0, 96000.0, 192000.0 })
    {
        const int len = (int) rate * (quick ? 4 : 8);
        auto x = pinkNoise (len, 5, 0.1f);
        peakFilter (x, rate, 3000.0, 9.0, 4.0);
        const auto r = run (x, x, rate, EngineParams(), Resolution::Normal);
        const double red = profile (x, r.wetL, rate, (int) rate).at (3000.0);
        check (red > 2.0, juce::String (rate / 1000.0, 1) + " kHz: resonance reduced " + juce::String (red, 2) + " dB, latency "
                          + juce::String (r.latency) + " samples (" + juce::String (1000.0 * r.latency / rate, 1) + " ms)");
    }

    // ---------------------------------------------------------------------------
    std::printf ("\n9. CPU (stereo, 48 kHz, one core): ear-matched layers vs one resolution\n");
    for (auto res : { Resolution::LowLatency, Resolution::Normal, Resolution::High, Resolution::Max })
    {
        const auto r = run (resonant, resonant, fs, EngineParams(), res);
        const auto r1 = run<SpectralEngine> (resonant, resonant, fs, EngineParams(), res);
        const double audioSec = (double) resonant.size() / fs;
        std::printf ("     %-10s : %5.1f x realtime  (%.2f %% of one core; one resolution %.2f %%)\n", resName (res),
                     audioSec / r.seconds, 100.0 * r.seconds / audioSec, 100.0 * r1.seconds / audioSec);
    }

    // ---------------------------------------------------------------------------
    std::printf ("\n9b. Ear-matched analysis (auditory filters: Glasberg & Moore 1990)\n");
    {
        for (auto res : { Resolution::LowLatency, Resolution::Normal, Resolution::High, Resolution::Max })
        {
            const auto lay = MultiResolutionEngine::layoutFor (res, fs);
            const double alpha = 2.0 * lay.fftSize[0] / MultiResolutionEngine::fftSizeFor (Resolution::Normal, fs);
            juce::String line = juce::String (resName (res)) + ": " + juce::String (lay.fftSize[0]);
            bool sharpEnough = lay.numLayers == MultiResolutionEngine::maxLayers;
            for (int i = 1; i < lay.numLayers; ++i)
            {
                const double c = lay.crossoverHz[(size_t) i], enbw = 1.5 * fs / lay.fftSize[(size_t) i];
                line << " | from " << juce::String (c, 0) << " Hz: " << lay.fftSize[(size_t) i] << " (hop " << lay.fftSize[(size_t) i] / lay.overlap[(size_t) i] << ")";
                sharpEnough = sharpEnough && enbw <= auditory::erbHz (c) / alpha * 1.0001;
            }
            check (sharpEnough, line + " -> " + juce::String (alpha, 0) + "x sharper than the ear above " + juce::String (lay.crossoverHz[1], 0) + " Hz");
        }

        // A resonance anywhere near a crossover is treated as well as on either side of it.
        std::printf ("     +9 dB resonance (Q 4) around the crossovers, depth 6 (ear-matched | one resolution):\n");
        const auto lay = MultiResolutionEngine::layoutFor (Resolution::Normal, fs);
        bool seamless = true, effective = true;
        for (int i = 1; i < lay.numLayers; ++i)
        {
            const double c = lay.crossoverHz[(size_t) i];
            double red[5] = {}, red1[5] = {};
            juce::String row;
            for (int j = 0; j < 5; ++j)
            {
                const double f = c * std::exp2 ((j - 2) * 0.25);
                auto x = pinkNoise (n, 30 + j, 0.1f);
                peakFilter (x, fs, f, 9.0, 4.0);
                red[j] = profile (x, run (x, x, fs, EngineParams(), Resolution::Normal).wetL, fs, skip).at (f);
                red1[j] = profile (x, run<SpectralEngine> (x, x, fs, EngineParams(), Resolution::Normal).wetL, fs, skip).at (f);
                row << juce::String (f, 0) << " Hz -" << juce::String (red[j], 2) << " | -" << juce::String (red1[j], 2) << "   ";
                effective = effective && red[j] > 2.0;
            }
            std::printf ("       %s\n", row.toRawUTF8());
            seamless = seamless && std::abs (red[2] - 0.5 * (red[0] + red[4])) < 1.0;
        }
        check (effective, "every resonance near a crossover is reduced noticeably (> 2 dB)");
        check (seamless, "no seam: at each crossover the reduction is within 1 dB of the average half an octave either side");

        // Timing in the treble. A burst with a strong 6 kHz resonance appears on top of a
        // steady sound. How early does the cut start before the burst? With one long
        // window the cut reaches back half a window (~20 ms); the ear only hides changes
        // shortly before a loud sound (pre-masking, Zwicker & Fastl).
        const int len = (int) fs * (quick ? 6 : 12);
        auto x = pinkNoise (len, 21, 0.05f);
        auto burst = pinkNoise (len, 22, 0.1f);
        peakFilter (burst, fs, 6000.0, 18.0, 8.0);
        std::vector<int> onsets;
        for (int t0 = (int) (fs * 0.5); t0 + (int) (fs * 0.1) < len; t0 += (int) (fs / 2))
        {
            onsets.push_back (t0);
            for (int i = 0; i < (int) (fs * 0.06); ++i)
                x[(size_t) (t0 + i)] += burst[(size_t) (t0 + i)] * (float) std::min (1.0, i / (fs * 0.001));
        }
        auto inBand = x;
        bandPass (inBand, fs, 6000.0, 4.0);
        auto leadTime = [&] (const Vec& out, juce::String& curve)
        {
            auto outBand = out;
            bandPass (outBand, fs, 6000.0, 4.0);
            const int ms = (int) (fs / 1000.0);
            double lead = 0.0;
            for (int w = -40; w < 60; ++w)
            {
                double ein = 0.0, eout = 0.0;
                for (int t0 : onsets)
                    for (int i = t0 + w * ms; i < t0 + (w + 1) * ms; ++i)
                    {
                        ein += (double) inBand[(size_t) i] * inBand[(size_t) i];
                        eout += (double) outBand[(size_t) i] * outBand[(size_t) i];
                    }
                const double r = 10.0 * std::log10 ((ein + 1e-30) / (eout + 1e-30));
                if (w < 0 && r >= 1.0 && lead == 0.0) lead = -w;
                if (w == -20 || w == -10 || w == -5 || w == -2 || w == 0 || w == 2 || w == 5 || w == 10 || w == 30)
                    curve << juce::String (w) << " ms:" << juce::String (r, 1) << "  ";
            }
            return lead;
        };
        juce::String c0, c1;
        const double lead = leadTime (run (x, x, fs, EngineParams(), Resolution::Normal).wetL, c0);
        const double lead1 = leadTime (run<SpectralEngine> (x, x, fs, EngineParams(), Resolution::Normal).wetL, c1);
        std::printf ("     6 kHz burst, reduction (dB) around the onset:\n       ear-matched   %s\n       one resolution %s\n", c0.toRawUTF8(), c1.toRawUTF8());
        check (lead <= 10.0 && lead <= lead1 / 3.0, "the cut starts " + juce::String (lead, 0) + " ms before a treble burst (one resolution: "
                                                    + juce::String (lead1, 0) + " ms)");

        // Crossovers must not bring back pre-echo (minimum phase, defaults).
        double worstPre = -200.0;
        for (int i = 1; i < lay.numLayers; ++i)
        {
            std::vector<int> hitOnsets;
            const auto hits = resonantHits (fs, (int) fs * 6, lay.crossoverHz[(size_t) i], hitOnsets);
            worstPre = std::max (worstPre, transientStats (hits, run (hits, hits, fs, EngineParams(), Resolution::Normal).wetL, hitOnsets, fs).first);
        }
        check (worstPre < -60.0, "resonant hits right at the crossovers: pre-echo " + juce::String (-worstPre, 1) + " dB below the hit (< -60 dB)");

        // The display stays as calm as before for a steady sound.
        const auto [calm, shownPeak] = displayCalm<MultiResolutionEngine> (resonant, fs);
        const auto [calm1, shownPeak1] = displayCalm<SpectralEngine> (resonant, fs);
        check (calm <= 1.25 * calm1 + 0.01, "display: steady sound moves the reduction curve " + juce::String (calm, 3) + " dB per frame (one resolution: "
                                            + juce::String (calm1, 3) + "), showing up to " + juce::String (shownPeak, 1) + " / " + juce::String (shownPeak1, 1) + " dB");
    }

    // ---------------------------------------------------------------------------
    std::printf ("\n9c. Masking: only what the ear can hear (excitation patterns: Moore & Glasberg)\n");
    {
        auto setup = [] (float sharp, float sel, bool masking)
        {
            EngineParams p;
            p.sharpness = sharp;
            p.selectivity = sel;
            p.auditoryMasking = masking;
            return p;
        };

        // The model's auditory filters have the roex(p) shape of Glasberg & Moore (1990).
        {
            LogGrid g;
            g.build (fs);
            const int M = g.size;
            const auto Ms = (size_t) M;
            std::vector<float> decay (Ms), width (Ms), pw (Ms), out (Ms), fwd (Ms), mid (Ms);
            auditory::prepareExcitation (g.freq.data(), M, decay.data(), width.data());
            double worst = 0.0;

            for (double fc : { 250.0, 1000.0, 4000.0 })
            {
                const auto c = (size_t) std::lround (g.indexForFreq ((float) fc));
                std::fill (pw.begin(), pw.end(), 0.0f);
                pw[c] = 1.0f;
                auditory::excitationPattern (pw.data(), decay.data(), width.data(), M, out.data(), fwd.data(), mid.data());
                const double zc = auditory::camFromHz (g.freq[c]);

                for (double dz : { -2.0, -1.0, 1.0, 2.0 })
                {
                    size_t best = c;
                    for (size_t i = 0; i < Ms; ++i)
                        if (std::abs (auditory::camFromHz (g.freq[i]) - zc - dz) < std::abs (auditory::camFromHz (g.freq[best]) - zc - dz))
                            best = i;

                    const double d = std::abs (auditory::camFromHz (g.freq[best]) - zc);
                    const double theory = 10.0 * std::log10 ((1.0 + 4.0 * d) * std::exp (-4.0 * d));
                    worst = std::max (worst, std::abs (10.0 * std::log10 (out[best] / out[c]) - theory));
                }
            }

            check (worst < 0.5, "the auditory filters have the roex(p) shape (-10.4 dB one ERB away, -25.2 dB two ERBs away): largest deviation "
                                + juce::String (worst, 2) + " dB");
        }

        // Audible resonances are treated exactly as before.
        {
            auto tone = harmonicTone (n, fs, 196.0, 0.1f);
            peakFilter (tone, fs, 2500.0, 9.0, 4.0);
            auto whistle = basePink;
            for (int i = 0; i < n; ++i)
                whistle[(size_t) i] += 0.02f * (float) std::sin (2.0 * juce::MathConstants<double>::pi * 4000.0 * i / fs);

            struct Case { const char* name; const Vec* x; double hz, widthOct; };
            const Case cases[] = { { "resonance in noise", &resonant, 3000.0, 1.0 / 12.0 },
                                   { "resonance on a harmonic tone", &tone, 2500.0, 1.0 / 3.0 },
                                   { "whistle in noise", &whistle, 4000.0, 1.0 / 24.0 } };
            double worst = 0.0;
            juce::String row;

            for (const auto& cs : cases)
            {
                double red[2] {};

                for (int m = 0; m < 2; ++m)
                {
                    const auto r = run (*cs.x, *cs.x, fs, setup (0.5f, 0.4f, m == 1), Resolution::Normal);
                    const auto a = welch (*cs.x, 13, skip), b = welch (r.wetL, 13, skip);
                    red[m] = bandDb (a, fs, cs.hz, cs.widthOct) - bandDb (b, fs, cs.hz, cs.widthOct);
                }

                worst = std::max (worst, std::abs (red[1] - red[0]));
                row += juce::String (row.isEmpty() ? "" : ", ") + cs.name + " " + juce::String (red[1], 2) + " / " + juce::String (red[0], 2);
            }

            check (worst < 0.1, "audible resonances are treated as before (with / without the model, dB): " + row);
        }

        // A peak that raises the excitation less than the ~1 dB the ear notices.
        {
            auto small = basePink;
            peakFilter (small, fs, 2000.0, 3.0, 60.0);
            double red[2] {};

            for (int m = 0; m < 2; ++m)
            {
                const auto r = run (small, small, fs, setup (0.5f, 0.0f, m == 1), Resolution::Max);
                red[m] = profile (small, r.wetL, fs, skip).at (2000.0);
            }

            check (red[1] < 0.7 * red[0], "an inaudible peak (+3 dB, Q 60 at 2 kHz in noise; Detail Max, Selectivity 0 %) is mostly left alone: "
                                          + juce::String (red[1], 2) + " dB instead of " + juce::String (red[0], 2) + " dB");
        }

        // Plain noise at Selectivity 0 %: less random processing.
        {
            double sum[2] {};
            juce::String row;

            for (float sharp : { 0.0f, 0.5f, 1.0f })
            {
                double med[2] {};

                for (int m = 0; m < 2; ++m)
                {
                    const auto r = run (basePink, basePink, fs, setup (sharp, 0.0f, m == 1), Resolution::Normal);
                    med[m] = offBandStats (profile (basePink, r.wetL, fs, skip), 1.0, 1.0).first;
                    sum[m] += med[m];
                }

                row += juce::String (row.isEmpty() ? "" : ", ") + "sharpness " + juce::String ((int) (sharp * 100)) + " % "
                     + juce::String (med[1], 2) + " / " + juce::String (med[0], 2);
            }

            check (sum[1] < 0.9 * sum[0], "pink noise at Selectivity 0 % is processed less (median dB with / without the model): " + row);
        }
    }

    // ---------------------------------------------------------------------------
    std::printf ("\n9d. Source and filter: fixed resonances vs. moving notes (Fant 1960; Kiefte & Kluender 2008; Stilp et al. 2010)\n");
    {
        const int learnSkip = (int) fs * 3;   // the long-term spectrum takes a few seconds (time constant 2 s)
        auto with = [] (bool separate) { EngineParams p; p.sourceFilter = separate; return p; };

        // A fixed resonance in noise is cut about equally in every register. Without the
        // separation the bass is hardly cut: a frame there is too short to resolve it.
        {
            juce::String row;
            double lowest = 1.0e9, highest = -1.0e9, worstLoss = 0.0;

            for (double f : { 60.0, 120.0, 250.0, 1000.0, 3000.0 })
            {
                auto x = basePink;
                peakFilter (x, fs, f, 9.0, 4.0);
                double red[2] {};

                for (int m = 0; m < 2; ++m)
                    red[m] = profile (x, run (x, x, fs, with (m == 1), Resolution::Normal).wetL, fs, learnSkip).at (f);

                lowest = std::min (lowest, red[1]);
                highest = std::max (highest, red[1]);
                worstLoss = std::max (worstLoss, red[0] - red[1]);
                row += juce::String (row.isEmpty() ? "" : "  ") + (f >= 1000.0 ? juce::String (f / 1000.0, 0) + " kHz " : juce::String ((int) f) + " Hz ")
                     + juce::String (red[1], 2) + " / " + juce::String (red[0], 2);
            }

            std::printf ("     +9 dB resonance (Q 4) in pink noise, reduction with / without the separation (dB):\n       %s\n", row.toRawUTF8());
            check (lowest > 1.5, "a fixed resonance is cut in every register, the bass too (> 1.5 dB; lowest " + juce::String (lowest, 2) + " dB)");
            check (highest - lowest < 1.0, "and about equally from 60 Hz to 3 kHz (spread " + juce::String (highest - lowest, 2) + " dB, < 1 dB)");
            check (worstLoss < 0.1, "and never less than without the separation (largest loss " + juce::String (std::max (0.0, worstLoss), 2) + " dB)");
        }

        // Every Detail setting finds it: the long window (or the long frame at Max) resolves the bass.
        {
            auto x = basePink;
            peakFilter (x, fs, 82.0, 9.0, 4.0);
            juce::String row;
            double lowest = 1.0e9;

            for (auto res : { Resolution::LowLatency, Resolution::Normal, Resolution::High, Resolution::Max })
            {
                const double red = profile (x, run (x, x, fs, with (true), res).wetL, fs, learnSkip).at (82.0);
                lowest = std::min (lowest, red);
                row += juce::String (row.isEmpty() ? "" : ", ") + resName (res) + " " + juce::String (red, 2);
            }

            check (lowest > 1.5, "every Detail setting cuts a resonance at 82 Hz (> 1.5 dB): " + row);
        }

        // Notes are not resonances: a bass line, a riff on one note, held notes and a held sung
        // tone over a noise floor are not cut more than without the separation.
        {
            const int len = (int) n;
            auto bassLine = melody (fs, len, { 41.2, 49.0, 55.0, 61.7, 73.4, 82.4, 98.0, 110.0 }, 0.35, 1.3, 0.5, 0.0, 5);
            auto riff = melody (fs, len, { 82.4, 82.4, 82.4, 98.0, 110.0 }, 0.3, 1.3, 0.5, 0.0, 6);
            auto heldBass = melody (fs, len, { 82.4 }, (double) len / fs, 1.3, 0.0, 0.0, 7);
            auto heldSung = melody (fs, len, { 196.0 }, (double) len / fs, 1.0, 0.0, 30.0, 12);
            vowelA (heldSung, fs);
            addNoise (bassLine, 77, -40.0f);
            addNoise (riff, 78, -40.0f);
            addNoise (heldBass, 79, -40.0f);
            addNoise (heldSung, 81, -30.0f);

            struct Case { const char* name; const Vec* x; };
            const Case cases[] = { { "bass line", &bassLine }, { "riff mostly on E2", &riff },
                                   { "held E2", &heldBass }, { "held sung G3", &heldSung } };
            double worst = 0.0;
            juce::String row;

            for (const auto& cs : cases)
            {
                const auto off = thirdOctaves (*cs.x, run (*cs.x, *cs.x, fs, with (false), Resolution::Normal).wetL, fs, learnSkip, 40.0);
                const auto on = thirdOctaves (*cs.x, run (*cs.x, *cs.x, fs, with (true), Resolution::Normal).wetL, fs, learnSkip, 40.0);
                double extra = 0.0;

                for (size_t b = 0; b < on.size(); ++b)
                    extra = std::max (extra, on[b].second - off[b].second);

                worst = std::max (worst, extra);
                row += juce::String (row.isEmpty() ? "" : ", ") + cs.name + " " + juce::String (extra, 2);
            }

            check (worst < 0.5, "notes are not taken for resonances: largest extra cut per 1/3 octave (< 0.5 dB): " + row);
        }

        // A sung melody: its partials move with the notes, so they are spared.
        {
            auto voice = melody (fs, (int) n, { 196.0, 220.0, 246.9, 261.6, 293.7, 329.6, 392.0 }, 0.4, 1.0, 0.0, 30.0, 11);
            vowelA (voice, fs);
            addNoise (voice, 80, -30.0f);
            double mean[2] {};

            for (int m = 0; m < 2; ++m)
            {
                const auto bands = thirdOctaves (voice, run (voice, voice, fs, with (m == 1), Resolution::Normal).wetL, fs, learnSkip, 200.0);
                for (size_t b = 0; b < 4; ++b) mean[m] += bands[b].second / 4.0;   // 200, 252, 317, 400 Hz
            }

            check (mean[1] < 0.75 * mean[0], "a sung melody's partials (G3..G4, vibrato) are spared: " + juce::String (mean[1], 2)
                                             + " dB instead of " + juce::String (mean[0], 2) + " dB at 200-400 Hz");
        }

        // A resonance that stops is forgotten: the long-term spectrum has a time constant of 2 s.
        {
            const double total = 12.0;
            auto x = pinkNoise ((int) (fs * total), 21, 0.1f);
            Vec first = slice (x, fs, 0.0, total / 2);
            peakFilter (first, fs, 82.0, 9.0, 4.0);
            std::copy (first.begin(), first.end(), x.begin());
            const auto r = run (x, x, fs, with (true), Resolution::Normal);
            const double during = profile (slice (x, fs, 3.0, 6.0), slice (r.wetL, fs, 3.0, 6.0), fs, 0).at (82.0);
            const double after = profile (slice (x, fs, 9.0, 12.0), slice (r.wetL, fs, 9.0, 12.0), fs, 0).at (82.0);
            check (during > 1.5 && std::abs (after) < 0.3, "a resonance that stops is forgotten: 82 Hz cut " + juce::String (during, 2)
                                                            + " dB while it sounds, " + juce::String (after, 2) + " dB 3-6 s after it stopped");
        }

        // Hits that start from silence: a tone inside them is not a fixed resonance. An onset
        // spreads the partials for a moment, so the looks that contain one do not teach.
        {
            std::vector<int> onsets;
            const auto hits = resonantHits (fs, (int) fs * 6, 3000.0, onsets);
            double red[2] {};

            for (int m = 0; m < 2; ++m)
            {
                const auto r = run (hits, hits, fs, with (m == 1), Resolution::Normal);
                const auto a = welch (hits, 14, learnSkip), b = welch (r.wetL, 14, learnSkip);
                red[m] = bandDb (a, fs, 190.0, 1.0 / 3.0) - bandDb (b, fs, 190.0, 1.0 / 3.0);
            }

            check (red[1] - red[0] < 0.3, "a tone inside hits after silence is not learned: 190 Hz cut " + juce::String (red[1], 2)
                                          + " / " + juce::String (red[0], 2) + " dB (with / without)");
        }

        // What the separation costs.
        {
            double t[2] {};
            for (int m = 0; m < 2; ++m)
                t[m] = run (resonant, resonant, fs, with (m == 1), Resolution::Normal).seconds;

            const double audioSec = (double) resonant.size() / fs;
            std::printf ("     CPU at Normal (stereo, one core): %.2f %% with the separation, %.2f %% without\n",
                         100.0 * t[1] / audioSec, 100.0 * t[0] / audioSec);
        }
    }

    // ---------------------------------------------------------------------------
    if (inputFile.existsAsFile())
    {
        std::printf ("\n10. Real material: %s\n", inputFile.getFileName().toRawUTF8());
        failures += 0;
        juce::AudioFormatManager fm;
        fm.registerBasicFormats();
        if (auto reader = std::unique_ptr<juce::AudioFormatReader> (fm.createReaderFor (inputFile)))
        {
            const int len = (int) std::min<juce::int64> (reader->lengthInSamples, (juce::int64) (reader->sampleRate * 90));
            juce::AudioBuffer<float> b ((int) reader->numChannels, len);
            reader->read (&b, 0, len, 0, true, true);
            Vec L (b.getReadPointer (0), b.getReadPointer (0) + len);
            Vec R (b.getReadPointer (b.getNumChannels() > 1 ? 1 : 0), b.getReadPointer (b.getNumChannels() > 1 ? 1 : 0) + len);
            writeWav (outDir.getChildFile (inputFile.getFileNameWithoutExtension() + "_original.wav"), L, R, reader->sampleRate);

            for (float depth : { 6.0f, 12.0f })
            {
                EngineParams p; p.depthDb = depth;
                const auto r = run (L, R, reader->sampleRate, p, Resolution::Normal);
                const auto name = inputFile.getFileNameWithoutExtension() + "_lindra_depth" + juce::String ((int) depth);
                writeWav (outDir.getChildFile (name + ".wav"), r.wetL, r.wetR, reader->sampleRate);
                writeWav (outDir.getChildFile (name + "_delta.wav"), diff (L, r.wetL), diff (R, r.wetR), reader->sampleRate);
                std::printf ("     depth %4.1f: level change %.2f dB, removed signal %.1f dB below the original -> %s.wav\n",
                             depth, rmsDb (L) - rmsDb (r.wetL), rmsDb (L) - rmsDb (diff (L, r.wetL)), name.toRawUTF8());

                const auto a = welch (L, 13, 0), b = welch (r.wetL, 13, 0);
                std::printf ("       long-term change per 1/3 octave (dB):");
                for (double f = 100.0; f < 16000.0; f *= std::exp2 (1.0 / 3.0))
                    std::printf (" %s%.1f", f >= 1000.0 ? (juce::String (f / 1000.0, 1) + "k:").toRawUTF8() : (juce::String ((int) f) + ":").toRawUTF8(),
                                 bandDb (a, reader->sampleRate, f, 1.0 / 3.0) - bandDb (b, reader->sampleRate, f, 1.0 / 3.0));
                std::printf ("\n");
            }
        }
    }

    std::printf ("\n%s (%d failure%s)\n", failures == 0 ? "ALL TESTS PASSED" : "SOME TESTS FAILED", failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}

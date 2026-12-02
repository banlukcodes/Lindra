#include "SpectrumView.h"

#include "../Parameters.h"
#include "../PluginProcessor.h"
#include "LookAndFeel.h"

#include <utility>

namespace lindra::ui
{
namespace
{
    constexpr float minHz = 20.0f, maxHz = 20000.0f;
    constexpr float specTopDb = -6.0f, specBottomDb = -100.0f;
    constexpr float reductionRangeDb = 24.0f;
    constexpr float reductionHeight = 0.5f;       // share of the plot used by -24 dB
    constexpr float sensRangeDb = 24.0f;
    constexpr float sensCentre = 0.62f, sensHeight = 0.3f;   // +-24 dB spans 32 %..92 % of the height
    constexpr float nodeRadius = 8.5f;

    /** Each node has its own flavour: L/H neutral, the bands like a box of assorted lozenges. */
    juce::Colour nodeFlavour (int node)
    {
        switch (node)
        {
            case 1:  return Palette::strawberry;
            case 2:  return Palette::citrus;
            case 3:  return Palette::honey;
            case 4:  return Palette::mint;
            default: return Palette::curve;
        }
    }

    /** Light smoothing across frequency for the display only (calm, no jitter). */
    void smoothAcross (std::array<float, AnalyzerFrame::maxPoints>& a, int n)
    {
        static constexpr float k[] = { 1.0f / 64, 6.0f / 64, 15.0f / 64, 20.0f / 64, 15.0f / 64, 6.0f / 64, 1.0f / 64 };
        std::array<float, AnalyzerFrame::maxPoints> tmp;

        for (int i = 0; i < n; ++i)
        {
            float s = 0.0f, w = 0.0f;

            for (int t = -3; t <= 3; ++t)
            {
                const int j = i + t;
                if (j < 0 || j >= n) continue;
                s += k[t + 3] * a[(size_t) j];
                w += k[t + 3];
            }

            tmp[(size_t) i] = s / w;
        }

        std::copy (tmp.begin(), tmp.begin() + n, a.begin());
    }
}

SpectrumView::SpectrumView (LindraAudioProcessor& p) : processor (p)
{
    auto& s = processor.apvts;
    auto get = [&s] (const juce::String& id) { return s.getParameter (id); };

    nodes[0] = { get (params::lowCutOn), get (params::lowCutFreq), nullptr, nullptr, nullptr, get (params::lowCutSlope) };
    nodes[5] = { get (params::highCutOn), get (params::highCutFreq), nullptr, nullptr, nullptr, get (params::highCutSlope) };

    for (int b = 0; b < CurveSettings::numBands; ++b)
        nodes[(size_t) b + 1] = { get (params::bandId (b, "on")), get (params::bandId (b, "freq")), get (params::bandId (b, "gain")),
                                  get (params::bandId (b, "q")), get (params::bandId (b, "type")), nullptr };

    setOpaque (true);
    shownIn.fill (-160.0f);
    shownOut.fill (-160.0f);
    targetIn.fill (-160.0f);
    targetOut.fill (-160.0f);

    setTooltip ("Drag the points to tell Lindra where to work harder (up) or softer (down). "
                "Scroll on a point to change its width. Double-click resets a band, right-click for more options. "
                "L and H are the low and high cut of the processing range.");
}

//==============================================================================
float SpectrumView::value (const juce::RangedAudioParameter* p) const
{
    return p != nullptr ? p->convertFrom0to1 (p->getValue()) : 0.0f;
}

void SpectrumView::set (juce::RangedAudioParameter* p, float realValue)
{
    if (p != nullptr)
        p->setValueNotifyingHost (p->convertTo0to1 (realValue));
}

void SpectrumView::setAsGesture (juce::RangedAudioParameter* p, float realValue)
{
    if (p == nullptr)
        return;

    p->beginChangeGesture();
    set (p, realValue);
    p->endChangeGesture();
}

CurveSettings SpectrumView::readCurve() const
{
    CurveSettings c;
    c.lowCutOn = value (nodes[0].on) > 0.5f;
    c.lowCutFreq = value (nodes[0].freq);
    c.lowCutSlope = juce::roundToInt (value (nodes[0].slope));
    c.highCutOn = value (nodes[5].on) > 0.5f;
    c.highCutFreq = value (nodes[5].freq);
    c.highCutSlope = juce::roundToInt (value (nodes[5].slope));

    for (int b = 0; b < CurveSettings::numBands; ++b)
    {
        const auto& n = nodes[(size_t) b + 1];
        auto& band = c.bands[(size_t) b];
        band.enabled = value (n.on) > 0.5f;
        band.type = (BandType) juce::jlimit (0, 2, juce::roundToInt (value (n.type)));
        band.freq = value (n.freq);
        band.gainDb = value (n.gain);
        band.q = value (n.q);
    }

    return c;
}

//==============================================================================
float SpectrumView::xForFreq (float hz) const noexcept
{
    return plot.getX() + plot.getWidth() * std::log (hz / minHz) / std::log (maxHz / minHz);
}

float SpectrumView::freqForX (float x) const noexcept
{
    return minHz * std::pow (maxHz / minHz, (x - plot.getX()) / juce::jmax (1.0f, plot.getWidth()));
}

float SpectrumView::ySpectrum (float db) const noexcept
{
    const float t = (db - specBottomDb) / (specTopDb - specBottomDb);
    return juce::jlimit (plot.getY(), plot.getBottom(), plot.getBottom() - t * plot.getHeight());
}

float SpectrumView::yReduction (float db) const noexcept
{
    return plot.getY() + juce::jlimit (0.0f, 1.0f, db / reductionRangeDb) * plot.getHeight() * reductionHeight;
}

float SpectrumView::ySensitivity (float db) const noexcept
{
    return plot.getY() + plot.getHeight() * (sensCentre - (db / sensRangeDb) * sensHeight);
}

float SpectrumView::sensitivityForY (float y) const noexcept
{
    return ((sensCentre - (y - plot.getY()) / juce::jmax (1.0f, plot.getHeight())) / sensHeight) * sensRangeDb;
}

float SpectrumView::displayCurveDb (const CurveSettings& curve, float hz) noexcept
{
    const float cut = cutWeight (curve.lowCutOn, curve.lowCutFreq, curve.lowCutSlope, false, hz)
                    * cutWeight (curve.highCutOn, curve.highCutFreq, curve.highCutSlope, true, hz);
    return totalOffsetDb (curve, hz) + 20.0f * std::log10 (std::max (cut, 1.0e-4f));
}

float SpectrumView::reductionAt (float hz) const noexcept
{
    if (numPoints < 2)
        return 0.0f;

    const float idx = std::log2 (hz / gridFLo) * (float) gridPPO;
    const int i0 = juce::jlimit (0, numPoints - 2, (int) std::floor (idx));
    const float frac = juce::jlimit (0.0f, 1.0f, idx - (float) i0);
    return shownRed[(size_t) i0] + (shownRed[(size_t) i0 + 1] - shownRed[(size_t) i0]) * frac;
}

juce::Point<float> SpectrumView::nodePosition (int node) const
{
    const auto& n = nodes[(size_t) node];
    const float margin = nodeRadius + 4.0f;
    const float x = juce::jlimit (plot.getX() + margin, plot.getRight() - margin, xForFreq (juce::jlimit (minHz, maxHz, value (n.freq))));
    // Bands sit at their own gain; L and H ride on the curve at their cutoff frequency.
    const float y = isCut (node) ? ySensitivity (displayCurveDb (readCurve(), freqForX (x))) : ySensitivity (value (n.gain));
    return { x, y };
}

int SpectrumView::nodeAt (juce::Point<float> p) const
{
    int best = -1;
    float bestDist = nodeRadius + 6.0f;

    for (int i = 0; i < numNodes; ++i)
    {
        const float d = nodePosition (i).getDistanceFrom (p);

        if (d < bestDist || (d <= bestDist + 0.5f && i == hoverNode))
        {
            best = i;
            bestDist = d;
        }
    }

    return best;
}

juce::String SpectrumView::nodeDescription (int node) const
{
    const auto& n = nodes[(size_t) node];
    const bool on = value (n.on) > 0.5f;

    if (isCut (node))
    {
        const auto slope = params::slopeChoices()[juce::roundToInt (value (n.slope))];
        return juce::String (node == 0 ? "Low cut" : "High cut") + "  " + params::formatHz (value (n.freq)) + "  " + slope
             + (on ? "" : "  (off)");
    }

    const auto type = params::bandTypeChoices()[juce::roundToInt (value (n.type))];
    return "Band " + juce::String (node) + " " + type + "  " + params::formatHz (value (n.freq)) + "  "
         + params::formatDb (value (n.gain), true) + "  Q " + juce::String (value (n.q), 2) + (on ? "" : "  (off)");
}

//==============================================================================
void SpectrumView::advance (const AnalyzerFrame* f, float dt)
{
    if (f != nullptr)
    {
        numPoints = juce::jmin (f->numPoints, AnalyzerFrame::maxPoints);
        gridFLo = f->fLo;
        gridPPO = f->pointsPerOctave;

        for (int i = 0; i < numPoints; ++i)
        {
            const auto is = (size_t) i;
            targetIn[is] = f->inputDb[is];
            targetOut[is] = f->outputDb[is];
            targetRed[is] = f->reductionDb[is];
        }

        smoothAcross (targetIn, numPoints);
        smoothAcross (targetOut, numPoints);
        targetMax = f->maxReductionDb;
        secondsSinceFrame = 0.0f;
    }
    else
    {
        secondsSinceFrame += dt;
    }

    if (secondsSinceFrame > 0.3f)
    {
        // No audio is arriving (transport stopped): let everything settle gently.
        targetIn.fill (-160.0f);
        targetOut.fill (-160.0f);
        targetRed.fill (0.0f);
        targetMax = 0.0f;
    }

    // Smooth ballistics: quick to rise, slow and calm to fall. No flicker.
    const float upSpec = 1.0f - std::exp (-dt / 0.03f), downSpec = 1.0f - std::exp (-dt / 0.35f);
    const float upRed = 1.0f - std::exp (-dt / 0.02f), downRed = 1.0f - std::exp (-dt / 0.12f);

    for (int i = 0; i < numPoints; ++i)
    {
        const auto is = (size_t) i;
        shownIn[is] += (targetIn[is] - shownIn[is]) * (targetIn[is] > shownIn[is] ? upSpec : downSpec);
        shownOut[is] += (targetOut[is] - shownOut[is]) * (targetOut[is] > shownOut[is] ? upSpec : downSpec);
        shownRed[is] += (targetRed[is] - shownRed[is]) * (targetRed[is] > shownRed[is] ? upRed : downRed);
    }

    shownMax += (targetMax - shownMax) * (targetMax > shownMax ? upRed : 1.0f - std::exp (-dt / 0.5f));
    repaint();
}

//==============================================================================
void SpectrumView::resized()
{
    plot = getLocalBounds().toFloat().reduced (1.0f);
}

void SpectrumView::paint (juce::Graphics& g)
{
    const auto curve = readCurve();
    constexpr float corner = 14.0f;

    g.fillAll (Palette::background);   // opaque: the corners show the page colour
    g.setGradientFill (juce::ColourGradient (juce::Colours::white, 0.0f, plot.getY(),
                                             juce::Colour (0xfff8f9fb), 0.0f, plot.getBottom(), false));
    g.fillRoundedRectangle (plot, corner);

    {
        juce::Graphics::ScopedSaveState save (g);
        juce::Path clip;
        clip.addRoundedRectangle (plot, corner);
        g.reduceClipRegion (clip);

        drawGrid (g);

        if (processor.analyzerEnabled.load())
            drawAnalyzer (g);

        drawReduction (g);

        // Wash out the frequencies outside the processing range (low / high cut).
        for (float x = plot.getX(); x < plot.getRight(); x += 3.0f)
        {
            const float f = freqForX (x + 1.5f);
            const float w = cutWeight (curve.lowCutOn, curve.lowCutFreq, curve.lowCutSlope, false, f)
                          * cutWeight (curve.highCutOn, curve.highCutFreq, curve.highCutSlope, true, f);

            if (w < 0.995f)
            {
                g.setColour (juce::Colour (0xffe4e8ee).withAlpha ((1.0f - w) * 0.75f));
                g.fillRect (x, plot.getY(), 3.0f, plot.getHeight());
            }
        }

        drawSensitivity (g, curve);
        drawNodes (g);
        drawReadouts (g);
    }

    g.setColour (Palette::outline);
    g.drawRoundedRectangle (plot.reduced (0.5f), corner, 1.0f);
}

void SpectrumView::drawGrid (juce::Graphics& g)
{
    const float freqs[] = { 20, 30, 40, 50, 60, 70, 80, 90, 100, 200, 300, 400, 500, 600, 700, 800, 900,
                            1000, 2000, 3000, 4000, 5000, 6000, 7000, 8000, 9000, 10000, 20000 };

    for (float f : freqs)
    {
        const bool major = (f == 100.0f || f == 1000.0f || f == 10000.0f);
        g.setColour (juce::Colour (major ? 0xffe2e6ec : 0xfff0f2f5));
        g.drawVerticalLine (juce::roundToInt (xForFreq (f)), plot.getY(), plot.getBottom());
    }

    g.setFont (makeFont (11.0f, true));

    for (float f : { 50.0f, 100.0f, 200.0f, 500.0f, 1000.0f, 2000.0f, 5000.0f, 10000.0f })
    {
        const auto label = f >= 1000.0f ? juce::String ((int) (f / 1000.0f)) + "k" : juce::String ((int) f);
        g.setColour (Palette::textFaint);
        g.drawText (label, juce::Rectangle<float> (xForFreq (f) + 4.0f, plot.getBottom() - 18.0f, 40.0f, 14.0f),
                    juce::Justification::centredLeft, false);
    }

    // Reduction scale (from the top)
    for (float db : { 6.0f, 12.0f, 18.0f, 24.0f })
    {
        const float y = yReduction (db);
        g.setColour (Palette::honey.withAlpha (0.12f));
        g.drawHorizontalLine (juce::roundToInt (y), plot.getX(), plot.getRight());
        g.setColour (Palette::orange.withAlpha (0.65f));
        g.drawText ("-" + juce::String ((int) db), juce::Rectangle<float> (plot.getRight() - 36.0f, y - 7.0f, 30.0f, 14.0f),
                    juce::Justification::centredRight, false);
    }

    // Sensitivity zero line and scale
    const float y0 = ySensitivity (0.0f);
    g.setColour (Palette::curve.withAlpha (0.18f));
    const float dash[] = { 4.0f, 4.0f };
    g.drawDashedLine (juce::Line<float> (plot.getX(), y0, plot.getRight(), y0), dash, 2, 1.0f);

}

void SpectrumView::drawAnalyzer (juce::Graphics& g)
{
    if (numPoints < 2)
        return;

    juce::Path fill, inLine, outLine;
    bool started = false;
    float lastX = plot.getX();

    for (int i = 0; i < numPoints; ++i)
    {
        const float f = gridFLo * std::exp2 ((float) i / (float) gridPPO);

        if (f < minHz || f > maxHz)
            continue;

        const float x = xForFreq (f);
        const float tilt = tiltDb (f);
        const float yIn = ySpectrum (shownIn[(size_t) i] + tilt);
        const float yOut = ySpectrum (shownOut[(size_t) i] + tilt);

        if (! started)
        {
            fill.startNewSubPath (x, plot.getBottom());
            fill.lineTo (x, yIn);
            inLine.startNewSubPath (x, yIn);
            outLine.startNewSubPath (x, yOut);
            started = true;
        }
        else
        {
            fill.lineTo (x, yIn);
            inLine.lineTo (x, yIn);
            outLine.lineTo (x, yOut);
        }

        lastX = x;
    }

    if (! started)
        return;

    fill.lineTo (lastX, plot.getBottom());
    fill.closeSubPath();

    g.setGradientFill (juce::ColourGradient (Palette::spectrumIn.withAlpha (0.8f), 0.0f, plot.getY() + plot.getHeight() * 0.25f,
                                             Palette::spectrumIn.withAlpha (0.2f), 0.0f, plot.getBottom(), false));
    g.fillPath (fill);
    g.setColour (Palette::spectrumIn.darker (0.15f));
    g.strokePath (inLine, juce::PathStrokeType (1.0f));
    g.setColour (Palette::spectrumOut.withAlpha (0.8f));
    g.strokePath (outLine, juce::PathStrokeType (1.3f));
}

void SpectrumView::drawReduction (juce::Graphics& g)
{
    if (numPoints < 2)
        return;

    juce::Path area, line;
    bool started = false;
    float lastX = plot.getX();

    for (int i = 0; i < numPoints; ++i)
    {
        const float f = gridFLo * std::exp2 ((float) i / (float) gridPPO);

        if (f < minHz || f > maxHz)
            continue;

        const float x = xForFreq (f);
        const float y = yReduction (shownRed[(size_t) i]);

        if (! started)
        {
            area.startNewSubPath (x, plot.getY());
            area.lineTo (x, y);
            line.startNewSubPath (x, y);
            started = true;
        }
        else
        {
            area.lineTo (x, y);
            line.lineTo (x, y);
        }

        lastX = x;
    }

    if (! started)
        return;

    area.lineTo (lastX, plot.getY());
    area.closeSubPath();

    // Honey-and-lemon gradient, like a glossy sweet
    juce::ColourGradient fillGradient (juce::Colour (0xffffc83d).withAlpha (0.95f), 0.0f, plot.getY(),
                                       Palette::orange.withAlpha (0.6f), 0.0f, yReduction (12.0f), false);
    g.setGradientFill (fillGradient);
    g.fillPath (area);
    g.setColour (Palette::orange);
    g.strokePath (line, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void SpectrumView::drawSensitivity (juce::Graphics& g, const CurveSettings& curve)
{
    // Scale for the bands (+-24 dB), on top of the analyser so it stays readable
    g.setFont (makeFont (10.5f, true));

    for (float db : { 24.0f, 12.0f, 0.0f, -12.0f, -24.0f })
    {
        const float y = ySensitivity (db);
        g.setColour (Palette::curve.withAlpha (0.5f));
        g.drawText ((db > 0.0f ? "+" : "") + juce::String ((int) db), juce::Rectangle<float> (plot.getX() + 8.0f, y - 7.0f, 30.0f, 14.0f),
                    juce::Justification::centredLeft, false);
    }

    juce::Path line, area;
    const float y0 = ySensitivity (0.0f);
    bool any = false;
    bool first = true;

    for (float x = plot.getX(); x <= plot.getRight() + 0.5f; x += 2.0f)
    {
        const float db = displayCurveDb (curve, freqForX (x));
        const float y = juce::jmin (ySensitivity (db), plot.getBottom() + 4.0f);
        any = any || std::abs (db) > 0.05f;

        if (std::exchange (first, false))
        {
            line.startNewSubPath (x, y);
            area.startNewSubPath (x, y0);
            area.lineTo (x, y);
        }
        else
        {
            line.lineTo (x, y);
            area.lineTo (x, y);
        }
    }

    area.lineTo (plot.getRight(), y0);
    area.closeSubPath();

    if (any)
    {
        g.setColour (Palette::curve.withAlpha (0.05f));
        g.fillPath (area);
    }

    g.setColour (Palette::curve.withAlpha (any ? 0.85f : 0.3f));
    g.strokePath (line, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void SpectrumView::drawNodes (juce::Graphics& g)
{
    for (int i = 0; i < numNodes; ++i)
    {
        const auto& n = nodes[(size_t) i];
        const bool on = value (n.on) > 0.5f;
        const bool active = (i == hoverNode || i == dragNode);
        const auto c = nodePosition (i);
        const float r = nodeRadius + (active ? 1.5f : 0.0f);
        const auto box = juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (c);
        const auto flavour = nodeFlavour (i);

        if (active)
        {
            g.setColour (flavour.withAlpha (0.16f));
            g.fillEllipse (box.expanded (6.0f));
        }

        if (isCut (i))
        {
            const float corner = 5.0f;

            if (on)
            {
                g.setGradientFill (candyGradient (flavour, box));
                g.fillRoundedRectangle (box, corner);
                drawGloss (g, box, corner, 0.25f);
            }
            else
            {
                g.setColour (Palette::panel);
                g.fillRoundedRectangle (box, corner);
                g.setColour (Palette::textFaint);
                g.drawRoundedRectangle (box, corner, 1.2f);
            }
        }
        else if (on)
        {
            drawLozenge (g, box, flavour, true);
        }
        else
        {
            g.setColour (Palette::panel);
            g.fillEllipse (box);
            g.setColour (Palette::textFaint);
            g.drawEllipse (box, 1.2f);
        }

        g.setColour (on ? juce::Colours::white : Palette::textFaint);
        g.setFont (makeFont (12.0f, "Bold"));
        const auto label = i == 0 ? juce::String ("L") : (i == numNodes - 1 ? juce::String ("H") : juce::String (i));
        g.drawText (label, box.translated (0.0f, 0.5f), juce::Justification::centred, false);
    }
}

void SpectrumView::drawLabelBox (juce::Graphics& g, juce::Point<float> anchor, const juce::String& text, juce::Colour colour)
{
    const auto font = makeFont (12.5f, true);
    const float w = juce::GlyphArrangement::getStringWidth (font, text) + 22.0f;
    const float h = 26.0f;
    auto box = juce::Rectangle<float> (anchor.x - w * 0.5f, anchor.y - h - 16.0f, w, h);

    if (box.getY() < plot.getY() + 4.0f)
        box.setY (anchor.y + 16.0f);

    box = box.constrainedWithin (plot.reduced (6.0f));
    juce::Path shape;
    shape.addRoundedRectangle (box, h * 0.5f);
    juce::DropShadow (juce::Colours::black.withAlpha (0.12f), 8, { 0, 2 }).drawForPath (g, shape);
    g.setColour (Palette::panel);
    g.fillPath (shape);
    g.setColour (colour.withAlpha (0.6f));
    g.strokePath (shape, juce::PathStrokeType (1.2f));
    g.setColour (Palette::text);
    g.setFont (font);
    g.drawText (text, box, juce::Justification::centred, false);
}

void SpectrumView::drawReadouts (juce::Graphics& g)
{
    // Strongest current reduction, top left
    g.setFont (makeFont (12.5f, "Bold").withExtraKerningFactor (0.06f));
    g.setColour (Palette::orange.withAlpha (shownMax > 0.05f ? 1.0f : 0.45f));
    g.drawText ("MAX  -" + juce::String (shownMax, 1) + " dB", juce::Rectangle<float> (plot.getX() + 14.0f, plot.getY() + 10.0f, 160.0f, 18.0f),
                juce::Justification::centredLeft, false);

    const int shownNode = dragNode >= 0 ? dragNode : hoverNode;

    if (shownNode >= 0)
    {
        drawLabelBox (g, nodePosition (shownNode), nodeDescription (shownNode), nodeFlavour (shownNode));
        return;
    }

    if (mouseInside && plot.contains (mousePos))
    {
        const float f = freqForX (mousePos.x);
        g.setColour (Palette::curve.withAlpha (0.12f));
        g.drawVerticalLine (juce::roundToInt (mousePos.x), plot.getY(), plot.getBottom());

        auto text = params::formatHz (f) + "   " + params::noteName (f);
        const float red = reductionAt (f);

        if (red > 0.05f)
            text << "   -" << juce::String (red, 1) << " dB";

        drawLabelBox (g, { mousePos.x, plot.getY() + 48.0f }, text, Palette::textFaint);
    }
}

//==============================================================================
void SpectrumView::mouseEnter (const juce::MouseEvent& e)
{
    mouseInside = true;
    mousePos = e.position;
}

void SpectrumView::mouseMove (const juce::MouseEvent& e)
{
    mouseInside = true;
    mousePos = e.position;
    const int n = nodeAt (e.position);

    if (n != hoverNode)
    {
        hoverNode = n;
        setMouseCursor (n >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
    }

    repaint();
}

void SpectrumView::mouseExit (const juce::MouseEvent&)
{
    mouseInside = false;
    hoverNode = -1;
    repaint();
}

void SpectrumView::mouseDown (const juce::MouseEvent& e)
{
    const int n = nodeAt (e.position);

    if (n < 0)
        return;

    auto& np = nodes[(size_t) n];

    if (e.mods.isPopupMenu())
    {
        showNodeMenu (n);
        return;
    }

    if (e.mods.isAltDown())
    {
        setAsGesture (np.on, value (np.on) > 0.5f ? 0.0f : 1.0f);
        return;
    }

    dragNode = n;
    dragOffset = nodePosition (n) - e.position;

    if (value (np.on) < 0.5f)
        setAsGesture (np.on, 1.0f);

    np.freq->beginChangeGesture();

    if (np.gain != nullptr)
        np.gain->beginChangeGesture();
}

void SpectrumView::mouseDrag (const juce::MouseEvent& e)
{
    mousePos = e.position;

    if (dragNode < 0)
        return;

    auto& np = nodes[(size_t) dragNode];
    const auto pos = e.position + dragOffset;
    set (np.freq, freqForX (juce::jlimit (plot.getX(), plot.getRight(), pos.x)));

    if (np.gain != nullptr)
        set (np.gain, juce::jlimit (-sensRangeDb, sensRangeDb, sensitivityForY (pos.y)));

    repaint();
}

void SpectrumView::mouseUp (const juce::MouseEvent&)
{
    if (dragNode < 0)
        return;

    auto& np = nodes[(size_t) dragNode];
    np.freq->endChangeGesture();

    if (np.gain != nullptr)
        np.gain->endChangeGesture();

    dragNode = -1;
    repaint();
}

void SpectrumView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int n = nodeAt (e.position);

    if (n < 0)
        return;

    auto& np = nodes[(size_t) n];

    if (isCut (n))
        setAsGesture (np.on, value (np.on) > 0.5f ? 0.0f : 1.0f);
    else
        setAsGesture (np.gain, 0.0f);
}

void SpectrumView::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel)
{
    const int n = nodeAt (e.position);

    if (n < 0)
    {
        Component::mouseWheelMove (e, wheel);
        return;
    }

    auto& np = nodes[(size_t) n];
    const float delta = (wheel.isReversed ? -wheel.deltaY : wheel.deltaY);

    if (isCut (n))
    {
        const int slope = juce::jlimit (0, 3, juce::roundToInt (value (np.slope)) + (delta > 0 ? 1 : -1));
        setAsGesture (np.slope, (float) slope);
    }
    else
    {
        setAsGesture (np.q, juce::jlimit (0.1f, 10.0f, value (np.q) * std::exp (delta * 1.2f)));
    }

    repaint();
}

void SpectrumView::showNodeMenu (int n)
{
    auto& np = nodes[(size_t) n];
    juce::PopupMenu m;
    m.setLookAndFeel (&getLookAndFeel());
    m.addSectionHeader (isCut (n) ? (n == 0 ? "Low cut" : "High cut") : "Band " + juce::String (n));
    m.addItem (1, "Enabled", true, value (np.on) > 0.5f);
    m.addSeparator();

    if (isCut (n))
    {
        const auto slopes = params::slopeChoices();
        for (int i = 0; i < slopes.size(); ++i)
            m.addItem (10 + i, slopes[i], true, juce::roundToInt (value (np.slope)) == i);
    }
    else
    {
        const auto types = params::bandTypeChoices();
        for (int i = 0; i < types.size(); ++i)
            m.addItem (10 + i, types[i], true, juce::roundToInt (value (np.type)) == i);
    }

    m.addSeparator();
    m.addItem (2, isCut (n) ? "Reset" : "Reset band");

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                                               .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (1, 1).withPosition (nodePosition (n).toInt()))),
                     [safe = juce::Component::SafePointer<SpectrumView> (this), n] (int result)
                     {
                         if (safe == nullptr || result == 0)
                             return;

                         auto& p = safe->nodes[(size_t) n];

                         if (result == 1)
                             safe->setAsGesture (p.on, safe->value (p.on) > 0.5f ? 0.0f : 1.0f);
                         else if (result >= 10)
                             safe->setAsGesture (isCut (n) ? p.slope : p.type, (float) (result - 10));
                         else if (result == 2)
                             for (auto* param : { p.on, p.freq, p.gain, p.q, p.type, p.slope })
                                 if (param != nullptr)
                                 {
                                     param->beginChangeGesture();
                                     param->setValueNotifyingHost (param->getDefaultValue());
                                     param->endChangeGesture();
                                 }

                         safe->repaint();
                     });
}
} // namespace lindra::ui

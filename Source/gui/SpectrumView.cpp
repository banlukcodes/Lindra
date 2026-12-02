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
    constexpr float sensCentre = 0.62f, sensHeight = 0.3f;   // +-range spans 32 %..92 % of the height
    constexpr float nodeRadius = 8.5f;
    constexpr float rangeSteps[] = { 6.0f, 12.0f, 18.0f, 24.0f };

    /** The reduction is drawn in the colour of the active A/B slot: honey and orange for A, blue for B. */
    struct ReductionColours
    {
        juce::Colour light, grid, line;
    };

    ReductionColours reductionColours (bool slotB)
    {
        if (slotB)
            return { juce::Colour (0xff9adcfa), Palette::mint, juce::Colour (0xff0a8fd1) };

        return { juce::Colour (0xffffc83d), Palette::honey, Palette::orange };
    }

    /** The bands are like a box of assorted lozenges; low and high cut are neutral. */
    juce::Colour nodeFlavour (int node)
    {
        if (node < 1 || node > CurveSettings::numBands)
            return Palette::curve;

        const juce::Colour flavours[] = { Palette::strawberry, Palette::citrus, Palette::honey, Palette::mint,
                                          Palette::grape, Palette::ginger, Palette::orange, Palette::lemon };
        return flavours[(node - 1) % 8];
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

    nodes[0] = { get (params::lowCutOn), get (params::lowCutFreq), nullptr, get (params::lowCutQ), nullptr, get (params::lowCutSlope) };
    nodes[highCut] = { get (params::highCutOn), get (params::highCutFreq), nullptr, get (params::highCutQ), nullptr, get (params::highCutSlope) };

    for (int b = 0; b < CurveSettings::numBands; ++b)
        nodes[(size_t) b + 1] = { get (params::bandId (b, "on")), get (params::bandId (b, "freq")), get (params::bandId (b, "gain")),
                                  get (params::bandId (b, "q")), get (params::bandId (b, "type")), nullptr };

    setOpaque (true);
    shownIn.fill (-160.0f);
    shownOut.fill (-160.0f);
    targetIn.fill (-160.0f);
    targetOut.fill (-160.0f);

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

bool SpectrumView::isActive (int node) const
{
    return value (nodes[(size_t) node].on) > 0.5f;
}

int SpectrumView::freeBand() const
{
    for (int i = 1; i <= CurveSettings::numBands; ++i)
        if (! isActive (i))
            return i;

    return -1;
}

CurveSettings SpectrumView::readCurve() const
{
    CurveSettings c;
    c.lowCutOn = isActive (0);
    c.lowCutFreq = value (nodes[0].freq);
    c.lowCutSlope = juce::roundToInt (value (nodes[0].slope));
    c.lowCutQ = value (nodes[0].q);
    c.highCutOn = isActive (highCut);
    c.highCutFreq = value (nodes[highCut].freq);
    c.highCutSlope = juce::roundToInt (value (nodes[highCut].slope));
    c.highCutQ = value (nodes[highCut].q);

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

CurveSettings SpectrumView::withGhost (CurveSettings c) const
{
    switch (ghost.kind)
    {
        case Kind::LowCut:
            c.lowCutOn = true; c.lowCutFreq = ghost.freq; c.lowCutSlope = 1; c.lowCutQ = CurveSettings::neutralQ;
            break;

        case Kind::HighCut:
            c.highCutOn = true; c.highCutFreq = ghost.freq; c.highCutSlope = 1; c.highCutQ = CurveSettings::neutralQ;
            break;

        case Kind::Bell:
        case Kind::LowShelf:
        case Kind::HighShelf:
        {
            auto& band = c.bands[(size_t) juce::jlimit (0, CurveSettings::numBands - 1, ghost.node - 1)];
            band.enabled = true;
            band.type = ghost.kind == Kind::Bell ? BandType::Bell : (ghost.kind == Kind::LowShelf ? BandType::LowShelf : BandType::HighShelf);
            band.freq = ghost.freq;
            band.gainDb = ghost.gainDb;
            band.q = ghost.kind == Kind::Bell ? 1.0f : 0.71f;
            break;
        }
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
    return plot.getY() + plot.getHeight() * (sensCentre - (db / shownRange) * sensHeight);
}

float SpectrumView::sensitivityForY (float y) const noexcept
{
    return ((sensCentre - (y - plot.getY()) / juce::jmax (1.0f, plot.getHeight())) / sensHeight) * shownRange;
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

    // Bands sit at their gain. A cut sits on the curve at its cutoff, where the height is set by
    // its Q (resonance), so dragging it up and down changes the Q, like in an EQ.
    const float y = isCut (node) ? ySensitivity (curveDb (readCurve(), value (n.freq))) : ySensitivity (value (n.gain));
    return { x, juce::jlimit (plot.getY() + margin, plot.getBottom() - margin, y) };
}

juce::Point<float> SpectrumView::ghostPosition() const
{
    const float x = xForFreq (ghost.freq);
    const bool cut = ghost.kind == Kind::LowCut || ghost.kind == Kind::HighCut;
    return { x, cut ? ySensitivity (curveDb (withGhost (readCurve()), ghost.freq)) : ySensitivity (ghost.gainDb) };
}

int SpectrumView::nodeAt (juce::Point<float> p) const
{
    int best = -1;
    float bestDist = nodeRadius + 6.0f;

    for (int i = 0; i < numNodes; ++i)
    {
        if (! isActive (i))
            continue;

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

    if (isCut (node))
    {
        const auto slope = params::slopeChoices()[juce::roundToInt (value (n.slope))];
        return juce::String (node == 0 ? "Low cut" : "High cut") + "  " + params::formatHz (value (n.freq)) + "  " + slope
             + "  Q " + juce::String (value (n.q), 2);
    }

    const auto type = params::bandTypeChoices()[juce::roundToInt (value (n.type))];
    return type + "  " + params::formatHz (value (n.freq)) + "  " + params::formatDb (value (n.gain), true)
         + "  Q " + juce::String (value (n.q), 2);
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
    updateRange (dt);
    repaint();
}

void SpectrumView::updateRange (float dt)
{
    // The curve's scale follows the biggest adjustment in steps, both up and down, also while
    // dragging. It grows as soon as something gets close to the edge and shrinks only when
    // everything fits comfortably in a smaller step, so it never flickers between two steps.
    float needed = 0.0f;
    const auto curve = readCurve();

    for (int i = 0; i < numNodes; ++i)
    {
        if (! isActive (i))
            continue;

        needed = std::max (needed, isCut (i) ? std::abs (curveDb (curve, value (nodes[(size_t) i].freq)))
                                             : std::abs (value (nodes[(size_t) i].gain)));
    }

    float fits = rangeSteps[std::size (rangeSteps) - 1];

    for (float step : rangeSteps)
    {
        if (needed <= step * 0.92f)
        {
            fits = step;
            break;
        }
    }

    if (fits > targetRange)
    {
        targetRange = fits;
    }
    else if (fits < targetRange)
    {
        for (float step : rangeSteps)
        {
            if (step < targetRange && needed <= step * 0.75f)
            {
                targetRange = step;
                break;
            }
        }
    }

    shownRange += (targetRange - shownRange) * (1.0f - std::exp (-dt / 0.15f));
}

void SpectrumView::previewGhostAt (juce::Point<float> rel)
{
    mouseInside = true;
    mousePos = { plot.getX() + rel.x * plot.getWidth(), plot.getY() + rel.y * plot.getHeight() };
    updateGhost (mousePos);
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
            const float w = cutWeight (curve.lowCutOn, curve.lowCutFreq, curve.lowCutSlope, curve.lowCutQ, false, f)
                          * cutWeight (curve.highCutOn, curve.highCutFreq, curve.highCutSlope, curve.highCutQ, true, f);

            if (w < 0.995f)
            {
                g.setColour (juce::Colour (0xffe4e8ee).withAlpha ((1.0f - w) * 0.75f));
                g.fillRect (x, plot.getY(), 3.0f, plot.getHeight());
            }
        }

        drawCurve (g, curve, false);

        if (ghost.visible && dragNode < 0)
            drawCurve (g, withGhost (curve), true);

        drawNodes (g);

        if (ghost.visible && dragNode < 0)
            drawGhost (g);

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
    const auto rc = reductionColours (processor.presets.getActiveSlot() == 1);

    for (float db : { 6.0f, 12.0f, 18.0f, 24.0f })
    {
        const float y = yReduction (db);
        g.setColour (rc.grid.withAlpha (0.12f));
        g.drawHorizontalLine (juce::roundToInt (y), plot.getX(), plot.getRight());
        g.setColour (rc.line.withAlpha (0.65f));
        g.drawText ("-" + juce::String ((int) db), juce::Rectangle<float> (plot.getRight() - 36.0f, y - 7.0f, 30.0f, 14.0f),
                    juce::Justification::centredRight, false);
    }

    // Sensitivity zero line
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

    // A glossy gradient like a sweet: honey and lemon for A, blue for B
    const auto rc = reductionColours (processor.presets.getActiveSlot() == 1);
    juce::ColourGradient fillGradient (rc.light.withAlpha (0.95f), 0.0f, plot.getY(),
                                       rc.line.withAlpha (0.6f), 0.0f, yReduction (12.0f), false);
    g.setGradientFill (fillGradient);
    g.fillPath (area);
    g.setColour (rc.line);
    g.strokePath (line, juce::PathStrokeType (2.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void SpectrumView::drawCurve (juce::Graphics& g, const CurveSettings& curve, bool asGhost)
{
    if (! asGhost)
    {
        // Scale for the curve, on top of the analyser so it stays readable. The numbers follow
        // the step the scale is heading for; their positions glide with the animation.
        g.setFont (makeFont (10.5f, true));

        for (float f : { 1.0f, 0.5f, 0.0f, -0.5f, -1.0f })
        {
            const float db = f * targetRange;
            const float y = ySensitivity (db);
            g.setColour (Palette::curve.withAlpha (0.5f));
            g.drawText ((db > 0.0f ? "+" : "") + juce::String (db, std::abs (db - std::round (db)) > 0.01f ? 1 : 0),
                        juce::Rectangle<float> (plot.getX() + 8.0f, y - 7.0f, 34.0f, 14.0f), juce::Justification::centredLeft, false);
        }
    }

    juce::Path line, area;
    const float y0 = ySensitivity (0.0f);
    bool any = false;
    bool first = true;

    for (float x = plot.getX(); x <= plot.getRight() + 0.5f; x += 2.0f)
    {
        const float db = curveDb (curve, freqForX (x));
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

    if (asGhost)
    {
        juce::Path dashed;
        const float dashes[] = { 5.0f, 4.0f };
        juce::PathStrokeType (1.6f).createDashedStroke (dashed, line, dashes, 2);
        g.setColour (Palette::curve.withAlpha (0.35f));
        g.fillPath (dashed);
        return;
    }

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
        if (! isActive (i))
            continue;

        const bool active = (i == hoverNode || i == dragNode);
        const float r = nodeRadius + (active ? 1.5f : 0.0f);
        const auto box = juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (nodePosition (i));
        const auto flavour = nodeFlavour (i);

        if (active)
        {
            g.setColour (flavour.withAlpha (0.16f));
            g.fillEllipse (box.expanded (6.0f));
        }

        drawLozenge (g, box, flavour, true);
    }
}

void SpectrumView::drawGhost (juce::Graphics& g)
{
    const auto c = ghostPosition();
    const auto box = juce::Rectangle<float> (nodeRadius * 2.0f, nodeRadius * 2.0f).withCentre (c);

    g.beginTransparencyLayer (0.45f);
    drawLozenge (g, box, nodeFlavour (ghost.node), false);
    g.endTransparencyLayer();

    // A small badge with the shape of the band that a click creates
    auto badge = juce::Rectangle<float> (34.0f, 22.0f).withPosition (c.x + 14.0f, c.y - 34.0f);

    if (badge.getRight() > plot.getRight() - 6.0f)
        badge.setX (c.x - 14.0f - badge.getWidth());

    if (badge.getY() < plot.getY() + 6.0f)
        badge.setY (c.y + 14.0f);

    juce::Path shape;
    shape.addRoundedRectangle (badge, 7.0f);
    juce::DropShadow (juce::Colours::black.withAlpha (0.12f), 6, { 0, 1 }).drawForPath (g, shape);
    g.setColour (Palette::panel);
    g.fillPath (shape);
    g.setColour (Palette::outline);
    g.strokePath (shape, juce::PathStrokeType (1.0f));
    drawKindIcon (g, badge.reduced (7.0f, 5.0f), ghost.kind, Palette::curve);
}

void SpectrumView::drawKindIcon (juce::Graphics& g, juce::Rectangle<float> r, Kind kind, juce::Colour colour)
{
    const float l = r.getX(), t = r.getY(), w = r.getWidth(), b = r.getBottom(), cx = r.getCentreX();
    juce::Path p;

    switch (kind)
    {
        case Kind::Bell:
            p.startNewSubPath (l, b);
            p.cubicTo (l + w * 0.32f, b, cx - w * 0.16f, t, cx, t);
            p.cubicTo (cx + w * 0.16f, t, l + w * 0.68f, b, l + w, b);
            break;

        case Kind::LowShelf:
            p.startNewSubPath (l, t);
            p.lineTo (l + w * 0.22f, t);
            p.cubicTo (cx, t, cx, b, l + w * 0.78f, b);
            p.lineTo (l + w, b);
            break;

        case Kind::HighShelf:
            p.startNewSubPath (l, b);
            p.lineTo (l + w * 0.22f, b);
            p.cubicTo (cx, b, cx, t, l + w * 0.78f, t);
            p.lineTo (l + w, t);
            break;

        case Kind::LowCut:
            p.startNewSubPath (l + w * 0.08f, b);
            p.cubicTo (l + w * 0.3f, t + (b - t) * 0.1f, cx, t, l + w * 0.65f, t);
            p.lineTo (l + w, t);
            break;

        case Kind::HighCut:
            p.startNewSubPath (l, t);
            p.lineTo (l + w * 0.35f, t);
            p.cubicTo (cx, t, l + w * 0.7f, t + (b - t) * 0.1f, l + w * 0.92f, b);
            break;
    }

    g.setColour (colour);
    g.strokePath (p, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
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
    // Strongest current reduction (the deepest point of the orange curve), top left: just the value
    const bool reducing = shownMax >= 0.05f;
    g.setFont (makeFont (12.5f, "Bold").withExtraKerningFactor (0.06f));
    g.setColour (reductionColours (processor.presets.getActiveSlot() == 1).line.withAlpha (reducing ? 1.0f : 0.45f));
    g.drawText (reducing ? "-" + juce::String (shownMax, 1) + " dB" : juce::String ("0.0 dB"),
                juce::Rectangle<float> (plot.getX() + 14.0f, plot.getY() + 10.0f, 120.0f, 18.0f),
                juce::Justification::centredLeft, false);

    const int shownNode = dragNode >= 0 ? dragNode : hoverNode;

    if (shownNode >= 0 && isActive (shownNode))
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
void SpectrumView::updateGhost (juce::Point<float> p)
{
    ghost.visible = false;

    if (! plot.contains (p) || dragNode >= 0 || nodeAt (p) >= 0)
        return;

    // Where you are decides what a click creates: cuts at the very edges, shelves next to them,
    // bells in the middle. A taken cut falls back to a shelf.
    const float t = (p.x - plot.getX()) / juce::jmax (1.0f, plot.getWidth());
    Kind kind = t < 0.07f ? Kind::LowCut : (t > 0.93f ? Kind::HighCut : (t < 0.2f ? Kind::LowShelf : (t > 0.8f ? Kind::HighShelf : Kind::Bell)));
    int node = -1;

    if (kind == Kind::LowCut)   { if (! isActive (0)) node = 0; else kind = Kind::LowShelf; }
    if (kind == Kind::HighCut)  { if (! isActive (highCut)) node = highCut; else kind = Kind::HighShelf; }

    if (node < 0)
        node = freeBand();

    if (node < 0)
        return;   // all bands are in use

    ghost.visible = true;
    ghost.node = node;
    ghost.kind = kind;
    ghost.freq = freqForX (p.x);
    const float maxDb = CurveSettings::maxBandDb;
    ghost.gainDb = isCut (node) ? 0.0f : std::round (juce::jlimit (-maxDb, maxDb, sensitivityForY (p.y)) * 10.0f) / 10.0f;
}

void SpectrumView::createFromGhost (juce::Point<float> mouse)
{
    const int n = ghost.node;
    auto& np = nodes[(size_t) n];

    if (isCut (n))
    {
        setAsGesture (np.slope, 1.0f);
        setAsGesture (np.q, CurveSettings::neutralQ);
        setAsGesture (np.freq, ghost.freq);
    }
    else
    {
        const auto type = ghost.kind == Kind::Bell ? BandType::Bell : (ghost.kind == Kind::LowShelf ? BandType::LowShelf : BandType::HighShelf);
        setAsGesture (np.type, (float) type);
        setAsGesture (np.q, type == BandType::Bell ? 1.0f : 0.71f);
        setAsGesture (np.freq, ghost.freq);
        setAsGesture (np.gain, ghost.gainDb);
    }

    setAsGesture (np.on, 1.0f);
    ghost.visible = false;
    beginDrag (n, mouse);   // keep the mouse down and drag on, like in FabFilter
}

void SpectrumView::beginDrag (int n, juce::Point<float> mouse)
{
    dragNode = n;
    hoverNode = n;
    dragOffset = nodePosition (n) - mouse;
    lastDragPos = mouse;
    auto& np = nodes[(size_t) n];
    np.freq->beginChangeGesture();

    if (auto* vertical = isCut (n) ? np.q : np.gain)
        vertical->beginChangeGesture();
}

void SpectrumView::deleteNode (int n)
{
    auto& p = nodes[(size_t) n];

    for (auto* param : { p.on, p.freq, p.gain, p.q, p.type, p.slope })
    {
        if (param != nullptr)
        {
            param->beginChangeGesture();
            param->setValueNotifyingHost (param->getDefaultValue());
            param->endChangeGesture();
        }
    }

    if (hoverNode == n)
        hoverNode = -1;
}

//==============================================================================
void SpectrumView::mouseEnter (const juce::MouseEvent& e)
{
    mouseInside = true;
    mousePos = e.position;
    updateGhost (e.position);
}

void SpectrumView::mouseMove (const juce::MouseEvent& e)
{
    mouseInside = true;
    mousePos = e.position;
    hoverNode = nodeAt (e.position);
    updateGhost (e.position);
    setMouseCursor (hoverNode >= 0 ? juce::MouseCursor::DraggingHandCursor
                                   : (ghost.visible ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor));
    repaint();
}

void SpectrumView::mouseExit (const juce::MouseEvent&)
{
    mouseInside = false;
    hoverNode = -1;
    ghost.visible = false;
    repaint();
}

void SpectrumView::mouseDown (const juce::MouseEvent& e)
{
    const int n = nodeAt (e.position);

    if (n < 0)
    {
        updateGhost (e.position);

        if (ghost.visible && ! e.mods.isPopupMenu())
            createFromGhost (e.position);

        repaint();
        return;
    }

    if (e.mods.isPopupMenu())
    {
        showNodeMenu (n);
        return;
    }

    if (e.mods.isAltDown())
    {
        deleteNode (n);
        repaint();
        return;
    }

    beginDrag (n, e.position);
}

void SpectrumView::mouseDrag (const juce::MouseEvent& e)
{
    mousePos = e.position;

    if (dragNode < 0)
        return;

    auto& np = nodes[(size_t) dragNode];
    const float freq = freqForX (juce::jlimit (plot.getX(), plot.getRight(), e.position.x + dragOffset.x));
    set (np.freq, freq);

    // Vertical moves are relative: dB per pixel at the current scale. The scale can then grow and
    // shrink freely while you drag without changing the value under the mouse by itself.
    const float dbPerPixel = shownRange / juce::jmax (1.0f, plot.getHeight() * sensHeight);
    const float deltaDb = -(e.position.y - lastDragPos.y) * dbPerPixel;
    lastDragPos = e.position;

    if (isCut (dragNode))
        set (np.q, juce::jlimit (0.3f, 4.0f, value (np.q) * std::pow (10.0f, deltaDb / 20.0f)));
    else
        set (np.gain, juce::jlimit (-CurveSettings::maxBandDb, CurveSettings::maxBandDb, value (np.gain) + deltaDb));

    repaint();
}

void SpectrumView::mouseUp (const juce::MouseEvent& e)
{
    if (dragNode < 0)
        return;

    auto& np = nodes[(size_t) dragNode];
    np.freq->endChangeGesture();

    if (auto* vertical = isCut (dragNode) ? np.q : np.gain)
        vertical->endChangeGesture();

    dragNode = -1;
    hoverNode = nodeAt (e.position);
    repaint();
}

void SpectrumView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int n = nodeAt (e.position);

    if (n >= 0)
    {
        deleteNode (n);
        updateGhost (e.position);
        repaint();
    }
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
        setAsGesture (np.slope, (float) juce::jlimit (0, 3, juce::roundToInt (value (np.slope)) + (delta > 0 ? 1 : -1)));
    else
        setAsGesture (np.q, juce::jlimit (0.1f, 10.0f, value (np.q) * std::exp (delta * 1.2f)));

    repaint();
}

void SpectrumView::showNodeMenu (int n)
{
    auto& np = nodes[(size_t) n];
    juce::PopupMenu m;
    m.setLookAndFeel (&getLookAndFeel());
    m.addSectionHeader (isCut (n) ? (n == 0 ? "Low cut" : "High cut") : "Band");

    if (isCut (n))
    {
        const auto slopes = params::slopeChoices();
        for (int i = 0; i < slopes.size(); ++i)
            m.addItem (10 + i, slopes[i], true, juce::roundToInt (value (np.slope)) == i);

        m.addItem (3, "No resonance (Q 0.71)", std::abs (value (np.q) - CurveSettings::neutralQ) > 0.005f);
    }
    else
    {
        const auto types = params::bandTypeChoices();
        for (int i = 0; i < types.size(); ++i)
            m.addItem (10 + i, types[i], true, juce::roundToInt (value (np.type)) == i);
    }

    m.addSeparator();
    m.addItem (2, "Delete");

    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this)
                                               .withTargetScreenArea (localAreaToGlobal (juce::Rectangle<int> (1, 1).withPosition (nodePosition (n).toInt()))),
                     [safe = juce::Component::SafePointer<SpectrumView> (this), n] (int result)
                     {
                         if (safe == nullptr || result == 0)
                             return;

                         auto& p = safe->nodes[(size_t) n];

                         if (result >= 10)
                             safe->setAsGesture (isCut (n) ? p.slope : p.type, (float) (result - 10));
                         else if (result == 3)
                             safe->setAsGesture (p.q, CurveSettings::neutralQ);
                         else if (result == 2)
                             safe->deleteNode (n);

                         safe->repaint();
                     });
}
} // namespace lindra::ui

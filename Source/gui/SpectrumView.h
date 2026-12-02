#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../dsp/AnalyzerData.h"
#include "../dsp/SensitivityCurve.h"

class LindraAudioProcessor;

namespace lindra::ui
{
/** The main display: input/output spectrum, the live reduction curve (from the top) and the
    sensitivity curve.

    Bands are created by clicking, FabFilter style: hovering over an empty spot shows a ghost
    point with a small icon for the kind of band a click would create (low/high cut near the
    edges, shelves next to them, bells in the middle). The scale of the curve grows and shrinks
    in steps (+-6/12/18/24 dB) with the size of the adjustments. */
class SpectrumView : public juce::Component,
                     public juce::SettableTooltipClient
{
public:
    explicit SpectrumView (LindraAudioProcessor&);

    /** Called by the editor's timer with the newest analyser frame (or nullptr). */
    void advance (const AnalyzerFrame* frame, float dtSeconds);

    /** Shows the ghost as if the mouse were at a relative position (0..1) in the display.
        Used for screenshots. */
    void previewGhostAt (juce::Point<float> relativePosition);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    static constexpr int numNodes = CurveSettings::numBands + 2;   // 0 = low cut, then the bands, last = high cut
    static constexpr int highCut = numNodes - 1;
    enum class Kind { Bell = 0, LowShelf, HighShelf, LowCut, HighCut };

    struct NodeParams
    {
        juce::RangedAudioParameter* on = nullptr;
        juce::RangedAudioParameter* freq = nullptr;
        juce::RangedAudioParameter* gain = nullptr;    // bands
        juce::RangedAudioParameter* q = nullptr;       // bands and cuts
        juce::RangedAudioParameter* type = nullptr;    // bands
        juce::RangedAudioParameter* slope = nullptr;   // cuts
    };

    struct Ghost
    {
        bool visible = false;
        int node = -1;
        Kind kind = Kind::Bell;
        float freq = 1000.0f, gainDb = 0.0f;
    };

    static bool isCut (int node) noexcept     { return node == 0 || node == numNodes - 1; }
    static float tiltDb (float hz) noexcept   { return 3.0f * std::log2 (hz / 1000.0f); }

    float value (const juce::RangedAudioParameter*) const;
    void set (juce::RangedAudioParameter*, float realValue);
    void setAsGesture (juce::RangedAudioParameter*, float realValue);
    bool isActive (int node) const;
    int freeBand() const;
    CurveSettings readCurve() const;
    CurveSettings withGhost (CurveSettings curve) const;

    float xForFreq (float hz) const noexcept;
    float freqForX (float x) const noexcept;
    float ySpectrum (float db) const noexcept;
    float yReduction (float db) const noexcept;
    float ySensitivity (float db) const noexcept;
    float sensitivityForY (float y) const noexcept;
    float reductionAt (float hz) const noexcept;

    juce::Point<float> nodePosition (int node) const;
    juce::Point<float> ghostPosition() const;
    int nodeAt (juce::Point<float> p) const;
    juce::String nodeDescription (int node) const;
    void showNodeMenu (int node);
    void deleteNode (int node);
    void updateGhost (juce::Point<float> p);
    void createFromGhost (juce::Point<float> mouse);
    void beginDrag (int node, juce::Point<float> mouse);
    void updateRange (float dtSeconds);

    void drawGrid (juce::Graphics&);
    void drawAnalyzer (juce::Graphics&);
    void drawReduction (juce::Graphics&);
    void drawCurve (juce::Graphics&, const CurveSettings&, bool asGhost);
    void drawNodes (juce::Graphics&);
    void drawGhost (juce::Graphics&);
    void drawReadouts (juce::Graphics&);
    void drawLabelBox (juce::Graphics&, juce::Point<float> anchor, const juce::String& text, juce::Colour colour);
    static void drawKindIcon (juce::Graphics&, juce::Rectangle<float> area, Kind kind, juce::Colour colour);

    LindraAudioProcessor& processor;
    std::array<NodeParams, numNodes> nodes;
    juce::Rectangle<float> plot;

    std::array<float, AnalyzerFrame::maxPoints> shownIn {}, shownOut {}, shownRed {}, targetIn {}, targetOut {}, targetRed {};
    int numPoints = 0;
    float gridFLo = 20.0f;
    int gridPPO = 64;
    float shownMax = 0.0f, targetMax = 0.0f;
    float secondsSinceFrame = 10.0f;

    float shownRange = 6.0f, targetRange = 6.0f;   // scale of the sensitivity curve (+- dB)
    Ghost ghost;
    int hoverNode = -1, dragNode = -1;
    juce::Point<float> dragOffset, mousePos, lastDragPos;
    bool mouseInside = false;
};
} // namespace lindra::ui

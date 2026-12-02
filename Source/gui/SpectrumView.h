#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "../dsp/AnalyzerData.h"
#include "../dsp/SensitivityCurve.h"

class LindraAudioProcessor;

namespace lindra::ui
{
/** The main display: input/output spectrum, the live reduction curve (from the top)
    and the editable sensitivity curve with its six nodes (low cut, four bands, high cut). */
class SpectrumView : public juce::Component,
                     public juce::SettableTooltipClient
{
public:
    explicit SpectrumView (LindraAudioProcessor&);

    /** Called by the editor's timer with the newest analyser frame (or nullptr). */
    void advance (const AnalyzerFrame* frame, float dtSeconds);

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
    static constexpr int numNodes = 6;   // 0 = low cut, 1..4 = bands, 5 = high cut

    struct NodeParams
    {
        juce::RangedAudioParameter* on = nullptr;
        juce::RangedAudioParameter* freq = nullptr;
        juce::RangedAudioParameter* gain = nullptr;    // bands
        juce::RangedAudioParameter* q = nullptr;       // bands
        juce::RangedAudioParameter* type = nullptr;    // bands
        juce::RangedAudioParameter* slope = nullptr;   // cuts
    };

    static bool isCut (int node) noexcept     { return node == 0 || node == numNodes - 1; }
    static float tiltDb (float hz) noexcept   { return 3.0f * std::log2 (hz / 1000.0f); }

    float value (const juce::RangedAudioParameter*) const;
    void set (juce::RangedAudioParameter*, float realValue);
    void setAsGesture (juce::RangedAudioParameter*, float realValue);
    CurveSettings readCurve() const;

    float xForFreq (float hz) const noexcept;
    float freqForX (float x) const noexcept;
    float ySpectrum (float db) const noexcept;
    float yReduction (float db) const noexcept;
    float ySensitivity (float db) const noexcept;
    float sensitivityForY (float y) const noexcept;
    float reductionAt (float hz) const noexcept;
    static float displayCurveDb (const CurveSettings& curve, float hz) noexcept;

    juce::Point<float> nodePosition (int node) const;
    int nodeAt (juce::Point<float> p) const;
    juce::String nodeDescription (int node) const;
    void showNodeMenu (int node);

    void drawGrid (juce::Graphics&);
    void drawAnalyzer (juce::Graphics&);
    void drawReduction (juce::Graphics&);
    void drawSensitivity (juce::Graphics&, const CurveSettings&);
    void drawNodes (juce::Graphics&);
    void drawReadouts (juce::Graphics&);
    void drawLabelBox (juce::Graphics&, juce::Point<float> anchor, const juce::String& text, juce::Colour colour);

    LindraAudioProcessor& processor;
    std::array<NodeParams, numNodes> nodes;
    juce::Rectangle<float> plot;

    std::array<float, AnalyzerFrame::maxPoints> shownIn {}, shownOut {}, shownRed {}, targetIn {}, targetOut {}, targetRed {};
    int numPoints = 0;
    float gridFLo = 20.0f;
    int gridPPO = 64;
    float shownMax = 0.0f, targetMax = 0.0f;
    float secondsSinceFrame = 10.0f;

    int hoverNode = -1, dragNode = -1;
    juce::Point<float> dragOffset, mousePos;
    bool mouseInside = false;
};
} // namespace lindra::ui

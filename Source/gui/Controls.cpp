#include "Controls.h"

#include "LookAndFeel.h"

namespace lindra::ui
{
Knob::Knob (juce::AudioProcessorValueTreeState& state, const juce::String& paramID, const juce::String& captionText,
            juce::Colour accent, bool bipolar)
    : caption (captionText), param (*state.getParameter (paramID))
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
    slider.setColour (juce::Slider::rotarySliderFillColourId, accent);
    slider.setMouseDragSensitivity (220);
    slider.setVelocityModeParameters (0.6, 1, 0.0, true, juce::ModifierKeys::shiftModifier);
    slider.getProperties().set ("bipolar", bipolar);
    slider.onValueChange = [this] { repaint(); };
    addAndMakeVisible (slider);

    attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (state, paramID, slider);
    slider.setDoubleClickReturnValue (true, param.convertFrom0to1 (param.getDefaultValue()));
}

void Knob::resized()
{
    auto r = getLocalBounds();
    r.removeFromTop (18);
    r.removeFromBottom (18);
    const int size = juce::jmin (r.getWidth(), r.getHeight());
    slider.setBounds (r.withSizeKeepingCentre (size, size));
}

void Knob::paint (juce::Graphics& g)
{
    auto r = getLocalBounds();
    g.setColour (Palette::textDim);
    g.setFont (makeFont (11.0f, true).withExtraKerningFactor (0.12f));
    g.drawText (caption, r.removeFromTop (18), juce::Justification::centred, false);

    g.setColour (slider.isMouseOverOrDragging() ? Palette::text : Palette::text.withAlpha (0.85f));
    g.setFont (makeFont (13.0f));
    g.drawText (param.getCurrentValueAsText(), r.removeFromBottom (18), juce::Justification::centred, false);
}

//==============================================================================
SegmentedChoice::SegmentedChoice (juce::RangedAudioParameter& p, juce::StringArray l, juce::Colour a)
    : labels (std::move (l)), accent (a),
      attachment (p, [this] (float v) { selected = juce::roundToInt (v); repaint(); }, nullptr)
{
    attachment.sendInitialUpdate();
}

void SegmentedChoice::paint (juce::Graphics& g)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (Palette::panelRaised);
    g.fillRoundedRectangle (r, 5.0f);

    const float w = r.getWidth() / (float) juce::jmax (1, labels.size());

    for (int i = 0; i < labels.size(); ++i)
    {
        const auto seg = juce::Rectangle<float> (r.getX() + w * (float) i, r.getY(), w, r.getHeight());

        if (i == selected)
        {
            g.setColour (accent.withAlpha (0.2f));
            g.fillRoundedRectangle (seg.reduced (2.0f), 4.0f);
            g.setColour (accent.withAlpha (0.8f));
            g.drawRoundedRectangle (seg.reduced (2.0f), 4.0f, 1.0f);
        }

        g.setColour (i == selected ? accent.brighter (0.4f) : Palette::textDim);
        g.setFont (makeFont (11.5f, true).withExtraKerningFactor (0.06f));
        g.drawText (labels[i], seg, juce::Justification::centred, false);
    }

    g.setColour (Palette::outline);
    g.drawRoundedRectangle (r, 5.0f, 1.0f);
}

void SegmentedChoice::mouseDown (const juce::MouseEvent& e)
{
    const int index = juce::jlimit (0, labels.size() - 1, (int) ((float) e.x / ((float) getWidth() / (float) labels.size())));

    if (index != selected)
        attachment.setValueAsCompleteGesture ((float) index);
}

//==============================================================================
IconButton::IconButton (const juce::String& name, Icon i) : juce::Button (name), icon (i) {}

void IconButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (down ? Palette::panelRaised.brighter (0.15f) : (highlighted ? Palette::panelRaised.brighter (0.07f) : Palette::panelRaised));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (highlighted ? Palette::outline.brighter (0.3f) : Palette::outline);
    g.drawRoundedRectangle (r, 5.0f, 1.0f);

    const auto c = r.getCentre();
    const float s = juce::jmin (r.getWidth(), r.getHeight()) * 0.22f;
    g.setColour (isEnabled() ? (highlighted ? Palette::text : Palette::textDim) : Palette::textFaint);
    const juce::PathStrokeType stroke (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
    juce::Path p;

    switch (icon)
    {
        case Icon::Undo:
        case Icon::Redo:
        {
            // A curved arrow: an arc over the top that ends pointing down on the left (undo)
            // or, mirrored, on the right (redo).
            const float rad = s * 1.05f;
            const auto cc = c.translated (0.0f, s * 0.2f);
            p.addCentredArc (cc.x, cc.y, rad, rad, 0.0f, 2.1f, -juce::MathConstants<float>::halfPi, true);
            juce::Path head;
            const float tipX = cc.x - rad, tipY = cc.y + s * 0.5f;
            head.startNewSubPath (tipX - s * 0.5f, tipY - s * 0.6f);
            head.lineTo (tipX, tipY);
            head.lineTo (tipX + s * 0.5f, tipY - s * 0.6f);

            if (icon == Icon::Redo)
            {
                const auto mirror = juce::AffineTransform::scale (-1.0f, 1.0f, c.x, c.y);
                p.applyTransform (mirror);
                head.applyTransform (mirror);
            }

            g.strokePath (p, stroke);
            g.strokePath (head, stroke);
            break;
        }

        case Icon::Previous:
        case Icon::Next:
        {
            const float dir = icon == Icon::Next ? 1.0f : -1.0f;
            p.startNewSubPath (c.x - dir * s * 0.45f, c.y - s * 0.9f);
            p.lineTo (c.x + dir * s * 0.45f, c.y);
            p.lineTo (c.x - dir * s * 0.45f, c.y + s * 0.9f);
            g.strokePath (p, stroke);
            break;
        }

        case Icon::Menu:
            for (int i = -1; i <= 1; ++i)
                g.fillEllipse (c.x + (float) i * s * 1.0f - 1.6f, c.y - 1.6f, 3.2f, 3.2f);
            break;
    }
}
} // namespace lindra::ui

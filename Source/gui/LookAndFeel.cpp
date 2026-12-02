#include "LookAndFeel.h"

namespace lindra::ui
{
juce::Font makeFont (float height, bool bold)
{
    return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
}

LindraLookAndFeel::LindraLookAndFeel()
{
    setColour (juce::ResizableWindow::backgroundColourId, Palette::background);
    setColour (juce::PopupMenu::backgroundColourId, Palette::panelRaised);
    setColour (juce::PopupMenu::textColourId, Palette::text);
    setColour (juce::PopupMenu::headerTextColourId, Palette::textDim);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, Palette::teal.withAlpha (0.22f));
    setColour (juce::PopupMenu::highlightedTextColourId, Palette::text);
    setColour (juce::ComboBox::backgroundColourId, Palette::panelRaised);
    setColour (juce::ComboBox::textColourId, Palette::text);
    setColour (juce::ComboBox::outlineColourId, Palette::outline);
    setColour (juce::ComboBox::arrowColourId, Palette::textDim);
    setColour (juce::TextButton::buttonColourId, Palette::panelRaised);
    setColour (juce::TextButton::buttonOnColourId, Palette::teal);
    setColour (juce::TextButton::textColourOffId, Palette::textDim);
    setColour (juce::TextButton::textColourOnId, Palette::text);
    setColour (juce::TextEditor::backgroundColourId, Palette::panelRaised);
    setColour (juce::TextEditor::textColourId, Palette::text);
    setColour (juce::TextEditor::outlineColourId, Palette::outline);
    setColour (juce::TextEditor::focusedOutlineColourId, Palette::teal);
    setColour (juce::TextEditor::highlightColourId, Palette::teal.withAlpha (0.3f));
    setColour (juce::CaretComponent::caretColourId, Palette::teal);
    setColour (juce::TooltipWindow::backgroundColourId, Palette::panelRaised);
    setColour (juce::TooltipWindow::textColourId, Palette::text);
    setColour (juce::TooltipWindow::outlineColourId, Palette::outline);
    setColour (juce::Slider::rotarySliderFillColourId, Palette::coral);
    setColour (juce::Label::textColourId, Palette::text);
}

void LindraLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                                          float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (2.0f);
    const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
    const auto area = bounds.withSizeKeepingCentre (size, size);
    const auto centre = area.getCentre();
    const float radius = size * 0.5f;
    const float track = juce::jmax (2.5f, radius * 0.085f);
    const float arcR = radius - track * 0.5f - 1.0f;
    const float angle = startAngle + pos * (endAngle - startAngle);
    const bool enabled = slider.isEnabled();
    const auto accent = slider.findColour (juce::Slider::rotarySliderFillColourId);
    const bool hover = slider.isMouseOverOrDragging();
    const juce::PathStrokeType stroke (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    juce::Path background;
    background.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
    g.setColour (Palette::outline);
    g.strokePath (background, stroke);

    float a0 = startAngle, a1 = angle;

    if ((bool) slider.getProperties().getWithDefault ("bipolar", false))
    {
        a0 = (startAngle + endAngle) * 0.5f;
        if (a1 < a0) std::swap (a0, a1);
    }

    if (a1 - a0 > 0.001f)
    {
        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, a0, a1, true);
        g.setColour (enabled ? accent.withAlpha (hover ? 1.0f : 0.9f) : Palette::textFaint);
        g.strokePath (value, stroke);
    }

    const float bodyR = arcR - track * 1.7f;
    const auto body = juce::Rectangle<float> (bodyR * 2.0f, bodyR * 2.0f).withCentre (centre);
    g.setGradientFill (juce::ColourGradient (juce::Colour (hover ? 0xff313844 : 0xff2a3039), body.getX(), body.getY(),
                                             juce::Colour (0xff15181d), body.getX(), body.getBottom(), false));
    g.fillEllipse (body);
    g.setColour (juce::Colour (0xff3b434f));
    g.drawEllipse (body.reduced (0.5f), 1.0f);

    juce::Path pointer;
    const float pw = juce::jmax (2.0f, bodyR * 0.1f);
    pointer.addRoundedRectangle (-pw * 0.5f, -bodyR * 0.86f, pw, bodyR * 0.42f, pw * 0.5f);
    g.setColour (enabled ? Palette::text : Palette::textDim);
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
}

void LindraLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                              bool highlighted, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const float corner = juce::jmin (6.0f, r.getHeight() * 0.5f);
    const bool on = b.getToggleState();
    const auto onColour = b.findColour (juce::TextButton::buttonOnColourId);

    auto fill = on ? onColour.withAlpha (0.2f).overlaidWith (Palette::panelRaised.withAlpha (0.4f)) : Palette::panelRaised;
    if (highlighted) fill = fill.brighter (0.08f);
    if (down) fill = fill.brighter (0.15f);

    g.setColour (fill);
    g.fillRoundedRectangle (r, corner);
    g.setColour (on ? onColour.withAlpha (0.85f) : (highlighted ? Palette::outline.brighter (0.3f) : Palette::outline));
    g.drawRoundedRectangle (r, corner, 1.0f);
}

void LindraLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool highlighted, bool)
{
    const bool on = b.getToggleState();
    const auto onColour = b.findColour (juce::TextButton::buttonOnColourId);
    g.setFont (getTextButtonFont (b, b.getHeight()));
    g.setColour (on ? onColour.brighter (0.4f) : (highlighted ? Palette::text : Palette::textDim));

    if (! b.isEnabled())
        g.setColour (Palette::textFaint);

    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (4, 0), juce::Justification::centred, 1, 0.8f);
}

juce::Font LindraLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return makeFont (juce::jlimit (10.0f, 14.0f, (float) buttonHeight * 0.46f), true).withExtraKerningFactor (0.04f);
}

void LindraLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);
    const bool hover = box.isMouseOver (true);
    g.setColour (hover ? Palette::panelRaised.brighter (0.06f) : Palette::panelRaised);
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (hover ? Palette::outline.brighter (0.3f) : Palette::outline);
    g.drawRoundedRectangle (r, 5.0f, 1.0f);

    const float ax = (float) width - 13.0f, ay = (float) height * 0.5f;
    juce::Path arrow;
    arrow.startNewSubPath (ax - 3.5f, ay - 1.75f);
    arrow.lineTo (ax, ay + 1.75f);
    arrow.lineTo (ax + 3.5f, ay - 1.75f);
    g.setColour (Palette::textDim);
    g.strokePath (arrow, juce::PathStrokeType (1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font LindraLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    return makeFont (juce::jlimit (11.0f, 14.0f, (float) box.getHeight() * 0.48f));
}

void LindraLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (6, 1, box.getWidth() - 24, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

juce::Font LindraLookAndFeel::getPopupMenuFont()
{
    return makeFont (14.0f);
}

void LindraLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (Palette::panelRaised);
    g.setColour (Palette::outline);
    g.drawRect (0, 0, width, height, 1);
}

void LindraLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
    g.setColour (Palette::panelRaised.brighter (0.05f));
    g.fillRoundedRectangle (r, 5.0f);
    g.setColour (Palette::outline);
    g.drawRoundedRectangle (r.reduced (0.5f), 5.0f, 1.0f);
    g.setColour (Palette::text);
    g.setFont (makeFont (13.0f));
    g.drawFittedText (text, r.reduced (10.0f, 6.0f).toNearestInt(), juce::Justification::centredLeft, 6, 1.0f);
}

juce::Rectangle<int> LindraLookAndFeel::getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos,
                                                          juce::Rectangle<int> parentArea)
{
    constexpr int maxWidth = 300;
    const auto font = makeFont (13.0f);
    juce::GlyphArrangement ga;
    ga.addFittedText (font, tipText, 0.0f, 0.0f, (float) maxWidth, 400.0f, juce::Justification::topLeft, 6, 1.0f);
    const auto textBounds = ga.getBoundingBox (0, -1, true);
    const int w = juce::jmin (maxWidth, (int) std::ceil (textBounds.getWidth())) + 22;
    const int h = (int) std::ceil (textBounds.getHeight()) + 14;

    return juce::Rectangle<int> (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 24,
                                 screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 6) : screenPos.y + 6,
                                 w, h)
        .constrainedWithin (parentArea);
}
} // namespace lindra::ui

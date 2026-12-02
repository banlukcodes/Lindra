#include "LookAndFeel.h"

#include "CatLogo.h"

#include <iterator>

namespace lindra::ui
{
namespace
{
    /** A smooth closed curve through a polygon (quadratic segments between the midpoints). */
    template <size_t N>
    juce::Path smoothClosed (const float (&pts)[N][2])
    {
        auto pt = [&] (size_t i) { return juce::Point<float> (pts[i % N][0], pts[i % N][1]); };
        auto mid = [&] (size_t i) { return (pt (i) + pt (i + 1)) * 0.5f; };
        juce::Path p;
        p.startNewSubPath (mid (0));

        for (size_t i = 1; i <= N; ++i)
            p.quadraticTo (pt (i), mid (i));

        p.closeSubPath();
        return p;
    }

    const juce::Path& catLogoPath()
    {
        static const juce::Path path = []
        {
            juce::Path p;
            p.addPath (smoothClosed (catlogo::outline));
            p.addPath (smoothClosed (catlogo::leftEye));
            p.addPath (smoothClosed (catlogo::rightEye));
            p.setUsingNonZeroWinding (false);   // the eyes are holes
            return p;
        }();

        return path;
    }
}

float catLogoWidth (float height)
{
    return height * catlogo::aspect;
}

void drawCatLogo (juce::Graphics& g, juce::Rectangle<float> area, juce::Colour colour)
{
    const float h = area.getHeight();
    g.setColour (colour);
    g.fillPath (catLogoPath(), juce::AffineTransform::scale (h).translated (area.getX(), area.getY()));
}
juce::Font makeFont (float height, bool bold)
{
    return makeFont (height, bold ? "Demi Bold" : "Medium");
}

juce::Font makeFont (float height, const char* style)
{
    return juce::Font (juce::FontOptions ("Avenir Next", juce::String (style), height));
}

juce::Font wordmarkFont (float height)
{
    // Mukta is drawn in the spirit of Frutiger, the closest match to the lettering on the lozenge boxes.
    return juce::Font (juce::FontOptions ("Mukta Mahee", "ExtraBold", height));
}

float drawWordmark (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, float inkHeight, juce::Colour colour)
{
    // Drawn as a path so it can be sized by its actual letter height (Mukta has very tall line
    // metrics) and given a touch of extra weight with a thin stroke.
    juce::GlyphArrangement ga;
    ga.addLineOfText (wordmarkFont (100.0f), text, 0.0f, 0.0f);
    juce::Path path;
    ga.createPath (path);
    const auto b = path.getBounds();

    if (b.isEmpty())
        return area.getX();

    const float scale = inkHeight / b.getHeight();
    path.applyTransform (juce::AffineTransform::translation (-b.getX(), -b.getCentreY())
                             .scaled (scale)
                             .translated (area.getX(), area.getCentreY()));
    g.setColour (colour);
    g.fillPath (path);
    g.strokePath (path, juce::PathStrokeType (inkHeight * 0.045f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    return path.getBounds().getRight();
}

juce::ColourGradient candyGradient (juce::Colour c, juce::Rectangle<float> r)
{
    juce::ColourGradient g (c.brighter (0.3f), r.getX(), r.getY(), c.darker (0.1f), r.getX(), r.getBottom(), false);
    g.addColour (0.55, c);
    return g;
}

void drawGloss (juce::Graphics& g, juce::Rectangle<float> r, float corner, float strength)
{
    const auto top = r.withHeight (r.getHeight() * 0.5f).reduced (juce::jmin (r.getWidth(), r.getHeight()) * 0.08f, 1.5f);
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (strength), 0.0f, top.getY(),
                                             juce::Colours::white.withAlpha (0.0f), 0.0f, top.getBottom(), false));
    g.fillRoundedRectangle (top, juce::jmax (0.0f, corner - 2.0f));
}

void drawLozenge (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour c, bool withShadow)
{
    if (withShadow)
    {
        juce::Path p;
        p.addEllipse (r);
        juce::DropShadow (juce::Colours::black.withAlpha (0.2f), juce::roundToInt (r.getWidth() * 0.1f) + 2,
                          { 0, juce::roundToInt (r.getHeight() * 0.05f) + 1 }).drawForPath (g, p);
    }

    const auto centre = r.getCentre();
    juce::ColourGradient body (c.brighter (0.5f), centre.x - r.getWidth() * 0.16f, centre.y - r.getHeight() * 0.24f,
                               c.darker (0.2f), centre.x + r.getWidth() * 0.42f, centre.y + r.getHeight() * 0.56f, true);
    body.addColour (0.5, c);
    g.setGradientFill (body);
    g.fillEllipse (r);

    // The glossy highlight that makes it look like a sweet
    const auto hl = juce::Rectangle<float> (r.getWidth() * 0.64f, r.getHeight() * 0.36f)
                        .withCentre ({ centre.x - r.getWidth() * 0.05f, r.getY() + r.getHeight() * 0.27f });
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.78f), hl.getCentreX(), hl.getY(),
                                             juce::Colours::white.withAlpha (0.0f), hl.getCentreX(), hl.getBottom(), false));
    g.fillEllipse (hl);

    g.setColour (c.darker (0.35f).withAlpha (0.45f));
    g.drawEllipse (r.reduced (0.5f), 1.0f);
}

//==============================================================================
LindraLookAndFeel::LindraLookAndFeel()
{
    setColourScheme (getLightColourScheme());

    setColour (juce::ResizableWindow::backgroundColourId, Palette::background);
    setColour (juce::PopupMenu::backgroundColourId, Palette::panel);
    setColour (juce::PopupMenu::textColourId, Palette::text);
    setColour (juce::PopupMenu::headerTextColourId, Palette::textDim);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, Palette::honey.withAlpha (0.2f));
    setColour (juce::PopupMenu::highlightedTextColourId, Palette::text);
    setColour (juce::ComboBox::backgroundColourId, Palette::panel);
    setColour (juce::ComboBox::textColourId, Palette::text);
    setColour (juce::ComboBox::outlineColourId, Palette::outline);
    setColour (juce::ComboBox::arrowColourId, Palette::textDim);
    setColour (juce::TextButton::buttonColourId, Palette::panel);
    setColour (juce::TextButton::buttonOnColourId, Palette::honey);
    setColour (juce::TextButton::textColourOffId, Palette::textDim);
    setColour (juce::TextButton::textColourOnId, juce::Colours::white);
    setColour (juce::TextEditor::backgroundColourId, Palette::panel);
    setColour (juce::TextEditor::textColourId, Palette::text);
    setColour (juce::TextEditor::outlineColourId, Palette::outline);
    setColour (juce::TextEditor::focusedOutlineColourId, Palette::honey);
    setColour (juce::TextEditor::highlightColourId, Palette::honey.withAlpha (0.3f));
    setColour (juce::CaretComponent::caretColourId, Palette::orange);
    setColour (juce::TooltipWindow::backgroundColourId, Palette::panel);
    setColour (juce::TooltipWindow::textColourId, Palette::text);
    setColour (juce::TooltipWindow::outlineColourId, Palette::outline);
    setColour (juce::Slider::rotarySliderFillColourId, Palette::honey);
    setColour (juce::Label::textColourId, Palette::text);
    setColour (juce::AlertWindow::backgroundColourId, Palette::panel);
    setColour (juce::AlertWindow::textColourId, Palette::text);
    setColour (juce::AlertWindow::outlineColourId, Palette::outline);
}

void LindraLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float pos,
                                          float startAngle, float endAngle, juce::Slider& slider)
{
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (2.0f);
    const float size = juce::jmin (bounds.getWidth(), bounds.getHeight());
    const auto area = bounds.withSizeKeepingCentre (size, size);
    const auto centre = area.getCentre();
    const float radius = size * 0.5f;
    const float track = juce::jmax (3.0f, radius * 0.095f);
    const float arcR = radius - track * 0.5f - 1.0f;
    const float angle = startAngle + pos * (endAngle - startAngle);
    const bool enabled = slider.isEnabled();
    const auto accent = enabled ? slider.findColour (juce::Slider::rotarySliderFillColourId) : Palette::textFaint;
    const bool hover = slider.isMouseOverOrDragging();
    const juce::PathStrokeType stroke (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);

    juce::Path trackPath;
    trackPath.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f, startAngle, endAngle, true);
    g.setColour (juce::Colour (0xffe8ebef));
    g.strokePath (trackPath, stroke);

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
        g.setColour (accent.withMultipliedBrightness (hover ? 1.05f : 1.0f));
        g.strokePath (value, stroke);
    }

    // The knob itself: a glossy lozenge
    const float bodyR = arcR - track * 1.6f;
    const auto body = juce::Rectangle<float> (bodyR * 2.0f, bodyR * 2.0f).withCentre (centre);
    drawLozenge (g, body, hover ? accent.brighter (0.06f) : accent, true);

    juce::Path pointer;
    const float pw = juce::jmax (2.5f, bodyR * 0.11f);
    pointer.addRoundedRectangle (-pw * 0.5f, -bodyR * 0.84f, pw, bodyR * 0.4f, pw * 0.5f);
    g.setColour (juce::Colours::white.withAlpha (0.95f));
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre.x, centre.y));
}

void LindraLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                              bool highlighted, bool down)
{
    const auto r = b.getLocalBounds().toFloat().reduced (1.0f);
    const float corner = r.getHeight() * 0.5f;
    const auto flavour = b.findColour (juce::TextButton::buttonOnColourId);

    if (b.getToggleState())
    {
        g.setGradientFill (candyGradient (down ? flavour.darker (0.1f) : flavour, r));
        g.fillRoundedRectangle (r, corner);
        drawGloss (g, r, corner, 0.35f);
        g.setColour (flavour.darker (0.3f).withAlpha (0.55f));
        g.drawRoundedRectangle (r, corner, 1.0f);
        return;
    }

    g.setColour (down ? juce::Colour (0xffeceef2) : (highlighted ? juce::Colour (0xfff7f8fa) : Palette::panel));
    g.fillRoundedRectangle (r, corner);
    g.setColour (highlighted ? Palette::outline.darker (0.1f) : Palette::outline);
    g.drawRoundedRectangle (r, corner, 1.0f);
}

void LindraLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool highlighted, bool)
{
    g.setFont (getTextButtonFont (b, b.getHeight()));

    if (! b.isEnabled())
        g.setColour (Palette::textFaint);
    else if (b.getToggleState())
        g.setColour (juce::Colours::white);
    else
        g.setColour (highlighted ? Palette::text : b.findColour (juce::TextButton::textColourOffId));

    g.drawFittedText (b.getButtonText(), b.getLocalBounds().reduced (6, 0), juce::Justification::centred, 1, 0.8f);
}

juce::Font LindraLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return makeFont (juce::jlimit (11.0f, 15.0f, (float) buttonHeight * 0.5f), true).withExtraKerningFactor (0.04f);
}

void LindraLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool, int, int, int, int, juce::ComboBox& box)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (1.0f);
    const float corner = r.getHeight() * 0.5f;
    const bool hover = box.isMouseOver (true);
    g.setColour (hover ? juce::Colour (0xfff7f8fa) : Palette::panel);
    g.fillRoundedRectangle (r, corner);
    g.setColour (hover ? Palette::outline.darker (0.1f) : Palette::outline);
    g.drawRoundedRectangle (r, corner, 1.0f);

    const float ax = (float) width - 18.0f, ay = (float) height * 0.5f;
    juce::Path arrow;
    arrow.startNewSubPath (ax - 4.0f, ay - 2.0f);
    arrow.lineTo (ax, ay + 2.0f);
    arrow.lineTo (ax + 4.0f, ay - 2.0f);
    g.setColour (Palette::textDim);
    g.strokePath (arrow, juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::Font LindraLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    return makeFont (juce::jlimit (12.0f, 15.0f, (float) box.getHeight() * 0.52f), true);
}

void LindraLookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (12, 1, box.getWidth() - 34, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
}

juce::Font LindraLookAndFeel::getPopupMenuFont()
{
    return makeFont (15.0f);
}

void LindraLookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    g.fillAll (Palette::panel);
    g.setColour (Palette::outline);
    g.drawRect (0, 0, width, height, 1);
}

void LindraLookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    const auto r = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height);
    g.setColour (Palette::panel);
    g.fillRoundedRectangle (r, 8.0f);
    g.setColour (Palette::outline);
    g.drawRoundedRectangle (r.reduced (0.5f), 8.0f, 1.0f);
    g.setColour (Palette::text);
    g.setFont (makeFont (13.5f));
    g.drawFittedText (text, r.reduced (12.0f, 7.0f).toNearestInt(), juce::Justification::centredLeft, 6, 1.0f);
}

juce::Rectangle<int> LindraLookAndFeel::getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos,
                                                          juce::Rectangle<int> parentArea)
{
    constexpr int maxWidth = 300;
    const auto font = makeFont (13.5f);
    juce::GlyphArrangement ga;
    ga.addFittedText (font, tipText, 0.0f, 0.0f, (float) maxWidth, 400.0f, juce::Justification::topLeft, 6, 1.0f);
    const auto textBounds = ga.getBoundingBox (0, -1, true);
    const int w = juce::jmin (maxWidth, (int) std::ceil (textBounds.getWidth())) + 26;
    const int h = (int) std::ceil (textBounds.getHeight()) + 16;

    return juce::Rectangle<int> (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 24,
                                 screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 6) : screenPos.y + 6,
                                 w, h)
        .constrainedWithin (parentArea);
}
} // namespace lindra::ui

#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace lindra::ui
{
/** Bright "lozenge" theme: clean white surfaces, glossy candy-coloured controls. */
namespace Palette
{
    // Surfaces
    inline const juce::Colour background  { 0xfff2f3f6 };
    inline const juce::Colour panel       { 0xffffffff };
    inline const juce::Colour panelRaised { 0xfff7f8fa };
    inline const juce::Colour outline     { 0xffdde1e7 };
    inline const juce::Colour text        { 0xff1e2228 };
    inline const juce::Colour textDim     { 0xff6b7380 };
    inline const juce::Colour textFaint   { 0xffa6adb8 };

    // Flavours
    inline const juce::Colour honey       { 0xffff9a14 };   // honey & lemon: resonance, reduction
    inline const juce::Colour orange      { 0xffff6f12 };
    inline const juce::Colour strawberry  { 0xffef3d7a };   // output
    inline const juce::Colour mint        { 0xff12a7e2 };   // dynamics
    inline const juce::Colour citrus      { 0xff74bf31 };   // setup
    inline const juce::Colour ginger      { 0xffe23c2c };   // bypass, warnings
    inline const juce::Colour grape       { 0xff8b5cf0 };   // extra band flavours
    inline const juce::Colour lemon       { 0xfff2bd0e };

    // Display roles
    inline const juce::Colour curve       { 0xff2e333b };   // sensitivity curve
    inline const juce::Colour spectrumIn  { 0xffc6cfdb };
    inline const juce::Colour spectrumOut { 0xff7b8594 };
}

juce::Font makeFont (float height, bool bold = false);
juce::Font makeFont (float height, const char* style);   // "Medium", "Demi Bold", "Bold", "Heavy"

/** The "Lindra" wordmark in the header. */
juce::Font wordmarkFont (float height);

/** The cat silhouette logo (eyes cut out), drawn with its top-left corner at area's origin and
    scaled to area's height. catLogoWidth() gives the width that goes with a height. */
void drawCatLogo (juce::Graphics&, juce::Rectangle<float> area, juce::Colour colour);
float catLogoWidth (float height);

/** Draws the wordmark left-aligned and vertically centred in area, scaled to the given letter height. */
float drawWordmark (juce::Graphics&, const juce::String& text, juce::Rectangle<float> area, float inkHeight, juce::Colour colour);

/** Glossy candy fill: lighter at the top, deeper at the bottom. */
juce::ColourGradient candyGradient (juce::Colour flavour, juce::Rectangle<float> area);

/** Soft white highlight across the upper part of a (rounded) shape. */
void drawGloss (juce::Graphics&, juce::Rectangle<float> area, float cornerSize, float strength = 0.4f);

/** A glossy round lozenge, used for knobs, nodes and the logo mark. */
void drawLozenge (juce::Graphics&, juce::Rectangle<float> area, juce::Colour flavour, bool withShadow);

class LindraLookAndFeel : public juce::LookAndFeel_V4
{
public:
    LindraLookAndFeel();

    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float sliderPos,
                           float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;

    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) override;
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;

    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;

    juce::Font getPopupMenuFont() override;
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;

    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;
    juce::Rectangle<int> getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos,
                                           juce::Rectangle<int> parentArea) override;
};
} // namespace lindra::ui

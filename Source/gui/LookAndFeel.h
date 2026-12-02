#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace lindra::ui
{
namespace Palette
{
    inline const juce::Colour background  { 0xff0d0f12 };
    inline const juce::Colour panel       { 0xff14171c };
    inline const juce::Colour panelRaised { 0xff1b1f25 };
    inline const juce::Colour outline     { 0xff2a3039 };
    inline const juce::Colour text        { 0xffe7e9ec };
    inline const juce::Colour textDim     { 0xff8f97a4 };
    inline const juce::Colour textFaint   { 0xff5a626f };
    inline const juce::Colour coral       { 0xffff8a5b };   // reduction
    inline const juce::Colour amber       { 0xffffc46c };
    inline const juce::Colour teal        { 0xff5fd3c4 };   // sensitivity / bands
    inline const juce::Colour blue        { 0xff82a9ff };   // time controls
    inline const juce::Colour spectrumIn  { 0xff566275 };
    inline const juce::Colour spectrumOut { 0xffc3ccd8 };
}

juce::Font makeFont (float height, bool bold = false);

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

#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace lindra::ui
{
/** Rotary knob with a caption above and the current value below. */
class Knob : public juce::Component
{
public:
    Knob (juce::AudioProcessorValueTreeState& state, const juce::String& paramID, const juce::String& caption,
          juce::Colour accent, bool bipolar = false);

    void paint (juce::Graphics&) override;
    void resized() override;

    juce::Slider slider;

private:
    juce::String caption;
    juce::RangedAudioParameter& param;
    std::unique_ptr<juce::AudioProcessorValueTreeState::SliderAttachment> attachment;
};

/** Segmented switch for a choice parameter (e.g. SOFT | HARD). */
class SegmentedChoice : public juce::Component,
                        public juce::SettableTooltipClient
{
public:
    SegmentedChoice (juce::RangedAudioParameter& param, juce::StringArray labels, juce::Colour accent);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::StringArray labels;
    juce::Colour accent;
    int selected = 0;
    juce::ParameterAttachment attachment;
};

/** Small button that draws a vector icon. */
class IconButton : public juce::Button
{
public:
    enum class Icon { Undo, Redo, Previous, Next, Menu };

    IconButton (const juce::String& name, Icon icon);
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    Icon icon;
};
} // namespace lindra::ui

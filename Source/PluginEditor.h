#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include "PluginProcessor.h"
#include "gui/Controls.h"
#include "gui/LookAndFeel.h"
#include "gui/SpectrumView.h"

class LindraAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   private juce::Timer
{
public:
    explicit LindraAudioProcessorEditor (LindraAudioProcessor&);
    ~LindraAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    void mouseDown (const juce::MouseEvent&) override;

    /** Pulls analyser data and settles the display immediately (used for screenshots in tests). */
    void settleForSnapshot (int frames = 90);

    /** Shows the band ghost at a relative position in the display (screenshots in tests). */
    void previewGhostForSnapshot (juce::Point<float> relative)   { spectrum.previewGhostAt (relative); }

private:
    void timerCallback() override;
    void tick (float dtSeconds);
    void showPresetMenu();
    void showMainMenu();
    void beginSavePreset();
    void finishSavePreset (bool save);
    void openManual();
    void updateHeader();

    LindraAudioProcessor& proc;
    lindra::ui::LindraLookAndFeel lnf;
    juce::TooltipWindow tooltips { this, 650 };

    lindra::ui::SpectrumView spectrum;
    lindra::ui::Knob depth, sharpness, selectivity, attack, release, mix, trim;
    lindra::ui::SegmentedChoice mode, phaseSwitch;
    juce::ComboBox stereoBox, resolutionBox;
    juce::TextButton sidechainButton { "EXTERNAL KEY" }, deltaButton { "DELTA" }, bypassButton { "BYPASS" };
    juce::TextButton presetButton, saveButton { "SAVE" }, abA { "A" }, abB { "B" }, abCopy { "COPY" };
    lindra::ui::IconButton prevPreset { "Previous preset", lindra::ui::IconButton::Icon::Previous },
                           nextPreset { "Next preset", lindra::ui::IconButton::Icon::Next },
                           undoButton { "Undo", lindra::ui::IconButton::Icon::Undo },
                           redoButton { "Redo", lindra::ui::IconButton::Icon::Redo },
                           menuButton { "Menu", lindra::ui::IconButton::Icon::Menu };
    juce::TextEditor presetNameEditor;

    std::unique_ptr<juce::AudioProcessorValueTreeState::ComboBoxAttachment> stereoAttachment, resolutionAttachment;
    std::unique_ptr<juce::AudioProcessorValueTreeState::ButtonAttachment> sidechainAttachment, deltaAttachment, bypassAttachment;

    static constexpr int sectionBandHeight = 24;
    juce::Rectangle<int> headerArea, panelArea;
    std::array<juce::Rectangle<int>, 4> sections;
    std::array<juce::Rectangle<int>, 5> setupLabels;
    double lastTickTime = 0.0;
    juce::String shownPresetText, shownLatency;
    bool shownSidechainWarning = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LindraAudioProcessorEditor)
};

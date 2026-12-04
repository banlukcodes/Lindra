#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "Parameters.h"
#include "Presets.h"
#include "UndoHistory.h"
#include "dsp/SensitivityCurve.h"
#include "dsp/MultiResolutionEngine.h"
#include "update/UpdateService.h"

class LindraAudioProcessor : public juce::AudioProcessor,
                             private juce::Timer
{
public:
    LindraAudioProcessor();
    ~LindraAudioProcessor() override;

    //==============================================================================
    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override;
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    void processBlockBypassed (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;
    using AudioProcessor::processBlockBypassed;

    //==============================================================================
    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override                         { return true; }

    const juce::String getName() const override             { return "Lindra"; }
    bool acceptsMidi() const override                       { return false; }
    bool producesMidi() const override                      { return false; }
    bool isMidiEffect() const override                      { return false; }
    double getTailLengthSeconds() const override            { return 0.0; }

    int getNumPrograms() override                           { return 1; }
    int getCurrentProgram() override                        { return 0; }
    void setCurrentProgram (int) override                   {}
    const juce::String getProgramName (int) override        { return "Default"; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorParameter* getBypassParameter() const override;

    //==============================================================================
    lindra::MultiResolutionEngine& getEngine() noexcept     { return engine; }
    bool isSidechainConnected() const noexcept              { return sidechainActive.load(); }
    double getCurrentLatencyMs() const noexcept;

    juce::AudioProcessorValueTreeState apvts;
    lindra::PresetManager presets { apvts };
    lindra::UndoHistory undoHistory { *this };
    juce::SharedResourcePointer<lindra::update::Service> updates;   // shared by every Lindra in the host

    // GUI settings stored with the session
    int editorWidth = 1080, editorHeight = 680;
    std::atomic<bool> analyzerEnabled { true };

private:
    void timerCallback() override;
    void process (juce::AudioBuffer<float>&, bool forceBypass);
    void updateEngineParameters() noexcept;
    lindra::Resolution requestedResolution() const noexcept;

    lindra::MultiResolutionEngine engine;
    lindra::params::Pointers p;
    juce::AudioParameterBool* bypassParam = nullptr;

    juce::AudioBuffer<float> dryBuffer;
    juce::SmoothedValue<float> mixSmoothed, trimSmoothed, deltaSmoothed, bypassSmoothed;

    lindra::CurveSettings lastCurve;
    std::atomic<bool> curveDirty { true };
    std::vector<float> curveOffset, curveWeight;

    double preparedSampleRate = 0.0;
    int preparedChannels = 2;
    std::atomic<bool> sidechainActive { false };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LindraAudioProcessor)
};

#include "PluginProcessor.h"

#include "PluginEditor.h"

namespace
{
    const juce::Identifier extraTag ("LINDRA_EXTRA");
}

LindraAudioProcessor::LindraAudioProcessor()
    : AudioProcessor (BusesProperties()
                          .withInput ("Input", juce::AudioChannelSet::stereo(), true)
                          .withOutput ("Output", juce::AudioChannelSet::stereo(), true)
                          .withInput ("Sidechain", juce::AudioChannelSet::stereo(), false)),
      apvts (*this, nullptr, "LINDRA", lindra::params::createLayout())
{
    p.init (apvts);
    bypassParam = dynamic_cast<juce::AudioParameterBool*> (apvts.getParameter (lindra::params::bypass));
    curveOffset.assign ((size_t) lindra::LogGrid::maxSize, 0.0f);
    curveWeight.assign ((size_t) lindra::LogGrid::maxSize, 1.0f);
    startTimerHz (10);

    // Cheap when there is nothing to move: it only looks for the old folder.
    moveHostPresetsToNewMakerName (juce::File::getSpecialLocation (juce::File::userHomeDirectory).getChildFile ("Library/Audio/Presets"));
}

LindraAudioProcessor::~LindraAudioProcessor()
{
    stopTimer();
}

void LindraAudioProcessor::moveHostPresetsToNewMakerName (const juce::File& presetsFolder)
{
    const auto oldMaker = presetsFolder.getChildFile ("Lindra Audio");
    const auto oldFolder = oldMaker.getChildFile ("Lindra");

    if (! oldFolder.isDirectory())
        return;

    const auto newFolder = presetsFolder.getChildFile ("Kompass").getChildFile ("Lindra");

    if (! newFolder.createDirectory())
        return;

    for (const auto& item : oldFolder.findChildFiles (juce::File::findFilesAndDirectories, false))
        if (const auto target = newFolder.getChildFile (item.getFileName()); ! target.exists())
            item.moveFileTo (target);

    // A folder only goes if it is empty now, so a taken name or another plug-in's presets keep theirs.
    oldFolder.deleteFile();
    oldMaker.deleteFile();
}

//==============================================================================
bool LindraAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto in = layouts.getMainInputChannelSet();
    const auto out = layouts.getMainOutputChannelSet();

    if (in != out)
        return false;

    if (in != juce::AudioChannelSet::mono() && in != juce::AudioChannelSet::stereo())
        return false;

    if (layouts.inputBuses.size() > 1)
    {
        const auto sc = layouts.getChannelSet (true, 1);

        if (! sc.isDisabled() && sc != juce::AudioChannelSet::mono() && sc != juce::AudioChannelSet::stereo())
            return false;
    }

    return true;
}

lindra::Resolution LindraAudioProcessor::requestedResolution() const noexcept
{
    return (lindra::Resolution) juce::jlimit (0, 3, juce::roundToInt (p.resolution->load()));
}

void LindraAudioProcessor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    preparedSampleRate = sampleRate;
    preparedChannels = juce::jlimit (1, 2, getMainBusNumInputChannels());

    engine.prepare (sampleRate, requestedResolution(), preparedChannels);
    setLatencySamples (engine.getLatencySamples());

    dryBuffer.setSize (2, juce::jmax (samplesPerBlock, 512), false, true, false);

    for (auto* s : { &mixSmoothed, &trimSmoothed, &deltaSmoothed, &bypassSmoothed })
        s->reset (sampleRate, 0.03);

    mixSmoothed.setCurrentAndTargetValue (p.mix->load() * 0.01f);
    trimSmoothed.setCurrentAndTargetValue (juce::Decibels::decibelsToGain (p.trim->load()));
    deltaSmoothed.setCurrentAndTargetValue (p.delta->load() > 0.5f ? 1.0f : 0.0f);
    bypassSmoothed.setCurrentAndTargetValue (p.bypass->load() > 0.5f ? 1.0f : 0.0f);
    curveDirty = true;
}

void LindraAudioProcessor::releaseResources()
{
    engine.reset();
}

double LindraAudioProcessor::getCurrentLatencyMs() const noexcept
{
    const double sr = engine.getSampleRate();
    return sr > 0.0 ? 1000.0 * engine.getLatencySamples() / sr : 0.0;
}

void LindraAudioProcessor::timerCallback()
{
    // Changing the resolution changes the FFT size and the latency. That needs memory
    // allocation, so it happens here on the message thread while processing is suspended.
    if (preparedSampleRate > 0.0 && engine.isPrepared() && requestedResolution() != engine.getResolution())
    {
        suspendProcessing (true);
        engine.prepare (preparedSampleRate, requestedResolution(), preparedChannels);
        curveDirty = true;
        suspendProcessing (false);
        setLatencySamples (engine.getLatencySamples());
    }
}

//==============================================================================
void LindraAudioProcessor::updateEngineParameters() noexcept
{
    lindra::EngineParams e;
    e.depthDb = p.depth->load();
    e.sharpness = p.sharpness->load() * 0.01f;
    e.selectivity = p.selectivity->load() * 0.01f;
    e.attackMs = p.attack->load();
    e.releaseMs = p.release->load();
    e.hardMode = p.mode->load() > 0.5f;
    e.stereoMode = (lindra::StereoMode) juce::jlimit (0, 4, juce::roundToInt (p.stereo->load()));
    e.useSidechain = p.sidechain->load() > 0.5f;
    e.minimumPhase = p.phase->load() < 0.5f;
    engine.setParams (e);

    const auto curve = p.readCurve();

    if (curveDirty.exchange (false) || ! (curve == lastCurve))
    {
        const auto& grid = engine.getGrid();
        const int n = juce::jmin (grid.size, (int) curveOffset.size());
        lindra::computeCurve (curve, grid.freq.data(), n, curveOffset.data(), curveWeight.data());
        engine.setSensitivity (curveOffset.data(), curveWeight.data(), n);
        lastCurve = curve;
    }
}

void LindraAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    process (buffer, false);
}

void LindraAudioProcessor::processBlockBypassed (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&)
{
    // Keep the latency constant while the host bypasses us, so nothing jumps in time.
    process (buffer, true);
}

void LindraAudioProcessor::process (juce::AudioBuffer<float>& buffer, bool forceBypass)
{
    juce::ScopedNoDenormals noDenormals;
    const int numSamples = buffer.getNumSamples();

    for (int ch = getTotalNumInputChannels(); ch < getTotalNumOutputChannels(); ++ch)
        buffer.clear (ch, 0, numSamples);

    auto mainBus = getBusBuffer (buffer, true, 0);
    const int numMain = juce::jmin (mainBus.getNumChannels(), 2);

    if (numMain == 0 || numSamples == 0)
        return;

    const float* keyPtr[2] = { nullptr, nullptr };
    int numKey = 0;

    if (getBusCount (true) > 1)
    {
        if (auto* bus = getBus (true, 1); bus != nullptr && bus->isEnabled())
        {
            auto sc = getBusBuffer (buffer, true, 1);
            numKey = juce::jmin (sc.getNumChannels(), 2);

            for (int c = 0; c < numKey; ++c)
                keyPtr[c] = sc.getReadPointer (c);
        }
    }

    sidechainActive = numKey > 0;

    if (! engine.isPrepared() || numMain > engine.getNumChannels())
        return;   // layout changed without prepareToPlay: pass the audio through untouched

    updateEngineParameters();

    mixSmoothed.setTargetValue (p.mix->load() * 0.01f);
    trimSmoothed.setTargetValue (juce::Decibels::decibelsToGain (p.trim->load()));
    deltaSmoothed.setTargetValue (p.delta->load() > 0.5f ? 1.0f : 0.0f);
    bypassSmoothed.setTargetValue ((forceBypass || p.bypass->load() > 0.5f) ? 1.0f : 0.0f);

    const int chunkSize = dryBuffer.getNumSamples();
    bool sawNonFinite = false;

    for (int pos = 0; pos < numSamples; pos += chunkSize)
    {
        const int n = juce::jmin (chunkSize, numSamples - pos);
        float* io[2] = { mainBus.getWritePointer (0, pos), numMain > 1 ? mainBus.getWritePointer (1, pos) : nullptr };
        const float* key[2] = { keyPtr[0] != nullptr ? keyPtr[0] + pos : nullptr,
                                keyPtr[1] != nullptr ? keyPtr[1] + pos : nullptr };
        float* dry[2] = { dryBuffer.getWritePointer (0), dryBuffer.getWritePointer (1) };

        engine.process (io, numMain, numKey > 0 ? key : nullptr, numKey, dry, n);

        for (int i = 0; i < n; ++i)
        {
            const float mix = mixSmoothed.getNextValue();
            const float trim = trimSmoothed.getNextValue();
            const float delta = deltaSmoothed.getNextValue();
            const float byp = bypassSmoothed.getNextValue();

            for (int c = 0; c < numMain; ++c)
            {
                const float wet = io[c][i], d = dry[c][i];
                const float normal = d + mix * (wet - d);
                const float removed = d - normal;
                float out = (normal + delta * (removed - normal)) * trim;
                out += byp * (d - out);

                if (! std::isfinite (out))
                {
                    out = 0.0f;
                    sawNonFinite = true;
                }

                io[c][i] = out;
            }
        }
    }

    if (sawNonFinite)
        engine.reset();
}

//==============================================================================
juce::AudioProcessorParameter* LindraAudioProcessor::getBypassParameter() const
{
    return bypassParam;
}

juce::AudioProcessorEditor* LindraAudioProcessor::createEditor()
{
    return new LindraAudioProcessorEditor (*this);
}

void LindraAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = apvts.copyState();
    state.removeChild (state.getChildWithName (extraTag), nullptr);

    juce::ValueTree extra (extraTag);
    extra.setProperty ("version", lindra::params::versionString, nullptr);
    extra.setProperty ("editorWidth", editorWidth, nullptr);
    extra.setProperty ("editorHeight", editorHeight, nullptr);
    extra.setProperty ("analyzer", analyzerEnabled.load(), nullptr);
    presets.writeState (extra);
    state.appendChild (extra, nullptr);

    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void LindraAudioProcessor::setStateInformation (const void* data, int sizeInBytes)
{
    auto xml = getXmlFromBinary (data, sizeInBytes);

    if (xml == nullptr || ! xml->hasTagName (apvts.state.getType()))
        return;

    auto tree = juce::ValueTree::fromXml (*xml);
    const auto extra = tree.getChildWithName (extraTag);

    if (extra.isValid())
    {
        editorWidth = juce::jlimit (820, 2400, (int) extra.getProperty ("editorWidth", editorWidth));
        editorHeight = juce::jlimit (540, 1500, (int) extra.getProperty ("editorHeight", editorHeight));
        analyzerEnabled = (bool) extra.getProperty ("analyzer", true);
        tree.removeChild (extra, nullptr);
    }

    apvts.replaceState (tree);

    if (extra.isValid())
        presets.readState (extra);

    curveDirty = true;
}

//==============================================================================
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new LindraAudioProcessor();
}

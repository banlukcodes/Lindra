#include "Presets.h"

#include "Parameters.h"

namespace lindra
{
namespace
{
    const juce::Identifier presetTag ("LindraPreset");
    const juce::Identifier paramTag ("PARAM");
    const juce::Identifier idAttr ("id");
    const juce::Identifier valueAttr ("value");
    const juce::Identifier nameAttr ("name");
    constexpr const char* presetExtension = ".lindrapreset";

    // Short helpers for the factory list
    using V = std::vector<std::pair<juce::String, float>>;
    juce::String b (int band, const char* suffix) { return params::bandId (band - 1, suffix); }

    // Choice indices
    constexpr float soft = 0, hard = 1;
    constexpr float normal = 1, high = 2, maxRes = 3;
    constexpr float sideOnly = 4;
    constexpr float bell = 0, highShelf = 2;
    constexpr float s12 = 1, s24 = 2;
}

const std::vector<PresetManager::Factory>& PresetManager::factoryPresets()
{
    using namespace params;
    static const std::vector<Factory> list
    {
        { "Default", "Basics", {} },
        { "Gentle Polish", "Basics", V { { depth, 3.5f }, { sharpness, 40 }, { selectivity, 30 }, { attack, 8 }, { release, 120 } } },
        { "Surgical", "Basics", V { { depth, 8 }, { sharpness, 85 }, { selectivity, 60 }, { mode, hard }, { attack, 3 }, { release, 60 } } },
        { "Broad Smoothing", "Basics", V { { depth, 4 }, { sharpness, 20 }, { selectivity, 20 }, { attack, 10 }, { release, 150 } } },

        { "Vocal - Smooth Harshness", "Vocals", V { { depth, 7 }, { sharpness, 55 }, { selectivity, 40 }, { attack, 3 }, { release, 70 },
                                                    { lowCutFreq, 180 }, { b (3, "freq"), 3000 }, { b (3, "gain"), 4 }, { b (3, "q"), 0.9f } } },
        { "Vocal - De-Ess", "Vocals", V { { depth, 9 }, { sharpness, 45 }, { selectivity, 35 }, { mode, hard }, { attack, 1 }, { release, 45 },
                                          { lowCutFreq, 3500 }, { lowCutSlope, s24 }, { b (4, "type"), highShelf }, { b (4, "freq"), 6000 }, { b (4, "gain"), 3 } } },
        { "Vocal - Boxy Room", "Vocals", V { { depth, 6 }, { sharpness, 60 }, { selectivity, 45 }, { attack, 10 }, { release, 150 },
                                             { lowCutFreq, 150 }, { highCutOn, 1 }, { highCutFreq, 1500 }, { resolution, high } } },
        { "Spoken Word - Clarity", "Vocals", V { { depth, 5 }, { sharpness, 50 }, { selectivity, 40 }, { lowCutFreq, 120 },
                                                 { b (3, "freq"), 2500 }, { b (3, "gain"), 2 } } },

        { "Acoustic Guitar - Body", "Instruments", V { { depth, 6 }, { sharpness, 65 }, { selectivity, 45 }, { lowCutFreq, 80 },
                                                       { highCutOn, 1 }, { highCutFreq, 3000 }, { b (2, "freq"), 250 }, { b (2, "gain"), 3 }, { resolution, high } } },
        { "Acoustic Guitar - String Zing", "Instruments", V { { depth, 5 }, { sharpness, 55 }, { selectivity, 40 }, { lowCutFreq, 2000 },
                                                              { attack, 2 }, { release, 60 } } },
        { "Piano - Ringing Notes", "Instruments", V { { depth, 5 }, { sharpness, 75 }, { selectivity, 50 }, { attack, 8 }, { release, 200 },
                                                      { lowCutFreq, 100 }, { resolution, high } } },
        { "Electric Guitar - Fizz", "Instruments", V { { depth, 7 }, { sharpness, 60 }, { selectivity, 40 }, { lowCutFreq, 1500 },
                                                       { b (4, "freq"), 5000 }, { b (4, "gain"), 3 }, { attack, 2 }, { release, 60 } } },
        { "Bass - Even Notes", "Instruments", V { { depth, 5 }, { sharpness, 70 }, { selectivity, 50 }, { lowCutFreq, 30 }, { highCutOn, 1 },
                                                  { highCutFreq, 600 }, { attack, 15 }, { release, 200 }, { resolution, maxRes } } },

        { "Strings - Bow Harshness", "Orchestral", V { { depth, 5 }, { sharpness, 50 }, { selectivity, 40 }, { lowCutFreq, 1200 },
                                                       { b (3, "freq"), 3500 }, { b (3, "gain"), 3 }, { attack, 6 }, { release, 120 } } },
        { "Brass - Edge Control", "Orchestral", V { { depth, 6 }, { sharpness, 55 }, { selectivity, 40 }, { lowCutFreq, 800 },
                                                    { b (3, "freq"), 2000 }, { b (3, "gain"), 2 }, { mode, hard }, { attack, 3 }, { release, 80 } } },
        { "Woodwinds - Breath & Reed", "Orchestral", V { { depth, 4.5f }, { sharpness, 50 }, { selectivity, 40 }, { lowCutFreq, 1500 },
                                                         { attack, 4 }, { release, 90 } } },
        { "Choir - Ensemble Smooth", "Orchestral", V { { depth, 4 }, { sharpness, 45 }, { selectivity, 35 }, { lowCutFreq, 200 },
                                                       { attack, 8 }, { release, 150 } } },

        { "Drums - Cymbal Tamer", "Drums", V { { depth, 6 }, { sharpness, 45 }, { selectivity, 35 }, { lowCutFreq, 3000 },
                                               { attack, 1.5f }, { release, 50 } } },
        { "Drums - Snare Ring", "Drums", V { { depth, 8 }, { sharpness, 85 }, { selectivity, 55 }, { lowCutFreq, 150 }, { highCutOn, 1 },
                                             { highCutFreq, 2000 }, { attack, 5 }, { release, 120 }, { resolution, high } } },
        { "Drums - Room Mics", "Drums", V { { depth, 5 }, { sharpness, 55 }, { selectivity, 40 }, { lowCutFreq, 150 }, { attack, 5 }, { release, 100 } } },

        { "Mix Bus - Subtle Glue", "Mix & Master", V { { depth, 2.5f }, { sharpness, 35 }, { selectivity, 35 }, { attack, 10 }, { release, 150 },
                                                       { lowCutFreq, 40 } } },
        { "Mastering - Transparent", "Mix & Master", V { { depth, 2 }, { sharpness, 45 }, { selectivity, 50 }, { attack, 10 }, { release, 200 },
                                                         { lowCutFreq, 30 }, { resolution, high } } },
        { "Mastering - Side Harshness", "Mix & Master", V { { stereo, sideOnly }, { depth, 4 }, { sharpness, 50 }, { selectivity, 40 },
                                                            { lowCutFreq, 2000 } } },
        { "Room Modes - Low End", "Mix & Master", V { { depth, 6 }, { sharpness, 80 }, { selectivity, 50 }, { lowCutFreq, 25 }, { highCutOn, 1 },
                                                      { highCutFreq, 400 }, { attack, 20 }, { release, 300 }, { resolution, maxRes } } },
    };

    juce::ignoreUnused (soft, normal, bell, s12);
    return list;
}

//==============================================================================
PresetManager::PresetManager (juce::AudioProcessorValueTreeState& s) : state (s)
{
    for (auto* p : state.processor.getParameters())
        p->addListener (this);

    slots[0] = capture();
    slots[1] = capture();
    slotNames[0] = slotNames[1] = currentName;
}

PresetManager::~PresetManager()
{
    for (auto* p : state.processor.getParameters())
        p->removeListener (this);
}

bool PresetManager::isPresetParameter (const juce::String& paramID)
{
    return paramID != params::bypass && paramID != params::delta;
}

void PresetManager::parameterValueChanged (int, float)
{
    if (applying.load() == 0)
        modified = true;
}

juce::ValueTree PresetManager::capture() const
{
    juce::ValueTree t (presetTag);

    for (auto* p : state.processor.getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (isPresetParameter (rp->getParameterID()))
                t.appendChild (juce::ValueTree (paramTag, { { idAttr, rp->getParameterID() },
                                                            { valueAttr, rp->convertFrom0to1 (rp->getValue()) } }), nullptr);

    return t;
}

void PresetManager::apply (const juce::ValueTree& values)
{
    ++applying;

    for (auto* p : state.processor.getParameters())
    {
        auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p);

        if (rp == nullptr || ! isPresetParameter (rp->getParameterID()))
            continue;

        const auto child = values.getChildWithProperty (idAttr, rp->getParameterID());
        const float normalised = child.isValid() ? rp->convertTo0to1 ((float) child.getProperty (valueAttr))
                                                 : rp->getDefaultValue();

        if (std::abs (normalised - rp->getValue()) > 1.0e-6f)
        {
            rp->beginChangeGesture();
            rp->setValueNotifyingHost (normalised);
            rp->endChangeGesture();
        }
    }

    --applying;
    modified = false;
}

void PresetManager::applyFactoryValues (const Factory& preset)
{
    // Bands and cuts are off until created, so a preset that sets one also switches it on.
    auto values = preset.values;
    auto has = [&values] (const juce::String& id)
    {
        return std::any_of (values.begin(), values.end(), [&id] (const auto& v) { return v.first == id; });
    };

    if ((has (params::lowCutFreq) || has (params::lowCutSlope)) && ! has (params::lowCutOn))
        values.push_back ({ params::lowCutOn, 1.0f });

    if ((has (params::highCutFreq) || has (params::highCutSlope)) && ! has (params::highCutOn))
        values.push_back ({ params::highCutOn, 1.0f });

    for (int band = 0; band < CurveSettings::numBands; ++band)
        for (const char* suffix : { "freq", "gain", "q", "type" })
            if (has (params::bandId (band, suffix)) && ! has (params::bandId (band, "on")))
            {
                values.push_back ({ params::bandId (band, "on"), 1.0f });
                break;
            }

    juce::ValueTree t (presetTag);

    for (const auto& [pid, value] : values)
        t.appendChild (juce::ValueTree (paramTag, { { idAttr, pid }, { valueAttr, value } }), nullptr);

    apply (t);
}

void PresetManager::setName (const juce::String& name, int listIndex)
{
    currentName = name;
    currentIndex = listIndex;
    slotNames[activeSlot] = name;
    modified = false;
}

void PresetManager::resetToDefault()
{
    applyFactoryValues (factoryPresets().front());
    setName ("Default", 0);
}

void PresetManager::loadFactoryPreset (int index)
{
    const auto& list = factoryPresets();

    if (! juce::isPositiveAndBelow (index, (int) list.size()))
        return;

    applyFactoryValues (list[(size_t) index]);
    setName (list[(size_t) index].name, index);
}

juce::File PresetManager::getUserPresetFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Lindra").getChildFile ("Presets");
}

juce::Array<juce::File> PresetManager::getUserPresetFiles() const
{
    auto files = getUserPresetFolder().findChildFiles (juce::File::findFiles, false, juce::String ("*") + presetExtension);
    files.sort();
    return files;
}

bool PresetManager::loadUserPreset (const juce::File& file)
{
    auto xml = juce::XmlDocument::parse (file);

    if (xml == nullptr || ! xml->hasTagName (presetTag.toString()))
        return false;

    apply (juce::ValueTree::fromXml (*xml));
    const auto files = getUserPresetFiles();
    setName (file.getFileNameWithoutExtension(), (int) factoryPresets().size() + juce::jmax (0, files.indexOf (file)));
    return true;
}

bool PresetManager::saveUserPreset (const juce::String& rawName)
{
    const auto name = juce::File::createLegalFileName (rawName.trim());

    if (name.isEmpty())
        return false;

    auto folder = getUserPresetFolder();

    if (! folder.createDirectory())
        return false;

    auto tree = capture();
    tree.setProperty (nameAttr, name, nullptr);
    tree.setProperty ("version", 1, nullptr);

    const auto file = folder.getChildFile (name + presetExtension);

    if (auto xml = tree.createXml(); xml == nullptr || ! xml->writeTo (file))
        return false;

    const auto files = getUserPresetFiles();
    setName (name, (int) factoryPresets().size() + juce::jmax (0, files.indexOf (file)));
    return true;
}

void PresetManager::step (int delta)
{
    const auto& factory = factoryPresets();
    const auto user = getUserPresetFiles();
    const int total = (int) factory.size() + user.size();

    if (total == 0)
        return;

    const int next = ((currentIndex + delta) % total + total) % total;

    if (next < (int) factory.size())
        loadFactoryPreset (next);
    else
        loadUserPreset (user[next - (int) factory.size()]);
}

juce::String PresetManager::getCurrentName() const
{
    return currentName;
}

//==============================================================================
void PresetManager::selectSlot (int slot)
{
    slot = juce::jlimit (0, 1, slot);

    if (slot == activeSlot)
        return;

    slots[activeSlot] = capture();
    slotNames[activeSlot] = currentName;
    activeSlot = slot;
    apply (slots[activeSlot]);
    currentName = slotNames[activeSlot];
}

void PresetManager::copyActiveToOther()
{
    slots[1 - activeSlot] = capture();
    slotNames[1 - activeSlot] = currentName;
}

void PresetManager::writeState (juce::ValueTree& extra) const
{
    extra.setProperty ("presetName", currentName, nullptr);
    extra.setProperty ("presetIndex", currentIndex, nullptr);
    extra.setProperty ("presetModified", modified.load(), nullptr);
    extra.setProperty ("abSlot", activeSlot, nullptr);

    for (int i = 0; i < 2; ++i)
    {
        juce::ValueTree slot ("ABSLOT");
        slot.setProperty ("index", i, nullptr);
        slot.setProperty (nameAttr, slotNames[i], nullptr);
        slot.appendChild (i == activeSlot ? capture() : slots[i].createCopy(), nullptr);
        extra.appendChild (slot, nullptr);
    }
}

void PresetManager::readState (const juce::ValueTree& extra)
{
    currentName = extra.getProperty ("presetName", "Default").toString();
    currentIndex = (int) extra.getProperty ("presetIndex", 0);
    activeSlot = juce::jlimit (0, 1, (int) extra.getProperty ("abSlot", 0));

    for (const auto& slot : extra)
    {
        if (! slot.hasType ("ABSLOT"))
            continue;

        const int i = juce::jlimit (0, 1, (int) slot.getProperty ("index", 0));
        slotNames[i] = slot.getProperty (nameAttr, currentName).toString();

        if (slot.getNumChildren() > 0)
            slots[i] = slot.getChild (0).createCopy();
    }

    modified = (bool) extra.getProperty ("presetModified", false);
}
} // namespace lindra

#include "PluginEditor.h"

#include <BinaryData.h>

using namespace lindra;
using namespace lindra::ui;

namespace
{
    /** "1.7.0" -> "1.7", "1.7.1" stays. */
    juce::String shortVersion (const juce::String& version)
    {
        return version.endsWith (".0") && version.retainCharacters (".").length() == 2 ? version.dropLastCharacters (2) : version;
    }
}

LindraAudioProcessorEditor::LindraAudioProcessorEditor (LindraAudioProcessor& p)
    : AudioProcessorEditor (&p),
      proc (p),
      spectrum (p),
      depth (p.apvts, params::depth, "DEPTH", Palette::honey),
      sharpness (p.apvts, params::sharpness, "SHARPNESS", Palette::honey),
      selectivity (p.apvts, params::selectivity, "SELECTIVITY", Palette::honey),
      attack (p.apvts, params::attack, "ATTACK", Palette::mint),
      release (p.apvts, params::release, "RELEASE", Palette::mint),
      mix (p.apvts, params::mix, "MIX", Palette::strawberry),
      trim (p.apvts, params::trim, "TRIM", Palette::strawberry, true),
      mode (*p.apvts.getParameter (params::mode), { "SOFT", "HARD" }, Palette::honey),
      phaseSwitch (*p.apvts.getParameter (params::phase), { "MINIMUM", "LINEAR" }, Palette::mint)
{
    setLookAndFeel (&lnf);

    for (auto* c : std::initializer_list<juce::Component*> { &spectrum, &depth, &sharpness, &selectivity, &attack, &release, &mix, &trim,
                                                              &mode, &phaseSwitch, &stereoBox, &resolutionBox, &sidechainButton, &deltaButton, &bypassButton,
                                                              &presetButton, &saveButton, &abA, &abB, &abCopy, &prevPreset, &nextPreset,
                                                              &undoButton, &redoButton, &menuButton })
        addAndMakeVisible (c);

    addChildComponent (presetNameEditor);
    addChildComponent (updateButton);

    // ---- tooltips -------------------------------------------------------------------
    depth.slider.setTooltip ("Depth: how much the detected resonances are reduced. This is also the deepest cut Lindra will make.");
    sharpness.slider.setTooltip ("Sharpness: how narrow a resonance is. Low = broad, gentle smoothing. High = narrow, surgical cuts.");
    selectivity.slider.setTooltip ("Selectivity: how much a resonance must stick out before it is treated. "
                                   "Low = processes more of the sound, high = only the most obvious peaks.");
    attack.slider.setTooltip ("Attack: how fast the reduction reacts when a resonance appears.");
    release.slider.setTooltip ("Release: how fast the reduction lets go when the resonance disappears.");
    mix.slider.setTooltip ("Mix: blend between the original (0 %) and the processed sound (100 %).");
    trim.slider.setTooltip ("Trim: output level.");
    mode.setTooltip ("Soft: gentle, transparent curve. Hard: firmer, more decisive reduction.");
    phaseSwitch.setTooltip ("Minimum phase: cuts never ring before a transient (best for drums and most material). "
                            "Linear phase: no phase shift at all, ideal for parallel blending and mastering.");
    stereoBox.setTooltip ("Stereo Linked keeps the stereo image. Left/Right and Mid/Side treat each part separately. "
                          "Mid Only / Side Only leave the other part untouched.");
    resolutionBox.setTooltip ("Frequency resolution versus latency. Use High or Max for low-frequency resonances "
                              "(room modes, boomy guitars), Low Latency when tracking.");
    sidechainButton.setTooltip ("Listen to the external sidechain input instead of the track itself (route a key signal to Lindra's sidechain).");
    deltaButton.setTooltip ("Delta: hear only what Lindra removes. Great for setting Sharpness and Selectivity.");
    bypassButton.setTooltip ("Bypass with the same latency, so you can compare without timing jumps.");
    abA.setTooltip ("Setting A");
    abB.setTooltip ("Setting B");
    abCopy.setTooltip ("Copy the current setting to the other slot");
    undoButton.setTooltip ("Undo");
    redoButton.setTooltip ("Redo");
    prevPreset.setTooltip ("Previous preset");
    nextPreset.setTooltip ("Next preset");
    saveButton.setTooltip ("Save the current setting as a user preset");
    presetButton.setTooltip ("Presets");
    menuButton.setTooltip ("Options, manual and updates");

    // ---- attachments ------------------------------------------------------------------
    stereoBox.addItemList (params::stereoChoices(), 1);
    resolutionBox.addItemList (params::resolutionChoices(), 1);
    stereoAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, params::stereo, stereoBox);
    resolutionAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (p.apvts, params::resolution, resolutionBox);

    for (auto* b : { &sidechainButton, &deltaButton, &bypassButton })
        b->setClickingTogglesState (true);

    sidechainButton.setColour (juce::TextButton::buttonOnColourId, Palette::mint);
    deltaButton.setColour (juce::TextButton::buttonOnColourId, Palette::strawberry);
    bypassButton.setColour (juce::TextButton::buttonOnColourId, Palette::ginger);
    presetButton.setColour (juce::TextButton::textColourOffId, Palette::text);
    sidechainAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, params::sidechain, sidechainButton);
    deltaAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, params::delta, deltaButton);
    bypassAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (p.apvts, params::bypass, bypassButton);

    // ---- header actions -------------------------------------------------------------------
    presetButton.onClick = [this] { showPresetMenu(); };
    prevPreset.onClick = [this] { proc.presets.step (-1); updateHeader(); };
    nextPreset.onClick = [this] { proc.presets.step (1); updateHeader(); };
    saveButton.onClick = [this] { beginSavePreset(); };

    abA.setClickingTogglesState (false);
    abB.setClickingTogglesState (false);
    abA.setColour (juce::TextButton::buttonOnColourId, Palette::honey);
    abB.setColour (juce::TextButton::buttonOnColourId, Palette::mint);
    abA.onClick = [this] { proc.presets.selectSlot (0); updateHeader(); };
    abB.onClick = [this] { proc.presets.selectSlot (1); updateHeader(); };
    abCopy.onClick = [this] { proc.presets.copyActiveToOther(); };

    undoButton.onClick = [this] { proc.undoHistory.undo(); updateHeader(); };
    redoButton.onClick = [this] { proc.undoHistory.redo(); updateHeader(); };
    menuButton.onClick = [this] { showMainMenu(); };

    // A green pill after the wordmark, only when there is a new version (or one being installed)
    updateButton.setClickingTogglesState (false);
    updateButton.setToggleState (true, juce::dontSendNotification);
    updateButton.setColour (juce::TextButton::buttonOnColourId, Palette::citrus);
    updateButton.onClick = [this] { updateButtonClicked(); };

    presetNameEditor.setFont (makeFont (14.0f));
    presetNameEditor.setJustification (juce::Justification::centred);
    presetNameEditor.setTextToShowWhenEmpty ("Preset name", Palette::textFaint);
    presetNameEditor.onReturnKey = [this] { finishSavePreset (true); };
    presetNameEditor.onEscapeKey = [this] { finishSavePreset (false); };
    presetNameEditor.onFocusLost = [this] { finishSavePreset (false); };

    addMouseListener (this, true);   // every click starts a possible undo step

    setResizable (true, true);
    setResizeLimits (820, 540, 2400, 1500);
    setSize (proc.editorWidth, proc.editorHeight);

    updateHeader();
    lastTickTime = openedAt = juce::Time::getMillisecondCounterHiRes();
    startTimerHz (60);
}

LindraAudioProcessorEditor::~LindraAudioProcessorEditor()
{
    stopTimer();
    removeMouseListener (this);
    setLookAndFeel (nullptr);
}

//==============================================================================
void LindraAudioProcessorEditor::mouseDown (const juce::MouseEvent&)
{
    proc.undoHistory.beginEdit();
}

void LindraAudioProcessorEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes();
    const float dt = (float) juce::jlimit (0.001, 0.1, (now - lastTickTime) * 0.001);
    lastTickTime = now;
    tick (dt);

    // Updates: show one that was found earlier right away, and look online a little after the
    // window has opened. Only from the real timer, so tests and hosts that open a window for a
    // moment never go online.
    if (! std::exchange (knownUpdateShown, true))
        proc.updates->showKnownUpdate();

    if (! updateCheckStarted && now - openedAt > 2500.0)
    {
        updateCheckStarted = true;
        proc.updates->checkIfDue();
    }
}

void LindraAudioProcessorEditor::tick (float dt)
{
    spectrum.advance (proc.getEngine().getAnalyzer().read(), dt);
    proc.undoHistory.poll (juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown());
    updateHeader();
    updateUpdateButton();
}

void LindraAudioProcessorEditor::settleForSnapshot (int frames)
{
    for (int i = 0; i < frames; ++i)
        tick (1.0f / 60.0f);
}

void LindraAudioProcessorEditor::updateHeader()
{
    auto text = proc.presets.getCurrentName();

    if (proc.presets.isModified())
        text << " *";

    if (text != shownPresetText)
    {
        shownPresetText = text;
        presetButton.setButtonText (text);
    }

    const int slot = proc.presets.getActiveSlot();
    abA.setToggleState (slot == 0, juce::dontSendNotification);
    abB.setToggleState (slot == 1, juce::dontSendNotification);
    abCopy.setButtonText (slot == 0 ? "A > B" : "B > A");

    undoButton.setEnabled (proc.undoHistory.canUndo());
    redoButton.setEnabled (proc.undoHistory.canRedo());

    const auto latency = juce::String (proc.getCurrentLatencyMs(), 1) + " ms";
    const bool warn = proc.apvts.getRawParameterValue (params::sidechain)->load() > 0.5f && ! proc.isSidechainConnected();

    if (latency != shownLatency || warn != shownSidechainWarning)
    {
        shownLatency = latency;
        shownSidechainWarning = warn;
        repaint (panelArea);
    }
}

//==============================================================================
void LindraAudioProcessorEditor::paint (juce::Graphics& g)
{
    g.fillAll (Palette::background);

    // Header: a clean white bar with the cat logo and the name
    g.setColour (Palette::panel);
    g.fillRect (headerArea);
    g.setColour (Palette::outline);
    g.drawHorizontalLine (headerArea.getBottom() - 1, 0.0f, (float) getWidth());

    auto brand = headerArea.reduced (20, 0).removeFromLeft (240).toFloat();
    constexpr float logoHeight = 36.0f;
    const float logoWidth = catLogoWidth (logoHeight);
    drawCatLogo (g, juce::Rectangle<float> (brand.getX(), brand.getCentreY() - logoHeight * 0.5f - 1.0f, logoWidth, logoHeight), Palette::text);
    drawWordmark (g, "Lindra", brand.withTrimmedLeft (logoWidth + 11.0f), 25.0f, Palette::text);

    // Control panel: a white card with a soft shadow
    juce::Path card;
    card.addRoundedRectangle (panelArea.toFloat(), 16.0f);
    juce::DropShadow (juce::Colours::black.withAlpha (0.08f), 18, { 0, 4 }).drawForPath (g, card);
    g.setColour (Palette::panel);
    g.fillPath (card);

    // Section headers: glossy coloured bands with white text, one flavour per section
    const char* titles[] = { "RESONANCE", "DYNAMICS", "SETUP", "OUTPUT" };
    const juce::Colour flavours[] = { Palette::honey, Palette::mint, Palette::citrus, Palette::strawberry };

    for (size_t i = 0; i < sections.size(); ++i)
    {
        const auto band = sections[i].withHeight (sectionBandHeight).toFloat();
        const float corner = band.getHeight() * 0.5f;
        g.setGradientFill (candyGradient (flavours[i], band));
        g.fillRoundedRectangle (band, corner);
        drawGloss (g, band, corner, 0.3f);
        g.setColour (juce::Colours::white);
        g.setFont (makeFont (12.0f, "Bold").withExtraKerningFactor (0.14f));
        g.drawText (titles[i], band.reduced (12.0f, 0.0f), juce::Justification::centredLeft, false);
    }

    g.setColour (juce::Colours::white.withAlpha (0.92f));
    g.setFont (makeFont (11.5f, true));
    g.drawText ("LATENCY " + shownLatency, sections[2].withHeight (sectionBandHeight).reduced (12, 0),
                juce::Justification::centredRight, false);

    // Setup labels
    const char* setupNames[] = { "MODE", "PHASE", "STEREO", "DETAIL", "KEY" };
    g.setFont (makeFont (11.0f, true).withExtraKerningFactor (0.1f));

    for (size_t i = 0; i < setupLabels.size(); ++i)
    {
        g.setColour (Palette::textDim);
        g.drawText (setupNames[i], setupLabels[i], juce::Justification::centredLeft, false);
    }

    if (shownSidechainWarning)
    {
        g.setColour (Palette::ginger);
        g.setFont (makeFont (10.5f, true));
        g.drawText ("no input", setupLabels[4].withY (setupLabels[4].getBottom() - 2).withHeight (12),
                    juce::Justification::centredLeft, false);
    }
}

void LindraAudioProcessorEditor::resized()
{
    proc.editorWidth = getWidth();
    proc.editorHeight = getHeight();

    auto r = getLocalBounds();
    headerArea = r.removeFromTop (54);

    // ---- header ---------------------------------------------------------------------
    auto h = headerArea.reduced (16, 12);
    h.removeFromLeft (200);
    menuButton.setBounds (h.removeFromRight (34));
    h.removeFromRight (8);
    bypassButton.setBounds (h.removeFromRight (78));
    h.removeFromRight (14);
    redoButton.setBounds (h.removeFromRight (34));
    h.removeFromRight (4);
    undoButton.setBounds (h.removeFromRight (34));
    h.removeFromRight (14);
    abCopy.setBounds (h.removeFromRight (58));
    h.removeFromRight (4);
    abB.setBounds (h.removeFromRight (30));
    h.removeFromRight (2);
    abA.setBounds (h.removeFromRight (30));
    h.removeFromRight (14);

    auto preset = h.withSizeKeepingCentre (juce::jmin (h.getWidth(), 380), h.getHeight());

    if (updateButton.isVisible())
    {
        // Right after the wordmark. The preset strip slides over if they would touch.
        const int pillWidth = getWidth() < 1000 ? 74 : 108;
        updateButton.setBounds (168, headerArea.getCentreY() - 13, pillWidth, 26);
        const int minLeft = updateButton.getRight() + 10;

        if (preset.getX() < minLeft)
            preset = preset.withX (minLeft).getIntersection (h.withLeft (minLeft));
    }
    prevPreset.setBounds (preset.removeFromLeft (30));
    preset.removeFromLeft (4);
    saveButton.setBounds (preset.removeFromRight (54));
    preset.removeFromRight (4);
    nextPreset.setBounds (preset.removeFromRight (30));
    preset.removeFromRight (4);
    presetButton.setBounds (preset);
    presetNameEditor.setBounds (preset);

    // ---- control panel ------------------------------------------------------------------
    const int panelHeight = juce::jlimit (200, 260, getHeight() / 3);
    panelArea = r.removeFromBottom (panelHeight).reduced (12, 10);
    spectrum.setBounds (r.reduced (12, 0).withTrimmedTop (10));

    auto content = panelArea.reduced (18, 12);
    const int W = content.getWidth();
    const int gap = 20;
    sections[0] = content.removeFromLeft (juce::roundToInt ((float) W * 0.36f));
    content.removeFromLeft (gap);
    sections[1] = content.removeFromLeft (juce::roundToInt ((float) W * 0.19f));
    content.removeFromLeft (gap);
    sections[2] = content.removeFromLeft (juce::roundToInt ((float) W * 0.25f));
    content.removeFromLeft (gap);
    sections[3] = content;

    auto body = [] (juce::Rectangle<int> s) { return s.withTrimmedTop (sectionBandHeight + 8); };

    {
        auto s = body (sections[0]);
        const int w = s.getWidth();
        depth.setBounds (s.removeFromLeft (juce::roundToInt ((float) w * 0.38f)));
        sharpness.setBounds (s.removeFromLeft (s.getWidth() / 2).reduced (0, 12));
        selectivity.setBounds (s.reduced (0, 12));
    }

    {
        auto s = body (sections[1]).reduced (0, 12);
        attack.setBounds (s.removeFromLeft (s.getWidth() / 2));
        release.setBounds (s);
    }

    {
        auto s = body (sections[2]);
        constexpr int rows = 5;
        const int gapY = 6;
        const int rowH = juce::jmin (26, (s.getHeight() - (rows - 1) * gapY) / rows);
        juce::Component* controls[] = { &mode, &phaseSwitch, &stereoBox, &resolutionBox, &sidechainButton };

        for (size_t i = 0; i < rows; ++i)
        {
            auto row = s.removeFromTop (rowH);
            setupLabels[i] = row.removeFromLeft (64);
            controls[i]->setBounds (row);
            s.removeFromTop (gapY);
        }
    }

    {
        auto s = body (sections[3]);
        auto buttonRow = s.removeFromBottom (28);
        deltaButton.setBounds (buttonRow.withSizeKeepingCentre (juce::jmin (buttonRow.getWidth(), 120), 26));
        s.removeFromBottom (6);
        mix.setBounds (s.removeFromLeft (s.getWidth() / 2));
        trim.setBounds (s);
    }
}

//==============================================================================
void LindraAudioProcessorEditor::showPresetMenu()
{
    proc.undoHistory.beginEdit();

    juce::PopupMenu menu;
    menu.setLookAndFeel (&lnf);
    const auto& factory = PresetManager::factoryPresets();
    juce::StringArray categories;
    std::vector<juce::PopupMenu> sub;

    for (size_t i = 0; i < factory.size(); ++i)
    {
        int c = categories.indexOf (factory[i].category);

        if (c < 0)
        {
            categories.add (factory[i].category);
            sub.emplace_back();
            c = categories.size() - 1;
        }

        sub[(size_t) c].addItem (1000 + (int) i, factory[i].name, true, factory[i].name == proc.presets.getCurrentName());
    }

    menu.addSectionHeader ("Factory presets");

    for (int c = 0; c < categories.size(); ++c)
        menu.addSubMenu (categories[c], sub[(size_t) c]);

    const auto user = proc.presets.getUserPresetFiles();
    juce::PopupMenu userMenu;

    for (int i = 0; i < user.size(); ++i)
        userMenu.addItem (2000 + i, user[i].getFileNameWithoutExtension(), true,
                          user[i].getFileNameWithoutExtension() == proc.presets.getCurrentName());

    if (user.isEmpty())
        userMenu.addItem (-1, "No user presets yet", false);

    menu.addSeparator();
    menu.addSubMenu ("User presets", userMenu);
    menu.addSeparator();
    menu.addItem (1, "Save preset...");
    menu.addItem (2, "Show preset folder");
    menu.addItem (3, "Reset to default");

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&presetButton),
                        [safe = juce::Component::SafePointer<LindraAudioProcessorEditor> (this), user] (int result)
                        {
                            if (safe == nullptr || result == 0)
                                return;

                            auto& presets = safe->proc.presets;

                            if (result >= 2000)        presets.loadUserPreset (user[result - 2000]);
                            else if (result >= 1000)   presets.loadFactoryPreset (result - 1000);
                            else if (result == 1)      safe->beginSavePreset();
                            else if (result == 2)
                            {
                                presets.getUserPresetFolder().createDirectory();
                                presets.getUserPresetFolder().revealToUser();
                            }
                            else if (result == 3)      presets.resetToDefault();

                            safe->updateHeader();
                        });
}

void LindraAudioProcessorEditor::beginSavePreset()
{
    presetButton.setVisible (false);
    presetNameEditor.setText (proc.presets.getCurrentName() == "Default" ? juce::String() : proc.presets.getCurrentName(), false);
    presetNameEditor.setVisible (true);
    presetNameEditor.grabKeyboardFocus();
    presetNameEditor.selectAll();
}

void LindraAudioProcessorEditor::finishSavePreset (bool save)
{
    if (! presetNameEditor.isVisible())
        return;

    presetNameEditor.setVisible (false);
    presetButton.setVisible (true);

    if (save && proc.presets.saveUserPreset (presetNameEditor.getText()))
        updateHeader();
}

void LindraAudioProcessorEditor::showMainMenu()
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (&lnf);
    menu.addItem (1, "Show spectrum analyser", true, proc.analyzerEnabled.load());
    menu.addSeparator();
    menu.addItem (2, "User manual (svenska)");
    menu.addItem (3, "About Lindra");

    const bool canUpdate = proc.updates->getStatus().state != update::Service::State::notConfigured;
    menu.addSeparator();
    menu.addItem (4, "Check for updates...", canUpdate);
    menu.addItem (5, "Check for updates automatically", canUpdate, canUpdate && proc.updates->isAutomaticCheckEnabled());

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&menuButton),
                        [safe = juce::Component::SafePointer<LindraAudioProcessorEditor> (this)] (int result)
                        {
                            if (safe == nullptr)
                                return;

                            auto& updates = *safe->proc.updates;

                            if (result == 4)
                            {
                                safe->awaitingCheck = true;
                                safe->checksBefore = updates.getStatus().checksFinished;
                                updates.checkNow();
                            }
                            else if (result == 5)
                                updates.setAutomaticCheckEnabled (! updates.isAutomaticCheckEnabled());
                            else if (result == 1)
                                safe->proc.analyzerEnabled = ! safe->proc.analyzerEnabled.load();
                            else if (result == 2)
                                safe->openManual();
                            else if (result == 3)
                                juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                                                  .withIconType (juce::MessageBoxIconType::InfoIcon)
                                                                  .withTitle ("Lindra " + juce::String (params::versionString))
                                                                  .withMessage ("Dynamic resonance suppressor.\n\n"
                                                                                "Finds harsh, ringing or boxy resonances as they happen and "
                                                                                "smooths them away, only where and when they occur.\n\n"
                                                                                "Built with JUCE (AGPLv3). Source code: github.com/banlukcodes/Lindra")
                                                                  .withButton ("OK", 1)
                                                                  .withAssociatedComponent (safe.getComponent()),
                                                              nullptr);
                        });
}

void LindraAudioProcessorEditor::openManual()
{
    auto file = juce::File::getSpecialLocation (juce::File::userMusicDirectory).getChildFile ("Lindra").getChildFile ("Lindra-manual.html");
    file.getParentDirectory().createDirectory();
    file.replaceWithData (BinaryData::Lindramanual_html, (size_t) BinaryData::Lindramanual_htmlSize);
    file.startAsProcess();
}

//==============================================================================
update::Service::Status LindraAudioProcessorEditor::currentUpdateStatus() const
{
    return updateOverride.has_value() ? *updateOverride : proc.updates->getStatus();
}

void LindraAudioProcessorEditor::updateUpdateButton()
{
    using State = update::Service::State;
    const auto s = currentUpdateStatus();
    const bool compact = getWidth() < 1000;
    const auto version = shortVersion (s.release.version);
    juce::String text, tip;

    switch (s.state)
    {
        case State::available:
            text = compact ? juce::String ("UPDATE") : "UPDATE " + version;
            tip = "Lindra " + version + " is available. Click to see what's new and install it.";
            break;

        case State::downloading:
            text = (compact ? juce::String() : juce::String ("UPDATING ")) + juce::String (juce::roundToInt (s.progress * 100.0f)) + "%";
            tip = "Downloading Lindra " + version + "...";
            break;

        case State::installing:
            text = "INSTALLING";
            tip = "Installing Lindra " + version + "...";
            break;

        case State::installed:
            text = compact ? juce::String ("RESTART") : juce::String ("RESTART DAW");
            tip = "Lindra " + version + " is installed. Quit and reopen your DAW to use it.";
            break;

        case State::notConfigured:
        case State::idle:
            break;
    }

    if (text != shownUpdateText)
    {
        const bool visibilityChanges = text.isEmpty() != shownUpdateText.isEmpty();
        shownUpdateText = text;
        updateButton.setButtonText (text);
        updateButton.setTooltip (tip);
        updateButton.setVisible (text.isNotEmpty());

        if (visibilityChanges)
            resized();
    }

    // Answers to what the user started in this window
    if (awaitingInstall && s.installsFinished != installsBefore)
    {
        awaitingInstall = false;

        if (s.installError.isEmpty())
            showRestartMessage (s.release);
        else
            showInstallFailed (s.installError);
    }

    if (awaitingCheck && s.checksFinished != checksBefore)
    {
        awaitingCheck = false;

        switch (s.state)
        {
            case State::available:      confirmInstall (s.release); break;
            case State::installed:      showRestartMessage (s.release); break;
            case State::downloading:
            case State::installing:     break;
            case State::notConfigured:
            case State::idle:
                if (s.checkError.isNotEmpty())
                    showMessage ("Could not check for updates", s.checkError);
                else
                    showMessage ("Lindra is up to date", "You have the newest version, " + proc.updates->getCurrentVersion() + ".");
                break;
        }
    }
}

void LindraAudioProcessorEditor::updateButtonClicked()
{
    using State = update::Service::State;
    const auto s = currentUpdateStatus();

    switch (s.state)
    {
        case State::available:      confirmInstall (s.release); break;
        case State::installed:      showRestartMessage (s.release); break;
        case State::downloading:
        case State::installing:
        case State::notConfigured:
        case State::idle:           break;
    }
}

void LindraAudioProcessorEditor::confirmInstall (const update::Release& newRelease)
{
    juce::String message;
    message << "You have Lindra " << proc.updates->getCurrentVersion() << ".";

    if (newRelease.notes.isNotEmpty())
        message << "\n\nWhat's new:\n" << newRelease.notes;

    message << "\n\nLindra downloads the update and installs it for all your DAWs. Afterwards, quit and reopen "
               "Logic or the DAW you use. Your projects keep their settings, but a new version can sound slightly different.";

    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::NoIcon)
                                      .withTitle ("Lindra " + shortVersion (newRelease.version) + " is available")
                                      .withMessage (message)
                                      .withButton ("Install", 1)
                                      .withButton ("Later", 0)
                                      .withAssociatedComponent (this),
                                  [safe = juce::Component::SafePointer<LindraAudioProcessorEditor> (this)] (int result)
                                  {
                                      if (safe != nullptr && result == 1)
                                          safe->startInstall();
                                  });
}

void LindraAudioProcessorEditor::startInstall()
{
    awaitingInstall = true;
    installsBefore = proc.updates->getStatus().installsFinished;
    proc.updates->installAvailable();
}

void LindraAudioProcessorEditor::showRestartMessage (const update::Release& newRelease)
{
    showMessage ("Lindra " + shortVersion (newRelease.version) + " is installed",
                 "Quit and reopen Logic or the DAW you use to start using it. "
                 "Until then, the Lindra that is already open keeps working as before.");
}

void LindraAudioProcessorEditor::showInstallFailed (const juce::String& error)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::WarningIcon)
                                      .withTitle ("The update could not be installed")
                                      .withMessage (error + "\n\nYou can also download it from the release page "
                                                            "and run \"Installera Lindra\" as usual.")
                                      .withButton ("Open download page", 1)
                                      .withButton ("Close", 0)
                                      .withAssociatedComponent (this),
                                  [page = proc.updates->getReleasePage()] (int result)
                                  {
                                      if (result == 1)
                                          juce::URL (page).launchInDefaultBrowser();
                                  });
}

void LindraAudioProcessorEditor::showMessage (const juce::String& title, const juce::String& message)
{
    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                      .withIconType (juce::MessageBoxIconType::NoIcon)
                                      .withTitle (title)
                                      .withMessage (message)
                                      .withButton ("OK", 1)
                                      .withAssociatedComponent (this),
                                  nullptr);
}

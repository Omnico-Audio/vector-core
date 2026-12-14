#include "PluginEditor.h"

VectorTestEditor::VectorTestEditor (VectorTestProcessor& p)
    : AudioProcessorEditor (&p), proc (p), pad (p), readout (p), msegEditor (p)
{
    addAndMakeVisible (pad);
    addAndMakeVisible (readout);
    addAndMakeVisible (msegEditor);
    pad.onEditNodeChanged = [this] { syncControlsFromState(); };
    msegEditor.onKnobFocus = [this] (int prm) { focusOn (prm); };

    // Knobs for the test DSP (plugin-owned parameters start after the core's own).
    const auto& ids = proc.getEngine().paramIds();
    for (int index : { ids.gain, ids.drive, ids.cutoff, ids.resonance, ids.filterType,
                       ids.delayTime, ids.feedback, ids.delayMix, ids.mix })
    {
        auto* k = knobs.add (new ui::ModKnob (proc, index));
        k->onFocus = [this] (int prm) { focusOn (prm); };
        addAndMakeVisible (k);
    }

    // "No silent controls": a knob that currently does nothing says why.
    auto liveValue = [this] (int prm) { return proc.core().readTelemetry()->finalNorm[size_t (prm)]; };
    const int mixId = ids.mix, delayMixId = ids.delayMix;
    for (auto* k : knobs)
    {
        const int prm = k->paramIndex();
        if (prm == ids.mix) continue;
        const bool delayParam = prm == ids.delayTime || prm == ids.feedback;
        k->silentReason = [liveValue, mixId, delayMixId, delayParam]
        {
            if (liveValue (mixId) < 0.001f) return juce::String ("Dry/wet is at 0, so only the original signal is heard");
            if (delayParam && liveValue (delayMixId) < 0.001f) return juce::String ("Delay mix is at 0");
            return juce::String();
        };
    }

    inGainKnob  = std::make_unique<ui::ModKnob> (proc, ids.inGain);
    outGainKnob = std::make_unique<ui::ModKnob> (proc, ids.outGain);
    for (auto* k : { inGainKnob.get(), outGainKnob.get() })
    {
        k->onFocus = [this] (int prm) { focusOn (prm); };
        addAndMakeVisible (k);
    }

    for (int s : { vc::SrcLfo1, vc::SrcLfo2, vc::SrcStep1, vc::SrcStep2, vc::SrcFollower,
                   vc::SrcTransient, vc::SrcRandom, vc::SrcPuckSpeed })
        addAndMakeVisible (meters.add (new ui::SourceMeter (s)));

    for (int i = 0; i < vc::kNumMacros; ++i)
    {
        auto* s = macroSliders.add (new juce::Slider (juce::Slider::LinearVertical, juce::Slider::NoTextBox));
        s->setColour (juce::Slider::trackColourId, ui::Colours::mod);
        s->setTooltip ("Macro " + juce::String (i + 1));
        addAndMakeVisible (s);
        macroAttachments.add (new juce::AudioProcessorValueTreeState::SliderAttachment (proc.params(), VectorTestProcessor::macroId (i), *s));
    }

    modeBox.addItem ("Corners (4 snapshots)", 1);
    modeBox.addItem ("Constellation (up to 32)", 2);
    modeBox.onChange = [this]
    {
        const juce::ScopedLock sl (proc.stateLock());
        auto& s = proc.core().state();
        s.mode = modeBox.getSelectedId() == 2 ? vc::MorphMode::Constellation : vc::MorphMode::Corner;
        if (s.mode == vc::MorphMode::Corner) s.editNode = juce::jmin (s.editNode, 3);
        proc.core().commit();
        syncControlsFromState();
    };
    addAndMakeVisible (modeBox);

    const char* motionNames[] = { "Manual", "Orbit", "Physics", "Autopilot", "Play recorded path" };
    for (int i = 0; i < 5; ++i)
        motionBox.addItem (motionNames[i], i + 1);
    motionBox.onChange = [this]
    {
        const juce::ScopedLock sl (proc.stateLock());
        auto& s = proc.core().state();
        s.puck.motion = vc::PuckMotion (motionBox.getSelectedId() - 1);
        if (s.puck.motion == vc::PuckMotion::AutoPilot && s.puck.autopilotLength == 0)
        {
            const int n = s.mode == vc::MorphMode::Corner ? 4 : s.numNodes;   // default tour: every node
            s.puck.autopilotLength = juce::jmin (n, vc::kMaxAutopilot);
            for (int i = 0; i < s.puck.autopilotLength; ++i) s.puck.autopilotNodes[size_t (i)] = uint8_t (i);
        }
        proc.core().commit();
    };
    addAndMakeVisible (motionBox);

    recordButton.setClickingTogglesState (true);
    recordButton.onClick = [this]
    {
        recordArmed = recordButton.getToggleState();
        recording = false;
        recorded.clear(); recordedPhase.clear();
        infoLabel.setText (recordArmed ? "Recording starts with the transport: move the puck for 4 bars" : "",
                           juce::dontSendNotification);
    };
    addAndMakeVisible (recordButton);

    demoButton.onClick = [this]
    {
        const juce::ScopedLock sl (proc.stateLock());
        proc.core().initState();
        proc.getEngine().loadDemoPatch();
        syncControlsFromState();
    };
    addAndMakeVisible (demoButton);

    resetButton.onClick = [this]
    {
        const juce::ScopedLock sl (proc.stateLock());
        proc.core().initState();
        syncControlsFromState();
    };
    addAndMakeVisible (resetButton);

    savePresetButton.onClick = [this] { savePreset(); };
    loadPresetButton.onClick = [this] { loadPreset(); };
    helpButton.setClickingTogglesState (true);
    helpButton.setTooltip ("Help: hover any control to see what it does");
    helpButton.onClick = [this] { readout.setHelpMode (helpButton.getToggleState()); };
    for (auto* b : { &savePresetButton, &loadPresetButton, &helpButton }) addAndMakeVisible (b);

    for (auto* l : { &editLabel, &infoLabel })
    {
        l->setColour (juce::Label::textColourId, ui::Colours::dim);
        addAndMakeVisible (l);
    }

    syncControlsFromState();
    setResizable (true, true);
    setResizeLimits (1100, 760, 2000, 1400);
    setSize (1180, 800);
    startTimerHz (60);
}

VectorTestEditor::~VectorTestEditor() { stopTimer(); }

void VectorTestEditor::syncControlsFromState()
{
    const auto& s = proc.core().state();
    modeBox.setSelectedId (s.mode == vc::MorphMode::Constellation ? 2 : 1, juce::dontSendNotification);
    motionBox.setSelectedId (int (s.puck.motion) + 1, juce::dontSendNotification);
    editLabel.setText ("Editing snapshot " + juce::String (s.editNode + 1) + "  (knobs write here; alt-drag sets route depth)",
                       juce::dontSendNotification);
    for (auto* k : knobs) k->repaint();
    pad.repaint();
}

void VectorTestEditor::timerCallback()
{
    const auto* t = proc.core().readTelemetry();
    pad.update (*t);
    for (auto* k : knobs) k->update (*t);
    inGainKnob->update (*t);
    outGainKnob->update (*t);
    for (auto* m : meters) m->update (*t);
    msegEditor.update (*t);
    readout.update (*t);
    recordPath (*t);
}

void VectorTestEditor::recordPath (const vc::Telemetry& t)
{
    if (! recordArmed) return;
    const auto& s = proc.core().state();
    const double beats = juce::jmax (1.0f, s.puck.pathBeats);

    if (! recording)
    {
        if (! t.isPlaying) return;
        recording = true;
        recordStartPpq = t.ppq;
    }
    const double elapsed = t.ppq - recordStartPpq;
    // Store the host position (what the user is dragging), not the moving puck.
    const float hx = proc.params().getRawParameterValue ("x")->load();
    const float hy = proc.params().getRawParameterValue ("y")->load();
    recordedPhase.push_back (std::fmod (t.ppq / beats, 1.0));
    recorded.push_back ({ hx, hy });

    if (elapsed >= beats || ! t.isPlaying)
    {
        // Resample onto an even grid over one loop (phase locked to the host).
        const int n = 256;
        const juce::ScopedLock sl (proc.stateLock());
        auto& st = proc.core().state();
        for (int i = 0; i < n; ++i)
        {
            const double ph = double (i) / n;
            size_t best = 0; double bestD = 2.0;
            for (size_t k = 0; k < recordedPhase.size(); ++k)
            {
                double d = std::abs (recordedPhase[k] - ph); d = juce::jmin (d, 1.0 - d);
                if (d < bestD) { bestD = d; best = k; }
            }
            st.puck.pathX[size_t (i)] = recorded.empty() ? 0.5f : recorded[best].x;
            st.puck.pathY[size_t (i)] = recorded.empty() ? 0.5f : recorded[best].y;
        }
        st.puck.pathLength = recorded.empty() ? 0 : n;
        st.puck.pathBeats = float (beats);
        st.puck.motion = vc::PuckMotion::PathPlay;
        proc.core().commit();
        recordArmed = recording = false;
        recordButton.setToggleState (false, juce::dontSendNotification);
        infoLabel.setText ("Path recorded: playing it back in sync", juce::dontSendNotification);
        syncControlsFromState();
    }
}

void VectorTestEditor::focusOn (int param)
{
    juce::String note;
    for (auto* k : knobs)
        if (k->paramIndex() == param && k->silentReason) note = k->silentReason();
    readout.setFocus (param, note);
}

juce::File VectorTestEditor::presetsFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("VectorCore").getChildFile ("Presets");
}

void VectorTestEditor::savePreset()
{
    presetsFolder().createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Save preset", presetsFolder().getChildFile ("Preset.vcpreset"), "*.vcpreset");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                              | juce::FileBrowserComponent::warnAboutOverwriting,
        [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f == juce::File()) return;
            std::string text;
            {
                const juce::ScopedLock sl (proc.stateLock());
                text = proc.core().serialize();
            }
            f.withFileExtension ("vcpreset").replaceWithText (juce::String (text));
            infoLabel.setText ("Saved " + f.getFileNameWithoutExtension(), juce::dontSendNotification);
        });
}

void VectorTestEditor::loadPreset()
{
    presetsFolder().createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Load preset", presetsFolder(), "*.vcpreset");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            bool ok;
            {
                const juce::ScopedLock sl (proc.stateLock());
                ok = proc.core().loadPreset (f.loadFileAsString().toStdString());   // held settings keep their values
            }
            infoLabel.setText (ok ? "Loaded " + f.getFileNameWithoutExtension() : juce::String ("Not a Vector Core preset"),
                               juce::dontSendNotification);
            syncControlsFromState();
        });
}

void VectorTestEditor::paint (juce::Graphics& g)
{
    g.fillAll (ui::Colours::background);
    g.setColour (ui::Colours::text);
    g.setFont (15.0f);
    g.drawText ("VECTOR CORE  test", getLocalBounds().removeFromTop (34).reduced (12, 0), juce::Justification::centredLeft);
}

void VectorTestEditor::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto top = r.removeFromTop (30);
    top.removeFromLeft (170);
    modeBox.setBounds (top.removeFromLeft (190)); top.removeFromLeft (6);
    motionBox.setBounds (top.removeFromLeft (160)); top.removeFromLeft (6);
    recordButton.setBounds (top.removeFromLeft (100)); top.removeFromLeft (6);
    demoButton.setBounds (top.removeFromLeft (84)); top.removeFromLeft (6);
    resetButton.setBounds (top.removeFromLeft (60)); top.removeFromLeft (6);
    savePresetButton.setBounds (top.removeFromLeft (94)); top.removeFromLeft (6);
    loadPresetButton.setBounds (top.removeFromLeft (94)); top.removeFromLeft (6);
    helpButton.setBounds (top.removeFromLeft (30));
    r.removeFromTop (8);

    // Bottom strip: source meters and macros.
    auto bottom = r.removeFromBottom (110);
    auto meterArea = bottom.removeFromLeft (bottom.getWidth() / 2).reduced (0, 4);
    const int mh = meterArea.getHeight() / 4;
    for (int i = 0; i < meters.size(); ++i)
    {
        auto cell = meterArea.withHeight (mh).withY (meterArea.getY() + (i % 4) * mh);
        cell.setWidth (meterArea.getWidth() / 2 - 8);
        cell.setX (meterArea.getX() + (i / 4) * (meterArea.getWidth() / 2));
        meters[i]->setBounds (cell);
    }
    const int mw = bottom.getWidth() / vc::kNumMacros;
    for (auto* s : macroSliders) s->setBounds (bottom.removeFromLeft (mw).reduced (2, 0));
    r.removeFromBottom (8);

    // Left: XY pad. Right: readout + I/O gain, knobs, MSEG editor.
    const int side = juce::jmin (r.getHeight(), r.getWidth() / 2);
    pad.setBounds (r.removeFromLeft (side));
    r.removeFromLeft (12);
    editLabel.setBounds (r.removeFromTop (20));
    infoLabel.setBounds (r.removeFromBottom (20));

    auto readoutRow = r.removeFromTop (96);
    outGainKnob->setBounds (readoutRow.removeFromRight (80));
    inGainKnob->setBounds (readoutRow.removeFromRight (80));
    readout.setBounds (readoutRow.reduced (0, 2));
    r.removeFromTop (6);

    msegEditor.setBounds (r.removeFromBottom (juce::jmax (170, r.getHeight() / 3)));
    r.removeFromBottom (6);

    const int cols = 5, rows = 2;
    const int kw = r.getWidth() / cols, kh = r.getHeight() / rows;
    for (int i = 0; i < knobs.size(); ++i)
        knobs[i]->setBounds (r.getX() + (i % cols) * kw, r.getY() + (i / cols) * kh, kw, kh);
}

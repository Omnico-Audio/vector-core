#include "ApepEditor.h"

using namespace apep;

// =====================================================================
// CellGrid
// =====================================================================

juce::Rectangle<float> CellGrid::cellBounds (int k) const
{
    const auto r = getLocalBounds().toFloat().withTrimmedLeft (64.0f).withTrimmedTop (16.0f);
    const float w = r.getWidth() / float (kPaths), h = r.getHeight() / float (kVeins);
    const int vein = k / kPaths, path = k % kPaths;
    // Rows from the top: high, mid, low (like a spectrum)
    return { r.getX() + w * float (path), r.getY() + h * float (kVeins - 1 - vein), w, h };
}

void CellGrid::paint (juce::Graphics& g)
{
    auto& c = proc.core();
    const auto& ids = proc.getEngine().paramIds();
    const int grid = c.spec (ids.gridMode).toIndex (last.finalNorm[size_t (ids.gridMode)]);
    g.setFont (12.0f);
    g.setColour (ui::Colours::dim);
    for (int p = 0; p < kPaths; ++p)
        g.drawText (p == 0 ? "Transient" : "Body", cellBounds (p).withY (0).withHeight (16.0f), juce::Justification::centred);
    const char* bandNames[kVeins] = { "Low", "Mid", "High" };
    for (int v = 0; v < kVeins; ++v)
        g.drawText (bandNames[v], juce::Rectangle<float> (0, cellBounds (cellIndex (v, 0)).getY(), 60, cellBounds (cellIndex (v, 0)).getHeight()),
                    juce::Justification::centredLeft);

    for (int k = 0; k < kCells; ++k)
    {
        const auto& p = proc.getEngine().cellParams (k);
        const int vein = k / kPaths, path = k % kPaths;
        const bool used = (grid == int (GridMode::Full) || path == 1) && (grid != int (GridMode::Single) || vein == 0);
        const float levelDb = c.spec (p.id[cLevel]).toPlain (last.finalNorm[size_t (p.id[cLevel])]);
        const bool on = used && levelDb > -47.9f;
        const auto b = cellBounds (k).reduced (3.0f);
        g.setColour (on ? ui::Colours::panel.brighter (0.08f) : ui::Colours::panel);
        g.fillRoundedRectangle (b, 5.0f);
        if (on)
        {
            const float drive = c.spec (p.id[cDrive]).toPlain (last.finalNorm[size_t (p.id[cDrive])]);
            g.setColour (ui::Colours::node.withAlpha (0.25f + 0.5f * drive / 36.0f));   // heat
            g.fillRect (b.withTop (b.getBottom() - 4.0f).withWidth (b.getWidth() * juce::jlimit (0.0f, 1.0f, (levelDb + 48.0f) / 60.0f)));
        }
        g.setColour (k == selected ? ui::Colours::accent : ui::Colours::grid);
        g.drawRoundedRectangle (b, 5.0f, k == selected ? 2.0f : 1.0f);
        juce::String label = ! used ? juce::String ("not used in this grid") : (levelDb <= -47.9f ? juce::String ("off") : juce::String());
        if (on)
        {
            const float morph = last.finalNorm[size_t (p.id[cMorph])] * 3.0f;
            const int i = juce::jmin (2, int (morph));
            const int ca = c.spec (p.id[size_t (cCurveA + i)]).toIndex (last.finalNorm[size_t (p.id[size_t (cCurveA + i)])]);
            const int cb = c.spec (p.id[size_t (cCurveA + i + 1)]).toIndex (last.finalNorm[size_t (p.id[size_t (cCurveA + i + 1)])]);
            const float f = morph - float (i);
            label = f < 0.05f ? juce::String (kCurveNames[ca]) : (f > 0.95f ? juce::String (kCurveNames[cb])
                                                                                : juce::String (kCurveNames[ca]) + " > " + kCurveNames[cb]);
        }
        g.setColour (on ? ui::Colours::text : ui::Colours::dim);
        g.drawFittedText (label, b.reduced (4.0f).toNearestInt(), juce::Justification::centred, 2);
    }
}

void CellGrid::mouseDown (const juce::MouseEvent& e)
{
    for (int k = 0; k < kCells; ++k)
        if (cellBounds (k).contains (e.position)) { selected = k; if (onSelect) onSelect (k); repaint(); return; }
}

// =====================================================================
// CurveView
// =====================================================================

void CurveView::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (ui::Colours::panel);
    g.fillRoundedRectangle (r, 6.0f);
    r = r.reduced (8.0f);
    g.setColour (ui::Colours::grid);
    g.drawLine (r.getX(), r.getCentreY(), r.getRight(), r.getCentreY(), 1.0f);
    g.drawLine (r.getCentreX(), r.getY(), r.getCentreX(), r.getBottom(), 1.0f);
    g.drawLine (r.getX(), r.getBottom(), r.getRight(), r.getY(), 1.0f);   // unity line

    auto& c = proc.core();
    const auto& p = proc.getEngine().cellParams (selected);
    auto val = [&] (int s) { return c.spec (p.id[size_t (s)]).toPlain (last.finalNorm[size_t (p.id[size_t (s)])]); };
    int curves[4]; for (int k = 0; k < 4; ++k) curves[k] = c.spec (p.id[size_t (cCurveA + k)]).toIndex (last.finalNorm[size_t (p.id[size_t (cCurveA + k)])]);
    float w[4]; morphWeights (last.finalNorm[size_t (p.id[cMorph])], w);
    const double drive = std::pow (10.0, double (val (cDrive)) / 20.0), bias = val (cBias);
    juce::Path path;
    const int n = 160;
    for (int i = 0; i < n; ++i)
    {
        const double x = -1.0 + 2.0 * double (i) / double (n - 1);
        double y = 0.0;
        for (int k = 0; k < 4; ++k) if (w[k] > 0.0f) y += double (w[k]) * curveF (curves[k], x * drive + bias);
        const juce::Point<float> pt (r.getX() + r.getWidth() * float (i) / float (n - 1), r.getCentreY() - float (y) * r.getHeight() * 0.5f);
        if (i == 0) path.startNewSubPath (pt); else path.lineTo (pt);
    }
    g.setColour (ui::Colours::node);
    g.strokePath (path, juce::PathStrokeType (2.0f));
    g.setColour (ui::Colours::dim);
    g.setFont (11.0f);
    g.drawText ("Cell " + juce::String (selected / kPaths + 1) + (selected % kPaths == 0 ? " transient" : " body") + ": live transfer curve",
                getLocalBounds().reduced (8, 4).removeFromTop (14), juce::Justification::centredLeft);
}

// =====================================================================
// ApepEditor
// =====================================================================

ApepEditor::ApepEditor (ApepProcessor& p)
    : AudioProcessorEditor (&p), proc (p), pad (p), readout (p), recorder (p), grid (p), curveView (p), msegEditor (p)
{
    auto& c = proc.core();
    const auto& ids = proc.getEngine().paramIds();
    auto focus = [this] (int prm) { focusOn (prm); };

    addAndMakeVisible (pad);
    addAndMakeVisible (readout);
    addAndMakeVisible (grid);
    addAndMakeVisible (curveView);
    pad.onEditNodeChanged = [this] { syncControls(); };
    grid.onSelect = [this] (int k) { selectCell (k); tabs.setCurrentTabIndex (0); };
    msegEditor.onKnobFocus = focus;

    std::vector<int> master;
    for (int prm : { ids.gridMode, ids.splitSens, ids.splitLength, ids.monoBelow, ids.tilt, ids.mix, ids.oversample, ids.latencyMode,
                     ids.clipDrive, ids.clipKnee, ids.ceiling, ids.truePeak, ids.matchLoudness, ids.delta }) master.push_back (prm);
    masterPage = std::make_unique<ui::KnobPage> (proc, master, 7);

    std::vector<int> gears { c.gearIdx.division, c.gearIdx.scale };
    for (int i = 0; i < vc::kNumLfos; ++i)
        for (int prm : { c.lfoIdx[size_t (i)].gear, c.lfoIdx[size_t (i)].ratio, c.lfoIdx[size_t (i)].shape }) gears.push_back (prm);
    gearsPage = std::make_unique<ui::KnobPage> (proc, gears, 7);

    for (auto* page : { masterPage.get(), gearsPage.get() })
    {
        page->onFocus = focus;
        for (auto* k : page->knobs) { const int prm = k->paramIndex(); k->silentReason = [this, prm] { return silentReasonFor (prm); }; }
    }

    const auto tabColour = ui::Colours::panel;
    tabs.addTab ("Cell", tabColour, &cellHolder, false);
    tabs.addTab ("Grid + master", tabColour, masterPage.get(), false);
    tabs.addTab ("Gears", tabColour, gearsPage.get(), false);
    tabs.addTab ("MSEG", tabColour, &msegEditor, false);
    tabs.setTabBarDepth (28);
    addAndMakeVisible (tabs);
    selectCell (grid.selected);

    inGainKnob = std::make_unique<ui::ModKnob> (proc, ids.inGain);
    outGainKnob = std::make_unique<ui::ModKnob> (proc, ids.outGain);
    for (auto* k : { inGainKnob.get(), outGainKnob.get() }) { k->onFocus = focus; addAndMakeVisible (k); }

    for (int s : { vc::SrcLfo1, vc::SrcLfo2, vc::SrcStep1, vc::SrcFollower, vc::SrcTransient, vc::SrcRandom, vc::SrcPuckSpeed, vc::SrcPuckAngle })
        addAndMakeVisible (meters.add (new ui::SourceMeter (s)));
    for (int i = 0; i < vc::kNumMacros; ++i)
    {
        auto* s = macroSliders.add (new juce::Slider (juce::Slider::LinearVertical, juce::Slider::NoTextBox));
        s->setColour (juce::Slider::trackColourId, ui::Colours::mod);
        s->setTooltip ("Macro " + juce::String (i + 1));
        addAndMakeVisible (s);
        macroAttachments.add (new juce::AudioProcessorValueTreeState::SliderAttachment (proc.params(), ApepProcessor::macroId (i), *s));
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
        syncControls();
    };
    const char* motionNames[] = { "Manual", "Orbit", "Physics", "Autopilot", "Play recorded path" };
    for (int i = 0; i < 5; ++i) motionBox.addItem (motionNames[i], i + 1);
    motionBox.onChange = [this]
    {
        const juce::ScopedLock sl (proc.stateLock());
        auto& s = proc.core().state();
        s.puck.motion = vc::PuckMotion (motionBox.getSelectedId() - 1);
        if (s.puck.motion == vc::PuckMotion::AutoPilot && s.puck.autopilotLength == 0)
        {
            const int n = s.mode == vc::MorphMode::Corner ? 4 : s.numNodes;
            s.puck.autopilotLength = juce::jmin (n, vc::kMaxAutopilot);
            for (int i = 0; i < s.puck.autopilotLength; ++i) s.puck.autopilotNodes[size_t (i)] = uint8_t (i);
        }
        proc.core().commit();
    };
    recordButton.setClickingTogglesState (true);
    recordButton.onClick = [this]
    {
        recorder.arm (recordButton.getToggleState());
        infoLabel.setText (recordButton.getToggleState() ? "Recording starts with the transport: move the puck for 4 bars" : "",
                           juce::dontSendNotification);
    };
    demoButton.onClick = [this]
    {
        const juce::ScopedLock sl (proc.stateLock());
        proc.core().initState();
        proc.getEngine().loadDemoPatch();
        syncControls();
    };
    resetButton.onClick = [this]
    {
        const juce::ScopedLock sl (proc.stateLock());
        proc.core().initState();
        syncControls();
    };
    savePresetButton.onClick = [this] { savePreset(); };
    loadPresetButton.onClick = [this] { loadPreset(); };
    helpButton.setClickingTogglesState (true);
    helpButton.onClick = [this] { readout.setHelpMode (helpButton.getToggleState()); };
    for (juce::Component* comp : std::initializer_list<juce::Component*> { &modeBox, &motionBox, &recordButton, &demoButton, &resetButton,
                                                                          &savePresetButton, &loadPresetButton, &helpButton, &editLabel, &infoLabel })
        addAndMakeVisible (comp);
    for (auto* l : { &editLabel, &infoLabel }) l->setColour (juce::Label::textColourId, ui::Colours::dim);

    syncControls();
    setResizable (true, true);
    setResizeLimits (1150, 780, 2200, 1500);
    setSize (1240, 840);
    startTimerHz (60);
}

ApepEditor::~ApepEditor() { stopTimer(); }

void ApepEditor::syncControls()
{
    const auto& s = proc.core().state();
    modeBox.setSelectedId (s.mode == vc::MorphMode::Constellation ? 2 : 1, juce::dontSendNotification);
    motionBox.setSelectedId (int (s.puck.motion) + 1, juce::dontSendNotification);
    editLabel.setText ("Editing snapshot " + juce::String (s.editNode + 1) + " (shift-click a node to change)", juce::dontSendNotification);
    selectCell (grid.selected);
    repaint();
}

// "No silent controls": explain why a knob currently does nothing.
juce::String ApepEditor::silentReasonFor (int param)
{
    auto& c = proc.core();
    auto& e = proc.getEngine();
    const auto& ids = e.paramIds();
    const auto* t = c.readTelemetry();
    auto plain = [&] (int p) { return c.spec (p).toPlain (t->finalNorm[size_t (p)]); };
    const int gridMode = c.spec (ids.gridMode).toIndex (t->finalNorm[size_t (ids.gridMode)]);

    for (int i = 0; i < vc::kNumLfos; ++i)
        if (param == c.lfoIdx[size_t (i)].ratio && t->finalNorm[size_t (c.lfoIdx[size_t (i)].gear)] < 0.5f)
            return "Gear link is off for this LFO";
    if ((param == ids.splitSens || param == ids.splitLength) && gridMode != int (GridMode::Full))
        return "The transient/body split is used only in the full grid";
    if (param == ids.clipKnee && plain (ids.clipDrive) < 0.05f && t->finalNorm[size_t (ids.mix)] < 0.001f)
        return "Nothing reaches the clipper hard enough to shape";

    int cell, setting;
    if (proc.cellOf (param, cell, setting))
    {
        const auto& p = e.cellParams (cell);
        const int vein = cell / kPaths, path = cell % kPaths;
        if (! ((gridMode == int (GridMode::Full) || path == 1) && (gridMode != int (GridMode::Single) || vein == 0)))
            return "This cell is not used in the current grid mode";
        if (setting != cLevel && plain (p.id[cLevel]) <= -47.9f) return "This cell is off (level at -48 dB)";
        if ((setting == cHp || setting == cLp || setting == cRefilter) && gridMode == int (GridMode::Single))
            return "Single-band mode ignores band edges";
        if ((setting == cTune || setting == cTone) && plain (p.id[cFeedback]) < 0.001f) return "Feedback is at 0";
        if ((setting == cModRate || setting == cTrack) && plain (p.id[cAm]) < 0.001f && plain (p.id[cBiasMod]) < 0.001f)
            return "AM and bias mod are both at 0";
        if ((setting == cCrossAmt || setting == cCrossMode) && plain (p.id[cCrossSrc]) < 0.5f) return "No cross source is set";
        if (setting >= cCurveA && setting <= cCurveD)
        {
            float w[4]; morphWeights (t->finalNorm[size_t (p.id[cMorph])], w);
            if (w[setting - cCurveA] <= 0.0f) return "Morph is not near this curve";
        }
    }
    if (param != ids.mix && param != ids.inGain && param != ids.outGain && t->finalNorm[size_t (ids.mix)] < 0.001f && proc.cellOf (param, cell, setting))
        return "Dry/wet is at 0, so only the original signal is heard";
    return {};
}

void ApepEditor::selectCell (int k)
{
    grid.selected = k;
    std::vector<int> params;
    for (int s = 0; s < kCellSettings; ++s) params.push_back (proc.getEngine().cellParams (k).id[size_t (s)]);
    cellPage = std::make_unique<ui::KnobPage> (proc, params, 8);
    cellPage->onFocus = [this] (int prm) { focusOn (prm); };
    for (auto* kn : cellPage->knobs) { const int prm = kn->paramIndex(); kn->silentReason = [this, prm] { return silentReasonFor (prm); }; }
    cellHolder.addAndMakeVisible (*cellPage);
    cellPage->setBounds (cellHolder.getLocalBounds().reduced (4));
}

void ApepEditor::focusOn (int param) { readout.setFocus (param, silentReasonFor (param)); }

void ApepEditor::timerCallback()
{
    const auto* t = proc.core().readTelemetry();
    pad.update (*t);
    grid.update (*t);
    curveView.update (*t, grid.selected);
    if (cellPage) { cellPage->setBounds (cellHolder.getLocalBounds().reduced (4)); cellPage->update (*t); }
    masterPage->update (*t); gearsPage->update (*t);
    msegEditor.update (*t);
    inGainKnob->update (*t); outGainKnob->update (*t);
    for (auto* m : meters) m->update (*t);
    readout.update (*t);
    if (recorder.update (*t))
    {
        recordButton.setToggleState (false, juce::dontSendNotification);
        infoLabel.setText ("Path recorded: playing it back in sync", juce::dontSendNotification);
        syncControls();
    }
}

juce::File ApepEditor::presetsFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Omnico Audio").getChildFile ("APEP").getChildFile ("Presets");
}

void ApepEditor::savePreset()
{
    presetsFolder().createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Save preset", presetsFolder().getChildFile ("Preset.vcpreset"), "*.vcpreset");
    chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
        [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (f == juce::File()) return;
            std::string text;
            { const juce::ScopedLock sl (proc.stateLock()); text = proc.core().serialize(); }
            f.withFileExtension ("vcpreset").replaceWithText (juce::String (text));
            infoLabel.setText ("Saved " + f.getFileNameWithoutExtension(), juce::dontSendNotification);
        });
}

void ApepEditor::loadPreset()
{
    presetsFolder().createDirectory();
    chooser = std::make_unique<juce::FileChooser> ("Load preset", presetsFolder(), "*.vcpreset");
    chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [this] (const juce::FileChooser& fc)
        {
            const auto f = fc.getResult();
            if (! f.existsAsFile()) return;
            bool ok;
            { const juce::ScopedLock sl (proc.stateLock()); ok = proc.core().loadPreset (f.loadFileAsString().toStdString()); }
            infoLabel.setText (ok ? "Loaded " + f.getFileNameWithoutExtension() : juce::String ("Not a Vector Core preset"), juce::dontSendNotification);
            syncControls();
        });
}

void ApepEditor::paint (juce::Graphics& g)
{
    g.fillAll (ui::Colours::background);
    g.setColour (ui::Colours::text);
    g.setFont (16.0f);
    g.drawText ("APEP", getLocalBounds().removeFromTop (34).reduced (12, 0), juce::Justification::centredLeft);
}

void ApepEditor::resized()
{
    auto r = getLocalBounds().reduced (10);
    auto top = r.removeFromTop (30);
    top.removeFromLeft (110);
    modeBox.setBounds (top.removeFromLeft (190)); top.removeFromLeft (6);
    motionBox.setBounds (top.removeFromLeft (160)); top.removeFromLeft (6);
    recordButton.setBounds (top.removeFromLeft (100)); top.removeFromLeft (6);
    demoButton.setBounds (top.removeFromLeft (90)); top.removeFromLeft (6);
    resetButton.setBounds (top.removeFromLeft (50)); top.removeFromLeft (6);
    savePresetButton.setBounds (top.removeFromLeft (94)); top.removeFromLeft (6);
    loadPresetButton.setBounds (top.removeFromLeft (94)); top.removeFromLeft (6);
    helpButton.setBounds (top.removeFromLeft (30));
    r.removeFromTop (8);

    auto bottom = r.removeFromBottom (100);
    auto meterArea = bottom.removeFromLeft (bottom.getWidth() / 2).reduced (0, 4);
    const int mh = meterArea.getHeight() / 4;
    for (int i = 0; i < meters.size(); ++i)
        meters[i]->setBounds (meterArea.getX() + (i / 4) * (meterArea.getWidth() / 2), meterArea.getY() + (i % 4) * mh,
                              meterArea.getWidth() / 2 - 8, mh);
    const int mw = bottom.getWidth() / vc::kNumMacros;
    for (auto* s : macroSliders) s->setBounds (bottom.removeFromLeft (mw).reduced (2, 0));
    r.removeFromBottom (8);

    const int side = juce::jmin (r.getHeight(), r.getWidth() * 2 / 5);
    pad.setBounds (r.removeFromLeft (side));
    r.removeFromLeft (12);
    editLabel.setBounds (r.removeFromTop (20));
    infoLabel.setBounds (r.removeFromBottom (20));

    auto readoutRow = r.removeFromTop (96);
    outGainKnob->setBounds (readoutRow.removeFromRight (80));
    inGainKnob->setBounds (readoutRow.removeFromRight (80));
    readout.setBounds (readoutRow.reduced (0, 2));
    r.removeFromTop (6);
    auto gridRow = r.removeFromTop (170);
    curveView.setBounds (gridRow.removeFromRight (gridRow.getWidth() / 3));
    gridRow.removeFromRight (6);
    grid.setBounds (gridRow);
    r.removeFromTop (6);
    tabs.setBounds (r);
}

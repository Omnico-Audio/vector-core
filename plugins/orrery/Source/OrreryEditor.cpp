#include "OrreryEditor.h"

using namespace orrery;

// =====================================================================
// SlotGrid
// =====================================================================

juce::Rectangle<float> SlotGrid::cell (int l, int s) const
{
    const auto r = getLocalBounds().toFloat().withTrimmedLeft (54.0f);
    const float w = r.getWidth() / float (kSlots), h = r.getHeight() / float (kLanes);
    return { r.getX() + w * float (s), r.getY() + h * float (l), w, h };
}

void SlotGrid::paint (juce::Graphics& g)
{
    for (int l = 0; l < kLanes; ++l)
    {
        g.setColour (ui::Colours::dim);
        g.setFont (12.0f);
        g.drawText ("Lane " + juce::String (l + 1), juce::Rectangle<float> (0.0f, cell (l, 0).getY(), 52.0f, cell (l, 0).getHeight()),
                    juce::Justification::centredLeft);
        for (int s = 0; s < kSlots; ++s)
        {
            const auto c = cell (l, s).reduced (3.0f);
            const auto& sl = proc.getEngine().slot (l, s);
            const int type = proc.core().spec (sl.typeParam).toIndex (last.finalNorm[size_t (sl.typeParam)]);
            const float mix = last.finalNorm[size_t (sl.mixParam)];
            const bool selected = l == lane && s == slot;
            g.setColour (type > 0 ? ui::Colours::panel.brighter (0.08f) : ui::Colours::panel);
            g.fillRoundedRectangle (c, 5.0f);
            if (type > 0)   // live mix as a bar along the bottom
            {
                g.setColour (ui::Colours::mod.withAlpha (0.7f));
                g.fillRect (c.withTop (c.getBottom() - 3.0f).withWidth (c.getWidth() * mix));
            }
            g.setColour (selected ? ui::Colours::accent : ui::Colours::grid);
            g.drawRoundedRectangle (c, 5.0f, selected ? 2.0f : 1.0f);
            g.setColour (type > 0 ? ui::Colours::text : ui::Colours::dim);
            g.drawFittedText (kModuleInfo[juce::jlimit (0, kNumModuleTypes - 1, type)].name, c.reduced (4.0f).toNearestInt(),
                              juce::Justification::centred, 2);
        }
    }
}

void SlotGrid::mouseDown (const juce::MouseEvent& e)
{
    for (int l = 0; l < kLanes; ++l)
        for (int s = 0; s < kSlots; ++s)
            if (cell (l, s).contains (e.position))
            {
                lane = l; slot = s;
                if (onSelect) onSelect (l, s);
                if (e.mods.isPopupMenu())
                {
                    juce::PopupMenu m;
                    for (int t = 0; t < kNumModuleTypes; ++t) m.addItem (t + 1, kModuleInfo[t].name);
                    const int typeParam = proc.getEngine().slot (l, s).typeParam;
                    m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this, typeParam] (int r)
                    {
                        if (r <= 0) return;
                        const juce::ScopedLock sl (proc.stateLock());
                        proc.core().setValueInEditNode (typeParam, proc.core().spec (typeParam).toNormalized (float (r - 1)));
                        if (onSelect) onSelect (lane, slot);
                    });
                }
                repaint();
                return;
            }
}

// =====================================================================
// SlotPage
// =====================================================================

SlotPage::SlotPage (OrreryProcessor& p) : proc (p)
{
    for (int t = 0; t < kNumModuleTypes; ++t) typeBox.addItem (kModuleInfo[t].name, t + 1);
    typeBox.onChange = [this]
    {
        const int typeParam = proc.getEngine().slot (lane, slot).typeParam;
        const juce::ScopedLock sl (proc.stateLock());
        proc.core().setValueInEditNode (typeParam, proc.core().spec (typeParam).toNormalized (float (typeBox.getSelectedId() - 1)));
        rebuild();
    };
    title.setColour (juce::Label::textColourId, ui::Colours::text);
    addAndMakeVisible (title);
    addAndMakeVisible (typeBox);
    rebuild();
}

int SlotPage::storedType() const
{
    const int typeParam = proc.getEngine().slot (lane, slot).typeParam;
    const auto& st = proc.core().state();
    const float n = st.isLocked[size_t (typeParam)] ? st.locked[size_t (typeParam)] : st.values[size_t (st.editNode)][size_t (typeParam)];
    return proc.core().spec (typeParam).toIndex (n);
}

void SlotPage::select (int l, int s) { lane = l; slot = s; shownType = -1; rebuild(); }

void SlotPage::rebuild()
{
    const int type = storedType();
    shownType = type;
    typeBox.setSelectedId (type + 1, juce::dontSendNotification);
    title.setText ("Lane " + juce::String (lane + 1) + ", slot " + juce::String (slot + 1) + " (snapshot "
                       + juce::String (proc.core().state().editNode + 1) + ")", juce::dontSendNotification);
    const auto& sl = proc.getEngine().slot (lane, slot);
    std::vector<int> params;
    for (int k = 0; k < kModuleInfo[type].numParams; ++k) params.push_back (sl.params[size_t (k)]);
    if (type > 0) params.push_back (sl.mixParam);
    knobs = std::make_unique<ui::KnobPage> (proc, params, 7);
    knobs->onFocus = [this] (int prm) { if (onFocus) onFocus (prm); };
    addAndMakeVisible (*knobs);
    resized();
}

void SlotPage::update (const vc::Telemetry& t)
{
    if (storedType() != shownType) rebuild();   // changed by a snapshot switch, undo or a preset
    if (knobs) knobs->update (t);
}

void SlotPage::resized()
{
    auto r = getLocalBounds().reduced (6);
    auto top = r.removeFromTop (26);
    title.setBounds (top.removeFromLeft (260));
    typeBox.setBounds (top.removeFromLeft (180));
    r.removeFromTop (6);
    if (knobs) knobs->setBounds (r);
}

// =====================================================================
// OrreryEditor
// =====================================================================

OrreryEditor::OrreryEditor (OrreryProcessor& p)
    : AudioProcessorEditor (&p), proc (p), pad (p), readout (p), recorder (p), grid (p), slotPage (p), msegEditor (p)
{
    auto& c = proc.core();
    const auto& ids = proc.getEngine().paramIds();
    auto focus = [this] (int prm) { focusOn (prm); };

    addAndMakeVisible (pad);
    addAndMakeVisible (readout);
    addAndMakeVisible (grid);
    pad.onEditNodeChanged = [this] { syncControls(); };
    grid.onSelect = [this] (int l, int s) { slotPage.select (l, s); tabs.setCurrentTabIndex (0); };
    slotPage.onFocus = focus;
    msegEditor.onKnobFocus = focus;

    std::vector<int> lanes;
    for (int l = 0; l < kLanes; ++l) { lanes.push_back (ids.laneLevel[l]); lanes.push_back (ids.lanePan[l]); }
    for (int prm : { ids.routing, ids.masterHp, ids.masterLp, ids.comp, ids.mix }) lanes.push_back (prm);
    lanesPage = std::make_unique<ui::KnobPage> (proc, lanes, 6);

    std::vector<int> gears { c.gearIdx.division, c.gearIdx.scale };
    for (int i = 0; i < vc::kNumLfos; ++i)
        for (int prm : { c.lfoIdx[size_t (i)].gear, c.lfoIdx[size_t (i)].ratio, c.lfoIdx[size_t (i)].shape }) gears.push_back (prm);
    gearsPage = std::make_unique<ui::KnobPage> (proc, gears, 7);

    std::vector<int> pitch { ids.scale, ids.seqLength };
    for (int k = 0; k < 8; ++k) pitch.push_back (ids.seq[k]);
    pitchPage = std::make_unique<ui::KnobPage> (proc, pitch, 5);

    for (auto* page : { lanesPage.get(), gearsPage.get(), pitchPage.get() })
    {
        page->onFocus = focus;
        for (auto* k : page->knobs) { const int prm = k->paramIndex(); k->silentReason = [this, prm] { return silentReasonFor (prm); }; }
    }

    const auto tabColour = ui::Colours::panel;
    tabs.addTab ("Slot", tabColour, &slotPage, false);
    tabs.addTab ("Lanes + master", tabColour, lanesPage.get(), false);
    tabs.addTab ("Gears", tabColour, gearsPage.get(), false);
    tabs.addTab ("Echo pitch", tabColour, pitchPage.get(), false);
    tabs.addTab ("MSEG", tabColour, &msegEditor, false);
    tabs.setTabBarDepth (28);
    addAndMakeVisible (tabs);

    inGainKnob = std::make_unique<ui::ModKnob> (proc, ids.inGain);
    outGainKnob = std::make_unique<ui::ModKnob> (proc, ids.outGain);
    for (auto* k : { inGainKnob.get(), outGainKnob.get() }) { k->onFocus = focus; addAndMakeVisible (k); }

    for (int s : { vc::SrcLfo1, vc::SrcLfo2, vc::SrcLfo3, vc::SrcStep1, vc::SrcFollower, vc::SrcTransient, vc::SrcRandom, vc::SrcPuckSpeed })
        addAndMakeVisible (meters.add (new ui::SourceMeter (s)));
    for (int i = 0; i < vc::kNumMacros; ++i)
    {
        auto* s = macroSliders.add (new juce::Slider (juce::Slider::LinearVertical, juce::Slider::NoTextBox));
        s->setColour (juce::Slider::trackColourId, ui::Colours::mod);
        s->setTooltip ("Macro " + juce::String (i + 1));
        addAndMakeVisible (s);
        macroAttachments.add (new juce::AudioProcessorValueTreeState::SliderAttachment (proc.params(), OrreryProcessor::macroId (i), *s));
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

OrreryEditor::~OrreryEditor() { stopTimer(); }

void OrreryEditor::syncControls()
{
    const auto& s = proc.core().state();
    modeBox.setSelectedId (s.mode == vc::MorphMode::Constellation ? 2 : 1, juce::dontSendNotification);
    motionBox.setSelectedId (int (s.puck.motion) + 1, juce::dontSendNotification);
    editLabel.setText ("Editing snapshot " + juce::String (s.editNode + 1) + " (shift-click a node to change)", juce::dontSendNotification);
    slotPage.select (grid.lane, grid.slot);
    repaint();
}

// "No silent controls": explain why a knob currently does nothing.
juce::String OrreryEditor::silentReasonFor (int param)
{
    auto& c = proc.core();
    auto& e = proc.getEngine();
    const auto& ids = e.paramIds();
    const auto* t = c.readTelemetry();
    auto typeOf = [&] (int l, int s) { return c.spec (e.slot (l, s).typeParam).toIndex (t->finalNorm[size_t (e.slot (l, s).typeParam)]); };

    for (int i = 0; i < vc::kNumLfos; ++i)
        if (param == c.lfoIdx[size_t (i)].ratio && t->finalNorm[size_t (c.lfoIdx[size_t (i)].gear)] < 0.5f)
            return "Gear link is off for this LFO";

    bool echoPitchUsed = false;
    for (int l = 0; l < kLanes; ++l)
        for (int s = 0; s < kSlots; ++s)
            if (typeOf (l, s) == int (ModuleType::BbdDelay) && t->finalNorm[size_t (e.slot (l, s).params[5])] >= 0.5f) echoPitchUsed = true;
    const bool pitchParam = param == ids.scale || param == ids.seqLength;
    int seqIndex = -1;
    for (int k = 0; k < 8; ++k) if (param == ids.seq[k]) seqIndex = k;
    if ((pitchParam || seqIndex >= 0) && ! echoPitchUsed) return "No BBD delay has Echo pitch on";
    if (seqIndex >= int (std::lround (c.spec (ids.seqLength).toPlain (t->finalNorm[size_t (ids.seqLength)]))))
        return "Beyond the sequence length";

    for (int l = 0; l < kLanes; ++l)
        if (param == ids.laneLevel[l] || param == ids.lanePan[l])
        {
            bool used = false;
            for (int s = 0; s < kSlots; ++s) used |= typeOf (l, s) > 0;
            if (! used) return "This lane has no effects";
        }
    if (param == ids.routing)
    {
        int used = 0;
        for (int l = 0; l < kLanes; ++l) { bool u = false; for (int s = 0; s < kSlots; ++s) u |= typeOf (l, s) > 0; used += u ? 1 : 0; }
        if (used < 2) return "Routing needs at least two lanes with effects";
    }
    if (param != ids.mix && param != ids.inGain && param != ids.outGain && t->finalNorm[size_t (ids.mix)] < 0.001f)
        return "Dry/wet is at 0, so only the original signal is heard";
    return {};
}

void OrreryEditor::focusOn (int param) { readout.setFocus (param, silentReasonFor (param)); }

void OrreryEditor::timerCallback()
{
    const auto* t = proc.core().readTelemetry();
    pad.update (*t);
    grid.update (*t);
    slotPage.update (*t);
    lanesPage->update (*t); gearsPage->update (*t); pitchPage->update (*t);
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

juce::File OrreryEditor::presetsFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Omnico Audio").getChildFile ("ORRERY").getChildFile ("Presets");
}

void OrreryEditor::savePreset()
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

void OrreryEditor::loadPreset()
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

void OrreryEditor::paint (juce::Graphics& g)
{
    g.fillAll (ui::Colours::background);
    g.setColour (ui::Colours::text);
    g.setFont (16.0f);
    g.drawText ("ORRERY", getLocalBounds().removeFromTop (34).reduced (12, 0), juce::Justification::centredLeft);
}

void OrreryEditor::resized()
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
    grid.setBounds (r.removeFromTop (150));
    r.removeFromTop (6);
    tabs.setBounds (r);
}

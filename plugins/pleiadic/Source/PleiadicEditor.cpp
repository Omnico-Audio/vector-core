#include "PleiadicEditor.h"

using namespace pleiadic;

static juce::Colour flagColour (uint32_t f)
{
    if (f & fGrain)    return juce::Colour (0xff8fb8ff);
    if (f & fScramble) return juce::Colour (0xffe0a33a);
    if (f & fReverse)  return juce::Colour (0xffe06a6a);
    if (f & fPitch)    return juce::Colour (0xffb07cf0);
    return ui::Colours::accent;
}

// =====================================================================
// GhostOverlay
// =====================================================================

void GhostOverlay::paint (juce::Graphics& g)
{
    auto& c = proc.core();
    const auto& ids = proc.getEngine().paramIds();
    auto& act = proc.getEngine().activity();
    const auto r = getLocalBounds().toFloat().reduced (14.0f);   // same mapping as the pad
    auto toScreen = [&r] (float x, float y) { return juce::Point<float> (r.getX() + x * r.getWidth(), r.getBottom() - y * r.getHeight()); };

    if (c.spec (ids.map).toIndex (last.finalNorm[size_t (ids.map)]) == 1)
    {
        g.setColour (ui::Colours::accent.withAlpha (0.12f));
        const float range = c.spec (ids.mapRange).toPlain (last.finalNorm[size_t (ids.mapRange)]);
        const int beats = int (std::ceil (range));
        for (int b = 1; b < beats; ++b) { const float x = r.getX() + r.getWidth() * float (b) / range; g.drawVerticalLine (int (x), r.getY(), r.getBottom()); }
        g.setColour (ui::Colours::dim);
        g.setFont (11.0f);
        g.drawText ("Buffer map: X reaches back " + juce::String (range, 1) + " beats, Y sets the slice", r.toNearestInt().removeFromTop (16), juce::Justification::centred);
        g.drawText ("now", r.toNearestInt().removeFromBottom (14).removeFromLeft (40), juce::Justification::centredLeft);
    }

    const int n = c.spec (ids.ghosts).toIndex (last.finalNorm[size_t (ids.ghosts)]);
    for (int k = 0; k < n; ++k)
    {
        const auto p = toScreen (act.ghostX[size_t (k)].load(), act.ghostY[size_t (k)].load());
        const float occ = act.ghostOcc[size_t (k)].load();
        const float rad = 7.0f + 6.0f * occ;
        g.setColour (ui::Colours::mod.withAlpha (0.25f + 0.5f * occ));
        g.fillEllipse (p.x - rad, p.y - rad, rad * 2.0f, rad * 2.0f);
        g.setColour (ui::Colours::mod);
        g.drawEllipse (p.x - 7.0f, p.y - 7.0f, 14.0f, 14.0f, 1.2f);
        g.setFont (10.0f);
        g.drawText (juce::String (k + 1), juce::Rectangle<float> (p.x - 7.0f, p.y - 7.0f, 14.0f, 14.0f), juce::Justification::centred);
    }
    // The main puck flashes while an event plays.
    const float occ = act.occupancy.load();
    if (occ > 0.01f)
    {
        const auto p = toScreen (last.puckX, last.puckY);
        g.setColour (ui::Colours::accent.withAlpha (0.35f * occ));
        g.drawEllipse (p.x - 18.0f, p.y - 18.0f, 36.0f, 36.0f, 3.0f);
    }
}

// =====================================================================
// DecisionStrip
// =====================================================================

void DecisionStrip::paint (juce::Graphics& g)
{
    auto& act = proc.getEngine().activity();
    auto r = getLocalBounds().toFloat();
    g.setColour (ui::Colours::panel);
    g.fillRoundedRectangle (r, 6.0f);
    r = r.reduced (6.0f);
    g.setFont (10.0f);
    g.setColour (ui::Colours::dim);
    g.drawText ("Decisions (newest right)", r.removeFromTop (12.0f), juce::Justification::centredLeft);
    const uint32_t count = act.logCount.load (std::memory_order_acquire);
    const int slots = 32;
    const float w = r.getWidth() / float (slots);
    for (int i = 0; i < slots; ++i)
    {
        const auto cell = juce::Rectangle<float> (r.getX() + w * float (i), r.getY() + 2.0f, w - 3.0f, r.getHeight() - 2.0f);
        const int age = slots - 1 - i;
        if (uint32_t (age) >= count || age >= int (act.log.size())) { g.setColour (ui::Colours::grid); g.fillRoundedRectangle (cell, 3.0f); continue; }
        const uint32_t e = act.log[(count - 1 - uint32_t (age)) % act.log.size()].load (std::memory_order_relaxed);
        const uint32_t f = e & 0xffu;
        const int ghost = int ((e >> 12) & 15u);
        const int pitch = int ((e >> 16) & 0xffu) - 128;
        g.setColour (flagColour (f).withAlpha (ghost > 0 ? 0.45f : 0.9f));
        g.fillRoundedRectangle (cell, 3.0f);
        juce::String label;
        if (f & fMotion) label << "M";
        if (f & fMap) label << "#";
        if (f & fReverse) label << "R";
        if (f & fScramble) label << "S";
        if (f & fGrain) label << "G";
        if (f & fRamp) label << "~";
        if (f & fPitch) label << (pitch > 0 ? "+" : "") << pitch;
        if (ghost > 0) label = "g" + juce::String (ghost) + label;
        g.setColour (ui::Colours::background);
        g.drawFittedText (label, cell.toNearestInt(), juce::Justification::centred, 1, 0.7f);
    }
}

// =====================================================================
// BufferView
// =====================================================================

void BufferView::paint (juce::Graphics& g)
{
    auto& c = proc.core();
    const auto& ids = proc.getEngine().paramIds();
    auto& act = proc.getEngine().activity();
    auto r = getLocalBounds().toFloat();
    g.setColour (ui::Colours::panel);
    g.fillRoundedRectangle (r, 6.0f);
    r = r.reduced (10.0f, 8.0f);

    const bool map = c.spec (ids.map).toIndex (last.finalNorm[size_t (ids.map)]) == 1;
    const float reach = map ? c.spec (ids.mapRange).toPlain (last.finalNorm[size_t (ids.mapRange)])
                            : c.spec (ids.d[dRange]).toPlain (last.finalNorm[size_t (ids.d[dRange])]) * (0.5f + last.finalNorm[size_t (ids.d[dEntropy])]);
    const float span = std::max (1.0f, std::ceil (reach + 1.0f));   // beats shown
    auto title = r.removeFromTop (14.0f);
    g.setFont (11.0f);
    g.setColour (ui::Colours::dim);
    g.drawText ("The recent past (" + juce::String (span, 0) + " beats, now at the right)", title, juce::Justification::centredLeft);
    r.removeFromTop (4.0f);
    auto xOf = [&] (float beatsBack) { return r.getRight() - r.getWidth() * beatsBack / span; };

    // Beat lines and the reachable region.
    g.setColour (ui::Colours::grid);
    for (int b = 0; b <= int (span); ++b) g.drawVerticalLine (int (xOf (float (b))), r.getY(), r.getBottom());
    g.setColour ((map ? ui::Colours::accent : ui::Colours::node).withAlpha (0.10f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xOf (std::min (reach, span)), r.getY(), r.getRight(), r.getBottom()));

    // Current slice: glides to the newest event and fades after it ends.
    const float len = act.sliceLen.load(), back = act.sliceBack.load();
    if (len > 0.0f) { shownBack = back; shownLen = len; glow = 1.0f; }
    else glow *= 0.9f;
    if (glow > 0.02f)
    {
        const auto slice = juce::Rectangle<float>::leftTopRightBottom (xOf (shownBack), r.getY() + 6.0f, xOf (shownBack - shownLen), r.getBottom() - 6.0f);
        g.setColour (ui::Colours::accent.withAlpha (0.7f * glow));
        g.fillRoundedRectangle (slice.withWidth (std::max (3.0f, slice.getWidth())), 3.0f);
    }
    g.setColour (ui::Colours::text);
    g.drawVerticalLine (int (r.getRight()) - 1, r.getY(), r.getBottom());
}

// =====================================================================
// PleiadicEditor
// =====================================================================

PleiadicEditor::PleiadicEditor (PleiadicProcessor& p)
    : AudioProcessorEditor (&p), proc (p), pad (p), ghosts (p), readout (p), recorder (p), strip (p), buffer (p), msegEditor (p)
{
    auto& c = proc.core();
    const auto& ids = proc.getEngine().paramIds();
    auto focus = [this] (int prm) { focusOn (prm); };

    addAndMakeVisible (pad);
    addAndMakeVisible (ghosts);
    addAndMakeVisible (readout);
    addAndMakeVisible (strip);
    addAndMakeVisible (buffer);
    pad.onEditNodeChanged = [this] { syncControls(); };
    msegEditor.onKnobFocus = focus;
    const auto& d = ids.d;

    std::vector<int> glitch;
    for (int k : { dGrid, dRepeat, dSlice, dHold, dShrink, dDecay, dGate, dRelease,
                   dReverse, dScramble, dRange, dPitch, dPitchRange, dRampChance, dRamp, dGrain, dGrainSize, dSpread })
        glitch.push_back (d[k]);
    glitch.push_back (ids.scale);
    glitchPage = std::make_unique<ui::KnobPage> (proc, glitch, 8);

    std::vector<int> motion { ids.motion, ids.map, ids.mapRange, ids.ghosts, ids.ghostDelay, ids.ghostLevel, ids.seed, ids.pattern, ids.recursion };
    motionPage = std::make_unique<ui::KnobPage> (proc, motion, 7);

    std::vector<int> fx { ids.fltTone, ids.fltRes, ids.fltBlend, ids.fltMode, ids.crush, ids.crushBlend, ids.crushMode,
                          ids.dlyTime, ids.dlyFb, ids.dlyBlend, ids.dlyMode, ids.difSize, ids.difDecay, ids.difBlend, ids.difMode, ids.mix };
    fxPage = std::make_unique<ui::KnobPage> (proc, fx, 8);

    std::vector<int> gears { c.gearIdx.division, c.gearIdx.scale };
    for (int i = 0; i < vc::kNumLfos; ++i)
        for (int prm : { c.lfoIdx[size_t (i)].gear, c.lfoIdx[size_t (i)].ratio, c.lfoIdx[size_t (i)].shape }) gears.push_back (prm);
    gearsPage = std::make_unique<ui::KnobPage> (proc, gears, 7);

    for (auto* page : { glitchPage.get(), motionPage.get(), fxPage.get(), gearsPage.get() })
    {
        page->onFocus = focus;
        for (auto* k : page->knobs) { const int prm = k->paramIndex(); k->silentReason = [this, prm] { return silentReasonFor (prm); }; }
    }

    const auto tabColour = ui::Colours::panel;
    tabs.addTab ("Glitch", tabColour, glitchPage.get(), false);
    tabs.addTab ("Motion + ghosts", tabColour, motionPage.get(), false);
    tabs.addTab ("FX", tabColour, fxPage.get(), false);
    tabs.addTab ("Gears", tabColour, gearsPage.get(), false);
    tabs.addTab ("MSEG", tabColour, &msegEditor, false);
    tabs.setTabBarDepth (28);
    addAndMakeVisible (tabs);

    inGainKnob = std::make_unique<ui::ModKnob> (proc, ids.inGain);
    outGainKnob = std::make_unique<ui::ModKnob> (proc, ids.outGain);
    entropyKnob = std::make_unique<ui::ModKnob> (proc, d[dEntropy]);
    entropyKnob->silentReason = [this, e = d[dEntropy]] { return silentReasonFor (e); };
    for (auto* k : { inGainKnob.get(), outGainKnob.get(), entropyKnob.get() }) { k->onFocus = focus; addAndMakeVisible (k); }

    for (int s : { vc::SrcLfo1, vc::SrcLfo2, vc::SrcStep1, vc::SrcFollower, vc::SrcTransient, vc::SrcRandom, vc::SrcPuckSpeed, vc::SrcPuckAngle })
        addAndMakeVisible (meters.add (new ui::SourceMeter (s)));
    for (int i = 0; i < vc::kNumMacros; ++i)
    {
        auto* s = macroSliders.add (new juce::Slider (juce::Slider::LinearVertical, juce::Slider::NoTextBox));
        s->setColour (juce::Slider::trackColourId, ui::Colours::mod);
        s->setTooltip ("Macro " + juce::String (i + 1));
        addAndMakeVisible (s);
        macroAttachments.add (new juce::AudioProcessorValueTreeState::SliderAttachment (proc.params(), PleiadicProcessor::macroId (i), *s));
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

PleiadicEditor::~PleiadicEditor() { stopTimer(); }

void PleiadicEditor::syncControls()
{
    const auto& s = proc.core().state();
    modeBox.setSelectedId (s.mode == vc::MorphMode::Constellation ? 2 : 1, juce::dontSendNotification);
    motionBox.setSelectedId (int (s.puck.motion) + 1, juce::dontSendNotification);
    editLabel.setText ("Editing snapshot " + juce::String (s.editNode + 1) + " (shift-click a node to change)", juce::dontSendNotification);
    repaint();
}

// "No silent controls": explain why a knob currently does nothing.
juce::String PleiadicEditor::silentReasonFor (int param)
{
    auto& c = proc.core();
    const auto& ids = proc.getEngine().paramIds();
    const auto& d = ids.d;
    const auto* t = c.readTelemetry();
    auto plain = [&] (int p) { return c.spec (p).toPlain (t->finalNorm[size_t (p)]); };
    auto index = [&] (int p) { return c.spec (p).toIndex (t->finalNorm[size_t (p)]); };
    auto is = [param] (std::initializer_list<int> list) { for (int p : list) if (p == param) return true; return false; };

    for (int i = 0; i < vc::kNumLfos; ++i)
        if (param == c.lfoIdx[size_t (i)].ratio && t->finalNorm[size_t (c.lfoIdx[size_t (i)].gear)] < 0.5f)
            return "Gear link is off for this LFO";
    if (t->finalNorm[size_t (ids.mix)] < 0.001f && param != ids.mix && param != ids.inGain && param != ids.outGain && param >= c.firstPluginParam())
        return "Dry/wet is at 0, so only the original signal is heard";

    const bool map = index (ids.map) == 1;
    const bool events = map || plain (d[dRepeat]) > 0.0f || plain (ids.motion) > 0.0f || index (ids.ghosts) > 0;
    if (! events && is ({ d[dSlice], d[dHold], d[dShrink], d[dDecay], d[dGate], d[dRelease], d[dReverse], d[dScramble], d[dRange],
                         d[dPitch], d[dPitchRange], d[dRampChance], d[dRamp], d[dGrain], d[dGrainSize], d[dSpread], d[dEntropy], ids.scale }))
        return "Repeat chance is 0 and nothing else fires events, so the input passes through";
    if (map && is ({ d[dSlice], d[dScramble], d[dRange] })) return "Buffer map sets the slice and where it is read from (X and Y of the puck)";
    if (map && param == d[dRepeat]) return "Buffer map plays every grid step";
    if (! map && param == ids.mapRange) return "Buffer map is off";
    if (param == d[dRange] && plain (d[dScramble]) <= 0.0f) return "Scramble chance is 0";
    if ((param == d[dPitchRange] || param == ids.scale) && plain (d[dPitch]) <= 0.0f) return "Pitch chance is 0";
    if (param == d[dRamp] && plain (d[dRampChance]) <= 0.0f) return "Ramp chance is 0";
    if (param == d[dGrainSize] && plain (d[dGrain]) <= 0.0f) return "Grains is at 0";
    if (param == d[dRelease] && plain (d[dGate]) >= 0.999f) return "Gate is fully open, so there is no tail to shape";
    if (is ({ d[dShrink], d[dDecay] }) && ! map)
    {
        const double slice = kSliceBeats[juce::jlimit (0, kNumSlices - 1, index (d[dSlice]))];
        const double event = kGridBeats[juce::jlimit (0, kNumGrids - 1, index (d[dGrid]))] * std::max (1.0f, plain (d[dHold]));
        if (slice >= event - 1e-6) return "Each event is a single repeat (slice as long as the event), so nothing repeats";
    }
    if (is ({ ids.ghostDelay, ids.ghostLevel }) && index (ids.ghosts) == 0) return "Ghost pucks are off";
    if (param == ids.pattern && ! t->isPlaying) return "Patterns repeat only while the host plays";
    if (is ({ ids.fltTone, ids.fltRes, ids.fltMode }) && plain (ids.fltBlend) <= 0.001f) return "Filter blend is 0";
    if (is ({ ids.crush, ids.crushMode }) && plain (ids.crushBlend) <= 0.001f) return "Crush blend is 0";
    if (is ({ ids.dlyTime, ids.dlyFb, ids.dlyMode }) && plain (ids.dlyBlend) <= 0.001f) return "Echo blend is 0";
    if (is ({ ids.difSize, ids.difDecay, ids.difMode }) && plain (ids.difBlend) <= 0.001f) return "Diffuse blend is 0";
    return {};
}

void PleiadicEditor::focusOn (int param) { readout.setFocus (param, silentReasonFor (param)); }

void PleiadicEditor::timerCallback()
{
    const auto* t = proc.core().readTelemetry();
    pad.update (*t);
    ghosts.update (*t);
    strip.update();
    buffer.update (*t);
    glitchPage->update (*t); motionPage->update (*t); fxPage->update (*t); gearsPage->update (*t);
    entropyKnob->update (*t);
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

juce::File PleiadicEditor::presetsFolder() const
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Omnico Audio").getChildFile ("PLEIADIC").getChildFile ("Presets");
}

void PleiadicEditor::savePreset()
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

void PleiadicEditor::loadPreset()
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

void PleiadicEditor::paint (juce::Graphics& g)
{
    g.fillAll (ui::Colours::background);
    g.setColour (ui::Colours::text);
    g.setFont (16.0f);
    g.drawText ("PLEIADIC", getLocalBounds().removeFromTop (34).reduced (12, 0), juce::Justification::centredLeft);
}

void PleiadicEditor::resized()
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
    ghosts.setBounds (pad.getBounds());
    r.removeFromLeft (12);
    editLabel.setBounds (r.removeFromTop (20));
    infoLabel.setBounds (r.removeFromBottom (20));

    auto readoutRow = r.removeFromTop (96);
    outGainKnob->setBounds (readoutRow.removeFromRight (80));
    entropyKnob->setBounds (readoutRow.removeFromLeft (90));
    inGainKnob->setBounds (readoutRow.removeFromRight (80));
    readout.setBounds (readoutRow.reduced (0, 2));
    r.removeFromTop (6);
    strip.setBounds (r.removeFromTop (54));
    r.removeFromTop (6);
    buffer.setBounds (r.removeFromTop (96));
    r.removeFromTop (6);
    tabs.setBounds (r);
}

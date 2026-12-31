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
    knobs->setHiddenPrefix ("L" + juce::String (lane + 1) + "." + juce::String (slot + 1));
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

OrrerySound::OrrerySound (OrreryProcessor& p) : grid (p), slotPage (p)
{
    addAndMakeVisible (grid);
    addAndMakeVisible (slotPage);
    grid.onSelect = [this] (int l, int s) { slotPage.select (l, s); };
}

void OrrerySound::resized()
{
    auto r = getLocalBounds();
    grid.setBounds (r.removeFromTop (r.getHeight() * 52 / 100));
    r.removeFromTop (6);
    slotPage.setBounds (r);
}

OrreryEditor::OrreryEditor (OrreryProcessor& p)
    : Shell (p, p, juce::Colour (0xff4fd1c5), juce::Colour (0xffe0a33a)), proc (p), sound (p)
{
    auto& c = proc.core();
    const auto& ids = proc.getEngine().paramIds();
    sound.slotPage.onFocus = [this] (int prm) { focusOn (prm); };

    std::vector<int> lanes;
    for (int l = 0; l < kLanes; ++l) { lanes.push_back (ids.laneLevel[l]); lanes.push_back (ids.lanePan[l]); }
    for (int prm : { ids.routing, ids.masterHp, ids.masterLp, ids.comp }) lanes.push_back (prm);
    lanesPage = std::make_unique<ui::KnobPage> (proc, lanes, 5);
    addLowerTab ("Lanes + master", *lanesPage);

    std::vector<int> pitch { ids.scale, ids.seqLength };
    for (int k = 0; k < 8; ++k) pitch.push_back (ids.seq[k]);
    pitchPage = std::make_unique<ui::KnobPage> (proc, pitch, 5);
    addLowerTab ("Echo pitch", *pitchPage);

    Setup s;
    s.name = "ORRERY";
    s.demoName = "Orbit demo";
    s.loadDemo = [this] { proc.getEngine().loadDemoPatch(); };
    s.mix = ids.mix; s.inGain = ids.inGain; s.outGain = ids.outGain; s.extra = c.gearIdx.scale;
    s.soundShare = 0.56f;
    s.paintBehind = [this] (juce::Graphics& g, juce::Rectangle<float> f, const vc::Telemetry& t) { paintOrbits (g, f, t); };
    start (std::move (s), sound);
}

// One orbit per LFO: the planet's angle is the LFO's live value. Orbits brighten
// when their LFO is linked to the gears.
void OrreryEditor::paintOrbits (juce::Graphics& g, juce::Rectangle<float> field, const vc::Telemetry& t)
{
    const auto& c = proc.core();
    const auto centre = field.getCentre();
    const float reach = juce::jmin (field.getWidth(), field.getHeight()) * 0.48f;
    g.setGradientFill (juce::ColourGradient (ui::Colours::node.withAlpha (0.30f), centre.x, centre.y,
                                             ui::Colours::node.withAlpha (0.0f), centre.x + reach * 0.3f, centre.y, true));
    g.fillEllipse (juce::Rectangle<float> (reach * 0.6f, reach * 0.6f).withCentre (centre));
    for (int i = 0; i < vc::kNumLfos; ++i)
    {
        const float r = reach * (0.34f + 0.22f * float (i));
        const bool linked = t.finalNorm[size_t (c.lfoIdx[size_t (i)].gear)] >= 0.5f;
        const auto col = (i % 2 == 0 ? ui::Colours::accent : ui::Colours::node);
        const float a = juce::MathConstants<float>::twoPi * t.sources[size_t (vc::SrcLfo1 + i)];
        g.setColour (col.withAlpha (linked ? 0.45f : 0.18f));
        g.drawEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (centre), 1.3f);
        const int teeth = 24 + 12 * i;
        for (int k = 0; k < teeth; ++k)
        {
            const float ta = juce::MathConstants<float>::twoPi * float (k) / float (teeth) + a;
            g.drawLine (juce::Line<float> (centre.getPointOnCircumference (r, ta), centre.getPointOnCircumference (r + 5.0f, ta)), 1.0f);
        }
        const auto planet = centre.getPointOnCircumference (r, a);
        g.setColour (col.withAlpha (linked ? 0.9f : 0.4f));
        const float d = 9.0f + 3.0f * float (i);
        g.fillEllipse (juce::Rectangle<float> (d, d).withCentre (planet));
    }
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

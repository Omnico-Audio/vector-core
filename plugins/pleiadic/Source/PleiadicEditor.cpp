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

PleiadicSound::PleiadicSound (PleiadicProcessor& p) : strip (p), buffer (p)
{
    const auto& ids = p.getEngine().paramIds();
    std::vector<int> glitch;
    for (int k : { dGrid, dRepeat, dSlice, dHold, dShrink, dDecay, dGate, dRelease,
                   dReverse, dScramble, dRange, dPitch, dPitchRange, dRampChance, dRamp, dGrain, dGrainSize, dSpread })
        glitch.push_back (ids.d[k]);
    glitch.push_back (ids.scale);
    glitchPage = std::make_unique<ui::KnobPage> (p, glitch, 10);

    std::vector<int> motion { ids.motion, ids.map, ids.mapRange, ids.ghosts, ids.ghostDelay, ids.ghostLevel, ids.seed, ids.pattern, ids.recursion };
    motionPage = std::make_unique<ui::KnobPage> (p, motion, 9);

    std::vector<int> fx { ids.fltTone, ids.fltRes, ids.fltBlend, ids.fltMode, ids.crush, ids.crushBlend, ids.crushMode,
                          ids.dlyTime, ids.dlyFb, ids.dlyBlend, ids.dlyMode, ids.difSize, ids.difDecay, ids.difBlend, ids.difMode };
    fxPage = std::make_unique<ui::KnobPage> (p, fx, 8);

    addAndMakeVisible (strip);
    addAndMakeVisible (buffer);
    tabs.addTab ("Glitch", juce::Colours::transparentBlack, glitchPage.get(), false);
    tabs.addTab ("Motion + ghosts", juce::Colours::transparentBlack, motionPage.get(), false);
    tabs.addTab ("FX", juce::Colours::transparentBlack, fxPage.get(), false);
    tabs.setTabBarDepth (28);
    addAndMakeVisible (tabs);
}

void PleiadicSound::update (const vc::Telemetry& t)
{
    strip.update();
    buffer.update (t);
    for (auto* page : { glitchPage.get(), motionPage.get(), fxPage.get() }) if (page->isVisible()) page->update (t);
}

void PleiadicSound::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (juce::jmax (80, r.getHeight() / 5));
    strip.setBounds (top.removeFromLeft (top.getWidth() / 2 - 4));
    top.removeFromLeft (8);
    buffer.setBounds (top);
    r.removeFromTop (4);
    tabs.setBounds (r);
}

PleiadicEditor::PleiadicEditor (PleiadicProcessor& p)
    : Shell (p, p, juce::Colour (0xff7fb8ff), juce::Colour (0xffc79bff)), proc (p), sound (p)
{
    const auto& ids = proc.getEngine().paramIds();
    for (auto* knobs : { sound.glitchPage.get(), sound.motionPage.get(), sound.fxPage.get() }) hookKnobs (*knobs);

    Setup s;
    s.name = "PLEIADIC";
    s.demoName = "Corners demo";
    s.loadDemo = [this] { proc.getEngine().loadDemoPatch(); };
    s.mix = ids.mix; s.inGain = ids.inGain; s.outGain = ids.outGain; s.extra = ids.d[dEntropy];
    s.soundShare = 0.58f;
    s.paintBehind = [this] (juce::Graphics& g, juce::Rectangle<float> f, const vc::Telemetry& t) { paintStars (g, f, t); };
    s.paintOver   = [this] (juce::Graphics& g, juce::Rectangle<float> f, const vc::Telemetry& t) { paintGhosts (g, f, t); };
    start (std::move (s), sound);
}

// A star cluster. Stars near the puck join up and flare while an event plays;
// entropy scatters them.
void PleiadicEditor::paintStars (juce::Graphics& g, juce::Rectangle<float> field, const vc::Telemetry& t)
{
    const auto& ids = proc.getEngine().paramIds();
    const float entropy = t.finalNorm[size_t (ids.d[dEntropy])], occ = proc.getEngine().activity().occupancy.load();
    const juce::Point<float> puck (field.getX() + t.puckX * field.getWidth(), field.getBottom() - t.puckY * field.getHeight());
    const float reach = juce::jmin (field.getWidth(), field.getHeight()) * 0.30f;
    constexpr int n = 90;
    std::array<juce::Point<float>, size_t (n)> closeStars;
    int numNear = 0;
    juce::Random rnd (7);   // the same sky every frame
    for (int i = 0; i < n; ++i)
    {
        const float x = rnd.nextFloat(), y = rnd.nextFloat(), size = 1.2f + 2.6f * rnd.nextFloat() * rnd.nextFloat();
        const float dx = rnd.nextFloat() - 0.5f, dy = rnd.nextFloat() - 0.5f;
        const juce::Point<float> star (field.getX() + field.getWidth() * juce::jlimit (0.0f, 1.0f, x + 0.12f * dx * entropy),
                                       field.getY() + field.getHeight() * juce::jlimit (0.0f, 1.0f, y + 0.12f * dy * entropy));
        const float closeness = juce::jlimit (0.0f, 1.0f, 1.0f - star.getDistanceFrom (puck) / reach);
        const float flare = size * (1.0f + closeness * (0.8f + 2.0f * occ));
        g.setColour ((i % 5 == 0 ? ui::Colours::node : ui::Colours::accent).withAlpha (0.25f + 0.65f * closeness));
        g.fillEllipse (juce::Rectangle<float> (flare * 2.0f, flare * 2.0f).withCentre (star));
        if (closeness > 0.0f) closeStars[size_t (numNear++)] = star;
    }
    for (int i = 0; i < numNear; ++i)
        for (int k = i + 1; k < numNear; ++k)
        {
            const float d = closeStars[size_t (i)].getDistanceFrom (closeStars[size_t (k)]);
            if (d > reach * 0.62f) continue;
            g.setColour (ui::Colours::accent.withAlpha ((0.16f + 0.3f * occ) * (1.0f - d / (reach * 0.62f))));
            g.drawLine (juce::Line<float> (closeStars[size_t (i)], closeStars[size_t (k)]), 1.1f);
        }
}

// Ghost pucks (where your path was, beats ago) and, in buffer-map mode, the axes.
void PleiadicEditor::paintGhosts (juce::Graphics& g, juce::Rectangle<float> r, const vc::Telemetry& last)
{
    auto& c = proc.core();
    const auto& ids = proc.getEngine().paramIds();
    auto& act = proc.getEngine().activity();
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

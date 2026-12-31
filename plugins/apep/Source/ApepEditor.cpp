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

ApepSound::ApepSound (ApepProcessor& p) : proc (p), grid (p), curveView (p)
{
    addAndMakeVisible (grid);
    addAndMakeVisible (curveView);
    grid.onSelect = [this] (int k) { selectCell (k); };
}

void ApepSound::selectCell (int k)
{
    grid.selected = k;
    std::vector<int> params;
    for (int s = 0; s < kCellSettings; ++s) params.push_back (proc.getEngine().cellParams (k).id[size_t (s)]);
    cellPage = std::make_unique<ui::KnobPage> (proc, params, 8);
    cellPage->setHiddenPrefix ("Cell " + juce::String (k / kPaths + 1) + (k % kPaths == 0 ? "T" : "B"));
    if (onNewPage) onNewPage (*cellPage);
    addAndMakeVisible (*cellPage);
    resized();
}

void ApepSound::update (const vc::Telemetry& t)
{
    grid.update (t);
    curveView.update (t, grid.selected);
    if (cellPage) cellPage->update (t);
}

void ApepSound::resized()
{
    auto r = getLocalBounds();
    auto top = r.removeFromTop (juce::jmax (130, r.getHeight() * 36 / 100));
    curveView.setBounds (top.removeFromRight (top.getWidth() * 2 / 5));
    top.removeFromRight (8);
    grid.setBounds (top);
    r.removeFromTop (6);
    if (cellPage) cellPage->setBounds (r);
}

ApepEditor::ApepEditor (ApepProcessor& p)
    : Shell (p, p, juce::Colour (0xffff6f61), juce::Colour (0xfff2b04a)), proc (p), sound (p)
{
    const auto& ids = proc.getEngine().paramIds();
    sound.onNewPage = [this] (ui::KnobPage& knobs) { hookKnobs (knobs); };
    sound.selectCell (sound.selectedCell());

    std::vector<int> master;
    for (int prm : { ids.gridMode, ids.splitSens, ids.splitLength, ids.monoBelow, ids.tilt, ids.oversample, ids.latencyMode,
                     ids.clipDrive, ids.clipKnee, ids.ceiling, ids.truePeak, ids.matchLoudness, ids.delta }) master.push_back (prm);
    masterPage = std::make_unique<ui::KnobPage> (proc, master, 7);
    addLowerTab ("Master", *masterPage);

    Setup s;
    s.name = "APEP";
    s.demoName = "Coils demo";
    s.loadDemo = [this] { proc.getEngine().loadDemoPatch(); };
    s.mix = ids.mix; s.inGain = ids.inGain; s.outGain = ids.outGain; s.extra = ids.clipDrive;
    s.soundShare = 0.62f;
    s.paintBehind = [this] (juce::Graphics& g, juce::Rectangle<float> f, const vc::Telemetry& t) { paintCoils (g, f, t); };
    start (std::move (s), sound);
}

// Two dust arms coiling out of the puck. More drive winds them tighter, and the
// body cells' morph takes them from smooth to jagged.
void ApepEditor::paintCoils (juce::Graphics& g, juce::Rectangle<float> field, const vc::Telemetry& t)
{
    auto& c = proc.core();
    float drive = 0.0f, morph = 0.0f;
    for (int v = 0; v < kVeins; ++v)
    {
        const auto& p = proc.getEngine().cellParams (cellIndex (v, 1));
        drive += c.spec (p.id[cDrive]).toPlain (t.finalNorm[size_t (p.id[cDrive])]) / (36.0f * float (kVeins));
        morph += t.finalNorm[size_t (p.id[cMorph])] / float (kVeins);
    }
    const juce::Point<float> centre (field.getX() + t.puckX * field.getWidth(), field.getBottom() - t.puckY * field.getHeight());
    const float reach = juce::jmin (field.getWidth(), field.getHeight()) * 0.95f;
    const float turns = 1.6f + 3.2f * juce::jlimit (0.0f, 1.0f, drive);
    const float spin = 0.6f * t.sources[size_t (vc::SrcFollower)];
    constexpr int n = 260;
    for (int layer = 0; layer < 4; ++layer)
        for (int arm = 0; arm < 2; ++arm)
        {
            juce::Path path;
            for (int i = 0; i < n; ++i)
            {
                const float u = float (i) / float (n - 1);
                const float a = juce::MathConstants<float>::pi * float (arm) + juce::MathConstants<float>::twoPi * turns * std::sqrt (u) + spin + 0.13f * float (layer);
                const float saw = std::abs (std::fmod (u * 46.0f, 1.0f) - 0.5f) * 2.0f - 0.5f;
                const float rad = reach * u * (1.0f + 0.10f * morph * saw + 0.035f * float (layer));
                const auto pt = centre.translated (rad * std::cos (a), rad * std::sin (a));
                if (i == 0) path.startNewSubPath (pt); else path.lineTo (pt);
            }
            g.setColour ((arm == 0 ? ui::Colours::accent : ui::Colours::node).withAlpha (0.34f - 0.075f * float (layer)));
            g.strokePath (path, juce::PathStrokeType (1.4f + 2.2f * float (layer)));
        }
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

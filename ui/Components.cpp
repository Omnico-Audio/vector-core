#include "Components.h"

namespace ui
{
    // =====================================================================
    // XYPad
    // =====================================================================

    XYPad::XYPad (Host& p) : proc (p) {}

    juce::Point<float> XYPad::toScreen (float x, float y) const
    {
        const auto r = getLocalBounds().toFloat().reduced (14.0f);
        return { r.getX() + x * r.getWidth(), r.getBottom() - y * r.getHeight() };
    }

    juce::Point<float> XYPad::toField (juce::Point<float> p) const
    {
        const auto r = getLocalBounds().toFloat().reduced (14.0f);
        return { juce::jlimit (0.0f, 1.0f, (p.x - r.getX()) / r.getWidth()),
                 juce::jlimit (0.0f, 1.0f, (r.getBottom() - p.y) / r.getHeight()) };
    }

    int XYPad::nodeAt (juce::Point<float> screen) const
    {
        const auto& s = proc.core().state();
        const int n = s.mode == vc::MorphMode::Corner ? 4 : s.numNodes;
        for (int i = 0; i < n; ++i)
        {
            float x, y; vc::Puck::nodePosition (s, i, x, y);
            if (toScreen (x, y).getDistanceFrom (screen) < 12.0f) return i;
        }
        return -1;
    }

    void XYPad::update (const vc::Telemetry& t)
    {
        last = t;
        trail.push_back ({ t.puckX, t.puckY });
        while (trail.size() > 90) trail.pop_front();
        repaint();
    }

    void XYPad::paint (juce::Graphics& g)
    {
        const auto area = getLocalBounds().toFloat();
        g.setColour (Colours::panel);
        g.fillRoundedRectangle (area, 8.0f);

        const auto r = area.reduced (14.0f);
        if (paintBehind)
        {
            const juce::Graphics::ScopedSaveState save (g);
            g.reduceClipRegion (getLocalBounds());
            paintBehind (g, r, last);
        }
        g.setColour (Colours::grid.withAlpha (paintBehind ? 0.45f : 1.0f));
        for (int i = 0; i <= 8; ++i)
        {
            const float fx = r.getX() + r.getWidth() * float (i) / 8.0f;
            const float fy = r.getY() + r.getHeight() * float (i) / 8.0f;
            g.drawLine (fx, r.getY(), fx, r.getBottom(), 1.0f);
            g.drawLine (r.getX(), fy, r.getRight(), fy, 1.0f);
        }

        const auto& s = proc.core().state();
        const int n = s.mode == vc::MorphMode::Corner ? 4 : s.numNodes;

        // Nodes: glow size follows each snapshot's live weight.
        for (int i = 0; i < n; ++i)
        {
            float x, y; vc::Puck::nodePosition (s, i, x, y);
            const auto c = toScreen (x, y);
            const float w = i < last.numActive ? last.weights[size_t (i)] : 0.0f;
            const float glow = 10.0f + 46.0f * std::sqrt (w);
            g.setColour (Colours::node.withAlpha (0.10f + 0.35f * w));
            g.fillEllipse (juce::Rectangle<float> (glow * 2, glow * 2).withCentre (c));
            g.setColour (i == s.editNode ? Colours::text : Colours::node);
            g.fillEllipse (juce::Rectangle<float> (12, 12).withCentre (c));
            if (i == s.editNode)
            {
                g.setColour (Colours::text);
                g.drawEllipse (juce::Rectangle<float> (20, 20).withCentre (c), 1.5f);
            }
            g.setColour (Colours::dim);
            g.setFont (11.0f);
            g.drawText (juce::String (i + 1), juce::Rectangle<float> (20, 14).withCentre (c.translated (0.0f, c.y < r.getY() + 20.0f ? 16.0f : -16.0f)),
                        juce::Justification::centred);
        }

        // Trail, oldest faintest.
        for (size_t i = 1; i < trail.size(); ++i)
        {
            const float a = float (i) / float (trail.size());
            g.setColour (Colours::accent.withAlpha (a * 0.6f));
            g.drawLine (juce::Line<float> (toScreen (trail[i - 1].x, trail[i - 1].y), toScreen (trail[i].x, trail[i].y)), 2.0f * a + 0.5f);
        }

        // Host anchor (where the user/automation put it) and the moving puck.
        const float hx = proc.params().getRawParameterValue ("x")->load();
        const float hy = proc.params().getRawParameterValue ("y")->load();
        g.setColour (Colours::dim);
        g.drawEllipse (juce::Rectangle<float> (14, 14).withCentre (toScreen (hx, hy)), 1.0f);

        const auto pc = toScreen (last.puckX, last.puckY);
        g.setColour (Colours::accent.withAlpha (0.25f));
        g.fillEllipse (juce::Rectangle<float> (34, 34).withCentre (pc));
        g.setColour (Colours::accent);
        g.fillEllipse (juce::Rectangle<float> (16, 16).withCentre (pc));

        if (paintOver) paintOver (g, r, last);

        if (! showHints) return;
        g.setColour (Colours::dim);
        g.setFont (11.0f);
        g.drawText ("drag: move  |  shift-click node: edit it  |  right-click: snapshot menu"
                        + juce::String (s.mode == vc::MorphMode::Constellation ? "  |  ctrl-drag node: move it" : ""),
                    getLocalBounds().removeFromBottom (14), juce::Justification::centred);
    }

    void XYPad::setHostXY (juce::Point<float> f, bool begin, bool end)
    {
        auto* px = proc.params().getParameter ("x");
        auto* py = proc.params().getParameter ("y");
        if (begin) { px->beginChangeGesture(); py->beginChangeGesture(); }
        px->setValueNotifyingHost (f.x);
        py->setValueNotifyingHost (f.y);
        if (end) { px->endChangeGesture(); py->endChangeGesture(); }
    }

    void XYPad::mouseDown (const juce::MouseEvent& e)
    {
        const int node = nodeAt (e.position);
        if (e.mods.isPopupMenu()) { showNodeMenu (node, toField (e.position)); return; }

        if (node >= 0 && e.mods.isShiftDown())
        {
            const juce::ScopedLock sl (proc.stateLock());
            proc.core().state().editNode = node;
            proc.core().commit();
            if (onEditNodeChanged) onEditNodeChanged();
            return;
        }
        if (node >= 0 && e.mods.isCommandDown() && proc.core().state().mode == vc::MorphMode::Constellation)
        {
            draggingNode = node;
            return;
        }
        draggingPuck = true;
        setHostXY (toField (e.position), true, false);
    }

    void XYPad::mouseDrag (const juce::MouseEvent& e)
    {
        const auto f = toField (e.position);
        if (draggingNode >= 0)
        {
            const juce::ScopedLock sl (proc.stateLock());
            auto& s = proc.core().state();
            s.nodeX[size_t (draggingNode)] = f.x;
            s.nodeY[size_t (draggingNode)] = f.y;
            proc.core().commit();
            repaint();
            return;
        }
        if (draggingPuck) setHostXY (f, false, false);
    }

    void XYPad::mouseUp (const juce::MouseEvent& e)
    {
        if (draggingPuck) setHostXY (toField (e.position), false, true);
        draggingPuck = false;
        draggingNode = -1;
    }

    void XYPad::showNodeMenu (int node, juce::Point<float> field)
    {
        auto& core = proc.core();
        const auto& s = core.state();
        juce::PopupMenu m;
        if (node >= 0)
        {
            m.addSectionHeader ("Snapshot " + juce::String (node + 1));
            m.addItem (1, "Edit this snapshot", true, s.editNode == node);
            m.addItem (2, "Capture the sound at the puck into this snapshot");
            m.addItem (3, "Copy the edited snapshot here", node != s.editNode);
            if (s.mode == vc::MorphMode::Constellation)
                m.addItem (4, "Remove this snapshot", s.numNodes > 1);
        }
        else if (s.mode == vc::MorphMode::Constellation)
        {
            m.addItem (5, "Add a snapshot here (captures the sound at the puck)", s.numNodes < vc::kMaxNodes);
        }
        if (m.getNumItems() == 0) return;

        const auto capture = last;   // copy: telemetry may update before the callback
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this),
            [this, node, field, capture] (int result)
            {
                const juce::ScopedLock sl (proc.stateLock());
                auto& c = proc.core();
                auto& st = c.state();
                auto captureInto = [&] (int dst)
                {
                    for (int p = 0; p < c.numParams(); ++p) st.values[size_t (dst)][size_t (p)] = capture.baseNorm[size_t (p)];
                };
                switch (result)
                {
                    case 1: st.editNode = node; break;
                    case 2: captureInto (node); break;
                    case 3: st.values[size_t (node)] = st.values[size_t (st.editNode)];
                            st.routeDepth[size_t (node)] = st.routeDepth[size_t (st.editNode)]; break;
                    case 4:
                        for (int i = node; i < st.numNodes - 1; ++i)
                        {
                            st.values[size_t (i)] = st.values[size_t (i + 1)];
                            st.routeDepth[size_t (i)] = st.routeDepth[size_t (i + 1)];
                            st.nodeX[size_t (i)] = st.nodeX[size_t (i + 1)];
                            st.nodeY[size_t (i)] = st.nodeY[size_t (i + 1)];
                        }
                        --st.numNodes;
                        st.editNode = juce::jmin (st.editNode, st.numNodes - 1);
                        break;
                    case 5:
                    {
                        const int i = st.numNodes++;
                        st.nodeX[size_t (i)] = field.x; st.nodeY[size_t (i)] = field.y;
                        captureInto (i);
                        st.routeDepth[size_t (i)] = st.routeDepth[size_t (st.editNode)];
                        st.editNode = i;
                        break;
                    }
                    default: return;
                }
                c.commit();
                if (onEditNodeChanged) onEditNodeChanged();
                repaint();
            });
    }

    // =====================================================================
    // Value formatting
    // =====================================================================

    juce::String formatValue (const vc::ParamSpec& spec, float norm)
    {
        const juce::String id (spec.id);
        const float v = spec.toPlain (norm);
        auto hz = [] (float f) { return f >= 1000.0f ? juce::String (f / 1000.0f, 2) + " kHz" : juce::String (f, f < 10.0f ? 2 : 0) + " Hz"; };
        if (id.endsWith (".div")) return vc::kDivisionNames[juce::jlimit (0, vc::kNumDivisions - 1, spec.toIndex (norm))];
        if (id.endsWith (".sync") || id.endsWith (".oneshot") || id.endsWith (".rms") || id.endsWith (".gear")) return v >= 0.5f ? "On" : "Off";
        if (id.endsWith (".ratio")) return vc::kRatioNames[juce::jlimit (0, vc::kNumRatios - 1, spec.toIndex (norm))];
        if (id == "gear.scale") return vc::kGearScaleNames[juce::jlimit (0, vc::kNumGearScales - 1, spec.toIndex (norm))];
        if (id == "gear.div") return vc::kDivisionNames[juce::jlimit (0, vc::kNumDivisions - 1, spec.toIndex (norm))];
        if (id == "scale") return vc::kScaleNames[juce::jlimit (0, vc::kNumScales - 1, spec.toIndex (norm))];
        if (id.startsWith ("seq") && ! id.contains (".")) return (v > 0.0f ? "+" : "") + juce::String (int (std::lround (v))) + " steps";
        if (id == "ftype") { const char* t[] = { "Low-pass", "Band-pass", "High-pass" }; return t[juce::jlimit (0, 2, spec.toIndex (norm))]; }
        if (id.endsWith (".shape")) { const char* t[] = { "Sine", "Triangle", "Saw up", "Saw down", "Square", "Sample and hold", "Smooth random" };
                                      return t[juce::jlimit (0, 6, spec.toIndex (norm))]; }
        if (id == "rand.mode") { const char* t[] = { "Sample and hold", "Smooth", "Drunk" }; return t[juce::jlimit (0, 2, spec.toIndex (norm))]; }
        if (id.contains ("gain")) return (v > 0.0f ? "+" : "") + juce::String (v, 1) + " dB";
        if (id == "cutoff" || id.endsWith (".rate") || id.endsWith (".hp") || id.endsWith (".lp")) return hz (v);
        if (id == "dtime" || id.endsWith (".attack") || id.endsWith (".release")) return juce::String (v, v < 10.0f ? 1 : 0) + " ms";
        if (spec.isDiscrete()) return juce::String (int (std::lround (v)));
        if (std::fabs (spec.minValue) < 1e-9f && spec.maxValue <= 1.0f) return juce::String (int (std::lround (v * 100.0f))) + "%";
        return juce::String (v, 2);
    }

    ParamText Host::describe (int param, float norm)
    {
        const auto& spec = core().spec (param);
        return { spec.name, formatValue (spec, norm), spec.help };
    }

    // =====================================================================
    // ModKnob
    // =====================================================================

    ModKnob::ModKnob (Host& p, int paramIndex) : proc (p), param (paramIndex)
    {
        setRepaintsOnMouseActivity (true);
    }

    float ModKnob::storedValue() const
    {
        const auto& s = proc.core().state();
        if (s.isLocked[size_t (param)]) return s.locked[size_t (param)];
        if (allSnapshots && ! dragging) return base;     // what the morph gives at the puck
        if (allSnapshots) return dragStartValue;         // moved along with the drag
        return s.values[size_t (s.editNode)][size_t (param)];
    }

    void ModKnob::moveAllSnapshots (float delta)
    {
        const juce::ScopedLock sl (proc.stateLock());
        auto& s = proc.core().state();
        for (size_t n = 0; n < s.values.size(); ++n)
            s.values[n][size_t (param)] = juce::jlimit (0.0f, 1.0f, dragStartAll[n] + delta);
        proc.core().commit();
    }

    std::vector<int> ModKnob::routesForParam() const
    {
        std::vector<int> found;
        const auto& s = proc.core().state();
        for (int r = 0; r < vc::kMaxRoutes; ++r)
        {
            const auto& rt = s.routes[size_t (r)];
            if (rt.enabled && rt.target == vc::RouteTarget::Param && rt.destIndex == param) found.push_back (r);
        }
        return found;
    }

    void ModKnob::drawRouteDots (juce::Graphics& g) const
    {
        const auto routes = routesForParam();
        for (int i = 0; i < juce::jmin (5, int (routes.size())); ++i)
        {
            const auto& rt = proc.core().state().routes[size_t (routes[size_t (i)])];
            g.setColour (sourceColour (rt.source));
            g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (routeDot (i)));
        }
        if (dropHover)
        {
            g.setColour (Colours::accent);
            g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (1.5f), 6.0f, 2.0f);
        }
    }

    void ModKnob::itemDropped (const SourceDetails& d)
    {
        dropHover = false;
        const int source = d.description.toString().fromFirstOccurrenceOf (":", false, false).getIntValue();
        const juce::ScopedLock sl (proc.stateLock());
        auto& c = proc.core();
        // Dropping a source twice keeps the route and its depth.
        if (c.findRoute (source, vc::RouteTarget::Param, param) < 0)
            c.addRoute (source, vc::RouteTarget::Param, param, 0.25f, source <= vc::SrcLfo4);
        if (onFocus) onFocus (param);
        repaint();
    }

    int ModKnob::lastRouteForParam() const
    {
        const auto& s = proc.core().state();
        for (int r = vc::kMaxRoutes - 1; r >= 0; --r)
        {
            const auto& rt = s.routes[size_t (r)];
            if (rt.enabled && rt.target == vc::RouteTarget::Param && rt.destIndex == param) return r;
        }
        return -1;
    }

    void ModKnob::update (const vc::Telemetry& t)
    {
        const float newLive = t.finalNorm[size_t (param)], newBase = t.baseNorm[size_t (param)];
        modulated = std::abs (newLive - newBase) > 0.002f;
        if (std::abs (newLive - live) > 0.001f || std::abs (newBase - base) > 0.001f)
        {
            live = newLive; base = newBase;
            repaint();
        }
    }

    void ModKnob::paint (juce::Graphics& g)
    {
        auto area = getLocalBounds().toFloat();
        const auto& s = proc.core().state();
        const bool locked = s.isLocked[size_t (param)] != 0;

        const juce::String silentNote = silentReason ? silentReason() : juce::String();
        if (silentNote.isNotEmpty()) g.beginTransparencyLayer (0.35f);   // "no silent controls": visibly inactive

        // Dial and labels as one block, centred.
        const float side = juce::jmin (area.getWidth(), area.getHeight() - 30.0f);
        area = area.withSizeKeepingCentre (area.getWidth(), side + 30.0f);
        auto labelArea = area.removeFromBottom (30.0f);
        const float size = side - 8.0f;
        const auto c = area.getCentre();
        const float radius = size * 0.5f;
        static constexpr float a0 = juce::MathConstants<float>::pi * 1.25f;
        static constexpr float a1 = juce::MathConstants<float>::pi * 2.75f;
        auto angleOf = [] (float v) { return a0 + (a1 - a0) * juce::jlimit (0.0f, 1.0f, v); };
        auto arc = [&] (float from, float to, float rr, float w, juce::Colour col)
        {
            juce::Path p;
            p.addCentredArc (c.x, c.y, rr, rr, 0.0f, angleOf (juce::jmin (from, to)), angleOf (juce::jmax (from, to)), true);
            g.setColour (col);
            g.strokePath (p, juce::PathStrokeType (w, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        };

        const float stored = storedValue();
        arc (0.0f, 1.0f, radius - 6.0f, 4.0f, Colours::grid);
        arc (0.0f, stored, radius - 6.0f, 4.0f, locked ? Colours::dim : Colours::node);

        // Modulation ranges for this snapshot's routes.
        float ring = radius - 1.0f;
        for (int r = 0; r < vc::kMaxRoutes; ++r)
        {
            const auto& rt = s.routes[size_t (r)];
            if (! rt.enabled || rt.target != vc::RouteTarget::Param || rt.destIndex != param) continue;
            const float d = s.routeDepth[size_t (s.editNode)][size_t (r)];
            const float lo = rt.bipolar ? stored - std::abs (d) : stored + juce::jmin (0.0f, d);
            const float hi = rt.bipolar ? stored + std::abs (d) : stored + juce::jmax (0.0f, d);
            arc (lo, hi, ring, 2.0f, sourceColour (rt.source).withAlpha (0.8f));
            ring += 3.0f;
        }

        // Live value dot: where the parameter really is right now.
        const float la = angleOf (live) - juce::MathConstants<float>::halfPi;
        const juce::Point<float> dot (c.x + (radius - 6.0f) * std::cos (la), c.y + (radius - 6.0f) * std::sin (la));
        g.setColour (modulated ? Colours::accent : Colours::accent.withAlpha (0.6f));
        g.fillEllipse (juce::Rectangle<float> (7.0f, 7.0f).withCentre (dot));

        // Pointer for the stored value.
        const float pa = angleOf (stored) - juce::MathConstants<float>::halfPi;
        g.setColour (Colours::text);
        g.drawLine (c.x, c.y, c.x + (radius - 14.0f) * std::cos (pa), c.y + (radius - 14.0f) * std::sin (pa), 2.0f);

        const auto text = proc.describe (param, live);
        g.setFont (12.0f);
        g.setColour (Colours::text);
        auto name = text.name;
        if (hiddenPrefix.isNotEmpty() && name.startsWith (hiddenPrefix))
        {
            name = name.substring (hiddenPrefix.length()).trimStart();
            name = name.substring (0, 1).toUpperCase() + name.substring (1);
        }
        // Side-panel controls act on every snapshot anyway, so a lock changes nothing there.
        g.drawFittedText (name, labelArea.removeFromTop (15.0f).toNearestInt(), juce::Justification::centred, 1, 0.6f);
        g.setColour (Colours::dim);
        g.drawFittedText (text.value + (locked && ! allSnapshots ? " (locked)" : "") + (s.presetHold[size_t (param)] ? " (held)" : ""),
                          labelArea.toNearestInt(), juce::Justification::centred, 1, 0.6f);
        if (silentNote.isNotEmpty()) g.endTransparencyLayer();
        drawRouteDots (g);
    }

    void ModKnob::mouseDown (const juce::MouseEvent& e)
    {
        if (onFocus) onFocus (param);
        if (e.mods.isPopupMenu()) { showMenu(); return; }
        dragging = false;
        dragStartValue = storedValue();
        dragRoute = e.mods.isAltDown() ? lastRouteForParam() : -1;
        dragAllDepths = false;
        const auto& st = proc.core().state();
        const auto routes = routesForParam();
        for (int i = 0; i < juce::jmin (5, int (routes.size())); ++i)
            if (routeDot (i).getDistanceFrom (e.position) < 6.0f) { dragRoute = routes[size_t (i)]; dragAllDepths = true; }
        for (size_t n = 0; n < dragStartAll.size(); ++n)
            dragStartAll[n] = dragAllDepths ? st.routeDepth[n][size_t (dragRoute)] : st.values[n][size_t (param)];
        dragStartBase = dragStartValue;
        if (dragRoute >= 0)
            dragStartDepth = proc.core().state().routeDepth[size_t (proc.core().state().editNode)][size_t (dragRoute)];
    }

    void ModKnob::mouseDrag (const juce::MouseEvent& e)
    {
        if (e.mods.isPopupMenu()) return;
        const float delta = dragAmount (e) / (e.mods.isShiftDown() ? 800.0f : 200.0f);
        const juce::ScopedLock sl (proc.stateLock());
        auto& c = proc.core();
        if (dragRoute >= 0 && dragAllDepths)       // the route's dot: depth in every snapshot
        {
            for (size_t n = 0; n < dragStartAll.size(); ++n)
                c.state().routeDepth[n][size_t (dragRoute)] = juce::jlimit (-1.0f, 1.0f, dragStartAll[n] + delta);
            c.commit();
        }
        else if (dragRoute >= 0)
            c.setRouteDepth (c.state().editNode, dragRoute, dragStartDepth + delta);   // alt-drag: this snapshot only
        else if (allSnapshots && ! isLocked())
        {
            dragging = true;
            dragStartValue = juce::jlimit (0.0f, 1.0f, dragStartBase + delta);
            moveAllSnapshots (delta);
        }
        else
            c.setValueInEditNode (param, juce::jlimit (0.0f, 1.0f, dragStartValue + delta));
        repaint();
    }

    void ModKnob::mouseUp (const juce::MouseEvent&) { dragRoute = -1; dragging = false; repaint(); }

    void ModKnob::mouseDoubleClick (const juce::MouseEvent&)
    {
        const juce::ScopedLock sl (proc.stateLock());
        const auto& spec = proc.core().spec (param);
        const float def = spec.toNormalized (spec.defaultValue);
        if (allSnapshots && ! isLocked())
        {
            for (auto& node : proc.core().state().values) node[size_t (param)] = def;
            proc.core().commit();
        }
        else proc.core().setValueInEditNode (param, def);
        repaint();
    }

    void ModKnob::showMenu()
    {
        auto& c = proc.core();
        const auto& s = c.state();
        juce::PopupMenu m, sources, curves;
        for (int src = 0; src < vc::kNumSources; ++src)
            sources.addItem (1000 + src, vc::sourceName (src));
        m.addSubMenu ("Modulate with", sources);

        for (int r = 0; r < vc::kMaxRoutes; ++r)
        {
            const auto& rt = s.routes[size_t (r)];
            if (! rt.enabled || rt.target != vc::RouteTarget::Param || rt.destIndex != param) continue;
            juce::PopupMenu routeMenu;
            routeMenu.addItem (3000 + r, "Bipolar", true, rt.bipolar != 0);
            routeMenu.addItem (2000 + r, "Remove");
            juce::PopupMenu depthMods;
            for (int src = 0; src < vc::kNumSources; ++src) depthMods.addItem (100000 + r * 100 + src, vc::sourceName (src));
            routeMenu.addSubMenu ("Modulate this route's depth with", depthMods);
            m.addSubMenu (juce::String ("Route: ") + vc::sourceName (rt.source)
                              + "  (" + juce::String (s.routeDepth[size_t (s.editNode)][size_t (r)], 2) + ")", routeMenu);
        }
        m.addSeparator();
        static const char* curveNames[] = { "Linear", "Ease", "Step", "Early", "Late" };
        for (int i = 0; i < int (vc::MorphCurve::Count); ++i)
            curves.addItem (20 + i, curveNames[i], true, int (s.curve[size_t (param)]) == i);
        m.addSubMenu ("Morph curve", curves);
        m.addItem (10, "Lock (exclude from morphing)", true, s.isLocked[size_t (param)] != 0);
        m.addItem (12, "Hold when loading presets", true, s.presetHold[size_t (param)] != 0);
        m.addItem (11, "Drag a dot: that source's depth. Alt-drag the knob: newest depth, this snapshot only", false);

        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (this), [this] (int res)
        {
            if (res == 0) return;
            const juce::ScopedLock sl (proc.stateLock());
            auto& core = proc.core();
            auto& st = core.state();
            if (res >= 100000)
            {
                const int r = (res - 100000) / 100, src = (res - 100000) % 100;
                const int q = core.addRoute (src, vc::RouteTarget::RouteDepth, r, 0.0f, false);
                if (q >= 0) core.setRouteDepth (st.editNode, q, 0.25f);
            }
            else if (res >= 3000) { st.routes[size_t (res - 3000)].bipolar ^= 1; core.commit(); }
            else if (res >= 2000) core.removeRoute (res - 2000);
            else if (res >= 1000)
            {
                const int r = core.addRoute (res - 1000, vc::RouteTarget::Param, param, 0.0f, true);
                if (r >= 0) core.setRouteDepth (st.editNode, r, 0.25f);   // only this snapshot gets depth
            }
            else if (res >= 20) { st.curve[size_t (param)] = vc::MorphCurve (res - 20); core.commit(); }
            else if (res == 12) core.setPresetHold (param, st.presetHold[size_t (param)] == 0);
            else if (res == 10)
            {
                const bool lock = st.isLocked[size_t (param)] == 0;
                if (lock) st.locked[size_t (param)] = base;   // keep what you hear now
                st.isLocked[size_t (param)] = lock ? 1 : 0;
                core.commit();
            }
            repaint();
        });
    }

    // =====================================================================
    // SourceHandle
    // =====================================================================

    juce::Colour sourceColour (int s)
    {
        if (s == vc::SrcPuckX) return Colours::accent;
        if (s == vc::SrcPuckY) return Colours::node;
        if (s >= vc::SrcMseg1 && s <= vc::SrcMseg4) return Colours::mod;
        if (s <= vc::SrcLfo4) return juce::Colour (0xff7fd36b);
        if (s >= vc::SrcMacro1) return juce::Colour (0xffe8e36a);
        return juce::Colour (0xff6fb4ff);
    }

    void SourceHandle::setSource (int s)
    {
        source = s;
        setTooltip ("Drag onto a knob to modulate it with " + juce::String (vc::sourceName (s)));
        repaint();
    }

    void SourceHandle::paint (juce::Graphics& g)
    {
        const auto c = getLocalBounds().toFloat().getCentre();
        const float r = juce::jmin (8.0f, float (juce::jmin (getWidth(), getHeight())) * 0.5f - 1.0f);
        const auto col = sourceColour (source);
        g.setColour (col.withAlpha (isMouseOverOrDragging() ? 0.55f : 0.2f));
        g.fillEllipse (juce::Rectangle<float> (r * 2, r * 2).withCentre (c));
        g.setColour (col);
        g.drawEllipse (juce::Rectangle<float> (r * 2, r * 2).withCentre (c), 1.2f);
        g.drawLine (c.x - r * 0.5f, c.y, c.x + r * 0.5f, c.y, 1.6f);
        g.drawLine (c.x, c.y - r * 0.5f, c.x, c.y + r * 0.5f, 1.6f);
    }

    void SourceHandle::mouseDrag (const juce::MouseEvent& e)
    {
        if (e.getDistanceFromDragStart() < 3) return;
        if (auto* dnd = juce::DragAndDropContainer::findParentDragContainerFor (this))
            if (! dnd->isDragAndDropActive())
                dnd->startDragging ("src:" + juce::String (source), this);
    }

    // =====================================================================
    // MsegEditor
    // =====================================================================

    MsegEditor::MsegEditor (Host& p) : proc (p)
    {
        for (int i = 0; i < vc::kNumMsegs; ++i) selector.addItem ("MSEG " + juce::String (i + 1), i + 1);
        selector.onChange = [this] { selectMseg (selector.getSelectedId() - 1); };
        addAndMakeVisible (selector);

        randomButton.onClick = [this]
        {
            const juce::ScopedLock sl (proc.stateLock());
            proc.core().randomizeMseg (index, randomSeed++ * 2654435761u, juce::Random::getSystemRandom().nextInt ({ 4, 9 }), 0.6f);
            repaint();
        };
        saveButton.onClick = [this]
        {
            shapesFolder().createDirectory();
            chooser = std::make_unique<juce::FileChooser> ("Save MSEG shape", shapesFolder().getChildFile ("Shape.vcshape"), "*.vcshape");
            chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                                      | juce::FileBrowserComponent::warnAboutOverwriting,
                [this] (const juce::FileChooser& fc)
                {
                    const auto f = fc.getResult();
                    if (f == juce::File()) return;
                    f.withFileExtension ("vcshape").replaceWithText (juce::String (vc::VectorCore::shapeToText (proc.core().state().msegs[size_t (index)])));
                });
        };
        loadButton.onClick = [this]
        {
            shapesFolder().createDirectory();
            chooser = std::make_unique<juce::FileChooser> ("Load MSEG shape", shapesFolder(), "*.vcshape");
            chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                [this] (const juce::FileChooser& fc)
                {
                    const auto f = fc.getResult();
                    if (! f.existsAsFile()) return;
                    vc::MsegShape shape;
                    if (! vc::VectorCore::shapeFromText (f.loadFileAsString().toStdString(), shape)) return;
                    edit ([&shape] (vc::MsegShape& m) { m = shape; });   // the shape only: rate stays as it is
                });
        };
        for (auto* b : { &randomButton, &saveButton, &loadButton }) addAndMakeVisible (b);
        addAndMakeVisible (handle);
        selectMseg (0);
    }

    juce::File MsegEditor::shapesFolder() const
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("VectorCore").getChildFile ("Shapes");
    }

    void MsegEditor::selectMseg (int i)
    {
        index = juce::jlimit (0, vc::kNumMsegs - 1, i);
        selector.setSelectedId (index + 1, juce::dontSendNotification);
        handle.setSource (vc::SrcMseg1 + index);
        humanKnob = std::make_unique<ModKnob> (proc, proc.core().msegIdx[size_t (index)].humanize);
        divKnob   = std::make_unique<ModKnob> (proc, proc.core().msegIdx[size_t (index)].div);
        const int syncParam = proc.core().msegIdx[size_t (index)].sync;
        divKnob->silentReason = [this, syncParam]
        { return proc.core().readTelemetry()->finalNorm[size_t (syncParam)] < 0.5f ? juce::String ("Sync is off: the free Rate is used") : juce::String(); };
        for (auto* k : { humanKnob.get(), divKnob.get() })
        {
            k->setHiddenPrefix ("MSEG " + juce::String (index + 1));
            k->onFocus = [this] (int prm) { if (onKnobFocus) onKnobFocus (prm); };
            addAndMakeVisible (k);
        }
        resized();
        repaint();
    }

    void MsegEditor::resized()
    {
        auto r = getLocalBounds();
        auto top = r.removeFromTop (26);
        handle.setBounds (top.removeFromLeft (22)); top.removeFromLeft (4);
        selector.setBounds (top.removeFromLeft (100)); top.removeFromLeft (6);
        randomButton.setBounds (top.removeFromLeft (70)); top.removeFromLeft (6);
        saveButton.setBounds (top.removeFromLeft (90)); top.removeFromLeft (6);
        loadButton.setBounds (top.removeFromLeft (90));
        auto knobs = r.removeFromRight (150);
        if (humanKnob) humanKnob->setBounds (knobs.removeFromLeft (75));
        if (divKnob) divKnob->setBounds (knobs);
    }

    juce::Rectangle<float> MsegEditor::shapeArea() const
    {
        return getLocalBounds().toFloat().withTrimmedTop (32.0f).withTrimmedRight (156.0f).reduced (6.0f);
    }

    juce::Point<float> MsegEditor::toScreen (const vc::MsegPoint& p) const
    {
        const auto a = shapeArea();
        return { a.getX() + p.x * a.getWidth(), a.getBottom() - p.y * a.getHeight() };
    }

    int MsegEditor::pointAt (juce::Point<float> screen) const
    {
        const auto& m = proc.core().state().msegs[size_t (index)];
        for (int i = 0; i < m.numPoints; ++i)
            if (toScreen (m.points[size_t (i)]).getDistanceFrom (screen) < 8.0f) return i;
        return -1;
    }

    void MsegEditor::edit (std::function<void (vc::MsegShape&)> change)
    {
        const juce::ScopedLock sl (proc.stateLock());
        change (proc.core().state().msegs[size_t (index)]);
        proc.core().commit();
        repaint();
    }

    void MsegEditor::update (const vc::Telemetry& t)
    {
        phase = t.msegPhase[size_t (index)];
        if (humanKnob) humanKnob->update (t);
        if (divKnob) divKnob->update (t);
        repaint (shapeArea().toNearestInt().expanded (2));
    }

    void MsegEditor::paint (juce::Graphics& g)
    {
        const auto a = shapeArea();
        g.setColour (Colours::panel);
        g.fillRoundedRectangle (a.expanded (6.0f), 6.0f);
        g.setColour (Colours::grid);
        for (int i = 1; i < 8; ++i) { const float x = a.getX() + a.getWidth() * float (i) / 8.0f; g.drawVerticalLine (int (x), a.getY(), a.getBottom()); }

        const auto& m = proc.core().state().msegs[size_t (index)];
        juce::Path line, fill;
        const int steps = 200;
        for (int i = 0; i <= steps; ++i)
        {
            const float x = float (i) / steps;
            const juce::Point<float> pt (a.getX() + x * a.getWidth(), a.getBottom() - vc::Mseg::evaluate (m, x) * a.getHeight());
            if (i == 0) { line.startNewSubPath (pt); fill.startNewSubPath (a.getX(), a.getBottom()); }
            line.lineTo (pt); fill.lineTo (pt);
        }
        fill.lineTo (a.getRight(), a.getBottom()); fill.closeSubPath();
        g.setColour (Colours::mod.withAlpha (0.18f)); g.fillPath (fill);
        g.setColour (Colours::mod); g.strokePath (line, juce::PathStrokeType (2.0f));

        for (int i = 0; i < m.numPoints; ++i)
        {
            g.setColour (i == dragPoint ? Colours::text : Colours::mod);
            g.fillEllipse (juce::Rectangle<float> (9.0f, 9.0f).withCentre (toScreen (m.points[size_t (i)])));
        }
        g.setColour (Colours::accent);
        const float px = a.getX() + phase * a.getWidth();
        g.drawLine (px, a.getY(), px, a.getBottom(), 1.5f);

        g.setColour (Colours::dim);
        g.setFont (11.0f);
        const juce::String hint = a.getWidth() > 430.0f ? "click: add point  |  drag: move  |  alt-drag: bend  |  double-click: remove"
                                                       : "click: add  |  alt-drag: bend  |  double-click: remove";
        g.drawFittedText (hint, a.toNearestInt().removeFromTop (14), juce::Justification::centred, 1, 0.8f);
    }

    void MsegEditor::mouseDown (const juce::MouseEvent& e)
    {
        if (! shapeArea().expanded (6.0f).contains (e.position)) return;
        const auto a = shapeArea();
        const float x = juce::jlimit (0.0f, 1.0f, (e.position.x - a.getX()) / a.getWidth());
        const float y = juce::jlimit (0.0f, 1.0f, (a.getBottom() - e.position.y) / a.getHeight());
        const auto& m = proc.core().state().msegs[size_t (index)];

        dragPoint = pointAt (e.position);
        if (dragPoint >= 0) return;

        // Segment under the cursor: the curve stored on its end point bends it.
        int seg = 1;
        while (seg < m.numPoints - 1 && m.points[size_t (seg)].x < x) ++seg;
        if (e.mods.isAltDown()) { dragSegment = seg; dragStartCurve = m.points[size_t (seg)].curve; return; }

        if (m.numPoints >= vc::kMaxMsegPoints) return;
        edit ([seg, x, y] (vc::MsegShape& s)
        {
            for (int i = s.numPoints; i > seg; --i) s.points[size_t (i)] = s.points[size_t (i - 1)];
            s.points[size_t (seg)] = { x, y, 0.0f };
            ++s.numPoints;
        });
        dragPoint = seg;
    }

    void MsegEditor::mouseDrag (const juce::MouseEvent& e)
    {
        const auto a = shapeArea();
        if (dragSegment >= 0)
        {
            const float c = juce::jlimit (-1.0f, 1.0f, dragStartCurve - float (e.getDistanceFromDragStartY()) / 120.0f);
            const int seg = dragSegment;
            edit ([seg, c] (vc::MsegShape& s) { s.points[size_t (seg)].curve = c; });
            return;
        }
        if (dragPoint < 0) return;
        const float x = juce::jlimit (0.0f, 1.0f, (e.position.x - a.getX()) / a.getWidth());
        const float y = juce::jlimit (0.0f, 1.0f, (a.getBottom() - e.position.y) / a.getHeight());
        const int i = dragPoint;
        edit ([i, x, y] (vc::MsegShape& s)
        {
            auto& p = s.points[size_t (i)];
            p.y = y;
            if (i == 0) p.x = 0.0f;                                  // ends stay at the edges
            else if (i == s.numPoints - 1) p.x = 1.0f;
            else p.x = juce::jlimit (s.points[size_t (i - 1)].x, s.points[size_t (i + 1)].x, x);
        });
    }

    void MsegEditor::mouseUp (const juce::MouseEvent&) { dragPoint = dragSegment = -1; repaint(); }

    void MsegEditor::mouseDoubleClick (const juce::MouseEvent& e)
    {
        const int i = pointAt (e.position);
        const auto& m = proc.core().state().msegs[size_t (index)];
        if (i <= 0 || i >= m.numPoints - 1) return;    // the two ends cannot be removed
        edit ([i] (vc::MsegShape& s)
        {
            for (int k = i; k < s.numPoints - 1; ++k) s.points[size_t (k)] = s.points[size_t (k + 1)];
            --s.numPoints;
        });
        dragPoint = -1;
    }

    // =====================================================================
    // ReadoutPanel
    // =====================================================================

    void ReadoutPanel::update (const vc::Telemetry& t)
    {
        if (focus >= 0) live = t.finalNorm[size_t (focus)];
        auto& m = proc.meters();
        const float in = m.inPeak.exchange (0.0f), out = m.outPeak.exchange (0.0f);
        inLevel = juce::jmax (in, inLevel * 0.9f);     // fast attack, ~0.5 s fall at 60 Hz
        outLevel = juce::jmax (out, outLevel * 0.9f);
        if (m.inputClipped.exchange (false)) clipHold = 90;    // 1.5 s
        if (m.limiting.exchange (false)) limitHold = 90;
        if (clipHold > 0) --clipHold;
        if (limitHold > 0) --limitHold;
        repaint();
    }

    void ReadoutPanel::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Colours::panel);
        g.fillRoundedRectangle (r, 6.0f);
        r = r.reduced (10.0f, 6.0f);

        // Meters on the right: input and output, with clip and limit lights.
        auto meters = r.removeFromRight (90.0f);
        auto drawMeter = [&g] (juce::Rectangle<float> m, float level, const char* label, bool lit, const char* light, juce::Colour lightCol)
        {
            g.setColour (Colours::dim); g.setFont (10.0f);
            g.drawText (label, m.removeFromBottom (12.0f), juce::Justification::centred);
            auto lamp = m.removeFromTop (12.0f);
            g.setColour (lit ? lightCol : Colours::grid);
            g.drawText (light, lamp, juce::Justification::centred);
            m = m.reduced (8.0f, 2.0f);
            g.setColour (Colours::grid); g.fillRect (m);
            const float db = 20.0f * std::log10 (juce::jmax (level, 1.0e-5f));
            const float h = juce::jlimit (0.0f, 1.0f, (db + 48.0f) / 48.0f);   // -48..0 dBFS
            g.setColour (level > 0.97f ? juce::Colours::red : Colours::accent);
            g.fillRect (m.withTop (m.getBottom() - h * m.getHeight()));
        };
        drawMeter (meters.removeFromLeft (45.0f), inLevel, "IN", clipHold > 0, "CLIP", juce::Colours::red);
        drawMeter (meters, outLevel, "OUT", limitHold > 0, "LIMIT", juce::Colours::orange);

        if (focus < 0)
        {
            g.setColour (Colours::dim); g.setFont (13.0f);
            g.drawText (helpMode ? "Help is on: hover any control" : "Hover or touch a control", r, juce::Justification::centredLeft);
            return;
        }
        const auto text = proc.describe (focus, live);
        g.setColour (Colours::dim); g.setFont (12.0f);
        g.drawText (text.name, r.removeFromTop (16.0f), juce::Justification::centredLeft);
        g.setColour (Colours::text); g.setFont (26.0f);
        g.drawText (text.value, r.removeFromTop (32.0f), juce::Justification::centredLeft);
        g.setFont (12.0f);
        if (silent.isNotEmpty())
        {
            g.setColour (juce::Colours::orange);
            g.drawFittedText ("Inactive: " + silent, r.removeFromTop (30.0f).toNearestInt(), juce::Justification::topLeft, 2);
        }
        if (helpMode)
        {
            g.setColour (Colours::dim);
            g.drawFittedText (text.help, r.toNearestInt(), juce::Justification::topLeft, 3);
        }
    }

    // =====================================================================
    // PathRecorder
    // =====================================================================

    bool PathRecorder::update (const vc::Telemetry& t)
    {
        if (! armed) return false;
        const double beats = juce::jmax (1.0f, host.core().state().puck.pathBeats);
        if (! recording)
        {
            if (! t.isPlaying) return false;
            recording = true; startPpq = t.ppq;
        }
        phases.push_back (std::fmod (t.ppq / beats, 1.0));
        points.push_back ({ host.params().getRawParameterValue ("x")->load(), host.params().getRawParameterValue ("y")->load() });
        if (t.ppq - startPpq < beats && t.isPlaying) return false;

        // Resample onto an even grid over one loop, locked to the host.
        const int n = 256;
        const juce::ScopedLock sl (host.stateLock());
        auto& st = host.core().state();
        for (int i = 0; i < n; ++i)
        {
            const double ph = double (i) / n;
            size_t best = 0; double bestD = 2.0;
            for (size_t k = 0; k < phases.size(); ++k)
            {
                double d = std::abs (phases[k] - ph); d = juce::jmin (d, 1.0 - d);
                if (d < bestD) { bestD = d; best = k; }
            }
            st.puck.pathX[size_t (i)] = points[best].x;
            st.puck.pathY[size_t (i)] = points[best].y;
        }
        st.puck.pathLength = n;
        st.puck.pathBeats = float (beats);
        st.puck.motion = vc::PuckMotion::PathPlay;
        host.core().commit();
        arm (false);
        return true;
    }

    // =====================================================================
    // KnobPage
    // =====================================================================

    KnobPage::KnobPage (Host& h, const std::vector<int>& params, int columns) : cols (juce::jmax (1, columns))
    {
        for (int p : params)
        {
            auto* k = knobs.add (new ModKnob (h, p));
            k->onFocus = [this] (int prm) { if (onFocus) onFocus (prm); };
            addAndMakeVisible (k);
        }
    }

    void KnobPage::resized()
    {
        const int n = knobs.size();
        if (n == 0) return;
        const int rows = (n + cols - 1) / cols;
        const int w = getWidth() / cols, h = juce::jmin (130, getHeight() / rows);
        for (int i = 0; i < n; ++i) knobs[i]->setBounds ((i % cols) * w, (i / cols) * h, w, h);
    }

    ModKnob* KnobPage::knobFor (int param) const
    {
        for (auto* k : knobs) if (k->paramIndex() == param) return k;
        return nullptr;
    }

    // =====================================================================
    // SourceMeter
    // =====================================================================

    void SourceMeter::paint (juce::Graphics& g)
    {
        auto r = getLocalBounds().toFloat();
        g.setColour (Colours::dim);
        g.setFont (11.0f);
        g.drawText (vc::sourceName (source), r.removeFromLeft (70.0f), juce::Justification::centredLeft);
        r = r.reduced (0.0f, 4.0f);
        g.setColour (Colours::grid);
        g.fillRoundedRectangle (r, 2.0f);
        g.setColour (Colours::mod);
        g.fillRoundedRectangle (r.withWidth (r.getWidth() * juce::jlimit (0.0f, 1.0f, value)), 2.0f);
    }
}

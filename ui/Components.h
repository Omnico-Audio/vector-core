#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_audio_processors/juce_audio_processors.h>
#include "vc/VectorCore.h"
#include "vcdsp/TestDsp.h"
#include <deque>
#include <functional>

namespace ui
{
    struct ParamText { juce::String name, value, help; };

    // What the shared components need from a plugin. Every Vector Core plugin's
    // processor implements this, so the XY pad, knobs, MSEG editor and readout
    // work unchanged in each plugin.
    class Host
    {
    public:
        virtual ~Host() = default;
        virtual vc::VectorCore& core() = 0;
        virtual juce::CriticalSection& stateLock() = 0;          // guards edits to core().state()
        virtual juce::AudioProcessorValueTreeState& params() = 0; // must hold "x" and "y"
        virtual vcdsp::Meters& meters() = 0;
        // Name, value text and help for a parameter. Plugins override this where a
        // parameter's meaning depends on context (e.g. ORRERY's slot settings).
        virtual ParamText describe (int param, float norm);
    };

    struct Colours
    {
        static inline const juce::Colour background { 0xff101216 };
        static inline const juce::Colour panel      { 0xff181b21 };
        static inline const juce::Colour grid       { 0xff262a33 };
        static inline const juce::Colour text       { 0xffd8dde6 };
        static inline const juce::Colour dim        { 0xff7c8494 };
        // Each plugin sets its own pair in its editor (one plugin per binary).
        static inline juce::Colour accent           { 0xff4fd1c5 };   // puck, live values, Puck X
        static inline juce::Colour node             { 0xffe0a33a };   // snapshots, Puck Y
        static inline const juce::Colour mod        { 0xffb07cf0 };   // modulation
    };

    // The XY morph field: draws nodes with live weight glows, the puck and its
    // trail; dragging moves the host X/Y parameters (so automation records it).
    class XYPad : public juce::Component
    {
    public:
        explicit XYPad (Host& p);

        void update (const vc::Telemetry& t);   // called by the editor's timer
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

        std::function<void()> onEditNodeChanged;
        bool isDragging() const noexcept { return draggingPuck; }

        // A plugin's own artwork: behind the snapshots, and over everything.
        using Painter = std::function<void (juce::Graphics&, juce::Rectangle<float> field, const vc::Telemetry&)>;
        Painter paintBehind, paintOver;
        void setShowHints (bool on) { showHints = on; repaint(); }

    private:
        bool showHints = true;
        juce::Point<float> toScreen (float x, float y) const;
        juce::Point<float> toField (juce::Point<float> p) const;
        int nodeAt (juce::Point<float> screen) const;
        void setHostXY (juce::Point<float> field, bool begin, bool end);
        void showNodeMenu (int node, juce::Point<float> field);

        Host& proc;
        vc::Telemetry last;
        std::deque<juce::Point<float>> trail;
        bool draggingPuck = false;
        int draggingNode = -1;
    };

    // Readable value text for any parameter (units, division names, shape names).
    juce::String formatValue (const vc::ParamSpec& spec, float norm);

    // A knob for one morphable parameter. The knob position is the value stored
    // in the snapshot being edited; the outer ring shows the live (morphed and
    // modulated) value, so modulated knobs visibly move.
    //
    // Drop a source handle on it to modulate it. Each route shows as a dot at the
    // top right: drag the dot for depth (all snapshots), alt-drag the knob for the
    // newest route's depth in the edited snapshot only.
    class ModKnob : public juce::Component, public juce::DragAndDropTarget
    {
    public:
        ModKnob (Host& p, int paramIndex);

        void update (const vc::Telemetry& t);
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseEnter (const juce::MouseEvent&) override { if (onFocus) onFocus (param); }

        int paramIndex() const noexcept { return param; }
        float liveValue() const noexcept { return live; }

        // Called when the knob is hovered or touched (drives the readout panel).
        std::function<void (int)> onFocus;
        // "No silent controls": returns why this knob currently does nothing, or empty.
        std::function<juce::String()> silentReason;
        // Side-panel controls move every snapshot together, so they act the same
        // wherever the puck is. Differences between snapshots are kept.
        void setAllSnapshots (bool on) { allSnapshots = on; }
        // Leaves this off the front of the name, where the page already says it.
        void setHiddenPrefix (juce::String prefix) { hiddenPrefix = std::move (prefix); repaint(); }

        bool isInterestedInDragSource (const SourceDetails& d) override { return d.description.toString().startsWith ("src:"); }
        void itemDragEnter (const SourceDetails&) override { dropHover = true; repaint(); }
        void itemDragExit (const SourceDetails&) override  { dropHover = false; repaint(); }
        void itemDropped (const SourceDetails&) override;

    protected:
        virtual float dragAmount (const juce::MouseEvent& e) const { return -float (e.getDistanceFromDragStartY()); }
        std::vector<int> routesForParam() const;
        juce::Point<float> routeDot (int slot) const { return { float (getWidth()) - 7.0f, 7.0f + 11.0f * float (slot) }; }
        void drawRouteDots (juce::Graphics&) const;
        bool isLocked() const { return proc.core().state().isLocked[size_t (param)] != 0; }
        void moveAllSnapshots (float delta);
        float storedValue() const;
        void showMenu();
        int  lastRouteForParam() const;

        Host& proc;
        int param;
        float live = 0.0f, base = 0.0f;
        float dragStartValue = 0.0f, dragStartBase = 0.0f, dragStartDepth = 0.0f;
        int dragRoute = -1;
        bool modulated = false, allSnapshots = false, dropHover = false, dragging = false, dragAllDepths = false;
        std::array<float, vc::kMaxNodes> dragStartAll {};
        juce::String hiddenPrefix;
    };

    juce::Colour sourceColour (int sourceId);

    // A "+" that is dragged onto a knob to modulate it with this source.
    class SourceHandle : public juce::Component, public juce::SettableTooltipClient
    {
    public:
        explicit SourceHandle (int sourceId) { setSource (sourceId); setMouseCursor (juce::MouseCursor::DraggingHandCursor); setRepaintsOnMouseActivity (true); }
        void setSource (int sourceId);
        void paint (juce::Graphics&) override;
        void mouseDrag (const juce::MouseEvent&) override;
    private:
        int source = 0;
    };

    // Shape editor for one MSEG: click to add a point, drag to move it,
    // alt-drag a segment to bend it, double-click a point to remove it.
    class MsegEditor : public juce::Component
    {
    public:
        explicit MsegEditor (Host& p);
        void update (const vc::Telemetry& t);
        void paint (juce::Graphics&) override;
        void resized() override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;

        std::function<void (int)> onKnobFocus;

    private:
        void selectMseg (int index);
        juce::Rectangle<float> shapeArea() const;
        juce::Point<float> toScreen (const vc::MsegPoint& p) const;
        int pointAt (juce::Point<float> screen) const;
        void edit (std::function<void (vc::MsegShape&)> change);
        juce::File shapesFolder() const;

        Host& proc;
        int index = 0;
        float phase = 0.0f;
        int dragPoint = -1, dragSegment = -1;
        float dragStartCurve = 0.0f;
        juce::ComboBox selector;
        juce::TextButton randomButton { "Random" }, saveButton { "Save shape" }, loadButton { "Load shape" };
        SourceHandle handle { vc::SrcMseg1 };
        std::unique_ptr<ModKnob> humanKnob, divKnob;
        std::unique_ptr<juce::FileChooser> chooser;
        uint32_t randomSeed = 1;
    };

    // Large readout of the control being touched or hovered, its help text in
    // help mode, and the input/output meters with clip and limit indicators.
    class ReadoutPanel : public juce::Component
    {
    public:
        explicit ReadoutPanel (Host& p) : proc (p) {}
        int focused() const noexcept { return focus; }
        void setFocus (int paramIndex, juce::String silentNote) { focus = paramIndex; silent = std::move (silentNote); repaint(); }
        void setHelpMode (bool on) { helpMode = on; repaint(); }
        void update (const vc::Telemetry& t);
        void paint (juce::Graphics&) override;
    private:
        Host& proc;
        int focus = -1;
        juce::String silent;
        bool helpMode = false;
        float live = 0.0f, inLevel = 0.0f, outLevel = 0.0f;
        int clipHold = 0, limitHold = 0;
    };

    // Records the host X/Y (what the user drags) over pathBeats while the
    // transport plays, then hands the path to the core and switches to playback.
    class PathRecorder
    {
    public:
        explicit PathRecorder (Host& h) : host (h) {}
        void arm (bool on) { armed = on; recording = false; points.clear(); phases.clear(); }
        bool isArmed() const noexcept { return armed; }
        // Call from the editor timer. Returns true when a path was just stored.
        bool update (const vc::Telemetry& t);
    private:
        Host& host;
        bool armed = false, recording = false;
        double startPpq = 0.0;
        std::vector<juce::Point<float>> points;
        std::vector<double> phases;
    };

    // A grid of ModKnobs for a list of parameters (used for tabbed pages).
    class KnobPage : public juce::Component
    {
    public:
        KnobPage (Host& h, const std::vector<int>& params, int columns);
        void update (const vc::Telemetry& t) { for (auto* k : knobs) k->update (t); }
        void resized() override;
        void setHiddenPrefix (const juce::String& prefix) { for (auto* k : knobs) k->setHiddenPrefix (prefix); }
        ModKnob* knobFor (int param) const;
        std::function<void (int)> onFocus;
        juce::OwnedArray<ModKnob> knobs;
    private:
        int cols;
    };

    // Small horizontal meter for a modulation source.
    class SourceMeter : public juce::Component
    {
    public:
        explicit SourceMeter (int sourceId) : source (sourceId) {}
        void update (const vc::Telemetry& t) { value = t.sources[size_t (source)]; repaint(); }
        void paint (juce::Graphics&) override;
    private:
        int source; float value = 0.0f;
    };
}

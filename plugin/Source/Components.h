#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "vc/VectorCore.h"
#include <deque>
#include <functional>

class VectorTestProcessor;

namespace ui
{
    struct Colours
    {
        static inline const juce::Colour background { 0xff101216 };
        static inline const juce::Colour panel      { 0xff181b21 };
        static inline const juce::Colour grid       { 0xff262a33 };
        static inline const juce::Colour text       { 0xffd8dde6 };
        static inline const juce::Colour dim        { 0xff7c8494 };
        static inline const juce::Colour accent     { 0xff4fd1c5 };   // puck, live values
        static inline const juce::Colour node       { 0xffe0a33a };   // snapshots
        static inline const juce::Colour mod        { 0xffb07cf0 };   // modulation
    };

    // The XY morph field: draws nodes with live weight glows, the puck and its
    // trail; dragging moves the host X/Y parameters (so automation records it).
    class XYPad : public juce::Component
    {
    public:
        explicit XYPad (VectorTestProcessor& p);

        void update (const vc::Telemetry& t);   // called by the editor's timer
        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

        std::function<void()> onEditNodeChanged;
        bool isDragging() const noexcept { return draggingPuck; }

    private:
        juce::Point<float> toScreen (float x, float y) const;
        juce::Point<float> toField (juce::Point<float> p) const;
        int nodeAt (juce::Point<float> screen) const;
        void setHostXY (juce::Point<float> field, bool begin, bool end);
        void showNodeMenu (int node, juce::Point<float> field);

        VectorTestProcessor& proc;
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
    class ModKnob : public juce::Component
    {
    public:
        ModKnob (VectorTestProcessor& p, int paramIndex);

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

    private:
        float storedValue() const;
        void showMenu();
        int  lastRouteForParam() const;

        VectorTestProcessor& proc;
        int param;
        float live = 0.0f, base = 0.0f;
        float dragStartValue = 0.0f, dragStartDepth = 0.0f;
        int dragRoute = -1;
        bool modulated = false;
    };

    // Shape editor for one MSEG: click to add a point, drag to move it,
    // alt-drag a segment to bend it, double-click a point to remove it.
    class MsegEditor : public juce::Component
    {
    public:
        explicit MsegEditor (VectorTestProcessor& p);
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

        VectorTestProcessor& proc;
        int index = 0;
        float phase = 0.0f;
        int dragPoint = -1, dragSegment = -1;
        float dragStartCurve = 0.0f;
        juce::ComboBox selector;
        juce::TextButton randomButton { "Random" }, saveButton { "Save shape" }, loadButton { "Load shape" };
        std::unique_ptr<ModKnob> humanKnob, divKnob;
        std::unique_ptr<juce::FileChooser> chooser;
        uint32_t randomSeed = 1;
    };

    // Large readout of the control being touched or hovered, its help text in
    // help mode, and the input/output meters with clip and limit indicators.
    class ReadoutPanel : public juce::Component
    {
    public:
        explicit ReadoutPanel (VectorTestProcessor& p) : proc (p) {}
        void setFocus (int paramIndex, juce::String silentNote) { focus = paramIndex; silent = std::move (silentNote); repaint(); }
        void setHelpMode (bool on) { helpMode = on; repaint(); }
        void update (const vc::Telemetry& t);
        void paint (juce::Graphics&) override;
    private:
        VectorTestProcessor& proc;
        int focus = -1;
        juce::String silent;
        bool helpMode = false;
        float live = 0.0f, inLevel = 0.0f, outLevel = 0.0f;
        int clipHold = 0, limitHold = 0;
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

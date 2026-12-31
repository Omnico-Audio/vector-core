// Opens a plugin's real editor without a DAW, plays audio through it, saves a
// picture of each page and checks the page switch, drag-to-assign, the side
// panel and presets. Built once per plugin (VC_BUILD_UI_CHECK).
//
// Usage: <plugin>_ui_check <output folder> [width height]
#include <juce_audio_processors/juce_audio_processors.h>
#include "Shell.h"
#include <iostream>

// createPluginFilter() comes from the plugin; JUCE declares it.

static int failures = 0;
static void check (bool ok, const char* what) { std::cout << (ok ? "ok    " : "FAIL  ") << what << "\n"; if (! ok) ++failures; }

template <typename T> static void findAll (juce::Component& c, std::vector<T*>& out)
{
    for (auto* child : c.getChildren())
    {
        if (auto* t = dynamic_cast<T*> (child)) out.push_back (t);
        findAll (*child, out);
    }
}

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    const juce::File out = juce::File::getCurrentWorkingDirectory().getChildFile (argc > 1 ? argv[1] : "ui");
    out.createDirectory();
    std::unique_ptr<juce::AudioProcessor> proc (createPluginFilter());
    auto& host = dynamic_cast<ui::Host&> (*proc);
    proc->enableAllBuses();
    proc->prepareToPlay (48000.0, 512);
    juce::AudioBuffer<float> buf (juce::jmax (proc->getTotalNumInputChannels(), proc->getTotalNumOutputChannels()), 512);
    juce::Random rnd (1);
    double phase = 0.0;
    int pos = 0;
    auto run = [&] (double seconds)     // audio and the editor's timer together
    {
        for (int b = 0; b < int (seconds * 48000.0 / 512.0); ++b)
        {
            for (int i = 0; i < 512; ++i, ++pos)
            {
                phase += 110.0 / 48000.0;
                const float env = std::exp (-float (pos % 24000) / 5000.0f);
                const float v = env * (0.4f * float (std::sin (juce::MathConstants<double>::twoPi * phase)) + 0.1f * (rnd.nextFloat() - 0.5f));
                for (int ch = 0; ch < buf.getNumChannels(); ++ch) buf.setSample (ch, i, v);
            }
            juce::MidiBuffer midi;
            proc->processBlock (buf, midi);
            if (b % 8 == 0) juce::MessageManager::getInstance()->runDispatchLoopUntil (18);
        }
    };
    std::unique_ptr<juce::AudioProcessorEditor> ed (proc->createEditor());
    auto* shell = dynamic_cast<ui::Shell*> (ed.get());
    if (shell == nullptr) { std::cout << "FAIL  no shell\n"; return 1; }
    if (argc > 3) ed->setSize (std::atoi (argv[2]), std::atoi (argv[3]));
    ed->setVisible (true);
    // Not on the desktop, so isShowing() is always false: walk up instead.
    auto showing = [&ed] (juce::Component* c)
    {
        for (; c != ed.get(); c = c->getParentComponent()) if (c == nullptr || ! c->isVisible()) return false;
        return true;
    };
    auto shot = [&] (const juce::String& name)
    {
        const auto image = ed->createComponentSnapshot (ed->getLocalBounds());
        const auto f = out.getChildFile (proc->getName() + "-" + name + ".png");
        f.deleteFile();
        juce::FileOutputStream stream (f);
        juce::PNGImageFormat().writeImageToStream (image, stream);
    };
    auto pads = [&] { std::vector<ui::XYPad*> p; findAll (*ed, p); return p; };

    // Every plugin has to do something as soon as it is loaded: with the puck
    // off centre, the output must differ from the input.
    host.params().getParameter ("x")->setValueNotifyingHost (0.85f);
    host.params().getParameter ("y")->setValueNotifyingHost (0.7f);
    run (1.5);
    double wet = 0.0, dry = 0.0;
    for (int b = 0; b < 200; ++b)
    {
        for (int i = 0; i < 512; ++i, ++pos)
        {
            phase += 110.0 / 48000.0;
            const float v = 0.4f * std::exp (-float (pos % 24000) / 5000.0f) * float (std::sin (juce::MathConstants<double>::twoPi * phase));
            for (int ch = 0; ch < buf.getNumChannels(); ++ch) buf.setSample (ch, i, v);
        }
        juce::AudioBuffer<float> in (buf);
        juce::MidiBuffer midi;
        proc->processBlock (buf, midi);
        if (proc->getLatencySamples() == 0)      // sample-aligned comparison
            for (int i = 0; i < 512; ++i) { const double e = buf.getSample (0, i) - in.getSample (0, i); wet += e * e; dry += double (in.getSample (0, i)) * in.getSample (0, i); }
    }
    if (proc->getLatencySamples() == 0) check (wet > 0.01 * dry, "changes the sound as loaded");
    check (showing (pads()[0]), "opens on the front page");
    shot ("front");

    shell->showPage (1);
    run (1.0);
    check (! showing (pads()[0]), "back page hides the large field");
    shot ("back");
    std::vector<juce::TabbedComponent*> tabs; findAll (*ed, tabs);
    for (auto* t : tabs)
        for (int i = 1; i < t->getNumTabs(); ++i) { t->setCurrentTabIndex (i); run (0.15); shot ("tab-" + t->getTabNames()[i].retainCharacters ("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz")); }
    for (auto* t : tabs) t->setCurrentTabIndex (0);
    run (0.1);

    // Every visible knob must have room for its dial and labels.
    std::vector<ui::ModKnob*> knobs; findAll (*ed, knobs);
    bool roomy = true;
    for (auto* k : knobs)
        if (showing (k) && dynamic_cast<ui::ModSlider*> (k) == nullptr) roomy = roomy && k->getWidth() >= 54 && k->getHeight() >= 62;
    check (roomy, "knobs are large enough to read and drag");

    // Drop Puck X on a knob: one route, depth in every snapshot, kept when dropped again.
    auto& core = host.core();
    ui::ModKnob* target = nullptr;
    for (auto* k : knobs) if (showing (k) && core.findRoute (vc::SrcPuckX, vc::RouteTarget::Param, k->paramIndex()) < 0) { target = k; break; }
    check (target != nullptr, "a knob to assign to");
    if (target != nullptr)
    {
        juce::DragAndDropTarget::SourceDetails d ("src:" + juce::String (int (vc::SrcPuckX)), target, {});
        check (target->isInterestedInDragSource (d), "knob accepts a source handle");
        target->itemDropped (d);
        const int r = core.findRoute (vc::SrcPuckX, vc::RouteTarget::Param, target->paramIndex());
        check (r >= 0 && std::abs (core.state().routeDepth[3][size_t (r)] - 0.25f) < 1e-6f, "drop adds a route in every snapshot");
        core.setRouteDepth (0, r, 0.6f);
        target->itemDropped (d);
        check (std::abs (core.state().routeDepth[0][size_t (r)] - 0.6f) < 1e-6f, "dropping again keeps the depth");
    }

    // Side panel: dry/wet moves in every snapshot, and a hold survives a preset change.
    std::vector<ui::ModSlider*> sliders; findAll (*ed, sliders);
    const int mix = sliders[0]->paramIndex();
    auto src = juce::Desktop::getInstance().getMainMouseSource();
    auto event = [&] (juce::Point<float> p, juce::Point<float> down)
    { return juce::MouseEvent (src, p, juce::ModifierKeys::leftButtonModifier, 0, 0, 0, 0, 0, sliders[0], sliders[0], juce::Time(), down, juce::Time(), 1, true); };
    const juce::Point<float> from (150.0f, 25.0f), to (90.0f, 25.0f);
    const auto before = core.state().values;
    sliders[0]->mouseDown (event (from, from));
    sliders[0]->mouseDrag (event (to, from));
    sliders[0]->mouseUp (event (to, from));
    bool all = true;
    for (size_t n = 0; n < 4; ++n) all = all && (core.state().isLocked[size_t (mix)] || core.state().values[n][size_t (mix)] < before[n][size_t (mix)] - 0.05f);
    check (all, "dry/wet moves every snapshot");
    run (0.1);
    const float held = core.readTelemetry()->baseNorm[size_t (mix)];
    core.setPresetHold (mix, true);
    std::vector<juce::TextButton*> buttons; findAll (*ed, buttons);
    for (auto* b : buttons) if (b->getButtonText() == ">") b->onClick();
    run (0.1);
    check (std::abs (core.readTelemetry()->baseNorm[size_t (mix)] - held) < 0.02f, "held dry/wet survives a preset change");
    const auto name = host.params().state.getProperty ("presetName").toString();
    check (name.endsWith ("demo"), "next preset loads the demo first");

    // The page and preset name come back with the project.
    juce::MemoryBlock state;
    proc->getStateInformation (state);
    ed.reset();
    std::unique_ptr<juce::AudioProcessor> second (createPluginFilter());
    second->setStateInformation (state.getData(), int (state.getSize()));
    auto& p2 = dynamic_cast<ui::Host&> (*second).params().state;
    check (int (p2.getProperty ("uiPage")) == 1 && p2.getProperty ("presetName").toString() == name, "page and preset name are saved with the project");
    std::unique_ptr<juce::AudioProcessorEditor> ed2 (second->createEditor());
    std::vector<ui::XYPad*> p; findAll (*ed2, p);
    check (! p[0]->isVisible(), "editor reopens on the same page");
    ed2.reset();
    std::cout << (failures == 0 ? "all UI checks passed\n" : "UI checks FAILED\n");
    return failures == 0 ? 0 : 1;
}

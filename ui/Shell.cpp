#include "Shell.h"

namespace ui
{
    static constexpr int kSideWidth = 270, kNavWidth = 44, kTicksPerSecond = 60;

    // =====================================================================
    // LookAndFeel
    // =====================================================================

    LookAndFeel::LookAndFeel()
        : juce::LookAndFeel_V4 (ColourScheme { Colours::background, Colours::panel, Colours::panel, Colours::grid.brighter (0.15f),
                                               Colours::text, Colours::grid, Colours::text, Colours::accent.darker (0.6f), Colours::text })
    {
        setColour (juce::TabbedComponent::backgroundColourId, juce::Colours::transparentBlack);
        setColour (juce::TabbedComponent::outlineColourId, juce::Colours::transparentBlack);
        setColour (juce::TabbedButtonBar::tabOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::TabbedButtonBar::frontOutlineColourId, juce::Colours::transparentBlack);
        setColour (juce::TextButton::buttonOnColourId, Colours::accent.darker (0.4f));
        setColour (juce::Slider::trackColourId, sourceColour (vc::SrcMacro1));
        setColour (juce::Slider::backgroundColourId, Colours::grid);
        setColour (juce::Slider::thumbColourId, Colours::text);
    }

    int LookAndFeel::getTabButtonBestWidth (juce::TabBarButton& b, int)
    {
        return int (juce::GlyphArrangement::getStringWidth (juce::Font (juce::FontOptions (13.0f)), b.getButtonText())) + 22;
    }

    void LookAndFeel::drawTabButton (juce::TabBarButton& b, juce::Graphics& g, bool over, bool)
    {
        const auto r = b.getActiveArea().toFloat();
        const bool front = b.isFrontTab();
        g.setColour (front ? Colours::text : (over ? Colours::text.withAlpha (0.8f) : Colours::dim));
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (b.getButtonText(), r, juce::Justification::centred);
        if (front) { g.setColour (Colours::accent); g.fillRect (r.withTop (r.getBottom() - 2.0f).reduced (8.0f, 0.0f)); }
    }

    // =====================================================================
    // PuckKnob
    // =====================================================================

    PuckKnob::PuckKnob (Host& h, bool isX)
        : param (*h.params().getParameter (isX ? "x" : "y")), x (isX), handle (isX ? vc::SrcPuckX : vc::SrcPuckY)
    {
        addAndMakeVisible (handle);
    }

    void PuckKnob::resized() { handle.setBounds (getWidth() / 2 - 11, getHeight() - 22, 22, 22); }

    void PuckKnob::update (const vc::Telemetry& t)
    {
        const float l = x ? t.puckX : t.puckY, v = param.getValue();
        if (std::abs (l - live) > 0.001f || std::abs (v - shown) > 0.0005f) { live = l; shown = v; repaint(); }
    }

    void PuckKnob::paint (juce::Graphics& g)
    {
        auto area = getLocalBounds().toFloat();
        area.removeFromBottom (24.0f);
        const auto label = area.removeFromBottom (18.0f);
        const auto c = area.getCentre();
        const float r = juce::jmin (area.getWidth(), area.getHeight()) * 0.5f - 9.0f;
        const auto col = x ? Colours::accent : Colours::node;
        constexpr float pi = juce::MathConstants<float>::pi;
        auto angle = [pi] (float v) { return pi * 1.25f + pi * 1.5f * v; };
        auto at = [&] (float v, float rad) { return c.getPointOnCircumference (rad, angle (v)); };

        for (int i = 0; i <= 10; ++i)
        {
            const float v = float (i) / 10.0f;
            g.setColour (v <= param.getValue() + 0.001f ? col.withAlpha (0.8f) : Colours::grid.brighter (0.2f));
            g.fillEllipse (juce::Rectangle<float> (3.0f, 3.0f).withCentre (at (v, r + 6.0f)));
        }
        juce::Path track, value;
        track.addCentredArc (c.x, c.y, r - 2.0f, r - 2.0f, 0.0f, angle (0.0f), angle (1.0f), true);
        value.addCentredArc (c.x, c.y, r - 2.0f, r - 2.0f, 0.0f, angle (0.0f), angle (param.getValue()), true);
        const juce::PathStrokeType stroke (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded);
        g.setColour (Colours::grid); g.strokePath (track, stroke);
        g.setColour (col);           g.strokePath (value, stroke);

        const float body = r - 10.0f;
        const auto disc = juce::Rectangle<float> (body * 2.0f, body * 2.0f).withCentre (c);
        g.setGradientFill (juce::ColourGradient (Colours::grid.brighter (0.25f), c.x, disc.getY(), Colours::panel, c.x, disc.getBottom(), false));
        g.fillEllipse (disc);
        g.setColour (Colours::background); g.drawEllipse (disc, 1.5f);
        g.setColour (Colours::text);
        g.drawLine (juce::Line<float> (at (param.getValue(), body * 0.45f), at (param.getValue(), body - 3.0f)), 2.5f);
        g.setColour (col.brighter (0.4f));
        g.fillEllipse (juce::Rectangle<float> (8.0f, 8.0f).withCentre (at (live, r - 2.0f)));

        g.setColour (col);
        g.setFont (juce::FontOptions (13.0f));
        g.drawText (juce::String (x ? "PUCK X  " : "PUCK Y  ") + juce::String (juce::roundToInt (param.getValue() * 100.0f)), label, juce::Justification::centred);
    }

    void PuckKnob::mouseDown (const juce::MouseEvent& e)
    {
        if (e.mods.isPopupMenu()) return;
        dragging = true;
        dragStart = param.getValue();
        param.beginChangeGesture();
    }

    void PuckKnob::mouseDrag (const juce::MouseEvent& e)
    {
        if (! dragging) return;
        param.setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, dragStart - float (e.getDistanceFromDragStartY()) / (e.mods.isShiftDown() ? 800.0f : 200.0f)));
        repaint();
    }

    void PuckKnob::mouseUp (const juce::MouseEvent&)
    {
        if (dragging) param.endChangeGesture();
        dragging = false;
    }

    void PuckKnob::mouseDoubleClick (const juce::MouseEvent&)
    {
        // The double-click's own mouseDown already opened the gesture.
        param.setValueNotifyingHost (param.getDefaultValue());
        repaint();
    }

    // =====================================================================
    // ModSlider
    // =====================================================================

    void ModSlider::paint (juce::Graphics& g)
    {
        const auto text = proc.describe (param, live);
        const bool held = proc.core().state().presetHold[size_t (param)] != 0;
        auto r = getLocalBounds().toFloat();
        auto label = r.removeFromTop (16.0f);
        label.removeFromRight (14.0f);
        g.setFont (juce::FontOptions (12.0f));
        g.setColour (Colours::text);
        g.drawText (text.name, label, juce::Justification::centredLeft);
        g.setColour (Colours::dim);
        g.drawText (text.value + (held ? "  (held)" : ""), label, juce::Justification::centredRight);

        r = r.reduced (0.0f, 5.0f);
        g.setColour (Colours::grid);
        g.fillRoundedRectangle (r, 4.0f);
        const float v = storedValue();
        g.setColour (Colours::accent.withAlpha (0.35f));
        g.fillRoundedRectangle (r.withWidth (juce::jmax (4.0f, r.getWidth() * live)), 4.0f);
        const float px = juce::jlimit (r.getX() + 4.0f, r.getRight() - 4.0f, r.getX() + r.getWidth() * v);
        g.setColour (Colours::text);
        g.fillRoundedRectangle (juce::Rectangle<float> (7.0f, r.getHeight() + 6.0f).withCentre ({ px, r.getCentreY() }), 2.0f);
        drawRouteDots (g);
    }

    // =====================================================================
    // PageButton
    // =====================================================================

    void PageButton::paintButton (juce::Graphics& g, bool over, bool)
    {
        const auto r = getLocalBounds().toFloat().reduced (3.0f);
        const bool on = getToggleState();
        g.setColour (on ? Colours::accent.withAlpha (0.18f) : (over ? Colours::grid : juce::Colours::transparentBlack));
        g.fillEllipse (r);
        g.setColour (on ? Colours::accent : Colours::dim);
        const auto c = r.getCentre();
        if (icon == 0)
        {
            g.drawEllipse (juce::Rectangle<float> (18.0f, 18.0f).withCentre (c), 1.6f);
            g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre (c.translated (3.0f, -2.0f)));
            return;
        }
        const float at[3] = { 4.0f, -4.0f, 1.0f };
        for (int i = 0; i < 3; ++i)
        {
            const float y = c.y + float (i - 1) * 6.5f;
            g.drawLine (c.x - 9.0f, y, c.x + 9.0f, y, 1.4f);
            g.fillEllipse (juce::Rectangle<float> (5.0f, 5.0f).withCentre ({ c.x + at[i], y }));
        }
    }

    // =====================================================================
    // MacroPage, SourcePage
    // =====================================================================

    MacroPage::MacroPage (Host& h)
    {
        for (int i = 0; i < vc::kNumMacros; ++i)
        {
            auto* s = sliders.add (new juce::Slider (juce::Slider::LinearVertical, juce::Slider::NoTextBox));
            s->setTooltip ("Macro " + juce::String (i + 1));
            addAndMakeVisible (s);
            attachments.add (new juce::AudioProcessorValueTreeState::SliderAttachment (h.params(), "macro" + juce::String (i + 1), *s));
            addAndMakeVisible (handles.add (new SourceHandle (vc::SrcMacro1 + i)));
        }
    }

    void MacroPage::resized()
    {
        auto r = getLocalBounds().reduced (4);
        const int w = r.getWidth() / vc::kNumMacros;
        for (int i = 0; i < vc::kNumMacros; ++i)
        {
            auto col = r.removeFromLeft (w);
            col.removeFromTop (16);
            handles[i]->setBounds (col.removeFromBottom (22));
            sliders[i]->setBounds (col);
        }
    }

    void MacroPage::paint (juce::Graphics& g)
    {
        g.setColour (Colours::dim);
        g.setFont (juce::FontOptions (11.0f));
        for (int i = 0; i < sliders.size(); ++i)
            g.drawText (juce::String (i + 1), sliders[i]->getBounds().withY (4).withHeight (14), juce::Justification::centred);
    }

    SourcePage::SourcePage()
    {
        for (int s = 0; s < vc::SrcMacro1; ++s)
        {
            addAndMakeVisible (meters.add (new SourceMeter (s)));
            addAndMakeVisible (handles.add (new SourceHandle (s)));
        }
    }

    void SourcePage::resized()
    {
        const auto r = getLocalBounds().reduced (6, 4);
        const int rows = (meters.size() + 1) / 2, h = r.getHeight() / rows, w = r.getWidth() / 2;
        for (int i = 0; i < meters.size(); ++i)
        {
            auto cell = juce::Rectangle<int> (r.getX() + (i / rows) * w, r.getY() + (i % rows) * h, w - 10, h);
            handles[i]->setBounds (cell.removeFromLeft (20));
            cell.removeFromLeft (4);
            meters[i]->setBounds (cell);
        }
    }

    // =====================================================================
    // Shell
    // =====================================================================

    Shell::Shell (juce::AudioProcessor& p, Host& h, juce::Colour accent, juce::Colour node)
        : AudioProcessorEditor (&p), host (h), theme (accent, node), pad (h), miniPad (h), recorder (h), readout (h), mseg (h), macroPage (h),
          xKnob (h, true), yKnob (h, false)
    {
        setLookAndFeel (&lnf);
    }

    Shell::~Shell()
    {
        stopTimer();
        setLookAndFeel (nullptr);
    }

    void Shell::hookKnobs (KnobPage& pageToHook)
    {
        pageToHook.onFocus = [this] (int prm) { focusOn (prm); };
        for (auto* k : pageToHook.knobs) { const int prm = k->paramIndex(); k->silentReason = [this, prm] { return silentReasonFor (prm); }; }
    }

    void Shell::addLowerTab (const juce::String& name, KnobPage& p)
    {
        if (lowerTabs.getNumTabs() == 0) lowerTabs.addTab ("XY", juce::Colours::transparentBlack, &miniPad, false);
        hookKnobs (p);
        lowerPages.add (&p);
        lowerTabs.addTab (name, juce::Colours::transparentBlack, &p, false);
    }

    void Shell::start (Setup s, juce::Component& soundControls)
    {
        setup = std::move (s);
        sound = &soundControls;
        auto focus = [this] (int prm) { focusOn (prm); };

        for (auto* p : { &pad, &miniPad })
        {
            p->paintBehind = setup.paintBehind;
            p->paintOver = setup.paintOver;
            p->setShowHints (false);
            p->onEditNodeChanged = [this] { syncControls(); };
        }
        mseg.onKnobFocus = focus;

        auto& c = host.core();
        std::vector<int> gears { c.gearIdx.division, c.gearIdx.scale };
        for (int i = 0; i < vc::kNumLfos; ++i)
            for (int prm : { c.lfoIdx[size_t (i)].gear, c.lfoIdx[size_t (i)].ratio, c.lfoIdx[size_t (i)].shape }) gears.push_back (prm);
        gearsPage = std::make_unique<KnobPage> (host, gears, 7);
        addLowerTab ("Gears", *gearsPage);
        lowerTabs.addTab ("Macros", juce::Colours::transparentBlack, &macroPage, false);
        lowerTabs.addTab ("Sources", juce::Colours::transparentBlack, &sourcePage, false);
        lowerTabs.setTabBarDepth (28);

        addAndMakeVisible (pad);
        addChildComponent (back);
        back.addAndMakeVisible (soundControls);
        back.addAndMakeVisible (mseg);
        back.addAndMakeVisible (lowerTabs);

        extraKnob = std::make_unique<ModKnob> (host, setup.extra);
        inKnob    = std::make_unique<ModKnob> (host, setup.inGain);
        outKnob   = std::make_unique<ModKnob> (host, setup.outGain);
        mixSlider = std::make_unique<ModSlider> (host, setup.mix);
        for (ModKnob* k : std::initializer_list<ModKnob*> { extraKnob.get(), inKnob.get(), outKnob.get(), mixSlider.get() })
        {
            k->setAllSnapshots (true);
            k->onFocus = focus;
            const int prm = k->paramIndex();
            k->silentReason = [this, prm] { return silentReasonFor (prm); };
            addAndMakeVisible (k);
        }

        for (auto* b : { &frontButton, &backButton }) addAndMakeVisible (b);
        frontButton.onClick = [this] { showPage (0); };
        backButton.onClick  = [this] { showPage (1); };

        presetButton.setTooltip ("Choose, load or save a preset");
        presetButton.onClick = [this] { presetMenu(); };
        prevButton.onClick = [this] { stepPreset (-1); };
        nextButton.onClick = [this] { stepPreset (1); };
        saveButton.onClick = [this] { savePreset(); };

        modeBox.addItem ("Corners (4 snapshots)", 1);
        modeBox.addItem ("Constellation (up to 32)", 2);
        modeBox.onChange = [this]
        {
            {
                const juce::ScopedLock sl (host.stateLock());
                auto& st = host.core().state();
                st.mode = modeBox.getSelectedId() == 2 ? vc::MorphMode::Constellation : vc::MorphMode::Corner;
                if (st.mode == vc::MorphMode::Corner) st.editNode = juce::jmin (st.editNode, 3);
                host.core().commit();
            }
            syncControls();
        };
        const char* motionNames[] = { "Manual", "Orbit", "Physics", "Autopilot", "Play recorded path" };
        for (int i = 0; i < 5; ++i) motionBox.addItem (motionNames[i], i + 1);
        motionBox.setTooltip ("How the puck moves on its own");
        motionBox.onChange = [this]
        {
            const juce::ScopedLock sl (host.stateLock());
            auto& st = host.core().state();
            st.puck.motion = vc::PuckMotion (motionBox.getSelectedId() - 1);
            if (st.puck.motion == vc::PuckMotion::AutoPilot && st.puck.autopilotLength == 0)
            {
                const int n = st.mode == vc::MorphMode::Corner ? 4 : st.numNodes;
                st.puck.autopilotLength = juce::jmin (n, vc::kMaxAutopilot);
                for (int i = 0; i < st.puck.autopilotLength; ++i) st.puck.autopilotNodes[size_t (i)] = uint8_t (i);
            }
            host.core().commit();
        };
        recordButton.setClickingTogglesState (true);
        recordButton.onClick = [this]
        {
            recorder.arm (recordButton.getToggleState());
            if (recordButton.getToggleState()) say ("Recording starts with the transport: move the puck for 4 bars");
        };
        helpButton.setClickingTogglesState (true);
        helpButton.setTooltip ("Explain the control under the cursor in the line below");

        for (juce::Component* comp : std::initializer_list<juce::Component*> { &xKnob, &yKnob, &readout, &presetButton, &prevButton, &nextButton,
                                                                              &saveButton, &modeBox, &motionBox, &recordButton, &helpButton,
                                                                              &editLabel, &statusLabel })
            addAndMakeVisible (comp);
        for (auto* l : { &editLabel, &statusLabel }) { l->setColour (juce::Label::textColourId, Colours::dim); l->setFont (juce::FontOptions (13.0f)); }

        syncControls();
        showPage (int (host.params().state.getProperty ("uiPage", 0)));
        setResizable (true, true);
        setResizeLimits (1100, 720, 2200, 1500);
        setSize (1200, 780);
        startTimerHz (kTicksPerSecond);
    }

    void Shell::showPage (int newPage)
    {
        page = newPage == 1 ? 1 : 0;
        host.params().state.setProperty ("uiPage", page, nullptr);   // reopens on the same page
        pad.setVisible (page == 0);
        back.setVisible (page == 1);
        modeBox.setVisible (page == 1);
        editLabel.setVisible (page == 1);
        frontButton.setToggleState (page == 0, juce::dontSendNotification);
        backButton.setToggleState (page == 1, juce::dontSendNotification);
        resized();
        repaint();
    }

    void Shell::syncControls()
    {
        const auto& s = host.core().state();
        modeBox.setSelectedId (s.mode == vc::MorphMode::Constellation ? 2 : 1, juce::dontSendNotification);
        motionBox.setSelectedId (int (s.puck.motion) + 1, juce::dontSendNotification);
        editLabel.setText ("Knobs edit snapshot " + juce::String (s.editNode + 1) + " (shift-click another in XY)", juce::dontSendNotification);
        presetButton.setButtonText (presetName());
        editNodeChanged();
        repaint();
    }

    void Shell::focusOn (int param) { readout.setFocus (param, silentReasonFor (param)); }

    void Shell::say (const juce::String& text) { notice = text; noticeTicks = 5 * kTicksPerSecond; }

    void Shell::timerCallback()
    {
        const auto& t = *host.core().readTelemetry();
        if (page == 0) pad.update (t);
        else
        {
            updateSound (t);
            mseg.update (t);
            auto* shown = lowerTabs.getCurrentContentComponent();
            if (shown == &miniPad) miniPad.update (t);
            else if (shown == &sourcePage) sourcePage.update (t);
            else for (auto* p : lowerPages) if (shown == p) p->update (t);
        }
        xKnob.update (t); yKnob.update (t);
        for (ModKnob* k : std::initializer_list<ModKnob*> { extraKnob.get(), inKnob.get(), outKnob.get(), mixSlider.get() }) k->update (t);
        readout.update (t);

        if (recorder.update (t))
        {
            recordButton.setToggleState (false, juce::dontSendNotification);
            say ("Path recorded: playing it back in sync");
            syncControls();
        }
        // The host may have restored a session behind the window's back.
        const auto& s = host.core().state();
        if (motionBox.getSelectedId() != int (s.puck.motion) + 1 || modeBox.getSelectedId() != (s.mode == vc::MorphMode::Constellation ? 2 : 1)
            || presetButton.getButtonText() != presetName())
            syncControls();

        juce::String line;
        if (noticeTicks > 0) { --noticeTicks; line = notice; }
        else if (helpButton.getToggleState())
            line = readout.focused() >= 0 ? juce::String (host.core().spec (readout.focused()).help) : juce::String ("Help is on: hover any control");
        else if (page == 0) line = "Drag anywhere to move the puck. Drag a + onto a knob on the back page to control it from here.";
        else line = "Drag a + onto a knob to modulate it, then drag the dot it leaves to set the depth. Right-click a knob for more.";
        if (statusLabel.getText() != line) statusLabel.setText (line, juce::dontSendNotification);
    }

    // ---- Presets --------------------------------------------------------------

    juce::File Shell::presetsFolder() const
    {
        return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory).getChildFile ("Omnico Audio").getChildFile (setup.name).getChildFile ("Presets");
    }

    juce::Array<juce::File> Shell::userPresets() const
    {
        auto files = presetsFolder().findChildFiles (juce::File::findFiles, false, "*.vcpreset");
        files.sort();
        return files;
    }

    juce::StringArray Shell::presetNames() const
    {
        juce::StringArray names { setup.demoName, "Init" };
        for (const auto& f : userPresets()) names.add (f.getFileNameWithoutExtension());
        return names;
    }

    juce::String Shell::presetName() const { return host.params().state.getProperty ("presetName", "Default").toString(); }

    void Shell::loadText (const std::string& text, const juce::String& name)
    {
        bool ok;
        { const juce::ScopedLock sl (host.stateLock()); ok = host.core().loadPreset (text); }
        if (ok) host.params().state.setProperty ("presetName", name, nullptr);
        else say (name + " is not a Vector Core preset");
        syncControls();
    }

    void Shell::loadPresetAt (int index)
    {
        if (index >= 2)
        {
            const auto files = userPresets();
            if (index - 2 < files.size()) loadText (files[index - 2].loadFileAsString().toStdString(), files[index - 2].getFileNameWithoutExtension());
            return;
        }
        // Built-in patches go through loadPreset too, so held settings stay put.
        std::string text;
        {
            const juce::ScopedLock sl (host.stateLock());
            const auto before = host.core().serialize();
            host.core().initState();
            if (index == 0) setup.loadDemo();
            text = host.core().serialize();
            host.core().deserialize (before);
        }
        loadText (text, index == 0 ? setup.demoName : juce::String ("Init"));
    }

    void Shell::stepPreset (int by)
    {
        const auto names = presetNames();
        const int now = names.indexOf (presetName());
        loadPresetAt (now < 0 ? (by > 0 ? 0 : names.size() - 1) : (now + by + names.size()) % names.size());
    }

    void Shell::presetMenu()
    {
        const auto names = presetNames();
        const auto current = presetName();
        juce::PopupMenu m;
        m.addSectionHeader ("Built in");
        for (int i = 0; i < names.size(); ++i)
        {
            if (i == 2) m.addSectionHeader ("Yours");
            m.addItem (i + 1, names[i], true, names[i] == current);
        }
        m.addSeparator();
        m.addItem (100001, "Load from file...");
        m.addItem (100002, "Save as...");
        m.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (presetButton),
            [safe = juce::Component::SafePointer<Shell> (this)] (int r)
            {
                if (safe == nullptr || r == 0) return;
                if (r == 100001) safe->loadFromFile();
                else if (r == 100002) safe->savePreset();
                else safe->loadPresetAt (r - 1);
            });
    }

    void Shell::savePreset()
    {
        presetsFolder().createDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Save preset", presetsFolder().getChildFile ("Preset.vcpreset"), "*.vcpreset");
        chooser->launchAsync (juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
            [this] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (f == juce::File()) return;
                std::string text;
                { const juce::ScopedLock sl (host.stateLock()); text = host.core().serialize(); }
                if (! f.withFileExtension ("vcpreset").replaceWithText (juce::String (text))) { say ("Could not save to that folder"); return; }
                host.params().state.setProperty ("presetName", f.getFileNameWithoutExtension(), nullptr);
                say ("Saved " + f.getFileNameWithoutExtension());
                syncControls();
            });
    }

    void Shell::loadFromFile()
    {
        presetsFolder().createDirectory();
        chooser = std::make_unique<juce::FileChooser> ("Load preset", presetsFolder(), "*.vcpreset");
        chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
            [this] (const juce::FileChooser& fc)
            {
                const auto f = fc.getResult();
                if (f.existsAsFile()) loadText (f.loadFileAsString().toStdString(), f.getFileNameWithoutExtension());
            });
    }

    // ---- Layout ---------------------------------------------------------------

    void Shell::paint (juce::Graphics& g)
    {
        g.fillAll (Colours::background);
        g.setColour (Colours::text);
        g.setFont (juce::Font (juce::FontOptions (20.0f, juce::Font::bold)).withExtraKerningFactor (0.22f));
        g.drawText (setup.name, 18, 8, 200, 34, juce::Justification::centredLeft);

        g.setColour (Colours::panel);
        g.fillRect (sideArea);
        g.setColour (Colours::grid);
        g.drawVerticalLine (sideArea.getX(), 0.0f, float (getHeight()));
        g.drawVerticalLine (sideArea.getX() + kNavWidth, 0.0f, float (getHeight()));
    }

    void Shell::resized()
    {
        if (sound == nullptr) return;
        auto r = getLocalBounds();
        sideArea = r.removeFromRight (kSideWidth + kNavWidth);

        // Side panel, the same on both pages.
        auto side = sideArea;
        auto nav = side.removeFromLeft (kNavWidth).withTrimmedTop (62);
        frontButton.setBounds (nav.removeFromTop (kNavWidth).reduced (3));
        backButton.setBounds (nav.removeFromTop (kNavWidth).reduced (3));
        side.reduce (12, 10);
        auto presets = side.removeFromTop (28);
        saveButton.setBounds (presets.removeFromRight (46)); presets.removeFromRight (4);
        nextButton.setBounds (presets.removeFromRight (26)); presets.removeFromRight (2);
        prevButton.setBounds (presets.removeFromRight (26)); presets.removeFromRight (4);
        presetButton.setBounds (presets);
        side.removeFromTop (6);
        readout.setBounds (side.removeFromBottom (96));
        side.removeFromBottom (6);
        auto gains = side.removeFromBottom (92);
        const int gw = gains.getWidth() / 3;
        extraKnob->setBounds (gains.removeFromLeft (gw));
        inKnob->setBounds (gains.removeFromLeft (gw));
        outKnob->setBounds (gains);
        side.removeFromBottom (6);
        mixSlider->setBounds (side.removeFromBottom (44));
        side.removeFromBottom (6);
        xKnob.setBounds (side.removeFromTop (side.getHeight() / 2).reduced (0, 2));
        yKnob.setBounds (side.reduced (0, 2));

        // Header and status line.
        r.reduce (12, 8);
        auto top = r.removeFromTop (34).reduced (0, 3);
        helpButton.setBounds (top.removeFromRight (30)); top.removeFromRight (6);
        recordButton.setBounds (top.removeFromRight (100)); top.removeFromRight (6);
        motionBox.setBounds (top.removeFromRight (150)); top.removeFromRight (6);
        modeBox.setBounds (top.removeFromRight (180)); top.removeFromRight (6);
        editLabel.setBounds (top.withTrimmedLeft (150));
        r.removeFromTop (6);
        statusLabel.setBounds (r.removeFromBottom (20));
        r.removeFromBottom (4);

        pad.setBounds (r);
        back.setBounds (r);
        auto b = back.getLocalBounds();
        sound->setBounds (b.removeFromTop (int (float (b.getHeight()) * setup.soundShare)));
        b.removeFromTop (8);
        mseg.setBounds (b.removeFromLeft (b.getWidth() / 2 - 4));
        b.removeFromLeft (8);
        lowerTabs.setBounds (b);
    }
}

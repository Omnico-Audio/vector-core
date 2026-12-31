# Vector Core plugins

Omnico Audio's XY-driven effects, all built on one shared engine (Vector Core).

| Folder | What it is | Status |
|---|---|---|
| `core/` | Vector Core: morph field, modulation matrix, sources, puck motion, gears, scales. Framework-free C++17 | Tested: 104 checks |
| `dsp/` | Sound engines without JUCE: `apep/`, `orrery/`, `pleiadic/`, `vcdsp/` (test plugin) | Tested: 53 APEP, 17 ORRERY and 42 PLEIADIC checks, sanitizer-clean |
| `ui/` | Interface parts shared by every plugin: XY pad, mod knobs, MSEG editor, readout, knob pages, path recorder, and the two-page window (`Shell`) | Builds on macOS, Windows, Linux |
| `plugins/apep/` | **APEP**, layered distortion with a mastering clipper | VST3, CLAP, Standalone |
| `plugins/orrery/` | **ORRERY**, the rhythmic modulation processor | VST3, CLAP, Standalone |
| `plugins/pleiadic/` | **PLEIADIC**, the XY glitch processor | VST3, CLAP, Standalone |
| `plugins/vectortest/` | VectorCoreTest, the engine's test bench (gain, filter, delay) | VST3, CLAP, Standalone |
| `tests/`, `tools/` | Unit tests and offline renderers (`apep_render`, `orrery_render`, `pleiadic_render`, `vector_render`) | Run by every GitHub build |

## The window

APEP, ORRERY and PLEIADIC share one window with two pages.

- **Front page:** the XY field, as large as the window allows, with artwork that follows the sound.
- **Back page:** every control. The plugin's own controls are on top. Below them are the MSEG editor and tabs for a small XY field, master settings, gears, macros and modulation sources.
- **Side panel, on both pages:** page buttons, presets, Puck X and Puck Y, dry/wet, one extra control per plugin (clipper drive, gear speed or entropy), input and output gain, and the readout with meters.

**Assigning modulation.** Drag a **+** onto a knob. It leaves a coloured dot: drag the dot to set the depth in every snapshot, or alt-drag the knob to change the newest route in the edited snapshot only. The + under Puck X and Puck Y makes a knob follow the field directly, on top of the morph.

**Side-panel controls move all snapshots together,** so they act the same wherever the puck is. To keep dry/wet fixed while you try presets, right-click it and choose *Hold when loading presets*.

**Checking the window without a DAW:** configure with `-DVC_BUILD_UI_CHECK=ON`, then run `apep_ui_check <folder>` (or `orrery_`, `pleiadic_`). It tests the window and saves a picture of every page and tab.

## APEP

Distortion split two ways: into 3 bands, and each band into **transient** and **body**. That makes up to 6 cells. A grid setting chooses single band, 3 bands, or all 6.

**Each cell:**
- Band edges that can overlap or leave gaps, and an optional *refilter* that applies the edges again after the distortion.
- A **morph through four transfer curves**, chosen from: tube, tape, diode, hard clip, sine fold, triangle fold, Chebyshev, rectifier, bitcrush.
- Drive, bias, and AM and bias modulation inside the distortion. With *Track* on, the modulation follows the input's pitch, so its sidebands stay in tune.
- Tuned feedback that rings at a chosen note, held by a loop-gain guard.
- Level and stereo width.
- **Cross-modulation:** another cell can push this cell's drive, ring its bias, or duck it.

**Aliasing.** Every curve except bitcrush uses antiderivative anti-aliasing (ADAA), with 1x to 16x oversampling on top. In the tests, ADAA with 2x oversampling has 62 dB less aliasing than naive clipping.

**Master section.**
- Mono below a set frequency, a tilt EQ, and dry/wet. The dry signal is delayed to match the oversampled wet, so partial mixes don't comb-filter.
- A **mastering clipper**: drive, a knee that morphs from hard to soft, a ceiling, true-peak control, delta listening, and loudness matching. In the tests the true peak stays within 0.05 dB of the ceiling.

**Latency modes.**
- *Zero:* about 6 samples, from the oversampling filters.
- *Lookahead:* 2 ms more, so transients are caught early. An 8x band-limited true-peak detector holds the ceiling: within 0.01 dB in the tests.
- *Linear phase:* lookahead, plus halfband FIR oversampling filters, so the distortion adds no phase shift. The tests measure the filters as a pure delay at every frequency. Total latency is about 6 ms at 48 kHz (275 samples at 2x).

The plugin reports its latency to the host whenever the mode or the oversampling changes.

**Coils demo.** The four corners are Warm (tube), Fold (sine fold with pitch-tracked bias modulation), Crush (bitcrush) and Melt (tape with tuned feedback). The puck's speed drives the low band's push on the high band.

**Interface.** The cell grid shows each cell's blended curve and its heat. The curve view draws the selected cell's live transfer curve as the morph and modulation move it.

## PLEIADIC

A glitch processor with no timelines. The XY pad is the control.

**Decisions on a grid.** On each step, PLEIADIC decides whether to glitch, and how:
- Repeat the latest slice (1/4 down to 1/128, snapped to the tempo).
- Scramble: reach back up to 16 beats for an older slice.
- Reverse it, or pitch it along a scale.
- Ramp it towards a tape stop or double speed.
- Gate it, roll it shorter with each repeat, or fade it.
- Turn it into a grain cloud.

**Blendable.** Every decision is a chance or an amount, so moving the puck between corners blends how likely each kind of glitch is. Halfway between "never" and "always" gives about half the steps (tested).

**Entropy.** One macro scales every chance (0 never glitches, 1 always does) and widens every range. It sits on the side panel, next to dry/wet.

**Moving the puck fires events.** With *Motion trigger* up, the distance the puck travels fires glitches off the grid.

**Ghost pucks.** Up to 4 ghosts replay your puck's path 1/16 to 2 bars later. Each ghost makes its own decisions from where your puck was. A gesture echoes as a different glitch, not as a copy.

**Buffer map.** The pad becomes a map of the recent past: X reaches back up to 16 beats and Y sets the slice length.

**Patterns.** Free, or decisions that repeat every 1 to 8 bars while the host plays. A *Seed* chooses another set.

**FX chain.** Filter, crush, ping-pong echo and diffuser. Each has a blend and a tail mode:
- *always*
- *events only*
- *tails*: only events go in, but they ring on.

**Recursion.** Feeds the output back into the recording, so glitches are made of glitches. A guard stops the loop sustaining itself once the input stops.

**Corners demo.**
- Clean (bottom left): nothing happens.
- Stutter (bottom right): rolling 1/32 repeats.
- Scatter (top left): older slices, reversed and pitched along the scale.
- Dust (top right): grains, crushed and diffused.

One ghost follows half a bar behind.

**Interface.**
- The field shows the ghost pucks and flashes the puck during events.
- A strip shows the last 32 decisions.
- A timeline of the recent past shows which slice is playing and how far back scramble can reach.

Latency is zero.

## ORRERY

Three lanes with four slots each. Any slot can hold one of these modules:

- chorus or flanger, up to audio-rate
- a phaser with up to 32 stages
- a frequency shifter with spiral feedback
- a filter: low-pass, band-pass, high-pass, comb or vowel
- tremolo or auto-pan
- width, with Haas delay and mono below a set frequency
- a string-style ensemble
- a **BBD delay**

**BBD delay.** Its clock darkens long delays the way real chips do, and you can stack up to 4 chips. The feedback loop has a gain guard, so it can bloom past 100% without running away. With *Echo pitch* on, each echo steps through an 8-step sequence in scale steps. In a major chord, 1 step is a third and 2 steps a fifth.

**Routing.** One control blends the lanes from parallel (0), through cross-fed (0.5, where each lane also hears the one before), to series (1). It is continuous, so it can be morphed and modulated like anything else.

**Gears.** LFOs can be linked to a master cycle at musical ratios such as 3:2 or 5:4, so they stay in phase with each other and with the host. *Gear speed* scales the whole set, and changes crossfade without a jump.

**Master section.** High-pass, low-pass, glue compressor, dry/wet, input and output gain, and a safety limiter.

**Orbit demo.** This is the default patch. The X axis sets gear speed, from half speed on the left to double on the right. The Y axis sets intensity: every route's depth grows toward the top. The puck orbits once every 4 bars, so the effect moves as soon as you open it.

**Interface.**
- The slot grid shows each slot's live mix. Click a slot to edit it, or right-click to choose its module.
- The selected slot's settings sit under the grid. Lanes and master, echo pitch and gears are in the tabs below.
- A knob that currently does nothing dims and says why. For example, echo-pitch knobs dim when no BBD has Echo pitch on.

## Getting a build: GitHub does it for you

You don't need to run CMake on your own machine. Every push to GitHub builds the plugin for macOS (Apple Silicon and Intel), Windows and Linux, runs the tests, and checks the VST3 with pluginval. Pushing a version tag also publishes a release with one zip per platform.

**First time (once):**

1. On github.com, create a new, empty repository (no README or licence), for example `vector-core`.
2. In a terminal, inside this folder:

   ```bash
   git init -b main
   git add .
   git commit -m "Vector Core build 1"
   git remote add origin https://github.com/YOUR-NAME/vector-core.git
   git push -u origin main
   ```

3. Open the repository's **Actions** tab to watch the **Build** run.

**What builds when.**
- *A push to `main`* builds macOS, Windows and Linux, only for the plugins whose files changed. A change to the shared core, UI or build files builds all of them, and documentation-only changes build none.
- *Actions → Build → Run workflow* builds the platforms you choose.
- *Publishing a release* builds everything.

All builds run on GitHub's machines, which are free for public repositories. Don't add a self-hosted runner to this repository while it is public. Each run's zips are under **Artifacts** at the bottom of the run.

**Publishing a release:** open **Releases**, choose **Draft a new release**, type a new tag such as `v0.1.0`, and publish. The build attaches one zip per plugin per platform (`APEP-macOS.zip`, `PLEIADIC-Windows.zip`, and so on). `INSTALL.md`, inside each zip, says where the files go.

**If a run fails:** open the red step and read its last 30 or so lines. Compile errors appear in the **Build** step.

### Building locally (optional)

```bash
bash scripts/fetch-libs.sh        # pinned JUCE + clap-juce-extensions into libs/
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release
```

- **Linux:** needs the packages listed in `.github/workflows/build.yml`.
- **Engine only:** `-DVC_BUILD_PLUGIN=OFF` builds the engine and tests without JUCE.

JUCE and clap-juce-extensions are pinned to the same commits your granular project built with.

### What has and hasn't been verified

The core, the DSP and `TestEngine` were compiled with GCC 13 and tested. The tests cover:

- morph weights in both modes
- per-parameter curves and locks
- discrete-parameter switching
- stacked routes, and modulation of a route's depth or of a source's rate
- host-synced LFOs
- step lanes, the follower and the transient detector
- all five puck motion modes
- save and load round trips
- the triple buffer
- a full render with no allocation on the audio path
- a safety ceiling the output never exceeds
- MSEG humanize, random shapes and shape files
- preset holds (and that a DAW session still restores exactly)
- input and output gain, the meters, and a help line for every setting

The JUCE plugin layer (`plugin/Source`) was written against the JUCE 8 API but could not be compiled in the environment it was written in, which had no JUCE and no network access. The GitHub build is its first compile, so the first run may surface small fixes. `TestEngine` is the exact processor the plugin calls, so the audio behaviour is already tested.

## How the engine works

Each control tick (every 32 samples) runs these steps:

1. **Sources update.** The core runs 4 LFOs, 4 MSEGs, 2 step lanes, the follower, transients, random, the puck's position, speed and angle, MIDI gate, velocity and mod wheel, and 16 macros. Their settings come from the previous tick's modulated values, which is what lets a route modulate a source's rate.
2. **The puck moves.** The host X/Y is always the anchor. The motion mode works around it: Manual, Orbit, Physics, Autopilot, or playback of a recorded path.
3. **Morph.** Every parameter blends across the snapshots: 4 corners, or up to 32 freely placed points. Each parameter can follow its own curve (Linear, Ease, Step, Early, Late) or be locked out of the morph.
4. **Route depths morph too.** This makes it a full patch morph: a route missing from a snapshot simply has depth 0 there.
5. **Mod of mod.** Routes can target another route's depth.
6. **Modulation.** Routes add up in normalized space. Discrete parameters are quantized, and DSP crossfades when one changes.

How the threads share data:

- The GUI edits `core.state()` on the message thread and calls `commit()`.
- The audio thread picks up the newest state through a lock-free triple buffer.
- Live values travel back to the GUI the same way (`readTelemetry()`).
- The audio path never locks or allocates.

State is saved as plain text keyed by parameter id, so presets keep working when parameters are added later.

## Using the test plugin

- **XY pad:**
  - Drag to move the puck. This writes the host X/Y parameters, so DAW automation can record it.
  - Shift-click a snapshot to edit it.
  - Right-click for snapshot options: capture the current sound, copy, add, or remove.
  - In Constellation mode, ctrl/cmd-drag a snapshot to move it.
- **Knobs:**
  - The pointer shows the value stored in the snapshot you're editing.
  - The teal dot is the live value.
  - Purple arcs are modulation ranges.
  - Drag to edit, alt-drag to change the depth of the newest route, double-click to reset.
  - Right-click for routes, route-depth modulation, morph curve, and lock.
- **Top bar:**
  - Morph mode.
  - Puck motion.
  - *Record path:* arm it, press play and move the puck. After 4 bars the path plays back in sync.
  - Demo patch, and reset.
- **Bottom:** live source meters and 16 macros. Macros are host parameters.
- **Readout panel (top right):** shows the control you hover or touch, with its value in real units. Next to it are input and output gain and IN/OUT meters. CLIP lights when the input goes over 0 dBFS; LIMIT lights when the safety limiter is working.
- **? (help mode):** hover any control to read what it does. Every setting, including the engine's own, has a help line.
- **Inactive controls:** a knob that currently does nothing dims, and the readout says why. For example, Delay time and Feedback dim when Delay mix is 0.
- **MSEG editor:**
  - Pick MSEG 1–4.
  - Click to add a point, drag to move it, alt-drag a segment to bend it, double-click a point to remove it. The two end points stay at the edges.
  - *Random* draws a new shape that loops seamlessly.
  - *Save shape* and *Load shape* use a shape library kept apart from presets. Loading a shape doesn't change the MSEG's rate.
  - *Humanize* moves every point a little, differently each cycle.
- **Presets:**
  - *Save preset* and *Load preset* use `.vcpreset` files in your user application-data folder under `VectorCore/Presets`.
  - Right-click a knob and choose *Hold when loading presets* to keep its value when you change presets (for example dry/wet or output gain).
  - Holds are saved with your DAW project, not in presets.
- **Sidechain:** enable the plugin's sidechain bus to drive the follower and transient detector from another track.

The demo patch gives the four corners these sounds:

| Corner | Sound |
|---|---|
| Bottom-left | Clean |
| Bottom-right | Dark, resonant drive |
| Top-left | High-passed dub delay |
| Top-right | Band-pass with a short metallic delay |

It also sets up these routes:

- **LFO 1 → cutoff:** none at the clean corner, more toward the others.
- **Steps 1 → delay send:** at the top corners.
- **Macro 1 → depth of the LFO route:** mod of mod.
- **Follower → resonance.**

## Next steps

1. Push to GitHub, let the Build run finish, and send any errors so we can fix them.
2. Profile CPU at 32 snapshots and 64 routes.
3. Start ORRERY's DSP on top of this core, as the build order says.

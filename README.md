# Vector Core: build 1

This is step 1 of the build order. It contains the shared modulation and XY morph engine that PLEIADIC, ORRERY and SHARD will all use, plus a small test plugin (gain → drive → filter → delay) driven entirely by that engine.

| Folder | What it is | Status |
|---|---|---|
| `core/` | Vector Core, framework-free C++17 | Built and tested here: 98 checks pass |
| `dsp/` | Test DSP (SVF filter, delay, safety limiter) and `TestEngine`, the whole processor without JUCE | Built and tested here |
| `tests/` | Unit tests (no framework needed) | Run with `ctest` or directly |
| `tools/render.cpp` | Offline renderer that writes a demo WAV | Used to produce `vector_demo.wav` |
| `plugin/` | JUCE test plugin: VST3, CLAP, Standalone | Written, **not yet compiled** (see below) |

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

3. Open the repository's **Actions** tab. The **Build** run takes about 10 to 20 minutes, most of it compiling JUCE. When it's green, each platform's zip is under **Artifacts** at the bottom of the run.

**Publishing a release:**

```bash
git tag v0.1.0
git push origin v0.1.0
```

When that run finishes, the **Releases** page has `VectorCoreTest-macOS.zip`, `VectorCoreTest-Windows.zip` and `VectorCoreTest-Linux.zip`. `INSTALL.md`, which is also inside each zip, says where the files go.

**If a run fails:** open the red step and copy its last 30 or so lines to me. Compile errors appear in the **Build** step.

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

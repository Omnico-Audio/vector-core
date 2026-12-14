# Installing VectorCoreTest

Each release zip contains the VST3, the CLAP, the standalone app and `vector_demo.wav` (16 seconds rendered by this exact build).

## macOS (Apple Silicon and Intel)

1. Unzip, then copy:
   - `VectorCoreTest.vst3` to `~/Library/Audio/Plug-Ins/VST3/`
   - `VectorCoreTest.clap` to `~/Library/Audio/Plug-Ins/CLAP/`
2. The build is signed for local use but not notarized, so macOS quarantines files downloaded from the internet. Clear that once in Terminal:

   ```bash
   xattr -dr com.apple.quarantine ~/Library/Audio/Plug-Ins/VST3/VectorCoreTest.vst3 \
     ~/Library/Audio/Plug-Ins/CLAP/VectorCoreTest.clap
   ```

   Do the same for `VectorCoreTest.app` if you want to use the standalone app.
3. Rescan plugins in your DAW.

## Windows

1. Unzip. If Windows marked the zip as downloaded, right-click it, choose Properties, then Unblock, before you unzip.
2. Copy:
   - the `VectorCoreTest.vst3` folder to `C:\Program Files\Common Files\VST3\`
   - `VectorCoreTest.clap` to `C:\Program Files\Common Files\CLAP\`
3. Rescan plugins in your DAW.

## Linux

1. Unzip, then copy:
   - `VectorCoreTest.vst3` to `~/.vst3/`
   - `VectorCoreTest.clap` to `~/.clap/`
2. Rescan plugins in your DAW.

The build was made on Ubuntu 22.04. It needs ALSA, FreeType and X11, which desktop distributions already have.

## Sidechain

The follower and transient detector listen to the plugin's own input by default. To key them from another track, enable the plugin's sidechain input in your DAW and route that track to it.

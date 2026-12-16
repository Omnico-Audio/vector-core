#!/usr/bin/env bash
# Packages each plugin in $PLUGINS into <PRODUCT>-<platform>.zip with its
# VST3, CLAP, Standalone, install notes and a rendered demo.
# Usage: BUILD_DIR=build scripts/ci-package.sh <platform name>
set -euo pipefail
platform="$1"
B="${BUILD_DIR:-build}"
source "$(dirname "$0")/ci-plugins.sh"

render () {   # render <tool> <out.wav> <seconds>
    if [ -x "$B/$1" ]; then "$B/$1" "$2" "$3"; else "$B/Release/$1.exe" "$2" "$3"; fi
}

for p in $PLUGINS; do
    plugin_info "$p"
    A="$B/plugins/$DIR/${TARGET}_artefacts/Release"
    OUT="$PRODUCT-$platform"
    rm -rf "$OUT" "$OUT.zip"
    mkdir -p "$OUT"
    cp -R "$A/VST3/$PRODUCT.vst3" "$OUT/"
    cp -R "$A/CLAP/$PRODUCT.clap" "$OUT/"
    cp -R "$A/Standalone/"* "$OUT/"
    sed "s/VectorCoreTest/$PRODUCT/g" INSTALL.md > "$OUT/INSTALL.md"
    render "$RENDER" "$OUT/${PRODUCT}_demo.wav" "$SECONDS_DEMO"
    case "$platform" in
        macOS)   ditto -c -k --keepParent "$OUT" "$OUT.zip" ;;   # keeps app/plugin bundles intact
        Windows) 7z a -tzip "$OUT.zip" "$OUT" > /dev/null ;;
        *)       zip -qry "$OUT.zip" "$OUT" ;;
    esac
done

#!/usr/bin/env bash
# Downloads JUCE and clap-juce-extensions at the pinned commits into libs/.
# Used by the GitHub build; you can also run it locally. Safe to run twice.
set -euo pipefail
cd "$(dirname "$0")/.."

JUCE_COMMIT=51a8a6d7aeae7326956d747737ccf1575e61e209
CLAP_JUCE_COMMIT=6da5b6dc5b3c342c99409410c2251c3f95a0b761

fetch () {   # fetch <dir> <url> <commit>
    local dir="$1" url="$2" commit="$3"
    if [ -f "$dir/CMakeLists.txt" ]; then echo "$dir already present"; return; fi
    mkdir -p "$dir"
    git -C "$dir" init -q
    git -C "$dir" remote add origin "$url"
    git -C "$dir" fetch -q --depth 1 origin "$commit"
    git -C "$dir" checkout -q FETCH_HEAD
    echo "$dir at $(git -C "$dir" rev-parse --short HEAD)"
}

fetch libs/JUCE https://github.com/juce-framework/JUCE.git "$JUCE_COMMIT"
fetch libs/clap-juce-extensions https://github.com/free-audio/clap-juce-extensions.git "$CLAP_JUCE_COMMIT"
git -C libs/clap-juce-extensions submodule update --init --recursive --depth 1

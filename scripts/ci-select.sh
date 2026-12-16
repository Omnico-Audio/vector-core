#!/usr/bin/env bash
# Decides which plugins a CI run builds and writes PLUGINS, TARGETS and TESTS
# to $GITHUB_ENV (or prints them when run by hand).
#
#   Push to main:     only the plugins whose files changed. A change to the
#                     shared core, UI, build files or workflow builds all.
#   Tag or manual:    all plugins.
#
# Usage: scripts/ci-select.sh <event> <before-sha> <after-sha>
set -euo pipefail
cd "$(dirname "$0")/.."

ALL="apep pleiadic orrery vectortest"
event="${1:-workflow_dispatch}" before="${2:-}" after="${3:-HEAD}"

selected=""
if [ "$event" = "push" ] && [ -n "$before" ] && ! [[ "$before" =~ ^0+$ ]] && git cat-file -e "$before^{commit}" 2>/dev/null \
   && [[ "${GITHUB_REF:-refs/heads/main}" == refs/heads/* ]]; then
    files=$(git diff --name-only "$before" "$after")
    echo "Changed files:"; echo "$files" | sed 's/^/  /'
    add () { case " $selected " in *" $1 "*) ;; *) selected="$selected $1" ;; esac; }
    while IFS= read -r f; do
        [ -z "$f" ] && continue
        case "$f" in
            core/*|ui/*|cmake/*|CMakeLists.txt|.github/*|scripts/*|libs/*) selected="$ALL"; break ;;
            dsp/include/apep/*|plugins/apep/*|tests/test_apep*|tools/apep_render*)             add apep ;;
            dsp/include/pleiadic/*|plugins/pleiadic/*|tests/test_pleiadic*|tools/pleiadic_render*) add pleiadic ;;
            dsp/include/orrery/*|plugins/orrery/*|tests/test_orrery*|tools/orrery_render*)     add orrery ;;
            dsp/include/vcdsp/*)                                                                add vectortest; add apep; add pleiadic ;;
            plugins/vectortest/*|tests/test_main*|tools/render*)                                add vectortest ;;
            *) ;;   # docs and other files build nothing
        esac
    done <<< "$files"
else
    selected="$ALL"
fi
selected=$(echo $selected)

targets="vector_core_tests" tests="vector_core_tests"
for p in $selected; do
    case "$p" in
        apep)       targets="$targets Apep_VST3 Apep_CLAP Apep_Standalone apep_tests apep_render";                tests="$tests|apep_tests" ;;
        pleiadic)   targets="$targets Pleiadic_VST3 Pleiadic_CLAP Pleiadic_Standalone pleiadic_tests pleiadic_render"; tests="$tests|pleiadic_tests" ;;
        orrery)     targets="$targets Orrery_VST3 Orrery_CLAP Orrery_Standalone orrery_tests orrery_render";       tests="$tests|orrery_tests" ;;
        vectortest) targets="$targets VectorCoreTest_VST3 VectorCoreTest_CLAP VectorCoreTest_Standalone vector_render" ;;
    esac
done

echo "Plugins to build: ${selected:-none}"
if [ -n "${GITHUB_ENV:-}" ]; then
    { echo "PLUGINS=$selected"; echo "TARGETS=$targets"; echo "TESTS=^($tests)\$"; } >> "$GITHUB_ENV"
else
    echo "TARGETS=$targets"; echo "TESTS=^($tests)\$"
fi

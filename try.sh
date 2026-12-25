#!/bin/bash
# Builds both versions of Trance for macOS and measures them on this Mac.
#   ./try.sh          everything; the window fills the screen for some minutes
#   ./try.sh build    only gets the tools and builds
# All of it stays in ~/trance-try, which can be deleted afterwards. Needs only
# Apple's command line tools (xcode-select --install) and no administrator.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
AT=${TRANCE_TRY:-$HOME/trance-try}
SIZE=${TRANCE_SIZE:-full}
QT=6.12.1
REPO=https://github.com/insomniarox/trance_macos.git
stop() { echo "STOP: $*" >&2; exit 1; }

[ "$(uname -m)" = arm64 ] || stop "this needs an Apple silicon Mac"
[ "$(sw_vers -productVersion | cut -d. -f1)" -ge 15 ] || stop "this needs macOS 15 or later"
xcode-select -p > /dev/null 2>&1 || stop "run this first: xcode-select --install"
mkdir -p "$AT/out"; cd "$AT"
[ "$(df -g . | awk 'NR == 2 {print $4}')" -ge 10 ] || stop "this needs 10 GB free"

echo "== tools"
[ -x tools/bin/ninja ] || { /usr/bin/python3 -m venv tools; tools/bin/pip -q install --upgrade pip; tools/bin/pip -q install cmake ninja aqtinstall; }
export PATH="$AT/tools/bin:$PATH"
[ -d qt/$QT/macos ] || aqt install-qt mac desktop $QT clang_64 -O qt > out/qt.txt 2>&1 || { tail -5 out/qt.txt; stop "no Qt"; }

for way in angle metal; do
    echo "== building $way"
    [ -d $way ] || git clone -q --depth 1 -b $way-engine $REPO $way
    git -C $way log -1 --format='%h %s' | tee out/$way-commit.txt
    { cmake -S $way -B build-$way -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$AT/qt/$QT/macos" \
        -DCMAKE_PROJECT_trance_INCLUDE="$HERE/add.cmake" -DREAL_MAC="$HERE" && cmake --build build-$way; } > out/build-$way.txt 2>&1 ||
        { grep -i -A5 error out/build-$way.txt | head -40; tail -5 out/build-$way.txt; stop "$way did not build"; }
done
ANGLE_LIBS=$(echo "$AT"/build-angle/angle-*)
export ANGLE_LIBS
{ cmake -S metal/tests/metal -B build-bench -G Ninja -DCMAKE_PREFIX_PATH="$AT/qt/$QT/macos" -DANGLE="$AT/angle" &&
    cmake --build build-bench; } > out/build-bench.txt 2>&1 || { tail -20 out/build-bench.txt; stop "the benchmark did not build"; }
[ "${1:-}" = build ] && { echo "Built, in $AT"; exit 0; }

# No serial number or name of the Mac: what is saved here gets shared.
{ sw_vers; system_profiler SPHardwareDataType | grep -E "Chip|Model Name|Cores|Memory" || true
  system_profiler SPDisplaysDataType | grep -E "Chipset|Cores|Resolution|Refresh|Looks" || true; } | tee out/mac.txt
date "+%F %T" > out/start.txt
limit() { perl -e 'alarm shift; exec @ARGV' "$@" 2>&1 || echo "  ENDED $?"; }

# Each twice, in turns. The first time a preset shows, macOS has yet to build
# its shaders for this program; the second time it remembers them.
echo "== changing presets, leave the Mac alone"
for turn in first again; do
    for way in metal angle; do
        echo "== $way, $turn time"
        limit 120 caffeinate -d build-$way/changes "$SIZE" Hero Aurora "Neon Tunnel" Ferrofluid Venation "Sovereign Lotus" \
            Koi Governor Torrent Loom Spillway Curtain
    done
done | tee out/changes.txt

echo "== speed"
p=(); for n in hero aurora neon-tunnel ferrofluid venation sovereign-lotus; do p+=("metal/src/presets/$n.json"); done
for turn in 1 2 3; do
    for size in "1920 1080" "2560 1440" "3840 2160"; do
        for way in metal angle; do
            echo "== $way $size"
            # shellcheck disable=SC2086
            limit 90 build-bench/bench-$way - $size 120 "${p[@]}"
        done
    done
done > out/speed.txt
awk '/^==/ {way = $2; size = $3 "x" $4; next} / whole / {for (i = 1; i < NF; ++i) if ($i == "whole") {s[size " " way] += $(i + 1); ++n[size " " way]}}
    /ENDED/ {print "  a run ended badly: " way " " size}
    END {for (k in s) printf "  %s: %.2f ms a frame\n", k, s[k] / n[k]}' out/speed.txt | sort | tee out/speed-summary.txt

echo "== has the graphics card hung?"
# Moments, not lines: one hang fills the log with reports. The log also has the
# line that starts this very search.
log show --start "$(cat out/start.txt)" --style compact --predicate 'eventMessage CONTAINS[c] "GPU hang"' \
    > out/log.txt 2>&1 || true
grep -v ' log\[' out/log.txt | grep -E '^20.*(GPU hang:|GPU Hang Error)' | awk '{print $2}' | cut -c1-8 | sort -u > out/hangs.txt || true
echo "  $(grep -c . out/hangs.txt || true) times"
rm -f trance-results.zip; zip -qr trance-results.zip out
echo "Done. Results: $AT/trance-results.zip"

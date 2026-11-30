#!/bin/sh
# Host capture tools (records the citro2d calls, then tools/render_shots.py composes them with the atlas).
# Usage: sh tools/host_shots.sh <harness: sandbox_shots|defense_shots|units_shots|screenshot> <outdir> [names...]
set -e
cd "$(dirname "$0")/.."
h=$1; out=$2; shift 2
mkdir -p build/host "$out"
${CXX:-g++} -std=gnu++17 -O2 -Isource -Ibuild/gen source/world.cpp source/sim.cpp source/units.cpp source/defense.cpp source/mapgen.cpp source/save.cpp \
  source/app.cpp source/font.cpp build/gen/content_gen.cpp tests/gfx_host.cpp tests/$h.cpp -o build/host/$h
./build/host/$h romfs "$out"
python3 -I tools/render_shots.py "$out" build/gfx build/gen "$@" | tail -1

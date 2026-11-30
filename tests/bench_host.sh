#!/bin/sh
# Runs the console benchmark flow on the host (shimmed libctru), to catch crashes before a console run.
set -e
cd "$(dirname "$0")/.."
python3 tools/embed_fixtures.py build/gen/fixtures_gen.hpp
mkdir -p build/host build/benchhost/bench
${CXX:-g++} -std=gnu++17 -O2 -g -DMDT_BENCH -Itests/benchshim -Isource -Ibuild/gen \
  source/world.cpp source/sim.cpp source/units.cpp source/defense.cpp source/mapgen.cpp source/save.cpp source/app.cpp source/font.cpp \
  build/gen/content_gen.cpp tests/gfx_host.cpp tests/host_test.cpp tests/bench_host.cpp bench/bench_3ds.cpp -o build/host/bench_host
./build/host/bench_host

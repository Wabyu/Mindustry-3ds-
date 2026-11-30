// Host backend for bench/bench_3ds.cpp (see tests/benchshim/3ds.h): gfx calls go to tests/gfx_host.cpp,
// the start screen is passed with A and the result screen closed with START.
#include <cstdio>
#include <string>
#include "platform.hpp"
namespace hostgfx { extern std::string out, romfs, data, lang; extern bool recording; }
namespace backend {
bool assetsOk = true;
static int calls = 0;
bool init() {
    hostgfx::romfs = "romfs"; hostgfx::data = "build/benchhost";
    std::remove("build/benchhost/bench/results.txt");
    return true;
}
void shutdown() {}
platform::Input readInput() {
    platform::Input in;
    calls++;
    if (calls == 1) in.down = platform::KA;        // start screen
    // result screen reached (results.txt written): close it
    if (FILE* f = std::fopen((hostgfx::data + "/bench/results.txt").c_str(), "r")) { std::fclose(f); in.down = platform::KStart; }
    return in;
}
void frameBegin() { hostgfx::out.clear(); }
void frameEnd() {}
void overlay(int) {}
const char* layerInfo() { return "host"; }
}

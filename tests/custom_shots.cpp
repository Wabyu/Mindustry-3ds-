// Host capture of lot 6 screens: custom game menu, a generated survival map with the wave preview.
#include <cstdio>
#include <string>
#include "app.hpp"
#include "gfx.hpp"
namespace hostgfx { extern std::string out, romfs, data, lang; extern bool recording; }
using namespace mdt;
static std::string outDir;
static void record(App& app, const char* name) {
    hostgfx::out.clear(); hostgfx::recording = true; app.draw(); hostgfx::recording = false;
    FILE* f = std::fopen((outDir + "/" + name + ".jsonl").c_str(), "w");
    if (f) { std::fwrite(hostgfx::out.data(), 1, hostgfx::out.size(), f); std::fclose(f); }
}
int main(int argc, char** argv) {
    hostgfx::romfs = argc > 1 ? argv[1] : "romfs";
    outDir = argc > 2 ? argv[2] : "build/custom";
    hostgfx::data = outDir;
    App app; app.init();
    app.frame(platform::Input{}, 1.f);
    app.customOpen = true; app.customSeed = 0x2a2a2a2a; app.customIndex = 3;
    record(app, "c01_custom_menu");
    app.customSeed = 1234567; app.customDiff = 1;
    app.startCustom(false);
    platform::Input none;
    for (int i = 0; i < 60 * 3; i++) app.frame(none, 1.f);
    app.toastTime = 0;
    record(app, "c02_survival_start");
    app.minimap = true; app.buildMinimap();
    record(app, "c03_survival_minimap");
    std::printf("recorded to %s\n", outDir.c_str());
    return 0;
}

// Floor cache and minimap layer check: the same scenes recorded with gfx layers (mode "cache") and
// without (mode "direct", as when the 3DS is out of VRAM). tools/compare_shots.py then requires the
// rendered screenshots to be identical pixel for pixel.
// Usage: cache_shots <romfs> <outdir> <cache|direct>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>
#include "app.hpp"
#include "gfx.hpp"

namespace hostgfx { extern std::string out, romfs, data, lang; extern bool recording, layers; }
using namespace mdt;

static std::string outDir;
static void record(App& app, const std::string& name) {
    hostgfx::out.clear(); hostgfx::recording = true; app.draw(); hostgfx::recording = false;
    FILE* f = std::fopen((outDir + "/" + name + ".jsonl").c_str(), "w");
    if (f) { std::fwrite(hostgfx::out.data(), 1, hostgfx::out.size(), f); std::fclose(f); }
}

int main(int argc, char** argv) {
    hostgfx::romfs = argc > 1 ? argv[1] : "romfs";
    outDir = argc > 2 ? argv[2] : "build/cache";
    hostgfx::layers = !(argc > 3 && std::string(argv[3]) == "direct");
    hostgfx::data = outDir;
    App app; app.init(); app.unlockAll(); app.autosaveMinutes = 0;
    app.frame(platform::Input{}, 1.f);
    const char* maps[] = {"groundZero", "frozenForest", "craters"};
    for (int m = 0; m < 3; m++) {
        std::vector<uint8_t> d;
        platform::readFile(platform::assetPath(std::string("maps/") + maps[m] + ".m3d"), d);
        app.game.loadMap(d, m); app.game.winWave = 0; app.game.waveTimer = false; app.screen = Screen::Game;
        Building* c = app.game.core(TeamSharded);
        app.camX = c->tx * tilesize; app.camY = c->ty * tilesize;
        platform::Input none;
        for (int i = 0; i < 30; i++) { app.frame(none, 1.f); app.draw(); }
        record(app, std::string(maps[m]) + "_core");
        // flight: a loop then a straight line, with a shot every 25 frames (chunks entering the view)
        for (int i = 0; i < 300; i++) {
            platform::Input in;
            float a = i * 6.2831853f / 150.f;
            if (i < 150) { in.stickX = std::cos(a); in.stickY = std::sin(a); } else { in.stickX = 1; in.stickY = 0.3f; }
            app.frame(in, 1.f);
            if (i % 25 == 24) { char nm[64]; std::snprintf(nm, sizeof nm, "%s_fly%03d", maps[m], i); record(app, nm); }
            else app.draw();
        }
        // teleport far away: the first frame draws directly, the next ones from the cache
        app.camX = app.game.width * tilesize * 0.3f; app.camY = app.game.height * tilesize * 0.7f;
        if (app.game.player >= 0) { app.game.units[app.game.player].x = app.camX; app.game.units[app.game.player].y = app.camY; }
        record(app, std::string(maps[m]) + "_jump0");
        app.draw();
        record(app, std::string(maps[m]) + "_jump2");
        // map edge: chunks partly outside the map
        app.camX = 20; app.camY = 20;
        if (app.game.player >= 0) { app.game.units[app.game.player].x = 20; app.game.units[app.game.player].y = 20; }
        app.draw(); app.draw();
        record(app, std::string(maps[m]) + "_edge");
        // building over props (boulders): the chunks they touched are redrawn
        int placed = 0;
        for (int y = 2; y < app.game.height - 2 && placed < 6; y++)
            for (int x = 2; x < app.game.width - 2 && placed < 6; x++) {
                Tile* t = app.game.tile(x, y);
                if (t->env && kBlocks[t->env].type == BType::Prop && t->build < 0) {
                    app.camX = x * tilesize; app.camY = y * tilesize;
                    app.draw(); app.draw();
                    app.game.addBuilding(B_copper_wall, x, y, TeamSharded, 0);
                    placed++;
                    app.draw(); app.draw();
                    char nm[64]; std::snprintf(nm, sizeof nm, "%s_prop%d", maps[m], placed);
                    record(app, nm);
                }
            }
        // minimap: rendered in shares, then shown from the layer
        app.minimap = true; app.miniTimer = 0;
        for (int i = 0; i < 12; i++) { app.frame(none, 1.f); app.draw(); }
        record(app, std::string(maps[m]) + "_minimap");
        app.minimap = false;
    }
    std::printf("%s: %u chunk renders\n", hostgfx::layers ? "cache" : "direct", app.chunkRenders);
    return 0;
}

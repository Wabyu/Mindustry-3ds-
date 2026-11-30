// Host capture of the lot 4b units: factories, additive reconstructor, mono mining, poly, mace, horizon.
// Usage: units_shots <romfs> <outdir>  (then tools/render_shots.py <outdir> build/gfx build/gen u01_units)
#include <cstdio>
#include <string>
#include "app.hpp"
#include "gfx.hpp"

namespace hostgfx { extern std::string out, romfs, data, lang; extern bool recording; }
using namespace mdt;

int main(int argc, char** argv) {
    hostgfx::romfs = argc > 1 ? argv[1] : "romfs";
    std::string outDir = argc > 2 ? argv[2] : "build/units";
    hostgfx::data = outDir;
    App app; app.init(); app.unlockAll();
    app.frame(platform::Input{}, 1.f);
    Game& g = app.game;
    g.width = 50; g.height = 34;
    g.tiles.assign((size_t)g.width * g.height, Tile{});
    for (auto& t : g.tiles) t.floor = B_metal_floor;
    for (int y = 24; y < 28; y++) for (int x = 30; x < 35; x++) g.tile(x, y)->ore = B_ore_copper;
    g.waveTimer = false; g.wavesEnabled = false; g.state = GameState::Playing; g.spawnPlayer = true;
    int core = g.addBuilding(B_core_shard, 40, 16, TeamSharded, 0);
    for (int i = 0; i < ITEM_COUNT; i++) g.builds[core].items.add(i, 500);
    int gf = g.addBuilding(B_ground_factory, 14, 16, TeamSharded, 0);
    int rc = g.addBuilding(B_additive_reconstructor, 17, 16, TeamSharded, 0);
    int af = g.addBuilding(B_air_factory, 14, 10, TeamSharded, 0);
    for (int b : {gf, rc, af}) { (void)b; }
    int bat = g.addBuilding(B_battery_large, 14, 19, TeamSharded, 0), bat2 = g.addBuilding(B_battery_large, 17, 19, TeamSharded, 0);
    int bat3 = g.addBuilding(B_battery_large, 14, 7, TeamSharded, 0);
    for (int b : {bat, bat2, bat3}) g.builds[b].powerStored = 50000;
    g.builds[gf].factorySelected = true; g.builds[gf].items.add(I_silicon, 20); g.builds[gf].items.add(I_lead, 20);
    g.builds[rc].items.add(I_silicon, 80); g.builds[rc].items.add(I_graphite, 80);
    g.builds[af].factorySelected = true; g.builds[af].plan = 1; g.builds[af].items.add(I_silicon, 60); g.builds[af].items.add(I_lead, 30);
    g.spawnUnit(U_mono, TeamSharded, 36 * tilesize, 22 * tilesize);
    g.spawnUnit(U_poly, TeamSharded, 26 * tilesize, 12 * tilesize);
    g.spawnUnit(U_horizon, TeamSharded, 30 * tilesize, 8 * tilesize);
    app.screen = Screen::Game;
    platform::Input none;
    for (int t = 0; t < 60 * 26; t++) app.frame(none, 1.f);
    app.camX = 24 * tilesize; app.camY = 17 * tilesize; app.cursorDX = app.cursorDY = 0; app.toastTime = 0;
    app.cursorTX = 17; app.cursorTY = 16; app.category = CatUnits; app.selected[CatUnits] = 0;
    hostgfx::out.clear(); hostgfx::recording = true; app.draw(); hostgfx::recording = false;
    FILE* f = std::fopen((outDir + "/u01_units.jsonl").c_str(), "w");
    if (f) { std::fwrite(hostgfx::out.data(), 1, hostgfx::out.size(), f); std::fclose(f); }
    int n[UNIT_COUNT] = {};
    for (auto& u : g.units) if (u.alive) n[u.type]++;
    std::printf("mace %d mono %d poly %d horizon %d; core copper %d\n", n[U_mace], n[U_mono], n[U_poly], n[U_horizon], (int)g.builds[core].items.amount[I_copper]);
    return 0;
}

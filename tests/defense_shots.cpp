// Host capture of the lot 3 defense blocks and the plastanium conveyor, in combat.
// Usage: defense_shots <romfs> <outdir>  (then tools/render_shots.py <outdir> build/gfx build/gen <names>)
#include <algorithm>
#include <cstdio>
#include <vector>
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
// link unless PowerNode.getNodeLinks already did it on placement (configure toggles)
static void link(Game& g, int node, int other) {
    auto& l = g.builds[node].links;
    if (std::find(l.begin(), l.end(), other) == l.end()) g.togglePowerLink(node, other);
}
static void feed(Game& g, int b, int item, int n) {
    Building fake; fake.alive = true; fake.block = B_router; fake.team = TeamSharded; fake.tx = g.builds[b].tx - 3; fake.ty = g.builds[b].ty;
    for (int i = 0; i < n; i++) if (g.acceptItem(g.builds[b], fake, item)) g.handleItem(g.builds[b], fake, item);
}

int main(int argc, char** argv) {
    hostgfx::romfs = argc > 1 ? argv[1] : "romfs";
    outDir = argc > 2 ? argv[2] : "build/defense";
    hostgfx::data = outDir;
    App app; app.init(); app.unlockAll();
    app.frame(platform::Input{}, 1.f);
    Game& g = app.game;
    g.width = 60; g.height = 40;
    g.tiles.assign((size_t)g.width * g.height, Tile{});
    for (auto& t : g.tiles) t.floor = B_metal_floor;
    for (int y = 0; y < g.height; y++) for (int x = 52; x < 60; x++) g.tile(x, y)->floor = B_shallow_water;
    g.spawns = {{57, 20}};
    g.waves = {{U_dagger, 0, 100, 1, 4, 12, 4.f, 0.f, 0.f}, {U_flare, 0, 100, 1, 2, 8, 2.f, 0.f, 0.f}};
    g.waveSpacing = 99999; g.wavetime = 99999; g.waveTimer = false; g.wavesEnabled = true; g.winWave = 0;
    g.state = GameState::Playing; g.spawnPlayer = true;
    int core = g.addBuilding(B_core_shard, 6, 20, TeamSharded, 0);
    for (int i = 0; i < ITEM_COUNT; i++) g.builds[core].items.add(i, 2000);
    // power: two large batteries and a lattice of nodes; every consumer is linked to a node in laser range
    int bat = g.addBuilding(B_battery_large, 14, 30, TeamSharded, 0);
    int bat2 = g.addBuilding(B_battery_large, 14, 10, TeamSharded, 0);
    g.builds[bat].powerStored = g.builds[bat2].powerStored = 1e6f;
    std::vector<int> nodes;
    for (auto p : {std::pair<int, int>{18, 30}, {23, 29}, {28, 29}, {18, 10}, {23, 11}, {28, 11}, {20, 15}, {20, 25}, {24, 22}})
        nodes.push_back(g.addBuilding(B_power_node, p.first, p.second, TeamSharded, 0));
    // turrets on the front line (x 30..33)
    int lancer = g.addBuilding(B_lancer, 30, 26, TeamSharded, 0);
    int arc = g.addBuilding(B_arc, 30, 23, TeamSharded, 0);
    int salvo = g.addBuilding(B_salvo, 30, 20, TeamSharded, 0);
    int scorch = g.addBuilding(B_scorch, 33, 18, TeamSharded, 0);
    int parallax = g.addBuilding(B_parallax, 30, 16, TeamSharded, 0);
    int segment = g.addBuilding(B_segment, 30, 13, TeamSharded, 0);
    feed(g, salvo, I_graphite, 10); feed(g, scorch, I_coal, 10);
    g.builds[salvo].liquid = L_water; g.builds[salvo].liquidAmount = 20;
    // projectors behind the line
    int mender = g.addBuilding(B_mender, 27, 21, TeamSharded, 0);
    int mendp = g.addBuilding(B_mend_projector, 26, 17, TeamSharded, 0);
    int od = g.addBuilding(B_overdrive_projector, 26, 24, TeamSharded, 0);
    int fp = g.addBuilding(B_force_projector, 22, 20, TeamSharded, 0);
    auto wire = [&](int t) {
        for (int n : nodes) if (std::find(g.builds[n].links.begin(), g.builds[n].links.end(), t) != g.builds[n].links.end()) return;
        for (int n : nodes) if (g.powerLinkValid(g.builds[n], g.builds[t], true)) { g.togglePowerLink(n, t); return; }
        std::printf("not powered: %s\n", kBlocks[g.builds[t].block].name);
    };
    for (int t : {bat, bat2}) wire(t);
    for (size_t k = 0; k + 1 < nodes.size(); k++) if (k != 2) link(g, nodes[k], nodes[k + 1]);
    link(g, nodes[0], nodes[7]); link(g, nodes[3], nodes[6]); link(g, nodes[6], nodes[8]); link(g, nodes[7], nodes[8]);
    for (int t : {lancer, arc, parallax, segment, mender, mendp, od, fp}) wire(t);
    feed(g, mendp, I_phase_fabric, 2);
    // advanced walls in front
    const int16_t walls[] = {B_plastanium_wall, B_thorium_wall, B_phase_wall, B_surge_wall};
    for (int y = 12; y <= 28; y++) g.addBuilding(walls[(y / 2) % 4], 36, y, TeamSharded, 0);
    g.addBuilding(B_plastanium_wall_large, 38, 26, TeamSharded, 0);
    g.addBuilding(B_thorium_wall_large, 38, 22, TeamSharded, 0);
    g.addBuilding(B_phase_wall_large, 38, 18, TeamSharded, 0);
    g.addBuilding(B_surge_wall_large, 38, 14, TeamSharded, 0);
    // plastanium conveyor: unloader on the core -> stacks -> container
    g.addBuilding(B_unloader, 8, 23, TeamSharded, 0);
    for (int y = 24; y <= 33; y++) g.addBuilding(B_plastanium_conveyor, 8, y, TeamSharded, 1);
    g.addBuilding(B_container, 8, 34, TeamSharded, 0);
    app.screen = Screen::Game;
    platform::Input none;
    for (int t = 0; t < 120; t++) app.frame(none, 1.f);
    auto at = [&](float x, float y) { app.camX = x * tilesize; app.camY = y * tilesize; app.cursorDX = 0; app.cursorDY = 0; app.toastTime = 0; };
    at(30, 20); app.cursorTX = 22; app.cursorTY = 20; app.category = CatTurret; app.selected[CatTurret] = 0;
    record(app, "d01_idle");
    g.runWave(); g.runWave();
    int coal = g.addBuilding(B_container, 40, 34, TeamSharded, 0);  // coal store set on fire: fires spread on it
    g.builds[coal].items.add(I_coal, 300);
    g.createFire(40, 34);
    bool gotLaser = false, gotBolt = false;
    int shot = 2;
    for (int t = 0; t < 60 * 16; t++) {
        g.builds[salvo].liquid = L_water; g.builds[salvo].liquidAmount = 20;
        if (g.builds[salvo].totalAmmo < 8) feed(g, salvo, I_graphite, 5);
        if (g.builds[scorch].totalAmmo < 8) feed(g, scorch, I_coal, 5);
        app.frame(none, 1.f);
        bool laser = false;
        for (auto& e : g.effects) if (e.kind == 3 && e.time < 3) laser = true;
        if (laser && !gotLaser) { gotLaser = true; at(34, 24); record(app, "d05_laser"); }
        if (!g.bolts.empty() && !gotBolt) { gotBolt = true; at(34, 21); record(app, "d06_lightning"); }
        if (t == 60 * 5) {
            at(40, 30); record(app, "d07_fire");
            std::printf("t=10s: container %s hp %.0f, %d fires\n", g.builds[coal].alive ? "alive" : "dead", g.builds[coal].health, (int)g.fires.size());
        }
        if (t == 60 * 6 || t == 60 * 9 || t == 60 * 12) {
            char nm[32]; std::snprintf(nm, sizeof nm, "d%02d_combat", shot++);
            at(34, 20); app.cursorTX = 22; app.cursorTY = 20;
            record(app, nm);
        }
    }
    // sheets
    struct Sheet { const char* name; int x, y; };
    const Sheet sheets[] = {{"d10_sheet_force", 22, 20}, {"d11_sheet_mender", 26, 17}, {"d12_sheet_lancer", 30, 26},
                            {"d13_sheet_overdrive", 26, 24}, {"d14_sheet_plastanium", 8, 28}};
    for (auto& s : sheets) { at(s.x + 4, s.y); app.cursorTX = s.x; app.cursorTY = s.y; record(app, s.name); }
    at(10, 28); app.cursorTX = 8; app.cursorTY = 28;
    record(app, "d15_plastanium");
    std::printf("recorded to %s\n", outDir.c_str());
    return 0;
}

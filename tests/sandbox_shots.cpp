// Host "sandbox" session: free map, abundant resources, every block placed, interfaces recorded.
// Usage: sandbox_shots <romfs> <outdir>
#include <algorithm>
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
    outDir = argc > 2 ? argv[2] : "build/sandbox";
    hostgfx::data = outDir;
    App app; app.init(); app.unlockAll();
    app.frame(platform::Input{}, 1.f);
    record(app, "01_menu");

    Game& g = app.game;
    g.width = 70; g.height = 45;
    g.tiles.assign((size_t)g.width * g.height, Tile{});
    for (auto& t : g.tiles) t.floor = B_metal_floor;
    for (int y = 0; y < g.height; y++) for (int x = 0; x < 8; x++) g.tile(x, y)->floor = (x < 4 ? B_deep_water : B_shallow_water);
    for (int y = 30; y < 34; y++) for (int x = 20; x < 26; x++) g.tile(x, y)->ore = B_ore_copper;
    for (int y = 30; y < 33; y++) for (int x = 30; x < 33; x++) g.tile(x, y)->ore = B_ore_titanium;
    g.spawns = {{65, 40}};
    g.waves = {{U_dagger, 0, 100, 1, 2, 10, 2.f, 0.f, 0.f}, {U_flare, 1, 100, 2, 1, 6, 3.f, 0.f, 0.f}};
    g.waveSpacing = 3600; g.wavetime = 3600; g.waveTimer = true; g.wavesEnabled = true; g.winWave = 0;
    g.sector = 0; g.state = GameState::Playing; g.spawnPlayer = true;
    int core = g.addBuilding(B_core_shard, 35, 22, TeamSharded, 0);
    for (int i = 0; i < ITEM_COUNT; i++) g.builds[core].items.add(i, 3000);  // sandbox stock

    // industry row with power and liquids
    int bat = g.addBuilding(B_battery_large, 12, 12, TeamSharded, 0);
    g.builds[bat].powerStored = 50000;
    int node = g.addBuilding(B_power_node, 16, 14, TeamSharded, 0);
    int mix = g.addBuilding(B_cryofluid_mixer, 18, 12, TeamSharded, 0);
    int reac = g.addBuilding(B_thorium_reactor, 22, 12, TeamSharded, 0);
    int sep = g.addBuilding(B_separator, 26, 12, TeamSharded, 0);
    int press = g.addBuilding(B_spore_press, 18, 16, TeamSharded, 0);
    int steam = g.addBuilding(B_steam_generator, 10, 26, TeamSharded, 0);  // fed by its own pump below
    int node2 = g.addBuilding(B_power_node, 21, 14, TeamSharded, 0);
    g.togglePowerLink(node, node2);
    for (int t : {mix, reac, press}) g.togglePowerLink(node, t);
    g.togglePowerLink(node2, sep);
    g.builds[mix].items.add(I_titanium, 10); g.builds[reac].items.add(I_thorium, 25);
    g.builds[press].items.add(I_spore_pod, 10); g.builds[steam].items.add(I_coal, 10);
    // water line
    g.addBuilding(B_mechanical_pump, 6, 16, TeamSharded, 0);
    for (int x = 7; x <= 17; x++) if (!g.buildAt(x, 16)) g.addBuilding(B_conduit, x, 16, TeamSharded, 0);
    g.addBuilding(B_mechanical_pump, 6, 26, TeamSharded, 0);
    for (int x = 7; x <= 9; x++) g.addBuilding(B_conduit, x, 26, TeamSharded, 0);
    // drills and belts into the core
    g.addBuilding(B_mechanical_drill, 20, 30, TeamSharded, 0);
    int ld = g.addBuilding(B_laser_drill, 31, 31, TeamSharded, 0);
    int bat2 = g.addBuilding(B_battery_large, 31, 34, TeamSharded, 0);  // touches the drill's top edge
    g.builds[bat2].powerStored = 50000; (void)ld;
    for (int x = 22; x <= 33; x++) if (!g.buildAt(x, 29)) g.addBuilding(x < 28 ? B_conveyor : B_titanium_conveyor, x, 29, TeamSharded, 0);
    for (int y = 29; y >= 24; y--) if (!g.buildAt(34, y)) g.addBuilding(B_conveyor, 34, y, TeamSharded, 3);
    int sorter = g.addBuilding(B_sorter, 30, 26, TeamSharded, 0);
    int un = g.addBuilding(B_unloader, 38, 22, TeamSharded, 0);
    g.builds[un].sortItem = I_graphite;
    for (int x = 39; x <= 44; x++) g.addBuilding(B_armored_conveyor, x, 22, TeamSharded, 0);
    int duo1 = g.addBuilding(B_duo, 46, 22, TeamSharded, 0);
    g.addBuilding(B_scatter, 46, 26, TeamSharded, 0);
    g.addBuilding(B_hail, 46, 18, TeamSharded, 0);
    for (int y = 15; y <= 29; y++) g.addBuilding(B_titanium_wall, 50, y, TeamSharded, 0);
    int solar = g.addBuilding(B_solar_panel, 40, 30, TeamSharded, 0); (void)solar;
    g.addBuilding(B_liquid_tank, 10, 20, TeamSharded, 0);

    app.screen = Screen::Game;
    platform::Input none;
    for (int t = 0; t < 60 * 8; t++) {
        g.builds[mix].liquid = L_water; g.builds[mix].liquidAmount = 10;
        g.builds[reac].liquid = L_cryofluid; g.builds[reac].liquidAmount = 30;
        g.builds[sep].liquid = L_slag; g.builds[sep].liquidAmount = 10;
        app.frame(none, 1.f);
    }
    app.toastTime = 0;
    auto at = [&](float x, float y) { app.camX = x * tilesize; app.camY = y * tilesize; app.cursorDX = 0; app.cursorDY = 0; };

    // main view: base, HUD, palette
    at(24, 18); app.cursorTX = 30; app.cursorTY = 20; app.category = CatCrafting; app.selected[CatCrafting] = 0;
    record(app, "02_base_palette");
    // palette pages of every category
    int n = 3;
    for (int c = 0; c < CAT_COUNT; c++) {
        auto list = app.blocksIn(c);
        if (list.empty()) continue;
        for (int page = 0; page * 21 < (int)list.size(); page++) {
            app.category = c; app.selected[c] = page * 21;
            char nm[48]; std::snprintf(nm, sizeof nm, "%02d_palette_c%d_p%d", n++, c, page + 1);
            record(app, nm);
        }
    }
    // block sheets (cursor on buildings)
    struct Sheet { const char* name; int x, y; };
    const Sheet sheets[] = {{"30_sheet_reactor", 22, 12}, {"31_sheet_mixer", 18, 12}, {"32_sheet_separator", 26, 12},
                            {"33_sheet_laser_drill", 31, 31}, {"34_sheet_duo", 46, 22}, {"35_sheet_steam", 10, 26}};
    for (auto& s : sheets) { at(s.x, s.y); app.cursorTX = s.x; app.cursorTY = s.y; record(app, s.name); }
    (void)duo1;
    // configuration: sorter item grid, power node links
    at(30, 26); app.configuring = sorter; app.cursorTX = 30; app.cursorTY = 26; g.builds[sorter].sortItem = I_copper;
    record(app, "40_config_sorter");
    at(16, 14); app.configuring = node; app.cursorTX = 16; app.cursorTY = 14;
    record(app, "41_config_node");
    app.configuring = -1;
    // combat: next wave, wait for contact near the defences
    g.runWave(); g.runWave();
    for (int t = 0; t < 60 * 25; t++) {
        g.builds[reac].liquid = L_cryofluid; g.builds[reac].liquidAmount = 30;
        app.frame(none, 1.f);
    }
    at(50, 24); app.cursorTX = 46; app.cursorTY = 22; app.category = CatTurret; app.selected[CatTurret] = 0; app.toastTime = 0;
    record(app, "50_combat");
    // reactor overheat alert
    g.builds[reac].liquidAmount = 0; g.builds[reac].liquid = -1; g.builds[reac].heat = 0.6f;
    at(22, 12); app.cursorTX = 22; app.cursorTY = 12;
    record(app, "51_reactor_alert");
    g.builds[reac].heat = 0; g.builds[reac].liquid = L_cryofluid; g.builds[reac].liquidAmount = 30;
    // schematic mode: copy of the industry row, rotated once, previewed under the cursor
    app.mode = Mode::Schematic; app.schem = rotateSchematic(g.copySchematic(16, 10, 28, 17));
    at(40, 12); app.cursorTX = 40; app.cursorTY = 12;
    record(app, "70_schematic");
    app.mode = Mode::Build; app.schem = Schematic{};
    // minimap (MinimapFragment), with a fly-to order
    app.minimap = true; app.buildMinimap(); g.autoX = 60 * tilesize; g.autoY = 40 * tilesize;
    record(app, "75_minimap");
    app.minimap = false; g.autoX = g.autoY = -1;
    // database (DatabaseDialog / ContentInfoDialog): a turret, an item, a unit
    {
        app.screen = Screen::Database;
        app.dbTab = 0; auto bl = app.dbEntries(0);
        app.dbIndex = (int)(std::find(bl.begin(), bl.end(), (int)B_lancer) - bl.begin());
        platform::Input none2; app.updateDatabase(none2);
        record(app, "80_database_block");
        app.dbTab = 1; app.dbIndex = I_thorium; app.dbScroll = 0; app.updateDatabase(none2);
        record(app, "81_database_item");
        app.dbTab = 2; app.dbIndex = U_poly; app.dbScroll = 0; app.updateDatabase(none2);
        record(app, "82_database_unit");
        app.screen = Screen::Game;
    }
    // pause screen
    app.perf.fps = 0; app.screen = Screen::Pause; app.pauseIndex = 0;
    record(app, "60_pause");
    std::printf("recorded to %s\n", outDir.c_str());
    return 0;
}

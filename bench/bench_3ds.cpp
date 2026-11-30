// Mindustry 3DS benchmark (mindustry-3ds-bench.3dsx): everything a console session must measure,
// in one run, with the results written to SD:/3ds/mindustry-3ds/bench/.
//   1. the host regression suite (tests/host_test.cpp) executed on the ARM11 itself
//   2. loading: atlas, the five official maps, a save / reload round trip on the SD card
//   3. rendered performance scenes: simulation, CPU draw, GPU time and frame rate
//   4. memory: application heap in use, free application / linear / VRAM memory
// It never touches the player's sector saves: maps are loaded directly, autosave is off.
#include <3ds.h>
#include <citro3d.h>
#include <malloc.h>
#include <sys/stat.h>
#include <algorithm>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>
#include "app.hpp"
#include "gfx.hpp"
#include "save.hpp"
#include "sprites_gen.hpp"

namespace backend {
extern bool assetsOk;
bool init();
void shutdown();
platform::Input readInput();
void frameBegin();
void frameEnd();
void overlay(int screen);
const char* layerInfo();
}
int mdt_host_test_main(int argc, char** argv);

using namespace mdt;
static constexpr float kZoom = 2.f;  // app.cpp: screen pixels per world unit

namespace {
std::string kDirStr;  // platform::dataPath("bench"): SD:/3ds/mindustry-3ds/bench on the console
const char* kDir = "";
std::vector<std::string> report;  // results.txt, also shown at the end
bool aborted = false;

uint64_t nowUs() { return svcGetSystemTick() / (SYSCLOCK_ARM11 / 1000000ULL); }
size_t heapUsed() { return mallinfo().uordblks; }

void line(const char* fmt, ...) __attribute__((format(printf, 1, 2)));
void line(const char* fmt, ...) {
    char b[256];
    va_list ap; va_start(ap, fmt); std::vsnprintf(b, sizeof b, fmt, ap); va_end(ap);
    report.push_back(b);
}

// a frame with only text (status screens between the phases)
void statusFrame(const std::string& title, const std::string& body) {
    backend::frameBegin();
    gfx::begin(gfx::Top, 0x000000ff);
    gfx::text(200, 90, 0.7f, 0xffd37fff, title.c_str(), 1);
    gfx::text(200, 130, 0.42f, 0xffffffff, body.c_str(), 1);
    gfx::begin(gfx::Bottom, 0x000000ff);
    gfx::text(160, 110, 0.42f, 0xa0a0a0ff, "START : interrompre", 1);
    backend::frameEnd();
}

bool startPressed() {
    platform::Input in = backend::readInput();
    if (in.down & platform::KStart) aborted = true;
    return aborted;
}

// ---------------------------------------------------------------- 1. regression suite on the console
void runTests() {
    statusFrame("1/4  Tests de simulation", "suite tests/host_test.cpp sur l'ARM11 (environ 1 min)");
    std::string path = std::string(kDir) + "/tests.txt";
    FILE* f = std::freopen(path.c_str(), "w", stdout);
    uint64_t t0 = nowUs();
    std::string root = platform::assetPath("");  // "romfs:/" on the console
    if (!root.empty() && root.back() == '/') root.pop_back();
    std::vector<char> a1v(root.begin(), root.end()); a1v.push_back(0);
    char a0[] = "bench"; char* a1 = a1v.data();
    char* argv[] = {a0, a1, nullptr};
    int rc = mdt_host_test_main(2, argv);
    double s = (nowUs() - t0) / 1e6;
    std::fflush(stdout);
    if (f) std::fclose(stdout);
    int pass = 0, fail = 0;
    std::vector<std::string> fails;
    if (FILE* r = std::fopen(path.c_str(), "r")) {
        char b[512];
        while (std::fgets(b, sizeof b, r)) {
            if (!std::strncmp(b, "PASS", 4)) pass++;
            if (!std::strncmp(b, "FAIL", 4)) { fail++; if (fails.size() < 8) fails.push_back(b); }
        }
        std::fclose(r);
    }
    line("[tests] %d PASS, %d FAIL, code %d, %.1f s (detail: bench/tests.txt)", pass, fail, rc, s);
    for (auto& x : fails) { std::string y = x; while (!y.empty() && (y.back() == '\n' || y.back() == '\r')) y.pop_back(); line("  %s", y.c_str()); }
}

// ---------------------------------------------------------------- 2. loading and SD
void runLoading() {
    statusFrame("2/4  Chargements", "cartes officielles, sauvegarde et relecture sur la SD");
    for (int s = 0; s < SECTOR_COUNT && !aborted; s++) {
        std::vector<uint8_t> d;
        uint64_t t0 = nowUs();
        bool ok = platform::readFile(platform::assetPath(std::string("maps/") + kSectors[s].name + ".m3d"), d);
        uint64_t t1 = nowUs();
        Game g;
        ok = ok && g.loadMap(d, s);
        uint64_t t2 = nowUs();
        g.updateFlowField();
        uint64_t t3 = nowUs();
        int n = 0; for (auto& b : g.builds) if (b.alive) n++;
        line("[map] %-18s %dx%d %s  read %.1f ms  load %.1f ms  flow field %.1f ms  (%d buildings)", kSectors[s].name, g.width, g.height,
             ok ? "ok" : "FAILED", (t1 - t0) / 1000.0, (t2 - t1) / 1000.0, (t3 - t2) / 1000.0, n);
    }
    // save / reload round trip of a loaded generated game, on the SD card (benchmark folder only)
    Game g;
    g.generateMap(1234567, 1, 1);
    for (int i = 0; i < 600; i++) g.update(1.f);
    uint64_t t0 = nowUs();
    auto bytes = saveGame(g);
    uint64_t t1 = nowUs();
    std::string path = std::string(kDir) + "/roundtrip.sav";
    bool w = platform::writeFileAtomic(path, bytes);
    uint64_t t2 = nowUs();
    std::vector<uint8_t> back;
    bool r = platform::readFile(path, back) && back == bytes;
    uint64_t t3 = nowUs();
    Game h;
    bool l = loadGame(h, back);
    uint64_t t4 = nowUs();
    line("[save] %u bytes  serialize %.1f ms  write SD %.1f ms %s  read SD %.1f ms %s  load %.1f ms %s",
         (unsigned)bytes.size(), (t1 - t0) / 1000.0, (t2 - t1) / 1000.0, w ? "ok" : "FAILED", (t3 - t2) / 1000.0, r ? "ok" : "FAILED",
         (t4 - t3) / 1000.0, l ? "ok" : "FAILED");
    std::remove(path.c_str());
}

// ---------------------------------------------------------------- 3. scenes
struct Stats {
    std::vector<float> sim, draw, wait, gpu, frame;
    size_t heapMax = 0;
};

float avg(const std::vector<float>& v) { double s = 0; for (float x : v) s += x; return v.empty() ? 0 : (float)(s / v.size()); }
float pct(std::vector<float> v, float p) { if (v.empty()) return 0; std::sort(v.begin(), v.end()); return v[std::min(v.size() - 1, (size_t)(p * v.size()))]; }

// Scripted movement while measuring: the camera must scroll as in play (new tiles enter the view
// every frame). 0 still, 1 circle (the player flies a loop of ~18 tiles radius, 5 s per turn),
// 2 sweep (straight across the map, turning back at the edges)
enum Move { Still = 0, Circle = 1, Sweep = 2 };

static platform::Input moveInput(App& app, int move, int i, float& dirX) {
    platform::Input in;
    if (move == Circle) {
        float a = i * 6.2831853f / 300.f;
        in.stickX = std::cos(a); in.stickY = std::sin(a);
    } else if (move == Sweep) {
        float halfW = gfx::TopW / 2.f / kZoom;
        if (app.camX > app.game.width * tilesize - halfW - 2 * tilesize) dirX = -1;
        if (app.camX < halfW + 2 * tilesize) dirX = 1;
        in.stickX = dirX; in.stickY = 0.35f * std::sin(i * 6.2831853f / 480.f);
    }
    // no player unit (factory): pan the camera at a flying unit's speed instead
    if (move != Still && app.game.player < 0) { app.camX += in.stickX * 2.5f; app.camY += in.stickY * 2.5f; }
    return in;
}

void measure(App& app, const char* name, int frames, bool simulate = true, int move = Still) {
    if (aborted) return;
    Stats st;
    platform::Input none;
    float dirX = 1;
    int startTX = (int)(app.camX / tilesize), startTY = (int)(app.camY / tilesize);
    app.drawClock = nowUs;
    for (auto& d : app.drawUs) d = 0;
    for (auto& d : app.drawCallsPart) d = 0;
    uint32_t renders0 = app.chunkRenders;
    int drawFrames = 0;
    app.game.profileClock = nowUs;
    for (auto& p : app.game.profile) p = 0;
    app.game.profileTicks = 0;
    uint64_t last = nowUs();
    for (int i = 0; i < frames + 60 && !aborted; i++) {
        uint64_t t0 = nowUs();
        if (simulate) app.frame(moveInput(app, move, i, dirX), 1.f);  // fixed step: the cost of one 60 Hz tick per frame
        uint64_t t1 = nowUs();
        backend::frameBegin();          // waits for the previous frame (C3D_FRAME_SYNCDRAW): not draw time
        uint64_t t1b = nowUs();
        app.draw();
        uint64_t t2 = nowUs();
        // progress overlay on the top screen
        backend::overlay(0);
        char b[96];
        std::snprintf(b, sizeof b, "%s  %d/%d", name, std::max(0, i - 60), frames);
        gfx::rect(0, 224, 400, 16, 0x000000c0);
        gfx::text(4, 225, 0.38f, 0xffd37fff, b);
        backend::frameEnd();
        uint64_t t3 = nowUs();
        if (i == 59) { for (auto& p : app.game.profile) p = 0; app.game.profileTicks = 0; for (auto& d : app.drawUs) d = 0; for (auto& d : app.drawCallsPart) d = 0; renders0 = app.chunkRenders; }
        if (i >= 60) drawFrames++;
        if (i >= 60) {  // the first second warms caches and fills belts
            st.sim.push_back((t1 - t0) / 1000.f);
            st.draw.push_back((t2 - t1b) / 1000.f);
            st.wait.push_back((t1b - t1) / 1000.f);
            st.gpu.push_back(C3D_GetDrawingTime());
            st.frame.push_back((t3 - last) / 1000.f);
            st.heapMax = std::max(st.heapMax, heapUsed());
        }
        last = t3;
        startPressed();
    }
    if (st.frame.empty()) return;
    Game& pg = app.game;
    int over33 = 0, over17 = 0;
    for (float f : st.frame) { if (f > 34.f) over33++; if (f > 17.5f) over17++; }
    Game& g = app.game;
    int nb = 0, nu = 0, nbul = 0;
    for (auto& x : g.builds) if (x.alive) nb++;
    for (auto& x : g.units) if (x.alive) nu++;
    for (auto& x : g.bullets) if (x.alive) nbul++;
    float fps = 1000.f / avg(st.frame);
    line("[scene] %s", name);
    line("  FPS %.1f  frame avg %.1f / p95 %.1f / max %.1f ms  (>16.7 ms: %d%%, >33 ms: %d%%)", fps, avg(st.frame), pct(st.frame, 0.95f),
         pct(st.frame, 1.f), over17 * 100 / (int)st.frame.size(), over33 * 100 / (int)st.frame.size());
    line("  sim avg %.2f / max %.2f ms   draw CPU avg %.2f / max %.2f ms   vsync wait %.2f ms   GPU avg %.2f ms", avg(st.sim),
         pct(st.sim, 1.f), avg(st.draw), pct(st.draw, 1.f), avg(st.wait), avg(st.gpu));
    if (pg.profileTicks > 0) {
        float k = 1.f / (1000.f * pg.profileTicks);
        line("  sim by phase (ms/tick): power %.2f  buildings %.2f  flow field %.2f  units %.2f  bullets %.2f  fires+fx %.2f",
             pg.profile[0] * k, pg.profile[1] * k, pg.profile[2] * k, pg.profile[3] * k, pg.profile[4] * k, pg.profile[5] * k);
    }
    if (app.drawUs[0] + app.drawUs[1] + app.drawUs[2] > 0 && drawFrames > 0) {
        float k = 1.f / (1000.f * drawFrames);
        line("  draw by part (ms/frame): world %.2f  HUD %.2f  bottom screen %.2f", app.drawUs[0] * k, app.drawUs[1] * k, app.drawUs[2] * k);
        float n = 1.f / drawFrames;
        line("  draw calls per frame: world %.0f  HUD %.0f  bottom screen %.0f   floor chunks rendered: %u", app.drawCallsPart[0] * n,
             app.drawCallsPart[1] * n, app.drawCallsPart[2] * n, app.chunkRenders - renders0);
    }
    if (move != Still) line("  moving: %s, camera tile %d,%d -> %d,%d, player %s", move == Circle ? "loop" : "sweep", startTX, startTY,
                            (int)(app.camX / tilesize), (int)(app.camY / tilesize), app.game.player >= 0 ? "flying" : "none (camera pan)");
    app.drawClock = nullptr;
    line("  %d buildings, %d units, %d bullets, %d fires   heap max %u KiB", nb, nu, nbul, (int)g.fires.size(), (unsigned)(st.heapMax / 1024));
}

void resetGame(App& app) {
    app.game = Game{};
    app.screen = Screen::Game;
    app.configuring = -1; app.minimap = false; app.toastTime = 0;
}

void centerOn(App& app, int tx, int ty) { app.camX = tx * tilesize; app.camY = ty * tilesize; app.cursorDX = app.cursorDY = 0; }

void sceneGroundZero(App& app) {
    resetGame(app);
    std::vector<uint8_t> d;
    platform::readFile(platform::assetPath("maps/groundZero.m3d"), d);
    app.game.loadMap(d, 0);
    app.game.winWave = 0;
    if (Building* c = app.game.core(TeamSharded)) centerOn(app, c->tx, c->ty);
    measure(app, "Ground Zero (carte officielle, debut)", 300);
    measure(app, "Ground Zero en vol (boucle autour du noyau)", 600, true, Circle);
}

void sceneFactory(App& app) {
    // tests/bench.cpp: 30 drill lines into belts (1710 belts), 15 pump lines (540 conduits)
    resetGame(app);
    Game& g = app.game;
    g.width = 120; g.height = 80; g.tiles.assign(120 * 80, Tile{});
    for (auto& t : g.tiles) t.floor = B_stone;
    g.spawnPlayer = false; g.waveTimer = false; g.state = GameState::Playing;
    int core = g.addBuilding(B_core_shard, 110, 40, TeamSharded, 0);
    g.builds[core].items.add(I_coal, 3000);
    for (int row = 0; row < 30; row++) {
        int y = 2 + row * 2;
        for (int x = 2; x <= 3; x++) g.tile(x, y)->ore = B_ore_copper, g.tile(x, y + 1)->ore = B_ore_copper;
        g.addBuilding(B_mechanical_drill, 2, y, TeamSharded, 0);
        for (int x = 4; x <= 60; x++) g.addBuilding(x % 2 ? B_conveyor : B_titanium_conveyor, x, y, TeamSharded, 0);
    }
    for (int row = 0; row < 15; row++) {
        int y = 2 + row * 5;
        g.tile(64, y)->floor = B_shallow_water;
        g.addBuilding(B_mechanical_pump, 64, y, TeamSharded, 0);
        for (int x = 65; x <= 100; x++) g.addBuilding(B_conduit, x, y, TeamSharded, 0);
        g.addBuilding(B_liquid_tank, 102, y + 1, TeamSharded, 0);
    }
    for (int i = 0; i < 300; i++) g.update(1.f);
    centerOn(app, 30, 30);
    measure(app, "Base industrielle (2311 batiments, tapis pleins)", 300);
    measure(app, "Base industrielle en mouvement (camera qui traverse)", 600, true, Sweep);
}

void sceneCombat(App& app) {
    // lot 3 defenses under a large wave: lasers, lightning, flames, shield, fires
    resetGame(app);
    Game& g = app.game;
    g.width = 70; g.height = 44; g.tiles.assign(70 * 44, Tile{});
    for (auto& t : g.tiles) t.floor = B_metal_floor;
    g.spawns = {{66, 22}};
    g.waves = {{U_dagger, 0, 999, 1, 10, 40, 1.f, 0.f, 0.f}, {U_flare, 0, 999, 1, 6, 30, 1.f, 0.f, 0.f}, {U_mace, 0, 999, 1, 2, 10, 1.f, 0.f, 0.f}};
    g.waveTimer = false; g.winWave = 0; g.state = GameState::Playing; g.spawnPlayer = true;
    int core = g.addBuilding(B_core_shard, 6, 22, TeamSharded, 0);
    for (int i = 0; i < ITEM_COUNT; i++) g.builds[core].items.add(i, 3000);
    for (int y = 6; y <= 38; y += 8) {
        int bat = g.addBuilding(B_battery_large, 24, y, TeamSharded, 0);
        g.builds[bat].powerStored = 1e7f;
        int t1 = g.addBuilding(B_lancer, 27, y, TeamSharded, 0);
        int t2 = g.addBuilding(B_arc, 26, y + 2, TeamSharded, 0);
        int t3 = g.addBuilding(B_salvo, 27, y + 3, TeamSharded, 0);
        g.builds[t3].ammo.push_back({I_graphite, 400}); g.builds[t3].totalAmmo = 400;
        (void)t1; (void)t2;
        int sc = g.addBuilding(B_scorch, 29, y + 1, TeamSharded, 0);
        g.builds[sc].ammo.push_back({I_coal, 400}); g.builds[sc].totalAmmo = 400;
    }
    int fbat = g.addBuilding(B_battery_large, 18, 22, TeamSharded, 0);
    g.builds[fbat].powerStored = 1e7f;
    g.addBuilding(B_force_projector, 21, 22, TeamSharded, 0);
    for (int y = 4; y <= 40; y++) g.addBuilding(y % 3 ? B_titanium_wall : B_surge_wall, 33, y, TeamSharded, 0);
    for (int i = 0; i < 6; i++) g.createFire(40 + i, 10 + i * 4);
    g.wave = 8; g.runWave(); g.runWave();
    centerOn(app, 30, 22);
    measure(app, "Combat (lasers, eclairs, bouclier, feux, ~50 ennemis)", 600, true, Circle);
}

void sceneUnits(App& app) {
    // unit stress: the 160 unit budget, ground and air, allied and enemy
    resetGame(app);
    Game& g = app.game;
    g.width = 80; g.height = 60; g.tiles.assign(80 * 60, Tile{});
    for (auto& t : g.tiles) t.floor = B_stone;
    g.waveTimer = false; g.winWave = 0; g.state = GameState::Playing; g.spawnPlayer = true;
    g.addBuilding(B_core_shard, 6, 30, TeamSharded, 0);
    for (int i = 0; i < 70; i++) g.spawnUnit(i % 3 ? U_dagger : U_flare, TeamCrux, (60 + (i % 10) * 1.5f) * tilesize, (10 + (i / 10) * 5) * tilesize);
    for (int i = 0; i < 70; i++) g.spawnUnit(i % 2 ? U_dagger : U_mace, TeamSharded, (20 + (i % 10) * 1.5f) * tilesize, (10 + (i / 10) * 5) * tilesize);
    g.updateFlowField();
    centerOn(app, 40, 30);
    measure(app, "Unites (140 unites, combat sol et air)", 600, true, Circle);
}

void sceneGenerated(App& app) {
    resetGame(app);
    app.game.generateMap(1234567, 1, 1);
    for (int i = 0; i < 120; i++) app.game.update(1.f);
    if (Building* c = app.game.core(TeamSharded)) centerOn(app, c->tx, c->ty);
    measure(app, "Carte generee (survie, en vol)", 300, true, Sweep);
    app.minimap = true; app.miniTimer = 0;
    measure(app, "Carte generee + minimap ouverte", 300);
    app.minimap = false;
}

void sceneRuinousShores(App& app) {
    // largest official map with the most buildings: fly across it
    resetGame(app);
    std::vector<uint8_t> d;
    platform::readFile(platform::assetPath("maps/ruinousShores.m3d"), d);
    app.game.loadMap(d, 3);
    app.game.winWave = 0;
    if (Building* c = app.game.core(TeamSharded)) centerOn(app, c->tx, c->ty);
    measure(app, "Ruinous Shores en vol (300x300, 362 batiments)", 900, true, Sweep);
}

void sceneInterfaces(App& app) {
    app.screen = Screen::Database; app.dbTab = 0; app.dbIndex = 20;
    measure(app, "Interface : base de donnees (texte)", 240, false);
    app.screen = Screen::Research; app.techIndex = 5;
    measure(app, "Interface : arbre technologique", 240, false);
    app.screen = Screen::Pause;
    measure(app, "Interface : menu pause", 120, false);
    app.screen = Screen::Menu;
    measure(app, "Interface : menu des secteurs", 120, false);
}

// Cost of each kind of draw call on this console: one frame per kind, 600 calls each
void drawCosts() {
    struct Kind { const char* name; int n; };
    const Kind kinds[] = {{"sprite, same texture", 600}, {"sprite, tinted", 600}, {"sprite, texture switch each call", 600},
                          {"rect", 600}, {"text, 20 glyphs (per string)", 30}, {"layer 128x128", 60}};
    int floor = kBlocks[B_stone].spr;
    // a layer for the last kind
    backend::frameBegin();
    bool layerOk = gfx::layerBegin(gfx::kLayerSlots - 1, 128, 128, true, 0x000000ff);
    if (layerOk) { for (int i = 0; i < 64; i++) gfx::sprite(floor, (i % 8) * 16 + 8, (i / 8) * 16 + 8); gfx::layerEnd(); }
    gfx::begin(gfx::Top, 0x000000ff); gfx::begin(gfx::Bottom, 0x000000ff);
    backend::frameEnd();
    for (int k = 0; k < 6; k++) {
        if (k == 5 && !layerOk) continue;
        backend::frameBegin();
        gfx::begin(gfx::Top, 0x000000ff);
        uint64_t t0 = nowUs();
        for (int i = 0; i < kinds[k].n; i++) {
            float x = 8 + (i * 37) % 384, y = 8 + (i * 13) % 224;
            switch (k) {
                case 0: gfx::sprite(floor, x, y); break;
                case 1: gfx::sprite(floor, x, y, 0, 1, 1, 0xff8080ff, 0.5f); break;
                case 2: gfx::sprite(i % 2 ? SPR_world_solid : SPR_nine_solid, x, y, 0, 4, 4); break;
                case 3: gfx::rect(x, y, 12, 12, 0x80ff80ff); break;
                case 4: gfx::text(4, 8 + i * 7, 0.38f, 0xffffffff, "Copper 1234 / 5678 x"); break;
                case 5: gfx::layerDraw(gfx::kLayerSlots - 1, x - 64, y - 64, 128, 128); break;
            }
        }
        uint64_t t1 = nowUs();
        gfx::begin(gfx::Bottom, 0x000000ff);
        backend::frameEnd();
        line("[draw] %-34s %6.2f us per call (%d calls, %.2f ms)", kinds[k].name, (t1 - t0) / (float)kinds[k].n, kinds[k].n, (t1 - t0) / 1000.f);
    }
    line("[gfx] layer orientation: %s", backend::layerInfo());
}

void systemInfo() {
    u8 model = 0;
    CFGU_GetSystemModel(&model);
    static const char* names[] = {"Old 3DS", "Old 3DS XL", "New 3DS", "Old 2DS", "New 3DS XL", "New 2DS XL"};
    bool isNew = false;
    APT_CheckNew3DS(&isNew);
    line("Mindustry 3DS benchmark  -  %s%s", model < 6 ? names[model] : "?", isNew ? " (New: 804 MHz + L2 if enabled)" : " (ARM11 268 MHz)");
    line("[mem] free app %u KiB, linear %u KiB, VRAM %u KiB, heap in use %u KiB",
         (unsigned)(osGetMemRegionFree(MEMREGION_APPLICATION) / 1024), (unsigned)(linearSpaceFree() / 1024),
         (unsigned)(vramSpaceFree() / 1024), (unsigned)(heapUsed() / 1024));
    Result r = ndspInit();
    line("[audio] NDSP %s", R_SUCCEEDED(r) ? "ok (dspfirm.cdc present)" : "unavailable (dump SD:/3ds/dspfirm.cdc to hear music)");
    if (R_SUCCEEDED(r)) ndspExit();
}

void writeReport() {
    std::string path = std::string(kDir) + "/results.txt";
    if (FILE* f = std::fopen(path.c_str(), "w")) {
        for (auto& l : report) { std::fputs(l.c_str(), f); std::fputc('\n', f); }
        std::fclose(f);
    }
}

void showReport() {
    int scroll = 0;
    while (aptMainLoop()) {
        platform::Input in = backend::readInput();
        if (in.down & platform::KStart) break;
        if (in.down & platform::KDown) scroll = std::min((int)report.size() - 1, scroll + 1);
        if (in.down & platform::KUp) scroll = std::max(0, scroll - 1);
        if (in.down & platform::KRight) scroll = std::min((int)report.size() - 1, scroll + 10);
        if (in.down & platform::KLeft) scroll = std::max(0, scroll - 10);
        backend::frameBegin();
        gfx::begin(gfx::Top, 0x000000ff);
        for (int i = 0; i < 21 && scroll + i < (int)report.size(); i++) {
            const std::string& l = report[scroll + i];
            uint32_t c = l.rfind("[", 0) == 0 ? 0xffd37fff : l.find("FAIL") != std::string::npos ? 0xe55454ff : 0xffffffff;
            gfx::text(2, 1 + i * 11, 0.34f, c, l.c_str());
        }
        gfx::begin(gfx::Bottom, 0x000000ff);
        gfx::text(160, 70, 0.5f, 0xffd37fff, aborted ? "Benchmark interrompu" : "Benchmark termine", 1);
        gfx::text(160, 100, 0.4f, 0xffffffff, "Resultats : SD:/3ds/mindustry-3ds/bench/results.txt", 1);
        gfx::text(160, 116, 0.4f, 0xffffffff, "Tests : SD:/3ds/mindustry-3ds/bench/tests.txt", 1);
        gfx::text(160, 150, 0.4f, 0xa0a0a0ff, "Haut / Bas, Gauche / Droite : defiler", 1);
        gfx::text(160, 166, 0.4f, 0xa0a0a0ff, "START : quitter", 1);
        backend::frameEnd();
    }
}
}  // namespace

int main() {
    backend::init();
    kDirStr = platform::dataPath("bench"); kDir = kDirStr.c_str();
    mkdir(kDir, 0777);
    if (!backend::assetsOk) {
        consoleInit(GFX_BOTTOM, nullptr);
        std::printf("romfs:/gfx/sheet*.t3x missing.\n\nSTART: exit");
        while (aptMainLoop()) { hidScanInput(); if (hidKeysDown() & KEY_START) break; gspWaitForVBlank(); }
        backend::shutdown();
        return 0;
    }
    systemInfo();
    // start screen
    while (aptMainLoop()) {
        platform::Input in = backend::readInput();
        if (in.down & (platform::KA | platform::KStart)) break;
        backend::frameBegin();
        gfx::begin(gfx::Top, 0x000000ff);
        gfx::text(200, 40, 0.8f, 0xffd37fff, "Mindustry 3DS - Benchmark", 1);
        for (size_t i = 0; i < report.size(); i++) gfx::text(200, 80 + i * 16, 0.4f, 0xffffffff, report[i].c_str(), 1);
        gfx::text(200, 150, 0.42f, 0xa0a0a0ff, "Duree : environ 3 minutes. Ne touche a aucune sauvegarde.", 1);
        gfx::text(200, 168, 0.42f, 0xa0a0a0ff, "Laisser la console branchee, couvercle ouvert.", 1);
        gfx::begin(gfx::Bottom, 0x000000ff);
        gfx::text(160, 100, 0.55f, 0xffffffff, "A : lancer", 1);
        backend::frameEnd();
    }
    uint64_t t0 = nowUs();
    App app;
    app.init();
    app.unlockAll();
    app.autosaveMinutes = 0;  // never write a sector save from the benchmark
    line("[mem] after App init: heap in use %u KiB", (unsigned)(heapUsed() / 1024));
    if (!aborted) runTests();
    if (!aborted) runLoading();
    if (!aborted) drawCosts();
    statusFrame("3/4  Scenes de performance", "rendu reel citro2d, 60 Hz, pas fixe d'un tick par image");
    if (!aborted) { app.screen = Screen::Menu; measure(app, "Menu principal", 240); }
    if (!aborted) sceneGroundZero(app);
    if (!aborted) sceneFactory(app);
    if (!aborted) sceneCombat(app);
    if (!aborted) sceneUnits(app);
    if (!aborted) sceneRuinousShores(app);
    if (!aborted) sceneGenerated(app);
    if (!aborted) sceneInterfaces(app);
    line("[mem] end: heap in use %u KiB, free app %u KiB, linear %u KiB", (unsigned)(heapUsed() / 1024),
         (unsigned)(osGetMemRegionFree(MEMREGION_APPLICATION) / 1024), (unsigned)(linearSpaceFree() / 1024));
    line("[total] %.1f s%s", (nowUs() - t0) / 1e6, aborted ? " (interrupted)" : "");
    writeReport();
    showReport();
    backend::shutdown();
    return 0;
}

// Host-side regression tests for the native simulation.
// Expected values are derived from upstream formulas (see comments).
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include "game.hpp"
#include "save.hpp"

using namespace mdt;
#ifdef MDT_BENCH  // linked into the console benchmark (bench/bench_3ds.cpp), which calls it
#define main mdt_host_test_main
#endif

static int failures = 0;
#define CHECK(cond, ...) do { if (!(cond)) { failures++; std::printf("FAIL %s:%d: ", __FILE__, __LINE__); std::printf(__VA_ARGS__); std::printf("\n"); } else { std::printf("PASS "); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)

static std::string romfs = "romfs";

// saves written by earlier releases (tests/fixtures); the console benchmark embeds them
#ifdef MDT_BENCH
#include "fixtures_gen.hpp"
static std::vector<uint8_t> fixture(const char* name) {
    for (const auto& f : kFixtures)
        if (!std::strcmp(f.name, name)) return std::vector<uint8_t>(f.data, f.data + f.size);
    return {};
}
#else
static std::vector<uint8_t> fixture(const char* name) {
    std::ifstream f(std::string("tests/fixtures/") + name, std::ios::binary);
    return std::vector<uint8_t>((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}
#endif

static void emptyMap(Game& g, int w, int h) {
    g.width = w; g.height = h;
    g.tiles.assign((size_t)w * h, Tile{});
    for (auto& t : g.tiles) t.floor = B_stone;
    g.builds.clear(); g.freeBuilds.clear(); g.units.clear(); g.bullets.clear(); g.plans.clear();
    g.waves.clear(); g.spawns.clear();
    g.waveTimer = false; g.winWave = 0; g.state = GameState::Playing;
}

static void run(Game& g, float seconds) {
    int steps = (int)(seconds * 60);
    for (int i = 0; i < steps; i++) g.update(1.f);
}

static void testDrillToCore() {
    Game g; emptyMap(g, 40, 20);
    for (int y = 5; y <= 6; y++) for (int x = 5; x <= 6; x++) g.tile(x, y)->ore = B_ore_copper;
    int core = g.addBuilding(B_core_shard, 20, 5, TeamSharded, 0);
    g.addBuilding(B_mechanical_drill, 5, 5, TeamSharded, 0);  // covers 5..6
    for (int x = 7; x <= 18; x++) g.addBuilding(B_conveyor, x, 5, TeamSharded, 0);
    g.spawnPlayer = false;
    int before = g.builds[core].items.amount[I_copper];
    run(g, 120);
    int got = g.builds[core].items.amount[I_copper] - before;
    // Drill: delay = 600 + 50 * hardness(1) = 650 ticks, 4 ores -> 162.5 ticks/item at full warmup
    // => ~44 items in 120 s, minus warmup (0.015/tick) and conveyor transit
    CHECK(got >= 38 && got <= 45, "mechanical drill on 4 copper ore -> core: %d items in 120 s (expected ~40-44)", got);
}

static void testConveyorThroughput() {
    Game g; emptyMap(g, 40, 10);
    int src = g.addBuilding(B_container, 2, 5, TeamSharded, 0);  // feeds via router-less dump? use sorter chain
    (void)src;
    int core = g.addBuilding(B_core_shard, 30, 5, TeamSharded, 0);
    for (int x = 4; x <= 28; x++) g.addBuilding(B_conveyor, x, 5, TeamSharded, 0);
    g.spawnPlayer = false;
    Building& c = g.builds[core];
    // inject directly at the start of the line every tick when accepted
    int inserted = 0;
    Building* first = g.buildAt(4, 5);
    Building fake; fake.alive = true; fake.block = B_router; fake.team = TeamSharded; fake.tx = 3; fake.ty = 5;
    for (int i = 0; i < 60 * 60; i++) {
        if (g.acceptItem(*first, fake, I_copper)) { g.handleItem(*first, fake, I_copper); inserted++; }
        g.update(1.f);
    }
    int got = c.items.amount[I_copper];
    // Conveyor displayedSpeed = 4.2 items/s for the basic conveyor (speed 0.03, item spacing 0.4).
    // The first item needs 25 tiles / (0.03 * 60) s to arrive; measure the steady state.
    float transit = 25.f / (0.03f * 60.f);
    float rate = got / (60.f - transit);
    CHECK(rate > 3.8f && rate < 4.6f, "basic conveyor throughput %.2f items/s (upstream displayedSpeed 4.2)", rate);
}

static void testCrafterAndPower() {
    Game g; emptyMap(g, 30, 30);
    g.spawnPlayer = false;
    g.addBuilding(B_core_shard, 25, 25, TeamSharded, 0);
    int press = g.addBuilding(B_graphite_press, 10, 10, TeamSharded, 0);
    g.builds[press].items.add(I_coal, 10);
    run(g, 10);
    // craftTime 90 ticks, consumes 2 coal -> 5 crafts available, output stays (no neighbour)
    CHECK(g.builds[press].items.amount[I_graphite] == 5, "graphite press crafted %d graphite from 10 coal", g.builds[press].items.amount[I_graphite]);

    int gen = g.addBuilding(B_combustion_generator, 4, 4, TeamSharded, 0);
    int node = g.addBuilding(B_power_node, 6, 4, TeamSharded, 0);
    int smelter = g.addBuilding(B_silicon_smelter, 9, 4, TeamSharded, 0);
    g.autoLinkPower(node);
    g.builds[gen].items.add(I_coal, 10);
    g.builds[smelter].items.add(I_coal, 5);
    g.builds[smelter].items.add(I_sand, 10);
    run(g, 6);
    CHECK(g.builds[gen].graph >= 0 && g.builds[gen].graph == g.builds[smelter].graph, "generator, node and smelter share a power graph");
    // generator: 1 power/tick * flammability(coal)=1 ; smelter uses 0.5/tick -> satisfied
    CHECK(g.builds[smelter].powerStatus > 0.99f, "smelter power satisfaction %.2f", g.builds[smelter].powerStatus);
    CHECK(g.builds[smelter].items.amount[I_silicon] >= 5, "silicon smelter produced %d silicon", g.builds[smelter].items.amount[I_silicon]);
}

static void testTurretKillsDagger() {
    Game g; emptyMap(g, 40, 40);
    g.spawnPlayer = false;
    int core = g.addBuilding(B_core_shard, 5, 20, TeamSharded, 0);
    (void)core;
    // upstream: dagger range = 2.5 * 60 - 4 = 146 > duo range 110, and its two alternating
    // mounts fire every reload/2: a single duo loses, three graphite-fed duos win.
    int duos[3];
    for (int k = 0; k < 3; k++) {
        duos[k] = g.addBuilding(B_duo, 15, 18 + k * 2, TeamSharded, 0);
        Building fake; fake.alive = true; fake.block = B_router; fake.team = TeamSharded; fake.tx = 14; fake.ty = 18 + k * 2;
        for (int i = 0; i < 12; i++) if (g.acceptItem(g.builds[duos[k]], fake, I_graphite)) g.handleItem(g.builds[duos[k]], fake, I_graphite);
    }
    CHECK(g.builds[duos[0]].totalAmmo == 28, "duo holds %d graphite rounds (ammoMultiplier 4, maxAmmo 30)", g.builds[duos[0]].totalAmmo);
    g.updateFlowField();
    int u = g.spawnUnit(U_dagger, TeamCrux, 35 * tilesize, 20 * tilesize);
    run(g, 30);
    CHECK(!g.units[u].alive, "three duos killed a dagger walking to the core");
}

static void testBuildPlan() {
    Game g; emptyMap(g, 40, 40);
    int core = g.addBuilding(B_core_shard, 10, 10, TeamSharded, 0);
    g.builds[core].items.add(I_copper, 500);
    run(g, 1);  // spawns the alpha
    CHECK(g.player >= 0 && g.units[g.player].type == U_alpha, "core shard spawned an alpha");
    CHECK(g.queuePlan(14, 10, B_duo, 0, false), "duo plan queued");
    int before = g.builds[core].items.amount[I_copper];
    for (int i = 0; i < 600; i++) { g.update(1.f); g.updatePlayer(1.f, 0, 0); }
    Building* b = g.buildAt(14, 10);
    CHECK(b && b->block == B_duo && !b->constructing, "duo constructed by the alpha");
    CHECK(before - g.builds[core].items.amount[I_copper] == 35, "duo cost %d copper (requirements 35)", before - g.builds[core].items.amount[I_copper]);
    CHECK(g.queuePlan(14, 10, 0, 0, true), "deconstruct plan queued");
    for (int i = 0; i < 600; i++) { g.update(1.f); g.updatePlayer(1.f, 0, 0); }
    CHECK(!g.buildAt(14, 10), "duo deconstructed");
}

static void testMaps() {
    for (int s = 0; s < SECTOR_COUNT; s++) {
        std::string path = romfs + "/maps/" + kSectors[s].name + ".m3d";
        std::ifstream f(path, std::ios::binary);
        std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        Game g;
        bool ok = g.loadMap(data, s);
        CHECK(ok, "load %s (%zu bytes)", path.c_str(), data.size());
        if (!ok) continue;
        CHECK(g.core(TeamSharded) != nullptr, "%s has a player core", kSectors[s].name);
        CHECK(!g.spawns.empty() && !g.waves.empty(), "%s has %zu spawns and %zu spawn groups", kSectors[s].name, g.spawns.size(), g.waves.size());
        g.updateFlowField();
        bool reach = false;
        for (auto& sp : g.spawns) if (g.flowCost[sp.second * g.width + sp.first] >= 0) reach = true;
        CHECK(reach, "%s: ground path from spawn to core exists", kSectors[s].name);
        // simulate a couple of waves with the timer accelerated (tutorial maps: as if their objectives were done)
        g.waveTimer = true;
        int maxEnemies = 0, w = 0;
        for (; w < 6 && maxEnemies == 0; w++) {
            g.wavetime = 1;
            for (int i = 0; i < 60 * 5; i++) { g.update(1.f); maxEnemies = std::max(maxEnemies, g.enemies()); }
        }
        CHECK(maxEnemies > 0, "%s: first enemies (%d) at wave %d", kSectors[s].name, maxEnemies, g.wave - 1);
        // let them walk: they must make progress toward the core
        float before = 0, after = 0; int n = 0;
        Building* c = g.core(TeamSharded);
        for (auto& u : g.units) if (u.alive && u.team == TeamCrux) { before += std::hypot(u.x - c->tx * tilesize, u.y - c->ty * tilesize); n++; }
        for (int i = 0; i < 60 * 20; i++) g.update(1.f);
        int m = 0;
        for (auto& u : g.units) if (u.alive && u.team == TeamCrux) { after += std::hypot(u.x - c->tx * tilesize, u.y - c->ty * tilesize); m++; }
        CHECK(m == 0 || after / m < before / n, "%s: enemies advance toward the core (%.0f -> %.0f)", kSectors[s].name, n ? before / n : 0.f, m ? after / m : 0.f);
    }
}

static void testSaveRoundTrip() {
    std::string path = romfs + "/maps/groundZero.m3d";
    std::ifstream f(path, std::ios::binary);
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    Game g;
    g.loadMap(data, 0);
    g.spawnPlayer = false;
    Building* c = g.core(TeamSharded);
    int x = c->tx + 4, y = c->ty;
    g.addBuilding(B_conveyor, x, y, TeamSharded, 2);
    int duo = g.addBuilding(B_duo, x, y + 3, TeamSharded, 0);
    Building fake; fake.alive = true; fake.block = B_router; fake.team = TeamSharded; fake.tx = x; fake.ty = y + 2;
    g.handleItem(g.builds[duo], fake, I_graphite);
    g.runWave();
    run(g, 2);
    auto bytes = saveGame(g);
    Game h;
    bool ok = loadGame(h, bytes);
    CHECK(ok, "save (%zu bytes) loads back", bytes.size());
    if (!ok) return;
    CHECK(h.wave == g.wave && h.enemies() == g.enemies(), "wave %d and %d enemies restored", h.wave, h.enemies());
    Building* d = h.buildAt(x, y + 3);
    CHECK(d && d->block == B_duo && d->totalAmmo == g.builds[duo].totalAmmo, "duo and its ammo restored");
    CHECK(h.core(TeamSharded)->items.amount[I_copper] == g.core(TeamSharded)->items.amount[I_copper], "core items restored");
    auto again = saveGame(h);
    CHECK(again.size() == bytes.size(), "re-saving gives the same size (%zu)", again.size());
}

// ---------------------------------------------------------------- conveyors (Conveyor / Autotiler)
static const int cdx[4] = {1, 0, -1, 0}, cdy[4] = {0, 1, 0, -1};

static bool inject(Game& g, int x, int y, int fromDir, int item) {
    Building* b = g.buildAt(x, y);
    if (!b) return false;
    Building fake; fake.alive = true; fake.block = B_router; fake.team = TeamSharded;
    fake.tx = x + cdx[fromDir]; fake.ty = y + cdy[fromDir];
    if (!g.acceptItem(*b, fake, item)) return false;
    g.handleItem(*b, fake, item);
    return true;
}

static long itemsInWorld(Game& g) {
    long n = 0;
    for (auto& b : g.builds) if (b.alive) {
        if (b.def().type == BType::Conveyor) n += b.len;
        else if (b.def().type != BType::Core) n += b.items.total;
        for (int d = 0; d < 4; d++) n += (long)b.jitem[d].size();
        n += (long)b.bufItem.size();
    }
    for (int i = 0; i < ITEM_COUNT; i++) n += g.itemsDelivered[i];
    return n;
}

static void testConveyorDirections() {
    for (int r = 0; r < 4; r++) {
        Game g; emptyMap(g, 30, 30); g.spawnPlayer = false;
        int cx = 15 + cdx[r] * 8, cy = 15 + cdy[r] * 8;
        g.addBuilding(B_core_shard, cx, cy, TeamSharded, 0);
        int sx = 15 - cdx[r] * 6, sy = 15 - cdy[r] * 6;
        for (int k = 0; k < 13; k++) g.addBuilding(B_conveyor, sx + cdx[r] * k, sy + cdy[r] * k, TeamSharded, r);
        long in = 0;
        for (int t = 0; t < 60 * 30; t++) { if (inject(g, sx, sy, (r + 2) % 4, I_copper)) in++; g.update(1.f); }
        long out = g.itemsDelivered[I_copper];
        CHECK(out > 0 && itemsInWorld(g) == in, "direction %d: %ld in, %ld delivered, nothing lost or duplicated", r * 90, in, out);
    }
}

static void testConveyorTiling() {
    // Expected (blendbits, blendscly) from Autotiler.buildBlending + transformCase, where
    // blends(1) looks at rotation-1 and blends(3) at rotation+1.
    // feeds mask: bit0 = feeder on side rotation+1, bit1 = back, bit2 = side rotation-1
    struct Case { int feeds, bits, scly; const char* name; };
    const Case cases[] = {{2, 0, 1, "straight"}, {1, 1, 1, "rot+1 side only (case 5)"}, {4, 1, -1, "rot-1 side only (case 4)"},
                          {5, 4, 1, "both sides (case 1)"}, {3, 2, -1, "back + rot+1 (case 3)"}, {6, 2, 1, "back + rot-1 (case 2)"},
                          {7, 3, 1, "cross (case 0)"}};
    int good = 0, total = 0;
    for (int r = 0; r < 4; r++)
        for (auto& c : cases) {
            Game g; emptyMap(g, 12, 12); g.spawnPlayer = false;
            g.addBuilding(B_conveyor, 6, 6, TeamSharded, r);
            const int dirs[3] = {(r + 1) % 4, (r + 2) % 4, (r + 3) % 4};
            for (int k = 0; k < 3; k++) if (c.feeds & (1 << k))
                g.addBuilding(B_conveyor, 6 + cdx[dirs[k]], 6 + cdy[dirs[k]], TeamSharded, (dirs[k] + 2) % 4);
            Building* b = g.buildAt(6, 6);
            total++;
            if (b->blendbits == c.bits && b->blendscly == c.scly) good++;
            else std::printf("  rot %d %s: bits %d scly %d\n", r, c.name, b->blendbits, b->blendscly);
        }
    CHECK(good == total, "Autotiler cases x 4 directions: %d/%d match buildBlending/transformCase", good, total);
    // a side neighbour that does not output toward the belt must not bend it
    Game g; emptyMap(g, 12, 12); g.spawnPlayer = false;
    g.addBuilding(B_conveyor, 6, 6, TeamSharded, 0);
    g.addBuilding(B_conveyor, 6, 7, TeamSharded, 1);  // above, flowing away
    CHECK(g.buildAt(6, 6)->blendbits == 0, "parallel neighbour flowing away keeps a straight belt");
    // multi-tile source: a drill touching the side bends the belt (Drill outputs items, not rotated)
    g.addBuilding(B_mechanical_drill, 6, 3, TeamSharded, 0);  // tiles 6..7 x 3..4: one tile gap below the belt
    CHECK(g.buildAt(6, 6)->blendbits == 0, "drill one tile away does not bend the belt");
    Game h; emptyMap(h, 12, 12); h.spawnPlayer = false;
    h.addBuilding(B_conveyor, 6, 6, TeamSharded, 0);
    h.addBuilding(B_mechanical_drill, 5, 4, TeamSharded, 0);  // tiles 5..6 x 4..5: touches the rot-1 side
    CHECK(h.buildAt(6, 6)->blendbits == 1 && h.buildAt(6, 6)->blendscly == -1, "2x2 drill touching the rot-1 side gives the case-4 curve (bits %d scly %d)",
          h.buildAt(6, 6)->blendbits, h.buildAt(6, 6)->blendscly);
    // joints toward non-square sprites (Autotiler blendresult[4])
    Game j; emptyMap(j, 12, 12); j.spawnPlayer = false;
    j.addBuilding(B_sorter, 5, 6, TeamSharded, 0);
    j.addBuilding(B_conveyor, 6, 6, TeamSharded, 0);
    j.addBuilding(B_router, 7, 6, TeamSharded, 0);
    Building* m = j.buildAt(6, 6);
    CHECK((m->blending & 4) && !(m->blending & 1), "joint drawn toward the sorter behind (non-square), not toward the router (square): %d", m->blending);
    // the frame keeps animating on an empty belt (Conveyor.draw uses enabled/clogHeat only)
    CHECK(m->len == 0 && conveyorFrame(*m, 0) != conveyorFrame(*m, 10.f / (0.03f * 8.f)), "empty belt still animates");
    m->clogHeat = 1;
    CHECK(conveyorFrame(*m, 10.f / (0.03f * 8.f)) == 0, "clogged belt shows frame 0");
}

static void testConveyorMerging() {
    Game g; emptyMap(g, 30, 20); g.spawnPlayer = false;
    g.addBuilding(B_core_shard, 25, 10, TeamSharded, 0);
    for (int x = 5; x <= 23; x++) g.addBuilding(B_conveyor, x, 10, TeamSharded, 0);
    for (int y = 4; y <= 9; y++) g.addBuilding(B_conveyor, 12, y, TeamSharded, 1);     // from below
    for (int y = 16; y >= 11; y--) g.addBuilding(B_conveyor, 14, y, TeamSharded, 3);   // from above
    long in = 0;
    for (int t = 0; t < 60 * 40; t++) {
        if (inject(g, 5, 10, 2, I_copper)) in++;
        if (inject(g, 12, 4, 3, I_lead)) in++;
        if (inject(g, 14, 16, 1, I_scrap)) in++;
        g.update(1.f);
    }
    long out = g.itemsDelivered[I_copper] + g.itemsDelivered[I_lead] + g.itemsDelivered[I_scrap];
    float rate = g.itemsDelivered[I_copper] + g.itemsDelivered[I_lead] + g.itemsDelivered[I_scrap];
    rate /= 30.f;
    CHECK(itemsInWorld(g) == in, "3 merging belts: %ld items in, conserved (%ld delivered)", in, out);
    CHECK(g.itemsDelivered[I_lead] > 0 && g.itemsDelivered[I_scrap] > 0 && g.itemsDelivered[I_copper] > 0, "every input reaches the core (side inputs insert at mid)");
    CHECK(rate < 8.5f, "merged throughput %.1f items/s stays bounded by one belt", rate);
}

static void testConveyorJunctionTitanium() {
    Game g; emptyMap(g, 40, 30); g.spawnPlayer = false;
    g.addBuilding(B_core_shard, 30, 10, TeamSharded, 0);
    g.addBuilding(B_core_shard, 15, 25, TeamSharded, 0);
    for (int x = 3; x <= 28; x++) {
        int16_t blk = x < 10 ? B_conveyor : x < 20 ? B_titanium_conveyor : B_conveyor;
        if (x == 15) g.addBuilding(B_junction, x, 10, TeamSharded, 0);
        else g.addBuilding(blk, x, 10, TeamSharded, 0);
    }
    for (int y = 3; y <= 23; y++) if (y != 10) g.addBuilding(B_conveyor, 15, y, TeamSharded, 1);
    long in = 0;
    for (int t = 0; t < 60 * 40; t++) {
        if (inject(g, 3, 10, 2, I_copper)) in++;
        if (inject(g, 15, 3, 3, I_lead)) in++;
        g.update(1.f);
    }
    CHECK(g.itemsDelivered[I_copper] > 50 && g.itemsDelivered[I_lead] > 50, "junction crossing: %ld copper east, %ld lead north",
          g.itemsDelivered[I_copper], g.itemsDelivered[I_lead]);
    CHECK(itemsInWorld(g) == in, "basic -> titanium -> junction -> basic: %ld items conserved", in);
}

static void testConveyorClogAndResume() {
    Game g; emptyMap(g, 30, 10); g.spawnPlayer = false;
    g.addBuilding(B_core_shard, 25, 5, TeamSharded, 0);
    for (int x = 3; x <= 10; x++) g.addBuilding(B_conveyor, x, 5, TeamSharded, 0);  // ends at nothing
    for (int t = 0; t < 60 * 20; t++) { inject(g, 3, 5, 2, I_copper); g.update(1.f); }
    Building* last = g.buildAt(10, 5);
    CHECK(last->len == 3 && last->clogHeat > 0.5f, "dead end: belt fills up (len %d) and clogs (heat %.2f)", last->len, last->clogHeat);
    long held = itemsInWorld(g);
    for (int x = 11; x <= 23; x++) g.addBuilding(B_conveyor, x, 5, TeamSharded, 0);
    for (int t = 0; t < 60 * 20; t++) g.update(1.f);
    CHECK(g.itemsDelivered[I_copper] == held && itemsInWorld(g) == held, "extended belt resumes: all %ld held items delivered", held);
}

static void testConveyorEditing() {
    Game g; emptyMap(g, 30, 10);
    int core = g.addBuilding(B_core_shard, 25, 5, TeamSharded, 0);
    g.builds[core].items.add(I_copper, 500); g.builds[core].items.add(I_lead, 50); g.builds[core].items.add(I_titanium, 50);
    for (int x = 3; x <= 12; x++) g.addBuilding(B_conveyor, x, 5, TeamSharded, 0);
    for (int t = 0; t < 60 * 3; t++) { inject(g, 3, 5, 2, I_copper); g.update(1.f); }
    long before = itemsInWorld(g);
    int copper = g.builds[core].items.amount[I_copper];
    // rotate a loaded belt in place (Block.quickRotate): free, items kept
    int lenBefore = g.buildAt(8, 5)->len;
    g.queuePlan(8, 5, B_conveyor, 1, false);
    CHECK(g.buildAt(8, 5)->rotation == 1 && g.buildAt(8, 5)->len == lenBefore && g.builds[core].items.amount[I_copper] == copper,
          "quick rotate keeps %d items and costs nothing", lenBefore);
    CHECK(g.plans.empty(), "rotating a finished belt queues no construction");
    g.queuePlan(8, 5, B_conveyor, 0, false);
    // upgrade to titanium: ConveyorBuild.overwrote keeps the items; titanium cost is charged once
    int lenUp = g.buildAt(9, 5)->len;
    g.spawnPlayer = true;
    g.queuePlan(9, 5, B_titanium_conveyor, 0, false);
    CHECK(!g.plans.empty(), "upgrade queued");
    for (int i = 0; i < 300; i++) { g.update(1.f); g.updatePlayer(1.f, 0, 0); if (g.plans.empty()) break; }
    Building* up = g.buildAt(9, 5);
    CHECK(up && up->block == B_titanium_conveyor && !up->constructing, "belt upgraded to titanium");
    (void)lenUp;
    CHECK(g.builds[core].items.amount[I_titanium] == 49 && g.builds[core].items.amount[I_lead] == 49,
          "titanium conveyor cost charged once (titanium %d, lead %d)", (int)g.builds[core].items.amount[I_titanium], (int)g.builds[core].items.amount[I_lead]);
    // re-placing the same tile/rotation must not charge again
    int cu = g.builds[core].items.amount[I_copper];
    g.queuePlan(9, 5, B_titanium_conveyor, 0, false);
    for (int i = 0; i < 60; i++) { g.update(1.f); g.updatePlayer(1.f, 0, 0); }
    CHECK(g.builds[core].items.amount[I_copper] >= cu - 0 && g.builds[core].items.amount[I_titanium] == 49, "re-placing an identical belt is free");
    (void)before;
}

static void testPowerConfigAndStatus() {
    Game g; emptyMap(g, 40, 30); g.spawnPlayer = false;
    g.addBuilding(B_core_shard, 35, 25, TeamSharded, 0);
    int node = g.addBuilding(B_power_node, 10, 10, TeamSharded, 0);
    int solar = g.addBuilding(B_solar_panel, 14, 10, TeamSharded, 0);
    int smelter = g.addBuilding(B_silicon_smelter, 10, 14, TeamSharded, 0);
    int far = g.addBuilding(B_solar_panel, 30, 10, TeamSharded, 0);
    g.update(1.f);
    CHECK(g.status(g.builds[smelter]).reason == Reason::MissingItem, "smelter without items: missing ingredient");
    g.builds[smelter].items.add(I_coal, 5); g.builds[smelter].items.add(I_sand, 10);
    g.update(1.f);
    CHECK(g.status(g.builds[smelter]).reason == Reason::Unpowered, "smelter with items but no network: not connected");
    CHECK(g.togglePowerLink(node, solar) && g.togglePowerLink(node, smelter), "manual links node -> solar, node -> smelter");
    CHECK(!g.togglePowerLink(node, far), "out of laser range (6 tiles) refused");
    for (int i = 0; i < 30; i++) g.update(1.f);
    // solar 0.1/tick vs smelter 0.5/tick: 20% satisfaction (PowerGraph)
    StatusInfo st = g.status(g.builds[smelter]);
    const GraphStats& gs = g.graphStats[g.builds[node].graph];
    CHECK(st.reason == Reason::LowPower && std::fabs(st.value - 0.2f) < 0.01f, "smelter at %.0f%% power (solar 6/s for 30/s)", st.value * 100);
    CHECK(std::fabs(gs.produced - 0.1f) < 1e-4f && std::fabs(gs.needed - 0.5f) < 1e-4f, "network balance +%.2f -%.2f per tick", gs.produced, gs.needed);
    CHECK(g.togglePowerLink(node, solar) && std::find(g.builds[node].links.begin(), g.builds[node].links.end(), solar) == g.builds[node].links.end(),
          "tapping a linked building unlinks it");
    // battery: charges from a surplus, discharges into a deficit
    Game h; emptyMap(h, 40, 30); h.spawnPlayer = false;
    h.addBuilding(B_core_shard, 35, 25, TeamSharded, 0);
    int n2 = h.addBuilding(B_power_node, 10, 10, TeamSharded, 0);
    int bat = h.addBuilding(B_battery, 11, 10, TeamSharded, 0);  // touching the node: conducts
    int sol = h.addBuilding(B_solar_panel, 12, 10, TeamSharded, 0);
    (void)n2; (void)sol;
    for (int i = 0; i < 60; i++) h.update(1.f);
    CHECK(h.status(h.builds[bat]).reason == Reason::Charging && h.builds[bat].powerStored > 5.f, "battery charging from a solar surplus (%.1f stored)", h.builds[bat].powerStored);
    int sm = h.addBuilding(B_silicon_smelter, 9, 7, TeamSharded, 0);
    h.builds[sm].items.add(I_coal, 10); h.builds[sm].items.add(I_sand, 20);
    h.togglePowerLink(n2, sm);
    for (int i = 0; i < 10; i++) h.update(1.f);
    CHECK(h.status(h.builds[bat]).reason == Reason::Discharging, "battery discharging into the smelter");
    // double tap: clear every link, then auto-link again (PowerNode.onConfigureBuildTapped)
    int links = (int)h.builds[n2].links.size();
    h.autoOrClearLinks(n2);
    CHECK(links > 0 && h.builds[n2].links.empty(), "double tap with links clears them (%d -> 0)", links);
    h.autoOrClearLinks(n2);
    CHECK(!h.builds[n2].links.empty(), "double tap without links finds potential links (%zu)", h.builds[n2].links.size());
    // max nodes = 10 (Blocks.powerNode)
    Game m; emptyMap(m, 40, 30); m.spawnPlayer = false;
    m.addBuilding(B_core_shard, 35, 25, TeamSharded, 0);
    int hub = m.addBuilding(B_power_node, 15, 15, TeamSharded, 0);
    int ok = 0;
    for (int k = 0; k < 12; k++) {
        int o = m.addBuilding(B_solar_panel, 10 + (k % 6) * 2, k < 6 ? 12 : 18, TeamSharded, 0);
        if (m.togglePowerLink(hub, o)) ok++;
    }
    CHECK(ok == 10, "power node accepts %d links (maxNodes 10)", ok);
    // generator without fuel
    int gen = m.addBuilding(B_combustion_generator, 20, 20, TeamSharded, 0);
    m.update(1.f);
    CHECK(m.status(m.builds[gen]).reason == Reason::NoFuel, "combustion generator without coal: no fuel");
    // bridges: in line and within range only
    int b1 = m.addBuilding(B_bridge_conveyor, 5, 5, TeamSharded, 0);
    int b2 = m.addBuilding(B_bridge_conveyor, 9, 5, TeamSharded, 0);
    int b3 = m.addBuilding(B_bridge_conveyor, 10, 6, TeamSharded, 0);
    CHECK(m.toggleBridgeLink(b1, b2) && !m.toggleBridgeLink(b2, b3), "bridge links in line (4 tiles), not diagonally");
    CHECK(m.toggleBridgeLink(b1, b2) && m.builds[b1].link < 0, "tapping the linked bridge again unlinks");
}

// ---------------------------------------------------------------- liquids (Pump / Conduit / LiquidRouter / steam)
static double liquidInWorld(Game& g) {
    double v = 0;
    for (auto& b : g.builds) if (b.alive && b.liquid >= 0) v += b.liquidAmount;
    return v;
}

static void liquidMap(Game& g, int w, int h) {
    emptyMap(g, w, h); g.spawnPlayer = false;
    g.addBuilding(B_core_shard, w - 3, h - 3, TeamSharded, 0);
}

static void testLiquids() {
    Game g; liquidMap(g, 40, 20);
    g.tile(2, 5)->floor = B_shallow_water;
    g.tile(2, 10)->floor = B_deep_water;
    CHECK(!g.validPlace(B_mechanical_pump, 5, 5, 0, TeamSharded), "pump refused on stone (Pump.canPlaceOn)");
    CHECK(g.validPlace(B_mechanical_pump, 2, 5, 0, TeamSharded), "pump allowed on shallow water");
    CHECK(g.validPlace(B_mechanical_pump, 2, 10, 0, TeamSharded) && g.validPlace(B_conduit, 2, 10, 0, TeamSharded),
          "pump and conduit allowed on deep water (floating)");
    CHECK(!g.validPlace(B_combustion_generator, 2, 10, 0, TeamSharded), "non-floating block refused on deep water");
    int p1 = g.addBuilding(B_mechanical_pump, 2, 5, TeamSharded, 0);
    int p2 = g.addBuilding(B_mechanical_pump, 2, 10, TeamSharded, 0);
    g.update(1.f);
    // pumpAmount 7/60 per tick * liquidMultiplier (shallow 1, deep 1.5)
    CHECK(std::fabs(g.builds[p1].liquidAmount - 7.f / 60.f) < 1e-4f && std::fabs(g.builds[p2].liquidAmount - 1.5f * 7.f / 60.f) < 1e-4f,
          "pump rate %.4f (shallow) / %.4f (deep) per tick", g.builds[p1].liquidAmount, g.builds[p2].liquidAmount);
    // saturation: no outlet -> stops at liquidCapacity 10, status "tank full", pumping stops
    for (int i = 0; i < 200; i++) g.update(1.f);
    double pumped = g.liquidPumped;
    for (int i = 0; i < 60; i++) g.update(1.f);
    CHECK(std::fabs(g.builds[p1].liquidAmount - 10.f) < 0.02f && g.liquidPumped - pumped < 0.05 &&
          g.status(g.builds[p1]).reason == Reason::LiquidFull, "isolated pump saturates at 10 and stops");

    // transfer: pump -> 8 conduits -> tank, ending against a wall (no leak); volume conserved
    Game h; liquidMap(h, 40, 20);
    h.tile(2, 8)->floor = B_shallow_water;
    h.addBuilding(B_mechanical_pump, 2, 8, TeamSharded, 0);
    for (int x = 3; x <= 10; x++) h.addBuilding(B_conduit, x, 8, TeamSharded, 0);
    int tank = h.addBuilding(B_liquid_tank, 12, 8, TeamSharded, 0);
    for (int i = 0; i < 60 * 60; i++) h.update(1.f);
    double inWorld = liquidInWorld(h);
    CHECK(h.builds[tank].liquidAmount > 300.f, "tank received %.1f water in 60 s through 8 conduits", h.builds[tank].liquidAmount);
    CHECK(std::fabs(h.liquidPumped - (inWorld + h.liquidLeaked + h.liquidConsumed)) < 1e-4 * h.liquidPumped && h.liquidLeaked == 0,  // float32 amounts
          "volume conserved: pumped %.3f = stored %.3f (no leak, no consumer)", h.liquidPumped, inWorld);
    CHECK(h.buildAt(5, 8)->blendbits == 0 && h.buildAt(3, 8)->liquid == L_water, "conduits straight and carrying water");
    // conduit refuses liquid from the tile it flows into
    Building* c5 = h.buildAt(5, 8); Building* c6 = h.buildAt(6, 8);
    CHECK(!h.acceptLiquid(*c5, *c6, L_water) && h.acceptLiquid(*c6, *c5, L_water), "conduit does not accept from its front");
    // open end: Conduit leaks (puddles not ported, counted as leaked)
    Game k; liquidMap(k, 40, 20);
    k.tile(2, 8)->floor = B_shallow_water;
    k.addBuilding(B_mechanical_pump, 2, 8, TeamSharded, 0);
    for (int x = 3; x <= 6; x++) k.addBuilding(B_conduit, x, 8, TeamSharded, 0);
    for (int i = 0; i < 600; i++) k.update(1.f);
    CHECK(k.liquidLeaked > 1 && std::fabs(k.liquidPumped - (liquidInWorld(k) + k.liquidLeaked)) < 1e-2,
          "open conduit end leaks %.2f, balance kept", k.liquidLeaked);

    // steam generator: 5.5/tick with coal (flammability 1) and 0.1 water/tick
    Game s; liquidMap(s, 40, 20);
    s.tile(2, 8)->floor = B_shallow_water;
    int pump = s.addBuilding(B_mechanical_pump, 2, 8, TeamSharded, 0);
    for (int x = 3; x <= 5; x++) s.addBuilding(B_conduit, x, 8, TeamSharded, 0);
    int steam = s.addBuilding(B_steam_generator, 6, 8, TeamSharded, 0);  // tiles 6..7 x 8..9
    s.builds[steam].items.add(I_coal, 10);
    for (int i = 0; i < 300; i++) s.update(1.f);
    Building& sg = s.builds[steam];
    CHECK(sg.productionEfficiency > 0.99f && s.status(sg).status == Status::Active,
          "steam generator running: %.0f power/s", sg.productionEfficiency * 5.5f * 60.f);
    CHECK(s.liquidConsumed > 0 && std::fabs(s.liquidPumped - (liquidInWorld(s) + s.liquidLeaked + s.liquidConsumed)) < 1e-2,
          "steam consumed %.2f water, balance kept", s.liquidConsumed);
    // no water: remove the pump, the generator drains then stops
    s.removeBuilding(pump, false);
    for (int i = 0; i < 600; i++) s.update(1.f);
    StatusInfo st = s.status(s.builds[steam]);
    CHECK(st.reason == Reason::MissingLiquid && s.builds[steam].productionEfficiency < 0.01f, "without water: stopped, reason missing water");
    // no fuel, water present
    Game f; liquidMap(f, 40, 20);
    f.tile(2, 8)->floor = B_shallow_water;
    f.addBuilding(B_mechanical_pump, 2, 8, TeamSharded, 0);
    f.addBuilding(B_conduit, 3, 8, TeamSharded, 0);
    int st2 = f.addBuilding(B_steam_generator, 4, 8, TeamSharded, 0);
    for (int i = 0; i < 120; i++) f.update(1.f);
    CHECK(f.status(f.builds[st2]).reason == Reason::NoFuel && f.builds[st2].liquidAmount > 1.f && f.liquidConsumed == 0,
          "without coal: no fuel, water stored (%.1f) but not consumed", f.builds[st2].liquidAmount);

    // save / reload keeps liquids (format 2)
    auto bytes = saveGame(h);
    Game r;
    bool ok = loadGame(r, bytes);
    CHECK(ok && std::fabs(liquidInWorld(r) - liquidInWorld(h)) < 1e-3 && r.buildAt(12, 8)->liquid == L_water,
          "save/reload keeps %.1f water", liquidInWorld(r));
    for (int i = 0; i < 60; i++) r.update(1.f);
    CHECK(r.buildAt(12, 8)->liquidAmount > h.builds[tank].liquidAmount, "reloaded chain keeps pumping into the tank");
    std::vector<uint8_t> bad = bytes; bad.resize(bad.size() / 2);
    Game untouched; untouched.width = 7;
    CHECK(!loadGame(untouched, bad) && untouched.width == 7, "truncated save refused without touching the game");
}

static void testLegacySaveV1() {
    std::vector<uint8_t> d = fixture("save_v1_0.2.sav");
    Game g;
    bool ok = !d.empty() && loadGame(g, d);
    CHECK(ok, "0.2 save (format 1, %zu bytes) still loads", d.size());
    if (!ok) return;
    Building* c = g.core(TeamSharded);
    CHECK(c && c->items.amount[I_copper] == 321 && c->items.amount[I_lead] == 45, "0.2 save: core items restored by block name remap");
    CHECK(g.buildAt(3, 3) && g.buildAt(3, 3)->block == B_mechanical_drill && g.buildAt(15, 8)->block == B_duo &&
          g.buildAt(12, 12)->block == B_battery && g.tile(10, 15)->env == B_snow_wall, "0.2 save: blocks and walls mapped to the new ids");
    auto again = saveGame(g);
    Game h;
    CHECK(loadGame(h, again) && h.core(TeamSharded)->items.amount[I_copper] == 321, "0.2 save re-saved as format 2 and reloaded");
}

// ---------------------------------------------------------------- 0.4 lot 1: transport and liquids
static void testTransportLot1() {
    // Unloader: filtered item from a container to a belt, 11 items/s (speed 60/11), conserved
    Game g; emptyMap(g, 40, 20); g.spawnPlayer = false;
    g.addBuilding(B_core_shard, 35, 15, TeamSharded, 0);
    int cont = g.addBuilding(B_container, 5, 5, TeamSharded, 0);  // 2x2: 5..6 x 5..6
    g.builds[cont].items.add(I_copper, 100); g.builds[cont].items.add(I_lead, 100);
    int un = g.addBuilding(B_unloader, 7, 5, TeamSharded, 0);
    for (int x = 8; x <= 20; x++) g.addBuilding(B_conveyor, x, 5, TeamSharded, 0);
    g.addBuilding(B_container, 21, 5, TeamSharded, 0);
    g.builds[un].sortItem = I_lead;
    for (int i = 0; i < 600; i++) g.update(1.f);
    CHECK(g.builds[cont].items.amount[I_copper] == 100 && g.builds[cont].items.amount[I_lead] < 100,
          "unloader filter: only lead taken (%d lead left, copper untouched)", (int)g.builds[cont].items.amount[I_lead]);
    int taken = 100 - g.builds[cont].items.amount[I_lead];
    CHECK(taken >= 40 && taken <= 56, "unloader rate %d items in 10 s (60/11 ticks per item, belt-limited)", taken);
    long onBelt = 0; for (auto& b : g.builds) if (b.alive && b.def().type == BType::Conveyor) onBelt += b.len;
    int arrived = g.buildAt(21, 5)->items.amount[I_lead];
    CHECK(onBelt + arrived == taken, "unloaded items conserved (%ld on belt + %d arrived)", onBelt, arrived);
    // armored conveyor: no side input from non-conveyors, side input from conveyors allowed
    Game a; emptyMap(a, 20, 20); a.spawnPlayer = false;
    a.addBuilding(B_core_shard, 15, 15, TeamSharded, 0);
    a.addBuilding(B_armored_conveyor, 10, 10, TeamSharded, 0);
    a.addBuilding(B_conveyor, 10, 11, TeamSharded, 3);   // conveyor pointing into its side
    int rt = a.addBuilding(B_router, 10, 9, TeamSharded, 0);
    Building& arm = *a.buildAt(10, 10);
    CHECK(!a.acceptItem(arm, a.builds[rt], I_copper) && a.acceptItem(arm, *a.buildAt(10, 11), I_copper),
          "armored conveyor refuses a side router, accepts a side conveyor");
    // phase conveyor: range 12, needs power
    Game p; emptyMap(p, 40, 20); p.spawnPlayer = false;
    p.addBuilding(B_core_shard, 35, 15, TeamSharded, 0);
    int b1 = p.addBuilding(B_phase_conveyor, 5, 5, TeamSharded, 0);
    int b2 = p.addBuilding(B_phase_conveyor, 17, 5, TeamSharded, 0);
    CHECK(p.toggleBridgeLink(b1, b2), "phase conveyor links over 12 tiles");
    p.builds[b1].items.add(I_copper, 10);
    for (int i = 0; i < 120; i++) p.update(1.f);
    CHECK(p.builds[b2].items.amount[I_copper] == 0, "unpowered phase conveyor moves nothing");
    int sol = p.addBuilding(B_combustion_generator, 5, 4, TeamSharded, 0);
    p.builds[sol].items.add(I_coal, 10);
    int node = p.addBuilding(B_power_node, 8, 3, TeamSharded, 0);
    p.togglePowerLink(node, b2); p.togglePowerLink(node, b1);
    for (int i = 0; i < 300; i++) p.update(1.f);
    CHECK(p.builds[b1].items.total + p.builds[b2].items.total == 10 && p.builds[b2].items.total > 0,
          "powered phase conveyor moved %d of 10 items, none lost", p.builds[b2].items.total);
}

static void testLiquidsLot1() {
    // crossing through a liquid junction: two flows do not mix and both arrive
    Game g; liquidMap(g, 40, 30);
    g.tile(2, 10)->floor = B_shallow_water; g.tile(10, 2)->floor = B_shallow_water;
    g.addBuilding(B_mechanical_pump, 2, 10, TeamSharded, 0);
    g.addBuilding(B_mechanical_pump, 10, 2, TeamSharded, 0);
    for (int x = 3; x <= 9; x++) g.addBuilding(B_conduit, x, 10, TeamSharded, 0);
    g.addBuilding(B_liquid_junction, 10, 10, TeamSharded, 0);
    for (int x = 11; x <= 13; x++) g.addBuilding(B_conduit, x, 10, TeamSharded, 0);
    int east = g.addBuilding(B_liquid_router, 14, 10, TeamSharded, 0);
    for (int y = 3; y <= 9; y++) g.addBuilding(B_conduit, 10, y, TeamSharded, 1);
    for (int y = 11; y <= 13; y++) g.addBuilding(B_conduit, 10, y, TeamSharded, 1);
    int north = g.addBuilding(B_liquid_router, 10, 14, TeamSharded, 0);
    g.addBuilding(B_plated_conduit, 15, 10, TeamSharded, 0);  // router dumps into it; plated end: no leak
    for (int i = 0; i < 60 * 30; i++) g.update(1.f);
    CHECK(g.builds[east].liquidAmount > 1 && g.builds[north].liquidAmount > 1 && g.buildAt(10, 10)->liquidAmount == 0,
          "liquid junction crossing: east %.1f, north %.1f, junction holds nothing", g.builds[east].liquidAmount, g.builds[north].liquidAmount);
    CHECK(std::fabs(g.liquidPumped - (liquidInWorld(g) + g.liquidLeaked)) < 1e-4 * g.liquidPumped && g.liquidLeaked == 0,
          "junction network conserves %.1f water, plated end does not leak", g.liquidPumped);
    // plated conduit refuses side input from a non-conduit, saturates without leaking
    Building& pl = *g.buildAt(15, 10);
    CHECK(pl.liquidAmount > 15.f, "plated conduit saturated (%.1f / 16)", pl.liquidAmount);
    // bridge conduit over 4 tiles, with a dead end -> saturation, conservation
    Game b; liquidMap(b, 40, 20);
    b.tile(2, 8)->floor = B_shallow_water;
    b.addBuilding(B_mechanical_pump, 2, 8, TeamSharded, 0);
    int c1 = b.addBuilding(B_bridge_conduit, 3, 8, TeamSharded, 0);
    int c2 = b.addBuilding(B_bridge_conduit, 7, 8, TeamSharded, 0);
    CHECK(b.toggleBridgeLink(c1, c2) && !b.toggleBridgeLink(c1, b.addBuilding(B_bridge_conduit, 12, 8, TeamSharded, 0)) ,
          "bridge conduit links at 4 tiles, not beyond");
    int sink = b.addBuilding(B_liquid_tank, 9, 8, TeamSharded, 0);  // 8..10: next to the end bridge
    for (int i = 0; i < 60 * 20; i++) b.update(1.f);
    CHECK(b.builds[sink].liquidAmount > 50, "bridge conduit delivered %.1f water", b.builds[sink].liquidAmount);
    CHECK(std::fabs(b.liquidPumped - liquidInWorld(b)) < 1e-4 * b.liquidPumped, "bridge chain conserves water");
    // rotary pump: 2x2 on water, 0.2/tick/tile, needs power
    Game r; liquidMap(r, 40, 20);
    for (int y = 5; y <= 6; y++) for (int x = 5; x <= 6; x++) r.tile(x, y)->floor = B_shallow_water;
    int rp = r.addBuilding(B_rotary_pump, 5, 5, TeamSharded, 0);
    r.update(1.f);
    CHECK(r.builds[rp].liquidAmount == 0, "unpowered rotary pump does not pump");
    int gen = r.addBuilding(B_combustion_generator, 7, 5, TeamSharded, 0);
    r.builds[gen].items.add(I_coal, 20);
    for (int i = 0; i < 3; i++) r.update(1.f);
    float before = r.builds[rp].liquidAmount;
    r.update(1.f);
    CHECK(std::fabs(r.builds[rp].liquidAmount - before - 4 * 0.2f) < 1e-3f, "powered rotary pump: 4 tiles x 0.2 = %.2f per tick",
          r.builds[rp].liquidAmount - before);
    // save / reload of the lot (names table): unloader filter, links, liquids
    auto bytes = saveGame(g);
    Game h;
    CHECK(loadGame(h, bytes) && std::fabs(liquidInWorld(h) - liquidInWorld(g)) < 1e-3 && h.buildAt(10, 10)->block == B_liquid_junction,
          "lot 1 network saved and reloaded");
    auto bb = saveGame(b); Game hb;
    CHECK(loadGame(hb, bb) && hb.buildAt(3, 8)->link == 8 * hb.width + 7, "bridge conduit link kept after reload");
    for (int i = 0; i < 120; i++) hb.update(1.f);
    CHECK(hb.buildAt(9, 8)->liquidAmount > b.builds[sink].liquidAmount, "reloaded bridge keeps flowing");
}

static void testSaveV2From03() {
    std::vector<uint8_t> d = fixture("save_v2_0.3.sav");
    Game g;
    bool ok = !d.empty() && loadGame(g, d);
    CHECK(ok, "0.3 save (format 2, 84-block table) loads in this build (%d blocks)", (int)BLOCK_COUNT);
    if (!ok) return;
    CHECK(g.core(TeamSharded)->items.amount[I_copper] == 123 && std::fabs(liquidInWorld(g) - 70.0) < 1e-3 &&
          g.buildAt(8, 8)->block == B_liquid_tank, "0.3 save: core items, tank and 70 water restored");
}

// ---------------------------------------------------------------- 0.4 lot 2a: drills, water boost, diode, large battery
static long drillOutput(bool water, bool power, float seconds) {
    Game g; emptyMap(g, 40, 20); g.spawnPlayer = false;
    g.addBuilding(B_core_shard, 35, 15, TeamSharded, 0);
    for (int y = 4; y <= 6; y++) for (int x = 4; x <= 6; x++) g.tile(x, y)->ore = B_ore_titanium;
    int drill = g.addBuilding(B_laser_drill, 5, 5, TeamSharded, 0);  // 3x3: 4..6
    int box = g.addBuilding(B_vault, 5, 8, TeamSharded, 0);           // 3x3 above: collects the output
    if (power)  // two combustion generators touching the drill: 2/tick for the 1.1/tick drill
        for (int y = 4; y <= 5; y++) { int gen = g.addBuilding(B_combustion_generator, 3, y, TeamSharded, 0); g.builds[gen].items.add(I_coal, 10); }
    for (int i = 0; i < (int)(seconds * 60); i++) {
        if (water) { Building& d = g.builds[drill]; d.liquid = L_water; d.liquidAmount = 5; }  // a pump would keep it full
        for (auto& o : g.builds) if (o.alive && o.block == B_combustion_generator && o.items.total < 5) o.items.add(I_coal, 5);
        g.update(1.f);
    }
    return g.builds[box].items.amount[I_titanium];
}

static void testLot2a() {
    long none = drillOutput(false, false, 60);
    CHECK(none == 0, "unpowered laser drill produces nothing (%ld)", none);
    long dry = drillOutput(false, true, 120), wet = drillOutput(true, true, 120);
    // 60 / (280 + 50 * 3) * 9 tiles = 1.26 items/s; water boost x 1.6^2
    CHECK(dry > 110 && dry < 155, "laser drill on 9 titanium: %ld items in 120 s (1.26/s at full warmup)", dry);
    float ratio = (float)wet / (float)dry;
    CHECK(ratio > 2.2f && ratio < 2.7f, "water boost ratio %.2f (liquidBoostIntensity 1.6, squared)", ratio);
    // large battery capacity and diode
    Game g; emptyMap(g, 40, 20); g.spawnPlayer = false;
    g.addBuilding(B_core_shard, 35, 15, TeamSharded, 0);
    int big = g.addBuilding(B_battery_large, 5, 5, TeamSharded, 0);  // 4..6
    int dio = g.addBuilding(B_diode, 7, 5, TeamSharded, 0);           // back = big (6,5), front = (8,5)
    int small = g.addBuilding(B_battery, 8, 5, TeamSharded, 0);
    g.builds[big].powerStored = 40000;
    g.update(1.f);
    CHECK(g.builds[big].graph != g.builds[small].graph && g.builds[dio].graph < 0, "diode separates two networks and joins none");
    for (int i = 0; i < 60; i++) g.update(1.f);
    float total = g.builds[big].powerStored + g.builds[small].powerStored;
    CHECK(g.builds[small].powerStored > 3900.f && std::fabs(total - 40000.f) < 1.f,
          "diode charged the front battery (%.0f / 4000), energy conserved (%.0f)", g.builds[small].powerStored, total);
    g.builds[small].powerStored = 4000; g.builds[big].powerStored = 0;
    for (int i = 0; i < 60; i++) g.update(1.f);
    CHECK(g.builds[big].powerStored < 1.f, "diode is one-way (front -> back moves nothing)");
    CHECK(std::fabs(kBlocks[B_battery_large].powerBuffer - 50000.f) < 1, "large battery buffer 50000");
    // reload
    auto bytes = saveGame(g); Game h;
    CHECK(loadGame(h, bytes) && h.buildAt(7, 5)->block == B_diode && std::fabs(h.buildAt(8, 5)->powerStored - 4000.f) < 1,
          "diode and battery charge kept after reload");
}

// ---------------------------------------------------------------- 0.4 lot 2b: liquid industry, differential, reactor
static int poweredBlock(Game& g, int16_t block, int x, int y) {
    // the block plus a charged large battery touching its left side (3x3 at x - 2 - size/2)
    int b = g.addBuilding(block, x, y, TeamSharded, 0);
    int x0, y0, x1, y1; g.linkedTiles(block, x, y, x0, y0, x1, y1);
    int bat = g.addBuilding(B_battery_large, x0 - 2, y0 + 1, TeamSharded, 0);
    g.builds[bat].powerStored = 50000;
    return b;
}

static void topUp(Building& b, int liquid, float amount) { b.liquid = (int16_t)liquid; b.liquidAmount = amount; }

static void testLot2b() {
    // cultivator: 18/60 water + 80/60 power -> 1 spore pod / 100 ticks
    Game g; emptyMap(g, 60, 40); g.spawnPlayer = false;
    g.addBuilding(B_core_shard, 55, 35, TeamSharded, 0);
    int cult = poweredBlock(g, B_cultivator, 10, 10);
    for (int i = 0; i < 1000; i++) { topUp(g.builds[cult], L_water, 10); g.update(1.f); }
    int pods = g.builds[cult].items.amount[I_spore_pod];
    CHECK(pods >= 9 && pods <= 10, "cultivator: %d spore pods in 1000 ticks (craftTime 100)", pods);
    CHECK(std::fabs(g.liquidConsumed - 18.0 / 60.0 * 1000) < 2, "cultivator used %.1f water (18/60 per tick)", g.liquidConsumed);
    // spore press -> oil into a tank, conserved
    int press = poweredBlock(g, B_spore_press, 10, 20);
    int tank = g.addBuilding(B_liquid_tank, 13, 21, TeamSharded, 0);
    g.builds[press].items.add(I_spore_pod, 10);
    double produced0 = g.liquidProduced;
    for (int i = 0; i < 600; i++) g.update(1.f);
    double oil = g.builds[tank].liquidAmount + g.builds[press].outAmount;
    CHECK(g.builds[tank].liquid == L_oil && g.builds[tank].liquidAmount > 50, "spore press filled the tank with %.1f oil", g.builds[tank].liquidAmount);
    CHECK(std::fabs((g.liquidProduced - produced0) - oil) < 1e-3, "oil conserved: produced %.2f = stored %.2f", g.liquidProduced - produced0, oil);
    // plastanium compressor: 0.25 oil + 2 titanium + 3 power -> 1 plastanium / 60 ticks
    int comp = poweredBlock(g, B_plastanium_compressor, 30, 10);
    g.builds[comp].items.add(I_titanium, 10);
    for (int i = 0; i < 600; i++) { topUp(g.builds[comp], L_oil, 10); g.update(1.f); }
    CHECK(g.builds[comp].items.amount[I_plastanium] == 5, "plastanium compressor: %d plastanium from 10 titanium",
          (int)g.builds[comp].items.amount[I_plastanium]);
    // cryofluid mixer: water in and cryofluid out at the same time
    int mix = poweredBlock(g, B_cryofluid_mixer, 30, 20);
    g.builds[mix].items.add(I_titanium, 10);
    for (int i = 0; i < 200; i++) { topUp(g.builds[mix], L_water, 10); g.update(1.f); }
    CHECK(g.builds[mix].outLiquid == L_cryofluid && g.builds[mix].outAmount > 9.9f && g.builds[mix].liquid == L_water,
          "cryofluid mixer holds water (input) and %.1f cryofluid (output)", g.builds[mix].outAmount);
    CHECK(g.status(g.builds[mix]).reason == Reason::LiquidFull, "mixer with no outlet: output full");
    // melter -> separator: 5/3/2/2 weighted results
    Game h; emptyMap(h, 60, 40); h.spawnPlayer = false;
    h.addBuilding(B_core_shard, 55, 35, TeamSharded, 0);
    int sep = poweredBlock(h, B_separator, 20, 20);
    long counts[ITEM_COUNT] = {};
    for (int i = 0; i < 60 * 600; i++) {
        topUp(h.builds[sep], L_slag, 10);
        h.update(1.f);
        Building& sb = h.builds[sep];
        for (int it = 0; it < ITEM_COUNT; it++) if (sb.items.amount[it] > 0) { counts[it] += sb.items.amount[it]; sb.items.remove(it, sb.items.amount[it]); }
    }
    long tot = counts[I_copper] + counts[I_lead] + counts[I_graphite] + counts[I_titanium];
    CHECK(tot > 900 && std::fabs(counts[I_copper] / (double)tot - 5 / 12.0) < 0.04 && std::fabs(counts[I_titanium] / (double)tot - 2 / 12.0) < 0.04,
          "separator: %ld results, copper %.2f / titanium %.2f (5/12, 2/12)", tot, counts[I_copper] / (double)tot, counts[I_titanium] / (double)tot);
    int melt = poweredBlock(h, B_melter, 40, 20);
    h.builds[melt].items.add(I_scrap, 5);
    for (int i = 0; i < 120; i++) h.update(1.f);
    CHECK(h.builds[melt].outLiquid == L_slag && h.builds[melt].outAmount > 9.9f && h.builds[melt].items.amount[I_scrap] < 5, "melter turns scrap into slag");
    // differential generator: pyratite + 0.1 cryofluid -> 18 / tick; no coolant -> stop
    Game d; emptyMap(d, 40, 30); d.spawnPlayer = false;
    d.addBuilding(B_core_shard, 35, 25, TeamSharded, 0);
    int dif = d.addBuilding(B_differential_generator, 10, 10, TeamSharded, 0);
    d.builds[dif].items.add(I_pyratite, 10);
    for (int i = 0; i < 60; i++) { topUp(d.builds[dif], L_cryofluid, 10); d.update(1.f); }
    CHECK(std::fabs(d.builds[dif].productionEfficiency - 1.f) < 1e-3, "differential: efficiency %.2f (consumeItem, multiplier 1) = 1080/s",
          d.builds[dif].productionEfficiency);
    d.builds[dif].liquidAmount = 0;
    for (int i = 0; i < 5; i++) d.update(1.f);
    CHECK(d.status(d.builds[dif]).reason == Reason::MissingLiquid && d.builds[dif].productionEfficiency < 0.01f, "differential without cryofluid stops");
    // thorium reactor: cooled stays cold; uncooled overheats, alerts, explodes and damages the area
    Game r; emptyMap(r, 60, 40); r.spawnPlayer = false;
    r.addBuilding(B_core_shard, 55, 35, TeamSharded, 0);
    int cool = r.addBuilding(B_thorium_reactor, 10, 10, TeamSharded, 0);
    int hot = r.addBuilding(B_thorium_reactor, 30, 10, TeamSharded, 0);
    int wall = r.addBuilding(B_copper_wall, 34, 10, TeamSharded, 0);
    r.builds[cool].items.add(I_thorium, 30); r.builds[hot].items.add(I_thorium, 30);
    float maxHeatCool = 0; bool alerted = false;
    for (int i = 0; i < 60 * 30 && r.builds[hot].alive; i++) {
        topUp(r.builds[cool], L_cryofluid, 30);
        r.update(1.f);
        maxHeatCool = std::max(maxHeatCool, r.builds[cool].heat);
        if (r.builds[hot].alive && r.status(r.builds[hot]).reason == Reason::Overheat) alerted = true;
    }
    CHECK(maxHeatCool < 0.05f && r.builds[cool].productionEfficiency > 0.9f, "cooled reactor: heat %.3f, 900/s", maxHeatCool);
    CHECK(alerted && !r.builds[hot].alive && !r.builds[wall].alive, "uncooled reactor: overheat alert, explosion destroyed it and the wall 4 tiles away");
    CHECK(r.builds[cool].alive, "the cooled reactor 20 tiles away survived the 19-tile blast");
    // save format 3 keeps produced liquids and heat
    Game s2; emptyMap(s2, 40, 30); s2.spawnPlayer = false;
    s2.addBuilding(B_core_shard, 35, 25, TeamSharded, 0);
    int m2 = s2.addBuilding(B_cryofluid_mixer, 10, 10, TeamSharded, 0);
    s2.builds[m2].outLiquid = L_cryofluid; s2.builds[m2].outAmount = 7.5f;
    int r2 = s2.addBuilding(B_thorium_reactor, 20, 10, TeamSharded, 0);
    s2.builds[r2].heat = 0.25f;
    auto bytes = saveGame(s2); Game t2;
    CHECK(loadGame(t2, bytes) && std::fabs(t2.buildAt(10, 10)->outAmount - 7.5f) < 1e-4 && std::fabs(t2.buildAt(20, 10)->heat - 0.25f) < 1e-4,
          "format 3: output liquid and reactor heat restored");
}

static long copperOutsideCore(Game& g) {
    long n = 0;
    for (auto& b : g.builds) if (b.alive && b.def().type != BType::Core) n += b.items.amount[I_copper];
    return n;
}

static void testPlastaniumAndCultivator() {
    // StackConveyor: unloader -> load dock, 5 move tiles, unload end dumping into the core
    Game g; emptyMap(g, 40, 20); g.spawnPlayer = false;
    g.addBuilding(B_core_shard, 16, 5, TeamSharded, 0);
    int cont = g.addBuilding(B_container, 5, 5, TeamSharded, 0);
    g.builds[cont].items.add(I_copper, 300);
    g.addBuilding(B_unloader, 7, 5, TeamSharded, 0);
    int pc[7];
    for (int x = 8; x <= 14; x++) pc[x - 8] = g.addBuilding(B_plastanium_conveyor, x, 5, TeamSharded, 0);
    CHECK(g.builds[pc[0]].stackState == 1 && g.builds[pc[3]].stackState == 0 && g.builds[pc[6]].stackState == 2,
          "plastanium line states: load %d, move %d, unload %d", g.builds[pc[0]].stackState, g.builds[pc[3]].stackState, g.builds[pc[6]].stackState);
    CHECK((g.builds[pc[3]].blendprox & 5) == 5 && !(g.builds[pc[3]].blendprox & 10), "middle tile blends front and back only (edges on the sides)");
    int maxStack = 0, firstArrival = -1;
    long total0 = copperOutsideCore(g);
    bool conserved = true;
    for (int i = 0; i < 60 * 40; i++) {
        g.update(1.f);
        for (int k = 1; k < 6; k++) maxStack = std::max(maxStack, (int)g.builds[pc[k]].items.total);
        if (firstArrival < 0 && g.builds[pc[6]].items.total > 0) firstArrival = i;
        if (copperOutsideCore(g) + g.itemsDelivered[I_copper] != total0) conserved = false;
        if (i == 600) {  // save and reload in transit
            auto bytes = saveGame(g); Game h;
            bool ok = loadGame(h, bytes);
            CHECK(ok && copperOutsideCore(h) + h.itemsDelivered[I_copper] == total0 && h.buildAt(10, 5)->stackState == 0 &&
                  h.buildAt(14, 5)->stackState == 2, "plastanium: reload in transit keeps %ld copper and the states", total0);
            g = std::move(h);
            for (int x = 8; x <= 14; x++) pc[x - 8] = g.buildIndexAt(x, 5);
        }
    }
    CHECK(maxStack == 10, "stacks of %d items (itemCapacity 10) travel the line", maxStack);
    // a stack crosses one tile per 1 / speed = 15 ticks of cooldown: 6 hops ~ 90 ticks after the first full load
    CHECK(firstArrival > 0 && firstArrival < 220, "first stack reached the unload end after %d ticks", firstArrival);
    CHECK(conserved && g.itemsDelivered[I_copper] == 300, "plastanium: all 300 copper delivered, none lost or duplicated (%ld)", g.itemsDelivered[I_copper]);
    // replacing a loaded conveyor by a plastanium conveyor keeps its items (StackConveyorBuild.overwrote)
    Game r; emptyMap(r, 20, 10); r.spawnPlayer = false;
    int c = r.addBuilding(B_conveyor, 5, 5, TeamSharded, 0);
    Building tmp; r.handleItem(r.builds[c], tmp, I_copper);
    CHECK(r.validPlace(B_plastanium_conveyor, 5, 5, 0, TeamSharded), "a plastanium conveyor can replace a conveyor");
    int p = r.addBuilding(B_plastanium_conveyor, 5, 5, TeamSharded, 0);
    CHECK(r.builds[p].items.amount[I_copper] == 1 && r.builds[p].link >= 0, "replaced conveyor's item kept as a stack");
    // AttributeCrafter: cultivator on moss (spores 0.15 x 4 tiles) works 1.6x faster
    Game a; emptyMap(a, 60, 30); a.spawnPlayer = false;
    a.addBuilding(B_core_shard, 55, 25, TeamSharded, 0);
    for (int y = 10; y <= 11; y++) for (int x = 30; x <= 31; x++) a.tile(x, y)->floor = B_moss;
    int plain = poweredBlock(a, B_cultivator, 10, 10);
    int moss = poweredBlock(a, B_cultivator, 30, 10);
    CHECK(std::fabs(a.builds[moss].attrsum - 0.6f) < 1e-4, "cultivator on moss: attrsum %.2f", a.builds[moss].attrsum);
    for (int i = 0; i < 500; i++) { topUp(a.builds[plain], L_water, 10); topUp(a.builds[moss], L_water, 10); a.update(1.f); }
    float pp = a.builds[plain].items.amount[I_spore_pod] + a.builds[plain].progress;
    float pm = a.builds[moss].items.amount[I_spore_pod] + a.builds[moss].progress;
    CHECK(std::fabs(pm / pp - 1.6f) < 0.03f, "cultivator: %.2f crafts on stone, %.2f on moss in 500 ticks (ratio %.3f, expected 1.6)", pp, pm, pm / pp);
}

// empty map with a far core (no core: Logic.checkGameState ends the game)
static void arena(Game& g, int w, int h) {
    emptyMap(g, w, h); g.spawnPlayer = false;
    g.addBuilding(B_core_shard, w - 3, h - 3, TeamSharded, 0);
}
static void feed(Game& g, int b, int item, int n) {
    Building fake; fake.alive = true; fake.block = B_router; fake.team = TeamSharded; fake.tx = g.builds[b].tx - 2; fake.ty = g.builds[b].ty;
    for (int i = 0; i < n; i++) if (g.acceptItem(g.builds[b], fake, item)) g.handleItem(g.builds[b], fake, item);
}
static int dummy(Game& g, int16_t type, float tx, float ty, float hp = 1e6f) {
    // a static target: flagged as a player-controlled unit, so the AI neither moves nor shoots it
    int u = g.spawnUnit(type, TeamCrux, tx * tilesize, ty * tilesize);
    g.units[u].health = hp; g.units[u].isPlayer = true;
    return u;
}
static int bulletsOf(Game& g, uint8_t team) { int n = 0; for (auto& b : g.bullets) if (b.alive && b.team == team) n++; return n; }

static void testLot3Statuses() {
    // StatusEffects.burning: 0.167 / tick; wet + shocked: transitionDamage 14; opposites cancel; floor status
    Game g; arena(g, 40, 30);
    int a = dummy(g, U_dagger, 10, 10, 1000);
    g.applyStatus(g.units[a], ST_burning, 600);
    for (int i = 0; i < 60; i++) g.update(1.f);
    CHECK(std::fabs((1000 - g.units[a].health) - 0.167f * 60) < 0.2f, "burning: %.2f damage in 60 ticks (0.167/tick)", 1000 - g.units[a].health);
    g.applyStatus(g.units[a], ST_wet, 200);  // opposite: burning time -= 100 (540 left -> 440), wet not added
    CHECK(g.units[a].nstatus == 1 && g.units[a].statuses[0].id == ST_burning && std::fabs(g.units[a].statuses[0].time - 440) < 1.5f,
          "wet on a burning unit: burning shortened to %.0f ticks (time - 200 / 2)", g.units[a].statuses[0].time);
    int b = dummy(g, U_dagger, 20, 10, 1000);
    g.applyStatus(g.units[b], ST_wet, 300);
    float h0 = g.units[b].health;
    g.applyStatus(g.units[b], ST_shocked, 10);
    CHECK(std::fabs(h0 - g.units[b].health - 14) < 0.01f && g.units[b].nstatus == 1, "wet + shocked: %.1f reaction damage (transitionDamage 14), shocked is reactive",
          h0 - g.units[b].health);
    int c = dummy(g, U_dagger, 30, 10, 1000);
    g.applyStatus(g.units[c], ST_freezing, 300);
    g.update(1.f);
    CHECK(std::fabs(g.units[c].speedMul - 0.6f) < 1e-4 && std::fabs(g.units[c].healthMul - 0.8f) < 1e-4, "freezing: speed x%.2f, health x%.2f",
          g.units[c].speedMul, g.units[c].healthMul);
    float hc = g.units[c].health; g.damageUnit(c, 8);
    CHECK(std::fabs(hc - g.units[c].health - 10) < 1e-3, "frozen unit takes %.1f from an 8 damage hit (/ healthMultiplier 0.8)", hc - g.units[c].health);
    g.tile(10, 20)->floor = B_shallow_water;
    int w = dummy(g, U_dagger, 10, 20);
    g.update(1.f);
    CHECK(g.hasStatus(g.units[w], ST_wet), "dagger standing in shallow water is wet (Floor.status, 90 ticks)");
    // save format 4 keeps statuses (static targets are flagged as players, which saves skip)
    for (auto& u : g.units) u.isPlayer = false;
    auto bytes = saveGame(g); Game h;
    bool ok = loadGame(h, bytes);
    int st = 0; for (auto& u : h.units) if (u.alive) st += u.nstatus;
    CHECK(ok && st >= 4, "format 4: %d unit status effects restored", st);
}

static void testLot3Turrets() {
    // coolant: duo reload 20, consumeCoolant(0.1), coolantMultiplier 5 -> water x(1 + 0.1*0.4*5) = 1.2, cryofluid x1.45
    int shots[3];
    for (int k = 0; k < 3; k++) {
        Game g; arena(g, 40, 30);
        int duo = g.addBuilding(B_duo, 10, 10, TeamSharded, 0);
        dummy(g, U_dagger, 18, 10);
        int used = 0;
        for (int i = 0; i < 1200; i++) {
            if (g.builds[duo].totalAmmo < 4) { used += g.builds[duo].totalAmmo; feed(g, duo, I_copper, 10); used -= g.builds[duo].totalAmmo; }
            if (k == 1) topUp(g.builds[duo], L_water, 10);
            if (k == 2) topUp(g.builds[duo], L_cryofluid, 10);
            g.update(1.f);
        }
        shots[k] = -used - g.builds[duo].totalAmmo;
    }
    CHECK(std::abs(shots[1] * 100 / shots[0] - 120) <= 3 && std::abs(shots[2] * 100 / shots[0] - 145) <= 4,
          "duo coolant: %d shots dry, %d with water (x1.2), %d with cryofluid (x1.45)", shots[0], shots[1], shots[2]);
    {   // a duo accepts water and cryofluid from a conduit, not oil
        Game g; arena(g, 20, 20);
        int duo = g.addBuilding(B_duo, 10, 10, TeamSharded, 0);
        int cd = g.addBuilding(B_conduit, 9, 10, TeamSharded, 0);
        CHECK(g.acceptLiquid(g.builds[duo], g.builds[cd], L_water) && g.acceptLiquid(g.builds[duo], g.builds[cd], L_cryofluid) &&
              !g.acceptLiquid(g.builds[duo], g.builds[cd], L_oil) && !g.acceptLiquid(g.builds[duo], g.builds[cd], L_slag),
              "duo coolant filter: water, cryofluid; no oil (flammable), no slag (hot)");
    }
    {   // salvo: 4 shots 3 ticks apart, consumeAmmoOnce = false (one round per bullet)
        Game g; arena(g, 60, 30);
        int sv = g.addBuilding(B_salvo, 10, 10, TeamSharded, 0);
        feed(g, sv, I_graphite, 5);
        int ammo0 = g.builds[sv].totalAmmo;
        dummy(g, U_dagger, 30, 10);
        int maxB = 0, firstFrame = -1, lastFrame = -1;
        for (int i = 0; i < 200 && lastFrame < 0; i++) {
            int before = bulletsOf(g, TeamSharded);
            g.update(1.f);
            int now = bulletsOf(g, TeamSharded);
            if (now > before && firstFrame < 0) firstFrame = i;
            maxB = std::max(maxB, now);
            if (firstFrame >= 0 && maxB == 4 && lastFrame < 0) lastFrame = i;
        }
        CHECK(ammo0 == 20 && maxB == 4 && lastFrame - firstFrame == 9 && g.builds[sv].totalAmmo == 16,
              "salvo: volley of %d bullets over %d ticks (shotDelay 3), ammo %d -> %d", maxB, lastFrame - firstFrame, ammo0, g.builds[sv].totalAmmo);
    }
    {   // scorch: flames pierce, burn (status 240 ticks); coal ammo x3
        Game g; arena(g, 40, 30);
        int sc = g.addBuilding(B_scorch, 10, 10, TeamSharded, 0);
        feed(g, sc, I_coal, 5);
        int a = dummy(g, U_dagger, 14, 10), b = dummy(g, U_dagger, 16, 10);
        for (int i = 0; i < 60; i++) g.update(1.f);
        CHECK(g.builds[sc].totalAmmo < 15 && g.hasStatus(g.units[a], ST_burning) && g.hasStatus(g.units[b], ST_burning) && g.units[b].health < 1e6f,
              "scorch: flames pierced both daggers and set them burning");
    }
    {   // lancer: 6 power/tick, 40 tick charge, laser 140 damage, pierceCap 4; plastanium wall absorbs it
        Game g; arena(g, 60, 30);
        int ln = poweredBlock(g, B_lancer, 10, 10);
        int us[5];
        for (int k = 0; k < 5; k++) us[k] = dummy(g, U_dagger, 16 + k * 2, 10);
        int firstHit = -1;
        for (int i = 0; i < 200; i++) {
            g.update(1.f);
            if (firstHit < 0 && g.units[us[0]].health < 1e6f) firstHit = i;
        }
        int hitN = 0; for (int k = 0; k < 5; k++) if (g.units[us[k]].health < 1e6f) hitN++;
        float dmg = 1e6f - g.units[us[0]].health;
        CHECK(hitN == 4, "lancer laser pierced %d of 5 daggers in a line (pierceCap 4)", hitN);
        CHECK(firstHit >= 40 && std::fmod(dmg, 140.f) < 1e-2, "lancer: first hit after %d ticks (charge 40), %.0f damage (140 per shot)", firstHit, dmg);
        Game n; arena(n, 60, 30);
        int l2 = n.addBuilding(B_lancer, 10, 10, TeamSharded, 0);
        int d2 = dummy(n, U_dagger, 16, 10);
        for (int i = 0; i < 300; i++) n.update(1.f);
        CHECK(n.units[d2].health == 1e6f && n.status(n.builds[l2]).reason == Reason::NoPower, "unpowered lancer does not fire (status: no power)");
        Game w; arena(w, 60, 30);
        poweredBlock(w, B_lancer, 10, 10);
        int pw = w.addBuilding(B_plastanium_wall, 14, 10, TeamCrux, 0);
        int d3 = dummy(w, U_dagger, 18, 10);
        for (int i = 0; i < 200; i++) w.update(1.f);
        CHECK(w.units[d3].health == 1e6f, "plastanium wall (absorbLasers) stopped the laser before the dagger");
        (void)pw;
    }
    {   // arc: lightning (damage 20, length 25) hits ground units, not air; wet targets take the shock reaction
        Game g; arena(g, 60, 30);
        poweredBlock(g, B_arc, 10, 10);
        int d = dummy(g, U_dagger, 16, 10);
        int f = dummy(g, U_flare, 16, 12);
        g.units[f].vx = g.units[f].vy = 0;
        for (int i = 0; i < 120; i++) { g.units[f].x = 16 * tilesize; g.units[f].y = 12 * tilesize; g.update(1.f); }
        CHECK(g.units[d].health < 1e6f && g.units[f].health == 1e6f && !g.bolts.empty() + 1, "arc: lightning hit the dagger (%.0f damage), not the flare",
              1e6f - g.units[d].health);
    }
}

static void testLot3Walls() {
    // phase wall: chanceDeflect 10 / damage; surge wall: 5% lightning
    Game g; arena(g, 60, 30);
    int pw = g.addBuilding(B_phase_wall, 20, 10, TeamSharded, 0);
    BulletDef bd = kUnits[U_dagger].weapon.bullet;
    bd.damage = 20;  // chanceDeflect 10 / damage 20 -> 50% deflected (a dagger bullet, 9 damage, always is)
    int deflected = 0, n = 200;
    for (int k = 0; k < n; k++) {
        g.builds[pw].health = g.builds[pw].def().health;
        g.bullets.clear();
        g.createBullet(bd, TeamCrux, 17 * tilesize, 10 * tilesize, 0, -1);
        for (int i = 0; i < 20 && !g.bullets.empty() && g.bullets[0].alive; i++) g.updateBullets(1.f);
        if (!g.bullets.empty() && g.bullets[0].team == TeamSharded) deflected++;
    }
    CHECK(deflected > n * 35 / 100 && deflected < n * 65 / 100, "phase wall deflected %d of %d dagger bullets (chance 10/20)", deflected, n);
    Game s; arena(s, 60, 30);
    int sw = s.addBuilding(B_surge_wall, 20, 10, TeamSharded, 0);
    int bolts = 0;
    for (int k = 0; k < 400; k++) {
        s.builds[sw].health = s.builds[sw].def().health;
        s.bolts.clear();
        s.createBullet(bd, TeamCrux, 17 * tilesize, 10 * tilesize, 0, -1);
        for (int i = 0; i < 20; i++) s.updateBullets(1.f);
        if (!s.bolts.empty()) bolts++;
    }
    CHECK(bolts >= 8 && bolts <= 36, "surge wall: lightning on %d of 400 hits (lightningChance 0.05)", bolts);
}

static void testLot3Projectors() {
    // mender: reload 200, healPercent 4 (+4 with silicon, range 40 + 20)
    Game g; arena(g, 60, 40);
    int m = poweredBlock(g, B_mender, 10, 10);
    int wall = g.addBuilding(B_copper_wall, 13, 10, TeamSharded, 0);
    float maxh = g.builds[wall].def().health;
    g.builds[wall].health = 10;
    int heals = 0; float last = 10;
    for (int i = 0; i < 1300; i++) { g.update(1.f); if (g.builds[wall].health > last + 0.01f) { heals++; last = g.builds[wall].health; } }
    CHECK(heals >= 5 && heals <= 6 && std::fabs(g.builds[wall].health - 10 - heals * maxh * 0.04f) < 0.5f,
          "mender: %d heals of 4%% in 1300 ticks (reload 200, heat warmup), wall at %.1f", heals, g.builds[wall].health);
    feed(g, m, I_silicon, 2);
    float before = g.builds[wall].health = 10;
    for (int i = 0; i < 400; i++) g.update(1.f);
    CHECK(g.builds[wall].health - before > maxh * 0.04f * 1.5f, "silicon boost: heal per cycle up to 8%% (phaseBoost 4)");
    // overdrive projector: graphite press in range crafts x1.5
    Game o; arena(o, 60, 40);
    poweredBlock(o, B_overdrive_projector, 20, 20);
    int pin = o.addBuilding(B_graphite_press, 24, 20, TeamSharded, 0);
    int pout = o.addBuilding(B_graphite_press, 50, 20, TeamSharded, 0);
    for (int i = 0; i < 900; i++) {
        for (int p : {pin, pout}) if (o.builds[p].items.amount[I_coal] < 4) feed(o, p, I_coal, 4);
        o.builds[pin].items.amount[I_graphite] = 0; o.builds[pout].items.amount[I_graphite] = 0;
        o.update(1.f);
    }
    float tsIn = o.builds[pin].timeScale, tsOut = o.builds[pout].timeScale;
    CHECK(std::fabs(tsIn - 1.5f) < 1e-4 && tsOut == 1.f, "overdrive: timeScale %.2f in range, %.2f outside", tsIn, tsOut);
    // force projector: absorbs enemy bullets, breaks at 750 buildup, recovers
    Game f; arena(f, 80, 60);
    int fp = poweredBlock(f, B_force_projector, 30, 30);
    for (int i = 0; i < 200; i++) f.update(1.f);  // warmup, radius grows
    BulletDef bd = kUnits[U_dagger].weapon.bullet;
    f.createBullet(bd, TeamCrux, 30 * tilesize + 60, 30 * tilesize, 180, -1);
    f.update(1.f);
    CHECK(std::fabs(f.builds[fp].buildup - bd.damage) < 0.5f && bulletsOf(f, TeamCrux) == 0, "force projector absorbed a %.0f damage bullet: buildup %.1f",
          bd.damage, f.builds[fp].buildup);
    f.builds[fp].buildup = 760;
    f.update(1.f);
    CHECK(f.builds[fp].broken && f.status(f.builds[fp]).reason == Reason::ShieldBroken, "shield broken above 750 buildup");
    int t = 0;
    while (f.builds[fp].broken && t < 5000) { f.update(1.f); t++; }
    CHECK(!f.builds[fp].broken && t > 1900 && t < 2300, "shield back after %d ticks (750 / cooldownBrokenBase 0.35)", t);
    auto bytes = saveGame(f); Game r;
    f.builds[fp].buildup = 123;
    bytes = saveGame(f);
    CHECK(loadGame(r, bytes) && std::fabs(r.buildAt(30, 30)->buildup - 123) < 1e-3, "format 4: shield buildup restored");
    // segment: shoots down enemy bullets (bulletDamage 30 > dagger bullet 20)
    Game s; arena(s, 60, 40);
    poweredBlock(s, B_segment, 20, 20);
    for (int i = 0; i < 10; i++) s.update(1.f);
    s.createBullet(bd, TeamCrux, 20 * tilesize + 100, 20 * tilesize + 30, 200, -1);
    for (int i = 0; i < 30 && bulletsOf(s, TeamCrux); i++) s.update(1.f);
    CHECK(bulletsOf(s, TeamCrux) == 0, "segment destroyed the incoming dagger bullet");
    // parallax: pulls a flying flare toward the turret and damages it 0.3 / tick (same flight without power for reference)
    float fx[2], fh = 0;
    for (int k = 0; k < 2; k++) {
        Game p; arena(p, 80, 60);
        if (k == 0) poweredBlock(p, B_parallax, 20, 20); else p.addBuilding(B_parallax, 20, 20, TeamSharded, 0);
        int fl = p.spawnUnit(U_flare, TeamCrux, 40 * tilesize, 20 * tilesize);
        p.units[fl].health = 1e6f;
        for (int i = 0; i < 90; i++) p.update(1.f);
        fx[k] = p.units[fl].x;
        if (k == 0) fh = 1e6f - p.units[fl].health;
    }
    // damage only while the beam is on target: after retargeting (5 ticks), turning (10 deg/tick) and inside the 240 range
    CHECK(fx[0] < fx[1] - 4 && fh > 0.3f * 30 && fh <= 0.3f * 90 + 0.01f,
          "parallax pulled the flare %.1f units back and dealt %.1f damage (0.3/tick while locked)", fx[1] - fx[0], fh);
}

static void testLot3Fires() {
    Game g; arena(g, 40, 30);
    g.createFire(5, 5);
    int t = 0;
    while (!g.fires.empty() && t < 400) { g.update(1.f); t++; }
    CHECK(t > 90 && t < 140, "fire on bare stone burnt out after %d ticks (no fuel: 9x faster)", t);
    int c = g.addBuilding(B_container, 20, 15, TeamSharded, 0);
    g.builds[c].items.add(I_coal, 300);
    float flam = g.flammability(20, 15);
    g.createFire(20, 15);
    int d = dummy(g, U_dagger, 18, 14, 1000);
    for (int i = 0; i < 600; i++) { g.units[d].x = 20 * tilesize; g.units[d].y = 15 * tilesize; g.update(1.f); }
    CHECK(std::fabs(flam - 3.f) < 1e-3 && g.fires.size() >= 2, "coal container: flammability %.1f, the fire spread to %d tiles", flam, (int)g.fires.size());
    CHECK(g.builds[c].health < g.builds[c].def().health && g.hasStatus(g.units[d], ST_burning), "fire damaged the container and set the dagger burning");
    auto bytes = saveGame(g); Game h;
    CHECK(loadGame(h, bytes) && h.fires.size() == g.fires.size(), "format 4: %d fires restored", (int)h.fires.size());
}

static void testUnitFactories() {
    Game g; emptyMap(g, 32, 32); g.spawnPlayer = false;
    g.addBuilding(B_core_shard, 18, 18, TeamSharded, 0);
    int id = g.addBuilding(B_ground_factory, 10, 10, TeamSharded, 1);
    Building& factory = g.builds[id];
    Building source; source.team = TeamSharded;
    CHECK(!g.acceptItem(factory, source, I_lead), "unconfigured factory declines input");
    factory.factorySelected = true;
    factory.rallyTile = 16 * g.width + 10;
    CHECK(g.acceptItem(factory, source, I_lead) && !g.acceptItem(factory, source, I_coal), "factory filters the selected recipe");
    factory.items.add(I_lead, 20); factory.items.add(I_silicon, 10);
    CHECK(!g.acceptItem(factory, source, I_lead), "factory stores at most two batches per ingredient");
    g.updateBuilding(id, 900);
    CHECK(factory.progress == 0 && g.units.empty(), "no factory progress without power");
    factory.powerStatus = 0.5f;
    g.updateBuilding(id, 900);
    CHECK(std::fabs(factory.progress - 450) < 0.01f && g.units.empty(), "half power advances the unit plan at half speed");
    Game restored;
    CHECK(loadGame(restored, saveGame(g)), "mid-production factory save loads");
    Building& loaded = *restored.buildAt(10, 10);
    CHECK(loaded.factorySelected && loaded.rallyTile == factory.rallyTile && loaded.progress == 450, "plan, progress and rally tile survive reload");
    loaded.powerStatus = 1;
    restored.addBuilding(B_copper_wall, 10, 12, TeamSharded, 0);
    restored.updateBuilding(loaded.id, 450);
    CHECK(loaded.payloadReady && restored.units.empty() && loaded.items.amount[I_silicon] == 0, "solid exit retains the finished, paid Dagger");
    Game again;
    CHECK(loadGame(again, saveGame(restored)), "blocked payload reloads");
    Building& ready = *again.buildAt(10, 10);
    again.removeBuilding(again.buildAt(10, 12)->id, false);
    again.updateBuilding(ready.id, 31);
    CHECK(!ready.payloadReady && again.units.size() == 1 && again.units[0].type == U_dagger &&
          again.units[0].rallyTile == loaded.rallyTile && again.units[0].y == 12 * tilesize,
          "exactly one Dagger exits the rotated factory and inherits rally order");
    again.spawnPlayer = false;
    for (int i = 0; i < 100; i++) again.updateUnits(1);
    CHECK(again.units[0].y > 15 * tilesize && again.units[0].targetBuild < 0 && again.bullets.empty(), "ally follows rally and holds fire around friendly buildings");
    int foe = again.spawnUnit(U_dagger, TeamCrux, 10 * tilesize, 18 * tilesize);
    again.units[0].retarget = 0;
    again.updateUnits(1);
    CHECK(again.units[0].targetUnit == foe, "deployed Dagger targets an enemy");
    int ai = g.addBuilding(B_air_factory, 4, 4, TeamSharded, 2);
    Building& air = g.builds[ai];
    air.factorySelected = true; air.items.add(I_silicon, 15); air.powerStatus = 1;
    for (int i = 0; i < 8; ++i) g.spawnUnit(U_flare, TeamSharded, 4, 4);
    g.updateBuilding(ai, 900);
    CHECK(air.payloadReady && g.units.size() == 8, "Shard unit cap holds ninth Flare");
    g.units[0].alive = false;
    g.updateBuilding(ai, 31);
    CHECK(!air.payloadReady && g.units[0].alive && g.units[0].type == U_flare && g.units[0].x == 2 * tilesize, "Flare deploys when a slot becomes available");
}

static void testGroundRallyPath() {
    Game game; emptyMap(game, 24, 16); game.spawnPlayer = false;
    for (int y = 0; y < game.height; ++y) {
        if (y == 3) continue;
        if (y < 3) game.tile(10, y)->floor = B_deep_water;
        else game.addBuilding(B_copper_wall, 10, y, TeamSharded, 0);
    }
    int unit = game.spawnUnit(U_dagger, TeamSharded, 6 * tilesize, 10 * tilesize);
    int destination = 10 * game.width + 14;
    game.units[unit].rallyTile = destination;
    for (int i = 0; i < 500; ++i) game.updateUnits(1);
    CHECK(game.units[unit].rallyTile == -1 && game.units[unit].x == 14 * tilesize,
          "ground rally detours through the only gap in a wall and deep water barrier");

    int gate = game.addBuilding(B_copper_wall, 10, 3, TeamSharded, 0);
    int returnTile = 10 * game.width + 6;
    game.units[unit].rallyTile = returnTile;
    for (int i = 0; i < 60; ++i) game.updateUnits(1);
    CHECK(game.units[unit].x == 14 * tilesize && game.units[unit].rallyTile == returnTile,
          "blocked rally waits and retains the order");
    game.removeBuilding(gate, false);
    for (int i = 0; i < 500; ++i) game.updateUnits(1);
    CHECK(game.units[unit].rallyTile == -1 && game.units[unit].x == 6 * tilesize,
          "ground rally resumes after the barrier is removed");

    game.units[unit].rallyTile = destination;
    game.updateUnits(1);
    gate = game.addBuilding(B_copper_wall, 10, 3, TeamSharded, 0);
    for (int i = 0; i < 250; ++i) game.updateUnits(1);
    CHECK(game.units[unit].rallyTile == destination && game.units[unit].x < 10 * tilesize,
          "a new wall invalidates an active rally path");
    game.removeBuilding(gate, false);
    for (int i = 0; i < 500; ++i) game.updateUnits(1);
    CHECK(game.units[unit].rallyTile == -1 && game.units[unit].x == 14 * tilesize,
          "the route recovers after a wall was built during travel");

    game.addBuilding(B_copper_wall, 10, 3, TeamSharded, 0);
    int flyer = game.spawnUnit(U_flare, TeamSharded, 6 * tilesize, 10 * tilesize);
    game.units[flyer].rallyTile = destination;
    for (int i = 0; i < 70; ++i) game.updateUnits(1);
    CHECK(game.units[flyer].rallyTile == -1 && game.units[flyer].y == 10 * tilesize,
          "air rally flies directly over the wall");
    game.removeBuilding(game.buildAt(10, 3)->id, false);
    game.units[unit].alive = false;
    for (int y = 8; y < 12; ++y) for (int x = 5; x < 7; ++x) {
        int ally = game.spawnUnit(U_dagger, TeamSharded, x * tilesize, y * tilesize);
        game.units[ally].rallyTile = destination;
    }
    for (int i = 0; i < 900; ++i) game.updateUnits(1);
    CHECK(std::all_of(game.units.begin(), game.units.end(), [](const Unit& ally) { return ally.rallyTile == -1; }),
          "an eight-unit squad crosses a one-tile gap without getting wedged");

}

static int countUnits(Game& g, int type, uint8_t team = TeamSharded) { int n = 0; for (auto& u : g.units) if (u.alive && u.type == type && u.team == team) n++; return n; }

static void testLot4b() {
    // air factory: two plans (flare 900 ticks, mono 2100 ticks), cycled from the configuration grid
    Game g; arena(g, 60, 40);
    int af = poweredBlock(g, B_air_factory, 10, 20);
    Building& f = g.builds[af];
    CHECK(f.def().nplans == 2 && f.def().plans[1].unit == U_mono && std::fabs(f.def().plans[1].time - 2100) < 1e-3,
          "air factory plans: flare, mono (60 * 35 ticks, 30 silicon + 15 lead)");
    f.factorySelected = true; f.plan = 1;
    Building src; src.team = TeamSharded;
    CHECK(g.acceptItem(f, src, I_lead) && !g.acceptItem(g.builds[af], src, I_coal), "mono plan accepts lead, not coal");
    f.items.add(I_silicon, 30); f.items.add(I_lead, 15);
    int t = 0;
    while (countUnits(g, U_mono) == 0 && t < 3000) { g.update(1.f); t++; }
    CHECK(countUnits(g, U_mono) == 1 && t >= 2100 && t < 2200, "mono produced after %d ticks", t);
    // MinerAI: mines the ore the core lacks, carries itemCapacity (20) and delivers to the core
    Game m; arena(m, 60, 40);
    for (int y = 10; y < 14; y++) for (int x = 10; x < 14; x++) m.tile(x, y)->ore = B_ore_copper;
    Building* core = m.core(TeamSharded);
    int mono = m.spawnUnit(U_mono, TeamSharded, 30 * tilesize, 30 * tilesize);
    int maxStack = 0;
    for (int i = 0; i < 60 * 60; i++) { m.update(1.f); maxStack = std::max(maxStack, m.units[mono].stackAmount); }
    long got = m.itemsDelivered[I_copper];
    CHECK(maxStack == 20 && got >= 40 && got % 20 == 0 && core->items.amount[I_copper] == got,
          "mono mined and delivered %ld copper in 60 s, in stacks of %d", got, maxStack);
    // BuilderAI: a destroyed wall is rebuilt by a poly with core resources
    Game p; arena(p, 60, 40);
    Building* pc = p.core(TeamSharded);
    pc->items.add(I_copper, 100);
    int w = p.addBuilding(B_copper_wall, 20, 20, TeamSharded, 0);
    p.damageBuilding(w, 1e6f);
    CHECK(p.broken.size() == 1 && !p.buildAt(20, 20), "destroyed wall registered for rebuilding");
    p.spawnUnit(U_poly, TeamSharded, 50 * tilesize, 30 * tilesize);
    for (int i = 0; i < 60 * 30 && !(p.buildAt(20, 20) && !p.buildAt(20, 20)->constructing); i++) p.update(1.f);
    Building* rw = p.buildAt(20, 20);
    CHECK(rw && rw->block == B_copper_wall && !rw->constructing && pc->items.amount[I_copper] == 94, "poly rebuilt the wall (6 copper from the core)");
    // RepairFieldAbility: poly heals allied units in range by 5 every 480 ticks
    int dg = p.spawnUnit(U_dagger, TeamSharded, 50 * tilesize, 30 * tilesize);
    p.units[dg].health = 100; p.units[dg].isPlayer = true;
    int pl = -1; for (size_t k = 0; k < p.units.size(); k++) if (p.units[k].alive && p.units[k].type == U_poly) pl = (int)k;
    p.units[pl].x = p.units[dg].x; p.units[pl].y = p.units[dg].y; p.units[pl].repairTimer = 0;
    p.plans.clear(); p.broken.clear();
    for (int i = 0; i < 481; i++) { p.units[pl].x = p.units[dg].x; p.units[pl].y = p.units[dg].y; p.update(1.f); }
    CHECK(std::fabs(p.units[dg].health - 105) < 1e-3, "poly repair field: dagger healed to %.0f (+5)", p.units[dg].health);
    // additive reconstructor: ground factory (dagger) -> reconstructor -> mace
    Game r; arena(r, 60, 40);
    int gf = poweredBlock(r, B_ground_factory, 10, 20);
    int rc = r.addBuilding(B_additive_reconstructor, 13, 20, TeamSharded, 0);
    int bat = r.addBuilding(B_battery_large, 13, 23, TeamSharded, 0);
    r.builds[bat].powerStored = 50000;
    r.builds[gf].factorySelected = true;
    r.builds[gf].items.add(I_silicon, 10); r.builds[gf].items.add(I_lead, 10);
    r.builds[rc].items.add(I_silicon, 40); r.builds[rc].items.add(I_graphite, 40);
    int tm = 0, handed = -1;
    while (countUnits(r, U_mace) == 0 && tm < 3000) { r.update(1.f); tm++; if (handed < 0 && r.builds[rc].payloadUnit == U_dagger) handed = tm; }
    CHECK(countUnits(r, U_dagger) == 0 && countUnits(r, U_mace) == 1 && handed >= 900 && tm - handed >= 599 && tm - handed < 700,
          "reconstructor: dagger handed over at %d, mace out %d ticks later (constructTime 600)", handed, tm - handed);
    CHECK(r.builds[rc].items.total == 0, "reconstructor used 40 silicon + 40 graphite");
    // save format 6: reconstructor payload, mono stack, rebuild list
    r.builds[rc].payloadUnit = U_flare; r.builds[rc].progress = 123;
    int mn = r.spawnUnit(U_mono, TeamSharded, 5 * tilesize, 5 * tilesize);
    r.units[mn].stackItem = I_lead; r.units[mn].stackAmount = 7;
    r.broken.push_back({30, 30, B_copper_wall, 0});
    Game r2;
    bool ok = loadGame(r2, saveGame(r));
    int stack = 0; for (auto& u : r2.units) if (u.alive && u.type == U_mono) stack = u.stackAmount;
    CHECK(ok && r2.buildAt(13, 20)->payloadUnit == U_flare && std::fabs(r2.buildAt(13, 20)->progress - 123) < 1e-3 && stack == 7 && r2.broken.size() == 1,
          "format 6: reconstructor payload, mono stack and rebuild list restored");
    // Horizon (enemy bomber, targetFlags factory) flies over a crafter and bombs it (BombBulletType 27 splash)
    Game h; arena(h, 60, 40);
    int wall = h.addBuilding(B_graphite_press, 20, 20, TeamSharded, 0);
    h.spawnUnit(U_horizon, TeamCrux, 40 * tilesize, 20 * tilesize);
    float hp0 = h.builds[wall].health;
    for (int i = 0; i < 60 * 10; i++) h.update(1.f);
    CHECK(!h.builds[wall].alive || h.builds[wall].health < hp0, "horizon bombed the graphite press (factory flag) it flew over");
}

static void testPlanFootprints() {
    Game g; arena(g, 32, 24);
    CHECK(g.queuePlan(10, 10, B_vault, 0, false), "an unfunded vault reserves its 3x3 footprint");
    for (const auto& pos : {std::make_pair(12, 10), {10, 8}, {12, 12}, {8, 8}}) {
        CHECK(!g.canQueueBuild(pos.first, pos.second, B_vault, 0) &&
              !g.queuePlan(pos.first, pos.second, B_vault, 0, false),
              "vault overlapping at %d,%d is refused by preview and placement", pos.first, pos.second);
    }
    CHECK(!g.queuePlan(8, 8, B_container, 0, false) && g.plans.size() == 1,
          "2x2 container touching one occupied corner is refused without losing the original");
    CHECK(g.queuePlan(12, 9, B_container, 0, false) && g.plans.size() == 2,
          "a 2x2 container can stand flush against a 3x3 vault");
    CHECK(!g.queuePlan(10, 10, B_container, 0, false) && g.plans.front().block == B_vault,
          "a different footprint at the same anchor preserves the queued vault");
    CHECK(g.queuePlan(11, 11, 0, 0, true) && g.plans.size() == 1 && g.plans.front().block == B_container,
          "cancelling from a footprint corner removes only the intended plan");
    g.plans.push_back({13, 10, B_vault, 0, false}); // produced by older versions
    g.plans.push_back({20, 10, B_vault, 0, false});
    Game h;
    CHECK(loadGame(h, saveGame(g)) && h.plans.size() == 2 && h.plans[0].block == B_container && h.plans[1].tx == 20,
          "loading a legacy overlap retains the earlier footprint and its independent neighbour");
    int id = g.addBuilding(B_vault, 13, 10, TeamSharded, 0);
    g.builds[id].constructing = true; g.builds[id].buildProgress = 0.375f;
    CHECK(loadGame(h, saveGame(g)) && h.plans.size() == 2 && h.plans[0].block == B_vault &&
          h.buildAt(13, 10) && h.buildAt(13, 10)->buildProgress == 0.375f,
          "an existing construction keeps its plan and progress ahead of an overlapping legacy ghost");
}

static void testLot5() {
    // L trace: along x then y, one cell per step
    auto path = linePath(2, 2, 5, 4);
    CHECK(path.size() == 5 && path[2] == std::make_pair(5, 2) && path.back() == std::make_pair(5, 4), "L trace (2,2)->(5,4): 3 cells along x then 2 along y");
    // line replacement within a BlockGroup: copper walls -> titanium walls, belts -> junction; not across groups
    Game g; arena(g, 40, 30);
    Building* c = g.core(TeamSharded);
    c->items.add(I_copper, 500); c->items.add(I_titanium, 500); c->items.add(I_lead, 500);
    for (int x = 5; x <= 9; x++) g.addBuilding(B_copper_wall, x, 10, TeamSharded, 0);
    int conv = g.addBuilding(B_conveyor, 5, 12, TeamSharded, 0);
    (void)conv;
    int okWalls = 0;
    for (auto& cell : linePath(4, 10, 9, 10)) if (g.queuePlan(cell.first, cell.second, B_titanium_wall, 0, false)) okWalls++;
    CHECK(okWalls == 5, "titanium walls queued over the 5 copper walls (same group 'walls')");
    CHECK(g.validPlace(B_junction, 5, 12, 0, TeamSharded) && !g.validPlace(B_copper_wall, 5, 12, 0, TeamSharded) &&
          !g.validPlace(B_conduit, 6, 10, 0, TeamSharded), "junction replaces a conveyor; a wall or a conduit cannot");
    int u = g.spawnUnit(U_alpha, TeamSharded, 7 * tilesize, 11 * tilesize);
    for (int i = 0; i < 60 * 20 && !g.plans.empty(); i++) g.updateBuilder(g.units[u], 1.f);
    int ti = 0; for (int x = 5; x <= 9; x++) if (g.buildAt(x, 10) && g.buildAt(x, 10)->block == B_titanium_wall && !g.buildAt(x, 10)->constructing) ti++;
    CHECK(ti == 5 && g.plans.empty(), "the 5 walls were rebuilt in titanium");
    // area demolition: every player block of the rectangle, never the core
    int n = g.queueArea(3, 8, 12, 13);
    int again = g.queueArea(3, 8, 12, 13);
    int coreBreak = g.queueArea(35, 25, 39, 29);
    CHECK(n == 6 && again == 0 && coreBreak == 0, "area demolition queued %d blocks (5 walls + 1 belt), no duplicate, core excluded", n);
}

static void testSchematics() {
    Game g; arena(g, 40, 30);
    Building* c = g.core(TeamSharded);
    c->items.add(I_copper, 1000); c->items.add(I_lead, 1000);
    for (int x = 5; x <= 7; x++) g.addBuilding(B_conveyor, x, 5, TeamSharded, 0);
    g.addBuilding(B_router, 8, 5, TeamSharded, 0);
    g.addBuilding(B_container, 5, 6, TeamSharded, 0);  // 2x2: 5..6 x 6..7
    Schematic s = g.copySchematic(5, 5, 8, 7);
    CHECK(s.w == 4 && s.h == 3 && s.tiles.size() == 5, "schematic copy: 4 x 3, %d blocks", (int)s.tiles.size());
    Schematic r = s;
    for (int k = 0; k < 4; k++) r = rotateSchematic(r);
    bool same = r.w == s.w && r.h == s.h && r.tiles.size() == s.tiles.size();
    for (size_t i = 0; same && i < s.tiles.size(); i++)
        same = r.tiles[i].dx == s.tiles[i].dx && r.tiles[i].dy == s.tiles[i].dy && r.tiles[i].rotation == s.tiles[i].rotation;
    CHECK(same, "four quarter turns give the schematic back");
    Schematic q = rotateSchematic(s);
    // a pasted, rotated schematic must keep every footprint inside its w x h area and not overlap
    int n = g.queueSchematic(q, 25, 15);
    std::vector<int> cover(40 * 30, 0); bool inside = true, overlap = false;
    int x0 = 25 - q.w / 2, y0 = 15 - q.h / 2;
    for (auto& p : g.plans) {
        int a0, b0, a1, b1; g.linkedTiles(p.block, p.tx, p.ty, a0, b0, a1, b1);
        for (int y = b0; y <= b1; y++) for (int x = a0; x <= a1; x++) {
            if (x < x0 || y < y0 || x >= x0 + q.w || y >= y0 + q.h) inside = false;
            if (cover[y * 40 + x]++) overlap = true;
        }
    }
    bool rotated = true;
    for (auto& p : g.plans) if (p.block == B_conveyor && p.rotation != 1) rotated = false;
    CHECK(n == 5 && inside && !overlap && rotated, "rotated paste: %d plans inside the 3 x 4 area, no overlap, belts turned up", n);
}


static void testGroundZeroObjectives() {
    std::string path = romfs + "/maps/groundZero.m3d";
    std::ifstream f(path, std::ios::binary);
    std::vector<uint8_t> data((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    Game g; g.spawnPlayer = false;
    CHECK(g.loadMap(data, S_groundZero) && g.objectives.size() == 17 && !g.waveTimer,
          "Ground Zero: %d MapObjectives, wave timer off until allowWaves", (int)g.objectives.size());
    CHECK(g.objectiveActive(0) && !g.objectiveActive(1) && g.objectives[0].marker == "gz.mine", "first objective: mine copper (gz.mine)");
    Building* c = g.core(TeamSharded);
    int have = c->items.amount[I_copper];
    if (have < 15) c->items.add(I_copper, 15 - have);
    for (int i = 0; i < 30; i++) g.update(1.f);
    CHECK(g.objectives[0].done && g.objectiveActive(1) && g.objectives[1].kind == Objective::BuildCount && g.objectives[1].target == B_mechanical_drill,
          "15 copper in the core -> next: build a mechanical drill");
    // complete every objective in order, as a player would, and check the flags
    int spawned = 0;
    for (int step = 0; step < 40; step++) {
        bool any = false;
        for (size_t i = 0; i < g.objectives.size(); i++) if (g.objectiveActive(i)) { g.objectives[i].done = true; any = true;
            if (g.objectives[i].flags & 1) { g.runWave(); spawned++; }
            if (g.objectives[i].flags & 2) g.waveTimer = true; }
        if (!any) break;
    }
    bool all = true; for (auto& o : g.objectives) all = all && o.done;
    CHECK(all && g.waveTimer && spawned == 2, "all 17 objectives reachable in order; 2 scripted waves, then the wave timer starts");
    // save format 7 keeps the objectives
    Game h; g.objectives[3].done = false; g.objectives[4].countup = 42;
    CHECK(loadGame(h, saveGame(g)) && h.objectives.size() == 17 && !h.objectives[3].done && std::fabs(h.objectives[4].countup - 42) < 1e-3,
          "format 7: objectives and their progress restored");
}


static void testCoreUpgrade() {
    // CoreBlock.canPlaceOn / placeBegan: a foundation goes over a shard, instantly, paid by the core, items kept
    Game g; emptyMap(g, 40, 30); g.spawnPlayer = false;
    int c = g.addBuilding(B_core_shard, 20, 15, TeamSharded, 0);
    CHECK(!g.validPlace(B_core_foundation, 5, 5, 0, TeamSharded), "a foundation cannot be placed on bare ground");
    g.builds[c].items.add(I_copper, 3500); g.builds[c].items.add(I_lead, 3200); g.builds[c].items.add(I_silicon, 2100); g.builds[c].items.add(I_coal, 77);
    CHECK(g.validPlace(B_core_foundation, 20, 15, 0, TeamSharded), "a foundation can go over the shard");
    CHECK(g.queuePlan(20, 15, B_core_foundation, 0, false) && g.plans.empty(), "core upgrade is instant (no construction plan)");
    Building* nc = g.core(TeamSharded);
    CHECK(nc && nc->block == B_core_foundation && nc->items.amount[I_copper] == 500 && nc->items.amount[I_lead] == 200 &&
          nc->items.amount[I_silicon] == 100 && nc->items.amount[I_coal] == 77,
          "foundation keeps the items minus its cost (3000 copper, 3000 lead, 2000 silicon)");
    CHECK(!g.queuePlan(20, 15, B_core_foundation, 0, false), "no second foundation over a foundation");
}


static void testCustomGames() {
    int ok = 0, n = 0;
    for (uint32_t seed : {1u, 42u, 1234567u, 0xdeadbeefu, 777u, 99u}) {
        Game g; g.spawnPlayer = false;
        g.generateMap(seed, 1, 1);
        Building* c = g.core(TeamSharded);
        g.updateFlowField();
        bool reach = !g.spawns.empty() && g.flowCost[g.spawns[0].second * g.width + g.spawns[0].first] >= 0;
        int copper = 0, lead = 0;
        for (auto& t : g.tiles) { if (t.ore == B_ore_copper) copper++; if (t.ore == B_ore_lead) lead++; }
        n++;
        if (c && reach && copper >= 9 && lead >= 9 && !g.waves.empty()) ok++;
    }
    CHECK(ok == n, "generated maps: %d/%d seeds with a core, a ground path from the spawn and copper/lead", ok, n);
    Game a, b; a.generateMap(42, 1, 1); b.generateMap(42, 1, 1);
    bool same = a.tiles.size() == b.tiles.size();
    for (size_t i = 0; same && i < a.tiles.size(); i++) same = a.tiles[i].floor == b.tiles[i].floor && a.tiles[i].ore == b.tiles[i].ore && a.tiles[i].env == b.tiles[i].env;
    Game c2; c2.generateMap(43, 1, 1);
    bool diff = false;
    for (size_t i = 0; !diff && i < a.tiles.size(); i++) diff = a.tiles[i].env != c2.tiles[i].env || a.tiles[i].ore != c2.tiles[i].ore;
    CHECK(same && diff, "the same seed gives the same map, another seed another one");
    // difficulty: hard waves come faster with tougher enemies
    Game h; h.spawnPlayer = false; h.generateMap(5, 1, 2);
    h.runWave();
    float hp = 0; for (auto& u : h.units) if (u.alive && u.team == TeamCrux) { hp = u.health / kUnits[u.type].health; break; }
    CHECK(std::fabs(h.waveSpacing - 5400) < 1 && std::fabs(hp - 1.5f) < 1e-3, "hard: wave every %.0f ticks, enemies x%.2f health", h.waveSpacing, hp);
    // sandbox: free construction, no wave timer
    Game s; s.spawnPlayer = false; s.generateMap(7, 2, 1);
    Building* sc = s.core(TeamSharded);
    int total = sc->items.total;
    int bx = sc->tx + 4, by = sc->ty + 6;
    while (!s.validPlace(B_duo, bx, by, 0, TeamSharded)) bx++;
    s.queuePlan(bx, by, B_duo, 0, false);
    int alpha = s.spawnUnit(U_alpha, TeamSharded, bx * tilesize, by * tilesize);
    for (int i = 0; i < 600 && !s.plans.empty(); i++) s.updateBuilder(s.units[alpha], 1.f);
    CHECK(!s.waveTimer && s.buildAt(bx, by) && !s.buildAt(bx, by)->constructing && sc->items.total == total,
          "sandbox: a duo built for free, waves only on demand");
    // save format 8 keeps the mode
    Game r;
    CHECK(loadGame(r, saveGame(h)) && r.mode == 1 && r.difficulty == 2 && r.seed == 5 && std::fabs(r.enemyHealthMul - 1.5f) < 1e-4,
          "format 8: custom game mode, seed and difficulty restored");
}

int main(int argc, char** argv) {
    testGroundRallyPath();
    testUnitFactories();
    if (argc > 1) romfs = argv[1];
    testDrillToCore();
    testConveyorThroughput();
    testCrafterAndPower();
    testTurretKillsDagger();
    testBuildPlan();
    testMaps();
    testSaveRoundTrip();
    testConveyorDirections();
    testConveyorTiling();
    testConveyorMerging();
    testConveyorJunctionTitanium();
    testConveyorClogAndResume();
    testConveyorEditing();
    testPowerConfigAndStatus();
    testLiquids();
    testLegacySaveV1();
    testTransportLot1();
    testLiquidsLot1();
    testSaveV2From03();
    testLot2a();
    testLot2b();
    testPlastaniumAndCultivator();
    testLot3Statuses();
    testLot3Turrets();
    testLot3Walls();
    testLot3Projectors();
    testLot3Fires();
    testLot4b();
    testLot5();
    testSchematics();
    testGroundZeroObjectives();
    testCoreUpgrade();
    testCustomGames();
    testPlanFootprints();
    std::printf("%s (%d failures)\n", failures ? "FAILED" : "OK", failures);
    return failures ? 1 : 0;
}

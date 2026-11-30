// World, map loading, placement and item transfer rules.
// Item rules are ports of acceptItem/handleItem from mindustry.world.blocks.*
#include "game.hpp"
#include <algorithm>
#include <cstring>

namespace mdt {

static const int d4x[4] = {1, 0, -1, 0};
static const int d4y[4] = {0, 1, 0, -1};

static uint32_t rngState = 0x12345678u;
float randf() {
    rngState ^= rngState << 13; rngState ^= rngState >> 17; rngState ^= rngState << 5;
    return (rngState & 0xffffff) / 16777216.f;
}
float approach(float from, float to, float amount) {
    return from < to ? std::fmin(from + amount, to) : std::fmax(from - amount, to);
}
float lerp(float a, float b, float t) { return a + (b - a) * t; }
float angleDist(float a, float b) {
    float d = std::fmod(std::fabs(a - b), 360.f);
    return d > 180 ? 360 - d : d;
}
// arc.math.Angles.moveToward
float moveToward(float angle, float to, float speed) {
    if (std::fabs(angleDist(angle, to)) < speed) return std::fmod(to + 360.f, 360.f);
    float diff = std::fmod(to - angle + 540.f, 360.f) - 180.f;
    angle += diff > 0 ? speed : -speed;
    return std::fmod(angle + 360.f, 360.f);
}

int SpawnGroupDef::getSpawned(int w) const {
    int sp = spacing <= 0 ? 1 : spacing;
    if (w < begin || w > end || (w - begin) % sp != 0) return 0;
    return std::min(amount + (int)(((w - begin) / sp) / scaling), max);
}

// ---------------------------------------------------------------- map loading
namespace {
struct In {
    const std::vector<uint8_t>& d; size_t p = 0; bool ok = true;
    explicit In(const std::vector<uint8_t>& v) : d(v) {}
    template <class T> T get() {
        T v{};
        if (p + sizeof(T) > d.size()) { ok = false; return v; }
        std::memcpy(&v, &d[p], sizeof(T)); p += sizeof(T); return v;
    }
};
}

bool Game::loadMap(const std::vector<uint8_t>& data, int sectorId) {
    In in(data);
    if (data.size() < 10 || std::memcmp(data.data(), "M3DM", 4) != 0) return false;
    in.p = 4;
    uint16_t version = in.get<uint16_t>();
    if (version != 1) return false;
    width = in.get<uint16_t>(); height = in.get<uint16_t>();
    uint16_t nlen = in.get<uint16_t>();
    if (in.p + nlen > data.size()) return false;
    mapName.assign((const char*)&data[in.p], nlen); in.p += nlen;
    waveSpacing = in.get<float>();
    waveTimer = in.get<uint8_t>() != 0;
    wavesEnabled = in.get<uint8_t>() != 0;
    size_t n = (size_t)width * height;
    tiles.assign(n, Tile{});
    mapSerial = newMapSerial(); envChanged.clear();
    for (size_t i = 0; i < n; i++) tiles[i].floor = in.get<uint16_t>();
    for (size_t i = 0; i < n; i++) tiles[i].ore = in.get<uint16_t>();
    for (size_t i = 0; i < n; i++) tiles[i].env = in.get<uint16_t>();
    for (size_t i = 0; i < n; i++) {
        if (tiles[i].floor >= BLOCK_COUNT) tiles[i].floor = B_stone;
        if (tiles[i].ore >= BLOCK_COUNT) tiles[i].ore = 0;
        if (tiles[i].env >= BLOCK_COUNT) tiles[i].env = 0;
    }
    builds.clear(); freeBuilds.clear(); units.clear(); bullets.clear(); plans.clear(); effects.clear();
    uint32_t nb = in.get<uint32_t>();
    for (uint32_t i = 0; i < nb && in.ok; i++) {
        uint16_t x = in.get<uint16_t>(), y = in.get<uint16_t>(), b = in.get<uint16_t>();
        uint8_t team = in.get<uint8_t>(), rot = in.get<uint8_t>();
        // map cores are placed as they are (the core-upgrade rule of validPlace only applies to players)
        bool free = b < BLOCK_COUNT && kBlocks[b].type == BType::Core && !buildAt(x, y);
        if (b < BLOCK_COUNT && (free || validPlace((int16_t)b, x, y, rot & 3, team, false)))
            addBuilding((int16_t)b, x, y, team, rot & 3);
    }
    spawns.clear();
    uint16_t ns = in.get<uint16_t>();
    for (int i = 0; i < ns && in.ok; i++) { int x = in.get<uint16_t>(); int y = in.get<uint16_t>(); spawns.push_back({x, y}); }
    uint16_t ni = in.get<uint16_t>();
    std::vector<Stack> coreItems;
    for (int i = 0; i < ni && in.ok; i++) { int16_t it = in.get<int16_t>(); int32_t a = in.get<int32_t>(); coreItems.push_back({it, (int16_t)std::min<int32_t>(a, 30000)}); }
    waves.clear();
    uint16_t nw = in.get<uint16_t>();
    for (int i = 0; i < nw && in.ok; i++) {
        SpawnGroupDef g{};
        g.type = in.get<int16_t>(); g.begin = in.get<int32_t>(); g.end = in.get<int32_t>();
        g.spacing = in.get<int32_t>(); g.amount = in.get<int32_t>(); g.max = in.get<int32_t>();
        g.scaling = in.get<float>(); g.shields = in.get<float>(); g.shieldScaling = in.get<float>();
        if (g.type >= 0 && g.type < UNIT_COUNT) waves.push_back(g);
    }
    if (!in.ok) return false;
    objectives.clear();
    if (in.p + 2 <= in.d.size()) {  // MapObjectives section (optional)
        uint16_t no = in.get<uint16_t>();
        for (int i = 0; i < no && in.ok; i++) {
            Objective o;
            o.kind = in.get<uint8_t>(); o.target = in.get<int16_t>(); o.count = in.get<int32_t>(); o.duration = in.get<float>();
            o.flags = in.get<uint8_t>(); o.flag = in.get<uint8_t>();
            uint8_t np = in.get<uint8_t>();
            for (int k = 0; k < np; k++) o.parents.push_back(in.get<uint8_t>());
            for (std::string* s : {&o.marker, &o.text}) {
                uint16_t len = in.get<uint16_t>();
                for (int k = 0; k < len && in.ok; k++) s->push_back((char)in.get<uint8_t>());
            }
            objectives.push_back(o);
        }
        if (!in.ok) return false;
    }

    sector = sectorId;
    const SectorDef& sd = kSectors[sectorId];
    winWave = sd.captureWave;
    wave = 1;
    // Sector start: the wave countdown is longer for the first wave
    wavetime = waveSpacing * sd.startWaveTimeMultiplier;
    // In the campaign, waves run on a timer. A map with objectives keeps its own rule
    // (Ground Zero: waveTimer false until the "allowWaves" objective completes).
    if (objectives.empty()) waveTimer = true;
    state = GameState::Playing;
    tick = 0;
    Building* c = core(TeamSharded);
    if (c) {
        for (auto& s : coreItems) if (s.item >= 0 && s.item < ITEM_COUNT) c->items.add(s.item, s.amount);
        // SectorPreset.addStartingItems / default loadout: ItemStack.list(Items.copper, 100) for core shard
        if (c->items.total == 0) c->items.add(I_copper, 200);
    }
    powerGraphsDirty = true;
    flowDirty = true;
    player = -1;
    respawnTimer = 0;
    std::memset(itemsDelivered, 0, sizeof(itemsDelivered));
    return true;
}

// ---------------------------------------------------------------- objectives
bool Game::objectiveActive(size_t i) const {
    const Objective& o = objectives[i];
    if (o.done) return false;
    for (uint8_t p : o.parents) if (p < objectives.size() && !objectives[p].done) return false;
    return true;
}

// MapObjectives.update: every active objective checks its condition; completion applies flagsAdded
void Game::updateObjectives(float delta) {
    if (objectives.empty()) return;
    bool check = (objectiveTimer -= delta) <= 0;
    if (check) objectiveTimer = 20;  // counting buildings is cheap but not needed every tick
    Building* c = core(TeamSharded);
    for (size_t i = 0; i < objectives.size(); i++) {
        if (!objectiveActive(i)) continue;
        Objective& o = objectives[i];
        bool ok = false;
        switch (o.kind) {
            case Objective::Item: ok = c && o.target >= 0 && c->items.amount[o.target] >= o.count; break;
            case Objective::CoreItem: ok = o.target >= 0 && itemsDelivered[o.target] >= o.count; break;
            case Objective::Timer: o.countup += delta; ok = o.countup >= o.duration; break;
            case Objective::DestroyUnits: ok = unitsKilled >= o.count; break;
            case Objective::BuildCount: {
                if (!check) break;
                if (o.target < 0) { ok = true; break; }
                int n = 0;
                for (auto& b : builds) if (b.alive && !b.constructing && b.team == TeamSharded && b.block == o.target) n++;
                ok = n >= o.count;
                break;
            }
            case Objective::Flag: {
                // the flags are raised by the map's world processors (not ported): duoAmmo / scatterAmmo
                // are read directly from the turrets they watch
                if (!check) break;
                int16_t blk = o.flag == 1 ? (int16_t)B_duo : o.flag == 2 ? (int16_t)B_scatter : (int16_t)-1;
                if (blk < 0) { ok = true; break; }
                for (auto& b : builds) if (b.alive && b.team == TeamSharded && b.block == blk && b.totalAmmo > 0) { ok = true; break; }
                break;
            }
            default: ok = true; break;
        }
        if (!ok) continue;
        o.done = true;
        if (o.flags & 1) runWave();
        if (o.flags & 2) { waveTimer = true; wavesEnabled = true; }
    }
}

// ---------------------------------------------------------------- tiles
bool Game::solid(int x, int y) {
    Tile* t = tile(x, y);
    if (!t) return true;
    if (t->env && kBlocks[t->env].type == BType::StaticWall) return true;
    if (t->build >= 0) return builds[t->build].def().solid || builds[t->build].constructing;
    return false;
}
bool Game::solidFor(int x, int y, uint8_t team) {
    (void)team;
    return solid(x, y);
}
bool Game::isDeep(int x, int y) {
    Tile* t = tile(x, y);
    return t && kBlocks[t->floor].isDeep;
}
int Game::drop(int x, int y) {
    Tile* t = tile(x, y);
    if (!t) return -1;
    if (t->ore && kBlocks[t->ore].itemDrop >= 0) return kBlocks[t->ore].itemDrop;
    return kBlocks[t->floor].itemDrop;
}

void Game::linkedTiles(int16_t block, int tx, int ty, int& x0, int& y0, int& x1, int& y1) const {
    int s = kBlocks[block].size;
    int off = -((s - 1) / 2);  // Block.sizeOffset
    x0 = tx + off; y0 = ty + off; x1 = x0 + s - 1; y1 = y0 + s - 1;
}

// Build.validPlace (subset): bounds, static walls, deep water, occupied tiles, drill ore
// mindustry.world.meta.BlockGroup of the ported types: 1 transportation, 2 walls, 3 liquid, 4 turrets, 0 none
int blockGroup(BType t) {
    switch (t) {
        case BType::Conveyor: case BType::StackConveyor: case BType::Junction: case BType::Router: case BType::Sorter:
        case BType::OverflowGate: case BType::Bridge: return 1;
        case BType::Wall: return 2;
        case BType::Conduit: case BType::LiquidRouter: case BType::LiquidJunction: case BType::LiquidBridge: return 3;
        case BType::ItemTurret: case BType::PowerTurret: return 4;
        default: return 0;
    }
}

// Placement line from (x0, y0) to (x1, y1): along x first, then y (an L), one cell per step
std::vector<std::pair<int, int>> linePath(int x0, int y0, int x1, int y1) {
    std::vector<std::pair<int, int>> out;
    int x = x0, y = y0;
    while (x != x1) { x += x1 > x ? 1 : -1; out.push_back({x, y}); }
    while (y != y1) { y += y1 > y ? 1 : -1; out.push_back({x, y}); }
    return out;
}

// Area demolition: queue a break plan for every player building (not cores) touching the rectangle
int Game::queueArea(int x0, int y0, int x1, int y1) {
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    int n = 0;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            Building* b = buildAt(x, y);
            if (!b || b->team != TeamSharded || b->def().type == BType::Core) continue;
            bool queued = false;
            for (auto& p : plans) if (p.breaking && p.tx == b->tx && p.ty == b->ty) queued = true;
            if (!queued && queuePlan(b->tx, b->ty, 0, 0, true)) n++;
        }
    return n;
}

Schematic Game::copySchematic(int x0, int y0, int x1, int y1) {
    if (x0 > x1) std::swap(x0, x1);
    if (y0 > y1) std::swap(y0, y1);
    Schematic s; s.w = x1 - x0 + 1; s.h = y1 - y0 + 1;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            Building* b = buildAt(x, y);
            if (!b || b->tx != x || b->ty != y || b->team != TeamSharded || b->constructing) continue;
            const BlockDef& d = b->def();
            if (!d.buildable || d.type == BType::Core) continue;
            s.tiles.push_back({(int16_t)(x - x0), (int16_t)(y - y0), b->block, (uint8_t)(d.rotate ? b->rotation : 0)});
        }
    return s;
}

// a block of size s at (tx, ty) covers tx - o .. tx - o + s - 1 with o = (s - 1) / 2; a quarter turn
// counter-clockwise maps the w x h area to h x w and (x, y) -> (h - 1 - y, x)
Schematic rotateSchematic(const Schematic& s) {
    Schematic r; r.w = s.h; r.h = s.w;
    for (auto& t : s.tiles) {
        const BlockDef& d = kBlocks[t.block];
        int sz = d.size, o = (sz - 1) / 2;
        int16_t nx = (int16_t)(s.h - t.dy - sz + 2 * o), ny = t.dx;
        r.tiles.push_back({nx, ny, t.block, (uint8_t)(d.rotate ? (t.rotation + 1) & 3 : 0)});
    }
    return r;
}

int Game::queueSchematic(const Schematic& s, int cx, int cy) {
    int x0 = cx - s.w / 2, y0 = cy - s.h / 2, n = 0;
    for (auto& t : s.tiles)
        if (queuePlan(x0 + t.dx, y0 + t.dy, t.block, t.rotation, false)) n++;
    return n;
}

bool Game::validPlace(int16_t block, int tx, int ty, uint8_t rotation, uint8_t team, bool allowReplace) {
    (void)rotation;
    const BlockDef& d = kBlocks[block];
    if (d.type == BType::Core) {
        // CoreBlock.canPlaceOn: only over a smaller core of the team; the rest of the footprint must be free
        Building* under = buildAt(tx, ty);
        if (!under || under->team != team || under->def().type != BType::Core || under->def().size >= d.size || under->constructing) return false;
        int x0, y0, x1, y1;
        linkedTiles(block, tx, ty, x0, y0, x1, y1);
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                Tile* t = tile(x, y);
                if (!t || (t->env && kBlocks[t->env].type == BType::StaticWall)) return false;
                if (t->build >= 0 && &builds[t->build] != under) return false;
            }
        return true;
    }
    int x0, y0, x1, y1;
    linkedTiles(block, tx, ty, x0, y0, x1, y1);
    bool ore = false;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            Tile* t = tile(x, y);
            if (!t) return false;
            if (t->env && kBlocks[t->env].type == BType::StaticWall) return false;
            if (kBlocks[t->floor].isDeep && !d.floating) return false;  // Build.validPlace: deep water unless floating
            if (t->build >= 0) {
                Building& o = builds[t->build];
                // replacing a conveyor with another of the same size (rotation change / upgrade)
                // Block.canReplace: another block of the same group (BlockGroup) and size
                bool repl = allowReplace && o.team == team && o.def().size == d.size && o.tx == tx && o.ty == ty && (o.block != block || d.type == BType::Conveyor) &&
                            !o.constructing && blockGroup(o.def().type) != 0 && blockGroup(o.def().type) == blockGroup(d.type);
                if (!repl) return false;
            }
            if (d.type == BType::Drill) {
                int it = drop(x, y);
                if (it >= 0 && kItems[it].hardness <= kBlockTier[block]) ore = true;
            }
        }
    if (d.type == BType::Drill && !ore) return false;
    if (d.type == BType::Pump && !pumpPlaceValid(block, tx, ty)) return false;
    return true;
}

Building* Game::core(uint8_t team) {
    if (coresDirty) {
        coreCache.clear();
        for (auto& b : builds) if (b.alive && b.def().type == BType::Core) coreCache.push_back(b.id);
        coresDirty = false;
    }
    for (int32_t ci : coreCache) {
        if (ci < 0 || ci >= (int32_t)builds.size()) continue;
        Building& b = builds[ci];
        if (b.alive && b.team == team && b.def().type == BType::Core && !b.constructing) return &b;
    }
    return nullptr;
}
Building* Game::closestCore(uint8_t team, float x, float y) {
    Building* best = nullptr; float bd = 1e30f;
    if (coresDirty) {
        coreCache.clear();
        for (auto& b : builds) if (b.alive && b.def().type == BType::Core) coreCache.push_back(b.id);
        coresDirty = false;
    }
    for (int32_t ci : coreCache) {
        if (ci < 0 || ci >= (int32_t)builds.size()) continue;
        Building& b = builds[ci];
        if (!b.alive || b.team != team || b.def().type != BType::Core || b.constructing) continue;
        float dx = b.tx * tilesize - x, dy = b.ty * tilesize - y, d2 = dx * dx + dy * dy;
        if (d2 < bd) { bd = d2; best = &b; }
    }
    return best;
}

// ---------------------------------------------------------------- buildings
int32_t Game::addBuilding(int16_t block, int tx, int ty, uint8_t team, uint8_t rotation) {
    int x0, y0, x1, y1;
    linkedTiles(block, tx, ty, x0, y0, x1, y1);
    // replacement (conveyor upgrade): ConveyorBuild.overwrote keeps the items on the belt
    Building prevConveyor;
    bool keepConveyor = false;
    ItemModule prevCoreItems; bool keepCore = false;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            Tile* t = tile(x, y);
            if (t && t->build >= 0) {
                Building& o = builds[t->build];
                if (o.def().type == BType::Core && kBlocks[block].type == BType::Core) { prevCoreItems = o.items; keepCore = true; }
                if (o.def().type == BType::Conveyor && (kBlocks[block].type == BType::Conveyor || kBlocks[block].type == BType::StackConveyor) && !o.constructing) {
                    prevConveyor = o; keepConveyor = true;
                }
                removeBuilding(t->build, false);
            }
            if (t && t->env && kBlocks[t->env].type == BType::Prop) {  // props are alwaysReplace
                t->env = 0;
                if (envChanged.size() < 4096) envChanged.push_back((int)(t - tiles.data()));
            }
        }
    int32_t idx;
    if (!freeBuilds.empty()) { idx = freeBuilds.back(); freeBuilds.pop_back(); builds[idx] = Building{}; }
    else { idx = (int32_t)builds.size(); builds.emplace_back(); }
    Building& b = builds[idx];
    b.alive = true; b.id = idx; b.block = block; b.team = team; b.rotation = rotation & 3;
    b.tx = tx; b.ty = ty;
    b.health = kBlocks[block].health;
    coresDirty = true;
    if (kBlocks[block].type == BType::Junction) {
        for (int i = 0; i < 4; i++) { b.jitem[i].clear(); b.jtime[i].clear(); }
    }
    if (keepCore) {  // CoreBlock.placeBegan: the upgraded core keeps the items, up to its capacity
        for (int i = 0; i < ITEM_COUNT; i++)
            if (prevCoreItems.amount[i]) b.items.add(i, std::min((int)prevCoreItems.amount[i], kBlocks[block].itemCapacity));
    }
    if (keepConveyor && kBlocks[block].type == BType::StackConveyor) {
        // StackConveyorBuild.overwrote: handleStack(first item, its amount)
        int it = prevConveyor.items.first();
        if (it >= 0) { b.items.add(it, prevConveyor.items.amount[it]); b.lastItem = (int16_t)it; b.link = ty * width + tx; }
        keepConveyor = false;
    }
    if (keepConveyor) {
        b.len = prevConveyor.len; b.mid = prevConveyor.mid; b.minitem = prevConveyor.minitem; b.clogHeat = prevConveyor.clogHeat;
        for (int i = 0; i < 3; i++) { b.ids[i] = prevConveyor.ids[i]; b.xs[i] = prevConveyor.xs[i]; b.ys[i] = prevConveyor.ys[i]; }
        b.items = prevConveyor.items;
    }
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) tile(x, y)->build = idx;
    refreshAround(idx);
    if (kBlocks[block].type == BType::PowerNode || kBlocks[block].powerUse > 0 ||
        kBlocks[block].powerProduction > 0 || kBlocks[block].powerBuffer > 0) {
        powerGraphsDirty = true;
    }
    // Pathfinder costs only change for solid blocks (walls, turrets, drills...);
    // conveyors are walkable, so placing them does not trigger a 65k-tile Dijkstra on the ARM11.
    if (kBlocks[block].solid) { flowDirty = true; ++groundRevision; }
    return idx;
}

void Game::removeBuilding(int32_t idx, bool destroyed) {
    Building& b = builds[idx];
    if (!b.alive) return;
    coresDirty = true;
    int x0, y0, x1, y1;
    linkedTiles(b.block, b.tx, b.ty, x0, y0, x1, y1);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) { Tile* t = tile(x, y); if (t && t->build == idx) t->build = -1; }
    if (destroyed) addEffect(b.tx * tilesize, b.ty * tilesize, 0xffaa5f, b.def().size * 6.f, 30, 1);
    // Teams.registerBroken: remember destroyed player blocks for BuilderAI (cap: Old 3DS memory)
    if (destroyed && b.team == TeamSharded && !b.constructing && b.def().buildable && b.def().type != BType::Core) {
        for (auto it = broken.begin(); it != broken.end(); ++it) if (it->tx == b.tx && it->ty == b.ty) { broken.erase(it); break; }
        if (broken.size() >= 64) broken.erase(broken.begin());
        broken.push_back({b.tx, b.ty, b.block, b.rotation});
    }
    // drop power links that point here
    for (auto& o : builds) {
        if (!o.alive || o.links.empty()) continue;
        o.links.erase(std::remove(o.links.begin(), o.links.end(), idx), o.links.end());
    }
    for (auto& o : builds) if (o.alive && o.link >= 0 && o.link == b.ty * width + b.tx && o.def().type != BType::StackConveyor) o.link = -1;
    std::vector<int32_t> prox = b.proximity;
    if (b.def().solid) flowDirty = true;
    if (b.def().solid || b.constructing) ++groundRevision;
    b.alive = false;
    b.proximity.clear();
    freeBuilds.push_back(idx);
    for (int32_t p : prox) if (builds[p].alive) updateProximity(p);
    // neighbours of neighbours: conveyor blending depends on diagonal context
    for (int32_t p : prox) if (builds[p].alive) for (int32_t q : builds[p].proximity) if (builds[q].alive) updateProximity(q);
    powerGraphsDirty = true;
}

void Game::refreshAround(int32_t idx) {
    updateProximity(idx);
    std::vector<int32_t> prox = builds[idx].proximity;
    for (int32_t p : prox) {
        updateProximity(p);
        for (int32_t q : builds[p].proximity) if (q != idx && builds[q].alive) updateProximity(q);
    }
}

static bool outputsItems(const BlockDef& d) {
    switch (d.type) {
        case BType::Conveyor: case BType::Junction: case BType::Router: case BType::Sorter:
        case BType::OverflowGate: case BType::Bridge: case BType::Drill: case BType::Crafter:
        case BType::Core: case BType::Storage: case BType::ConsumeGen: case BType::Separator:
        case BType::StackConveyor:
            return true;
        default: return false;
    }
}

// Block.hasItems for the ported block types
static bool hasItems(const BlockDef& d) {
    return outputsItems(d) || d.type == BType::ItemTurret;
}

// A neighbour as seen by the autotiler: a building, or a build plan when previewing
struct TileBlock { int16_t block; int tx, ty; uint8_t rotation; };

static bool neighbourAt(Game& g, int x, int y, uint8_t team, bool usePlans, TileBlock& out) {
    Building* o = g.buildAt(x, y);
    if (o && o->team == team && !(o->constructing && !usePlans)) { out = {o->block, o->tx, o->ty, o->rotation}; return true; }
    if (usePlans)
        for (auto& p : g.plans)
            if (!p.breaking) {
                int x0, y0, x1, y1;
                g.linkedTiles(p.block, p.tx, p.ty, x0, y0, x1, y1);
                if (x >= x0 && x <= x1 && y >= y0 && y <= y1) { out = {p.block, p.tx, p.ty, p.rotation}; return true; }
            }
    return false;
}

// Block.rotatedOutput: rotating blocks output forward, except a StackConveyor unloading (router mode)
static bool rotatedOutput(Game& g, const TileBlock& o) {
    if (!kBlocks[o.block].rotate) return false;
    if (kBlocks[o.block].type == BType::StackConveyor) {
        Building* b = g.buildAt(o.tx, o.ty);
        if (b && b->block == o.block) return b->stackState != 2;
    }
    return true;
}

// Autotiler.blends(tile, rotation, ..., direction) + Conveyor.blends
static bool conveyorBlendsAt(Game& g, int tx, int ty, int rotation, uint8_t team, int direction, bool usePlans, TileBlock* who = nullptr) {
    int dir = ((rotation - direction) % 4 + 4) % 4;
    TileBlock other;
    if (!neighbourAt(g, tx + d4x[dir], ty + d4y[dir], team, usePlans, other)) return false;
    if (who) *who = other;
    const BlockDef& od = kBlocks[other.block];
    // lookingAt: the tile in front of this conveyor belongs to the other block
    int fx = tx + d4x[rotation], fy = ty + d4y[rotation];
    int ox0, oy0, ox1, oy1;
    g.linkedTiles(other.block, other.tx, other.ty, ox0, oy0, ox1, oy1);
    bool lookingAt = fx >= ox0 && fx <= ox1 && fy >= oy0 && fy <= oy1;
    if (!(outputsItems(od) || (lookingAt && hasItems(od)))) return false;
    // lookingAtEither
    if (lookingAt) return true;
    if (!rotatedOutput(g, other)) return true;
    return other.tx + d4x[other.rotation] == tx && other.ty + d4y[other.rotation] == ty;
}

void Game::conveyorTiling(int tx, int ty, int rotation, uint8_t team, bool usePlans,
                          uint8_t& bits, int8_t& sclx, int8_t& scly, uint8_t& blending) {
    bool l = conveyorBlendsAt(*this, tx, ty, rotation, team, 1, usePlans);
    bool back = conveyorBlendsAt(*this, tx, ty, rotation, team, 2, usePlans);
    bool r = conveyorBlendsAt(*this, tx, ty, rotation, team, 3, usePlans);
    // Autotiler.buildBlending + transformCase
    int num = (back && l && r) ? 0 : (l && r) ? 1 : (l && back) ? 2 : (r && back) ? 3 : l ? 4 : r ? 5 : -1;
    bits = 0; sclx = 1; scly = 1;
    switch (num) {
        case 0: bits = 3; break;
        case 1: bits = 4; break;
        case 2: bits = 2; break;
        case 3: bits = 2; scly = -1; break;
        case 4: bits = 1; scly = -1; break;
        case 5: bits = 1; break;
        default: break;
    }
    // blendresult[4]: joints drawn toward non-square neighbours (Conveyor.draw)
    blending = 0;
    for (int i = 0; i < 4; i++) {
        TileBlock who;
        if (conveyorBlendsAt(*this, tx, ty, rotation, team, i, usePlans, &who) && !kBlocks[who.block].squareSprite)
            blending |= (uint8_t)(1 << i);
    }
}

// StackConveyor.blends for the current state of `b`
static bool stackBlends(Game& g, const Building& b, int direction, int state) {
    int dir = ((b.rotation - direction) % 4 + 4) % 4;
    Building* o = g.buildAt(b.tx + d4x[dir], b.ty + d4y[dir]);
    if (!o || o->team != b.team || o->constructing) return false;
    TileBlock other{o->block, o->tx, o->ty, o->rotation};
    const BlockDef& od = o->def();
    if (!outputsItems(od)) return false;
    int fx = b.tx + d4x[b.rotation], fy = b.ty + d4y[b.rotation];
    int ox0, oy0, ox1, oy1;
    g.linkedTiles(o->block, o->tx, o->ty, ox0, oy0, ox1, oy1);
    bool lookingAt = fx >= ox0 && fx <= ox1 && fy >= oy0 && fy <= oy1;
    bool rot = rotatedOutput(g, other);
    bool facing = o->tx + d4x[o->rotation] == b.tx && o->ty + d4y[o->rotation] == b.ty;
    if (state == 1) return lookingAt || !rot || facing;  // lookingAtEither (standard conveyor mode)
    if (od.type != BType::StackConveyor) return false;
    // Autotiler.blendsArmored
    if (lookingAt) return true;
    if (!rot) return g.relativeTo(*o, b) == b.rotation;
    return facing;
}

// StackConveyorBuild.onProximityUpdate
static void stackConveyorProximity(Game& g, int32_t idx) {
    Building& b = g.builds[idx];
    int last = b.stackState;
    int state = 0;
    bool l = stackBlends(g, b, 1, 0), r = stackBlends(g, b, 3, 0);
    bool front = stackBlends(g, b, 0, 0), back = stackBlends(g, b, 2, 0);
    Building* bk = g.buildAt(b.tx - d4x[b.rotation], b.ty - d4y[b.rotation]);
    bool backUnload = bk && bk->def().type == BType::StackConveyor && bk->stackState == 2;
    if (!l && !r && front && (!back || backUnload)) state = 1;
    if (!l && !r && !front && back) state = 2;  // outputRouter
    if (state == 1)
        for (int32_t p : b.proximity) {
            Building& n = g.builds[p];
            if (n.def().type == BType::StackConveyor && n.tx + d4x[n.rotation] == b.tx && n.ty + d4y[n.rotation] == b.ty) { state = 0; break; }
        }
    b.stackState = (uint8_t)state;
    b.blendprox = 0;
    for (int i = 0; i < 4; i++) if (stackBlends(g, b, i, state)) b.blendprox |= (uint8_t)(1 << i);
    if (state != last) {
        b.proxUpdating = true;
        std::vector<int32_t> prox = b.proximity;
        for (int32_t p : prox) {
            Building& n = g.builds[p];
            if (!(n.def().type == BType::StackConveyor && n.proxUpdating && n.stackState != 2)) g.updateProximity(p);
        }
        b.proxUpdating = false;
    }
}

void Game::updateProximity(int32_t idx) {
    Building& b = builds[idx];
    if (!b.alive) return;
    b.proximity.clear();
    int x0, y0, x1, y1;
    linkedTiles(b.block, b.tx, b.ty, x0, y0, x1, y1);
    auto addAt = [&](int x, int y) {
        int o = buildIndexAt(x, y);
        if (o >= 0 && o != idx && builds[o].alive &&
            std::find(b.proximity.begin(), b.proximity.end(), o) == b.proximity.end())
            b.proximity.push_back(o);
    };
    for (int y = y0; y <= y1; y++) addAt(x1 + 1, y);
    for (int x = x1; x >= x0; x--) addAt(x, y1 + 1);
    for (int y = y1; y >= y0; y--) addAt(x0 - 1, y);
    for (int x = x0; x <= x1; x++) addAt(x, y0 - 1);
    if (b.cdump >= (int)b.proximity.size()) b.cdump = 0;
    b.sleeping = false;

    if (b.def().type == BType::Conduit) liquidTiling(b);
    if (b.def().type == BType::StackConveyor) stackConveyorProximity(*this, idx);
    if (b.def().attribute >= 0) {
        // Block.sumAttribute: floor attribute of every linked tile (deep floors count 0 unless floating)
        b.attrsum = 0;
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                Tile* t = tile(x, y);
                if (t && !(kBlocks[t->floor].isDeep && !b.def().floating)) b.attrsum += kBlocks[t->floor].attrs[b.def().attribute];
            }
    }
    if (b.def().type == BType::Pump) {
        // Pump.onProximityUpdate: liquidDrop and sum of liquidMultiplier of the pumpable tiles
        b.pumpDrop = -1; b.pumpTiles = 0;
        for (int y = y0; y <= y1; y++)
            for (int x = x0; x <= x1; x++) {
                Tile* t = tile(x, y);
                if (t && kBlocks[t->floor].liquidDrop >= 0) { b.pumpDrop = kBlocks[t->floor].liquidDrop; b.pumpTiles += kBlocks[t->floor].liquidMultiplier; }
            }
    }
    if (b.def().type == BType::Conveyor) {
        Building* n = buildAt(b.tx + d4x[b.rotation], b.ty + d4y[b.rotation]);
        int ni = buildIndexAt(b.tx + d4x[b.rotation], b.ty + d4y[b.rotation]);
        b.next = (n && n->team == b.team && !n->constructing) ? ni : -1;
        b.aligned = b.next >= 0 && n->def().type == BType::Conveyor && n->rotation == b.rotation;
        conveyorTiling(b.tx, b.ty, b.rotation, b.team, false, b.blendbits, b.blendsclx, b.blendscly, b.blending);
    }
}

// Pump.canPlaceOn: every pumpable tile must give the same liquid, and at least one must
bool Game::pumpPlaceValid(int16_t block, int tx, int ty) {
    int x0, y0, x1, y1;
    linkedTiles(block, tx, ty, x0, y0, x1, y1);
    int last = -1;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            Tile* t = tile(x, y);
            if (!t) return false;
            int drop = kBlocks[t->floor].liquidDrop;
            if (drop < 0) continue;
            if (last >= 0 && drop != last) return false;
            last = drop;
        }
    return last >= 0;
}

// Conduit: Autotiler with Conduit.blends = hasLiquids && (outputsLiquid || lookingAt) && lookingAtEither
void Game::liquidTiling(Building& b) {
    auto blends = [&](int direction) {
        int dir = ((b.rotation - direction) % 4 + 4) % 4;
        Building* o = buildAt(b.tx + d4x[dir], b.ty + d4y[dir]);
        if (!o || o->team != b.team || o->constructing || !o->def().hasLiquids) return false;
        int fx = b.tx + d4x[b.rotation], fy = b.ty + d4y[b.rotation];
        int ox0, oy0, ox1, oy1;
        linkedTiles(o->block, o->tx, o->ty, ox0, oy0, ox1, oy1);
        bool lookingAt = fx >= ox0 && fx <= ox1 && fy >= oy0 && fy <= oy1;
        if (!(o->def().outputsLiquid || lookingAt)) return false;
        if (lookingAt || !o->def().rotate) return true;
        return o->tx + d4x[o->rotation] == b.tx && o->ty + d4y[o->rotation] == b.ty;
    };
    bool l = blends(1), back = blends(2), r = blends(3);
    int num = (back && l && r) ? 0 : (l && r) ? 1 : (l && back) ? 2 : (r && back) ? 3 : l ? 4 : r ? 5 : -1;
    b.blendbits = 0; b.blendsclx = 1; b.blendscly = 1; b.blending = 0;
    switch (num) {
        case 0: b.blendbits = 3; break;
        case 1: b.blendbits = 4; break;
        case 2: b.blendbits = 2; break;
        case 3: b.blendbits = 2; b.blendscly = -1; break;
        case 4: b.blendbits = 1; b.blendscly = -1; break;
        case 5: b.blendbits = 1; break;
        default: break;
    }
}

// direction (0-3) from `from` to `to` using the facing edge, -1 if not adjacent
int Game::relativeTo(const Building& from, const Building& to) const {
    int fx0, fy0, fx1, fy1, tx0, ty0, tx1, ty1;
    linkedTiles(from.block, from.tx, from.ty, fx0, fy0, fx1, fy1);
    linkedTiles(to.block, to.tx, to.ty, tx0, ty0, tx1, ty1);
    // Edges.getFacingEdge(from, to): tile of `from` closest to `to`
    int ex = std::clamp(to.tx, fx0, fx1), ey = std::clamp(to.ty, fy0, fy1);
    for (int i = 0; i < 4; i++) {
        int nx = ex + d4x[i], ny = ey + d4y[i];
        if (nx >= tx0 && nx <= tx1 && ny >= ty0 && ny <= ty1) return i;
    }
    return -1;
}

static int itemTurretAmmo(const BlockDef& d, int item) {
    for (int i = 0; i < d.nammo; i++) if (d.ammo[i].item == item) return i;
    return -1;
}

static bool consumesItem(const BlockDef& d, int item) {
    for (int i = 0; i < d.nconsumes; i++) if (d.consumes[i].item == item) return true;
    return false;
}

// Sorter.getTileTarget
static Building* sorterTarget(Game& g, Building& b, Building& source, int item, bool flip) {
    int dir = g.relativeTo(source, b);
    if (dir < 0) return nullptr;
    bool invert = b.block == B_inverted_sorter;
    Building* to = nullptr;
    auto nearby = [&](int d) { return g.buildAt(b.tx + d4x[(d + 4) % 4], b.ty + d4y[(d + 4) % 4]); };
    auto instant = [](Building* x) { return x && (x->def().type == BType::Sorter || x->def().type == BType::OverflowGate); };
    if ((item == b.sortItem) != invert) {
        Building* n = nearby(dir);
        if (instant(&source) && instant(n)) return nullptr;
        to = n;
    } else {
        Building* a = nearby(dir - 1);
        Building* c = nearby(dir + 1);
        bool ac = a && a->team == b.team && !(instant(a) && instant(&source)) && g.acceptItem(*a, b, item);
        bool cc = c && c->team == b.team && !(instant(c) && instant(&source)) && g.acceptItem(*c, b, item);
        if (ac && !cc) to = a;
        else if (cc && !ac) to = c;
        else if (!cc) return nullptr;
        else {
            to = (b.rotation & (1 << dir)) == 0 ? a : c;
            if (flip) b.rotation ^= (1 << dir);
        }
    }
    return to;
}

// OverflowGate.getTileTarget
static Building* overflowTarget(Game& g, Building& b, Building& src, int item, bool flip) {
    int from = g.relativeTo(b, src);
    if (from < 0) return nullptr;
    bool inv = b.block == B_underflow_gate;
    auto nearby = [&](int d) { return g.buildAt(b.tx + d4x[(d + 4) % 4], b.ty + d4y[(d + 4) % 4]); };
    auto instant = [](Building* x) { return x && (x->def().type == BType::Sorter || x->def().type == BType::OverflowGate); };
    Building* to = nearby(from + 2);
    bool fromInst = instant(&src);
    bool canForward = to && to->team == b.team && !(fromInst && instant(to)) && g.acceptItem(*to, b, item);
    if (!canForward || inv) {
        Building* a = nearby(from - 1);
        Building* c = nearby(from + 1);
        bool ac = a && !(fromInst && instant(a)) && a->team == b.team && g.acceptItem(*a, b, item);
        bool cc = c && !(fromInst && instant(c)) && c->team == b.team && g.acceptItem(*c, b, item);
        if (!ac && !cc) return inv && canForward ? to : nullptr;
        if (ac && !cc) to = a;
        else if (cc && !ac) to = c;
        else {
            to = (b.rotation & (1 << from)) == 0 ? a : c;
            if (flip) b.rotation ^= (1 << from);
        }
    }
    return to;
}

bool Game::acceptItem(Building& b, Building& source, int item) {
    if (b.constructing || item < 0) return false;
    const BlockDef& d = b.def();
    switch (d.type) {
        case BType::Conveyor: {
            if (b.len >= 3) return false;
            int dirTo = relativeTo(source, b);
            if (dirTo < 0) return false;
            int direction = std::abs(dirTo - b.rotation);
            bool srcRot = source.def().rotate;
            Building* nx = b.next >= 0 ? &builds[b.next] : nullptr;
            if ((d.variant & 1) && source.def().type != BType::Conveyor && dirTo != b.rotation) return false;  // ArmoredConveyor
            return (((direction == 0) && b.minitem >= 0.4f) || ((direction % 2 == 1) && b.minitem > 0.7f)) &&
                   !(srcRot && nx == &source);
        }
        case BType::StackConveyor: {  // StackConveyorBuild.acceptItem
            if (b.progress > 2.f - 1.f) return false;  // cooldown > recharge - 1
            int fi = buildIndexAt(b.tx + d4x[b.rotation], b.ty + d4y[b.rotation]);
            return b.stackState == 1 && !(b.items.total > 0 && !b.items.has(item)) &&
                   b.items.total < d.itemCapacity && !(fi >= 0 && &builds[fi] == &source);
        }
        case BType::Junction: {
            int rel = relativeTo(source, b);
            if (rel < 0 || (int)b.jitem[rel].size() >= std::max(1, d.capacity)) return false;
            Building* to = buildAt(b.tx + d4x[rel], b.ty + d4y[rel]);
            return to && to->team == b.team;
        }
        case BType::Router:
            return b.team == source.team && b.lastItem < 0 && b.items.total == 0;
        case BType::Sorter: {
            Building* to = sorterTarget(*this, b, source, item, false);
            return to && to->team == b.team;
        }
        case BType::OverflowGate:
            return b.team == source.team && overflowTarget(*this, b, source, item, false) != nullptr;
        case BType::Bridge: {
            if (b.team != source.team || b.items.total >= d.itemCapacity) return false;
            if (b.link >= 0) {
                Building* other = buildAt(b.link % width, b.link / width);
                if (other && other->def().type == BType::Bridge) {
                    int rel = relativeTo(b, *other);
                    int rel2 = relativeTo(b, source);
                    return rel != rel2;
                }
            }
            // end of a bridge chain: only accept from bridges linked into it
            return source.def().type == BType::Bridge && source.link == b.ty * width + b.tx;
        }
        case BType::UnitFactory:
            if (!b.factorySelected || source.team != b.team) return false;
            for (int i = 0; i < factoryPlan(b).nreq; i++) {
                const Stack& cost = factoryPlan(b).req[i];
                if (cost.item == item) return b.items.amount[item] < 2 * cost.amount;
            }
            return false;
        case BType::Crafter: case BType::Reactor:
            return consumesItem(d, item) && b.items.amount[item] < d.itemCapacity;
        case BType::ConsumeGen:
            if (d.nconsumes > 0) return consumesItem(d, item) && b.items.amount[item] < d.itemCapacity;  // consumeItem fuel
            // ConsumeItemFlammable(minFlammability = 0.2)
            return kItems[item].flammability >= 0.2f && b.items.amount[item] < d.itemCapacity;
        case BType::ItemTurret: {
            int a = itemTurretAmmo(d, item);
            return a >= 0 && b.totalAmmo + d.ammo[a].bullet.ammoMultiplier <= d.maxAmmo;
        }
        case BType::Reconstructor:  // consumeItems: up to twice the cost of one upgrade
            for (int i = 0; i < d.nconsumes; i++)
                if (d.consumes[i].item == item) return source.team == b.team && b.items.amount[item] < 2 * d.consumes[i].amount;
            return false;
        case BType::MendProjector: case BType::OverdriveProjector: case BType::ForceProjector:
            // consumeItem(...).boost(): the optional phase fabric / silicon booster
            return item == d.boostItem && b.items.amount[item] < d.itemCapacity;
        case BType::Core:
            return true;  // campaign rules: coreIncinerates
        case BType::Storage:
            return b.items.amount[item] < d.itemCapacity;
        default:
            return false;
    }
}

void Game::handleItem(Building& b, Building& source, int item) {
    const BlockDef& d = b.def();
    b.sleeping = false;
    switch (d.type) {
        case BType::Conveyor: {
            if (b.len >= 3) return;
            int dirTo = relativeTo(source, b);
            int ang = dirTo - b.rotation;
            float x = (ang == -1 || ang == 3) ? 1.f : (ang == 1 || ang == -3) ? -1.f : 0.f;
            b.items.add(item, 1);
            bool back = std::abs(dirTo - b.rotation) == 0;
            int at = back ? 0 : b.mid;
            // ConveyorBuild.add(o)
            for (int i = std::max(at + 1, b.len); i > at; i--) {
                if (i < 3) { b.ids[i] = b.ids[i - 1]; b.xs[i] = b.xs[i - 1]; b.ys[i] = b.ys[i - 1]; }
            }
            b.len++;
            b.ids[at] = (int16_t)item; b.xs[at] = x; b.ys[at] = back ? 0.f : 0.5f;
            return;
        }
        case BType::StackConveyor:
            if (b.items.total == 0) b.link = b.ty * width + b.tx;  // poofIn
            b.items.add(item, 1);
            b.lastItem = (int16_t)item;
            return;
        case BType::Junction: {
            int rel = relativeTo(source, b);
            if (rel < 0) return;
            b.jitem[rel].push_back((int16_t)item);
            b.jtime[rel].push_back(tick);
            return;
        }
        case BType::Router:
            b.items.add(item, 1);
            b.lastItem = (int16_t)item; b.time = 0;
            b.lastInput = source.ty * width + source.tx;
            return;
        case BType::Sorter: {
            Building* to = sorterTarget(*this, b, source, item, true);
            if (to) handleItem(*to, b, item);
            return;
        }
        case BType::OverflowGate: {
            Building* to = overflowTarget(*this, b, source, item, true);
            if (to) handleItem(*to, b, item);
            return;
        }
        case BType::ItemTurret: {
            int a = itemTurretAmmo(d, item);
            if (a < 0) return;
            // ItemTurret.handleItem: merge into an existing entry and move it to the top
            int mult = (int)d.ammo[a].bullet.ammoMultiplier;
            b.totalAmmo += mult;
            for (size_t i = 0; i < b.ammo.size(); i++) {
                if (b.ammo[i].item == item) {
                    b.ammo[i].amount += mult;
                    AmmoEntry e = b.ammo[i];
                    b.ammo.erase(b.ammo.begin() + i);
                    b.ammo.push_back(e);
                    return;
                }
            }
            b.ammo.push_back({(int16_t)item, mult});
            return;
        }
        case BType::Core:
            if (b.team == TeamSharded) itemsDelivered[item]++;
            if (b.items.amount[item] < d.itemCapacity) b.items.add(item, 1);
            return;
        default:
            b.items.add(item, 1);
            return;
    }
}

// Building.dump(Item)
bool Game::dump(Building& b, int todump) {
    if (b.items.total == 0 || b.proximity.empty() || (todump >= 0 && !b.items.has(todump))) return false;
    int n = (int)b.proximity.size();
    int dmp = b.cdump;
    for (int i = 0; i < n; i++) {
        Building& other = builds[b.proximity[(i + dmp) % n]];
        if (other.team == b.team) {
            if (todump < 0) {
                for (int ii = 0; ii < ITEM_COUNT; ii++) {
                    if (!b.items.has(ii)) continue;
                    if (acceptItem(other, b, ii)) {
                        handleItem(other, b, ii);
                        b.items.remove(ii, 1);
                        b.cdump = (b.cdump + 1) % n;
                        return true;
                    }
                }
            } else if (acceptItem(other, b, todump)) {
                handleItem(other, b, todump);
                b.items.remove(todump, 1);
                b.cdump = (b.cdump + 1) % n;
                return true;
            }
        }
        b.cdump = (b.cdump + 1) % n;
    }
    return false;
}

// Building.offload(Item)
void Game::offload(Building& b, int item) {
    int n = (int)b.proximity.size();
    int dmp = b.cdump;
    for (int i = 0; i < n; i++) {
        b.cdump = (b.cdump + 1) % n;
        Building& other = builds[b.proximity[(i + dmp) % n]];
        if (other.team == b.team && acceptItem(other, b, item)) {
            handleItem(other, b, item);
            return;
        }
    }
    b.items.add(item, 1);
}

bool Game::put(Building& b, int item) {
    int n = (int)b.proximity.size();
    int dmp = b.cdump;
    for (int i = 0; i < n; i++) {
        b.cdump = (b.cdump + 1) % n;
        Building& other = builds[b.proximity[(i + dmp) % n]];
        if (other.team == b.team && acceptItem(other, b, item)) {
            handleItem(other, b, item);
            return true;
        }
    }
    return false;
}

void Game::addEffect(float x, float y, uint32_t color, float size, float life, uint8_t kind) {
    if (effects.size() > 96) return;
    effects.push_back({x, y, 0, life, size, color, kind});
}

}  // namespace mdt

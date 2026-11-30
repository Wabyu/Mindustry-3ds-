// Save files for sectors in progress. Native format, not compatible with .msav.
#include "save.hpp"
#include <algorithm>
#include <cstring>

namespace mdt {

namespace {
constexpr uint32_t kMagic = 0x5333444d;  // "MD3S"
// 1 = Mindustry 3DS 0.2 (raw block ids of that build, see kLegacyV1Blocks)
// 2 = 0.3: block name table + liquids
// 3 = 0.4: crafter output liquid slot and reactor heat
// 4 = 0.4 lot 3: projector charge, shield buildup, unit status effects, fires
// 5 = unit factories, finished payloads and rally orders
// 6 = lot 4b: factory plan index, reconstructor payload, unit stacks, blocks to rebuild
// 7 = lot 6: map objectives (definitions and progress)
// 8 = lot 6: game mode (campaign / survival / sandbox), seed, difficulty
constexpr uint16_t kVersion = 8;

struct Out {
    std::vector<uint8_t>& d;
    template <class T> void put(const T& v) { const uint8_t* p = (const uint8_t*)&v; d.insert(d.end(), p, p + sizeof(T)); }
};
struct In {
    const std::vector<uint8_t>& d; size_t p = 0; bool ok = true;
    template <class T> T get() {
        T v{};
        if (p + sizeof(T) > d.size()) { ok = false; return v; }
        std::memcpy(&v, &d[p], sizeof(T)); p += sizeof(T); return v;
    }
};
}

std::vector<uint8_t> saveGame(const Game& g) {
    std::vector<uint8_t> data;
    Out o{data};
    o.put(kMagic); o.put(kVersion);
    o.put((int16_t)g.sector); o.put((int16_t)BLOCK_COUNT); o.put((int16_t)ITEM_COUNT);
    for (int i = 0; i < BLOCK_COUNT; i++) {  // names: ids are remapped on load when the content changes
        uint8_t n = (uint8_t)std::strlen(kBlocks[i].name);
        o.put(n);
        data.insert(data.end(), kBlocks[i].name, kBlocks[i].name + n);
    }
    o.put((uint16_t)g.width); o.put((uint16_t)g.height);
    o.put(g.wave); o.put(g.wavetime); o.put(g.tick); o.put(g.waveSpacing);
    o.put((uint8_t)g.waveTimer); o.put((uint8_t)g.wavesEnabled); o.put(g.winWave);
    for (auto& t : g.tiles) { o.put(t.floor); o.put(t.ore); o.put(t.env); }
    o.put((uint16_t)g.spawns.size());
    for (auto& s : g.spawns) { o.put((uint16_t)s.first); o.put((uint16_t)s.second); }
    o.put((uint16_t)g.waves.size());
    for (auto& w : g.waves) o.put(w);
    // buildings, in index order so links stay valid
    uint32_t n = 0;
    for (auto& b : g.builds) if (b.alive) n++;
    o.put(n);
    for (auto& b : g.builds) {
        if (!b.alive) continue;
        o.put(b.id); o.put(b.block); o.put(b.team); o.put(b.rotation);
        o.put((int16_t)b.tx); o.put((int16_t)b.ty); o.put(b.health);
        o.put((uint8_t)b.constructing); o.put((uint8_t)b.deconstructing); o.put(b.buildProgress);
        for (int i = 0; i < 4; i++) { o.put(b.accumulator[i]); o.put(b.totalAcc[i]); }
        uint8_t ni = 0;
        for (int i = 0; i < ITEM_COUNT; i++) if (b.items.amount[i]) ni++;
        o.put(ni);
        for (int i = 0; i < ITEM_COUNT; i++) if (b.items.amount[i]) { o.put((int16_t)i); o.put(b.items.amount[i]); }
        o.put((uint8_t)b.len);
        for (int i = 0; i < b.len; i++) { o.put(b.ids[i]); o.put(b.xs[i]); o.put(b.ys[i]); }
        o.put(b.lastItem); o.put(b.sortItem); o.put(b.link);
        o.put(b.progress); o.put(b.warmup); o.put(b.generateTime); o.put(b.powerStored);
        o.put(b.turretRotation); o.put(b.reloadCounter);
        o.put((uint8_t)b.ammo.size());
        for (auto& a : b.ammo) { o.put(a.item); o.put(a.amount); }
        o.put((uint8_t)b.links.size());
        for (int32_t l : b.links) o.put(l);
        for (int d = 0; d < 4; d++) {
            o.put((uint8_t)b.jitem[d].size());
            for (size_t k = 0; k < b.jitem[d].size(); k++) o.put(b.jitem[d][k]);
        }
        o.put((uint8_t)b.bufItem.size());
        for (int16_t it : b.bufItem) o.put(it);
        o.put(b.liquid); o.put(b.liquidAmount);
        o.put(b.outLiquid); o.put(b.outAmount); o.put(b.heat);
        if (b.def().type == BType::UnitFactory) {
            o.put((uint8_t)b.factorySelected); o.put((uint8_t)b.payloadReady); o.put(b.rallyTile);
        }
        o.put(b.plan); o.put(b.payloadUnit);
        if (b.def().type == BType::Reconstructor) o.put((uint8_t)b.payloadReady);
        o.put(b.charge); o.put(b.buildup); o.put((uint8_t)b.broken);
    }
    uint16_t nu = 0;
    for (auto& u : g.units) if (u.alive && !u.isPlayer) nu++;
    o.put(nu);
    for (auto& u : g.units) {
        if (!u.alive || u.isPlayer) continue;
        o.put(u.type); o.put(u.team); o.put(u.x); o.put(u.y); o.put(u.rotation); o.put(u.health); o.put(u.shield);
        o.put(u.rallyTile);
        o.put(u.stackItem); o.put((int32_t)u.stackAmount); o.put((uint8_t)u.mining);
        o.put(u.nstatus);
        for (int k = 0; k < u.nstatus; k++) { o.put(u.statuses[k].id); o.put(u.statuses[k].time); }
    }
    o.put((uint16_t)g.plans.size());
    for (auto& p : g.plans) { o.put((int16_t)p.tx); o.put((int16_t)p.ty); o.put(p.block); o.put(p.rotation); o.put((uint8_t)p.breaking); }
    for (int i = 0; i < ITEM_COUNT; i++) o.put((int32_t)g.itemsDelivered[i]);
    o.put((uint16_t)g.fires.size());
    for (auto& f : g.fires) { o.put(f.tile); o.put(f.time); o.put(f.lifetime); }
    o.put((uint16_t)g.broken.size());
    for (auto& r : g.broken) { o.put((int16_t)r.tx); o.put((int16_t)r.ty); o.put(r.block); o.put(r.rotation); }
    o.put(g.mode); o.put(g.difficulty); o.put(g.seed); o.put(g.enemyHealthMul);
    o.put((uint16_t)g.objectives.size());
    for (auto& ob : g.objectives) {
        o.put(ob.kind); o.put(ob.target); o.put(ob.count); o.put(ob.duration); o.put(ob.flags); o.put(ob.flag);
        o.put((uint8_t)ob.parents.size());
        for (uint8_t p : ob.parents) o.put(p);
        for (const std::string* s : {&ob.marker, &ob.text}) {
            o.put((uint16_t)s->size());
            data.insert(data.end(), s->begin(), s->end());
        }
        o.put((uint8_t)ob.done); o.put(ob.countup);
    }
    return data;
}

bool loadGame(Game& g, const std::vector<uint8_t>& data) {
    In in{data};
    if (in.get<uint32_t>() != kMagic) return false;
    uint16_t version = in.get<uint16_t>();
    if (version < 1 || version > kVersion) return false;
    int16_t sector = in.get<int16_t>();
    int16_t savedBlocks = in.get<int16_t>();
    if (in.get<int16_t>() != ITEM_COUNT || savedBlocks <= 0) return false;
    // saved block id -> current id, by name
    std::vector<int16_t> blockRemap(savedBlocks, -1);
    auto lookup = [](const char* n, size_t len) -> int16_t {
        for (int k = 0; k < BLOCK_COUNT; k++) if (std::strlen(kBlocks[k].name) == len && !std::memcmp(kBlocks[k].name, n, len)) return (int16_t)k;
        return -1;
    };
    if (version == 1) {
        if (savedBlocks != LEGACY_V1_BLOCK_COUNT) return false;  // only the 0.2 content table is known
        for (int k = 0; k < savedBlocks; k++) blockRemap[k] = lookup(kLegacyV1Blocks[k], std::strlen(kLegacyV1Blocks[k]));
    } else {
        for (int k = 0; k < savedBlocks; k++) {
            uint8_t n = in.get<uint8_t>();
            if (!in.ok || in.p + n > data.size()) return false;
            blockRemap[k] = lookup((const char*)&data[in.p], n);
            in.p += n;
        }
    }
    auto mapId = [&](int v) -> int { return (v >= 0 && v < savedBlocks) ? blockRemap[v] : -1; };
    if (sector < 0 || sector >= SECTOR_COUNT) return false;
    Game ng;
    ng.sector = sector;
    ng.width = in.get<uint16_t>(); ng.height = in.get<uint16_t>();
    ng.wave = in.get<int>(); ng.wavetime = in.get<float>(); ng.tick = in.get<float>(); ng.waveSpacing = in.get<float>();
    ng.waveTimer = in.get<uint8_t>() != 0; ng.wavesEnabled = in.get<uint8_t>() != 0; ng.winWave = in.get<int>();
    size_t n = (size_t)ng.width * ng.height;
    if (!in.ok || n == 0 || n > 1024 * 1024) return false;
    ng.tiles.resize(n);
    for (auto& t : ng.tiles) {
        int f = mapId(in.get<uint16_t>()), o = mapId(in.get<uint16_t>()), e = mapId(in.get<uint16_t>());
        if (f < 0 || o < 0 || e < 0) return false;
        t.floor = (uint16_t)f; t.ore = (uint16_t)o; t.env = (uint16_t)e;
    }
    uint16_t ns = in.get<uint16_t>();
    for (int i = 0; i < ns; i++) { int x = in.get<uint16_t>(); int y = in.get<uint16_t>(); ng.spawns.push_back({x, y}); }
    uint16_t nw = in.get<uint16_t>();
    for (int i = 0; i < nw; i++) ng.waves.push_back(in.get<SpawnGroupDef>());
    uint32_t nb = in.get<uint32_t>();
    if (!in.ok || nb > n) return false;
    struct Pending { int32_t idx; std::vector<int32_t> links; };
    std::vector<int32_t> remap;  // saved id -> new id
    std::vector<std::pair<int32_t, std::vector<int32_t>>> links;
    std::vector<int32_t> savedIds;
    for (uint32_t k = 0; k < nb && in.ok; k++) {
        int32_t id = in.get<int32_t>();
        int16_t block = (int16_t)mapId(in.get<int16_t>());
        uint8_t team = in.get<uint8_t>(), rot = in.get<uint8_t>();
        int tx = in.get<int16_t>(), ty = in.get<int16_t>();
        if (rot > 3 || block <= 0 || block >= BLOCK_COUNT || tx < 0 || ty < 0 || tx >= ng.width || ty >= ng.height) return false;
        int32_t idx = ng.addBuilding(block, tx, ty, team, rot & 3);
        Building& b = ng.builds[idx];
        b.rotation = rot;
        b.health = in.get<float>();
        b.constructing = in.get<uint8_t>() != 0; b.deconstructing = in.get<uint8_t>() != 0; b.buildProgress = in.get<float>();
        b.constructBlock = block;
        for (int i = 0; i < 4; i++) { b.accumulator[i] = in.get<float>(); b.totalAcc[i] = in.get<float>(); }
        uint8_t ni = in.get<uint8_t>();
        for (int i = 0; i < ni; i++) {
            int16_t it = in.get<int16_t>(); int32_t a = in.get<int32_t>();
            if (it >= 0 && it < ITEM_COUNT && a > 0) b.items.add(it, a);
        }
        b.len = std::min<int>(in.get<uint8_t>(), 3);
        for (int i = 0; i < b.len; i++) { b.ids[i] = in.get<int16_t>(); b.xs[i] = in.get<float>(); b.ys[i] = in.get<float>(); }
        b.lastItem = in.get<int16_t>(); b.sortItem = in.get<int16_t>(); b.link = in.get<int32_t>();
        b.progress = in.get<float>(); b.warmup = in.get<float>(); b.generateTime = in.get<float>(); b.powerStored = in.get<float>();
        b.turretRotation = in.get<float>(); b.reloadCounter = in.get<float>();
        uint8_t na = in.get<uint8_t>();
        b.totalAmmo = 0;
        for (int i = 0; i < na; i++) { AmmoEntry e; e.item = in.get<int16_t>(); e.amount = in.get<int32_t>(); b.ammo.push_back(e); b.totalAmmo += e.amount; }
        uint8_t nl = in.get<uint8_t>();
        std::vector<int32_t> ls;
        for (int i = 0; i < nl; i++) ls.push_back(in.get<int32_t>());
        links.push_back({idx, ls});
        for (int d = 0; d < 4; d++) {
            uint8_t c = in.get<uint8_t>();
            for (int i = 0; i < c; i++) { b.jitem[d].push_back(in.get<int16_t>()); b.jtime[d].push_back(ng.tick); }
        }
        uint8_t nbuf = in.get<uint8_t>();
        for (int i = 0; i < nbuf; i++) { b.bufItem.push_back(in.get<int16_t>()); b.bufTime.push_back(ng.tick); }
        if (version >= 2) {
            int16_t liq = in.get<int16_t>(); float amount = in.get<float>();
            if (liq >= 0 && liq < LIQUID_COUNT && amount > 0 && b.def().hasLiquids) {
                b.liquid = liq; b.liquidAmount = std::min(amount, b.def().liquidCapacity);
            }
        }
        if (version >= 3) {
            int16_t ol = in.get<int16_t>(); float oa = in.get<float>(); float heat = in.get<float>();
            if (ol >= 0 && ol < LIQUID_COUNT && oa > 0 && b.def().outputLiquid == ol) { b.outLiquid = ol; b.outAmount = std::min(oa, b.def().liquidCapacity); }
            b.heat = std::clamp(heat, 0.f, 1.f);
        }
        if (version >= 5 && b.def().type == BType::UnitFactory) {
            b.factorySelected = in.get<uint8_t>() != 0;
            b.payloadReady = in.get<uint8_t>() != 0;
            b.rallyTile = in.get<int32_t>();
            if (b.rallyTile < -1 || b.rallyTile >= (int)n) return false;
        }
        if (version >= 6) {
            int8_t plan = in.get<int8_t>(); int16_t pu = in.get<int16_t>();
            if (b.def().type == BType::UnitFactory && plan >= 0 && plan < b.def().nplans) b.plan = plan;
            if (b.def().type == BType::Reconstructor && pu >= 0 && pu < UNIT_COUNT) b.payloadUnit = pu;
            if (b.def().type == BType::Reconstructor) b.payloadReady = in.get<uint8_t>() != 0 && b.payloadUnit >= 0;
        }
        if (version >= 4) {
            b.charge = in.get<float>(); b.buildup = std::fmax(0.f, in.get<float>()); b.broken = in.get<uint8_t>() != 0;
        }
        if (id >= 0) { if ((int)remap.size() <= id) remap.resize(id + 1, -1); remap[id] = idx; }
    }
    for (auto& l : links)
        for (int32_t old : l.second)
            if (old >= 0 && old < (int)remap.size() && remap[old] >= 0) ng.builds[l.first].links.push_back(remap[old]);
    uint16_t nu = in.get<uint16_t>();
    for (int i = 0; i < nu && in.ok; i++) {
        int16_t type = in.get<int16_t>(); uint8_t team = in.get<uint8_t>();
        float x = in.get<float>(), y = in.get<float>(), r = in.get<float>(), h = in.get<float>(), s = in.get<float>();
        if (type < 0 || type >= UNIT_COUNT) return false;
        int32_t u = ng.spawnUnit(type, team, x, y);
        if (u >= 0) { ng.units[u].rotation = r; ng.units[u].health = h; ng.units[u].shield = s; }
        if (version >= 5) {
            int32_t rally = in.get<int32_t>();
            if (rally < -1 || rally >= (int)n) return false;
            if (u >= 0) ng.units[u].rallyTile = rally;
        }
        if (version >= 6) {
            int16_t si = in.get<int16_t>(); int32_t sa = in.get<int32_t>(); bool mining = in.get<uint8_t>() != 0;
            if (u >= 0 && si >= 0 && si < ITEM_COUNT && sa > 0) { ng.units[u].stackItem = si; ng.units[u].stackAmount = std::min((int)sa, kUnits[type].itemCapacity); }
            if (u >= 0) ng.units[u].mining = mining;
        }
        if (version >= 4) {
            uint8_t ns = in.get<uint8_t>();
            for (int k = 0; k < ns; k++) {
                int8_t id = in.get<int8_t>(); float t = in.get<float>();
                if (u >= 0 && id >= 0 && id < STATUS_COUNT && ng.units[u].nstatus < 4) ng.units[u].statuses[ng.units[u].nstatus++] = {id, t};
            }
        }
    }
    uint16_t np = in.get<uint16_t>();
    // Older saves could queue intersecting plans. Keep the first compatible
    // footprint in queue order and give a construction already on the map priority.
    std::vector<bool> reserved(np ? n : 0);
    for (int i = 0; i < np && in.ok; i++) {
        BuildPlan p;
        p.tx = in.get<int16_t>(); p.ty = in.get<int16_t>(); p.block = (int16_t)mapId(in.get<int16_t>()); p.rotation = in.get<uint8_t>(); p.breaking = in.get<uint8_t>() != 0;
        if (p.block < 0) return false;
        int x0, y0, x1, y1;
        ng.linkedTiles(p.block, p.tx, p.ty, x0, y0, x1, y1);
        if (x0 < 0 || y0 < 0 || x1 >= ng.width || y1 >= ng.height) continue;
        bool overlap = false;
        for (int y = y0; y <= y1 && !overlap; ++y) {
            for (int x = x0; x <= x1; ++x) {
                const Building* b = ng.buildAt(x, y);
                if (reserved[y * ng.width + x] || (b && b->constructing &&
                    (b->tx != p.tx || b->ty != p.ty || b->block != p.block))) {
                    overlap = true;
                    break;
                }
            }
        }
        if (overlap) continue;
        ng.plans.push_back(p);
        for (int y = y0; y <= y1; ++y)
            for (int x = x0; x <= x1; ++x) reserved[y * ng.width + x] = true;
    }
    for (int i = 0; i < ITEM_COUNT; i++) ng.itemsDelivered[i] = in.get<int32_t>();
    if (version >= 4) {
        uint16_t nf = in.get<uint16_t>();
        for (int i = 0; i < nf && in.ok; i++) {
            int32_t t = in.get<int32_t>(); float time = in.get<float>(), life = in.get<float>();
            if (t >= 0 && t < ng.width * ng.height && ng.fires.size() < 160) ng.fires.push_back({t, time, life, randf() * 40, randf() * 22, 20, randf() * 39});
        }
    }
    if (version >= 6) {
        uint16_t nb = in.get<uint16_t>();
        for (int i = 0; i < nb && in.ok; i++) {
            int16_t tx = in.get<int16_t>(), ty = in.get<int16_t>(); int16_t blk = (int16_t)mapId(in.get<int16_t>()); uint8_t rot = in.get<uint8_t>();
            if (blk > 0 && tx >= 0 && ty >= 0 && tx < ng.width && ty < ng.height && ng.broken.size() < 64) ng.broken.push_back({tx, ty, blk, (uint8_t)(rot & 3)});
        }
    }
    if (version >= 8) {
        ng.mode = in.get<uint8_t>(); ng.difficulty = in.get<uint8_t>(); ng.seed = in.get<uint32_t>();
        ng.enemyHealthMul = std::clamp(in.get<float>(), 0.1f, 10.f);
        if (ng.mode > 2) return false;
    }
    if (version >= 7) {
        uint16_t no = in.get<uint16_t>();
        for (int i = 0; i < no && in.ok; i++) {
            Objective ob;
            ob.kind = in.get<uint8_t>(); ob.target = in.get<int16_t>(); ob.count = in.get<int32_t>(); ob.duration = in.get<float>();
            ob.flags = in.get<uint8_t>(); ob.flag = in.get<uint8_t>();
            uint8_t np = in.get<uint8_t>();
            for (int k = 0; k < np; k++) ob.parents.push_back(in.get<uint8_t>());
            for (std::string* s : {&ob.marker, &ob.text}) {
                uint16_t len = in.get<uint16_t>();
                if (len > 256) return false;
                for (int k = 0; k < len && in.ok; k++) s->push_back((char)in.get<uint8_t>());
            }
            ob.done = in.get<uint8_t>() != 0; ob.countup = in.get<float>();
            if (ob.kind == Objective::BuildCount && ob.target >= 0) ob.target = (int16_t)mapId(ob.target);
            ng.objectives.push_back(ob);
        }
    }
    if (!in.ok) return false;
    for (auto& b : ng.builds) if (b.alive) ng.updateProximity(b.id);
    ng.powerGraphsDirty = true;
    ng.flowDirty = true;
    ng.state = GameState::Playing;
    g = std::move(ng);
    return true;
}

}  // namespace mdt

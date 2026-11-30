// Building updates and power graphs: ports of updateTile() from upstream classes.
#include "game.hpp"
#include <algorithm>
#include <cstring>

namespace mdt {

static const int d4x[4] = {1, 0, -1, 0};
static const int d4y[4] = {0, 1, 0, -1};
constexpr float dumpTime = 5.f;  // Block.dumpTime

static bool timer(float& t, float interval, float delta) {
    t += delta;
    if (t >= interval) { t = 0; return true; }
    return false;
}

static bool usesPower(const BlockDef& d) {
    return d.powerUse > 0 || d.powerProduction > 0 || d.powerBuffer > 0 || d.type == BType::PowerNode;
}

// ---------------------------------------------------------------- per type
static void updateConveyor(Game& g, Building& b, float delta) {
    // Conveyor.ConveyorBuild.updateTile
    b.minitem = 1.f;
    b.mid = 0;
    if (b.len == 0) { b.clogHeat = 0; b.sleeping = true; return; }  // sleep(): woken by handleItem / proximity
    Building* nextc = (b.next >= 0 && g.builds[b.next].alive) ? &g.builds[b.next] : nullptr;
    bool aligned = b.aligned && nextc && nextc->def().type == BType::Conveyor;
    float nextMax = aligned ? 1.f - std::fmax(0.4f - nextc->minitem, 0.f) : 1.f;
    float moved = b.def().speed * b.efficiency * delta;
    for (int i = b.len - 1; i >= 0; i--) {
        float nextpos = (i == b.len - 1 ? 100.f : b.ys[i + 1]) - 0.4f;
        float maxmove = std::clamp(nextpos - b.ys[i], 0.f, moved);
        b.ys[i] += maxmove;
        if (b.ys[i] > nextMax) b.ys[i] = nextMax;
        if (b.ys[i] > 0.5f && i > 0) b.mid = i - 1;
        b.xs[i] = approach(b.xs[i], 0, moved * 2);
        bool passed = false;
        if (b.ys[i] >= 1.f && nextc && b.ids[i] >= 0 && nextc->team == b.team && g.acceptItem(*nextc, b, b.ids[i])) {
            int item = b.ids[i];
            g.handleItem(*nextc, b, item);
            if (aligned && nextc->len > 0) {
                // nextc.xs[nextc.lastInserted] = xs[i]: inserted at index 0 when passing forward
                nextc->xs[0] = b.xs[i];
            }
            // items.remove(ids[i], len - i); len = min(i, len)
            for (int k = i; k < b.len; k++) if (b.ids[k] >= 0) b.items.remove(b.ids[k], 1);
            b.len = std::min(i, b.len);
            passed = true;
        }
        if (!passed && b.ys[i] < b.minitem) b.minitem = b.ys[i];
    }
    if (b.minitem < 0.4f + (b.blendbits == 1 ? 0.3f : 0.f)) b.clogHeat = approach(b.clogHeat, 1.f, delta / 60.f);
    else b.clogHeat = 0;
}

static void updateJunction(Game& g, Building& b, float delta) {
    (void)delta;
    const BlockDef& d = b.def();
    for (int i = 0; i < 4; i++) {
        if (b.jitem[i].empty()) continue;
        float t = b.jtime[i].front();
        if (g.tick >= t + d.speed || g.tick < t) {
            int item = b.jitem[i].front();
            Building* dest = g.buildAt(b.tx + d4x[i], b.ty + d4y[i]);
            if (!dest || dest->team != b.team || !g.acceptItem(*dest, b, item)) continue;
            g.handleItem(*dest, b, item);
            b.jitem[i].erase(b.jitem[i].begin());
            b.jtime[i].erase(b.jtime[i].begin());
        }
    }
}

static void updateRouter(Game& g, Building& b, float delta) {
    // Router.RouterBuild.updateTile / getTileTarget
    if (b.lastItem < 0 && b.items.total > 0) b.lastItem = (int16_t)b.items.first();
    if (b.lastItem < 0) return;
    b.time += 1.f / b.def().speed * delta;
    int n = (int)b.proximity.size();
    if (n == 0) return;
    auto target = [&](bool set) -> Building* {
        int counter = b.rotation;
        for (int i = 0; i < n; i++) {
            Building& other = g.builds[b.proximity[(i + counter) % n]];
            if (set) b.rotation = (uint8_t)((b.rotation + 1) % n);
            if (other.ty * g.width + other.tx == b.lastInput && other.def().type == BType::OverflowGate) continue;
            if (other.team == b.team && g.acceptItem(other, b, b.lastItem)) return &other;
        }
        return nullptr;
    };
    Building* t = target(false);
    if (t && (b.time >= 1.f || t->def().type != BType::Router)) {
        t = target(true);
        if (t) {
            int item = b.lastItem;
            b.items.remove(item, 1);
            b.lastItem = -1;
            g.handleItem(*t, b, item);
        }
    }
}

static void updateBridge(Game& g, Building& b, float delta) {
    // BufferedItemBridge: items enter a buffer and travel `speed` ticks to the linked bridge
    const BlockDef& d = b.def();
    Building* other = b.link >= 0 ? g.buildAt(b.link % g.width, b.link / g.width) : nullptr;
    if (other && (other->block != b.block || other->team != b.team)) { other = nullptr; b.link = -1; }
    if (other && (d.variant & 4)) {
        // plain ItemBridge (phase conveyor): warmup -> efficiency over 30 ticks,
        // one item every transportTime (2) ticks of efficient time
        float eff = d.powerUse > 0 ? b.powerStatus : 1.f;
        b.warmup = approach(b.warmup, eff, delta / 30.f);
        b.time += eff * delta;
        while (b.time >= 2.f) {
            b.time -= 2.f;
            int it = b.items.first();
            if (it < 0) break;
            if (g.acceptItem(*other, b, it)) { b.items.remove(it, 1); g.handleItem(*other, b, it); }
            else break;
        }
        if (b.time > 2.f) b.time = 2.f;
        return;
    }
    if (!other) {
        // end of the chain: dump to neighbours that are not feeding bridges
        if (timer(b.dumpTimer, dumpTime, delta)) {
            int n = (int)b.proximity.size();
            for (int k = 0; k < n && b.items.total > 0; k++) {
                Building& o = g.builds[b.proximity[(k + b.cdump) % n]];
                if (o.def().type == BType::Bridge && o.link == b.ty * g.width + b.tx) continue;
                int it = b.items.first();
                if (o.team == b.team && g.acceptItem(o, b, it)) {
                    g.handleItem(o, b, it); b.items.remove(it, 1);
                    b.cdump = (b.cdump + k + 1) % n;
                    break;
                }
            }
        }
        return;
    }
    int cap = std::max(1, d.capacity);
    if ((int)b.bufItem.size() < cap && b.items.total > 0) {
        int it = b.items.first();
        b.items.remove(it, 1);
        b.bufItem.push_back((int16_t)it);
        b.bufTime.push_back(g.tick);
    }
    if (!b.bufItem.empty() && g.tick >= b.bufTime.front() + d.speed) {
        int it = b.bufItem.front();
        if (g.acceptItem(*other, b, it)) {
            g.handleItem(*other, b, it);
            b.bufItem.erase(b.bufItem.begin());
            b.bufTime.erase(b.bufTime.begin());
        }
    }
}

// Unloader.updateTile (v146): every speed ticks move one item from the fullest neighbour that
// can be unloaded to the emptiest one that accepts it (storage blocks are never loaded)
static bool canUnloadFrom(const Building& o) {
    switch (o.def().type) {
        case BType::Core: case BType::Storage: case BType::Crafter: case BType::Drill: case BType::ConsumeGen: case BType::Separator: return true;
        default: return false;  // conveyors, unloaders... set unloadable = false
    }
}

static void updateUnloader(Game& g, Building& b, float delta) {
    const float speed = 60.f / 11.f;
    b.time += delta;
    if (b.time < speed || b.proximity.size() < 2) return;
    int n = (int)b.proximity.size();
    auto loadFactor = [&](Building& o, int item) {
        int cap = o.def().type == BType::Core ? o.def().itemCapacity : o.def().itemCapacity;
        return cap <= 0 ? 0.f : o.items.amount[item] / (float)cap;
    };
    auto possible = [&](int item, Building** from, Building** to) {
        *from = *to = nullptr;
        float fromF = -1, toF = 2;
        for (int k = 0; k < n; k++) {
            Building& o = g.builds[b.proximity[k]];
            if (o.team != b.team || o.constructing) continue;
            float f = loadFactor(o, item);
            bool isStorage = o.def().type == BType::Storage || o.def().type == BType::Core;
            if (canUnloadFrom(o) && o.items.has(item) && f > fromF) { fromF = f; *from = &o; }
            if (!isStorage && g.acceptItem(o, b, item) && f < toF) { toF = f; *to = &o; }
        }
        return *from && *to && *from != *to;
    };
    Building *from = nullptr, *to = nullptr;
    int item = -1;
    if (b.sortItem >= 0) { if (possible(b.sortItem, &from, &to)) item = b.sortItem; }
    else
        for (int i = 0; i < ITEM_COUNT; i++) {
            int cand = (b.lastItem + 1 + i + ITEM_COUNT) % ITEM_COUNT;  // rotations
            if (possible(cand, &from, &to)) { item = cand; break; }
        }
    if (item >= 0) {
        b.lastItem = (int16_t)item;
        from->items.remove(item, 1);
        g.handleItem(*to, b, item);
        b.time = std::fmod(b.time, speed);
    } else {
        b.time = std::fmin(b.time, speed);
    }
}

// LiquidBridge.updateTransport / doDump
static void updateLiquidBridge(Game& g, Building& b, float delta) {
    const BlockDef& d = b.def();
    Building* other = b.link >= 0 ? g.buildAt(b.link % g.width, b.link / g.width) : nullptr;
    if (other && (other->block != b.block || other->team != b.team)) { other = nullptr; b.link = -1; }
    float eff = d.powerUse > 0 ? b.powerStatus : 1.f;
    b.warmup = approach(b.warmup, eff, delta / 30.f);
    b.smoothLiquid = lerp(b.smoothLiquid, d.liquidCapacity > 0 ? b.liquidAmount / d.liquidCapacity : 0.f, std::fmin(1.f, 0.05f * delta));
    if (b.liquid < 0 || b.liquidAmount <= 0.0001f) return;
    if (other) { if (b.warmup >= 0.25f) g.moveLiquid(b, other, b.liquid); }
    else g.dumpLiquid(b, b.liquid, 1.f);
}

static void countOre(Game& g, Building& b) {
    // Drill.countOre: dominant item = not lowPriority first, then count, then id
    int counts[ITEM_COUNT] = {};
    int x0, y0, x1, y1;
    g.linkedTiles(b.block, b.tx, b.ty, x0, y0, x1, y1);
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            int it = g.drop(x, y);
            if (it >= 0 && kItems[it].hardness <= kBlockTier[b.block]) counts[it]++;
        }
    int best = -1;
    for (int i = 0; i < ITEM_COUNT; i++) {
        if (!counts[i]) continue;
        if (best < 0) { best = i; continue; }
        bool lpI = i == I_sand, lpB = best == I_sand;
        if (lpI != lpB) { if (!lpI) best = i; continue; }
        if (counts[i] > counts[best] || (counts[i] == counts[best] && i > best)) best = i;
    }
    b.dominantItem = (int16_t)best;
    b.dominantItems = best >= 0 ? counts[best] : 0;
}

static void updateDrill(Game& g, Building& b, float delta) {
    const BlockDef& d = b.def();
    if (b.dominantItem < 0 && b.dominantItems == 0) countOre(g, b);
    if (timer(b.dumpTimer, dumpTime, delta))
        g.dump(b, (b.dominantItem >= 0 && b.items.has(b.dominantItem)) ? b.dominantItem : -1);
    if (b.dominantItem < 0) return;
    b.timeDrilled += b.warmup * delta;
    // Drill.getDrillTime(item)
    float delay = d.drillTime + d.hardnessMul * kItems[b.dominantItem].hardness;
    // efficiency: powered drills follow their power satisfaction (consumePower)
    b.efficiency = d.powerUse > 0 ? b.powerStatus : 1.f;
    // optional water boost (ConsumeLiquid.boost): optionalEfficiency = min(stored / need, 1)
    float optional = 0;
    if (d.boostIntensity > 0 && b.liquid == d.consumeLiquid && d.consumeLiquidAmount > 0)
        optional = std::fmin(b.liquidAmount / (d.consumeLiquidAmount * delta), 1.f);
    if (b.items.total < d.itemCapacity && b.dominantItems > 0 && b.efficiency > 0) {
        // Drill.updateTile: speed = lerp(1, liquidBoostIntensity, optionalEfficiency) * efficiency
        float speed = (d.boostIntensity > 0 ? lerp(1.f, d.boostIntensity, optional) : 1.f) * b.efficiency;
        if (optional > 0) {
            float used = std::fmin(b.liquidAmount, d.consumeLiquidAmount * optional * b.efficiency * delta);
            b.liquidAmount -= used;
            g.liquidConsumed += used;
        }
        b.warmup = approach(b.warmup, speed, d.warmupSpeed * delta);
        b.progress += delta * b.dominantItems * speed * b.warmup;
    } else {
        b.warmup = approach(b.warmup, 0, d.warmupSpeed * delta);
    }
    if (b.dominantItems > 0 && b.progress >= delay && b.items.total < d.itemCapacity) {
        g.offload(b, b.dominantItem);
        b.progress = std::fmod(b.progress, delay);
    }
}

static float liquidEfficiency(const Building& b, const BlockDef& d, float delta) {
    // ConsumeLiquid.efficiency: min(stored / (amount * delta), 1)
    if (d.consumeLiquid < 0 || d.boostIntensity > 0) return 1.f;
    float have = b.liquid == d.consumeLiquid ? b.liquidAmount : 0.f;
    return std::fmin(have / (d.consumeLiquidAmount * delta), 1.f);
}

static void consumeLiquid(Game& g, Building& b, const BlockDef& d, float eff, float delta) {
    if (d.consumeLiquid < 0 || d.boostIntensity > 0 || eff <= 0) return;
    float used = std::fmin(b.liquidAmount, d.consumeLiquidAmount * eff * delta);
    b.liquidAmount -= used;
    g.liquidConsumed += used;
}

static void updateCrafter(Game& g, Building& b, float delta) {
    // GenericCrafter.GenericCrafterBuild.updateTile
    const BlockDef& d = b.def();
    bool shouldConsume = d.output.item < 0 || b.items.amount[d.output.item] + d.output.amount <= d.itemCapacity;
    // outputLiquid: stops only when its slot is full (dumpExtraLiquid)
    if (d.outputLiquid >= 0 && b.outLiquid == d.outputLiquid && b.outAmount >= d.liquidCapacity - 0.001f) shouldConsume = false;
    bool hasItems = true;
    for (int i = 0; i < d.nconsumes; i++) if (!b.items.has(d.consumes[i].item, d.consumes[i].amount)) hasItems = false;
    float eff = (shouldConsume && hasItems) ? 1.f : 0.f;
    if (d.powerUse > 0) eff = std::fmin(eff, b.powerStatus);
    eff = std::fmin(eff, liquidEfficiency(b, d, delta));
    b.efficiency = eff;
    if (eff > 0) {
        // AttributeCrafter.getProgressIncrease * efficiencyMultiplier()
        float mul = d.attribute >= 0 ? d.baseEfficiency + std::fmin(d.maxBoost, d.boostScale * b.attrsum) : 1.f;
        b.progress += 1.f / d.craftTime * eff * mul * delta;
        b.warmup = approach(b.warmup, 1.f, d.warmupSpeed * delta);
        consumeLiquid(g, b, d, eff, delta);
        if (d.outputLiquid >= 0) {
            // handleLiquid(outputLiquid, min(amount * edelta, capacity - stored))
            if (b.outLiquid != d.outputLiquid) { b.outLiquid = d.outputLiquid; b.outAmount = 0; }
            float add = std::fmin(d.outputLiquidAmount * eff * delta, d.liquidCapacity - b.outAmount);
            b.outAmount += add;
            g.liquidProduced += add;
        }
    } else {
        b.warmup = approach(b.warmup, 0.f, d.warmupSpeed * delta);
    }
    b.totalProgress += b.warmup * delta;
    if (b.progress >= 1.f) {
        for (int i = 0; i < d.nconsumes; i++) b.items.remove(d.consumes[i].item, d.consumes[i].amount);
        if (d.output.item >= 0)
            for (int i = 0; i < d.output.amount; i++) g.offload(b, d.output.item);
        b.progress = std::fmod(b.progress, 1.f);
        g.addEffect(b.tx * tilesize + 4, b.ty * tilesize + 4, 0x7f7f7f, 6, 20, 0);
    }
    if (d.output.item >= 0 && timer(b.dumpTimer, dumpTime, delta)) g.dump(b, d.output.item);
    if (d.outputLiquid >= 0) g.dumpLiquid(b, d.outputLiquid, 2.f, true);
}

// Separator.updateTile: weighted random result every craftTime of efficient time
static void updateSeparator(Game& g, Building& b, float delta) {
    const BlockDef& d = b.def();
    float eff = d.powerUse > 0 ? b.powerStatus : 1.f;
    eff = std::fmin(eff, liquidEfficiency(b, d, delta));
    b.efficiency = eff;
    b.totalProgress += b.warmup * delta;
    if (eff > 0) {
        // AttributeCrafter.getProgressIncrease * efficiencyMultiplier()
        float mul = d.attribute >= 0 ? d.baseEfficiency + std::fmin(d.maxBoost, d.boostScale * b.attrsum) : 1.f;
        b.progress += 1.f / d.craftTime * eff * mul * delta;
        b.warmup = lerp(b.warmup, 1.f, std::fmin(1.f, 0.02f * delta));
        consumeLiquid(g, b, d, eff, delta);
    } else {
        b.warmup = lerp(b.warmup, 0.f, std::fmin(1.f, 0.02f * delta));
    }
    if (b.progress >= 1.f) {
        b.progress = std::fmod(b.progress, 1.f);
        int sum = 0;
        for (int i = 0; i < d.nresults; i++) sum += d.results[i].amount;
        int pick = sum > 0 ? (int)(randf() * sum) : 0, count = 0, item = -1;
        for (int i = 0; i < d.nresults; i++) {
            if (pick >= count && pick < count + d.results[i].amount) { item = d.results[i].item; break; }
            count += d.results[i].amount;
        }
        if (item >= 0 && b.items.amount[item] < d.itemCapacity) g.offload(b, item);
    }
    if (timer(b.dumpTimer, dumpTime, delta)) g.dump(b, -1);
}

// NuclearReactor.updateTile
static void updateReactor(Game& g, Building& b, float delta) {
    const BlockDef& d = b.def();
    int fuelItem = d.nconsumes > 0 ? d.consumes[0].item : (int)I_thorium;
    int fuel = b.items.amount[fuelItem];
    float fullness = (float)fuel / d.itemCapacity;
    b.productionEfficiency = fullness;
    if (fuel > 0) {
        b.heat += fullness * d.heating * std::fmin(delta, 4.f);
        b.generateTime += delta;  // timerFuel
        if (b.generateTime >= d.itemDuration) { b.generateTime = 0; b.items.remove(fuelItem, 1); }
    } else {
        b.productionEfficiency = 0;
    }
    if (b.heat > 0 && b.liquid >= 0) {
        // coolant: maxUsed = min(stored, heat / coolantPower)
        float maxUsed = std::fmin(b.liquidAmount, b.heat / d.coolantPower);
        b.heat -= maxUsed * d.coolantPower;
        b.liquidAmount -= maxUsed;
        g.liquidConsumed += maxUsed;
    }
    b.heat = std::clamp(b.heat, 0.f, 1.f);
    if (b.heat >= 0.999f) {
        g.message("reactor");  // Trigger.thoriumReactorOverheat
        g.explode(b);
    }
}

void Game::explode(Building& b) {
    const BlockDef& d = b.def();
    // NuclearReactor.shouldExplode: fuel >= 5 or heat >= 0.5; Damage.damage with linear falloff
    bool boom = d.explosionDamage > 0 && (d.type != BType::Reactor ||
                (d.nconsumes > 0 && b.items.amount[d.consumes[0].item] >= 5) || b.heat >= 0.5f);
    float cx = b.tx * tilesize + (d.size % 2 == 0 ? tilesize / 2 : 0), cy = b.ty * tilesize + (d.size % 2 == 0 ? tilesize / 2 : 0);
    int32_t self = b.id;
    removeBuilding(self, true);
    if (!boom) return;
    float radius = d.explosionRadius * tilesize;
    addEffect(cx, cy, 0xff795eu, radius, 60, 1);
    int r = (int)d.explosionRadius + 1, tx = (int)(cx / tilesize), ty = (int)(cy / tilesize);
    for (int y = ty - r; y <= ty + r; y++)
        for (int x = tx - r; x <= tx + r; x++) {
            int bi = buildIndexAt(x, y);
            if (bi < 0) continue;
            Building& o = builds[bi];
            if (o.tx != x || o.ty != y) continue;  // once per building
            float dx = x * tilesize - cx, dy = y * tilesize - cy, dist = std::sqrt(dx * dx + dy * dy);
            if (dist > radius) continue;
            damageBuilding(bi, d.explosionDamage * lerp(1.f - dist / radius, 1.f, 0.4f));
        }
    for (size_t i = 0; i < units.size(); i++) {
        Unit& u = units[i];
        if (!u.alive) continue;
        float dx = u.x - cx, dy = u.y - cy, dist = std::sqrt(dx * dx + dy * dy);
        if (dist <= radius) damageUnit((int32_t)i, d.explosionDamage * lerp(1.f - dist / radius, 1.f, 0.4f));
    }
}

static void updateGenerator(Game& g, Building& b, float delta) {
    // ConsumeGenerator + ConsumeItemFlammable (+ ConsumeLiquid for the steam generator)
    const BlockDef& d = b.def();
    int fuel = -1; float best = -1;
    if (d.nconsumes > 0) {  // consumeItem(...): explicit fuel, efficiencyMultiplier 1 (differential generator)
        if (b.items.has(d.consumes[0].item)) { fuel = d.consumes[0].item; best = 1.f; }
    } else {
        for (int i = 0; i < ITEM_COUNT; i++)
            if (b.items.has(i) && kItems[i].flammability >= 0.2f && kItems[i].flammability > best) { best = kItems[i].flammability; fuel = i; }
    }
    float eff = fuel >= 0 ? 1.f : 0.f;
    float mult = fuel >= 0 ? (d.nconsumes > 0 ? 1.f : kItems[fuel].flammability) : 0.f;
    if (d.consumeLiquid >= 0) {
        // ConsumeLiquid.efficiency: min(stored / (amount * delta), 1), computed with efficiency = 1
        float have = b.liquid == d.consumeLiquid ? b.liquidAmount : 0.f;
        eff = std::fmin(eff, std::fmin(have / (d.consumeLiquidAmount * delta), 1.f));
    }
    b.efficiency = eff;
    bool valid = eff > 0;
    b.warmup = approach(b.warmup, valid ? 1.f : 0.f, 0.05f * delta);
    b.productionEfficiency = eff * mult;
    if (valid && d.consumeLiquid >= 0) {
        // ConsumeLiquid.update: remove amount * edelta
        float used = std::fmin(b.liquidAmount, d.consumeLiquidAmount * eff * delta);
        b.liquidAmount -= used;
        g.liquidConsumed += used;
        if (b.liquidAmount <= 0) { b.liquidAmount = 0; }
    }
    b.totalProgress += b.warmup * delta;  // turbine rotation (totalTime)
    if (valid && b.generateTime <= 0.f) {
        b.items.remove(fuel, 1);
        b.generateTime = 1.f;
    }
    b.generateTime -= delta / d.itemDuration;
    if (b.generateTime < 0) b.generateTime = 0;
}

// ---------------------------------------------------------------- liquids
static const int ld4x[4] = {1, 0, -1, 0};
static const int ld4y[4] = {0, 1, 0, -1};

// Tile.absoluteRelativeTo(cx, cy): direction from `from` toward a tile, also at a distance
static int absoluteRelativeTo(const Building& from, int cx, int cy) {
    int x = from.tx, y = from.ty;
    if (from.def().size % 2 == 1) {
        if (std::abs(x - cx) > std::abs(y - cy)) {
            if (x <= cx - 1) return 0;
            if (x >= cx + 1) return 2;
        } else {
            if (y <= cy - 1) return 1;
            if (y >= cy + 1) return 3;
        }
        return -1;
    }
    // even sizes: compare in world units with the block offset (+half tile)
    float fx = x * 2 + 1, fy = y * 2 + 1, tx = cx * 2.f, ty = cy * 2.f;
    if (std::fabs(fx - tx) > std::fabs(fy - ty)) {
        if (fx <= tx - 1) return 0;
        if (fx >= tx + 1) return 2;
    } else {
        if (fy <= ty - 1) return 1;
        if (fy >= ty + 1) return 3;
    }
    return -1;
}

bool Game::acceptLiquid(const Building& b, const Building& source, int liquid) const {
    const BlockDef& d = b.def();
    if (b.constructing || !d.hasLiquids || b.team != source.team) return false;
    bool sameOrEmpty = b.liquid == liquid || b.liquidAmount < 0.2f;  // liquids.current() == liquid || currentAmount() < 0.2
    switch (d.type) {
        case BType::Conduit: {
            // ...and not from the tile it flows into
            // Conduit: (source.relativeTo(tile.x, tile.y) + 2) % 4 != rotation (Tile.absoluteRelativeTo)
            bool ok = sameOrEmpty && (&source == &b || (absoluteRelativeTo(source, b.tx, b.ty) + 2) % 4 != b.rotation);
            if (ok && (d.variant & 1)) {
                // ArmoredConduit: conduits, junctions, from behind, or a source that is not adjacent
                BType st = source.def().type;
                bool adjacent = std::find(source.proximity.begin(), source.proximity.end(), b.id) != source.proximity.end();
                ok = st == BType::Conduit || st == BType::LiquidJunction || absoluteRelativeTo(source, b.tx, b.ty) == b.rotation || !adjacent;
            }
            return ok;
        }
        case BType::LiquidJunction:
            return false;
        case BType::LiquidBridge: {
            if (!sameOrEmpty) return false;
            if (b.link >= 0) {  // ItemBridge.checkAccept: anything but the linked side
                const Building* o = const_cast<Game*>(this)->buildAt(b.link % width, b.link / width);
                if (o) return relativeTo(b, *o) != relativeTo(b, source);
            }
            return source.block == b.block && source.link == b.ty * width + b.tx;
        }
        case BType::LiquidRouter:
            return sameOrEmpty;
        default:
            if (d.coolantAmount > 0) {  // ConsumeCoolant filter: coolant, liquid, temperature <= 0.5, flammability < 0.1
                const LiquidDef& l = kLiquids[liquid];
                return sameOrEmpty && l.coolant && l.temperature <= 0.5f && l.flammability < 0.1f;
            }
            return d.consumeLiquid == liquid;  // Building.acceptLiquid: consumesLiquid(liquid)
    }
}

void Game::handleLiquid(Building& b, int liquid, float amount) {
    if (b.liquid != liquid) {
        // single-liquid module: an accepted different liquid replaces a near-empty one (< 0.2)
        if (b.liquidAmount > 0) liquidLeaked += b.liquidAmount;
        b.liquid = (int16_t)liquid; b.liquidAmount = 0;
    }
    b.liquidAmount += amount;
}

// LiquidJunction.getLiquidDestination: pass straight through, or stay (junctions hold nothing)
Building* Game::liquidDestination(Building* via, const Building& source, int liquid) {
    const Building* src = &source;
    for (int guard = 0; via && via->def().type == BType::LiquidJunction && guard < 64; guard++) {
        int dir = relativeTo(*src, *via);
        if (dir < 0) return via;
        Building* next = buildAt(via->tx + ld4x[dir], via->ty + ld4y[dir]);
        if (!next || (!acceptLiquid(*next, *via, liquid) && next->def().type != BType::LiquidJunction)) return via;
        src = via; via = next;
    }
    return via;
}

// Building.moveLiquid
float Game::moveLiquid(Building& b, Building* next, int liquid) {
    if (next) next = liquidDestination(next, b, liquid);
    if (!next || b.liquid != liquid) return 0;
    const BlockDef& d = b.def();
    const BlockDef& nd = next->def();
    if (next->team != b.team || !nd.hasLiquids || b.liquidAmount <= 0) return 0;
    float nextAmount = next->liquid == liquid ? next->liquidAmount : 0.f;
    float ofract = nextAmount / nd.liquidCapacity;
    float fract = b.liquidAmount / d.liquidCapacity * d.liquidPressure;
    float flow = std::fmin(std::clamp(fract - ofract, 0.f, 1.f) * d.liquidCapacity, b.liquidAmount);
    flow = std::fmin(flow, nd.liquidCapacity - nextAmount);
    if (flow > 0 && ofract <= fract && acceptLiquid(*next, b, liquid)) {
        handleLiquid(*next, liquid, flow);
        b.liquidAmount -= flow;
        return flow;
    }
    return 0;
}

// Building.dumpLiquid(liquid, scaling)
void Game::dumpLiquid(Building& b, int liquid, float scaling, bool outputSlot) {
    // outputSlot: the crafter's produced liquid (a building of v146 keeps one amount per liquid)
    int16_t& curLiquid = outputSlot ? b.outLiquid : b.liquid;
    float& amountRef = outputSlot ? b.outAmount : b.liquidAmount;
    if (curLiquid != liquid || amountRef <= 0.0001f) return;
    int n = (int)b.proximity.size();
    int dmp = b.cdump;
    for (int i = 0; i < n; i++) {
        b.cdump = (b.cdump + 1) % n;
        Building* dest = liquidDestination(&builds[b.proximity[(i + dmp) % n]], b, liquid);
        Building& other = *dest;
        const BlockDef& od = other.def();
        if (!od.hasLiquids || other.team != b.team || other.def().type == BType::LiquidJunction) continue;
        float otherAmount = other.liquid == liquid ? other.liquidAmount : 0.f;
        float ofract = otherAmount / od.liquidCapacity;
        float fract = amountRef / b.def().liquidCapacity;
        if (ofract < fract) {
            // transferLiquid
            float amount = (fract - ofract) * b.def().liquidCapacity / scaling;
            float flow = std::fmin(od.liquidCapacity - otherAmount, amount);
            flow = std::fmin(flow, amountRef);
            if (flow > 0 && acceptLiquid(other, b, liquid)) {
                handleLiquid(other, liquid, flow);
                amountRef -= flow;
            }
        }
    }
}

// Building.moveLiquidForward(leaks = true for conduits)
void Game::moveLiquidForward(Building& b) {
    int nx = b.tx + ld4x[b.rotation], ny = b.ty + ld4y[b.rotation];
    Tile* t = tile(nx, ny);
    if (!t) return;
    if (t->build >= 0) { moveLiquid(b, &builds[t->build], b.liquid); return; }
    bool solidTile = t->env && kBlocks[t->env].type == BType::StaticWall;
    if (!solidTile && !(b.def().variant & 2)) {  // ArmoredConduit: leaks = false
        // Puddles.deposit: puddles are not ported, the leaked amount is lost
        float leak = b.liquidAmount / 1.5f;
        b.liquidAmount -= leak;
        liquidLeaked += leak;
    }
}

static void updateLiquidBlock(Game& g, Building& b, float delta) {
    const BlockDef& d = b.def();
    b.smoothLiquid = lerp(b.smoothLiquid, d.liquidCapacity > 0 ? b.liquidAmount / d.liquidCapacity : 0.f, std::fmin(1.f, 0.05f * delta));
    switch (d.type) {
        case BType::Pump:
            // Pump.updateTile: shouldConsume (not full) -> efficiency; pump amount * pumpAmount * edelta
            if (b.pumpDrop >= 0 && (b.liquid == b.pumpDrop || b.liquid < 0 || b.liquidAmount < 0.2f)) {
                if (b.liquid != b.pumpDrop) { b.liquid = b.pumpDrop; b.liquidAmount = 0; }
                bool should = b.liquidAmount < d.liquidCapacity - 0.01f;
                float eff = d.powerUse > 0 ? b.powerStatus : 1.f;  // rotary / impulse pumps: consumePower
                float maxPump = should ? std::fmin(d.liquidCapacity - b.liquidAmount, b.pumpTiles * d.pumpAmount * eff * delta) : 0.f;
                b.liquidAmount += maxPump;
                g.liquidPumped += maxPump;
                b.warmup = approach(b.warmup, maxPump > 0.001f ? 1.f : 0.f, 0.019f * delta);
                g.dumpLiquid(b, b.pumpDrop);
            }
            break;
        case BType::Conduit:
            if (b.liquidAmount > 0.0001f) g.moveLiquidForward(b);
            break;
        case BType::LiquidRouter:
            if (b.liquidAmount > 0.0001f) g.dumpLiquid(b, b.liquid);
            break;
        default:
            break;
    }
}

// StackConveyorBuild.updateTile (outputRouter = true, recharge = 2, no power)
static void updateStackConveyor(Game& g, Building& b, float delta) {
    const BlockDef& d = b.def();
    static const int dx[4] = {1, 0, -1, 0}, dy[4] = {0, 1, 0, -1};
    float eff = b.efficiency;
    if (b.progress > 0) b.progress = std::clamp(b.progress - d.speed * eff * delta, 0.f, 2.f);
    if (b.link == -1 || b.progress > 0) return;
    if (b.lastItem < 0 || !b.items.has(b.lastItem)) b.lastItem = (int16_t)b.items.first();
    if (b.stackState == 2) {  // unload: dump until nothing accepts
        while (b.lastItem >= 0 && g.dump(b, b.lastItem)) {
            if (b.items.total == 0) { b.link = -1; b.lastItem = -1; }  // poofOut
            else if (!b.items.has(b.lastItem)) b.lastItem = (int16_t)b.items.first();
        }
    } else if (b.stackState != 1 || b.items.total >= d.itemCapacity) {
        Building* e = g.buildAt(b.tx + dx[b.rotation], b.ty + dy[b.rotation]);
        if (e && e->def().type == BType::StackConveyor && e->team == b.team && !e->constructing && e->link == -1) {
            for (int i = 0; i < ITEM_COUNT; i++) if (b.items.amount[i]) e->items.add(i, b.items.amount[i]);
            e->lastItem = b.lastItem;
            e->link = b.ty * g.width + b.tx;
            b.link = -1;
            b.items = ItemModule{};
            b.progress = 2.f;   // recharge
            e->progress = 1.f;
        }
    }
}

static int peekAmmo(const Building& b) { return b.ammo.empty() ? -1 : b.ammo.back().item; }

// Turret.peekAmmo: ItemTurret top ammo entry, PowerTurret.shootType
static const BulletDef* peekBullet(const Building& b) {
    const BlockDef& d = b.def();
    if (d.type == BType::PowerTurret) return d.nammo ? &d.ammo[0].bullet : nullptr;
    int a = peekAmmo(b);
    for (int i = 0; i < d.nammo; i++) if (d.ammo[i].item == a) return &d.ammo[i].bullet;
    return nullptr;
}
static bool turretHasAmmo(const Building& b) { return b.def().type == BType::PowerTurret || !b.ammo.empty(); }
static void useAmmo(Building& b) {  // ItemTurret.useAmmo (ammoPerShot 1); PowerTurret: free
    if (b.def().type != BType::ItemTurret || b.ammo.empty()) return;
    AmmoEntry& e = b.ammo.back();
    e.amount -= 1; b.totalAmmo -= 1;
    if (e.amount <= 0) b.ammo.pop_back();
}

// Turret.bullet
static void turretBullet(Game& g, Building& b, int32_t idx, const BulletDef& bd) {
    const BlockDef& d = b.def();
    if (!d.consumeAmmoOnce && !turretHasAmmo(b)) return;
    float x = b.tx * tilesize + (d.size % 2 == 0 ? tilesize / 2 : 0);
    float y = b.ty * tilesize + (d.size % 2 == 0 ? tilesize / 2 : 0);
    float ang = b.turretRotation + (randf() * 2 - 1) * d.inaccuracy;
    float rad = b.turretRotation * 0.0174533f;
    float sx = x + std::cos(rad) * (d.size * tilesize / 2.f);
    float sy = y + std::sin(rad) * (d.size * tilesize / 2.f);
    g.createBullet(bd, b.team, sx, sy, ang, -1 - idx, b.aimX, b.aimY);
    b.recoil = 1;
    if (!d.consumeAmmoOnce) useAmmo(b);
}

static void updateTurret(Game& g, Building& b, int32_t idx, float delta) {
    const BlockDef& d = b.def();
    float x = b.tx * tilesize + (d.size % 2 == 0 ? tilesize / 2 : 0);
    float y = b.ty * tilesize + (d.size % 2 == 0 ? tilesize / 2 : 0);
    float eff = d.type == BType::PowerTurret ? b.powerStatus : 1.f;  // baseReloadSpeed() = efficiency
    b.recoil = approach(b.recoil, 0, delta / d.reload);
    // validateTarget
    if (b.targetUnit >= 0) {
        Unit& u = g.units[b.targetUnit];
        float dx = u.x - x, dy = u.y - y;
        if (!u.alive || u.team == b.team || dx * dx + dy * dy > (d.range + u.def().hitSize / 2) * (d.range + u.def().hitSize / 2)) b.targetUnit = -1;
    }
    if (b.targetBuild >= 0 && (!g.builds[b.targetBuild].alive || g.builds[b.targetBuild].team == b.team)) b.targetBuild = -1;
    if (timer(b.targetTimer, 20.f, delta) || (b.targetUnit < 0 && b.targetBuild < 0 && b.targetTimer == 0)) {
        // Units.bestTarget: closest enemy unit matching air/ground filters
        float bestD = 1e30f; int best = -1;
        for (size_t i = 0; i < g.units.size(); i++) {
            Unit& u = g.units[i];
            if (!u.alive || u.team == b.team || u.team == TeamDerelict) continue;
            bool fly = u.def().flying;
            if ((fly && !d.targetAir) || (!fly && !d.targetGround)) continue;
            float r = d.range + u.def().hitSize / 2;
            float dx = u.x - x, dy = u.y - y, d2 = dx * dx + dy * dy;
            if (d2 <= r * r && d2 < bestD) { bestD = d2; best = (int)i; }
        }
        b.targetUnit = best;
        b.targetBuild = -1;
    }
    // ShootPattern: queued bullets (shotDelay / firstShotDelay, Time.run)
    if (b.queued > 0) {
        b.shotTimer -= delta;
        while (b.queued > 0 && b.shotTimer <= 0) {
            const BulletDef* bd = peekBullet(b);
            b.queued--;
            if (bd) turretBullet(g, b, idx, *bd);
            b.shotTimer += d.shotDelay;
        }
    }
    bool has = turretHasAmmo(b);
    const BulletDef* cur = has ? peekBullet(b) : nullptr;
    // Turret.updateReload
    if (has && b.reloadCounter < d.reload) {
        b.reloadCounter += delta * (cur ? cur->reloadMultiplier : 1.f) * eff;
        b.reloadCounter = std::fmin(b.reloadCounter, d.reload);
    }
    // ReloadTurret.updateCooling: coolant.amount * efficiency * edelta * heatCapacity * coolantMultiplier
    if (d.coolantAmount > 0 && b.reloadCounter < d.reload && eff > 0 && b.liquid >= 0 && b.liquidAmount > 0) {
        float ed = eff * delta;
        float ce = std::fmin(b.liquidAmount / (d.coolantAmount * ed), 1.f);
        float cap = kLiquids[b.liquid].heatCapacity;
        b.liquidAmount = std::fmax(0.f, b.liquidAmount - d.coolantAmount * ed);
        g.liquidConsumed += std::fmin(d.coolantAmount * ed, d.coolantAmount * ed * ce);
        b.reloadCounter += d.coolantAmount * ce * ed * cap * d.coolantMultiplier;
    }
    if (b.targetUnit < 0) return;
    Unit& t = g.units[b.targetUnit];
    b.aimX = t.x; b.aimY = t.y;
    bool charging = b.queued > 0 && d.firstShotDelay > 0;
    float targetRot = angleDeg(t.x - x, t.y - y);
    if (!charging) b.turretRotation = moveToward(b.turretRotation, targetRot, d.rotateSpeed * delta);  // moveWhileCharging = false
    if (angleDist(b.turretRotation, targetRot) < d.shootCone && has && b.reloadCounter >= d.reload && !charging && cur) {
        // Turret.shoot
        if (d.firstShotDelay > 0) g.addEffect(x, y, 0xa9d8ff, d.size * 4.f, d.firstShotDelay, 7);  // chargeEffect
        b.queued = std::max(1, d.shots);
        b.shotTimer = d.firstShotDelay;
        while (b.queued > 0 && b.shotTimer <= 0) {
            b.queued--;
            turretBullet(g, b, idx, *cur);
            b.shotTimer += d.shotDelay;
        }
        if (d.consumeAmmoOnce) useAmmo(b);
        b.reloadCounter = std::fmod(b.reloadCounter, d.reload);
    }
}

static bool factorySupplied(const Building& b) {
    if (!b.factorySelected || b.payloadReady) return false;
    const BlockDef::UnitPlan& p = factoryPlan(b);
    for (int i = 0; i < p.nreq; i++)
        if (!b.items.has(p.req[i].item, p.req[i].amount)) return false;
    return true;
}

static int unitCap(Game& g, uint8_t team) {
    int capacity = 0;
    for (const Building& core : g.builds)
        if (core.alive && !core.constructing && core.team == team) capacity += core.def().unitCapModifier;
    return capacity;
}

// Reconstructor.upgrade(type), -1 when the block does not upgrade it
static int16_t upgradeOf(const BlockDef& d, int type) {
    for (int i = 0; i < d.nupgrades; i++) if (d.upgrades[i][0] == type) return d.upgrades[i][1];
    return -1;
}

// UnitFactory / Reconstructor dumpPayload: hand the unit to a reconstructor in front
// (Reconstructor.acceptPayload: empty, not from its own front, upgradable), else spawn it.
bool Game::deployUnit(Building& b, int16_t type) {
    const BlockDef& d = b.def();
    int step = d.size / 2 + 1;
    int x = b.tx + d4x[b.rotation] * step, y = b.ty + d4y[b.rotation] * step;
    Building* r = buildAt(x, y);
    if (r && r->team == b.team && !r->constructing && r->def().type == BType::Reconstructor) {
        if (r->payloadUnit >= 0 || relativeTo(*r, b) == r->rotation || upgradeOf(r->def(), type) < 0) return false;
        r->payloadUnit = type; r->payloadReady = false; r->progress = 0;
        return true;
    }
    if (solid(x, y) || (!kUnits[type].flying && isDeep(x, y))) return false;
    int deployed = 0;
    for (const Unit& u : units)
        if (u.alive && u.team == b.team && u.type == type) deployed++;
    if (deployed >= unitCap(*this, b.team)) return false;
    int id = spawnUnit(type, b.team, x * tilesize, y * tilesize);
    if (id < 0) return false;
    units[id].rotation = 90.f * b.rotation;
    units[id].rallyTile = b.rallyTile;
    return true;
}

void Game::updateFactory(Building& b, float delta) {
    const BlockDef::UnitPlan& p = factoryPlan(b);
    if (!b.payloadReady) {
        if (!factorySupplied(b) || b.powerStatus <= 0.f) return;
        b.progress += delta * b.powerStatus;
        if (b.progress < p.time) return;
        for (int i = 0; i < p.nreq; i++) b.items.remove(p.req[i].item, p.req[i].amount);
        b.progress = 0;
        b.payloadReady = true;
        b.dumpTimer = 0;
    }
    // Keep the finished payload if the exit is blocked or a unit cap is reached.
    // Retry twice a second so a full factory does not scan the base every tick.
    b.dumpTimer -= delta;
    if (b.dumpTimer > 0) return;
    b.dumpTimer = 30;
    if (deployUnit(b, p.unit)) b.payloadReady = false;
}

// Reconstructor.updateTile: upgrade the payload in constructTime (efficiency scaled), consuming the items
void Game::updateReconstructor(Building& b, float delta) {
    const BlockDef& d = b.def();
    if (b.payloadUnit < 0) return;
    if (!b.payloadReady) {
        bool items = true;
        for (int i = 0; i < d.nconsumes; i++) if (!b.items.has(d.consumes[i].item, d.consumes[i].amount)) items = false;
        if (upgradeOf(d, b.payloadUnit) < 0) { b.payloadReady = true; return; }
        if (!items || b.powerStatus <= 0.f) return;
        b.progress += delta * b.powerStatus;
        if (b.progress < d.constructTime) return;
        for (int i = 0; i < d.nconsumes; i++) b.items.remove(d.consumes[i].item, d.consumes[i].amount);
        b.payloadUnit = upgradeOf(d, b.payloadUnit);
        b.progress = 0;
        b.payloadReady = true;
        b.dumpTimer = 0;
    }
    b.dumpTimer -= delta;
    if (b.dumpTimer > 0) return;
    b.dumpTimer = 30;
    if (deployUnit(b, b.payloadUnit)) { b.payloadUnit = -1; b.payloadReady = false; }
}

void Game::updateBuilding(int32_t idx, float delta) {
    Building& b = builds[idx];
    if (!b.alive || b.constructing) return;
    // Building.update: overdrive timeScale, delta() = Time.delta * timeScale
    if (b.timeScaleDuration > 0) {
        b.timeScaleDuration -= delta;
        if (b.timeScaleDuration <= 0) b.timeScale = 1;
    }
    delta *= b.timeScale;
    switch (b.def().type) {
        case BType::Conveyor: updateConveyor(*this, b, delta); break;
        case BType::StackConveyor: updateStackConveyor(*this, b, delta); break;
        case BType::Junction: updateJunction(*this, b, delta); break;
        case BType::Router: updateRouter(*this, b, delta); break;
        case BType::Bridge: updateBridge(*this, b, delta); break;
        case BType::UnitFactory: updateFactory(b, delta); break;
        case BType::Reconstructor: updateReconstructor(b, delta); break;
        case BType::Drill: updateDrill(*this, b, delta); break;
        case BType::Crafter: updateCrafter(*this, b, delta); break;
        case BType::Separator: updateSeparator(*this, b, delta); break;
        case BType::Reactor: updateReactor(*this, b, delta); break;
        case BType::ConsumeGen: updateGenerator(*this, b, delta); break;
        case BType::ItemTurret: case BType::PowerTurret: updateTurret(*this, b, idx, delta); break;
        case BType::TractorBeam: case BType::PointDefense: case BType::MendProjector:
        case BType::OverdriveProjector: case BType::ForceProjector: updateDefense(b, idx, delta); break;
        case BType::Pump: case BType::Conduit: case BType::LiquidRouter:
            updateLiquidBlock(*this, b, delta);
            break;
        case BType::Unloader: updateUnloader(*this, b, delta); break;
        case BType::LiquidBridge: updateLiquidBridge(*this, b, delta); break;
        case BType::Solar:
            // SolarGenerator.updateTile: solarMultiplier * (lighting ? 1 - ambientLight.a : 1);
            // the ported sectors have no lighting rule, so efficiency is 1
            b.productionEfficiency = 1.f;
            break;
        default: break;
    }
}

// ---------------------------------------------------------------- power
// PowerNode.getNodeLinks / laser range check (overlaps with the other building)
static bool inLaserRange(Game& g, const Building& node, const Building& other) {
    float r = node.def().laserRange * tilesize;
    float ox = other.tx * tilesize, oy = other.ty * tilesize;
    float nx = node.tx * tilesize, ny = node.ty * tilesize;
    float half = other.def().size * tilesize / 2.f;
    float dx = std::fmax(std::fabs(ox - nx) - half, 0.f), dy = std::fmax(std::fabs(oy - ny) - half, 0.f);
    (void)g;
    return dx * dx + dy * dy <= r * r;
}

void Game::autoLinkPower(int32_t idx) {
    Building& b = builds[idx];
    if (!usesPower(b.def())) return;
    rebuildPowerGraphs();
    if (b.def().type == BType::PowerNode) {
        // PowerNode.placed(): link to other power buildings in range, nearest first
        std::vector<std::pair<float, int32_t>> cand;
        for (size_t i = 0; i < builds.size(); i++) {
            Building& o = builds[i];
            if ((int32_t)i == idx || !o.alive || o.team != b.team || !usesPower(o.def())) continue;
            if (!inLaserRange(*this, b, o)) continue;
            if (std::find(b.proximity.begin(), b.proximity.end(), (int32_t)i) != b.proximity.end()) continue;
            float dx = (float)(o.tx - b.tx), dy = (float)(o.ty - b.ty);
            cand.push_back({dx * dx + dy * dy, (int32_t)i});
        }
        std::sort(cand.begin(), cand.end());
        std::vector<int32_t> graphsLinked;
        for (auto& c : cand) {
            if ((int)b.links.size() >= b.def().maxNodes) break;
            Building& o = builds[c.second];
            int gid = o.graph;
            if (gid >= 0 && (gid == b.graph || std::find(graphsLinked.begin(), graphsLinked.end(), gid) != graphsLinked.end())) continue;
            if (o.def().type == BType::PowerNode && (int)o.links.size() >= o.def().maxNodes) continue;
            b.links.push_back(c.second);
            if (o.def().type == BType::PowerNode) o.links.push_back(idx);
            graphsLinked.push_back(gid);
        }
    } else {
        // PowerNode.getNodeLinks: nearby nodes with free slots link the new building
        for (size_t i = 0; i < builds.size(); i++) {
            Building& o = builds[i];
            if (!o.alive || o.team != b.team || o.def().type != BType::PowerNode) continue;
            if ((int)o.links.size() >= o.def().maxNodes || !inLaserRange(*this, o, b)) continue;
            if (o.graph >= 0 && o.graph == b.graph) continue;
            o.links.push_back(idx);
            rebuildPowerGraphs();
            break;
        }
    }
    powerGraphsDirty = true;
}

void Game::rebuildPowerGraphs() {
    for (auto& b : builds) b.graph = -1;
    int gid = 0;
    std::vector<int32_t> stack;
    for (size_t i = 0; i < builds.size(); i++) {
        Building& s = builds[i];
        if (!s.alive || s.graph >= 0 || s.constructing || !usesPower(s.def())) continue;
        s.graph = gid;
        stack.clear(); stack.push_back((int32_t)i);
        while (!stack.empty()) {
            int32_t c = stack.back(); stack.pop_back();
            Building& b = builds[c];
            auto visit = [&](int32_t o) {
                Building& ob = builds[o];
                if (!ob.alive || ob.graph >= 0 || ob.constructing || ob.team != b.team || !usesPower(ob.def())) return;
                ob.graph = gid; stack.push_back(o);
            };
            for (int32_t o : b.links) visit(o);
            for (size_t k = 0; k < builds.size(); k++) {
                Building& ob = builds[k];
                if (ob.alive && std::find(ob.links.begin(), ob.links.end(), c) != ob.links.end()) visit((int32_t)k);
            }
            for (int32_t o : b.proximity) {
                const BlockDef& a = b.def(); const BlockDef& od = builds[o].def();
                // Building.getPowerConnections: consumer-consumer contact does not conduct
                bool aCons = a.powerUse > 0 && a.powerProduction <= 0 && a.powerBuffer <= 0;
                bool oCons = od.powerUse > 0 && od.powerProduction <= 0 && od.powerBuffer <= 0;
                if (aCons && oCons) continue;
                visit(o);
            }
        }
        gid++;
    }
    graphSatisfaction.assign(gid, 0.f);
    graphStats.assign(gid, GraphStats{});
    powerGraphsDirty = false;
}

void Game::updatePower(float delta) {
    if (powerGraphsDirty) rebuildPowerGraphs();
    int n = (int)graphSatisfaction.size();
    if (!n) return;
    // reused buffers: no allocation per frame once the graph count is stable
    static std::vector<float> produced, needed, stored, capacity, batteryDelta;
    produced.assign(n, 0); needed.assign(n, 0); stored.assign(n, 0); capacity.assign(n, 0);
    for (auto& b : builds) {
        if (!b.alive || b.graph < 0 || b.constructing) continue;
        const BlockDef& d = b.def();
        if (d.powerProduction > 0) produced[b.graph] += d.powerProduction * b.productionEfficiency * delta;
        if (d.powerUse > 0) {
            bool should = true;
            if (d.type == BType::UnitFactory) should = factorySupplied(b);
            if (d.type == BType::Reconstructor) should = b.payloadUnit >= 0 && !b.payloadReady;
            if (d.type == BType::Pump) should = b.liquidAmount < d.liquidCapacity - 0.01f;  // Pump.shouldConsume
            if (d.type == BType::Drill) should = b.dominantItems > 0 && b.items.total < d.itemCapacity;
            if (d.type == BType::Separator) should = b.liquid == d.consumeLiquid && b.liquidAmount > 0.0001f;
            if (d.type == BType::Crafter) {
                should = d.output.item < 0 || b.items.amount[d.output.item] + d.output.amount <= d.itemCapacity;
                for (int i = 0; i < d.nconsumes; i++) if (!b.items.has(d.consumes[i].item, d.consumes[i].amount)) should = false;
            }
            if (should) needed[b.graph] += d.powerUse * delta;
        }
        if (d.powerBuffer > 0) { stored[b.graph] += b.powerStored; capacity[b.graph] += d.powerBuffer; }
    }
    // PowerGraph.update: batteries cover deficits and absorb surplus
    batteryDelta.assign(n, 0);
    for (int g = 0; g < n; g++) {
        GraphStats& st = graphStats[g];
        st.produced = produced[g] / std::fmax(delta, 1e-6f); st.needed = needed[g] / std::fmax(delta, 1e-6f);
        st.stored = stored[g]; st.capacity = capacity[g];
        if (needed[g] > produced[g]) {
            float used = std::fmin(stored[g], needed[g] - produced[g]);
            produced[g] += used; batteryDelta[g] = -used;
        } else if (produced[g] > needed[g]) {
            float charge = std::fmin(capacity[g] - stored[g], produced[g] - needed[g]);
            batteryDelta[g] = charge;
        }
        graphSatisfaction[g] = needed[g] <= 0 ? 1.f : std::fmin(1.f, produced[g] / needed[g]);
        st.batteryDelta = batteryDelta[g] / std::fmax(delta, 1e-6f);
        st.satisfaction = graphSatisfaction[g];
    }
    // PowerDiode.updateTile: half of the relative battery difference flows from back to front
    for (auto& dio : builds) {
        if (!dio.alive || dio.constructing || dio.def().type != BType::Diode) continue;
        static const int ddx[4] = {1, 0, -1, 0}, ddy[4] = {0, 1, 0, -1};
        Building* front = buildAt(dio.tx + ddx[dio.rotation], dio.ty + ddy[dio.rotation]);
        Building* back = buildAt(dio.tx - ddx[dio.rotation], dio.ty - ddy[dio.rotation]);
        if (!front || !back || front->graph < 0 || back->graph < 0 || front->graph == back->graph) continue;
        if (front->team != dio.team || back->team != dio.team) continue;
        int bg = back->graph, fg = front->graph;
        if (capacity[bg] <= 0 || capacity[fg] <= 0) continue;
        float backStored = stored[bg] / capacity[bg], frontStored = stored[fg] / capacity[fg];
        if (backStored <= frontStored) continue;
        float amount = stored[bg] * (backStored - frontStored) / 2;
        amount = std::clamp(amount, 0.f, capacity[fg] * (1 - frontStored));
        // transferPower: take from the back batteries in proportion to their charge, give to the front ones by free space
        float takeFrac = stored[bg] > 0 ? amount / stored[bg] : 0, giveFree = capacity[fg] - stored[fg];
        for (auto& o : builds) {
            if (!o.alive || o.def().powerBuffer <= 0) continue;
            if (o.graph == bg) o.powerStored -= o.powerStored * takeFrac;
            else if (o.graph == fg && giveFree > 0) o.powerStored += amount * (o.def().powerBuffer - o.powerStored) / giveFree;
        }
        stored[bg] -= amount; stored[fg] += amount;
        dio.progress = backStored - frontStored;  // shown by the arrow
    }
    for (auto& st : graphStats) st.members = 0;
    for (auto& b : builds) if (b.alive && b.graph >= 0) graphStats[b.graph].members++;
    for (auto& b : builds) {
        if (!b.alive || b.graph < 0) continue;
        const BlockDef& d = b.def();
        b.powerStatus = graphSatisfaction[b.graph];
        if (d.powerBuffer > 0 && capacity[b.graph] > 0) {
            int g = b.graph;
            if (batteryDelta[g] < 0 && stored[g] > 0) b.powerStored += batteryDelta[g] * (b.powerStored / stored[g]);
            else if (batteryDelta[g] > 0) b.powerStored += batteryDelta[g] * ((d.powerBuffer - b.powerStored) / std::fmax(1e-6f, capacity[g] - stored[g]));
            b.powerStored = std::clamp(b.powerStored, 0.f, d.powerBuffer);
        }
    }
}

// ---------------------------------------------------------------- configuration
bool Game::powerLinkValid(const Building& node, const Building& other, bool checkMaxNodes) const {
    if (&node == &other || !other.alive || node.team != other.team || !usesPower(other.def())) return false;
    bool otherNode = other.def().type == BType::PowerNode;
    if (inLaserRange(const_cast<Game&>(*this), node, other) || (otherNode && inLaserRange(const_cast<Game&>(*this), other, node))) {
        if (checkMaxNodes && otherNode)
            return (int)other.links.size() < other.def().maxNodes ||
                   std::find(other.links.begin(), other.links.end(), node.id) != other.links.end();
        return true;
    }
    return false;
}

bool Game::togglePowerLink(int32_t ni, int32_t oi) {
    Building& n = builds[ni];
    Building& o = builds[oi];
    auto it = std::find(n.links.begin(), n.links.end(), oi);
    auto back = std::find(o.links.begin(), o.links.end(), ni);
    if (it != n.links.end() || back != o.links.end()) {  // PowerNode.configure: unlink
        if (it != n.links.end()) n.links.erase(it);
        if (back != o.links.end()) o.links.erase(back);
        powerGraphsDirty = true;
        return true;
    }
    if (!powerLinkValid(n, o, true) || (int)n.links.size() >= n.def().maxNodes) return false;
    n.links.push_back(oi);
    if (o.def().type == BType::PowerNode) o.links.push_back(ni);
    powerGraphsDirty = true;
    return true;
}

void Game::autoOrClearLinks(int32_t ni) {
    Building& n = builds[ni];
    if (!n.links.empty()) {
        std::vector<int32_t> ls = n.links;
        for (int32_t l : ls) togglePowerLink(ni, l);
        return;
    }
    for (int32_t o : potentialPowerLinks(n.block, n.tx, n.ty, n.team)) togglePowerLink(ni, o);
}

std::vector<int32_t> Game::potentialPowerLinks(int16_t block, int tx, int ty, uint8_t team) {
    // PowerNode.getPotentialLinks: nearest first, one link per distinct graph, skip touching buildings
    if (powerGraphsDirty) rebuildPowerGraphs();
    Building probe; probe.alive = true; probe.block = block; probe.tx = tx; probe.ty = ty; probe.team = team;
    int x0, y0, x1, y1;
    linkedTiles(block, tx, ty, x0, y0, x1, y1);
    std::vector<std::pair<float, int32_t>> cand;
    for (auto& o : builds) {
        if (!o.alive || o.team != team || o.constructing || !usesPower(o.def())) continue;
        if (o.tx == tx && o.ty == ty) continue;
        if (!inLaserRange(*this, probe, o)) continue;
        int ox0, oy0, ox1, oy1;
        linkedTiles(o.block, o.tx, o.ty, ox0, oy0, ox1, oy1);
        bool touching = ox0 <= x1 + 1 && ox1 >= x0 - 1 && oy0 <= y1 + 1 && oy1 >= y0 - 1 &&
                        !((ox0 > x1 || ox1 < x0) && (oy0 > y1 || oy1 < y0));
        if (touching) continue;  // adjacency already conducts
        if (o.def().type == BType::PowerNode && (int)o.links.size() >= o.def().maxNodes) continue;
        float dx = (float)(o.tx - tx), dy = (float)(o.ty - ty);
        cand.push_back({dx * dx + dy * dy, o.id});
    }
    std::sort(cand.begin(), cand.end());
    std::vector<int32_t> out, graphs;
    for (auto& c : cand) {
        if ((int)out.size() >= kBlocks[block].maxNodes) break;
        int g = builds[c.second].graph;
        if (g >= 0 && std::find(graphs.begin(), graphs.end(), g) != graphs.end()) continue;
        out.push_back(c.second);
        if (g >= 0) graphs.push_back(g);
    }
    return out;
}

bool Game::bridgeLinkValid(const Building& a, const Building& b) const {
    // ItemBridge.positionsValid: same axis, within range, both bridges of the same team
    // ItemBridge.linkValid: same block (item or liquid bridge), same team
    if (&a == &b || !b.alive || b.block != a.block || a.team != b.team) return false;
    int dx = b.tx - a.tx, dy = b.ty - a.ty;
    if ((dx != 0) == (dy != 0)) return false;
    return std::abs(dx + dy) <= (int)a.def().range;
}

bool Game::toggleBridgeLink(int32_t ai, int32_t bi) {
    Building& a = builds[ai];
    Building& b = builds[bi];
    int pos = b.ty * width + b.tx;
    if (a.link == pos) { a.link = -1; return true; }  // ItemBridge.configure: same target unlinks
    if (!bridgeLinkValid(a, b)) return false;
    if (b.link == a.ty * width + a.tx) b.link = -1;  // no two-way loop
    a.link = pos;
    return true;
}

StatusInfo Game::status(const Building& b) const {
    const BlockDef& d = b.def();
    StatusInfo s{Status::Active, Reason::None, -1, 0};
    if (b.constructing) return {Status::Constructing, Reason::None, -1, b.buildProgress};
    const GraphStats* gs = (b.graph >= 0 && b.graph < (int)graphStats.size()) ? &graphStats[b.graph] : nullptr;
    switch (d.type) {
        case BType::Reactor:
            if (b.items.amount[d.nconsumes > 0 ? d.consumes[0].item : (int)I_thorium] == 0) return {Status::NoInput, Reason::NoFuel, -1, 0};
            if (b.heat > 0.46f) return {Status::NoOutput, Reason::Overheat, -1, b.heat};  // flashThreshold
            return {Status::Active, Reason::None, -1, b.heat};
        case BType::Separator:
            if (d.consumeLiquid >= 0 && (b.liquid != d.consumeLiquid || b.liquidAmount < d.consumeLiquidAmount))
                return {Status::NoInput, Reason::MissingLiquid, d.consumeLiquid, 0};
            if (d.powerUse > 0 && b.powerStatus <= 0.001f) return {Status::NoInput, (!gs || gs->members <= 1) ? Reason::Unpowered : Reason::NoPower, -1, 0};
            return s;
        case BType::UnitFactory: case BType::Reconstructor: {
            if (b.payloadReady) return {Status::NoOutput, Reason::AwaitDeployment, -1, 0};
            if (d.type == BType::UnitFactory && !b.factorySelected) return {Status::NoInput, Reason::NoPlan, -1, 0};
            if (d.type == BType::Reconstructor && b.payloadUnit < 0) return {Status::NoInput, Reason::NoPlan, -1, 0};
            const Stack* req = d.type == BType::UnitFactory ? factoryPlan(b).req : d.consumes;
            int nreq = d.type == BType::UnitFactory ? factoryPlan(b).nreq : d.nconsumes;
            for (int i = 0; i < nreq; i++)
                if (!b.items.has(req[i].item, req[i].amount)) return {Status::NoInput, Reason::MissingItem, req[i].item, (float)req[i].amount};
            if (b.powerStatus <= 0.001f) return {Status::NoInput, (!gs || gs->members <= 1) ? Reason::Unpowered : Reason::NoPower, -1, 0};
            float t = d.type == BType::UnitFactory ? factoryPlan(b).time : d.constructTime;
            return {Status::Active, Reason::None, -1, t > 0 ? b.progress / t : 0};
        }
        case BType::Crafter: {
            if (d.output.item >= 0 && b.items.amount[d.output.item] + d.output.amount > d.itemCapacity)
                return {Status::NoOutput, Reason::OutputFull, d.output.item, 0};
            if (d.outputLiquid >= 0 && b.outLiquid == d.outputLiquid && b.outAmount >= d.liquidCapacity - 0.001f)
                return {Status::NoOutput, Reason::LiquidFull, d.outputLiquid, 0};
            if (d.consumeLiquid >= 0 && d.boostIntensity <= 0 && (b.liquid != d.consumeLiquid || b.liquidAmount < d.consumeLiquidAmount))
                return {Status::NoInput, Reason::MissingLiquid, d.consumeLiquid, b.liquid == d.consumeLiquid ? b.liquidAmount / d.consumeLiquidAmount : 0.f};
            for (int i = 0; i < d.nconsumes; i++)
                if (!b.items.has(d.consumes[i].item, d.consumes[i].amount))
                    return {Status::NoInput, Reason::MissingItem, d.consumes[i].item, (float)d.consumes[i].amount};
            if (d.powerUse > 0) {
                if (b.graph < 0 || b.powerStatus <= 0.001f)  // alone in its graph = not wired at all
                    return {Status::NoInput, (!gs || gs->members <= 1) ? Reason::Unpowered : Reason::NoPower, -1, 0};
                // Building.status(): blinks between active and noInput according to efficiency
                if (b.powerStatus < 0.999f)
                    return {std::fmod(tick / 30.f, 1.f) < b.powerStatus ? Status::Active : Status::NoInput,
                            Reason::LowPower, -1, b.powerStatus};
            }
            return s;
        }
        case BType::ConsumeGen: {
            bool fuel = false;
            for (int i = 0; i < ITEM_COUNT; i++) if (b.items.has(i) && kItems[i].flammability >= 0.2f) fuel = true;
            if (!fuel) return {Status::NoInput, Reason::NoFuel, -1, 0};
            if (d.consumeLiquid >= 0 && b.efficiency < 0.999f)
                return {Status::NoInput, Reason::MissingLiquid, d.consumeLiquid, b.efficiency};
            return {Status::Active, Reason::None, -1, b.productionEfficiency};
        }
        case BType::Drill:
            if (b.dominantItems == 0 || b.dominantItem < 0) return {Status::NoInput, Reason::NoOre, -1, 0};
            if (d.powerUse > 0 && b.powerStatus <= 0.001f) return {Status::NoInput, (!gs || gs->members <= 1) ? Reason::Unpowered : Reason::NoPower, -1, 0};
            if (b.items.total >= d.itemCapacity) return {Status::NoOutput, Reason::OutputFull, b.dominantItem, 0};
            return {Status::Active, Reason::None, b.dominantItem, 0};
        case BType::Pump:
            if (b.pumpDrop < 0) return {Status::NoInput, Reason::NoLiquidFloor, -1, 0};
            if (b.liquidAmount >= d.liquidCapacity - 0.01f) return {Status::NoOutput, Reason::LiquidFull, b.pumpDrop, 0};
            return {Status::Active, Reason::None, b.pumpDrop, b.pumpTiles * d.pumpAmount};
        case BType::ItemTurret:
            if (b.ammo.empty()) return {Status::NoInput, Reason::NoAmmo, -1, 0};
            return s;
        case BType::PowerTurret: case BType::TractorBeam: case BType::PointDefense:
        case BType::MendProjector: case BType::OverdriveProjector: case BType::ForceProjector:
            if (b.powerStatus <= 0.001f) return {Status::NoInput, Reason::NoPower, -1, 0};
            if (d.type == BType::ForceProjector && b.broken) return {Status::NoOutput, Reason::ShieldBroken, -1, b.buildup / d.shieldHealth};
            if (b.powerStatus < 0.999f) return {Status::NoOutput, Reason::LowPower, -1, b.powerStatus};
            if (d.type == BType::ForceProjector) return {Status::Active, Reason::None, -1, b.buildup / d.shieldHealth};
            return s;
        case BType::Battery: {
            // Battery.status(): power.status = stored fraction
            float f = d.powerBuffer > 0 ? b.powerStored / d.powerBuffer : 0;
            Reason r = gs && gs->batteryDelta > 1e-4f ? Reason::Charging : gs && gs->batteryDelta < -1e-4f ? Reason::Discharging
                     : f >= 0.999f ? Reason::BatteryFull : f <= 0.001f ? Reason::BatteryEmpty : Reason::None;
            Status st = f <= 0.001f ? Status::NoInput : f >= 0.999f ? Status::Active : Status::NoOutput;
            return {st, r, -1, f};
        }
        case BType::PowerNode:
            if (!gs) return {Status::NoInput, Reason::Unpowered, -1, 0};
            if (gs->needed > 0 && gs->satisfaction < 0.999f) return {Status::NoOutput, Reason::LowPower, -1, gs->satisfaction};
            return {Status::Active, Reason::None, -1, gs->satisfaction};
        default:
            return s;
    }
}

// ---------------------------------------------------------------- main loop
void Game::update(float delta) {
    if (state != GameState::Playing) return;
    tick += delta;
    if (messageTime > 0) messageTime -= delta;

    updateObjectives(delta);
    if (wavesEnabled && waveTimer && !waves.empty()) {
        wavetime -= delta;
        if (wavetime <= 0) {
            runWave();
            wavetime = waveSpacing;
        }
    }

    uint64_t p0 = profileClock ? profileClock() : 0;
    updatePower(delta);
    uint64_t p1 = profileClock ? profileClock() : 0;
    for (size_t i = 0; i < builds.size(); i++) {
        const Building& b = builds[i];
        if (b.sleeping && b.alive && b.len == 0 && b.def().type == BType::Conveyor) continue;  // Building.sleep()
        updateBuilding((int32_t)i, delta);
    }
    uint64_t p2 = profileClock ? profileClock() : 0;
    flowTimer -= delta;
    if (flowCost.empty()) { updateFlowField(); flowDirty = false; }       // first field: at once (map start)
    else if (flowJob.active || (flowDirty && flowTimer <= 0)) {
        if (!flowJob.active) { flowDirty = false; flowTimer = 90; }       // changes during the job restart later
        stepFlowField(4096);                                             // ~1-2 ms per tick on the ARM11
    }
    uint64_t p3 = profileClock ? profileClock() : 0;
    updateUnits(delta);
    uint64_t p4 = profileClock ? profileClock() : 0;
    updateBullets(delta);
    uint64_t p5 = profileClock ? profileClock() : 0;
    if (!fires.empty()) updateFires(delta);
    for (auto& bo : bolts) bo.time += delta;
    bolts.erase(std::remove_if(bolts.begin(), bolts.end(), [](const Bolt& b) { return b.time >= b.life; }), bolts.end());
    for (auto& e : effects) e.time += delta;
    effects.erase(std::remove_if(effects.begin(), effects.end(), [](const Effect& e) { return e.time >= e.life; }), effects.end());

    if (profileClock) {  // power, buildings, flow field, units, bullets, fires + effects
        uint64_t p6 = profileClock();
        profile[0] += p1 - p0; profile[1] += p2 - p1; profile[2] += p3 - p2;
        profile[3] += p4 - p3; profile[4] += p5 - p4; profile[5] += p6 - p5;
        profileTicks++;
    }
    // Logic.checkGameState
    if (!core(TeamSharded)) state = GameState::Lost;
    else if (winWave > 0 && wave >= winWave && enemies() == 0) state = GameState::Won;
}

void Game::runWave() {
    // WaveSpawner.spawnEnemies: group.getSpawned(state.wave - 1) units at each ground spawn
    for (auto& g : waves) {
        int n = g.getSpawned(wave - 1);
        for (auto& s : spawns) {
            for (int i = 0; i < n; i++) {
                float spread = tilesize * 2;
                float x = s.first * tilesize + (randf() * 2 - 1) * spread;
                float y = s.second * tilesize + (randf() * 2 - 1) * spread;
                int32_t u = spawnUnit(g.type, TeamCrux, x, y);
                if (u >= 0) { units[u].shield = g.getShield(wave - 1); units[u].health *= enemyHealthMul; }
            }
        }
    }
    wave++;
}

int Game::enemies() const {
    int n = 0;
    for (auto& u : units) if (u.alive && u.team == TeamCrux) n++;
    return n;
}

}  // namespace mdt

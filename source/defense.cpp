// Lot 3 (defense): status effects, fires, lightning, lasers, wall reactions and the defense blocks
// (MendProjector, OverdriveProjector, ForceProjector, PointDefenseTurret, TractorBeamTurret).
// Ported from mindustry.entities (StatusComp, Fires/FireComp, Lightning, Damage) and
// mindustry.world.blocks.defense of Mindustry v146.
#include <algorithm>
#include <cmath>
#include "game.hpp"

namespace mdt {

static const int d4x[4] = {1, 0, -1, 0};
static const int d4y[4] = {0, 1, 0, -1};
static float rangef(float r) { return (randf() * 2.f - 1.f) * r; }  // Mathf.range
static float bx(const Building& b) { return b.tx * tilesize + (b.def().size % 2 == 0 ? tilesize / 2 : 0); }
static float by(const Building& b) { return b.ty * tilesize + (b.def().size % 2 == 0 ? tilesize / 2 : 0); }

// ------------------------------------------------------------------ statuses (StatusComp.apply / update)
bool Game::hasStatus(const Unit& u, int id) const {
    for (int i = 0; i < u.nstatus; i++) if (u.statuses[i].id == id) return true;
    return false;
}

// StatusEffect.applyTransition: opposite() handlers and the affinity() handlers of StatusEffects.java
static bool transition(Game& g, Unit& u, Unit::StatusEntry& e, int to, float time) {
    const StatusDef& s = kStatuses[e.id];
    int32_t ui = (int32_t)(&u - &g.units[0]);
    if (s.affinities & (1u << to)) {
        if (e.id == ST_burning && to == ST_tarred) {
            g.damageUnit(ui, s.transitionDamage);
            e.time = std::fmin(time + e.time, 300.f);
        } else if (e.id == ST_freezing && to == ST_blasted) {
            g.damageUnit(ui, s.transitionDamage);
        } else if (e.id == ST_wet && to == ST_shocked) {
            g.damageUnit(ui, s.transitionDamage);  // 30% pierce + 70% armoured: no armour is ported
        } else if (e.id == ST_melting && to == ST_tarred) {
            g.damageUnit(ui, 8.f);
            e.time = std::fmin(time + e.time, 200.f);
        } else if (e.id == ST_tarred && (to == ST_melting || to == ST_burning)) {
            e.id = (int8_t)to;  // result.set(to, result.time + time)
            e.time = e.time + time;
        }
        return true;
    }
    if (s.opposites & (1u << to)) {  // handleOpposite
        e.time -= time * 0.5f;
        if (e.time <= 0) { e.time = time; e.id = (int8_t)to; }
        return true;
    }
    return false;
}

void Game::applyStatus(Unit& u, int id, float duration) {
    if (id < 0 || !u.alive) return;
    for (int i = 0; i < u.nstatus; i++) {
        Unit::StatusEntry& e = u.statuses[i];
        if (e.id == id) { e.time = std::fmax(e.time, duration); return; }
        if (transition(*this, u, e, id, duration)) return;
    }
    if (!kStatuses[id].reactive && u.nstatus < 4) u.statuses[u.nstatus++] = {(int8_t)id, duration};
}

void Game::updateStatuses(Unit& u, float delta) {
    if (!u.def().flying) {  // Floor.status (wet in water, tarred on tar...)
        int tx = (int)std::floor(u.x / tilesize + 0.5f), ty = (int)std::floor(u.y / tilesize + 0.5f);
        Tile* t = tile(tx, ty);
        if (t && kBlocks[t->floor].floorStatus >= 0) applyStatus(u, kBlocks[t->floor].floorStatus, kBlocks[t->floor].floorStatusDuration);
    }
    u.speedMul = u.healthMul = u.damageMul = u.reloadMul = 1;
    int32_t ui = (int32_t)(&u - &units[0]);
    for (int i = 0; i < u.nstatus;) {
        Unit::StatusEntry& e = u.statuses[i];
        e.time = std::fmax(e.time - delta, 0.f);
        const StatusDef& s = kStatuses[e.id];
        if (e.time <= 0 && !s.permanent) { u.statuses[i] = u.statuses[--u.nstatus]; continue; }
        u.speedMul *= s.speedMultiplier; u.healthMul *= s.healthMultiplier;
        u.damageMul *= s.damageMultiplier; u.reloadMul *= s.reloadMultiplier;
        if (s.damage > 0) damageUnit(ui, s.damage * delta);  // damageContinuousPierce
        else if (s.damage < 0) u.health = std::fmin(u.def().health, u.health - s.damage * delta);
        if (!u.alive) return;
        i++;
    }
}

// ------------------------------------------------------------------ fires (Fires / FireComp)
int Game::fireAt(int tx, int ty) const {
    int t = ty * width + tx;
    for (size_t i = 0; i < fires.size(); i++) if (fires[i].tile == t) return (int)i;
    return -1;
}

void Game::createFire(int tx, int ty) {
    if (tx < 0 || ty < 0 || tx >= width || ty >= height) return;
    int i = fireAt(tx, ty);
    if (i >= 0) { fires[i].lifetime = 1000; fires[i].time = 0; return; }  // baseLifetime
    if (fires.size() >= 160) return;  // memory bound on Old 3DS
    fires.push_back({ty * width + tx, 0, 1000, randf() * 40, randf() * 22, 0, randf() * 39});
}

// Tile.getFlammability
float Game::flammability(int tx, int ty) {
    Tile* t = tile(tx, ty);
    if (!t) return 0;
    if (t->build < 0) {
        if (t->env) return 0;
        int ld = kBlocks[t->floor].liquidDrop;
        return ld >= 0 ? kLiquids[ld].flammability : 0;
    }
    Building& b = builds[t->build];
    const BlockDef& d = b.def();
    float r = 0;
    if (b.items.total > 0) {
        float sum = 0;
        for (int i = 0; i < ITEM_COUNT; i++) if (b.items.amount[i]) sum += kItems[i].flammability * b.items.amount[i];
        r += sum / std::max(d.itemCapacity, 1) * std::clamp(d.itemCapacity / 2.4f, 1.f, 3.f);
    }
    if (d.hasLiquids) {
        float sum = 0;
        if (b.liquid >= 0) sum += kLiquids[b.liquid].flammability * b.liquidAmount / 1.6f;
        if (b.outLiquid >= 0) sum += kLiquids[b.outLiquid].flammability * b.outAmount / 1.6f;
        r += sum / std::max(d.liquidCapacity, 1.f) * std::clamp(d.liquidCapacity / 30.f, 1.f, 2.f);
    }
    return r;
}

void Game::updateFires(float delta) {
    for (size_t i = 0; i < fires.size();) {
        Fire& f = fires[i];
        f.anim = std::fmod(f.anim + delta / (90.f / 40.f), 40.f);
        f.warmup += delta;
        f.time = std::clamp(f.time + delta, 0.f, f.lifetime);
        int tx = f.tile % width, ty = f.tile / width;
        if (f.time >= f.lifetime) { fires[i] = fires.back(); fires.pop_back(); continue; }
        int bi = tiles[f.tile].build;
        float fl = flammability(tx, ty);
        if (bi < 0 && fl <= 0) f.time += delta * 8;
        if (bi >= 0) f.lifetime += std::clamp(fl / 8.f, 0.f, 0.6f) * delta;
        if (fl > 1 && (f.spreadTimer += delta * std::clamp(fl / 5.f, 0.3f, 2.f)) >= 22.f) {
            f.spreadTimer = 0;
            int k = (int)(randf() * 4) & 3;
            int nx = tx + d4x[k], ny = ty + d4y[k];
            size_t keep = i;
            createFire(nx, ny);  // may grow the vector: re-index
            (void)keep;
        }
        Fire& g = fires[i];
        if ((g.damageTimer += delta) >= 40.f) {  // damageDelay
            g.damageTimer = 0;
            if (bi >= 0) damageBuilding(bi, 1.8f);  // tileDamage
            float wx = tx * tilesize, wy = ty * tilesize;
            for (size_t k = 0; k < units.size(); k++) {  // Damage.damageUnits(null, ..., tilesize, unitDamage 3)
                Unit& u = units[k];
                if (!u.alive || u.def().flying) continue;
                float dx = u.x - wx, dy = u.y - wy, r = tilesize + u.def().hitSize / 2;
                if (dx * dx + dy * dy > r * r) continue;
                damageUnit((int32_t)k, 3.f);
                applyStatus(u, ST_burning, 60 * 5);
            }
        }
        i++;
    }
}

// ------------------------------------------------------------------ lightning (Lightning.createLightningInternal)
static bool insulatedEnemy(Game& g, int x, int y, uint8_t team) {
    Building* b = g.buildAt(x, y);
    return b && b->def().insulated && b->team != team;
}

void Game::lightning(uint8_t team, uint32_t color, float damage, float x, float y, float rotation, int length,
                     const BulletDef* nodeOf, bool collidesAir) {
    // node bullet: Bullets.damageLightning, or the hitter's lightningType
    BulletDef node{};
    node.speed = 0; node.damage = damage; node.lifetime = 10; node.ammoMultiplier = 1; node.reloadMultiplier = 1;
    node.buildingDamageMultiplier = nodeOf ? nodeOf->nodeBuildingDamageMultiplier : 1.f;
    node.collidesAir = collidesAir; node.collidesGround = true; node.kind = 6;
    node.status = nodeOf ? nodeOf->nodeStatus : (int8_t)ST_shocked;
    node.statusDuration = nodeOf ? nodeOf->nodeStatusDuration : 10.f;
    node.pierceCap = -1; node.hitSize = 4; node.hittable = false; node.reflectable = false; node.absorbable = true;
    node.nodeStatus = -1;
    Bolt bolt{}; bolt.time = 0; bolt.life = 10; bolt.color = color;
    int32_t hit[8]; int nh = 0;
    for (int i = 0; i < length / 2; i++) {
        createBullet(node, team, x, y, rotation, -1);
        if (bolt.n < 14) { bolt.x[bolt.n] = x + rangef(3); bolt.y[bolt.n] = y + rangef(3); bolt.n++; }
        bool bhit = false;
        if (bolt.n > 1) {
            // World.raycastEach between the last two points: snap on an insulated enemy block
            int x0 = (int)std::floor(bolt.x[bolt.n - 2] / tilesize + 0.5f), y0 = (int)std::floor(bolt.y[bolt.n - 2] / tilesize + 0.5f);
            int x1 = (int)std::floor(bolt.x[bolt.n - 1] / tilesize + 0.5f), y1 = (int)std::floor(bolt.y[bolt.n - 1] / tilesize + 0.5f);
            int dx = std::abs(x1 - x0), dy = std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx - dy;
            for (int guard = 0; guard < 64; guard++) {
                if (insulatedEnemy(*this, x0, y0, team)) {
                    bolt.x[bolt.n - 1] = x0 * tilesize; bolt.y[bolt.n - 1] = y0 * tilesize;
                    bhit = true; break;
                }
                if (x0 == x1 && y0 == y1) break;
                int e2 = 2 * err;
                if (e2 > -dy) { err -= dy; x0 += sx; }
                if (e2 < dx) { err += dx; y0 += sy; }
            }
            if (bhit) break;
        }
        // Units.nearbyEnemies(rect hitRange 30) -> Geometry.findFurthest
        int best = -1; float bestD = -1;
        if (nh < 8)
            for (size_t k = 0; k < units.size(); k++) {
                Unit& u = units[k];
                if (!u.alive || u.team == team) continue;
                if (u.def().flying ? !collidesAir : false) continue;
                if (std::fabs(u.x - x) > 15.f + u.def().hitSize / 2 || std::fabs(u.y - y) > 15.f + u.def().hitSize / 2) continue;
                bool seen = false;
                for (int h = 0; h < nh; h++) if (hit[h] == (int32_t)k) seen = true;
                if (seen) continue;
                float d2 = (u.x - x) * (u.x - x) + (u.y - y) * (u.y - y);
                if (d2 > bestD) { bestD = d2; best = (int)k; }
            }
        if (best >= 0) {
            hit[nh++] = best;
            x = units[best].x; y = units[best].y;
        } else {
            rotation += rangef(20);
            x += std::cos(rotation * 0.0174533f) * 15.f;
            y += std::sin(rotation * 0.0174533f) * 15.f;
        }
    }
    if (bolt.n >= 2 && bolts.size() < 24) bolts.push_back(bolt);
}

// ------------------------------------------------------------------ lasers (LaserBulletType.init -> Damage.collideLaser)
template <class F>
static void raycastTiles(float x0f, float y0f, float x1f, float y1f, F fn) {
    int x0 = (int)std::floor(x0f / tilesize + 0.5f), y0 = (int)std::floor(y0f / tilesize + 0.5f);
    int x1 = (int)std::floor(x1f / tilesize + 0.5f), y1 = (int)std::floor(y1f / tilesize + 0.5f);
    int dx = std::abs(x1 - x0), dy = std::abs(y1 - y0), sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1, err = dx - dy;
    for (int guard = 0; guard < 256; guard++) {
        if (fn(x0, y0)) return;
        if (x0 == x1 && y0 == y1) return;
        int e2 = 2 * err;
        if (e2 > -dy) { err -= dy; x0 += sx; }
        if (e2 < dx) { err += dx; y0 += sy; }
    }
}

// distance along the segment at which it enters the box centred on (cx, cy), or -1
static float segmentBox(float x, float y, float ex, float ey, float cx, float cy, float half) {
    float t0 = 0, t1 = 1, d[2] = {ex - x, ey - y}, p[2] = {x, y}, lo[2] = {cx - half, cy - half}, hi[2] = {cx + half, cy + half};
    for (int a = 0; a < 2; a++) {
        if (std::fabs(d[a]) < 1e-6f) { if (p[a] < lo[a] || p[a] > hi[a]) return -1; continue; }
        float ta = (lo[a] - p[a]) / d[a], tb = (hi[a] - p[a]) / d[a];
        if (ta > tb) std::swap(ta, tb);
        t0 = std::fmax(t0, ta); t1 = std::fmin(t1, tb);
        if (t0 > t1) return -1;
    }
    return t0 * std::sqrt(d[0] * d[0] + d[1] * d[1]);
}

void Game::laser(Bullet& b) {
    const BulletDef& d = b.def;
    float rad = b.rotation * 0.0174533f;
    float length = d.length;
    // Damage.findPierceLength(pierceCap, laser = laserAbsorb)
    float ex = b.x + std::cos(rad) * length, ey = b.y + std::sin(rad) * length;
    float dist[64]; int nd = 0; float maxDst = 1e30f;
    raycastTiles(b.x, b.y, ex, ey, [&](int x, int y) {
        Building* o = buildAt(x, y);
        if (o && o->team != b.team && !o->constructing) {
            float dd = std::hypot(bx(*o) - b.x, by(*o) - b.y);
            if (nd < 64) dist[nd++] = dd;
            if (o->def().absorbLasers) { maxDst = std::fmin(maxDst, dd); return true; }
        }
        return false;
    });
    for (auto& u : units) {
        if (!u.alive || u.team == b.team) continue;
        if (u.def().flying ? !d.collidesAir : !d.collidesGround) continue;
        if (segmentBox(b.x, b.y, ex, ey, u.x, u.y, u.def().hitSize / 2 + 3) >= 0 && nd < 64) dist[nd++] = std::hypot(u.x - b.x, u.y - b.y);
    }
    std::sort(dist, dist + nd);
    if (d.pierceCap > 0 && nd >= d.pierceCap) length = std::fmax(6.f, dist[d.pierceCap - 1]);
    length = std::fmin(length, maxDst);
    ex = b.x + std::cos(rad) * length; ey = b.y + std::sin(rad) * length;
    // Damage.collideLine: every building tile on the line once, units whose (grown) hitbox the line crosses
    if (d.collidesGround) {
        int32_t seen[64]; int ns = 0;
        raycastTiles(b.x, b.y, ex, ey, [&](int x, int y) {
            int bi = buildIndexAt(x, y);
            if (bi < 0 || builds[bi].team == b.team) return false;
            for (int k = 0; k < ns; k++) if (seen[k] == bi) return false;
            if (ns < 64) seen[ns++] = bi;
            wallCollision(builds[bi], b);
            damageBuilding(bi, b.damage * d.buildingDamageMultiplier);
            return false;
        });
    }
    for (size_t i = 0; i < units.size(); i++) {
        Unit& u = units[i];
        if (!u.alive || u.team == b.team) continue;
        if (u.def().flying ? !d.collidesAir : !d.collidesGround) continue;
        if (segmentBox(b.x, b.y, ex, ey, u.x, u.y, u.def().hitSize / 2 + 6) < 0) continue;
        damageUnit((int32_t)i, b.damage);
        hitStatus(u, d);
    }
    if (effects.size() < 96) {
        Effect e{b.x, b.y, 0, d.lifetime, 4, 0xa9d8ff, 3};  // Pal.lancerLaser
        e.angle = b.rotation; e.len = length;
        effects.push_back(e);
    }
}

// ------------------------------------------------------------------ walls (Wall.collision)
bool Game::wallCollision(Building& w, Bullet& b) {
    const BlockDef& d = w.def();
    if (d.type != BType::Wall) return true;
    w.flash = 1;
    if (d.lightningChance > 0 && randf() < d.lightningChance)
        lightning(w.team, 0xf3e979, d.lightningDamage, bx(w), by(w), b.rotation + 180.f, d.lightningLength, nullptr, true);
    if (d.chanceDeflect > 0) {
        float sp = std::hypot(b.vx, b.vy);
        if (sp <= 0.1f || !b.def.reflectable) return true;
        if (randf() >= d.chanceDeflect / std::fmax(b.damage, 0.001f)) return true;
        b.x -= b.vx; b.y -= b.vy;  // back to where it was before the collision
        float penX = std::fabs(bx(w) - b.x), penY = std::fabs(by(w) - b.y);
        if (penX > penY) b.vx = -b.vx; else b.vy = -b.vy;
        b.rotation = angleDeg(b.vx, b.vy);
        b.owner = -1 - w.id; b.team = w.team; b.time += 1;
        b.nhit = 0;
        return false;
    }
    return true;
}

// ------------------------------------------------------------------ BulletType.hit extras
void Game::bulletHit(Bullet& b, float x, float y) {
    const BulletDef& d = b.def;
    if (d.incendAmount > 0 && randf() < d.incendChance)  // Damage.createIncend
        for (int i = 0; i < d.incendAmount; i++)
            createFire((int)std::floor((x + rangef(d.incendSpread)) / tilesize + 0.5f), (int)std::floor((y + rangef(d.incendSpread)) / tilesize + 0.5f));
    if (d.splashRadius > 0) {
        if (d.status >= 0)  // Damage.status
            for (auto& u : units) {
                if (!u.alive || u.team == b.team) continue;
                if (u.def().flying ? !d.collidesAir : !d.collidesGround) continue;
                float dx = u.x - x, dy = u.y - y, r = d.splashRadius + u.def().hitSize / 2;
                if (dx * dx + dy * dy <= r * r) applyStatus(u, d.status, d.statusDuration);
            }
        if (d.makeFire) {  // indexer.eachBlock(radius, enemy) -> Fires.create
            int r = (int)(d.splashRadius / tilesize) + 1;
            int cx = (int)std::floor(x / tilesize + 0.5f), cy = (int)std::floor(y / tilesize + 0.5f);
            for (int ty = cy - r; ty <= cy + r; ty++)
                for (int tx = cx - r; tx <= cx + r; tx++) {
                    Building* o = buildAt(tx, ty);
                    if (!o || o->team == b.team) continue;
                    float dx = tx * tilesize - x, dy = ty * tilesize - y;
                    if (dx * dx + dy * dy <= d.splashRadius * d.splashRadius) createFire(tx, ty);
                }
        }
    }
    for (int i = 0; i < d.lightning; i++)
        lightning(b.team, 0xa9d8ff, d.lightningDamage < 0 ? d.damage : d.lightningDamage, b.x, b.y, b.rotation + rangef(180), d.lightningLength, &d, d.collidesAir);
}

// ------------------------------------------------------------------ defense blocks
float Game::shieldRadius(const Building& b) const {
    const BlockDef& d = b.def();
    return (d.radius + b.phaseHeat * d.phaseRadiusBoost) * b.radscl;
}

// Intersector.isInRegularPolygon(6 sides, rotation 0)
static bool inHexagon(float cx, float cy, float r, float x, float y) {
    float dx = x - cx, dy = y - cy, dist = std::sqrt(dx * dx + dy * dy);
    if (dist > r) return false;
    float a = std::fmod(angleDeg(dx, dy), 60.f) - 30.f;
    return dist * std::cos(a * 0.0174533f) <= r * 0.8660254f;
}

template <class F>
static void eachBlockInRange(Game& g, const Building& src, float range, F fn) {
    float x = bx(src), y = by(src);
    int r = (int)(range / tilesize) + 3;
    int cx = src.tx, cy = src.ty;
    for (int ty = cy - r; ty <= cy + r; ty++)
        for (int tx = cx - r; tx <= cx + r; tx++) {
            int bi = g.buildIndexAt(tx, ty);
            if (bi < 0) continue;
            Building& o = g.builds[bi];
            if (o.tx != tx || o.ty != ty || o.team != src.team || o.constructing) continue;
            float half = o.def().size * tilesize / 2.f;  // within(range + hitSize / 2)
            float dx = bx(o) - x, dy = by(o) - y, rr = range + half;
            if (dx * dx + dy * dy <= rr * rr) fn(o);
        }
}

// liquid coolant used by ReloadTurret.updateCooling-like consumers; returns the heat capacity used (0 if none)
static float useCoolant(Building& b, float amount, float edelta, float& efficiency) {
    efficiency = 0;
    if (b.liquid < 0 || b.liquidAmount <= 0 || edelta <= 1e-8f) return 0;
    efficiency = std::fmin(b.liquidAmount / (amount * edelta), 1.f);
    float cap = kLiquids[b.liquid].heatCapacity;
    b.liquidAmount = std::fmax(0.f, b.liquidAmount - amount * edelta);
    return cap;
}

void Game::updateDefense(Building& b, int32_t idx, float delta) {
    const BlockDef& d = b.def();
    float eff = d.powerUse > 0 ? b.powerStatus : 1.f;
    float x = bx(b), y = by(b);
    bool boosted = d.boostItem >= 0 && b.items.has(d.boostItem);  // optionalEfficiency
    switch (d.type) {
        case BType::MendProjector: {
            b.warmup = lerp(b.warmup, eff > 0 ? 1.f : 0.f, std::fmin(1.f, 0.08f * delta));  // heat
            b.charge += b.warmup * delta;
            b.phaseHeat = lerp(b.phaseHeat, boosted ? 1.f : 0.f, std::fmin(1.f, 0.1f * delta));
            if (boosted && (b.useTimer += delta) >= d.useTime) { b.useTimer = 0; b.items.remove(d.boostItem, 1); }
            if (b.charge >= d.reload) {
                b.charge = 0;
                float range = d.range + b.phaseHeat * d.phaseRangeBoost;
                float pct = (d.healPercent + b.phaseHeat * d.phaseBoost) / 100.f * eff;
                eachBlockInRange(*this, b, range, [&](Building& o) {
                    if (o.health >= o.def().health) return;
                    o.health = std::fmin(o.def().health, o.health + o.def().health * pct);
                    addEffect(bx(o), by(o), 0x98ffa9, o.def().size * tilesize, 20, 4);  // Fx.healBlockFull
                });
            }
            break;
        }
        case BType::OverdriveProjector: {
            b.warmup = lerp(b.warmup, eff > 0 ? 1.f : 0.f, std::fmin(1.f, 0.08f * delta));
            b.charge += b.warmup * delta;
            b.phaseHeat = lerp(b.phaseHeat, boosted ? 1.f : 0.f, std::fmin(1.f, 0.1f * delta));
            if (b.charge >= d.reload) {
                b.charge = 0;
                float range = d.range + b.phaseHeat * d.phaseRangeBoost;
                float boost = (d.speedBoost + b.phaseHeat * d.speedBoostPhase) * eff;
                eachBlockInRange(*this, b, range, [&](Building& o) {
                    if (o.def().type == BType::OverdriveProjector) return;  // canOverdrive = false
                    // Building.applyBoost
                    if (boost >= o.timeScale - 0.001f) o.timeScaleDuration = std::fmax(o.timeScaleDuration, d.reload + 1.f);
                    o.timeScale = std::fmax(o.timeScale, boost);
                });
            }
            if (eff > 0 && boosted && (b.useTimer += delta) >= d.useTime) { b.useTimer = 0; b.items.remove(d.boostItem, 1); }
            break;
        }
        case BType::ForceProjector: {
            b.phaseHeat = lerp(b.phaseHeat, boosted ? 1.f : 0.f, std::fmin(1.f, 0.1f * delta));
            if (boosted && !b.broken && eff > 0 && (b.useTimer += delta) >= d.useTime) { b.useTimer = 0; b.items.remove(d.boostItem, 1); }
            b.radscl = lerp(b.radscl, b.broken ? 0.f : b.warmup, std::fmin(1.f, 0.05f * delta));
            b.warmup = lerp(b.warmup, eff, std::fmin(1.f, 0.1f * delta));
            if (b.buildup > 0) {
                float scale = !b.broken ? d.cooldownNormal : d.cooldownBrokenBase;
                float ce;
                float cap = useCoolant(b, d.coolantAmount, delta, ce);
                if (ce > 0) scale *= d.cooldownLiquid * (1.f + (cap - 0.4f) * 0.9f);
                b.buildup -= delta * scale;
            }
            if (b.broken && b.buildup <= 0) b.broken = false;
            if (b.buildup >= d.shieldHealth + d.phaseShieldBoost * b.phaseHeat && !b.broken) {
                b.broken = true;
                b.buildup = d.shieldHealth;
                addEffect(x, y, 0xffd37f, shieldRadius(b), 30, 5);  // shieldBreakEffect
            }
            if (b.shieldHit > 0) b.shieldHit -= 1.f / 5.f * delta;
            float rr = shieldRadius(b);
            if (rr > 0 && !b.broken)  // deflectBullets: absorb enemy bullets inside the hexagon
                for (auto& bl : bullets) {
                    if (!bl.alive || bl.team == b.team || !bl.def.absorbable) continue;
                    if (!inHexagon(x, y, rr, bl.x, bl.y)) continue;
                    bl.alive = false;
                    b.shieldHit = 1;
                    b.buildup += bl.damage;
                    addEffect(bl.x, bl.y, 0xffd37f, 4, 12, 0);  // absorbEffect
                }
            break;
        }
        case BType::PointDefense: {
            // PointDefenseTurret.updateTile
            if ((b.targetTimer += delta) >= 5.f || b.targetBuild < -1) {
                b.targetTimer = 0;
                float best = d.range * d.range; int bi = -1;
                for (size_t k = 0; k < bullets.size(); k++) {
                    Bullet& o = bullets[k];
                    if (!o.alive || o.team == b.team || !o.def.hittable) continue;
                    float dx = o.x - x, dy = o.y - y, d2 = dx * dx + dy * dy;
                    if (d2 < best) { best = d2; bi = (int)k; }
                }
                b.targetUnit = bi;  // bullet index
            }
            float ed = eff * delta;
            if (b.targetUnit >= 0 && b.targetUnit < (int)bullets.size()) {
                Bullet& o = bullets[b.targetUnit];
                float dx = o.x - x, dy = o.y - y;
                if (!o.alive || o.team == b.team || dx * dx + dy * dy > d.range * d.range) { b.targetUnit = -1; break; }
                float dest = angleDeg(dx, dy);
                b.turretRotation = moveToward(b.turretRotation, dest, d.rotateSpeed * ed);
                b.reloadCounter += ed;
                if (angleDist(b.turretRotation, dest) < d.shootCone && b.reloadCounter >= d.reload) {
                    if (o.damage > d.bulletDamage) o.damage -= d.bulletDamage;
                    else o.alive = false;
                    b.reloadCounter = 0;
                    Effect e{x, y, 0, 8, 2, 0xff8664, 6};  // shootEffect: point laser line
                    e.angle = dest; e.len = std::sqrt(dx * dx + dy * dy);
                    if (effects.size() < 96) effects.push_back(e);
                }
            }
            break;
        }
        case BType::TractorBeam: {
            float e = eff * b.coolMul, ed = e * delta;
            if ((b.targetTimer += delta) >= 5.f) {  // retargetTime
                b.targetTimer = 0;
                float best = 1e30f; int bi = -1;
                for (size_t k = 0; k < units.size(); k++) {
                    Unit& u = units[k];
                    if (!u.alive || u.team == b.team || u.team == TeamDerelict) continue;
                    if (u.def().flying ? !d.targetAir : !d.targetGround) continue;
                    float dx = u.x - x, dy = u.y - y, d2 = dx * dx + dy * dy, r = d.range + u.def().hitSize / 2;
                    if (d2 <= r * r && d2 < best) { best = d2; bi = (int)k; }
                }
                b.targetUnit = bi;
            }
            bool any = false;
            if (b.targetUnit >= 0) {
                Unit& u = units[b.targetUnit];
                float dx = u.x - x, dy = u.y - y, dist = std::sqrt(dx * dx + dy * dy);
                if (u.alive && u.team != b.team && dist <= d.range + u.def().hitSize / 2 && eff > 0.02f) {
                    float dest = angleDeg(dx, dy);
                    b.turretRotation = moveToward(b.turretRotation, dest, d.rotateSpeed * ed);
                    b.strength = lerp(b.strength, 1.f, std::fmin(1.f, 0.1f * delta));
                    if (angleDist(b.turretRotation, dest) < d.shootCone) {
                        any = true;
                        if (d.beamDamage > 0) damageUnit(b.targetUnit, d.beamDamage * e * delta);  // damageContinuous
                        // impulseNet(toward the turret, limited to (force + (1 - dst / range) * scaledForce) * edelta) / mass
                        float lim = (d.force + (1.f - dist / d.range) * d.scaledForce) * ed;
                        float ix = -dx, iy = -dy, il = std::sqrt(ix * ix + iy * iy);
                        if (il > lim && il > 0) { ix *= lim / il; iy *= lim / il; }
                        float mass = u.def().hitSize * u.def().hitSize * 3.14159265f;
                        u.vx += ix / mass; u.vy += iy / mass;
                    }
                } else b.targetUnit = -1;
            }
            if (!any) b.strength = lerp(b.strength, 0.f, std::fmin(1.f, 0.1f * delta));
            b.time = any ? 1.f : 0.f;  // drawing: beam active
            break;
        }
        default:
            break;
    }
    (void)idx;
}

}  // namespace mdt

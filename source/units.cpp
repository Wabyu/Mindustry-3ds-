// Units, AI, bullets, pathfinding, player building and mining.
// Ports (simplified) of GroundAI, FlyingAI, BuilderComp, MinerComp, Pathfinder.
#include "game.hpp"
#include <algorithm>
#include <queue>

namespace mdt {

static const int d8x[8] = {1, 0, -1, 0, 1, 1, -1, -1};
static const int d8y[8] = {0, 1, 0, -1, 1, -1, 1, -1};

int32_t Game::spawnUnit(int16_t type, uint8_t team, float x, float y) {
    int alive = 0;
    for (auto& u : units) if (u.alive) alive++;
    if (alive >= 160) return -1;  // Old 3DS budget, see docs/LIMITES.md
    int32_t idx = -1;
    for (size_t i = 0; i < units.size(); i++) if (!units[i].alive) { idx = (int32_t)i; break; }
    if (idx < 0) { idx = (int32_t)units.size(); units.emplace_back(); }
    Unit& u = units[idx];
    u = Unit{};
    u.alive = true; u.type = type; u.team = team; u.x = x; u.y = y;
    u.health = kUnits[type].health;
    u.rotation = 90;
    return idx;
}

// ---------------------------------------------------------------- pathfinding
// Pathfinder.costGround for the wave team; Dijkstra from the player cores.
// tile traversal cost for Pathfinder.costGround (-1: impassable)
static int groundCost(Game& g, size_t i) {
    Tile& t = g.tiles[i];
    int x = (int)(i % g.width), y = (int)(i / g.width);
    if (kBlocks[t.floor].isDeep || (t.env && kBlocks[t.env].type == BType::StaticWall)) return -1;
    int c = 1;
    if (t.build >= 0) {
        Building& b = g.builds[t.build];
        if (b.team == TeamCrux && b.def().solid) return -1;             // own team solid
        if (b.team == TeamDerelict && b.def().solid) return -1;         // derelict solid
        c += std::min((int)(b.health / 40), 80) * 5 / 100 + (b.def().solid ? 70 : 0);
    }
    for (int k = 0; k < 4; k++) {
        int nx = x + d8x[k], ny = y + d8y[k];
        if (nx < 0 || ny < 0 || nx >= g.width || ny >= g.height) continue;
        Tile& o = g.tiles[ny * g.width + nx];
        if (o.env && kBlocks[o.env].type == BType::StaticWall) { c += 2; break; }
    }
    if (kBlocks[t.floor].isLiquid) c += 6;
    return c;
}

// one bounded slice of the field rebuild: costs (phase 0), then Dijkstra from the cores (phase 1)
bool Game::stepFlowField(int budget) {
    FlowJob& j = flowJob;
    size_t n = (size_t)width * height;
    auto cmp = [](const std::pair<int32_t, int32_t>& a, const std::pair<int32_t, int32_t>& b) { return a > b; };
    if (!j.active) {
        j.active = true; j.phase = 0; j.next = 0;
        j.cost.assign(n, -1); j.dist.assign(n, -1); j.heap.clear();
    }
    if (j.phase == 0) {
        size_t end = std::min(n, j.next + (size_t)budget);
        for (; j.next < end; j.next++) j.cost[j.next] = groundCost(*this, j.next);
        if (j.next < n) return false;
        for (auto& b : builds) {
            if (!b.alive || b.team != TeamSharded || b.def().type != BType::Core) continue;
            int x0, y0, x1, y1;
            linkedTiles(b.block, b.tx, b.ty, x0, y0, x1, y1);
            for (int y = y0; y <= y1; y++)
                for (int x = x0; x <= x1; x++) {
                    int i = y * width + x;
                    j.dist[i] = 0; j.heap.push_back({0, i}); std::push_heap(j.heap.begin(), j.heap.end(), cmp);
                }
        }
        j.phase = 1;
        return false;
    }
    for (int steps = 0; steps < budget && !j.heap.empty(); steps++) {
        std::pop_heap(j.heap.begin(), j.heap.end(), cmp);
        auto [d, i] = j.heap.back(); j.heap.pop_back();
        if (d > j.dist[i]) continue;
        int x = i % width, y = i / width;
        for (int k = 0; k < 4; k++) {
            int nx = x + d8x[k], ny = y + d8y[k];
            if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
            int q = ny * width + nx;
            if (j.cost[q] < 0) continue;
            int nd = d + j.cost[q];
            if (j.dist[q] < 0 || nd < j.dist[q]) { j.dist[q] = nd; j.heap.push_back({nd, q}); std::push_heap(j.heap.begin(), j.heap.end(), cmp); }
        }
    }
    if (!j.heap.empty()) return false;
    flowCost.swap(j.dist);
    j.active = false;
    j.cost.clear(); j.cost.shrink_to_fit(); j.dist.clear(); j.dist.shrink_to_fit();
    std::vector<std::pair<int32_t, int32_t>>().swap(j.heap);
    return true;
}

void Game::updateFlowField() {
    flowJob.active = false;
    while (!stepFlowField(1 << 30)) {}
}

// ---------------------------------------------------------------- unit grid
void Game::buildUnitGrid() {
    unitGridW = width * (int)tilesize / 32 + 1; unitGridH = height * (int)tilesize / 32 + 1;
    unitGridHead.assign((size_t)unitGridW * unitGridH, -1);
    unitGridNext.assign(units.size(), -1);
    for (size_t i = 0; i < units.size(); i++) {
        const Unit& u = units[i];
        if (!u.alive) continue;
        int cx = std::clamp((int)(u.x / 32.f), 0, unitGridW - 1), cy = std::clamp((int)(u.y / 32.f), 0, unitGridH - 1);
        int c = cy * unitGridW + cx;
        unitGridNext[i] = unitGridHead[c];
        unitGridHead[c] = (int32_t)i;
    }
}

// ---------------------------------------------------------------- bullets
void Game::createBullet(const BulletDef& def, uint8_t team, float x, float y, float angle, int32_t owner, float aimX, float aimY) {
    if (bullets.size() > 400) return;
    Bullet b;
    b.alive = true; b.team = team; b.x = x; b.y = y; b.def = def; b.owner = owner;
    // BulletType.damageMultiplier: unit status (overdrive...) multiplies the damage of its bullets
    b.damage = def.damage * (owner >= 0 && owner < (int32_t)units.size() ? units[owner].damageMul : 1.f);
    b.rotation = angle;
    if (def.kind == 3) { laser(b); return; }  // LaserBulletType.init: instant line, then only drawn
    if (def.kind == 4) {                     // LightningBulletType.init: Lightning.create
        lightning(team, 0xa9d8ff, b.damage, x, y, angle, def.lightningLength, &def, def.collidesAir);
        return;
    }
    float r = angle * 0.0174533f;
    b.vx = std::cos(r) * def.speed; b.vy = std::sin(r) * def.speed;
    b.targetX = aimX; b.targetY = aimY;
    if (def.kind == 2) {  // ArtilleryBulletType: scaleLife, lands on the aim point
        float dx = aimX - x, dy = aimY - y;
        float dist = std::sqrt(dx * dx + dy * dy);
        b.def.lifetime = std::fmin(def.lifetime, dist / std::fmax(0.01f, def.speed));
    }
    if (updatingBullets) { if (pendingBullets.size() < 64) pendingBullets.push_back(b); return; }
    for (auto& o : bullets) if (!o.alive) { o = b; return; }
    bullets.push_back(b);
}

void Game::damageUnit(int32_t idx, float amount) {
    Unit& u = units[idx];
    if (!u.alive) return;
    amount /= std::fmax(u.healthMul, 0.0001f);  // Unit.damage: / healthMultiplier
    if (u.shield > 0) { float s = std::fmin(u.shield, amount); u.shield -= s; amount -= s; }
    u.health -= amount;
    u.hitTime = 1;
    if (u.health <= 0) {
        u.alive = false;
        addEffect(u.x, u.y, 0xffaa5f, u.def().hitSize, 25, 1);
        if (u.team == TeamCrux) unitsKilled++;
        if (idx == player) { player = -1; respawnTimer = 60; }
    }
}

void Game::damageBuilding(int32_t idx, float amount) {
    Building& b = builds[idx];
    if (!b.alive) return;
    b.health -= amount;
    if (b.health <= 0) removeBuilding(idx, true);
}

static void splash(Game& g, const Bullet& b) {
    const BulletDef& d = b.def;
    if (d.splashDamage <= 0 || d.splashRadius <= 0) return;
    // Damage.damage(team, x, y, radius, damage, air, ground)
    for (size_t i = 0; i < g.units.size(); i++) {
        Unit& u = g.units[i];
        if (!u.alive || u.team == b.team) continue;
        bool fly = u.def().flying;
        if ((fly && !d.collidesAir) || (!fly && !d.collidesGround)) continue;
        float dx = u.x - b.x, dy = u.y - b.y, dist = std::sqrt(dx * dx + dy * dy);
        if (dist > d.splashRadius + u.def().hitSize / 2) continue;
        float amount = d.splashDamage * lerp(1.f - dist / d.splashRadius, 1.f, 0.4f);
        g.damageUnit((int32_t)i, amount);
    }
    if (d.collidesGround) {
        int r = (int)(d.splashRadius / tilesize) + 1;
        int cx = (int)std::floor(b.x / tilesize + 0.5f), cy = (int)std::floor(b.y / tilesize + 0.5f);
        for (int y = cy - r; y <= cy + r; y++)
            for (int x = cx - r; x <= cx + r; x++) {
                int bi = g.buildIndexAt(x, y);
                if (bi < 0 || g.builds[bi].team == b.team) continue;
                float dx = x * tilesize - b.x, dy = y * tilesize - b.y, dist = std::sqrt(dx * dx + dy * dy);
                if (dist <= d.splashRadius) g.damageBuilding(bi, d.splashDamage * d.buildingDamageMultiplier * 0.25f);
            }
    }
    g.addEffect(b.x, b.y, 0xffd37f, d.splashRadius, 18, 2);
}

void Game::updateBullets(float delta) {
    updatingBullets = true;
    buildUnitGrid();
    for (auto& b : bullets) {
        if (!b.alive) continue;
        const BulletDef& d = b.def;
        // homing (BulletType.homingPower) toward the closest enemy unit
        if (d.homingPower > 0) {
            float best = 50.f * 50.f; Unit* tgt = nullptr;
            for (auto& u : units) {
                if (!u.alive || u.team == b.team) continue;
                float dx = u.x - b.x, dy = u.y - b.y, d2 = dx * dx + dy * dy;
                if (d2 < best) { best = d2; tgt = &u; }
            }
            if (tgt) {
                float ang = angleDeg(b.vx, b.vy);
                float want = angleDeg(tgt->x - b.x, tgt->y - b.y);
                ang = moveToward(ang, want, d.homingPower * delta * 50.f);
                float r = ang * 0.0174533f;
                b.vx = std::cos(r) * d.speed; b.vy = std::sin(r) * d.speed;
            }
        }
        b.x += b.vx * delta; b.y += b.vy * delta;
        b.time += delta;
        bool hit = false;
        if (d.kind == 7) {  // BombBulletType: collides = false, drag 0.05, splash when it lands
            b.vx *= std::fmax(0.f, 1.f - 0.05f * delta); b.vy *= std::fmax(0.f, 1.f - 0.05f * delta);
            if (b.time >= d.lifetime) { splash(*this, b); bulletHit(b, b.x, b.y); b.alive = false; }
            continue;
        }
        if (d.kind == 2) {  // artillery only hits on landing
            if (b.time >= d.lifetime) { splash(*this, b); bulletHit(b, b.x, b.y); b.alive = false; }
            continue;
        }
        if (d.kind == 1) {  // FlakBulletType: explodeRange 30 against air units
            for (auto& u : units) {
                if (!u.alive || u.team == b.team || !u.def().flying) continue;
                float dx = u.x - b.x, dy = u.y - b.y;
                if (dx * dx + dy * dy < 30.f * 30.f) { hit = true; break; }
            }
            if (hit) { splash(*this, b); bulletHit(b, b.x, b.y); b.alive = false; continue; }
        }
        // BulletComp.collision: hit(), damage + status, removed unless pierce (Bullet.collided)
        // candidates from the unit grid (largest hitbox 10 + bullet hitSize), in index order
        int32_t cand[64]; int nc = 0;
        forUnitsNear(b.x, b.y, 16.f + d.hitSize, [&](int32_t k) {
            // cheap reject before keeping a candidate: farther than the largest possible hit radius
            const Unit& u = units[k];
            float dx = u.x - b.x, dy = u.y - b.y, r = 8.f + std::fmax(3.f, d.hitSize / 2);
            if (nc < 64 && dx * dx + dy * dy < r * r) cand[nc++] = k;
        });
        if (nc > 1) std::sort(cand, cand + nc);  // lowest index first, as the full scan did
        for (int ci = 0; ci < nc && !hit; ci++) {
            size_t i = (size_t)cand[ci];
            Unit& u = units[i];
            if (!u.alive || u.team == b.team) continue;
            bool fly = u.def().flying;
            if ((fly && !d.collidesAir) || (!fly && !d.collidesGround)) continue;
            float r = u.def().hitSize / 2 + std::fmax(3.f, d.hitSize / 2);
            float dx = u.x - b.x, dy = u.y - b.y;
            if (dx * dx + dy * dy >= r * r) continue;
            bool seen = false;
            for (int k = 0; k < b.nhit; k++) if (b.hitUnits[k] == (int32_t)i) seen = true;
            if (seen) continue;
            splash(*this, b);
            bulletHit(b, b.x, b.y);
            damageUnit((int32_t)i, b.damage);
            hitStatus(u, d);
            if (!d.pierce) { hit = true; break; }
            if (b.nhit < 6) b.hitUnits[b.nhit++] = (int32_t)i;
            if (d.pierceCap > 0 && b.nhit >= d.pierceCap) { hit = true; break; }
        }
        if (!hit && d.collidesGround) {
            int tx = (int)std::floor(b.x / tilesize + 0.5f), ty = (int)std::floor(b.y / tilesize + 0.5f);
            int bi = buildIndexAt(tx, ty);
            if (bi >= 0 && builds[bi].team != b.team && bi != b.lastBuild) {
                Building& w = builds[bi];
                if (wallCollision(w, b)) {  // false: deflected by a phase wall
                    damageBuilding(bi, b.damage * d.buildingDamageMultiplier);
                    if (d.makeFire && w.alive) createFire(w.tx, w.ty);  // BulletType.hitTile
                    splash(*this, b);
                    bulletHit(b, b.x, b.y);
                    if (!d.pierceBuilding) hit = true; else b.lastBuild = bi;
                }
            }
        }
        if (hit) { if (d.kind != 6) addEffect(b.x, b.y, d.kind == 5 ? 0xffc455 : 0xffd37f, 3, 10, 0); b.alive = false; continue; }
        if (b.time >= d.lifetime) {
            // despawned(): despawnHit when the bullet has splash or lightning
            if (d.splashRadius > 0 || d.lightning > 0) { splash(*this, b); bulletHit(b, b.x, b.y); }
            b.alive = false;
        }
    }
    updatingBullets = false;
    for (auto& nb : pendingBullets) {
        bool placed = false;
        for (auto& o : bullets) if (!o.alive) { o = nb; placed = true; break; }
        if (!placed && bullets.size() <= 400) bullets.push_back(nb);
    }
    pendingBullets.clear();
}

// ---------------------------------------------------------------- units
// the four hitbox corners cover at most 2 x 2 tiles: test each tile once, straight from the tile array
static bool groundBlocked(Game& g, float x, float y, float half) {
    int tx0 = (int)std::floor((x - half) / tilesize + 0.5f), tx1 = (int)std::floor((x + half) / tilesize + 0.5f);
    int ty0 = (int)std::floor((y - half) / tilesize + 0.5f), ty1 = (int)std::floor((y + half) / tilesize + 0.5f);
    if (tx0 < 0 || ty0 < 0 || tx1 >= g.width || ty1 >= g.height) return true;
    for (int ty = ty0; ty <= ty1; ty++)
        for (int tx = tx0; tx <= tx1; tx++) {
            const Tile& t = g.tiles[ty * g.width + tx];
            if (t.env && kBlocks[t.env].type == BType::StaticWall) return true;
            if (kBlocks[t.floor].isDeep) return true;
            if (t.build >= 0) { const Building& b = g.builds[t.build]; if (b.def().solid || b.constructing) return true; }
        }
    return false;
}

static float buildX(const Building& b) { return b.tx * tilesize + (b.def().size % 2 == 0 ? tilesize / 2 : 0); }
static float buildY(const Building& b) { return b.ty * tilesize + (b.def().size % 2 == 0 ? tilesize / 2 : 0); }

void Game::planRally(Unit& u, int start) {
    u.rallyPath.clear();
    u.routedGoal = u.rallyTile;
    u.routeRevision = groundRevision;
    int goal = u.rallyTile;
    if (start < 0 || goal < 0 || goal >= (int)tiles.size() ||
        solid(goal % width, goal / width) || isDeep(goal % width, goal / width)) return;

    // Four neighbours keep a unit from cutting across a wall corner.
    rallyParents.assign(tiles.size(), -1);
    rallyFrontier.clear();
    rallyFrontier.push_back(start);
    rallyParents[start] = start;
    for (size_t i = 0; i < rallyFrontier.size() && rallyParents[goal] < 0; ++i) {
        int current = rallyFrontier[i];
        int x = current % width, y = current / width;
        for (int dir = 0; dir < 4; ++dir) {
            int nx = x + d8x[dir], ny = y + d8y[dir];
            if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
            int next = ny * width + nx;
            if (rallyParents[next] >= 0 || solid(nx, ny) || isDeep(nx, ny)) continue;
            rallyParents[next] = current;
            rallyFrontier.push_back(next);
        }
    }
    if (rallyParents[goal] < 0) return;
    for (int next = goal; next != start; next = rallyParents[next]) u.rallyPath.push_back(next);
    u.rallyPath.push_back(start);
}

void Game::updateUnits(float delta) {
    bool canPlanRally = true;  // bound the search work per tick on Old 3DS
    if (player < 0 || !units[player].alive) {
        player = -1;
        respawnTimer -= delta;
        Building* c = core(TeamSharded);
        if (c && respawnTimer <= 0 && spawnPlayer) {
            // CoreBlock.playerSpawn: the core produces its unit type (alpha for a shard)
            player = spawnUnit(c->block == B_core_foundation ? U_beta : U_alpha, TeamSharded, buildX(*c), buildY(*c));
            if (player >= 0) units[player].isPlayer = true;
        }
    }
    for (size_t i = 0; i < units.size(); i++) {
        Unit& u = units[i];
        if (!u.alive) continue;
        const UnitDef& def = u.def();
        if (u.hitTime > 0) u.hitTime -= delta / 9.f;
        updateStatuses(u, delta);
        if (!u.alive) continue;
        if (def.repairAmount > 0 && (u.repairTimer += delta) >= def.repairReload) {
            // RepairFieldAbility: heal allied units in range (the unit itself included)
            u.repairTimer = 0;
            for (auto& o : units)
                if (o.alive && o.team == u.team && std::hypot(o.x - u.x, o.y - u.y) <= def.repairRange)
                    o.health = std::fmin(o.def().health, o.health + def.repairAmount);
        }
        if (u.isPlayer) continue;  // moved by updatePlayer()
        if (u.team == TeamSharded && def.ai == 1 && u.rallyTile < 0) { updateMinerAI(u, (int32_t)i, delta); continue; }
        const uint8_t enemy = u.team == TeamSharded ? TeamCrux : TeamSharded;
        // --- targeting (AIController.findMainTarget / FlyingAI.findMainTarget)
        u.retarget -= delta;
        if (u.retarget <= 0) {
            u.retarget = 20;
            u.targetUnit = -1; u.targetBuild = -1;
            float range = def.range;
            float bestD = range * range; int best = -1;
            for (size_t k = 0; k < units.size(); k++) {
                Unit& o = units[k];
                if (!o.alive || o.team == u.team || o.team == TeamDerelict) continue;
                if (o.def().flying && !def.weapon.bullet.collidesAir) continue;
                float dx = o.x - u.x, dy = o.y - u.y, d2 = dx * dx + dy * dy;
                if (d2 < bestD) { bestD = d2; best = (int)k; }
            }
            u.targetUnit = best;
            if (best < 0) {
                float bd = 1e30f; int bb = -1;
                if (def.flying && u.team == TeamCrux) {
                    // flare: targetFlags = {generator, null}
                    for (size_t k = 0; k < builds.size(); k++) {
                        Building& b = builds[k];
                        if (!b.alive || b.team != TeamSharded) continue;
                        BType bt = b.def().type;  // UnitType.targetFlags: generator / factory
                        if (def.targetFlag == 1 ? bt != BType::ConsumeGen
                            : def.targetFlag == 2 ? (bt != BType::Crafter && bt != BType::UnitFactory && bt != BType::Separator) : true) continue;
                        float dx = buildX(b) - u.x, dy = buildY(b) - u.y, d2 = dx * dx + dy * dy;
                        if (d2 < bd) { bd = d2; bb = (int)k; }
                    }
                }
                if (bb < 0) {
                    float r = range + 8;
                    int rr = (int)(r / tilesize) + 2;
                    int cx = (int)(u.x / tilesize), cy = (int)(u.y / tilesize);
                    int ya = std::max(0, cy - rr), yb = std::min(height - 1, cy + rr);
                    int xa = std::max(0, cx - rr), xb = std::min(width - 1, cx + rr);
                    int32_t lastSeen = -1;
                    for (int y = ya; y <= yb; y++)
                        for (int x = xa; x <= xb; x++) {
                            int bi = tiles[y * width + x].build;
                            if (bi < 0 || bi == lastSeen) continue;  // a multi-tile block is seen once per row run
                            lastSeen = bi;
                            Building& b = builds[bi];
                            if (b.team != enemy) continue;
                            float dx = buildX(b) - u.x, dy = buildY(b) - u.y, d2 = dx * dx + dy * dy;
                            float rb = r + b.def().size * tilesize / 2;
                            // turrets are prioritised (TargetPriority.turret)
                            if (isTurret(b.def().type)) d2 *= 0.5f;
                            if (d2 < rb * rb && d2 < bd) { bd = d2; bb = bi; }
                        }
                }
                if (u.team == TeamCrux && bb < 0) {
                    Building* c = closestCore(TeamSharded, u.x, u.y);
                    if (c && def.flying) bb = c->id;
                }
                u.targetBuild = bb;
            }
        }
        float tgx = 0, tgy = 0; bool hasTarget = false;
        if (u.targetUnit >= 0 && units[u.targetUnit].alive && units[u.targetUnit].team == enemy) { tgx = units[u.targetUnit].x; tgy = units[u.targetUnit].y; hasTarget = true; }
        else if (u.targetBuild >= 0 && builds[u.targetBuild].alive && builds[u.targetBuild].team == enemy) { tgx = buildX(builds[u.targetBuild]); tgy = buildY(builds[u.targetBuild]); hasTarget = true; }
        else { u.targetUnit = u.targetBuild = -1; }

        // --- movement
        float mx = 0, my = 0;
        if (u.team == TeamSharded) {
            // Defend the deployment point until the factory gives a rally position.
            if (u.rallyTile >= 0) {
                int tx = std::lround(u.x / tilesize), ty = std::lround(u.y / tilesize);
                Tile* floor = tile(tx, ty);
                if (!def.flying && canPlanRally &&
                    (u.routedGoal != u.rallyTile || (u.rallyPath.empty() && u.routeRevision != groundRevision))) {
                    planRally(u, floor ? ty * width + tx : -1);
                    canPlanRally = false;
                }
                int waypoint = -1;
                if (def.flying) waypoint = u.rallyTile;
                else if (u.routedGoal == u.rallyTile && !u.rallyPath.empty()) waypoint = u.rallyPath.back();
                if (waypoint >= 0) {
                    float wx = (waypoint % width) * tilesize, wy = (waypoint / width) * tilesize;
                    float dx = wx - u.x, dy = wy - u.y;
                    float distance = std::hypot(dx, dy);
                    float speed = def.speed * u.speedMul;
                    if (!def.flying && floor) speed *= kBlocks[floor->floor].speedMultiplier;
                    float step = std::min(distance, speed * delta);
                    if (distance > 0.f) { mx = dx / distance; my = dy / distance; }
                    bool arrived = step >= distance;
                    float nx = arrived ? wx : u.x + mx * step;
                    float ny = arrived ? wy : u.y + my * step;
                    if (def.flying || !groundBlocked(*this, nx, ny, def.hitSize * 0.33f)) {
                        u.x = nx; u.y = ny;
                        if (!def.flying) u.walkTime += step;
                        if (arrived) {
                            if (!def.flying) u.rallyPath.pop_back();
                            if (waypoint == u.rallyTile) {
                                u.rallyTile = -1;
                                u.routedGoal = -1;
                            }
                        }
                    } else if (u.routeRevision != groundRevision) {
                        // A building crossed the path after the order was issued.
                        u.routedGoal = -1;
                        u.rallyPath.clear();
                    }
                }
            } else if (u.routedGoal >= 0) {
                u.routedGoal = -1;
                u.rallyPath.clear();
            }
            if (def.ai == 2 && u.rallyTile < 0) updateBuilderAI(u, delta);
        } else if (def.flying) {
            // FlyingAI.moveTo(target, range * 0.8)
            float gx = tgx, gy = tgy;
            if (!hasTarget) { Building* c = closestCore(TeamSharded, u.x, u.y); if (c) { gx = buildX(*c); gy = buildY(*c); hasTarget = true; tgx = gx; tgy = gy; } }
            if (hasTarget) {
                float dx = gx - u.x, dy = gy - u.y, dist = std::sqrt(dx * dx + dy * dy);
                float stop = def.ai == 3 ? 0.f : def.range * 0.8f;  // circleTarget: pass over the target
                if (dist > stop) { mx = dx / dist; my = dy / dist; }
            }
            float ax = mx * def.speed * u.speedMul, ay = my * def.speed * u.speedMul;
            u.vx = lerp(u.vx, ax, std::fmin(1.f, def.accel * delta));
            u.vy = lerp(u.vy, ay, std::fmin(1.f, def.accel * delta));
            u.x += u.vx * delta; u.y += u.vy * delta;
        } else {
            // GroundAI: follow the flow field unless the core is within range / 1.3
            Building* c = closestCore(TeamSharded, u.x, u.y);
            bool nearCore = false;
            if (c) {
                float dx = buildX(*c) - u.x, dy = buildY(*c) - u.y;
                float r = def.range / 1.3f + c->def().size * tilesize / 2;
                nearCore = dx * dx + dy * dy < r * r;
                if (nearCore) { tgx = buildX(*c); tgy = buildY(*c); hasTarget = true; u.targetBuild = c->id; }
            }
            int tx = (int)std::floor(u.x / tilesize + 0.5f), ty = (int)std::floor(u.y / tilesize + 0.5f);
            if (!nearCore && !flowCost.empty() && tx >= 0 && ty >= 0 && tx < width && ty < height) {
                int cur = flowCost[ty * width + tx];
                int bx = tx, by = ty, bc = cur < 0 ? 1 << 30 : cur;
                for (int k = 0; k < 8; k++) {
                    int nx = tx + d8x[k], ny = ty + d8y[k];
                    if (nx < 0 || ny < 0 || nx >= width || ny >= height) continue;
                    int fc = flowCost[ny * width + nx];
                    if (fc < 0) continue;
                    if (k >= 4) {  // no diagonal corner cutting
                        if (flowCost[ty * width + nx] < 0 || flowCost[ny * width + tx] < 0) continue;
                    }
                    if (fc < bc) { bc = fc; bx = nx; by = ny; }
                }
                float gx = bx * tilesize - u.x, gy = by * tilesize - u.y;
                float dist = std::sqrt(gx * gx + gy * gy);
                if (dist > 0.5f) { mx = gx / dist; my = gy / dist; }
            }
            Tile* ft = tile(tx, ty);
            float sm = ft ? kBlocks[ft->floor].speedMultiplier : 1.f;
            sm *= u.speedMul;  // StatusComp.speedMultiplier
            float vx = mx * def.speed * sm * delta, vy = my * def.speed * sm * delta;
            float half = def.hitSize * 0.33f;
            bool movedX = false, movedY = false;
            if (vx != 0 && !groundBlocked(*this, u.x + vx, u.y, half)) { u.x += vx; movedX = true; }
            if (vy != 0 && !groundBlocked(*this, u.x, u.y + vy, half)) { u.y += vy; movedY = true; }
            if ((vx != 0 || vy != 0) && !movedX && !movedY) {
                // wedged on a wall corner: re-centre on the current tile (EntityCollisions slides along walls)
                float step = def.speed * sm * delta;
                float cxw = tx * tilesize, cyw = ty * tilesize;
                float nx = approach(u.x, cxw, step), ny = approach(u.y, cyw, step);
                if (!groundBlocked(*this, nx, u.y, half)) u.x = nx;
                if (!groundBlocked(*this, u.x, ny, half)) u.y = ny;
            } else if (mx != 0 && my == 0 && !movedX) {
                u.y = approach(u.y, ty * tilesize, def.speed * sm * delta);
            } else if (my != 0 && mx == 0 && !movedY) {
                u.x = approach(u.x, tx * tilesize, def.speed * sm * delta);
            }
            if (mx != 0 || my != 0) u.walkTime += delta * def.speed;
            // blocked by a player building: attack it (bullets collide with buildings)
            if (!hasTarget) {
                int ax = (int)std::floor((u.x + mx * tilesize) / tilesize + 0.5f), ay = (int)std::floor((u.y + my * tilesize) / tilesize + 0.5f);
                int bi = buildIndexAt(ax, ay);
                if (bi >= 0 && builds[bi].team == TeamSharded) { u.targetBuild = bi; tgx = buildX(builds[bi]); tgy = buildY(builds[bi]); hasTarget = true; }
            }
        }
        // --- rotation & weapons
        float faceAngle = hasTarget ? angleDeg(tgx - u.x, tgy - u.y) : (mx != 0 || my != 0) ? angleDeg(mx, my) : u.rotation;
        u.rotation = moveToward(u.rotation, faceAngle, def.rotateSpeed * delta);
        float period = def.weapon.mirror ? def.weapon.reload / 2 : def.weapon.reload;
        u.reload[0] -= delta * u.reloadMul;
        const BulletDef& wb = def.weapon.bullet;
        bool armed = wb.damage > 0 || wb.splashDamage > 0;
        if (armed && hasTarget && u.reload[0] <= 0) {
            float dx = tgx - u.x, dy = tgy - u.y;
            // bombs (BombBulletType) drop straight down: only over the target (bullet range + its size)
            float r = wb.kind == 7 ? wb.splashRadius + def.hitSize : def.range + 8;
            if (dx * dx + dy * dy <= r * r && (wb.kind == 7 || angleDist(u.rotation, faceAngle) < 25)) {
                float side = def.weapon.mirror ? (u.side ? 1.f : -1.f) : 0.f;
                u.side ^= 1;
                float rad = (u.rotation - 90) * 0.0174533f;
                float ox = def.weapon.x * side, oy = def.weapon.y;
                float sx = u.x + ox * std::cos(rad) - oy * std::sin(rad);
                float sy = u.y + ox * std::sin(rad) + oy * std::cos(rad);
                createBullet(def.weapon.bullet, u.team, sx, sy, angleDeg(tgx - sx, tgy - sy), (int32_t)i, tgx, tgy);
                u.reload[0] = period;
            }
        }
    }
    // separation (unit physics, same layer only): neighbours from the unit grid, pairs i < j in index order
    buildUnitGrid();
    int32_t near[64];
    for (size_t i = 0; i < units.size(); i++) {
        Unit& a = units[i];
        if (!a.alive) continue;
        int nn = 0;
        forUnitsNear(a.x, a.y, a.def().hitSize + 12.f, [&](int32_t j) { if (j > (int32_t)i && nn < 64) near[nn++] = j; });
        for (int k = 0; k < nn; k++) {
            size_t j = (size_t)near[k];
            Unit& b = units[j];
            if (!b.alive || a.def().flying != b.def().flying) continue;
            bool alliedGround = a.team == TeamSharded && b.team == TeamSharded && !a.def().flying;
            bool movingA = alliedGround && a.rallyTile >= 0;
            bool movingB = alliedGround && b.rallyTile >= 0;
            if (movingA && movingB) continue;  // do not push a squad sideways out of a narrow passage
            float dx = b.x - a.x, dy = b.y - a.y, d2 = dx * dx + dy * dy;
            if (alliedGround && !movingA && !movingB && d2 <= 0.0001f) {
                dx = 0.02f; d2 = dx * dx;  // allow units that arrived at the same point to spread
            }
            float r = (a.def().hitSize + b.def().hitSize) * 0.5f;
            if (d2 < r * r && d2 > 0.0001f) {
                float d = std::sqrt(d2), push = (r - d) * 0.25f;
                float px = dx / d * push, py = dy / d * push;
                if (!movingA && !a.isPlayer && (a.def().flying || !groundBlocked(*this, a.x - px, a.y - py, a.def().hitSize * 0.33f))) { a.x -= px; a.y -= py; }
                if (!movingB && !b.isPlayer && (b.def().flying || !groundBlocked(*this, b.x + px, b.y + py, b.def().hitSize * 0.33f))) { b.x += px; b.y += py; }
            }
        }
    }
}

// ---------------------------------------------------------------- support AIs
static void flyToward(Unit& u, float gx, float gy, float stop, float delta) {
    const UnitDef& d = u.def();
    float dx = gx - u.x, dy = gy - u.y, dist = std::sqrt(dx * dx + dy * dy);
    float mx = 0, my = 0;
    if (dist > stop && dist > 0.01f) { mx = dx / dist; my = dy / dist; }
    u.vx = lerp(u.vx, mx * d.speed * u.speedMul, std::fmin(1.f, d.accel * delta));
    u.vy = lerp(u.vy, my * d.speed * u.speedMul, std::fmin(1.f, d.accel * delta));
    u.x += u.vx * delta; u.y += u.vy * delta;
    if (mx != 0 || my != 0) u.rotation = moveToward(u.rotation, angleDeg(mx, my), d.rotateSpeed * delta);
}

// MinerAI: mine the ported ore the core has least of, return to the core when the stack is full
void Game::updateMinerAI(Unit& u, int32_t idx, float delta) {
    (void)idx;
    const UnitDef& d = u.def();
    Building* c = closestCore(u.team, u.x, u.y);
    if (!c) return;
    if (oreIndexDirty) {  // BlockIndexer ore lists: overlay ores of UnitType.mineItems
        for (auto& v : oreTiles) v.clear();
        for (int i = 0; i < width * height; i++)
            if (tiles[i].ore && kBlocks[tiles[i].ore].itemDrop >= 0) oreTiles[kBlocks[tiles[i].ore].itemDrop].push_back(i);
        oreIndexDirty = false;
    }
    float cx = c->tx * tilesize + (c->def().size % 2 == 0 ? tilesize / 2 : 0), cy = c->ty * tilesize + (c->def().size % 2 == 0 ? tilesize / 2 : 0);
    if (u.mining) {
        if ((u.retarget -= delta) <= 0 || u.mineItem < 0) {
            u.retarget = 60;
            static const int16_t mineItems[] = {I_copper, I_lead, I_titanium, I_thorium};  // UnitType.mineItems
            int best = -1;
            for (int16_t it : mineItems)
                if (kItems[it].hardness <= d.mineTier && !oreTiles[it].empty() && (best < 0 || c->items.amount[it] < c->items.amount[best])) best = it;
            if (best != u.mineItem) { u.mineItem = (int8_t)best; u.mineTile = -1; }
        }
        if (u.mineItem < 0) { flyToward(u, cx, cy, d.range, delta); return; }
        if (u.stackAmount >= d.itemCapacity || (u.stackItem >= 0 && u.stackItem != u.mineItem)) { u.mining = false; u.mineTile = -1; return; }
        if (u.mineTile < 0 || !canMine(u, u.mineTile)) {  // indexer.findClosestOre
            float bd = 1e30f; int bt = -1;
            for (int32_t t : oreTiles[u.mineItem]) {
                if (tiles[t].build >= 0) continue;
                float dx = (t % width) * tilesize - u.x, dy = (t / width) * tilesize - u.y, d2 = dx * dx + dy * dy;
                if (d2 < bd) { bd = d2; bt = t; }
            }
            u.mineTile = -1;
            if (bt < 0) return;
            float ox = (bt % width) * tilesize, oy = (bt / width) * tilesize;
            if (bd > mineRange * mineRange) { flyToward(u, ox, oy, mineRange / 2.f, delta); return; }
            u.mineTile = bt;
        }
        float ox = (u.mineTile % width) * tilesize, oy = (u.mineTile / width) * tilesize;
        flyToward(u, ox, oy, mineRange / 2.f, delta);
        updateMining(u, delta);
    } else {
        u.mineTile = -1;
        float r = d.range + c->def().size * tilesize / 2.f;
        if ((cx - u.x) * (cx - u.x) + (cy - u.y) * (cy - u.y) <= r * r) {
            for (int k = 0; k < u.stackAmount; k++) handleItem(*c, *c, u.stackItem);  // Call.transferItemTo
            u.stackAmount = 0; u.stackItem = -1; u.mining = true;
        }
        flyToward(u, cx, cy, d.range / 1.8f, delta);  // circle(core, range / 1.8)
    }
}

// BuilderAI (rebuild command): rebuild destroyed blocks, help with queued plans, else follow the player
void Game::updateBuilderAI(Unit& u, float delta) {
    Building* c = core(u.team);
    if (!c) return;
    if (plans.empty()) {
        while (!broken.empty()) {
            Broken r = broken.front();
            broken.erase(broken.begin());
            const BlockDef& d = kBlocks[r.block];
            bool afford = true;  // BuilderAI: core.items.has(block.requirements)
            for (int i = 0; i < d.nreq; i++) if (!c->items.has(d.req[i].item, d.req[i].amount)) afford = false;
            if (!afford || !validPlace(r.block, r.tx, r.ty, r.rotation, u.team, false)) continue;
            plans.push_back({r.tx, r.ty, r.block, r.rotation, false});
            break;
        }
    }
    if (!plans.empty()) {
        const BuildPlan& p = plans.front();
        float off = kBlocks[p.block].size % 2 == 0 ? tilesize / 2 : 0;
        flyToward(u, p.tx * tilesize + off, p.ty * tilesize + off, buildRange * 0.5f, delta);
        updateBuilder(u, delta);
        return;
    }
    if (player >= 0 && units[player].alive) flyToward(u, units[player].x, units[player].y, 40.f, delta);
}

// ---------------------------------------------------------------- player
bool Game::canMine(const Unit& u, int tileIdx) {
    if (tileIdx < 0 || tileIdx >= width * height) return false;
    Tile& t = tiles[tileIdx];
    if (t.build >= 0 || (t.env && kBlocks[t.env].type == BType::StaticWall)) return false;
    int item = -1;
    if (t.ore && kBlocks[t.ore].itemDrop >= 0) item = kBlocks[t.ore].itemDrop;
    else if (kBlocks[t.floor].itemDrop >= 0 && kBlocks[t.floor].itemDrop != I_sand) item = kBlocks[t.floor].itemDrop;  // playerUnmineable
    if (item < 0) return false;
    return u.def().mineTier >= kItems[item].hardness;
}

void Game::updateMining(Unit& u, float delta) {
    if (u.mineTile < 0) return;
    float mx = (u.mineTile % width) * tilesize, my = (u.mineTile / width) * tilesize;
    float dx = mx - u.x, dy = my - u.y;
    if (!canMine(u, u.mineTile) || dx * dx + dy * dy > mineRange * mineRange) { u.mineTile = -1; u.mineTimer = 0; return; }
    Tile& t = tiles[u.mineTile];
    int item = (t.ore && kBlocks[t.ore].itemDrop >= 0) ? kBlocks[t.ore].itemDrop : kBlocks[t.floor].itemDrop;
    u.mineTimer += delta * u.def().mineSpeed;
    if (u.mineTimer > 50.f + kItems[item].hardness * 15.f) {
        u.mineTimer = 0;
        Building* c = closestCore(u.team, u.x, u.y);
        float cx = c ? buildX(*c) - u.x : 1e9f, cy = c ? buildY(*c) - u.y : 1e9f;
        if (u.isPlayer && c && cx * cx + cy * cy <= mineTransferRange * mineTransferRange) {
            handleItem(*c, *c, item);  // offloadImmediately for player units
            addEffect(mx, my, kItems[item].color, 2, 12, 0);
        } else if ((u.stackItem == item || u.stackItem < 0) && u.stackAmount < u.def().itemCapacity) {
            u.stackItem = (int16_t)item; u.stackAmount++;
        } else {
            u.mineTile = -1;
        }
    }
}

bool Game::canQueueBuild(int tx, int ty, int16_t block, uint8_t rotation) {
    if (block <= 0 || block >= BLOCK_COUNT || !kBlocks[block].buildable) return false;
    int x0, y0, x1, y1;
    linkedTiles(block, tx, ty, x0, y0, x1, y1);
    for (const BuildPlan& p : plans) {
        // Editing a plan in place may change its rotation or replace its block.
        if (p.tx == tx && p.ty == ty && kBlocks[p.block].size == kBlocks[block].size) continue;
        int px0, py0, px1, py1;
        linkedTiles(p.block, p.tx, p.ty, px0, py0, px1, py1);
        if (x0 <= px1 && px0 <= x1 && y0 <= py1 && py0 <= y1) return false;
    }
    const Building* b = buildAt(tx, ty);
    if (b && b->team == TeamSharded && b->tx == tx && b->ty == ty && b->block == block)
        return !b->deconstructing;
    return validPlace(block, tx, ty, rotation, TeamSharded);
}

bool Game::queuePlan(int tx, int ty, int16_t block, uint8_t rotation, bool breaking) {
    Building* b = buildAt(tx, ty);
    if (breaking && !b) {
        // Cancel an unstarted plan from any tile in its footprint.
        for (auto it = plans.begin(); it != plans.end(); ++it) {
            int x0, y0, x1, y1;
            linkedTiles(it->block, it->tx, it->ty, x0, y0, x1, y1);
            if (tx >= x0 && tx <= x1 && ty >= y0 && ty <= y1) {
                plans.erase(it);
                return true;
            }
        }
        return false;
    }
    if (!breaking && block > 0 && block < BLOCK_COUNT && kBlocks[block].type == BType::Core) {
        // CoreBlock.placeBegan: a core upgrade is instant, paid by the core (no construction site)
        if (!kBlocks[block].buildable || !validPlace(block, tx, ty, rotation, TeamSharded)) return false;
        Building* c = buildAt(tx, ty);
        const BlockDef& d = kBlocks[block];
        for (int i = 0; i < d.nreq; i++) if (!c->items.has(d.req[i].item, d.req[i].amount)) return false;
        for (int i = 0; i < d.nreq; i++) c->items.remove(d.req[i].item, d.req[i].amount);
        int nb = addBuilding(block, tx, ty, TeamSharded, 0);
        powerGraphsDirty = true; flowDirty = true;
        return nb >= 0;
    }
    if (breaking) {
        if (b->team != TeamSharded || b->def().type == BType::Core) return false;
        tx = b->tx; ty = b->ty; block = b->block; rotation = b->rotation;
    } else if (!canQueueBuild(tx, ty, block, rotation)) {
        return false;
    }

    auto existing = std::find_if(plans.begin(), plans.end(), [&](const BuildPlan& p) {
        return p.tx == tx && p.ty == ty;
    });
    if (!breaking && b && b->block == block && b->tx == tx && b->ty == ty) {
        if (kBlocks[block].rotate && b->rotation != rotation) { b->rotation = rotation; refreshAround(b->id); }
        if (!b->constructing) {
            if (existing != plans.end()) plans.erase(existing);
            return true;
        }
    }
    BuildPlan next{tx, ty, block, rotation, breaking};
    if (existing != plans.end()) *existing = next;
    else plans.push_back(next);
    return true;
}

// BuilderComp.update + ConstructBlock.construct / deconstruct
void Game::updateBuilder(Unit& u, float delta) {
    if (plans.empty()) return;
    Building* c = core(u.team);
    if (!c) return;
    // pick the first plan in range
    size_t pi = plans.size();
    for (size_t i = 0; i < plans.size(); i++) {
        float dx = plans[i].tx * tilesize - u.x, dy = plans[i].ty * tilesize - u.y;
        if (dx * dx + dy * dy <= buildRange * buildRange) { pi = i; break; }
    }
    if (pi == plans.size()) return;
    BuildPlan p = plans[pi];
    int bi = buildIndexAt(p.tx, p.ty);
    if (p.breaking) {
        if (bi < 0 || builds[bi].team != u.team) { plans.erase(plans.begin() + pi); return; }
        Building& b = builds[bi];
        if (!b.constructing) {
            if (!b.def().solid) ++groundRevision;
            b.constructing = true; b.deconstructing = true; b.buildProgress = 1.f;
            b.constructBlock = b.block;
            for (int i = 0; i < 4; i++) { b.accumulator[i] = 0; b.totalAcc[i] = 0; }
            powerGraphsDirty = true; refreshAround(bi);
        }
        const BlockDef& d = kBlocks[b.constructBlock];
        float bs = 1.f / std::fmax(1.f, d.buildCost) * u.def().buildSpeed * delta;
        float clamped = std::fmin(bs, b.buildProgress);
        for (int i = 0; i < d.nreq; i++) {
            float req = (float)d.req[i].amount;
            b.accumulator[i] += std::fmin(clamped * deconstructRefund * req, deconstructRefund * req - b.totalAcc[i]);
            b.totalAcc[i] = std::fmin(b.totalAcc[i] + req * clamped * deconstructRefund, req);
            int acc = (int)b.accumulator[i];
            if (acc > 0) { c->items.add(d.req[i].item, acc); b.accumulator[i] -= acc; }
        }
        b.buildProgress = std::clamp(b.buildProgress - bs, 0.f, 1.f);
        if (b.buildProgress <= 0) {
            plans.erase(plans.begin() + pi);
            removeBuilding(bi, false);
        }
        return;
    }
    // start construction on a free tile, or replace (Block.canReplace: conveyor upgrade)
    if (bi < 0 || (builds[bi].block != p.block && !builds[bi].constructing)) {
        if (!validPlace(p.block, p.tx, p.ty, p.rotation, u.team)) { plans.erase(plans.begin() + pi); return; }
        bi = addBuilding(p.block, p.tx, p.ty, u.team, p.rotation);
        Building& nb = builds[bi];
        if (!nb.def().solid) ++groundRevision;
        nb.constructing = true; nb.buildProgress = 0; nb.constructBlock = p.block;
        nb.health = 10;
        powerGraphsDirty = true;
        refreshAround(bi);
    }
    Building& b = builds[bi];
    if (!b.constructing || b.block != p.block) {
        plans.erase(plans.begin() + pi);
        return;
    }
    const BlockDef& d = b.def();
    float amount = 1.f / std::fmax(1.f, d.buildCost) * u.def().buildSpeed * delta;
    // checkRequired(core.items, amount, remove)
    auto checkRequired = [&](float maxProgress, bool remove) {
        if (infiniteResources()) return maxProgress;  // Rules.infiniteResources: construction is free
        for (int i = 0; i < d.nreq; i++) {
            int required = (int)b.accumulator[i];
            int have = c->items.amount[d.req[i].item];
            if (have == 0 && d.req[i].amount != 0) maxProgress = 0;
            else if (required > 0) {
                int maxUse = std::min(required, have);
                float fraction = maxUse / (float)required;
                maxProgress = std::fmin(maxProgress, maxProgress * fraction);
                b.accumulator[i] -= maxUse;
                if (remove) c->items.remove(d.req[i].item, maxUse);
            }
        }
        return maxProgress;
    };
    float maxProgress = checkRequired(amount, false);
    for (int i = 0; i < d.nreq; i++) {
        float req = (float)d.req[i].amount;
        b.accumulator[i] += std::fmin(req * maxProgress, req - b.totalAcc[i] + 0.00001f);
        b.totalAcc[i] = std::fmin(b.totalAcc[i] + req * maxProgress, req);
    }
    maxProgress = checkRequired(maxProgress, true);
    b.buildProgress = std::clamp(b.buildProgress + maxProgress, 0.f, 1.f);
    b.health = std::fmax(b.health, d.health * b.buildProgress);
    if (b.buildProgress >= 1.f) {
        b.constructing = false;
        if (!d.solid) ++groundRevision;
        b.health = d.health;
        plans.erase(plans.begin() + pi);
        refreshAround(bi);
        if (d.type == BType::Bridge || d.type == BType::LiquidBridge) {
            // ItemBridge.lastBuild: link the previous bridge to this one when aligned and in range
            if (lastBridge >= 0 && lastBridge != bi && builds[lastBridge].alive && builds[lastBridge].block == b.block) {
                Building& lb = builds[lastBridge];
                int dx = b.tx - lb.tx, dy = b.ty - lb.ty;
                if ((dx == 0) != (dy == 0) && std::abs(dx + dy) <= (int)d.range && lb.link < 0)
                    lb.link = b.ty * width + b.tx;
            }
            lastBridge = bi;
        }
        autoLinkPower(bi);
        powerGraphsDirty = true;
    }
}

void Game::updatePlayer(float delta, float moveX, float moveY) {
    if (player < 0 || !units[player].alive) return;
    Unit& u = units[player];
    const UnitDef& def = u.def();
    float len = std::sqrt(moveX * moveX + moveY * moveY);
    if (len > 0.2f) autoX = autoY = -1;  // the stick takes over
    if (autoX >= 0 && len <= 0.2f) {
        float dx = autoX - u.x, dy = autoY - u.y, d = std::sqrt(dx * dx + dy * dy);
        if (d < tilesize) autoX = autoY = -1;
        else { moveX = dx / d; moveY = dy / d; len = 1; }
    }
    if (len > 1) { moveX /= len; moveY /= len; }
    // UnitComp.moveAt with accel / drag (flying core unit)
    float tx = moveX * def.speed, ty = moveY * def.speed;
    u.vx = lerp(u.vx, tx, std::fmin(1.f, def.accel * delta));
    u.vy = lerp(u.vy, ty, std::fmin(1.f, def.accel * delta));
    u.x = std::clamp(u.x + u.vx * delta, 0.f, (width - 1) * tilesize);
    u.y = std::clamp(u.y + u.vy * delta, 0.f, (height - 1) * tilesize);
    if (len > 0.1f) u.rotation = moveToward(u.rotation, angleDeg(moveX, moveY), def.rotateSpeed * delta);
    updateBuilder(u, delta);
    updateMining(u, delta);
    // drop a carried stack into the core when close (InputHandler.transferInventory)
    if (u.stackAmount > 0) {
        Building* c = closestCore(u.team, u.x, u.y);
        if (c) {
            float dx = buildX(*c) - u.x, dy = buildY(*c) - u.y;
            if (dx * dx + dy * dy < mineTransferRange * mineTransferRange) {
                for (int k = 0; k < u.stackAmount; k++) handleItem(*c, *c, u.stackItem);
                u.stackAmount = 0; u.stackItem = -1;
            }
        }
    }
    // auto-target for the player weapon (mobile style auto-aim)
    u.reload[0] -= delta;
    if (u.reload[0] <= 0 && plans.empty()) {
        float r = def.range; float bd = r * r; int best = -1;
        for (size_t k = 0; k < units.size(); k++) {
            Unit& o = units[k];
            if (!o.alive || o.team != TeamCrux) continue;
            float dx = o.x - u.x, dy = o.y - u.y, d2 = dx * dx + dy * dy;
            if (d2 < bd) { bd = d2; best = (int)k; }
        }
        if (best >= 0) {
            Unit& o = units[best];
            createBullet(def.weapon.bullet, u.team, u.x, u.y, angleDeg(o.x - u.x, o.y - u.y), player, o.x, o.y);
            u.reload[0] = def.weapon.mirror ? def.weapon.reload / 2 : def.weapon.reload;
        }
    }
}

}  // namespace mdt

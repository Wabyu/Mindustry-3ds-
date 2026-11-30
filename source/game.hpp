// Native simulation of a subset of Mindustry, ported from upstream Java logic.
// Platform independent: compiled for the 3DS and for host tests.
#pragma once
#include <algorithm>
#include <cstdint>
#include <cmath>
#include <string>
#include <vector>
#include <deque>
#include "content_gen.hpp"

namespace mdt {

enum Team : uint8_t { TeamDerelict = 0, TeamSharded = 1, TeamCrux = 2 };

struct Tile {
    uint16_t floor = 0, ore = 0, env = 0;  // env: static wall / prop block id
    int32_t build = -1;                     // index in Game::builds, -1 none
};

struct ItemModule {
    int32_t amount[ITEM_COUNT] = {};
    int32_t total = 0;
    bool has(int i, int n = 1) const { return amount[i] >= n; }
    void add(int i, int n) { amount[i] += n; total += n; }
    void remove(int i, int n) { amount[i] -= n; total -= n; }
    int first() const { for (int i = 0; i < ITEM_COUNT; i++) if (amount[i] > 0) return i; return -1; }
};

struct AmmoEntry { int16_t item; int32_t amount; };

struct Building {
    bool alive = false;
    int32_t id = -1;
    int16_t block = 0;
    uint8_t team = 0, rotation = 0;
    int tx = 0, ty = 0;           // centre tile
    float health = 0;
    ItemModule items;
    std::vector<int32_t> proximity;
    int cdump = 0;
    float dumpTimer = 0;
    float efficiency = 1, optionalEfficiency = 0;
    bool sleeping = false;
    // Conveyor (Conveyor.ConveyorBuild)
    int len = 0, mid = 0;
    int16_t ids[3] = {-1, -1, -1};
    float xs[3] = {}, ys[3] = {};
    float minitem = 1, clogHeat = 0;
    int32_t next = -1;
    bool aligned = false;
    uint8_t blendbits = 0, blending = 0; int8_t blendsclx = 1, blendscly = 1;  // Autotiler results
    // StackConveyor: state (0 move, 1 load, 2 unload), blendprox; link = source tile, progress = cooldown
    uint8_t stackState = 0, blendprox = 0; bool proxUpdating = false;
    // Router / sorter
    int16_t lastItem = -1;
    int32_t lastInput = -1;    // tile index
    float time = 0;
    int16_t sortItem = -1;
    // Junction buffers: 4 directions x capacity, (item, insertion time)
    std::vector<int16_t> jitem[4];
    std::vector<float> jtime[4];
    // Bridge (BufferedItemBridge)
    int32_t link = -1;        // tile index of linked bridge
    std::vector<int16_t> bufItem; std::vector<float> bufTime;
    // Drill / crafter
    float progress = 0, warmup = 0, timeDrilled = 0, totalProgress = 0;
    int16_t dominantItem = -1; int dominantItems = 0;
    bool factorySelected = false, payloadReady = false;
    int8_t plan = 0;               // UnitFactory.currentPlan (when factorySelected)
    int16_t payloadUnit = -1;      // Reconstructor payload (unit type)
    int32_t rallyTile = -1;
    // Generator
    float generateTime = 0, productionEfficiency = 0;
    // Liquids (LiquidModule, single current liquid: enough while only water is ported)
    int16_t liquid = -1;
    float liquidAmount = 0, smoothLiquid = 0;
    int16_t pumpDrop = -1; float pumpTiles = 0;
    int16_t outLiquid = -1; float outAmount = 0;  // GenericCrafter.outputLiquid slot
    float heat = 0;                               // NuclearReactor
    float attrsum = 0;                            // AttributeCrafter.attrsum  // Pump.onProximityUpdate: liquidDrop, amount
    // Power
    int32_t graph = -1;
    std::vector<int32_t> links;  // power node lasers (building indices)
    float powerStored = 0;       // battery
    float powerStatus = 0;       // satisfaction for consumers
    // Turret
    float turretRotation = 90, reloadCounter = 0, recoil = 0;
    std::vector<AmmoEntry> ammo; int totalAmmo = 0;
    int32_t targetUnit = -1, targetBuild = -1;
    float targetTimer = 0;
    int shotCounter = 0;
    int queued = 0; float shotTimer = 0, aimX = 0, aimY = 0;   // ShootPattern: bullets still to fire (shotDelay / firstShotDelay)
    float strength = 0, coolMul = 1;       // TractorBeamTurret
    // Overdrive (Building.applyBoost) and projectors (MendProjector / OverdriveProjector / ForceProjector)
    float timeScale = 1, timeScaleDuration = 0;
    float charge = 0, phaseHeat = 0, buildup = 0, radscl = 0, shieldHit = 0, useTimer = 0;
    bool broken = false;
    float flash = 0;                       // Wall.flashHit / hit
    // Construction (ConstructBlock)
    bool constructing = false;
    float buildProgress = 1;
    float accumulator[4] = {}, totalAcc[4] = {};
    int16_t constructBlock = -1;
    bool deconstructing = false;

    const BlockDef& def() const { return kBlocks[block]; }
};

struct Unit {
    bool alive = false;
    int16_t type = 0;
    uint8_t team = 0;
    float x = 0, y = 0, vx = 0, vy = 0, rotation = 90;
    float health = 0, shield = 0;
    float reload[2] = {0, 0}; int side = 0;
    float weaponRotation = 0;
    int32_t targetUnit = -1, targetBuild = -1;
    float retarget = 0;
    // mining / items
    int16_t stackItem = -1; int stackAmount = 0;
    int32_t mineTile = -1; float mineTimer = 0;
    float walkTime = 0;
    int32_t rallyTile = -1;
    int32_t routedGoal = -1;
    uint32_t routeRevision = 0;
    std::vector<int32_t> rallyPath;
    float repairTimer = 0;         // RepairFieldAbility
    int8_t mineItem = -1;          // MinerAI.targetItem
    bool mining = true;            // MinerAI.mining (false: returning to the core)
    bool isPlayer = false;
    float hitTime = 0;
    // StatusComp: active effects and the multipliers they give this tick
    struct StatusEntry { int8_t id; float time; } statuses[4];
    uint8_t nstatus = 0;
    float speedMul = 1, healthMul = 1, damageMul = 1, reloadMul = 1;
    const UnitDef& def() const { return kUnits[type]; }
};

struct Bullet {
    bool alive = false;
    uint8_t team = 0;
    float x = 0, y = 0, vx = 0, vy = 0, time = 0;
    float targetX = 0, targetY = 0;  // artillery aim point
    BulletDef def{};
    int32_t owner = -1;  // unit index (-1 building)
    float damage = 0;    // Bullet.damage (point defense and pierce reduce it)
    float rotation = 0;
    int32_t hitUnits[6]; uint8_t nhit = 0;  // Bullet.collided (pierce)
    int32_t lastBuild = -1;                 // building pierced last (pierceBuilding)
};

// Fires.create / FireComp
struct Fire { int32_t tile; float time, lifetime, damageTimer, spreadTimer, warmup, anim; };
// Fx.lightning polyline
struct Bolt { float x[14], y[14]; uint8_t n; float time, life; uint32_t color; };

struct BuildPlan {
    int tx, ty; int16_t block; uint8_t rotation; bool breaking;
};

// mindustry.game.Schematic: blocks relative to the lower-left corner of a w x h area
struct Schematic {
    struct Tile { int16_t dx, dy; int16_t block; uint8_t rotation; };
    int w = 0, h = 0;
    std::vector<Tile> tiles;
    bool empty() const { return tiles.empty(); }
};
Schematic rotateSchematic(const Schematic& s);  // Schematic.rotate: 90 degrees counter-clockwise

// mindustry.game.MapObjectives (classes used by the Serpulo sector maps)
struct Objective {
    enum Kind : uint8_t { Item, BuildCount, CoreItem, Timer, DestroyUnits, Flag };
    uint8_t kind = 0; int16_t target = -1; int32_t count = 1; float duration = 0;
    uint8_t flags = 0;    // 1 spawnWave, 2 allowWaves (flagsAdded)
    uint8_t flag = 0;     // Flag objective: 1 duoAmmo, 2 scatterAmmo (set by world processors upstream)
    std::vector<uint8_t> parents;
    std::string marker, text;  // bundle keys of the first marker and of the objective text
    bool done = false; float countup = 0;
};

struct SpawnGroupDef {
    int16_t type; int begin, end, spacing, amount, max;
    float scaling, shields, shieldScaling;
    int getSpawned(int wave) const;
    float getShield(int wave) const { return std::fmax(shields + shieldScaling * (wave - begin), 0.f); }
};

// mindustry.world.meta.BlockStatus + the reason shown to the player
enum class Status : uint8_t { Active, NoOutput, NoInput, Constructing };
enum class Reason : uint8_t {
    None, NoFuel, NoPower, LowPower, MissingItem, OutputFull, NoOre, NoAmmo,
    Charging, Discharging, BatteryFull, BatteryEmpty, Unpowered,
    MissingLiquid, LiquidFull, NoLiquidFloor, Overheat,
    ShieldBroken, NoPlan, AwaitDeployment
};
struct StatusInfo { Status status; Reason reason; int16_t item; float value; };

// per power graph totals of the last update, per tick (PowerGraph.update)
struct GraphStats { float produced = 0, needed = 0, stored = 0, capacity = 0, batteryDelta = 0, satisfaction = 0; int members = 0; };

struct Effect { float x, y, time, life, size; uint32_t color; uint8_t kind; float angle = 0, len = 0; };

enum class GameState : uint8_t { Playing, Won, Lost };

// identity of a terrain for the renderer's floor cache (App::drawWorld)
inline uint32_t newMapSerial() { static uint32_t n = 0; return ++n; }

class Game {
    std::vector<int32_t> rallyParents, rallyFrontier;
    void planRally(Unit& u, int start);
public:
    int width = 0, height = 0;
    std::vector<Tile> tiles;
    // static terrain (floor, ore, walls, props) identity: new for each Game and each map load.
    // Tiles whose env changes afterwards (props replaced by a building) are listed in envChanged
    // for the renderer, which drains it.
    uint32_t mapSerial = newMapSerial();
    std::vector<int> envChanged;
    std::deque<Building> builds;  // deque: references stay valid when buildings are added
    std::vector<int32_t> freeBuilds;
    std::vector<Unit> units;
    std::vector<Bullet> bullets;
    std::vector<Bullet> pendingBullets;  // created while updateBullets iterates (lightning nodes)
    bool updatingBullets = false;
    std::vector<Effect> effects;
    std::vector<BuildPlan> plans;
    std::vector<std::pair<int, int>> spawns;
    std::vector<SpawnGroupDef> waves;
    std::string mapName;
    int sector = 0;

    // rules / state (mindustry.game.Rules, GameState)
    float waveSpacing = 7200, wavetime = 0;
    bool waveTimer = true, wavesEnabled = true;
    int wave = 1;
    int winWave = 0;
    float tick = 0;
    GameState state = GameState::Playing;
    int32_t player = -1;
    bool spawnPlayer = true;
    float respawnTimer = 0;
    float flowTimer = 0;
    bool flowDirty = true;
    float deconstructRefund = 0.5f;

    // pathfinding (Pathfinder.fieldCore) for each team that attacks
    std::vector<int32_t> flowCost;   // cost to reach a sharded core, per tile

    bool loadMap(const std::vector<uint8_t>& data, int sectorId);

    Tile* tile(int x, int y) { return (x < 0 || y < 0 || x >= width || y >= height) ? nullptr : &tiles[y * width + x]; }
    Building* buildAt(int x, int y) { Tile* t = tile(x, y); return (t && t->build >= 0) ? &builds[t->build] : nullptr; }
    int buildIndexAt(int x, int y) { Tile* t = tile(x, y); return t ? t->build : -1; }
    bool solid(int x, int y);
    bool solidFor(int x, int y, uint8_t team);
    bool isDeep(int x, int y);
    int drop(int x, int y);  // Tile.drop(): overlay item or floor item

    // building management
    int32_t addBuilding(int16_t block, int tx, int ty, uint8_t team, uint8_t rotation);
    void removeBuilding(int32_t idx, bool destroyed);
    void updateProximity(int32_t idx);
    // Autotiler tiling for a conveyor at (tx, ty); usePlans also counts queued plans (placement preview)
    void conveyorTiling(int tx, int ty, int rotation, uint8_t team, bool usePlans,
                        uint8_t& bits, int8_t& sclx, int8_t& scly, uint8_t& blending);
    void refreshAround(int32_t idx);
    bool validPlace(int16_t block, int tx, int ty, uint8_t rotation, uint8_t team, bool allowReplace = true);
    void linkedTiles(int16_t block, int tx, int ty, int& x0, int& y0, int& x1, int& y1) const;
    Building* core(uint8_t team);
    Building* closestCore(uint8_t team, float x, float y);

    // item logic (Building.acceptItem / handleItem ports)
    bool acceptItem(Building& b, Building& source, int item);
    void handleItem(Building& b, Building& source, int item);
    bool dump(Building& b, int item);
    void offload(Building& b, int item);
    bool put(Building& b, int item);
    int relativeTo(const Building& from, const Building& to) const;

    // simulation
    void update(float delta);
    void updateBuilding(int32_t idx, float delta);
    void updatePower(float delta);
    void rebuildPowerGraphs();
    void autoLinkPower(int32_t idx);
    bool powerGraphsDirty = true;
    std::vector<float> graphSatisfaction;
    std::vector<GraphStats> graphStats;
    StatusInfo status(const Building& b) const;
    // PowerNode.linkValid(this, other, checkMaxNodes)
    bool powerLinkValid(const Building& node, const Building& other, bool checkMaxNodes) const;
    // PowerNode.configure(pos): toggle a laser link; returns true if anything changed
    bool togglePowerLink(int32_t node, int32_t other);
    // PowerNode double tap: link to potential targets, or clear every link
    void autoOrClearLinks(int32_t node);
    // buildings a node placed at (tx, ty) would link to (placement preview)
    std::vector<int32_t> potentialPowerLinks(int16_t block, int tx, int ty, uint8_t team);
    // ItemBridge.linkValid + configure
    bool bridgeLinkValid(const Building& a, const Building& b) const;
    bool toggleBridgeLink(int32_t a, int32_t b);

    // units
    int32_t spawnUnit(int16_t type, uint8_t team, float x, float y);
    void updateFactory(Building& b, float delta);
    void updateReconstructor(Building& b, float delta);
    bool deployUnit(Building& b, int16_t type);  // spawn at the block front (cap, exit and reconstructor checks)
    // destroyed blocks of the player team, rebuilt by BuilderAI units (Teams.TeamData.plans)
    struct Broken { int tx, ty; int16_t block; uint8_t rotation; };
    std::vector<Broken> broken;
    std::vector<int32_t> oreTiles[ITEM_COUNT]; bool oreIndexDirty = true;  // indexer ore lists (MinerAI)
    void updateMinerAI(Unit& u, int32_t idx, float delta);
    void updateBuilderAI(Unit& u, float delta);
    uint32_t groundRevision = 0;
    void updateUnits(float delta);
    void updateBullets(float delta);
    void damageBuilding(int32_t idx, float amount);
    void damageUnit(int32_t idx, float amount);
    void createBullet(const BulletDef& def, uint8_t team, float x, float y, float angle, int32_t owner, float aimX = 0, float aimY = 0);
    void updateFlowField();                // whole field at once (map load, tests)
    // incremental rebuild (Pathfinder runs on a thread upstream): a few thousand tiles per tick,
    // units keep the previous field until the new one is complete
    struct FlowJob {
        bool active = false; int phase = 0; size_t next = 0;
        std::vector<int32_t> cost, dist;
        std::vector<std::pair<int32_t, int32_t>> heap;  // min-heap (distance, tile)
    } flowJob;
    bool stepFlowField(int budget);        // true when the new field was swapped in
    // profiling (console benchmark): microsecond clock and accumulated time per update phase
    uint64_t (*profileClock)() = nullptr;
    uint64_t profile[8] = {}; int profileTicks = 0;
    // uniform grid of units (32 world units per cell), rebuilt before the passes that need neighbours
    std::vector<int32_t> unitGridHead, unitGridNext; int unitGridW = 0, unitGridH = 0;
    void buildUnitGrid();
    template <class F> void forUnitsNear(float x, float y, float r, F f) {
        if (unitGridW == 0) return;
        int x0 = std::max(0, (int)((x - r) / 32.f)), x1 = std::min(unitGridW - 1, (int)((x + r) / 32.f));
        int y0 = std::max(0, (int)((y - r) / 32.f)), y1 = std::min(unitGridH - 1, (int)((y + r) / 32.f));
        for (int cy = y0; cy <= y1; cy++)
            for (int cx = x0; cx <= x1; cx++)
                for (int32_t i = unitGridHead[cy * unitGridW + cx]; i >= 0; i = unitGridNext[i]) f(i);
    }
    // cores of every team, revalidated on use (closestCore / core are called per unit and per tick)
    std::vector<int32_t> coreCache; bool coresDirty = true;
    void runWave();
    int enemies() const;
    void addEffect(float x, float y, uint32_t color, float size, float life, uint8_t kind);

    // lot 3: statuses, fires, lightning, lasers, defense blocks (defense.cpp)
    std::vector<Fire> fires;
    std::vector<Bolt> bolts;
    void applyStatus(Unit& u, int id, float duration);
    void updateStatuses(Unit& u, float delta);
    bool hasStatus(const Unit& u, int id) const;
    void createFire(int tx, int ty);
    int fireAt(int tx, int ty) const;
    void updateFires(float delta);
    float flammability(int tx, int ty);
    void lightning(uint8_t team, uint32_t color, float damage, float x, float y, float rotation, int length,
                   const BulletDef* node, bool collidesAir);
    void laser(Bullet& b);
    void hitStatus(Unit& u, const BulletDef& d) { if (d.status >= 0) applyStatus(u, d.status, d.statusDuration); }
    bool wallCollision(Building& w, Bullet& b);  // false: the bullet was deflected
    void updateDefense(Building& b, int32_t idx, float delta);
    float shieldRadius(const Building& b) const;
    void bulletHit(Bullet& b, float x, float y);  // BulletType.hit: splash, status area, fire, lightning

    // player / building
    void updatePlayer(float delta, float moveX, float moveY);
    void updateBuilder(Unit& u, float delta);
    void updateMining(Unit& u, float delta);
    bool canQueueBuild(int tx, int ty, int16_t block, uint8_t rotation);
    bool queuePlan(int tx, int ty, int16_t block, uint8_t rotation, bool breaking);
    int queueArea(int x0, int y0, int x1, int y1);  // lot 5: area demolition
    Schematic copySchematic(int x0, int y0, int x1, int y1);  // Schematics.create: player blocks in the area
    int queueSchematic(const Schematic& s, int cx, int cy);   // centred on (cx, cy); returns plans queued
    bool canMine(const Unit& u, int tileIdx);

    float buildRange = 220.f;      // Vars.buildingRange
    float autoX = -1, autoY = -1;
    std::vector<Objective> objectives;
    // lot 6 game modes: 0 campaign sector, 1 survival (generated map), 2 sandbox (Rules.infiniteResources)
    uint8_t mode = 0, difficulty = 1; uint32_t seed = 0;
    float enemyHealthMul = 1;
    bool infiniteResources() const { return mode == 2; }
    void generateMap(uint32_t seed, uint8_t mode, uint8_t difficulty);  // mapgen.cpp
    float objectiveTimer = 0;
    bool objectiveActive(size_t i) const;
    void updateObjectives(float delta);  // minimap order: the player's unit flies there (cleared by the stick)
    float mineRange = 70.f;        // UnitType.mineRange
    float mineTransferRange = 220.f;
    int lastBridge = -1;
    std::string lastMessage; float messageTime = 0;
    void message(const std::string& s) { lastMessage = s; messageTime = 240; }

    // liquids (Building.acceptLiquid / moveLiquid / dumpLiquid ports)
    bool acceptLiquid(const Building& b, const Building& source, int liquid) const;
    void handleLiquid(Building& b, int liquid, float amount);
    float moveLiquid(Building& b, Building* next, int liquid);
    Building* liquidDestination(Building* via, const Building& source, int liquid);
    void dumpLiquid(Building& b, int liquid, float scaling = 2.f, bool outputSlot = false);
    void explode(Building& b);
    void moveLiquidForward(Building& b);
    bool pumpPlaceValid(int16_t block, int tx, int ty);
    void liquidTiling(Building& b);
    double liquidLeaked = 0;   // conduit ends (puddles are not ported: the leak is lost)
    double liquidConsumed = 0; // eaten by consumers
    double liquidPumped = 0;   // produced by pumps
    double liquidProduced = 0; // produced by crafters (outputLiquid)

    // statistics (host tests / HUD)
    long itemsDelivered[ITEM_COUNT] = {};
    int unitsKilled = 0;
};

inline const BlockDef::UnitPlan& factoryPlan(const Building& b) {
    const BlockDef& d = b.def();
    int i = (b.plan >= 0 && b.plan < d.nplans) ? b.plan : 0;
    return d.plans[i];
}

// Conveyor.draw: frame = enabled && clogHeat <= 0.5 ? (int)(Time.time * speed * 8 * efficiency) % 4 : 0.
// No item is required: an empty belt keeps scrolling.
inline int conveyorFrame(const Building& b, float time) {
    if (b.constructing || b.clogHeat > 0.5f) return 0;
    return ((int)(time * b.def().speed * 8.f * b.efficiency)) % 4;
}

inline float angleDeg(float x, float y) { float a = std::atan2(y, x) * 57.29578f; return a < 0 ? a + 360.f : a; }
float moveToward(float angle, float to, float speed);
int blockGroup(BType t);
std::vector<std::pair<int, int>> linePath(int x0, int y0, int x1, int y1);
float angleDist(float a, float b);
float approach(float from, float to, float amount);
float lerp(float a, float b, float t);
float randf();  // [0,1)

}  // namespace mdt

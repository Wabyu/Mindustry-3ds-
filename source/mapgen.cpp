// Lot 6: maps for custom games (survival, sandbox) generated from a seed.
// Mindustry's SerpuloPlanetGenerator needs the planet mesh and sector noise; this is a compact
// adaptation with the same ingredients: elevation noise for walls and water, ore noise per item,
// a core on the left, an enemy spawn on the right and a guaranteed ground path between them.
#include <cmath>
#include <cstring>
#include "game.hpp"

namespace mdt {

namespace {
struct Rng {
    uint32_t s;
    uint32_t next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return s; }
    float f() { return (next() & 0xffffff) / 16777216.f; }
};
// value noise on an integer lattice, smoothly interpolated
struct Noise {
    uint32_t seed;
    float lattice(int x, int y) const {
        uint32_t h = seed ^ ((uint32_t)x * 374761393u) ^ ((uint32_t)y * 668265263u);
        h = (h ^ (h >> 13)) * 1274126177u;
        return ((h ^ (h >> 16)) & 0xffff) / 65535.f;
    }
    float at(float x, float y) const {
        int xi = (int)std::floor(x), yi = (int)std::floor(y);
        float fx = x - xi, fy = y - yi;
        fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
        float a = lattice(xi, yi), b = lattice(xi + 1, yi), c = lattice(xi, yi + 1), d = lattice(xi + 1, yi + 1);
        return (a + (b - a) * fx) * (1 - fy) + (c + (d - c) * fx) * fy;
    }
    float octaves(float x, float y, int n, float scale) const {
        float v = 0, amp = 1, tot = 0;
        for (int i = 0; i < n; i++) { v += at(x / scale, y / scale) * amp; tot += amp; amp *= 0.5f; scale *= 0.5f; }
        return v / tot;
    }
};
struct Biome { int16_t floors[3]; int16_t wall; };
}

void Game::generateMap(uint32_t sd, uint8_t md, uint8_t diff) {
    static const Biome biomes[] = {
        {{B_stone, B_darksand, B_sand_floor}, B_stone_wall},
        {{B_snow, B_ice_snow, B_ice}, B_snow_wall},
        {{B_basalt, B_char, B_darksand}, B_dune_wall},
        {{B_moss, B_spore_moss, B_stone}, B_spore_wall},
        {{B_shale, B_dacite, B_stone}, B_shale_wall},
    };
    Rng r{sd ? sd : 1u};
    const Biome& bio = biomes[r.next() % (sizeof(biomes) / sizeof(biomes[0]))];
    Noise elev{r.next()}, mix{r.next()}, oreN[5] = {{r.next()}, {r.next()}, {r.next()}, {r.next()}, {r.next()}};
    static const int16_t ores[5] = {B_ore_copper, B_ore_lead, B_ore_coal, B_ore_titanium, B_ore_scrap};
    static const float oreLimit[5] = {0.70f, 0.72f, 0.75f, 0.78f, 0.80f};

    width = 96; height = 72;
    tiles.assign((size_t)width * height, Tile{});
    mapSerial = newMapSerial(); envChanged.clear();
    builds.clear(); freeBuilds.clear(); units.clear(); bullets.clear(); effects.clear(); plans.clear();
    fires.clear(); bolts.clear(); broken.clear(); objectives.clear();
    const int cx = 10, cy = height / 2, sx = width - 7, sy = height / 2;
    for (int y = 0; y < height; y++)
        for (int x = 0; x < width; x++) {
            Tile& t = tiles[y * width + x];
            float e = elev.octaves(x + 0.5f, y + 0.5f, 4, 24.f);
            float m = mix.octaves(x + 0.5f, y + 0.5f, 3, 16.f);
            t.floor = bio.floors[m < 0.42f ? 0 : m < 0.6f ? 1 : 2];
            float dc = std::hypot(x - cx, y - cy), ds = std::hypot(x - sx, y - sy);
            bool clear = dc < 7 || ds < 5 || x < 2 || y < 2 || x >= width - 2 || y >= height - 2;
            if (x < 1 || y < 1 || x >= width - 1 || y >= height - 1) { t.env = bio.wall; continue; }
            if (clear) continue;
            if (e > 0.64f) { t.env = bio.wall; continue; }
            if (e < 0.22f) { t.floor = B_deep_water; continue; }
            if (e < 0.28f) { t.floor = B_shallow_water; continue; }
            for (int k = 0; k < 5; k++) {
                float o = oreN[k].octaves(x + 0.5f, y + 0.5f, 2, 6.f);
                float far = std::fmin(1.f, dc / 40.f);  // titanium / scrap richer away from the core
                float lim = oreLimit[k] - (k >= 3 ? 0.06f * far : 0.04f * (1 - far));
                if (o > lim) { t.ore = (uint16_t)ores[k]; break; }
            }
        }
    // guaranteed ore next to the core: copper and lead patches (SectorGenerator start ores)
    for (int k = 0; k < 2; k++)
        for (int y = -1; y <= 1; y++)
            for (int x = -1; x <= 1; x++) {
                Tile* t = tile(cx + 4 + x, cy + (k ? -4 : 4) + y);
                if (t) { t->ore = (uint16_t)ores[k]; t->env = 0; if (kBlocks[t->floor].isDeep) t->floor = bio.floors[0]; }
            }
    addBuilding(B_core_shard, cx, cy, TeamSharded, 0);
    spawns = {{sx, sy}};
    // ground path: walk from the spawn to the core with a random wobble and clear a 3-wide trail
    {
        float x = (float)sx, y = (float)sy;
        for (int i = 0; i < 400 && std::hypot(x - cx, y - cy) > 6; i++) {
            float ang = std::atan2(cy - y, cx - x) + (r.f() - 0.5f) * 1.2f;
            x += std::cos(ang); y += std::sin(ang);
            for (int oy = -1; oy <= 1; oy++)
                for (int ox = -1; ox <= 1; ox++) {
                    Tile* t = tile((int)std::lround(x) + ox, (int)std::lround(y) + oy);
                    if (!t || t->build >= 0) continue;
                    int tx = (int)std::lround(x) + ox, ty = (int)std::lround(y) + oy;
                    if (tx < 1 || ty < 1 || tx >= width - 1 || ty >= height - 1) continue;
                    t->env = 0;
                    if (kBlocks[t->floor].isDeep) t->floor = B_shallow_water;
                }
        }
    }
    // rules: default waves (DefaultWaves), difficulty, sandbox
    waves.clear();
    for (int i = 0; i < kDefaultWaveCount; i++) {
        const DefaultWave& w = kDefaultWaves[i];
        waves.push_back({w.type, w.begin, w.end, w.spacing, w.amount, w.max, w.scaling, w.shields, w.shieldScaling});
    }
    // difficulty (adaptation, v146 has no difficulty setting): easy / normal / hard
    static const float spacingMul[3] = {1.5f, 1.f, 0.75f}, healthMul[3] = {0.75f, 1.f, 1.5f};
    difficulty = diff > 2 ? 1 : diff;
    mode = md; seed = sd;
    enemyHealthMul = healthMul[difficulty];
    waveSpacing = 7200 * spacingMul[difficulty];
    wavetime = waveSpacing * 2;
    wavesEnabled = true;
    waveTimer = md != 2;  // sandbox: waves only on demand ("next wave")
    winWave = 0;
    wave = 1; tick = 0;
    sector = 0;
    mapName = md == 2 ? "sandbox" : "survival";
    state = GameState::Playing;
    Building* c = core(TeamSharded);
    if (c) c->items.add(I_copper, md == 2 ? 0 : 200);
    powerGraphsDirty = true; flowDirty = true; oreIndexDirty = true;
    player = -1; respawnTimer = 0;
    std::memset(itemsDelivered, 0, sizeof(itemsDelivered));
}

}  // namespace mdt

#pragma once
#include <map>
#include <string>
#include "game.hpp"
#include "platform.hpp"

namespace mdt {

class Lang {
public:
    void load(const std::string& code);
    std::string get(const std::string& key, const std::string& fallback = "") const;
    std::string blockName(int block) const;
    std::string itemName(int item) const;
    std::string sectorName(int sector) const;
    std::string ui(const char* key) const;  // port-specific UI strings
    std::string code = "en";
private:
    std::map<std::string, std::string> strings;
};

enum class Mode : uint8_t { Build, Break, Mine, Schematic };
enum class Screen : uint8_t { Menu, Game, Pause, End, Database, Research };

class App {
public:
    void init();
    void frame(const platform::Input& in, float delta);  // delta in 60 Hz ticks
    void draw();
    void frameInner(const platform::Input& in, float delta);
    void drawInner();
    bool wantsExit() const { return exitRequested; }

    Game game;
    Lang lang;
    Screen screen = Screen::Menu;
    // DatabaseDialog / ContentInfoDialog: blocks, items, units of this build
    int dbTab = 0, dbIndex = 0, dbScroll = 0;
    // research (TechTree / ResearchDialog): unlocked blocks of the campaign
    bool researched[BLOCK_COUNT] = {};
    int techIndex = 0, techScroll = 0;
    bool techNodeVisible(int node) const;          // parent researched (or root)
    bool techAvailable(int node) const;            // visible and its SectorComplete objective done
    bool canResearch(int node) const;              // available, not done, the core can pay
    bool researchNode(int node);                   // pays from the sector core and unlocks
    void unlockAll() { for (auto& r : researched) r = true; }  // sandbox, custom games, capture tools
    void updateResearch(const platform::Input& in);
    void drawResearchTop();
    void drawResearchBottom();
    std::vector<int> dbEntries(int tab) const;
    void updateDatabase(const platform::Input& in);
    void drawDatabaseTop();
    void drawDatabaseBottom();
    Mode mode = Mode::Build;
    int category = 2;         // distribution
    int selected[CAT_COUNT] = {};
    uint8_t rotation = 0;
    int cursorDX = 3, cursorDY = 0;  // cursor offset from the player, in tiles
    float camX = 0, camY = 0;
    unsigned musicVolume = 75;
    int menuIndex = 0, pauseIndex = 0;
    bool captured[SECTOR_COUNT] = {};
    int cargo[ITEM_COUNT] = {};   // items launched from captured sectors, landed with the next new sector
    int cargoLanded = 0;
    // custom game (CustomGameDialog adapted): survival or sandbox on a generated map
    bool customOpen = false, hasCustomSave = false;
    int customIndex = 0;
    uint8_t customMode = 1, customDiff = 1;
    uint32_t customSeed = 1;
    void startCustom(bool resume);
    std::string modeName() const;
    bool hasSave[SECTOR_COUNT] = {};
    float repeatTimer = 0;
    float autosaveTimer = 0;
    uint8_t autosaveMinutes = 5;  // pause screen, X: 2 / 5 / 10 / off
    float fps = 0;
    bool exitRequested = false;
    bool hideHud = false;
    // performance counters over a 2 s window (shown in the pause screen)
    // benchmark: per-screen draw time (world, HUD, bottom screen) when drawClock is set (micros)
    uint64_t (*drawClock)() = nullptr;
    uint64_t drawUs[3] = {};
    uint64_t drawCallsPart[3] = {};  // gfx::drawCalls per part (world, HUD, bottom screen)
    // Floor cache: the static terrain (floor, ore, wall shadows and bodies, props) is rendered once
    // into 128 x 128 px layers of 8 x 8 tiles (gfx layer slots 0..kChunkSlots-1) and each frame draws
    // ~15 of them instead of ~500 sprites. Chunks around the view are rendered ahead, two per frame.
    static constexpr int kChunkTiles = 8, kChunkSlots = 40, kMiniSlot = 44;
    struct FloorChunk { int cx = -1, cy = -1; uint32_t ready = 0, used = 0; };
    bool floorCache = true;
    FloorChunk chunks[kChunkSlots];
    uint32_t chunkSerial = 0, drawFrame = 0, chunkRenders = 0;
    int chunkW = 0, chunkH = 0;
    bool updateFloorCache(int cx0, int cy0, int cx1, int cy1);
    int chunkSlot(int cx, int cy) const;
    // minimap layer: runs drawn progressively into the back slot, shown from the front slot
    int miniFront = -1, miniPending = -1; uint32_t miniReady = 0, miniSerial = 0; bool miniLayerFailed = false;
    void prepareMinimapLayer();
    struct Perf { uint64_t windowStart = 0, simUs = 0, drawUs = 0; int frames = 0; float fps = 0, simMs = 0, drawMs = 0; } perf;  // control scenes: world only
    std::string toast; float toastTime = 0;
    int lastPlaceX = -9999, lastPlaceY = -9999;
    int breakX0 = 0, breakY0 = 0, breakX1 = 0, breakY1 = 0;  // lot 5: area demolition rectangle
    bool breakDragging = false, areaPending = false;
    Schematic schem;                 // lot 5: copied schematic (Schematic mode)
    bool schemDragging = false;
    int schX0 = 0, schY0 = 0, schX1 = 0, schY1 = 0;
    void modeButton(int i);
    // minimap (MinimapFragment): colour runs rebuilt once a second while it is open
    bool minimap = false;
    struct MiniRun { int16_t x, y, w; uint32_t color; };
    std::vector<MiniRun> miniRuns; float miniTimer = 0; float miniScale = 1, miniX0 = 0, miniY0 = 0;
    void buildMinimap();
    void drawMinimap();          // bottom icon bar (MobileInput.buildPlacementUI)
    bool commandDeployed = false;
    int32_t configuring = -1;
    int cursorTX = 0, cursorTY = 0;  // cursor tile of the last update  // building being configured (power node, bridge, sorter)

    std::vector<int> blocksIn(int cat) const;
    int selectedBlock() const;
    void startSector(int s, bool resume);
    void saveCurrent();
    void loadCampaign();
    void saveCampaign();

private:
    void updateMenu(const platform::Input& in);
    void updateGame(const platform::Input& in, float delta);
    void updatePause(const platform::Input& in);
    void touchUi(int x, int y);
    void dragStep(int x, int y);
    void configureTap(Building* target);
    void drawInspect(const Building& b);
    void drawWorld();
    void drawHud();
    void drawMenu();
    void drawBottom();
    void drawBlock(int block, float sx, float sy, int rot, const Building* b, uint32_t tint, float blend, int tx = -1, int ty = -1);
    int conveyorFrame(const Building& b) const;
    int envMargin() const;
};

}  // namespace mdt

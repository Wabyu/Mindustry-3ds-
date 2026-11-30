// Application: menus, controls, world rendering and the touch screen HUD.
#include "app.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include "gfx.hpp"
#include "gfx_quad.hpp"
#include "save.hpp"
#include "sprites_gen.hpp"
#include "ui_gen.hpp"
using namespace mdt::ui;

namespace mdt {

using namespace platform;

static const uint32_t kTeamColor[3] = {0x4d4e58ff, 0xffd37fff, 0xf25555ff};  // Team.derelict/sharded/crux
static const uint32_t kAccent = 0xffd37fff;    // Pal.accent
static const uint32_t kPanel = 0x252525e6;
static const uint32_t kPanelLight = 0x454545ff;
static const uint32_t kGray = 0xb5b8bbff;
static const uint32_t kRed = 0xe55454ff;      // Pal.remove
static const float kZoom = 2.f;               // screen pixels per world unit (16 px per tile)

// A raised face for touch targets; the accent edge identifies the active choice.
// Styles.defaultt: Tex.button, Tex.buttonOver when focused (gold rim), dimmed when disabled
static void choiceFace(float x, float y, float w, float h, bool active, bool enabled = true) {
    gfx::nine(active ? NINE_BUTTON_OVER : NINE_BUTTON, x, y, w, h, enabled ? 0xffffffff : 0xffffff80);
}

// BaseDialog title: accent text over a 2 px accent line (cont.image().color(Pal.accent))
static void panelHeader(const std::string& title, float y) {
    gfx::rect(0, y, 320, 28, 0x000000ff);
    gfx::rect(8, y + 25, 304, 2, kAccent);
    gfx::text(12, y + 2, 0.59f, kAccent, title.c_str());
}

// Tex.pane: black at 60 % with a grey rim
static void pane(float x, float y, float w, float h) { gfx::nine(NINE_PANE, x, y, w, h); }

// ---------------------------------------------------------------- language
void Lang::load(const std::string& c) {
    code = c;
    strings.clear();
    std::vector<uint8_t> data;
    if (!readFile(assetPath("lang/" + c + ".txt"), data) && !readFile(assetPath("lang/en.txt"), data)) return;
    std::string s(data.begin(), data.end());
    size_t pos = 0;
    while (pos < s.size()) {
        size_t e = s.find('\n', pos);
        if (e == std::string::npos) e = s.size();
        std::string line = s.substr(pos, e - pos);
        size_t eq = line.find('=');
        if (eq != std::string::npos) {
            std::string v = line.substr(eq + 1);
            size_t k;
            while ((k = v.find("\\n")) != std::string::npos) v.replace(k, 2, "\n");
            strings[line.substr(0, eq)] = v;
        }
        pos = e + 1;
    }
}

std::string Lang::get(const std::string& key, const std::string& fallback) const {
    auto it = strings.find(key);
    return it == strings.end() ? fallback : it->second;
}
std::string Lang::blockName(int b) const { return get(std::string("block.") + kBlocks[b].name + ".name", kBlocks[b].name); }
std::string Lang::itemName(int i) const { return get(std::string("item.") + kItems[i].name + ".name", kItems[i].name); }
std::string Lang::sectorName(int s) const { return get(std::string("sector.") + kSectors[s].name + ".name", kSectors[s].name); }

struct UiString { const char* key; const char* en; const char* fr; };
static const UiString kUi[] = {
    {"build", "Build", "Construire"},
    {"break", "Remove", "Démolir"},
    {"mine", "Mine", "Miner"},
    {"nextwave", "Next wave", "Vague suiv."},
    {"wave", "Wave", "Vague"},
    {"in", "in", "dans"},
    {"enemies", "enemies", "ennemis"},
    {"paused", "Paused", "Pause"},
    {"resume", "Resume", "Reprendre"},
    {"savequit", "Save and quit", "Sauvegarder et quitter"},
    {"quit", "Quit without saving", "Quitter sans sauvegarder"},
    {"captured", "Sector captured!", "Secteur capturé !"},
    {"lost", "Core destroyed", "Noyau détruit"},
    {"continue", "Continue", "Continuer"},
    {"new", "New", "Nouvelle partie"},
    {"sectors", "Serpulo sectors", "Secteurs de Serpulo"},
    {"menu", "Back to sectors", "Retour aux secteurs"},
    {"saved", "Saved to SD", "Sauvegardé sur la SD"},
    {"invalid", "Cannot place here", "Placement impossible"},
    {"survive", "Survive", "Survivre"},
    {"waves", "waves", "vagues"},
    {"done", "captured", "capturé"},
    {"rotate", "X: rotate", "X : tourner"},
    {"exit", "Exit", "Quitter"},
    {"help", "Circle pad: fly  D-pad: cursor  A: place  B: remove\nY: mine  X: rotate  L/R: block  SELECT: category",
             "Stick : voler  Croix : curseur  A : poser  B : démolir\nY : miner  X : tourner  L/R : bloc  SELECT : catégorie"},
    {"power", "Power", "Énergie"},
    {"drawcpu", "draw", "dessin"},
    {"prevloaded", "Save unreadable: previous copy loaded (file kept aside)", "Sauvegarde illisible : copie précédente chargée (fichier conservé)"},
    {"autosave", "X: autosave", "X : autosauvegarde"},
    {"off", "off", "désactivée"},
    {"saveunreadable", "Save unreadable: kept on the SD. X = new game (old file kept aside)",
                       "Sauvegarde illisible : conservée sur la SD. X = nouvelle partie (ancien fichier mis de côté)"},
    {"st.noliquid", "Missing", "Manque"},
    {"st.liquidfull", "Tank full", "Réservoir plein"},
    {"st.nofloor", "No liquid under the pump", "Aucun liquide sous la pompe"},
    {"pumping", "pumping", "pompage"},
    {"st.overheat", "Overheating", "Surchauffe"},
    {"st.shieldbroken", "Shield broken", "Bouclier brisé"},
    {"shield", "Shield", "Bouclier"},
    {"charge", "Charge", "Charge"},
    {"coolant", "coolant", "refroidissement"},
    {"boost", "boost", "boost"},
    {"heat", "heat", "chaleur"},
    {"reactoralert", "Reactor overheating! Feed cryofluid", "Réacteur en surchauffe ! Ajouter du cryofluide"},
    {"maxlinks", "Too many links (max 10)", "Trop de liens (10 max.)"},
    {"st.active", "Active", "Actif"},
    {"st.nofuel", "No fuel", "Sans combustible"},
    {"st.nopower", "No power", "Sans courant"},
    {"st.unpowered", "Not connected to power", "Non relié au réseau"},
    {"st.lowpower", "Insufficient power", "Courant insuffisant"},
    {"st.missing", "Missing", "Manque"},
    {"st.noplan", "Select a unit (A)", "Choisir une unité (A)"},
    {"schem.help", "Hold A over an area to copy it", "Maintenir A sur une zone pour la copier"},
    {"schem.copied", "Schematic copied: A paste  X rotate  B clear", "Schéma copié : A poser  X tourner  B effacer"},
    {"schem.empty", "Nothing to copy here", "Rien à copier ici"},
    {"schem.placed", "Blocks queued:", "Blocs à construire :"},
    {"cargo", "Cargo from captured sectors landed:", "Cargaison des secteurs capturés livrée :"},
    {"area.confirm", "X: demolish the area  B: cancel", "X : démolir la zone  B : annuler"},
    {"area.queued", "Blocks to demolish:", "Blocs à démolir :"},
    {"st.nopayload", "Waiting for a unit from a factory", "En attente d'une unité d'usine"},
    {"st.deploy", "Waiting for exit / unit cap", "Sortie ou limite d'unités"},
    {"cfg.factory", "Tap plan • A on tile: rally • B: done", "Toucher le plan • A sur case : ralliement • B : fin"},
    {"cfg.group", "Also command squad", "Commander le groupe"},
    {"cfg.rally", "Rally point set", "Point de ralliement fixé"},
    {"st.outputfull", "Output full", "Sortie pleine"},
    {"st.noore", "No ore under the drill", "Aucun minerai dessous"},
    {"st.noammo", "No ammo", "Sans munitions"},
    {"st.charging", "Charging", "En charge"},
    {"st.discharging", "Discharging", "En décharge"},
    {"st.full", "Full", "Pleine"},
    {"st.empty", "Empty", "Vide"},
    {"st.building", "Under construction", "En construction"},
    {"net", "Network", "Réseau"},
    {"stored", "stored", "stock"},
    {"cfg.node", "A: link/unlink  A on node: auto/clear  B: done", "A : lier/délier  A sur le nœud : auto/tout délier  B : fini"},
    {"cfg.bridge", "A on a bridge in line (4 tiles): link  B: done", "A sur un pont aligné (4 cases) : lier  B : fini"},
    {"cfg.sorter", "L/R: sorted item  B: done", "L/R : objet trié  B : fini"},
    {"help.power", "Power: generator -> node (laser) -> machine, or touching blocks.",
                   "Énergie : générateur -> nœud (laser) -> machine, ou blocs collés."},
    {"none", "none", "aucun"},
    {"ammo", "Ammo", "Munitions"},
};
std::string Lang::ui(const char* key) const {
    for (auto& u : kUi)
        if (!std::strcmp(u.key, key)) return code == "fr" ? u.fr : u.en;
    return key;
}

static const char* kCategoryFr[CAT_COUNT] = {"Tourelles", "Production", "Distribution", "Liquides", "Énergie",
                                             "Défense", "Fabrication", "Unités", "Effets", "Logique"};
static const char* kCategoryEn[CAT_COUNT] = {"Turrets", "Production", "Distribution", "Liquid", "Power",
                                             "Defense", "Crafting", "Units", "Effect", "Logic"};

// ---------------------------------------------------------------- app
void App::init() {
    std::vector<uint8_t> setting;
    if (readFile(dataPath("volume.bin"), setting) && setting.size() == 1 && setting[0] <= 100)
        musicVolume = setting[0];
    std::vector<uint8_t> as;
    if (readFile(dataPath("autosave.bin"), as) && as.size() == 1 && as[0] <= 60) autosaveMinutes = as[0];
    lang.load(languageCode());
    loadCampaign();
}

void App::loadCampaign() {
    std::vector<uint8_t> d;
    if (readFile(dataPath("campaign.txt"), d)) {
        std::string s(d.begin(), d.end());
        for (int i = 0; i < SECTOR_COUNT; i++)
            if (s.find(std::string(kSectors[i].name) + "=captured") != std::string::npos) captured[i] = true;
    }
    // cargo: "cargo=item:amount,..."
    for (auto& v : cargo) v = 0;
    {
        std::string all(d.begin(), d.end());
        size_t r0 = all.find("cargo=");
        if (r0 != std::string::npos) {
            size_t e0 = all.find('\n', r0);
            std::string list = all.substr(r0 + 6, e0 == std::string::npos ? std::string::npos : e0 - r0 - 6);
            for (int i = 0; i < ITEM_COUNT; i++) {
                std::string key = std::string(kItems[i].name) + ":";
                size_t p = 0;
                while ((p = list.find(key, p)) != std::string::npos) {
                    if (p == 0 || list[p - 1] == ',') { cargo[i] = std::clamp(std::atoi(list.c_str() + p + key.size()), 0, 4000); break; }
                    p += key.size();
                }
            }
        }
    }
    // research: "research=name,name,..."; a campaign file from before the tech tree keeps everything unlocked
    std::string s(d.begin(), d.end());
    size_t r = s.find("research=");
    bool legacy = !d.empty() && r == std::string::npos;
    for (int b = 0; b < BLOCK_COUNT; b++) researched[b] = legacy;
    std::vector<bool> inTree(BLOCK_COUNT, false);
    for (int k = 0; k < TECH_COUNT; k++) inTree[kTech[k].block] = true;
    for (int b = 0; b < BLOCK_COUNT; b++) if (!inTree[b]) researched[b] = true;  // blocks outside SerpuloTechTree
    if (TECH_COUNT > 0) researched[kTech[0].block] = true;                       // the root (core shard)
    if (r != std::string::npos) {
        size_t e = s.find('\n', r);
        std::string list = s.substr(r + 9, e == std::string::npos ? std::string::npos : e - r - 9);
        size_t p = 0;
        while (p < list.size()) {
            size_t q = list.find(',', p);
            std::string n = list.substr(p, q == std::string::npos ? std::string::npos : q - p);
            for (int b = 0; b < BLOCK_COUNT; b++) if (n == kBlocks[b].name) researched[b] = true;
            if (q == std::string::npos) break;
            p = q + 1;
        }
    }
    for (int i = 0; i < SECTOR_COUNT; i++) {
        std::vector<uint8_t> tmp;
        hasSave[i] = readFile(dataPath(std::string("sector-") + kSectors[i].name + ".sav"), tmp);
    }
    std::vector<uint8_t> tmp;
    hasCustomSave = readFile(dataPath("custom.sav"), tmp);
}

void App::saveCampaign() {
    std::string s;
    for (int i = 0; i < SECTOR_COUNT; i++) s += std::string(kSectors[i].name) + "=" + (captured[i] ? "captured" : "open") + "\n";
    s += "cargo=";
    for (int i = 0; i < ITEM_COUNT; i++) if (cargo[i] > 0) s += std::string(kItems[i].name) + ":" + std::to_string(cargo[i]) + ",";
    s += "\n";
    s += "research=";
    bool first = true;
    for (int k = 0; k < TECH_COUNT; k++)
        if (researched[kTech[k].block]) { s += (first ? "" : ",") + std::string(kBlocks[kTech[k].block].name); first = false; }
    s += "\n";
    writeFileAtomic(dataPath("campaign.txt"), std::vector<uint8_t>(s.begin(), s.end()));
}

void App::saveCurrent() {
    if (game.tiles.empty() || game.state != GameState::Playing) return;
    auto data = saveGame(game);
    std::string path = game.mode != 0 ? dataPath("custom.sav") : dataPath(std::string("sector-") + kSectors[game.sector].name + ".sav");
    // the previous save stays recoverable as .prev
    std::vector<uint8_t> old;
    if (readFile(path, old)) {
        std::string prev = path + ".prev";
        std::remove(prev.c_str());
        std::rename(path.c_str(), prev.c_str());
    }
    if (writeFileAtomic(path, data)) {
        hasSave[game.sector] = true;
        toast = lang.ui("saved"); toastTime = 120;
    }
}

void App::startSector(int s, bool resume) {
    std::string savePath = dataPath(std::string("sector-") + kSectors[s].name + ".sav");
    std::vector<uint8_t> existing;
    bool hasFile = readFile(savePath, existing);
    bool ok = false;
    if (resume && hasFile) {
        ok = loadGame(game, existing);
        if (!ok) {
            // recoverable copy: load .prev, and set the unreadable file aside so nothing overwrites either
            std::vector<uint8_t> prev;
            if (readFile(savePath + ".prev", prev) && loadGame(game, prev)) {
                std::rename(savePath.c_str(), (savePath + ".unreadable-" + std::to_string(millis())).c_str());
                toast = lang.ui("prevloaded"); toastTime = 300;
                ok = true; hasFile = false;
            } else {
                // never fall back to a fresh map here: the next autosave would overwrite the file
                toast = lang.ui("saveunreadable"); toastTime = 300;
                return;
            }
        }
    }
    if (!ok) {
        if (hasFile) {
            // new game over an existing save: keep the old file aside instead of overwriting it
            Game probe;
            bool readable = loadGame(probe, existing);
            std::string aside = savePath + (readable ? ".prev" : ".unreadable-" + std::to_string(millis()));
            std::remove(aside.c_str());
            std::rename(savePath.c_str(), aside.c_str());
            hasSave[s] = false;
        }
        std::vector<uint8_t> d;
        if (!readFile(assetPath(std::string("maps/") + kSectors[s].name + ".m3d"), d) || !game.loadMap(d, s)) {
            toast = "map load failed"; toastTime = 240;
            return;
        }
    }
    Building* c = game.core(TeamSharded);
    if (c && !ok) {  // new sector: the cargo of captured sectors lands with the core (launch loadout)
        int total = 0;
        for (int i = 0; i < ITEM_COUNT; i++) {
            int n = std::min(cargo[i], std::max(0, c->def().itemCapacity - (int)c->items.amount[i]));
            if (n > 0) { c->items.add(i, n); cargo[i] -= n; total += n; }
        }
        if (total > 0) saveCampaign();
        cargoLanded = total;
    }
    if (c) { camX = c->tx * tilesize; camY = c->ty * tilesize; }
    screen = Screen::Game;
    configuring = -1;
    autosaveTimer = 0;
    toast = lang.ui("help"); toastTime = 420;
    if (cargoLanded > 0) { toast = lang.ui("cargo") + " " + std::to_string(cargoLanded); cargoLanded = 0; }
}

std::vector<int> App::blocksIn(int cat) const {
    std::vector<int> out;
    for (int b = 0; b < BLOCK_COUNT; b++)
        if (kBlocks[b].buildable && kBlocks[b].category == cat && (researched[b] || game.mode != 0)) out.push_back(b);
    return out;
}

int App::selectedBlock() const {
    auto list = blocksIn(category);
    if (list.empty()) return 0;
    return list[std::clamp(selected[category], 0, (int)list.size() - 1)];
}

static std::vector<int> usedCategories() {
    std::vector<int> c;
    for (int cat = 0; cat < CAT_COUNT; cat++)
        for (int b = 0; b < BLOCK_COUNT; b++)
            if (kBlocks[b].buildable && kBlocks[b].category == cat) { c.push_back(cat); break; }
    return c;
}

void App::frame(const Input& in, float delta) {
    uint64_t t0 = micros();
    frameInner(in, delta);
    perf.simUs += micros() - t0;
    perf.frames++;
    uint64_t now = micros();
    if (perf.windowStart == 0) perf.windowStart = now;
    if (now - perf.windowStart >= 2000000) {
        float secs = (now - perf.windowStart) / 1e6f;
        perf.fps = perf.frames / secs;
        perf.simMs = perf.simUs / 1000.f / perf.frames;
        perf.drawMs = perf.drawUs / 1000.f / perf.frames;
        perf.windowStart = now; perf.frames = 0; perf.simUs = perf.drawUs = 0;
    }
}

void App::frameInner(const Input& in, float delta) {
    if (toastTime > 0) toastTime -= delta;
    switch (screen) {
        case Screen::Menu: updateMenu(in); break;
        case Screen::Game: updateGame(in, delta); break;
        case Screen::Pause: updatePause(in); break;
        case Screen::Database: updateDatabase(in); break;
        case Screen::Research: updateResearch(in); break;
        case Screen::End:
            if (in.down & (KA | KB | KStart) || in.touchStart) { screen = Screen::Menu; loadCampaign(); }
            break;
    }
}

// ---------------------------------------------------------------- menu
std::string App::modeName() const {
    if (game.mode == 1) return lang.get("mode.survival.name", "Survival");
    if (game.mode == 2) return lang.get("mode.sandbox.name", "Sandbox");
    return lang.sectorName(game.sector);
}

// custom game: a generated map (seed), survival with a difficulty, or sandbox
void App::startCustom(bool resume) {
    std::vector<uint8_t> existing;
    std::string path = dataPath("custom.sav");
    bool ok = false;
    if (resume && readFile(path, existing)) {
        ok = loadGame(game, existing);
        if (!ok) { toast = lang.ui("saveunreadable"); toastTime = 300; return; }
    }
    if (!ok) {
        if (readFile(path, existing)) {  // keep the previous custom game recoverable
            std::string prev = path + ".prev";
            std::remove(prev.c_str());
            std::rename(path.c_str(), prev.c_str());
        }
        game.generateMap(customSeed, customMode, customDiff);
    }
    Building* c = game.core(TeamSharded);
    if (c) { camX = c->tx * tilesize; camY = c->ty * tilesize; }
    screen = Screen::Game; configuring = -1; autosaveTimer = 0; customOpen = false;
    toast = lang.ui("help"); toastTime = 300;
}

void App::updateMenu(const Input& in) {
    if (customOpen) {
        // rows: mode, difficulty, seed, play, continue
        if (in.down & KB) { customOpen = false; return; }
        if (in.down & KDown) customIndex = (customIndex + 1) % 5;
        if (in.down & KUp) customIndex = (customIndex + 4) % 5;
        int choice = (in.down & KA) ? customIndex : -1;
        if (in.down & KX) customSeed = customSeed * 1103515245u + 12345u;
        if (in.down & (KLeft | KRight)) choice = customIndex;
        if (in.touchStart)
            for (int i = 0; i < 5; i++) if (in.touchY >= 40 + i * 36 && in.touchY < 72 + i * 36) { customIndex = i; choice = i; }
        if (choice == 0) customMode = customMode == 1 ? 2 : 1;
        if (choice == 1) customDiff = (customDiff + ((in.down & KLeft) ? 2 : 1)) % 3;
        if (choice == 2) customSeed = customSeed * 1103515245u + 12345u;
        if (choice == 3) startCustom(false);
        if (choice == 4 && hasCustomSave) startCustom(true);
        return;
    }
    int rows = SECTOR_COUNT + 2;
    if (in.down & KDown) menuIndex = (menuIndex + 1) % rows;
    if (in.down & KUp) menuIndex = (menuIndex + rows - 1) % rows;
    auto activate = [&](int i, bool resume) {
        if (i == SECTOR_COUNT + 1) { exitRequested = true; return; }
        if (i == SECTOR_COUNT) { customOpen = true; customIndex = hasCustomSave ? 4 : 3; customSeed = (uint32_t)millis() | 1; return; }
        // campaign order: a sector opens once the previous one is captured
        bool open = i == 0 || captured[i - 1] || captured[i] || hasSave[i];
        if (!open) { toast = lang.ui("survive") + " " + lang.sectorName(i - 1); toastTime = 120; return; }
        startSector(i, resume && hasSave[i]);
    };
    if (in.down & KA) activate(menuIndex, true);
    if (in.down & KX) activate(menuIndex, false);
    if (in.touchStart) {
        for (int i = 0; i < rows; i++) {
            int y = 34 + i * 29;
            if (in.touchY >= y && in.touchY < y + 27) {
                menuIndex = i;
                activate(i, true);
            }
        }
    }
}

void App::updatePause(const Input& in) {
    if ((in.down & (KL | KR)) || (in.touchStart && in.touchY >= 201 && in.touchY < 238)) {
        int step = (in.down & KL) || (in.touchStart && in.touchX < 160) ? -25 : 25;
        musicVolume = std::clamp(int(musicVolume) + step, 0, 100);
        writeFileAtomic(dataPath("volume.bin"), {static_cast<uint8_t>(musicVolume)});
        return;
    }
    if ((in.down & KX) || (in.touchStart && in.touchX >= 30 && in.touchX < 290 && in.touchY >= 49 && in.touchY < 69)) {  // autosave interval: 2, 5, 10 minutes or off
        autosaveMinutes = autosaveMinutes == 2 ? 5 : autosaveMinutes == 5 ? 10 : autosaveMinutes == 10 ? 0 : 2;
        writeFileAtomic(dataPath("autosave.bin"), {autosaveMinutes});
        return;
    }
    if (in.down & KDown) pauseIndex = (pauseIndex + 1) % 5;
    if (in.down & KUp) pauseIndex = (pauseIndex + 4) % 5;
    int choice = -1;
    if (in.down & KA) choice = pauseIndex;
    if (in.down & (KB | KStart)) choice = 0;
    if (in.touchStart && in.touchX >= 30 && in.touchX < 290)
        for (int i = 0; i < 5; i++) if (in.touchY >= 72 + i * 27 && in.touchY < 96 + i * 27) choice = i;
    if (choice == 0) screen = Screen::Game;
    if (choice == 1) { screen = Screen::Research; techIndex = 0; techScroll = 0; }
    if (choice == 2) { screen = Screen::Database; dbIndex = 0; dbScroll = 0; }
    if (choice == 3) { saveCurrent(); screen = Screen::Menu; loadCampaign(); }
    if (choice == 4) { screen = Screen::Menu; loadCampaign(); }
}

// ---------------------------------------------------------------- minimap
// Renderer.minimap: floor / ore / wall map colours, team colours for buildings, as horizontal runs
void App::buildMinimap() {
    Game& g = game;
    miniRuns.clear();
    miniPending = 0;  // redraw the layer
    if (g.width <= 0 || g.height <= 0) return;
    const float W = 312, H = 185;  // area under the top bar, above the placement bar
    miniScale = std::fmin(W / g.width, H / g.height);
    int step = miniScale >= 1 ? 1 : (int)std::ceil(1.f / miniScale);  // tiles per sample when the map is larger
    float cell = miniScale * step;
    miniX0 = 4 + (W - g.width * miniScale) / 2;
    miniY0 = 24 + H - (H - g.height * miniScale) / 2;  // screen y of map row 0 (y up)
    static const uint32_t team[3] = {0x4d4e58, 0xffd37f, 0xf25555};
    for (int ty = 0; ty < g.height; ty += step) {
        int runStart = 0; uint32_t runColor = 0xffffffff;
        auto flush = [&](int end) {
            if (runColor == 0xffffffff || end <= runStart) return;
            float x = miniX0 + runStart * miniScale, y = miniY0 - (ty + step) * miniScale;
            miniRuns.push_back({(int16_t)std::floor(x), (int16_t)std::floor(y), (int16_t)std::ceil((end - runStart) * miniScale), runColor});
        };
        for (int tx = 0; tx < g.width; tx += step) {
            const Tile& t = g.tiles[ty * g.width + tx];
            uint32_t c;
            if (t.build >= 0) c = team[g.builds[t.build].team % 3];
            else if (t.env && kBlocks[t.env].type == BType::StaticWall) c = kBlocks[t.env].mapColor;
            else if (t.ore) c = kBlocks[t.ore].mapColor;
            else c = kBlocks[t.floor].mapColor;
            if (c != runColor) { flush(tx); runStart = tx; runColor = c; }
        }
        flush(g.width);
        (void)cell;
    }
}

// Runs are drawn into a layer (origin: screen point 4, 24), a share per frame, then shown from the
// next frame: thousands of rectangles per frame cost the bottom screen 7 ms on an Old 3DS.
static constexpr int kMiniLX = 4, kMiniLY = 24, kMiniLW = 312, kMiniLH = 186;
static float miniRunH(float scale) { return std::fmax(1.f, std::ceil(scale * (scale >= 1 ? 1 : std::ceil(1.f / scale)))); }

void App::prepareMinimapLayer() {
    if (miniSerial != game.mapSerial) { miniSerial = game.mapSerial; miniFront = -1; }  // never show another map
    if (!minimap || miniPending < 0 || miniLayerFailed) return;
    int back = miniFront == kMiniSlot ? kMiniSlot + 1 : kMiniSlot;
    if (!gfx::layerBegin(back, kMiniLW, kMiniLH, miniPending == 0, 0x00000000)) { miniLayerFailed = true; miniFront = -1; return; }
    size_t n = miniRuns.size(), share = std::max<size_t>(600, n / 6 + 1), end = std::min(n, (size_t)miniPending + share);
    float h = miniRunH(miniScale);
    for (size_t i = miniPending; i < end; i++) {
        const MiniRun& r = miniRuns[i];
        gfx::rect(r.x - kMiniLX, r.y - kMiniLY, r.w, h, (r.color << 8) | 0xff);
    }
    gfx::layerEnd();
    if (end >= n) { miniFront = back; miniReady = drawFrame; miniPending = -1; }
    else miniPending = (int)end;
}

void App::drawMinimap() {
    Game& g = game;
    pane(2, 22, 316, 189);
    if (miniFront >= 0 && miniReady < drawFrame) gfx::layerDraw(miniFront, kMiniLX, kMiniLY, kMiniLW, kMiniLH);
    else for (auto& r : miniRuns) gfx::rect(r.x, r.y, r.w, miniRunH(miniScale), (r.color << 8) | 0xff);
    for (auto& u : g.units) {  // units: team-coloured dots
        if (!u.alive) continue;
        float x = miniX0 + u.x / tilesize * miniScale, y = miniY0 - u.y / tilesize * miniScale;
        gfx::rect(x - 1, y - 1, 3, 3, u.isPlayer ? 0xffffffff : u.team == TeamCrux ? 0xf25555ff : 0xffd37fff);
    }
    // camera view of the top screen
    float hw = gfx::TopW / 2.f / kZoom / tilesize * miniScale, hh = gfx::H / 2.f / kZoom / tilesize * miniScale;
    float cx = miniX0 + camX / tilesize * miniScale, cy = miniY0 - camY / tilesize * miniScale;
    gfx::rectLine(cx - hw, cy - hh, hw * 2, hh * 2, 1, 0xffffffc0);
    if (g.autoX >= 0) {
        float ax = miniX0 + g.autoX / tilesize * miniScale, ay = miniY0 - g.autoY / tilesize * miniScale;
        gfx::rectLine(ax - 3, ay - 3, 6, 6, 1.5f, kAccent);
    }
}

// ---------------------------------------------------------------- research
static std::vector<std::string> wrapText(const std::string& s, float scale, float width);
bool App::techNodeVisible(int k) const { return kTech[k].parent < 0 || researched[kTech[kTech[k].parent].block]; }
bool App::techAvailable(int k) const {
    if (!techNodeVisible(k)) return false;
    int s = kTech[k].sector;  // Objectives.SectorComplete
    return s < 0 || captured[s];
}
bool App::canResearch(int k) const {
    if (!techAvailable(k) || researched[kTech[k].block]) return false;
    const Building* c = const_cast<Game&>(game).core(TeamSharded);
    if (!c) return false;
    for (int i = 0; i < kTech[k].ncost; i++) if (!c->items.has(kTech[k].cost[i].item, kTech[k].cost[i].amount)) return false;
    return true;
}
bool App::researchNode(int k) {
    if (!canResearch(k)) return false;
    Building* c = game.core(TeamSharded);
    for (int i = 0; i < kTech[k].ncost; i++) c->items.remove(kTech[k].cost[i].item, kTech[k].cost[i].amount);
    researched[kTech[k].block] = true;
    saveCampaign();
    return true;
}

static const int kTechCols = 8, kTechRows = 4, kTechGridY = 34, kTechCell = 40;

void App::updateResearch(const Input& in) {
    if (in.down & (KB | KStart)) { screen = Screen::Pause; return; }
    int n = TECH_COUNT;
    if (in.down & KRight) techIndex = std::min(n - 1, techIndex + 1);
    if (in.down & KLeft) techIndex = std::max(0, techIndex - 1);
    if (in.down & KDown) techIndex = std::min(n - 1, techIndex + kTechCols);
    if (in.down & KUp) techIndex = std::max(0, techIndex - kTechCols);
    bool act = (in.down & KA) != 0;
    if (in.touchStart) {
        int x = in.touchX, y = in.touchY;
        if (y >= 212) { if (x < 107) techScroll = std::max(0, techScroll - 1); else if (x >= 213) techScroll++; else act = true; }
        else if (y >= kTechGridY && y < kTechGridY + kTechRows * kTechCell) {
            int i = (techScroll + (y - kTechGridY) / kTechCell) * kTechCols + x / 40;
            if (i < n) { if (i == techIndex) act = true; techIndex = i; }
        }
    }
    if (act && techIndex >= 0 && techIndex < n) {
        if (researchNode(techIndex)) { toast = lang.blockName(kTech[techIndex].block); toastTime = 90; }
    }
    int rows = (n + kTechCols - 1) / kTechCols, row = techIndex / kTechCols;
    if (row < techScroll) techScroll = row;
    if (row >= techScroll + kTechRows) techScroll = row - kTechRows + 1;
    techScroll = std::clamp(techScroll, 0, std::max(0, rows - kTechRows));
}

// ResearchDialog adapted to the bottom screen: the tree in preorder (each node follows its parent),
// researched nodes in colour, researchable ones dimmed with their rim, locked ones as "?"
void App::drawResearchBottom() {
    gfx::begin(gfx::Bottom, 0x000000ff);
    panelHeader(lang.get("techtree", "Tech tree"), 0);
    gfx::text(316, 4, 0.38f, kGray, ("B : " + lang.get("back", "Back")).c_str(), 2);
    for (int r = 0; r < kTechRows; r++)
        for (int c = 0; c < kTechCols; c++) {
            int k = (techScroll + r) * kTechCols + c;
            if (k >= TECH_COUNT) break;
            float x = c * 40 + 1, y = kTechGridY + r * kTechCell;
            int b = kTech[k].block;
            bool done = researched[b], vis = techNodeVisible(k);
            if (k == techIndex) gfx::nine(NINE_BUTTON_SELECT, x, y, 38, kTechCell - 2);
            else if (!done && canResearch(k)) gfx::nine(NINE_BUTTON_OVER, x + 2, y + 2, 34, kTechCell - 6, 0xffffff80);
            if (!vis) { gfx::text(x + 19, y + 10, 0.6f, 0x505050ff, "?", 1); continue; }
            if (kBlocks[b].sprIcon >= 0)
                gfx::sprite(kBlocks[b].sprIcon, x + 19, y + 19, 0, 1, 1, done ? 0xffffffff : 0x606060ff, done ? 0.f : 0.6f);
        }
    gfx::rect(0, 211, 320, 2, 0x454545ff);
    gfx::text(53, 217, 0.45f, 0xffffffff, "<", 1);
    bool can = canResearch(techIndex);
    gfx::nine(can ? NINE_BUTTON_OVER : NINE_BUTTON, 110, 214, 100, 24, can ? 0xffffffff : 0xffffff80);
    gfx::text(160, 217, 0.42f, can ? kAccent : 0x808080ff, lang.get("research", "Research").c_str(), 1);
    gfx::text(266, 217, 0.45f, 0xffffffff, ">", 1);
}

void App::drawResearchTop() {
    gfx::begin(gfx::Top, 0x000000ff);
    if (techIndex < 0 || techIndex >= TECH_COUNT) return;
    const TechDef& t = kTech[techIndex];
    int b = t.block;
    bool vis = techNodeVisible(techIndex), done = researched[b];
    if (!vis) {
        gfx::text(200, 100, 0.7f, 0x707070ff, "?", 1);
        if (t.parent >= 0) gfx::text(200, 140, 0.4f, kGray, lang.blockName(kTech[t.parent].block).c_str(), 1);
        return;
    }
    if (kBlocks[b].sprIcon >= 0) gfx::sprite(kBlocks[b].sprIcon, 26, 26);
    gfx::text(54, 10, 0.62f, kAccent, lang.blockName(b).c_str());
    gfx::rect(6, 48, 388, 2, kAccent);
    float y = 56;
    char buf[96];
    if (done) { gfx::text(8, y, 0.45f, 0x5ce677ff, lang.get("complete", "Done").c_str()); y += 18; }
    else {
        if (t.sector >= 0 && !captured[t.sector]) {
            gfx::text(8, y, 0.42f, kRed, (lang.get("locked", "Locked") + " : " + lang.sectorName(t.sector)).c_str()); y += 16;
        }
        gfx::text(8, y, 0.42f, kAccent, lang.get("research", "Research").c_str()); y += 16;
        const Building* c = game.core(TeamSharded);
        for (int i = 0; i < t.ncost; i++) {
            int it = t.cost[i].item, need = t.cost[i].amount, have = c ? c->items.amount[it] : 0;
            gfx::sprite(kItems[it].spr, 18, y + 6);
            std::snprintf(buf, sizeof buf, "%d / %d  %s", std::min(have, need), need, lang.itemName(it).c_str());
            gfx::text(30, y, 0.42f, have >= need ? 0xffffffff : kRed, buf);
            y += 16;
        }
    }
    std::string desc = lang.get(std::string("block.") + kBlocks[b].name + ".description", "");
    y += 6;
    for (auto& l : wrapText(desc, 0.38f, 384)) { if (y > 228) break; gfx::text(8, y, 0.38f, kGray, l.c_str()); y += 11; }
}

// ---------------------------------------------------------------- database
// DatabaseDialog: one grid per content type; ContentInfoDialog on the top screen
static const int kDbCols = 8, kDbCell = 38, kDbGridY = 52, kDbRows = 4;

std::vector<int> App::dbEntries(int tab) const {
    std::vector<int> out;
    if (tab == 0) {
        for (int c = 0; c < CAT_COUNT; c++)
            for (int b : blocksIn(c)) out.push_back(b);
    } else if (tab == 1) {
        for (int i = 0; i < ITEM_COUNT; i++) out.push_back(i);
    } else {
        for (int i = 0; i < UNIT_COUNT; i++) out.push_back(i);
    }
    return out;
}

void App::updateDatabase(const Input& in) {
    auto list = dbEntries(dbTab);
    int n = (int)list.size();
    if (in.down & (KB | KStart)) { screen = Screen::Pause; return; }
    if (in.down & (KL | KR)) { dbTab = (dbTab + ((in.down & KR) ? 1 : 2)) % 3; dbIndex = 0; dbScroll = 0; return; }
    if (in.down & KRight) dbIndex = std::min(n - 1, dbIndex + 1);
    if (in.down & KLeft) dbIndex = std::max(0, dbIndex - 1);
    if (in.down & KDown) dbIndex = std::min(n - 1, dbIndex + kDbCols);
    if (in.down & KUp) dbIndex = std::max(0, dbIndex - kDbCols);
    if (in.touchStart) {
        int x = in.touchX, y = in.touchY;
        if (y >= 22 && y < 46) { dbTab = std::clamp(x * 3 / 320, 0, 2); dbIndex = 0; dbScroll = 0; return; }
        if (y >= 212) { if (x < 160) dbScroll = std::max(0, dbScroll - 1); else dbScroll++; }
        else if (y >= kDbGridY && y < kDbGridY + kDbRows * kDbCell) {
            int i = (dbScroll + (y - kDbGridY) / kDbCell) * kDbCols + x / 40;
            if (i < n) dbIndex = i;
        }
    }
    int rows = (n + kDbCols - 1) / kDbCols;
    int row = dbIndex / kDbCols;
    if (row < dbScroll) dbScroll = row;
    if (row >= dbScroll + kDbRows) dbScroll = row - kDbRows + 1;
    dbScroll = std::clamp(dbScroll, 0, std::max(0, rows - kDbRows));
}

void App::drawDatabaseBottom() {
    gfx::begin(gfx::Bottom, 0x000000ff);
    panelHeader(lang.get("database", "Database"), 0);
    const char* tabs[3] = {"content.block.name", "content.item.name", "content.unit.name"};
    const char* fall[3] = {"Blocks", "Items", "Units"};
    for (int i = 0; i < 3; i++) {
        float x = i * 320 / 3.f;
        if (i == dbTab) gfx::nine(NINE_FLAT_DOWN_BASE, x + 2, 30, 320 / 3.f - 4, 20);
        gfx::text(x + 160 / 3.f, 32, 0.42f, i == dbTab ? kAccent : 0xffffffff, lang.get(tabs[i], fall[i]).c_str(), 1);
    }
    auto list = dbEntries(dbTab);
    for (int r = 0; r < kDbRows; r++)
        for (int c = 0; c < kDbCols; c++) {
            int i = (dbScroll + r) * kDbCols + c;
            if (i >= (int)list.size()) break;
            float x = c * 40 + 1, y = kDbGridY + r * kDbCell;
            if (i == dbIndex) gfx::nine(NINE_BUTTON_SELECT, x, y, 38, kDbCell - 2);
            int e = list[i];
            if (dbTab == 0) { if (kBlocks[e].sprIcon >= 0) gfx::sprite(kBlocks[e].sprIcon, x + 19, y + 18); }
            else if (dbTab == 1) gfx::sprite(kItems[e].spr, x + 19, y + 18, 0, 1.5f, 1.5f);
            else gfx::sprite(kUnits[e].spr, x + 19, y + 18, 0, std::fmin(1.f, 30.f / std::fmax(1, gfx::spriteW(kUnits[e].spr))),
                             std::fmin(1.f, 30.f / std::fmax(1, gfx::spriteW(kUnits[e].spr))));
        }
    int rows = ((int)list.size() + kDbCols - 1) / kDbCols;
    char buf[48];
    gfx::rect(0, 211, 320, 2, 0x454545ff);
    gfx::text(40, 217, 0.45f, dbScroll > 0 ? 0xffffffff : 0x707070ff, "<", 1);
    std::snprintf(buf, sizeof buf, "%d / %d", std::min(rows, dbScroll + kDbRows), rows);
    gfx::text(160, 218, 0.4f, kGray, buf, 1);
    gfx::text(280, 217, 0.45f, dbScroll + kDbRows < rows ? 0xffffffff : 0x707070ff, ">", 1);
    gfx::text(316, 4, 0.38f, kGray, ("B : " + lang.get("back", "Back")).c_str(), 2);
}

// word wrap for the description (Label.setWrap)
static std::vector<std::string> wrapText(const std::string& s, float scale, float width) {
    std::vector<std::string> lines;
    std::string line, word;
    auto flush = [&]() {
        if (word.empty()) return;
        std::string t = line.empty() ? word : line + " " + word;
        if (gfx::textWidth(t.c_str(), scale) > width && !line.empty()) { lines.push_back(line); line = word; }
        else line = t;
        word.clear();
    };
    for (char ch : s) {
        if (ch == ' ') flush();
        else if (ch == '\n') { flush(); lines.push_back(line); line.clear(); }
        else word += ch;
    }
    flush();
    if (!line.empty()) lines.push_back(line);
    return lines;
}

void App::drawDatabaseTop() {
    gfx::begin(gfx::Top, 0x000000ff);
    auto list = dbEntries(dbTab);
    if (list.empty()) return;
    int e = list[std::clamp(dbIndex, 0, (int)list.size() - 1)];
    std::string name, desc, kind = dbTab == 0 ? "block." : dbTab == 1 ? "item." : "unit.";
    const char* raw = dbTab == 0 ? kBlocks[e].name : dbTab == 1 ? kItems[e].name : kUnits[e].name;
    name = lang.get(kind + raw + ".name", raw);
    desc = lang.get(kind + raw + ".description", "");
    // ContentInfoDialog: icon + name, accent rule, description, then the stats by category
    int icon = dbTab == 0 ? kBlocks[e].sprIcon : dbTab == 1 ? kItems[e].spr : kUnits[e].spr;
    float isc = dbTab == 1 ? 2.f : std::fmin(1.f, 40.f / std::fmax(1, gfx::spriteW(icon)));
    gfx::sprite(icon, 26, 26, 0, isc, isc);
    gfx::text(54, 10, 0.62f, kAccent, name.c_str());
    gfx::rect(6, 48, 388, 2, kAccent);
    float y = 54;
    for (auto& l : wrapText(desc, 0.38f, 384)) { if (y > 104) break; gfx::text(8, y, 0.38f, kGray, l.c_str()); y += 11; }
    y += 4;
    float col = 8;
    auto header = [&](const char* key, const char* fb) {
        if (y > 222) { if (col > 8) return; col = 204; y = 112; }
        gfx::text(col, y, 0.42f, kAccent, lang.get(std::string("category.") + key, fb).c_str()); y += 14;
    };
    auto stat = [&](const char* key, const char* fb, const std::string& v) {
        if (y > 226) { if (col > 8) return; col = 204; y = 112; }
        std::string l = lang.get(std::string("stat.") + key, fb);
        gfx::text(col + 6, y, 0.36f, 0xc0c0c0ff, (l + " :").c_str());
        gfx::text(col + 8 + gfx::textWidth((l + " : ").c_str(), 0.36f), y, 0.36f, 0xffffffff, v.c_str());
        y += 11;
    };
    auto fmt = [](float v, const char* unit) { char t[48]; std::snprintf(t, sizeof t, v == (int)v ? "%.0f %s" : "%.2g %s", v, unit); return std::string(t); };
    auto itemsOf = [&](const Stack* st, int n) {
        std::string r;
        for (int i = 0; i < n; i++) r += (i ? ", " : "") + std::to_string(st[i].amount) + " " + lang.itemName(st[i].item);
        return r;
    };
    std::string sec = lang.get("unit.seconds", "s"), per = lang.get("unit.persecond", "/s"), blocks = lang.get("unit.blocks", "blocks");
    if (dbTab == 0) {
        const BlockDef& d = kBlocks[e];
        header("general", "General");
        stat("health", "Health", fmt(d.health, ""));
        stat("size", "Size", std::to_string(d.size) + "x" + std::to_string(d.size));
        stat("buildtime", "Build time", fmt(std::round(d.buildCost / 60.f * 10) / 10, sec.c_str()));
        if (d.nreq) stat("buildcost", "Build cost", itemsOf(d.req, d.nreq));
        if (d.powerUse > 0 || d.powerProduction > 0 || d.powerBuffer > 0) {
            header("power", "Power");
            if (d.powerUse > 0) stat("poweruse", "Power use", fmt(d.powerUse * 60, lang.get("unit.powersecond", "power/s").c_str()));
            if (d.powerProduction > 0) stat("basepowergeneration", "Power", fmt(d.powerProduction * 60, lang.get("unit.powersecond", "power/s").c_str()));
            if (d.powerBuffer > 0) stat("powercapacity", "Capacity", fmt(d.powerBuffer, ""));
        }
        if (d.hasLiquids) {
            header("liquids", "Liquids");
            stat("liquidcapacity", "Liquid capacity", fmt(d.liquidCapacity, ""));
            if (d.consumeLiquid >= 0) stat("input", "Input", lang.get(std::string("liquid.") + kLiquids[d.consumeLiquid].name + ".name", kLiquids[d.consumeLiquid].name) +
                                         " " + fmt(d.consumeLiquidAmount * 60, per.c_str()));
            if (d.outputLiquid >= 0) stat("output", "Output", lang.get(std::string("liquid.") + kLiquids[d.outputLiquid].name + ".name", kLiquids[d.outputLiquid].name) +
                                          " " + fmt(d.outputLiquidAmount * 60, per.c_str()));
        }
        if (d.nconsumes || d.output.item >= 0) {
            header("crafting", "Crafting");
            if (d.nconsumes) stat("input", "Input", itemsOf(d.consumes, d.nconsumes));
            if (d.output.item >= 0) stat("output", "Output", std::to_string(d.output.amount) + " " + lang.itemName(d.output.item));
            if (d.type == BType::Crafter) stat("productiontime", "Time", fmt(std::round(d.craftTime / 6.f) / 10, sec.c_str()));
        }
        if (isTurret(d.type) || d.range > 0) {
            header("function", "Function");
            if (d.range > 0) stat("range", "Range", fmt(std::round(d.range / tilesize * 10) / 10, blocks.c_str()));
            if (isTurret(d.type) && d.reload > 0) stat("reload", "Fire rate", fmt(std::round(60.f / d.reload * std::max(1, d.shots) * 10) / 10, per.c_str()));
            for (int i = 0; i < d.nammo && d.type == BType::ItemTurret; i++)
                stat("ammo", "Ammo", lang.itemName(d.ammo[i].item) + " : " + fmt(d.ammo[i].bullet.damage, "") +
                     (d.ammo[i].bullet.splashDamage > 0 ? " + " + fmt(d.ammo[i].bullet.splashDamage, "") : ""));
            if (d.type == BType::PowerTurret && d.nammo) stat("damage", "Damage", fmt(d.ammo[0].bullet.damage, ""));
        }
        if (d.itemCapacity > 0 && (d.type == BType::Storage || d.type == BType::Core)) stat("itemcapacity", "Capacity", fmt((float)d.itemCapacity, lang.get("unit.items", "items").c_str()));
    } else if (dbTab == 1) {
        const ItemDef& it = kItems[e];
        header("general", "General");
        stat("hardness", "Hardness", std::to_string(it.hardness));
        stat("flammability", "Flammability", std::to_string((int)std::round(it.flammability * 100)) + "%");
        stat("explosiveness", "Explosiveness", std::to_string((int)std::round(it.explosiveness * 100)) + "%");
        stat("buildcost", "Cost", fmt(it.cost, ""));
    } else {
        const UnitDef& u = kUnits[e];
        header("general", "General");
        stat("health", "Health", fmt(u.health, ""));
        stat("speed", "Speed", fmt(std::round(u.speed * 60.f / tilesize * 10) / 10, (blocks + per).c_str()));
        if (u.mineTier >= 0) stat("minetier", "Mine tier", std::to_string(u.mineTier));
        if (u.buildSpeed > 0) stat("buildspeed", "Build speed", std::to_string((int)std::round(u.buildSpeed * 100)) + "%");
        if (u.itemCapacity > 0) stat("itemcapacity", "Items", fmt((float)u.itemCapacity, lang.get("unit.items", "items").c_str()));
        stat("range", "Range", fmt(std::round(u.range / tilesize * 10) / 10, blocks.c_str()));
        if (u.weapon.bullet.damage > 0) stat("damage", "Damage", fmt(u.weapon.bullet.damage, ""));
        if (u.weapon.bullet.splashDamage > 0) stat("damage", "Damage", fmt(u.weapon.bullet.splashDamage, ""));
    }
}

// ---------------------------------------------------------------- game
void App::updateGame(const Input& in, float delta) {
    if (in.down & KStart) { screen = Screen::Pause; pauseIndex = 0; return; }
    game.updatePlayer(delta, in.stickX, in.stickY);
    game.update(delta);
    if (game.state == GameState::Won) {
        if (game.mode != 0) { screen = Screen::End; return; }
        captured[game.sector] = true;
        // cargo: what the captured sector's core holds is launched to the next sector (bank, capped per item)
        if (Building* core = game.core(TeamSharded))
            for (int i = 0; i < ITEM_COUNT; i++) cargo[i] = std::min(cargo[i] + (int)core->items.amount[i], 4000);
        saveCampaign();
        std::remove(dataPath(std::string("sector-") + kSectors[game.sector].name + ".sav").c_str());
        hasSave[game.sector] = false;
        screen = Screen::End;
        return;
    }
    if (game.state == GameState::Lost) {
        std::remove(dataPath(std::string("sector-") + kSectors[game.sector].name + ".sav").c_str());
        hasSave[game.sector] = false;
        screen = Screen::End;
        return;
    }
    autosaveTimer += delta;
    if (autosaveMinutes > 0 && autosaveTimer > 60.f * 60.f * autosaveMinutes) { autosaveTimer = 0; saveCurrent(); }

    if (minimap && (in.down & KB)) minimap = false;
    if (minimap && (miniTimer -= delta) <= 0) { miniTimer = 60; buildMinimap(); }
    // camera follows the player (or the core while respawning)
    float tx = camX, ty = camY;
    if (game.player >= 0) { tx = game.units[game.player].x; ty = game.units[game.player].y; }
    camX = lerp(camX, tx, std::fmin(1.f, 0.25f * delta));
    camY = lerp(camY, ty, std::fmin(1.f, 0.25f * delta));

    // cursor movement with key repeat
    uint32_t dirs = in.held & (KUp | KDown | KLeft | KRight);
    bool step = (in.down & (KUp | KDown | KLeft | KRight)) != 0;
    if (dirs) { repeatTimer += delta; if (repeatTimer > 14) { step = true; repeatTimer = 10; } }
    else repeatTimer = 0;
    if (step) {
        if (dirs & KRight) cursorDX++;
        if (dirs & KLeft) cursorDX--;
        if (dirs & KUp) cursorDY++;
        if (dirs & KDown) cursorDY--;
        cursorDX = std::clamp(cursorDX, -12, 12);
        cursorDY = std::clamp(cursorDY, -7, 7);
    }
    int px = (int)std::floor(camX / tilesize + 0.5f), py = (int)std::floor(camY / tilesize + 0.5f);
    int cx = px + cursorDX, cy = py + cursorDY;

    cursorTX = cx; cursorTY = cy;
    auto cats = usedCategories();
    if (in.down & KSelect) {
        auto it = std::find(cats.begin(), cats.end(), category);
        int i = it == cats.end() ? 0 : (int)(it - cats.begin());
        category = cats[(i + 1) % cats.size()];
    }
    auto list = blocksIn(category);
    Building* conf = (configuring >= 0 && game.builds[configuring].alive) ? &game.builds[configuring] : nullptr;
    if (!conf) configuring = -1;
    if (conf && (conf->def().type == BType::Sorter || conf->def().type == BType::Unloader)) {
        // Sorter config: L/R cycle the sorted item (none, then every item)
        if (in.down & KR) conf->sortItem = (int16_t)(conf->sortItem + 1 >= ITEM_COUNT ? -1 : conf->sortItem + 1);
        if (in.down & KL) conf->sortItem = (int16_t)(conf->sortItem <= -1 ? ITEM_COUNT - 1 : conf->sortItem - 1);
    } else if (!list.empty()) {
        if (in.down & KR) selected[category] = (selected[category] + 1) % (int)list.size();
        if (in.down & KL) selected[category] = (selected[category] + (int)list.size() - 1) % (int)list.size();
    }
    if ((in.down & KX) && !areaPending) {
        if (mode == Mode::Schematic && !schem.empty()) schem = rotateSchematic(schem);  // Schematic.rotate
        else rotation = (rotation + 1) % 4;
    }

    Building* under = game.buildAt(cx, cy);
    bool configurable = under && under->team == TeamSharded && !under->constructing &&
                        (under->def().type == BType::PowerNode || under->def().type == BType::Bridge || under->def().type == BType::Sorter ||
                         under->def().type == BType::UnitFactory || under->def().type == BType::Unloader || under->def().type == BType::LiquidBridge);
    // A: configure / place (held: drag lines), B: cancel or remove, Y: mine
    if ((in.down & KA) && mode == Mode::Build && (conf || configurable)) {
        configureTap(under);
        lastPlaceX = lastPlaceY = -9999;
    } else if ((in.held & KA) && !conf) {
        if (mode == Mode::Mine) {
            if (in.down & KA && game.player >= 0) game.units[game.player].mineTile = cy * game.width + cx;
        } else if (mode == Mode::Schematic) {
            // MobileInput schematic mode: drag a rectangle to copy, then A pastes the copy centred on the cursor
            if (schem.empty()) {
                if (in.down & KA) { schX0 = cx; schY0 = cy; }
                schX1 = cx; schY1 = cy;
                schemDragging = true;
            } else if (in.down & KA) {
                int n = game.queueSchematic(schem, cx, cy);
                toast = lang.ui("schem.placed") + " " + std::to_string(n); toastTime = 90;
            }
        } else if (mode == Mode::Break) {
            // area demolition: A held from a corner to the other, then A to confirm / B to cancel
            if (in.down & KA) { breakX0 = cx; breakY0 = cy; areaPending = false; }
            breakX1 = cx; breakY1 = cy;
            breakDragging = true;
        } else if (in.down & KA) {
            if (game.queuePlan(cx, cy, (int16_t)selectedBlock(), rotation, false)) {
                lastPlaceX = cx; lastPlaceY = cy;
            } else {
                toast = lang.ui("invalid"); toastTime = 60;
                lastPlaceX = lastPlaceY = -9999;
            }
        } else if (lastPlaceX != -9999 && (cx != lastPlaceX || cy != lastPlaceY)) {
            // L trace: the cursor path from the last cell, along x then y, one cell per step;
            // blocks larger than a tile are spaced by their size (Placement line spacing)
            int sz = kBlocks[selectedBlock()].size;
            int ax = cx - lastPlaceX, ay = cy - lastPlaceY;
            if (sz <= 1) {
                for (auto& c : linePath(lastPlaceX, lastPlaceY, cx, cy)) {
                    int bx = lastPlaceX, by = lastPlaceY;
                    dragStep(c.first, c.second);
                    if (lastPlaceX == bx && lastPlaceY == by) break;  // blocked: the line stops here
                }
            } else if (std::abs(ax) >= sz || std::abs(ay) >= sz) {
                int nx = lastPlaceX + (std::abs(ax) >= sz ? (ax > 0 ? sz : -sz) : 0);
                int ny = std::abs(ax) >= sz ? lastPlaceY : lastPlaceY + (ay > 0 ? sz : -sz);
                dragStep(nx, ny);
            }
        }
    } else {
        lastPlaceX = lastPlaceY = -9999;
        if (schemDragging) {
            schemDragging = false;
            schem = game.copySchematic(schX0, schY0, schX1, schY1);
            toast = lang.ui(schem.empty() ? "schem.empty" : "schem.copied"); toastTime = schem.empty() ? 60 : 150;
        }
        if (breakDragging) {  // released: one tile breaks at once, a larger area asks for confirmation
            breakDragging = false;
            if (breakX0 == breakX1 && breakY0 == breakY1) game.queuePlan(breakX0, breakY0, 0, 0, true);
            else { areaPending = true; toast = lang.ui("area.confirm"); toastTime = 100000; }
        }
    }
    if (areaPending && (in.down & KX)) {  // confirm
        int n = game.queueArea(breakX0, breakY0, breakX1, breakY1);
        areaPending = false; toast = lang.ui("area.queued") + " " + std::to_string(n); toastTime = 90;
    }
    if (in.down & KB && areaPending) { areaPending = false; toastTime = 0; return; }
    if (in.down & KB && mode == Mode::Schematic && !schem.empty()) { schem = Schematic{}; toastTime = 0; return; }
    if (in.down & KB) {
        if (conf) configuring = -1;
        else game.queuePlan(cx, cy, 0, 0, true);
    }
    if (in.down & KY && game.player >= 0) {
        Unit& u = game.units[game.player];
        int t = cy * game.width + cx;
        u.mineTile = (u.mineTile == t) ? -1 : t;
        if (u.mineTile >= 0 && !game.canMine(u, t)) u.mineTile = -1;
    }
    if (in.touchStart) touchUi(in.touchX, in.touchY);
}

// One step of a held-A line. The previous belt is turned toward the new cell only if the new
// cell could be placed (an obstacle leaves the line as it was, nothing is charged).
void App::dragStep(int x, int y) {
    int blk = selectedBlock();
    int ddx = x - lastPlaceX, ddy = y - lastPlaceY;
    uint8_t dir = rotation;
    if (kBlocks[blk].rotate && std::abs(ddx) + std::abs(ddy) == 1) dir = ddx > 0 ? 0 : ddx < 0 ? 2 : ddy > 0 ? 1 : 3;
    if (!game.queuePlan(x, y, (int16_t)blk, dir, false)) return;  // stop: lastPlace stays on the last good cell
    if (kBlocks[blk].rotate && std::abs(ddx) + std::abs(ddy) == 1) {
        rotation = dir;
        Building* prev = game.buildAt(lastPlaceX, lastPlaceY);
        if (prev && prev->block == blk && prev->tx == lastPlaceX && prev->ty == lastPlaceY && prev->rotation != dir) {
            prev->rotation = dir;  // quick rotate: free, items kept
            game.refreshAround(prev->id);
        }
        for (auto& p : game.plans) if (p.tx == lastPlaceX && p.ty == lastPlaceY && !p.breaking) p.rotation = dir;
    }
    lastPlaceX = x; lastPlaceY = y;
}

// Block configuration taps (PowerNode.onConfigureBuildTapped, ItemBridge, Sorter)
void App::configureTap(Building* target) {
    Building* conf = configuring >= 0 ? &game.builds[configuring] : nullptr;
    if (!conf) {
        commandDeployed = false;
        if (target) configuring = target->id;
        return;
    }
    if (conf->def().type == BType::UnitFactory) {
        if (target == conf) {
            conf->rallyTile = -1;
        } else if (game.tile(cursorTX, cursorTY) && (kUnits[factoryPlan(*conf).unit].flying ||
                   (!game.solid(cursorTX, cursorTY) && !game.isDeep(cursorTX, cursorTY)))) {
            conf->rallyTile = cursorTY * game.width + cursorTX;
            toast = lang.ui("cfg.rally"); toastTime = 90;
        } else {
            toast = lang.ui("invalid"); toastTime = 60;
            return;
        }
        if (commandDeployed) {
            for (Unit& u : game.units) {
                if (u.alive && !u.isPlayer && u.team == conf->team && u.type == factoryPlan(*conf).unit)
                    u.rallyTile = conf->rallyTile;
            }
        }
        configuring = -1;
        return;
    }
    if (!target) { configuring = -1; return; }
    if (conf->def().type == BType::PowerNode) {
        if (target == conf) { game.autoOrClearLinks(conf->id); configuring = -1; return; }  // double tap
        if (game.powerLinkValid(*conf, *target, false)) {
            if (!game.togglePowerLink(conf->id, target->id)) { toast = lang.ui("maxlinks"); toastTime = 90; }
            return;
        }
    } else if (conf->def().type == BType::Bridge || conf->def().type == BType::LiquidBridge) {
        if (target != conf && target->block == conf->block) {
            if (!game.toggleBridgeLink(conf->id, target->id)) { toast = lang.ui("invalid"); toastTime = 60; }
            else configuring = -1;
            return;
        }
    }
    // tapping anything else selects it (if configurable) or closes the configuration
    bool configurable = target->team == TeamSharded && (target->def().type == BType::PowerNode ||
                        target->def().type == BType::Bridge || target->def().type == BType::Sorter ||
                        target->def().type == BType::UnitFactory || target->def().type == BType::Unloader || target->def().type == BType::LiquidBridge);
    commandDeployed = false;
    configuring = (configurable && target != conf) ? target->id : -1;
}

// bottom screen layout
struct PalettePage {
    static constexpr int capacity = 21;  // 7 x 3 (the core items moved to the top screen HUD)
    int page, pages;
    PalettePage(int count, int selection)
        : page(std::clamp(selection, 0, std::max(0, count - 1)) / capacity),
          pages(std::max(1, (count + capacity - 1) / capacity)) {}
    int first() const { return page * capacity; }
    int turn(int delta) const { return ((page + pages + delta) % pages) * capacity; }
    int margin() const { return pages > 1 ? 40 : 0; }
};

static const int kTabY = 22, kTabH = 26, kGridY = 50, kCellW = 45, kCellH = 38, kCols = 7, kRows = 3, kInfoY = 166;

// The first row keeps the original plan and command-group touch targets.
struct FactoryCell {
    int x, y, w;
    bool hit(int px, int py) const {
        return px >= x && px < x + w && py >= y && py < y + kCellH - 3;
    }
};
static FactoryCell factoryCell(int plan) {
    if (plan == 0) return {3, kGridY, 154};
    return {plan == 1 ? 3 : 161, kGridY + kCellH, 154};
}
static constexpr FactoryCell groupCell{161, kGridY, 156};

void App::touchUi(int x, int y) {
    if (y < 20 && x >= 206 && x < 234) { minimap = !minimap; miniTimer = 0; return; }  // map button
    if (minimap) {
        // MinimapFragment: tap a point, the player's unit flies there
        if (y >= 22 && y < 211 && miniScale > 0) {
            game.autoX = (x - miniX0) / miniScale * tilesize;
            game.autoY = (miniY0 - y) / miniScale * tilesize;
        }
        return;
    }
    if (y < 20 && x > 236) {  // next wave
        if (game.wavesEnabled && !game.waves.empty()) { game.runWave(); game.wavetime = game.waveSpacing; }
        return;
    }
    auto cats = usedCategories();
    if (y >= kTabY && y < kTabY + kTabH && !cats.empty()) {
        PalettePage page(blocksIn(category).size(), selected[category]);
        int margin = page.margin();
        if (x < margin || x >= 320 - margin) {
            selected[category] = page.turn(x < margin ? -1 : 1);
            configuring = -1;
            mode = Mode::Build;
            return;
        }
        int w = (320 - 2 * margin) / (int)cats.size();
        int i = std::min((int)cats.size() - 1, (x - margin) / w);
        category = cats[i];
        configuring = -1;
        mode = Mode::Build;
        return;
    }
    if (configuring >= 0 && game.builds[configuring].def().type == BType::UnitFactory &&
        y >= kGridY && y < kGridY + 2 * kCellH) {
        Building& b = game.builds[configuring];
        if (groupCell.hit(x, y)) commandDeployed = !commandDeployed;
        for (int i = 0; i < b.def().nplans; ++i) {
            if (!factoryCell(i).hit(x, y)) continue;
            b.factorySelected = !b.factorySelected || b.plan != i;
            b.plan = b.factorySelected ? i : 0;
            b.progress = 0;
            break;
        }
        return;
    }
    if (configuring >= 0 && game.builds[configuring].alive &&
        (game.builds[configuring].def().type == BType::Sorter || game.builds[configuring].def().type == BType::Unloader) &&
        y >= kGridY && y < kGridY + kCellH * 2) {
        // Sorter / Unloader configuration: tap an item, tap it again to clear (ItemSelection)
        int i = ((y - kGridY) / (kCellH)) * 8 + x / 40;
        if (i >= 0 && i < ITEM_COUNT) {
            Building& b = game.builds[configuring];
            b.sortItem = (int16_t)(b.sortItem == i ? -1 : i);
        }
        return;
    }
    if (y >= kGridY && y < kGridY + kCellH * kRows) {
        auto list = blocksIn(category);
        if (x < 0 || x >= kCols * kCellW) return;
        PalettePage page(list.size(), selected[category]);
        int i = page.first() + ((y - kGridY) / kCellH) * kCols + x / kCellW;
        if (i < (int)list.size()) { selected[category] = i; mode = Mode::Build; }
        return;
    }
    if (y >= 212) modeButton(x / 64);
}

// MobileInput.buildPlacementUI: toggles return to building when tapped again
void App::modeButton(int i) {
    configuring = -1;
    if (i == 0) { mode = mode == Mode::Break ? Mode::Build : Mode::Break; areaPending = false; }
    if (i == 1) mode = mode == Mode::Mine ? Mode::Build : Mode::Mine;
    if (i == 2) { mode = mode == Mode::Schematic ? Mode::Build : Mode::Schematic; schem = Schematic{}; }
    if (i == 3) {
        if (mode == Mode::Schematic && !schem.empty()) schem = rotateSchematic(schem);
        else rotation = (rotation + 1) % 4;
    }
    if (i == 4) {  // Icon.ok: confirm the pending area or paste the schematic at the cursor
        if (areaPending) {
            int n = game.queueArea(breakX0, breakY0, breakX1, breakY1);
            areaPending = false; toast = lang.ui("area.queued") + " " + std::to_string(n); toastTime = 90;
        } else if (mode == Mode::Schematic && !schem.empty()) {
            int n = game.queueSchematic(schem, cursorTX, cursorTY);
            toast = lang.ui("schem.placed") + " " + std::to_string(n); toastTime = 90;
        }
    }
}

// ---------------------------------------------------------------- drawing
static char buf[256];

// The camera is snapped to whole screen pixels (0.5 world unit at 16 px per tile) so every
// layer shares the same sub-pixel phase while the camera glides.
static void worldToScreen(const App& a, float wx, float wy, float& sx, float& sy) {
    float cx = gfx::snapEnabled ? std::floor(a.camX * kZoom + 0.5f) / kZoom : a.camX;
    float cy = gfx::snapEnabled ? std::floor(a.camY * kZoom + 0.5f) / kZoom : a.camY;
    sx = (wx - cx) * kZoom + gfx::TopW / 2.f;
    sy = gfx::H / 2.f - (wy - cy) * kZoom;
}

static uint32_t hash2(int x, int y) {
    uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u;
    h = (h ^ (h >> 13)) * 1274126177u;
    return h ^ (h >> 16);
}

static int variantSprite(const BlockDef& d, int x, int y) {
    if (d.variants > 0 && d.sprVar >= 0) return d.sprVar + (int)(hash2(x, y) % (uint32_t)d.variants);
    return d.spr;
}

static uint32_t withAlpha(uint32_t c, float a) { return (c & 0xffffff00u) | (uint32_t)(std::clamp(a, 0.f, 1.f) * 255); }

// Conveyor.draw: frame = enabled && clogHeat <= 0.5 ? (int)(Time.time * speed * 8 * efficiency) % 4 : 0
// (no item needed: an empty belt keeps scrolling)
int App::conveyorFrame(const Building& b) const { return mdt::conveyorFrame(b, game.tick); }

int App::envMargin() const {
    static int margin = -1;
    if (margin < 0) {
        int m = 16;
        for (int k = 0; k < BLOCK_COUNT; k++) {
            const BlockDef& d = kBlocks[k];
            if (d.type != BType::StaticWall && d.type != BType::Prop) continue;
            for (int v = 0; v < std::max(1, d.variants); v++) {
                int s = d.variants ? d.sprVar + v : d.spr;
                m = std::max(m, std::max(gfx::spriteW(s), gfx::spriteH(s)));
            }
        }
        margin = (m / 16 + 1) / 2 + 1;  // tiles a sprite can overhang its own tile, plus one
    }
    return margin;
}

// Draws a block the way its upstream draw() layers it. `b` is null for ghosts (plans, cursor).
void App::drawBlock(int block, float sx, float sy, int rot, const Building* b, uint32_t tint, float blend, int tx, int ty) {
    const BlockDef& d = kBlocks[block];
    if (d.type == BType::Reconstructor) {
        gfx::sprite(d.spr, sx, sy, 0, 1, 1, tint, blend);
        // input regions toward every payload block facing in (fallback: behind the output)
        bool fallback = true;
        if (b) {
            static const int dx4[4] = {1, 0, -1, 0}, dy4[4] = {0, 1, 0, -1};
            for (int i = 0; i < 4; i++) {
                if (i == rot) continue;
                Building* n = game.buildAt(b->tx + dx4[i] * 2, b->ty + dy4[i] * 2);
                if (!n || n == b || (n->def().type != BType::UnitFactory && n->def().type != BType::Reconstructor)) continue;
                int step = n->def().size / 2 + 1;
                if (game.buildAt(n->tx + dx4[n->rotation] * step, n->ty + dy4[n->rotation] * step) != b) continue;
                gfx::sprite(d.sprExtra, sx, sy, i * 90.f - 180.f, 1, 1, tint, blend);
                fallback = false;
            }
        }
        if (fallback) gfx::sprite(d.sprExtra, sx, sy, rot * 90.f, 1, 1, tint, blend);
        gfx::sprite(d.sprRot, sx, sy, rot * 90.f, 1, 1, tint, blend);
        if (b && b->payloadUnit >= 0) {
            float alpha = b->payloadReady ? 1.f : 0.35f + 0.65f * b->progress / std::fmax(1.f, d.constructTime);
            gfx::sprite(kUnits[b->payloadUnit].spr, sx, sy, rot * 90.f - 90.f, 1, 1, withAlpha(tint, alpha), blend);
        }
        gfx::sprite(d.sprTop, sx, sy, 0, 1, 1, tint, blend);
        return;
    }
    if (d.type == BType::UnitFactory) {
        gfx::sprite(d.spr, sx, sy, 0, 1, 1, tint, blend);
        gfx::sprite(d.sprRot, sx, sy, rot * 90.f, 1, 1, tint, blend);
        if (b && (b->payloadReady || b->progress > 0.f)) {
            float alpha = b->payloadReady ? 1.f : b->progress / d.craftTime;
            gfx::sprite(kUnits[factoryPlan(*b).unit].spr, sx, sy, rot * 90.f - 90.f, 1, 1, withAlpha(tint, alpha), blend);
        }
        gfx::sprite(d.sprTop, sx, sy, 0, 1, 1, tint, blend);
        return;
    }
    if (d.type == BType::Reactor) {
        // NuclearReactor.draw: region, top tinted with the coolant (alpha = fill), lights (alpha = heat, red)
        gfx::sprite(d.spr, sx, sy, 0, 1, 1, tint, blend);
        if (b && b->liquid >= 0 && d.sprTop >= 0 && b->liquidAmount > 0.01f)
            gfx::sprite(d.sprTop, sx, sy, 0, 1, 1, withAlpha((kLiquids[b->liquid].color << 8) | 0xff, b->liquidAmount / d.liquidCapacity), 1.f);
        if (b && d.sprExtra >= 0 && b->heat > 0.01f) {
            float a = b->heat > 0.46f ? (0.6f + 0.4f * std::sin(game.tick * 0.3f)) * b->heat : b->heat;  // flashThreshold
            gfx::sprite(d.sprExtra, sx, sy, 0, 1, 1, withAlpha(0xff1919ff, a), 1.f);
        }
        return;
    }
    if (d.nlayers > 0) {
        // DrawMulti layers in upstream order
        int tiles = 0;
        for (int i = 0; i < d.nlayers; i++) {
            const auto& L = d.layers[i];
            float t = b ? b->totalProgress : 0;
            switch (L.kind) {
                case 0: gfx::sprite(L.spr, sx, sy, 0, 1, 1, tint, blend); break;
                case 1: gfx::sprite(L.spr, sx, sy, t * 2.f, 1, 1, tint, blend); break;           // DrawRegion rotateSpeed 2
                case 4: gfx::sprite(L.spr, sx, sy, 45.f - t * 2.f, 1, 1, tint, blend); break;    // rotateSpeed -2, rotation 45
                case 2: if (b && b->warmup > 0.01f) gfx::sprite(L.spr, sx, sy, 0, 1, 1, withAlpha(0xffffffff, b->warmup)); break;
                case 3: {  // DrawLiquidRegion: produced liquid if any, else the consumed one
                    if (!b) break;
                    int lq = b->outLiquid >= 0 ? b->outLiquid : b->liquid;
                    float amt = b->outLiquid >= 0 ? b->outAmount : b->liquidAmount;
                    if (lq >= 0 && amt > 0.001f) gfx::sprite(L.spr, sx, sy, 0, 1, 1, withAlpha((kLiquids[lq].color << 8) | 0xff, amt / d.liquidCapacity), 1.f);
                    break;
                }
                case 5: {  // DrawLiquidTile: first = consumed liquid, second = produced liquid
                    if (!b) { tiles++; break; }
                    int lq = tiles == 0 ? b->liquid : b->outLiquid;
                    float amt = tiles == 0 ? b->liquidAmount : b->outAmount;
                    tiles++;
                    if (lq >= 0 && amt > 0.001f) {
                        float w = d.size * tilesize * kZoom - 4;
                        gfx::rect(sx - w / 2, sy - w / 2, w, w, withAlpha((kLiquids[lq].color << 8) | 0xff, amt / d.liquidCapacity));
                    }
                    break;
                }
            }
        }
        return;
    }
    switch (d.type) {
        case BType::Conveyor: {
            int frame = b ? conveyorFrame(*b) : 0;
            uint8_t bits = b ? b->blendbits : 0, joints = 0;
            int8_t scx = b ? b->blendsclx : 1, scy = b ? b->blendscly : 1;
            if (!b && tx >= 0)  // placement preview: Autotiler.getTiling with queued plans as neighbours
                game.conveyorTiling(tx, ty, rot, TeamSharded, true, bits, scx, scy, joints);
            gfx::sprite(d.sprVar + bits * 4 + frame, sx, sy, rot * 90.f, scx, scy, tint, blend);
            break;
        }
        case BType::StackConveyor: {  // StackConveyorBuild.draw: regions[state], edges, end joints
            int state = b ? b->stackState : 0;
            uint8_t prox = b ? b->blendprox : 0;
            gfx::sprite(d.sprVar + state, sx, sy, rot * 90.f, 1, 1, tint, blend);
            for (int i = 0; i < 4; i++)
                if (!(prox & (1 << i))) gfx::sprite(d.sprTop, sx, sy, (rot - i) * 90.f, 1, 1, tint, blend);
            if (b) {
                static const int dx4[4] = {1, 0, -1, 0}, dy4[4] = {0, 1, 0, -1};
                float off = tilesize * 0.75f * kZoom;
                for (int i = 0; i < 4; i++) {
                    if (!(prox & (1 << i))) continue;
                    if (state == 1 && i == 0) continue;
                    if (state != 1 && !(state == 2 && i == 0)) continue;
                    int dir = ((rot - i) % 4 + 4) % 4;
                    Building* n = game.buildAt(b->tx + dx4[dir], b->ty + dy4[dir]);
                    if (!n || n->def().squareSprite) continue;
                    gfx::sprite(d.sprExtra + (state == 1 ? 1 : 0), sx + dx4[dir] * off, sy - dy4[dir] * off, dir * 90.f);
                }
            }
            break;
        }
        case BType::Drill:  // Drill.draw: region, rotator (timeDrilled * rotateSpeed), top
            gfx::sprite(d.spr, sx, sy, 0, 1, 1, tint, blend);
            gfx::sprite(d.sprRot, sx, sy, b ? b->timeDrilled * 2.f : 0, 1, 1, tint, blend);
            gfx::sprite(d.sprTop, sx, sy, 0, 1, 1, tint, blend);
            if (b && b->dominantItem >= 0 && !b->constructing)
                gfx::sprite(kItems[b->dominantItem].sprWorld, sx, sy, 0, 0.5f, 0.5f);  // drawMineItem-like ore marker
            break;
        case BType::MendProjector: case BType::OverdriveProjector: {
            // MendProjector.draw / OverdriveProjector.draw: region, top tinted base -> phase colour, pulsing with heat
            gfx::sprite(d.spr, sx, sy, 0, 1, 1, tint, blend);
            if (b && d.sprTop >= 0 && b->warmup > 0.01f) {
                uint32_t base = d.type == BType::MendProjector ? 0x84f491 : 0xfeb380, phase = 0xffd59e;
                float k = b->phaseHeat;
                auto mix = [&](int sh) { return (uint32_t)lerp((float)((base >> sh) & 255), (float)((phase >> sh) & 255), k); };
                uint32_t c = (mix(16) << 24) | (mix(8) << 16) | (mix(0) << 8);
                float a = b->warmup * (std::sin(game.tick / (50.f / 6.2831853f) / 2.f) + 1.f) / 2.f * 0.5f;  // absin(Time.time, 50 / PI2, 1) * 0.5
                gfx::sprite(d.sprTop, sx, sy, 0, 1, 1, withAlpha(c | 0xff, a), 0);
            }
            break;
        }
        case BType::ForceProjector:  // region, team region, top (buildup glow)
            gfx::sprite(d.spr, sx, sy, 0, 1, 1, tint, blend);
            if (d.sprTeam >= 0) gfx::sprite(d.sprTeam + (b ? std::min<int>(b->team, 2) : 1), sx, sy, 0, 1, 1, tint, blend);
            if (b && d.sprTop >= 0 && b->buildup > 0)
                gfx::sprite(d.sprTop, sx, sy, 0, 1, 1, withAlpha(0xffffffff, b->buildup / d.shieldHealth * 0.75f), 0);
            break;
        case BType::ItemTurret: case BType::PowerTurret: case BType::PointDefense: case BType::TractorBeam: {
            // DrawTurret: base, then the outlined turret (region + parts)
            gfx::sprite(d.spr, sx, sy, 0, 1, 1, tint, blend);
            float tr = b ? b->turretRotation : 90.f;
            float r = tr * 0.0174533f, rec = b ? -b->recoil * kZoom : 0;
            gfx::sprite(d.sprTop, sx + std::cos(r) * rec, sy - std::sin(r) * rec, tr - 90, 1, 1, tint, blend);
            break;
        }
        case BType::Core:  // region + team region multiplied by the team colour
            gfx::sprite(d.spr, sx, sy, 0, 1, 1, tint, blend);
            gfx::sprite(d.sprTeam + (b ? std::min<int>(b->team, 2) : 1), sx, sy, 0, 1, 1, tint, blend);
            break;
        case BType::Pump: {  // DrawDefault + DrawPumpLiquid (liquid region tinted, alpha = fill)
            gfx::sprite(d.spr, sx, sy, 0, 1, 1, tint, blend);
            if (b && b->liquid >= 0 && b->liquidAmount > 0.001f)
                gfx::sprite(d.sprTop, sx, sy, 0, 1, 1, withAlpha((kLiquids[b->liquid].color << 8) | 0xff, b->liquidAmount / d.liquidCapacity), 1.f);
            break;
        }
        case BType::Conduit: {  // Conduit.drawAt: bottom (botColor), liquid (smoothLiquid), top
            int bits = b ? b->blendbits : 0;
            float scx = b ? b->blendsclx : 1, scy = b ? b->blendscly : 1;
            gfx::sprite(d.sprVar + bits, sx, sy, rot * 90.f, scx, scy, tint, blend);
            if (b && b->liquid >= 0 && b->smoothLiquid > 0.01f) {
                float h = tilesize * kZoom;  // fluid frame under the top region's window
                gfx::rect(sx - h / 2, sy - h / 2, h, h, withAlpha((kLiquids[b->liquid].color << 8) | 0xff, b->smoothLiquid));
            }
            gfx::sprite(d.sprVar + 5 + bits, sx, sy, rot * 90.f, scx, scy, tint, blend);
            break;
        }
        case BType::LiquidRouter: {  // LiquidRouter.draw: bottom, drawTiledFrames(alpha = fill), region
            gfx::sprite(d.sprVar, sx, sy, 0, 1, 1, tint, blend);
            if (b && b->liquid >= 0 && b->liquidAmount > 0.001f) {
                float w = d.size * tilesize * kZoom;
                gfx::rect(sx - w / 2, sy - w / 2, w, w, withAlpha((kLiquids[b->liquid].color << 8) | 0xff, b->liquidAmount / d.liquidCapacity));
            }
            gfx::sprite(d.spr, sx, sy, 0, 1, 1, tint, blend);
            break;
        }
        case BType::ConsumeGen:
            if (d.sprRot >= 0) {  // steam generator DrawMulti
                gfx::sprite(d.spr, sx, sy, 0, 1, 1, tint, blend);
                if (b && d.sprTop >= 0 && b->warmup > 0.01f) gfx::sprite(d.sprTop, sx, sy, 0, 1, 1, withAlpha(0xffffffff, b->warmup));
                float tt = b ? b->totalProgress : 0;
                gfx::sprite(d.sprRot, sx, sy, tt * 2.f, 1, 1, tint, blend);          // DrawRegion("-turbine"){rotateSpeed = 2}
                gfx::sprite(d.sprRot, sx, sy, 45.f - tt * 2.f, 1, 1, tint, blend);   // {rotateSpeed = -2, rotation = 45}
                if (d.sprExtra >= 0) gfx::sprite(d.sprExtra, sx, sy, 0, 1, 1, tint, blend);  // -cap
                if (b && d.sprVar >= 0 && b->liquid >= 0 && b->liquidAmount > 0.001f)        // DrawLiquidRegion
                    gfx::sprite(d.sprVar, sx, sy, 0, 1, 1, withAlpha((kLiquids[b->liquid].color << 8) | 0xff, b->liquidAmount / d.liquidCapacity), 1.f);
                break;
            }
            gfx::sprite(d.spr, sx, sy, 0, 1, 1, tint, blend);
            if (b && d.sprTop >= 0 && !b->constructing && b->warmup > 0.01f) gfx::sprite(d.sprTop, sx, sy, 0, 1, 1, withAlpha(0xffffffff, b->warmup));
            break;
        case BType::Wall: {
            int s = d.variants > 0 ? d.sprVar + (b ? (int)(hash2(b->tx, b->ty) % (uint32_t)d.variants) : 0) : d.spr;
            gfx::sprite(s, sx, sy, 0, 1, 1, tint, blend);
            break;
        }
        default:
            gfx::sprite(d.spr, sx, sy, 0, 1, 1, tint, blend);
            if (d.type == BType::Crafter) {
                // DrawRegion("-rotator"){spinSprite, rotateSpeed = 2}: totalProgress * rotateSpeed
                if (d.sprRot >= 0) gfx::sprite(d.sprRot, sx, sy, b ? b->totalProgress * 2.f : 0, 1, 1, tint, blend);
                if (d.sprExtra >= 0) gfx::sprite(d.sprExtra, sx, sy, 0, 1, 1, tint, blend);
            }
            if (d.type == BType::Diode) {  // PowerDiode.draw: region, arrow along the rotation
                if (d.sprTop >= 0) gfx::sprite(d.sprTop, sx, sy, rot * 90.f, 1, 1, tint, blend);
                break;
            }
            if (d.type == BType::Unloader) {  // Unloader.draw: center tinted with the sort item colour
                if (b && b->sortItem >= 0) gfx::sprite(d.sprTop, sx, sy, 0, 1, 1, (kItems[b->sortItem].color << 8) | 0xff, 1.f);
                break;
            }
            if (d.sprTop >= 0 && d.type != BType::Bridge && d.type != BType::LiquidBridge) {
                if (!b) {  // ghost: same layers as the icon (Battery: DrawRegion("-top"))
                    if (d.type == BType::Battery) gfx::sprite(d.sprTop, sx, sy, 0, 1, 1, tint, blend);
                } else if (!b->constructing) {
                    float a = d.type == BType::Battery ? (d.powerBuffer > 0 ? b->powerStored / d.powerBuffer : 0) : b->warmup;
                    if (a > 0.01f) gfx::sprite(d.sprTop, sx, sy, 0, 1, 1, withAlpha(d.type == BType::Battery ? 0xfbd367ff : 0xffffffff, a));
                }
            }
            break;
    }
}

static std::string fmtRate(float perTick) {
    char b[32];
    float v = perTick * 60.f;
    if (std::fabs(v) >= 100) std::snprintf(b, sizeof b, "%.0f", v);
    else std::snprintf(b, sizeof b, "%.1f", v);
    return b;
}

void App::drawInspect(const Building& b) {
    const BlockDef& d = b.def();
    StatusInfo st = game.status(b);
    pane(0, 166, 320, 45);
    if (d.sprIcon >= 0) gfx::sprite(d.sprIcon, 21, 186);
    float hp = std::clamp(b.health / std::fmax(1.f, d.health), 0.f, 1.f);
    gfx::rect(4, 205, 33, 3, kPanelLight);
    gfx::rect(4, 205, 33 * hp, 3, hp < 0.35f ? kRed : 0x83c98aff);
    // BlockStatus colours: active 5ce677, noOutput orange, noInput Pal.remove
    uint32_t led = st.status == Status::Active ? 0x5ce677ff : st.status == Status::NoOutput ? 0xffa500ff
                 : st.status == Status::Constructing ? kAccent : kRed;
    const char* key = nullptr;
    switch (st.reason) {
        case Reason::NoPlan: key = d.type == BType::Reconstructor ? "st.nopayload" : "st.noplan"; break;
        case Reason::AwaitDeployment: key = "st.deploy"; break;
        case Reason::NoFuel: key = "st.nofuel"; break;
        case Reason::NoPower: key = "st.nopower"; break;
        case Reason::Unpowered: key = "st.unpowered"; break;
        case Reason::LowPower: key = "st.lowpower"; break;
        case Reason::MissingItem: key = "st.missing"; break;
        case Reason::OutputFull: key = "st.outputfull"; break;
        case Reason::NoOre: key = "st.noore"; break;
        case Reason::NoAmmo: key = "st.noammo"; break;
        case Reason::Charging: key = "st.charging"; break;
        case Reason::Discharging: key = "st.discharging"; break;
        case Reason::BatteryFull: key = "st.full"; break;
        case Reason::BatteryEmpty: key = "st.empty"; break;
        case Reason::MissingLiquid: key = "st.noliquid"; break;
        case Reason::LiquidFull: key = "st.liquidfull"; break;
        case Reason::NoLiquidFloor: key = "st.nofloor"; break;
        case Reason::Overheat: key = "st.overheat"; break;
        case Reason::ShieldBroken: key = "st.shieldbroken"; break;
        default: key = st.status == Status::Constructing ? "st.building" : "st.active"; break;
    }
    std::string label = lang.ui(key);
    if (st.reason == Reason::MissingItem && st.item >= 0) label += " : " + std::to_string((int)st.value) + " " + lang.itemName(st.item);
    if (st.reason == Reason::LowPower || st.status == Status::Constructing) label += " " + std::to_string((int)(st.value * 100)) + "%";
    if (st.reason == Reason::Overheat) label += " " + std::to_string((int)(st.value * 100)) + "%";
    if (st.reason == Reason::MissingLiquid && st.item >= 0)
        label += " " + lang.get(std::string("liquid.") + kLiquids[st.item].name + ".name", kLiquids[st.item].name) + " (" + std::to_string((int)(st.value * 100)) + "%)";
    gfx::rect(42, 186, 8, 8, led);
    gfx::text(54, 182, 0.4f, 0xffffffff, label.c_str());
    // detail line: contents, recipe or network balance
    std::string detail;
    const GraphStats* gs = (b.graph >= 0 && b.graph < (int)game.graphStats.size()) ? &game.graphStats[b.graph] : nullptr;
    if (d.type == BType::Reconstructor) {
        if (b.payloadUnit >= 0) {
            const char* name = kUnits[b.payloadUnit].name;
            detail = lang.get(std::string("unit.") + name + ".name", name) + "  " +
                     std::to_string(b.payloadReady ? 100 : (int)(100 * b.progress / std::fmax(1.f, d.constructTime))) + "%";
        }
        for (int i = 0; i < d.nupgrades; i++) {
            const char* a = kUnits[d.upgrades[i][0]].name; const char* c = kUnits[d.upgrades[i][1]].name;
            if (i < 2 || b.payloadUnit < 0)
                detail += std::string(detail.empty() ? "" : "   ") + lang.get(std::string("unit.") + a + ".name", a) + ">" + lang.get(std::string("unit.") + c + ".name", c);
        }
    } else if (d.type == BType::UnitFactory) {
        if (configuring == b.id) detail = lang.ui("cfg.factory");
        else {
            const BlockDef::UnitPlan& p = factoryPlan(b);
            const char* name = kUnits[p.unit].name;
            detail = lang.get(std::string("unit.") + name + ".name", name) + "  " +
                     std::to_string(b.payloadReady ? 100 : (int)(100 * b.progress / p.time)) + "%";
            for (int i = 0; i < p.nreq; i++)
                detail += "   " + std::to_string(p.req[i].amount) + " " + lang.itemName(p.req[i].item);
        }
    } else if (configuring == b.id) {
        detail = lang.ui(d.type == BType::PowerNode ? "cfg.node" : (d.type == BType::Bridge || d.type == BType::LiquidBridge) ? "cfg.bridge" : "cfg.sorter");
        if (d.type == BType::Sorter || d.type == BType::Unloader)
            detail = (b.sortItem >= 0 ? lang.itemName(b.sortItem) : lang.ui("none")) + "   " + detail;
    } else if (gs && (d.powerUse > 0 || d.powerProduction > 0 || d.powerBuffer > 0 || d.type == BType::PowerNode)) {
        detail = lang.ui("net") + "  +" + fmtRate(gs->produced) + "  -" + fmtRate(gs->needed) + "/s";
        if (gs->capacity > 0) detail += "  " + lang.ui("stored") + " " + std::to_string((int)gs->stored) + "/" + std::to_string((int)gs->capacity);
    } else if (d.powerUse > 0) {
        detail = lang.ui("help.power");
    } else if (d.type == BType::Drill && b.dominantItem >= 0) {
        // Drill: 60 / (drillTime + 50 * hardness) * ore count items per second at full speed
        float rate = 60.f / (d.drillTime + d.hardnessMul * kItems[b.dominantItem].hardness) * b.dominantItems;
        char t[48]; std::snprintf(t, sizeof t, "%.2f/s ", rate);
        detail = std::string(t) + lang.itemName(b.dominantItem);
    } else if (d.type == BType::ItemTurret) {
        detail = lang.ui("ammo") + " " + std::to_string(b.totalAmmo) + "/" + std::to_string(d.maxAmmo);
    }
    if (configuring != b.id) {
        // lot 3: shield / projector / turret state, appended to the detail line
        char t[96]; t[0] = 0;
        if (d.type == BType::ForceProjector)
            std::snprintf(t, sizeof t, "%s %d/%d", lang.ui("shield").c_str(), (int)std::fmax(0.f, d.shieldHealth + d.phaseShieldBoost * b.phaseHeat - b.buildup),
                          (int)(d.shieldHealth + d.phaseShieldBoost * b.phaseHeat));
        else if (d.type == BType::MendProjector)
            std::snprintf(t, sizeof t, "%s %d%%  %d%%/%.1fs", lang.ui("charge").c_str(), (int)(std::fmin(1.f, b.charge / d.reload) * 100),
                          (int)(d.healPercent + b.phaseHeat * d.phaseBoost), d.reload / 60.f);
        else if (d.type == BType::OverdriveProjector)
            std::snprintf(t, sizeof t, "x%.2f", (d.speedBoost + b.phaseHeat * d.speedBoostPhase) * b.powerStatus);
        if (t[0]) detail = detail.empty() ? std::string(t) : std::string(t) + "   " + detail;
        if (d.boostItem >= 0 && b.items.has(d.boostItem)) detail = lang.ui("boost") + " " + lang.itemName(d.boostItem) + "  " + detail;
    }
    if (d.type == BType::Crafter && st.reason != Reason::MissingItem && configuring != b.id && !gs) {
        detail.clear();
        for (int i = 0; i < d.nconsumes; i++) detail += std::to_string(d.consumes[i].amount) + " " + lang.itemName(d.consumes[i].item) + (i + 1 < d.nconsumes ? " + " : "");
        if (d.output.item >= 0) detail += " -> " + lang.itemName(d.output.item);
    }
    if (d.hasLiquids && configuring != b.id) {
        // liquid line: name, amount / capacity, pump rate (Pump stat: 60 * pumpAmount * tiles per second)
        char t[96];
        std::string lname = b.liquid >= 0 ? lang.get(std::string("liquid.") + kLiquids[b.liquid].name + ".name", kLiquids[b.liquid].name) : lang.ui("none");
        std::snprintf(t, sizeof t, "%s %.1f/%.0f", lname.c_str(), b.liquidAmount, d.liquidCapacity);
        std::string line = t;
        if (d.type == BType::Pump && b.pumpDrop >= 0) {
            std::snprintf(t, sizeof t, "  %s %.1f/s", lang.ui("pumping").c_str(), b.pumpTiles * d.pumpAmount * 60.f);
            line += t;
        }
        if (d.type == BType::ConsumeGen || d.type == BType::Reactor) {
            std::snprintf(t, sizeof t, "  +%.0f/s", d.powerProduction * b.productionEfficiency * 60.f);
            line += t;
        }
        if (d.type == BType::Reactor) {
            std::snprintf(t, sizeof t, "  %s %d%%", lang.ui("heat").c_str(), (int)(b.heat * 100));
            line += t;
        }
        if (d.outputLiquid >= 0) {  // produced liquid slot
            std::string on = lang.get(std::string("liquid.") + kLiquids[d.outputLiquid].name + ".name", kLiquids[d.outputLiquid].name);
            std::snprintf(t, sizeof t, "  -> %s %.1f", on.c_str(), b.outLiquid >= 0 ? b.outAmount : 0.f);
            line += t;
        }
        detail = detail.empty() ? line : line + "   " + detail;
    }
    if (!detail.empty()) {
        // shrink long detail lines to the panel width (42..316 px) instead of letting them run off screen
        float scale = 0.36f, w = gfx::textWidth(detail.c_str(), scale);
        if (w > 274.f) scale = std::fmax(0.26f, scale * 274.f / w);
        gfx::text(42, 196, scale, kGray, detail.c_str());
    }
    // contents (items held), right aligned, 16 px icons
    float x = 316;
    for (int i = ITEM_COUNT - 1; i >= 0 && d.type != BType::Core && d.type != BType::Conveyor; i--) {
        if (b.items.amount[i] <= 0) continue;
        std::snprintf(buf, sizeof buf, "%d", (int)b.items.amount[i]);
        float w = gfx::textWidth(buf, 0.38f);
        gfx::text(x, 168, 0.38f, 0xffffffff, buf, 2);
        gfx::sprite(kItems[i].spr, x - w - 9, 175);
        x -= w + 22;
        if (x < 226) break;
    }
    std::string title = lang.blockName(b.block);
    float width = gfx::textWidth(title.c_str(), 0.43f);
    float scale = 0.43f * std::min(1.f, (x - 46.f) / std::fmax(width, 1.f));
    gfx::text(42, 168, scale, kAccent, title.c_str());
}

void App::draw() {
    uint64_t t0 = micros();
    drawInner();
    perf.drawUs += micros() - t0;
}

void App::drawInner() {
    if (screen == Screen::Menu) { drawMenu(); return; }
    if (screen == Screen::Database) { drawDatabaseTop(); drawDatabaseBottom(); return; }
    if (screen == Screen::Research) { drawResearchTop(); drawResearchBottom(); return; }
    drawFrame++;
    prepareMinimapLayer();
    uint64_t t0 = drawClock ? drawClock() : 0; uint32_t n0 = gfx::drawCalls;
    drawWorld();
    uint64_t t1 = drawClock ? drawClock() : 0; uint32_t n1 = gfx::drawCalls;
    if (!hideHud) drawHud();
    uint64_t t2 = drawClock ? drawClock() : 0; uint32_t n2 = gfx::drawCalls;
    drawBottom();
    if (drawClock) { uint64_t t3 = drawClock(); drawUs[0] += t1 - t0; drawUs[1] += t2 - t1; drawUs[2] += t3 - t2; }
    drawCallsPart[0] += n1 - n0; drawCallsPart[1] += n2 - n1; drawCallsPart[2] += gfx::drawCalls - n2;
}

// Static terrain of tiles [x0..x1] x [y0..y1]: floor and ore, then every wall shadow and the wall /
// prop bodies (Layer order of StaticWall / TreeBlock), with a margin of em tiles for sprites larger
// than one tile. World point (bx, by) lands on target pixel (ox, oy). Drawn on the screen directly,
// or into a floor chunk layer: both give the same pixels (whole-pixel positions, same order).
static void drawTerrain(Game& g, int em, int x0, int y0, int x1, int y1, float bx, float by, float ox, float oy) {
    auto at = [&](int x, int y, float& sx, float& sy) { sx = (x * tilesize - bx) * kZoom + ox; sy = oy - (y * tilesize - by) * kZoom; };
    float sx, sy;
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            Tile& t = g.tiles[y * g.width + x];
            at(x, y, sx, sy);
            int fs = variantSprite(kBlocks[t.floor], x, y);
            if (fs >= 0) gfx::sprite(fs, sx, sy);
            if (t.ore) { int os = variantSprite(kBlocks[t.ore], x, y); if (os >= 0) gfx::sprite(os, sx, sy); }
        }
    int ex0 = std::max(0, x0 - em), ex1 = std::min(g.width - 1, x1 + em);
    int ey0 = std::max(0, y0 - em), ey1 = std::min(g.height - 1, y1 + em);
    for (int pass = 0; pass < 2; pass++)
        for (int y = ey0; y <= ey1; y++)
            for (int x = ex0; x <= ex1; x++) {
                Tile& t = g.tiles[y * g.width + x];
                if (!t.env) continue;
                const BlockDef& d = kBlocks[t.env];
                at(x, y, sx, sy);
                if (pass == 0) {
                    if (d.sprExtra >= 0 && d.type == BType::StaticWall && gfx::spriteW(d.sprExtra) > 16)
                        gfx::sprite(d.sprExtra, sx, sy, 0, 1, 1, 0x00000080, 1);
                    continue;
                }
                int s = variantSprite(d, x, y);
                if (s >= 0) {
                    float rot = (gfx::spriteW(s) > 16) ? (float)(hash2(x, y) % 4) * 90.f : 0.f;  // trees: Mathf.randomSeed rotation
                    gfx::sprite(s, sx, sy, rot);
                }
            }
}

// chunk (cx, cy) covers tiles [cx*8, cx*8+7] x [cy*8, cy*8+7]; its layer's top-left pixel is the
// world point (cx*8*tilesize - tilesize/2, (cy*8+8)*tilesize - tilesize/2)
static float chunkLeft(int cx) { return cx * App::kChunkTiles * tilesize - tilesize / 2; }
static float chunkTop(int cy) { return (cy + 1) * App::kChunkTiles * tilesize - tilesize / 2; }
static constexpr int kChunkPx = App::kChunkTiles * 16;

int App::chunkSlot(int cx, int cy) const {
    for (int i = 0; i < kChunkSlots; i++) if (chunks[i].cx == cx && chunks[i].cy == cy) return i;
    return -1;
}

// Renders the chunks the view needs (all of them) and those around it (two per frame). True when
// every visible chunk was ready before this frame: chunks rendered this frame are only drawn from
// the next one, after the GPU has finished them.
bool App::updateFloorCache(int cx0, int cy0, int cx1, int cy1) {
    Game& g = game;
    if (chunkSerial != g.mapSerial || chunkW != g.width || chunkH != g.height) {
        for (auto& c : chunks) c = FloorChunk{};
        chunkSerial = g.mapSerial; chunkW = g.width; chunkH = g.height;
        g.envChanged.clear();
    }
    int em = envMargin();
    for (int t : g.envChanged) {  // props replaced by a building: every chunk their sprite may reach
        int tx = t % std::max(1, g.width), ty = t / std::max(1, g.width);
        for (auto& c : chunks)
            if (c.cx >= 0 && tx + em >= c.cx * kChunkTiles && tx - em < (c.cx + 1) * kChunkTiles &&
                ty + em >= c.cy * kChunkTiles && ty - em < (c.cy + 1) * kChunkTiles) c = FloorChunk{};
    }
    g.envChanged.clear();
    int ncx = (g.width + kChunkTiles - 1) / kChunkTiles, ncy = (g.height + kChunkTiles - 1) / kChunkTiles;
    int rx0 = std::max(0, cx0 - 1), rx1 = std::min(ncx - 1, cx1 + 1), ry0 = std::max(0, cy0 - 1), ry1 = std::min(ncy - 1, cy1 + 1);
    for (auto& c : chunks)
        if (c.cx >= rx0 && c.cx <= rx1 && c.cy >= ry0 && c.cy <= ry1) c.used = drawFrame;
    auto render = [&](int cx, int cy) {
        int slot = -1;
        for (int i = 0; i < kChunkSlots; i++)  // free slot, else the least recently used outside the ring
            if (chunks[i].used != drawFrame && (slot < 0 || chunks[i].used < chunks[slot].used)) slot = i;
        if (slot < 0) return false;
        int tx0 = cx * kChunkTiles, ty0 = cy * kChunkTiles;
        if (!gfx::layerBegin(slot, kChunkPx, kChunkPx, true, 0x000000ff)) { floorCache = false; return false; }
        drawTerrain(g, em, tx0, ty0, std::min(g.width - 1, tx0 + kChunkTiles - 1), std::min(g.height - 1, ty0 + kChunkTiles - 1),
                    chunkLeft(cx), chunkTop(cy), 0, 0);
        gfx::layerEnd();
        chunks[slot] = {cx, cy, drawFrame, drawFrame};
        chunkRenders++;
        return true;
    };
    bool allReady = true;
    for (int cy = std::max(0, cy0); cy <= std::min(ncy - 1, cy1); cy++)
        for (int cx = std::max(0, cx0); cx <= std::min(ncx - 1, cx1); cx++) {
            int s = chunkSlot(cx, cy);
            if (s >= 0 && chunks[s].ready < drawFrame) continue;
            allReady = false;
            if (s < 0 && !render(cx, cy)) return false;
        }
    int budget = 2;
    for (int cy = ry0; cy <= ry1 && budget > 0; cy++)
        for (int cx = rx0; cx <= rx1 && budget > 0; cx++)
            if (chunkSlot(cx, cy) < 0) { if (!render(cx, cy)) return false; budget--; }
    return allReady;
}

void App::drawWorld() {
    Game& g = game;
    float halfW = gfx::TopW / 2.f / kZoom, halfH = gfx::H / 2.f / kZoom;
    int x0 = std::max(0, (int)std::floor((camX - halfW) / tilesize) - 1);
    int x1 = std::min(g.width - 1, (int)std::ceil((camX + halfW) / tilesize) + 1);
    int y0 = std::max(0, (int)std::floor((camY - halfH) / tilesize) - 1);
    int y1 = std::min(g.height - 1, (int)std::ceil((camY + halfH) / tilesize) + 1);
    float sx, sy;
    float bx = gfx::snapEnabled ? std::floor(camX * kZoom + 0.5f) / kZoom : camX;  // as worldToScreen
    float by = gfx::snapEnabled ? std::floor(camY * kZoom + 0.5f) / kZoom : camY;
    // chunks touching the view: world x in [bx - halfW, bx + halfW] (chunk cx spans 64 world units from chunkLeft)
    auto chunkOf = [](float w) { return (int)std::floor((w + tilesize / 2) / (kChunkTiles * tilesize)); };
    int cx0 = chunkOf(bx - halfW), cx1 = chunkOf(bx + halfW), cy0 = chunkOf(by - halfH), cy1 = chunkOf(by + halfH);
    // whole-pixel positions only: the control scenes that turn snapping off draw directly
    bool cached = floorCache && gfx::snapEnabled && g.width > 0 && updateFloorCache(cx0, cy0, cx1, cy1);
    gfx::begin(gfx::Top, 0x000000ff);
    if (cached) {
        for (int cy = std::max(0, cy0); cy <= cy1; cy++)
            for (int cx = std::max(0, cx0); cx <= cx1; cx++) {
                int s = chunkSlot(cx, cy);
                if (s < 0) continue;  // outside the map
                worldToScreen(*this, chunkLeft(cx), chunkTop(cy), sx, sy);
                gfx::layerDraw(s, sx, sy, kChunkPx, kChunkPx);
            }
    } else if (g.width > 0) {
        drawTerrain(g, envMargin(), x0, y0, x1, y1, bx, by, gfx::TopW / 2.f, gfx::H / 2.f);
    }
    // conveyor joints under the blocks (Conveyor.draw at Layer.blockUnder)
    for (int y = y0 - 1; y <= y1 + 1; y++)
        for (int x = x0 - 1; x <= x1 + 1; x++) {
            Building* b = g.buildAt(x, y);
            if (!b || b->def().type != BType::Conveyor || b->tx != x || b->ty != y || !b->blending || b->constructing) continue;
            const BlockDef& d = b->def();
            int frame = conveyorFrame(*b);
            for (int i = 0; i < 4; i++) {
                if (!(b->blending & (1 << i))) continue;
                int dir = ((b->rotation - i) % 4 + 4) % 4;
                float rot = (i == 0 ? b->rotation : dir) * 90.f;
                static const int dx4[4] = {1, 0, -1, 0}, dy4[4] = {0, 1, 0, -1};
                worldToScreen(*this, x * tilesize + dx4[dir] * tilesize * 0.75f, y * tilesize + dy4[dir] * tilesize * 0.75f, sx, sy);
                gfx::sprite(d.sprExtra + frame * 2 + (i != 0 ? 1 : 0), sx, sy, rot);
            }
        }
    // buildings
    for (int y = y0 - 2; y <= y1 + 2; y++)
        for (int x = x0 - 2; x <= x1 + 2; x++) {
            int bi = g.buildIndexAt(x, y);
            if (bi < 0) continue;
            Building& b = g.builds[bi];
            if (b.tx != x || b.ty != y) continue;
            const BlockDef& d = b.def();
            float off = d.size % 2 == 0 ? tilesize / 2 : 0;
            worldToScreen(*this, x * tilesize + off, y * tilesize + off, sx, sy);
            uint32_t tint = 0xffffffff; float blend = 0;
            if (b.constructing) { tint = 0xffd37f90; blend = 0.6f; }
            drawBlock(b.block, sx, sy, b.rotation, &b, tint, blend);
            if (b.constructing) {
                float w = d.size * tilesize * kZoom;
                gfx::rect(sx - w / 2, sy + w / 2 - 2, w * b.buildProgress, 2, kAccent);
            } else if (b.health < d.health && b.team != TeamDerelict) {
                float w = d.size * tilesize * kZoom;
                gfx::rect(sx - w / 2, sy + w / 2 - 2, w, 2, 0x000000a0);
                gfx::rect(sx - w / 2, sy + w / 2 - 2, w * b.health / d.health, 2, b.team == TeamSharded ? kAccent : kRed);
            }
        }
    // items on conveyors (ConveyorBuild.draw) and bridges
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            Building* b = g.buildAt(x, y);
            if (!b || b->def().type != BType::Conveyor || b->tx != x) continue;
            float r = b->rotation * 1.5707963f;
            float c = std::cos(r), s = std::sin(r);
            for (int i = 0; i < b->len; i++) {
                if (b->ids[i] < 0) continue;
                float v1x = c * tilesize, v1y = s * tilesize;
                // Tmp.v2.trns(rotation * 90, -tilesize / 2, xs[i] * tilesize / 2)
                float ax = -tilesize / 2, ay = b->xs[i] * tilesize / 2;
                float v2x = ax * c - ay * s, v2y = ax * s + ay * c;
                worldToScreen(*this, x * tilesize + v1x * b->ys[i] + v2x, y * tilesize + v1y * b->ys[i] + v2y, sx, sy);
                gfx::sprite(kItems[b->ids[i]].sprWorld, sx, sy, 0, 0.5f, 0.5f);
            }
        }
    // stacks on plastanium conveyors (StackConveyorBuild.draw: stack and item move from the source tile)
    for (int y = y0; y <= y1; y++)
        for (int x = x0; x <= x1; x++) {
            Building* b = g.buildAt(x, y);
            if (!b || b->def().type != BType::StackConveyor || b->link < 0 || b->lastItem < 0 || b->constructing) continue;
            int fx = b->link % g.width, fy = b->link / g.width;
            Building* from = g.buildAt(fx, fy);
            int fromRot = from ? from->rotation : b->rotation;
            float t = 1.f - b->progress;
            float wx = lerp(fx * tilesize, x * tilesize, t), wy = lerp(fy * tilesize, y * tilesize, t);
            float a = (fromRot % 4) * 90.f, bb = (b->rotation % 4) * 90.f;
            if (fromRot % 4 == 3 && b->rotation % 4 == 0) a = -90;
            if (fromRot % 4 == 0 && b->rotation % 4 == 3) a = 360;
            float k = 1.f - std::clamp(b->progress * 2.f, 0.f, 1.f);
            k = k * k * (3 - 2 * k);  // Interp.smooth
            worldToScreen(*this, wx, wy, sx, sy);
            gfx::sprite(b->def().sprRot, sx, sy, lerp(a, bb, k));
            float sz = 0.5f * lerp(std::fmin((float)b->items.total / b->def().itemCapacity, 1.f), 1.f, 0.4f);
            gfx::sprite(kItems[b->lastItem].sprWorld, sx, sy, 0, sz, sz);
        }
    // bridges
    for (auto& b : g.builds) {
        if (!b.alive || (b.def().type != BType::Bridge && b.def().type != BType::LiquidBridge) || b.link < 0) continue;
        float ax, ay, bx, by;
        worldToScreen(*this, b.tx * tilesize, b.ty * tilesize, ax, ay);
        worldToScreen(*this, (b.link % g.width) * tilesize, (b.link / g.width) * tilesize, bx, by);
        if ((ax < -40 && bx < -40) || (ax > 440 && bx > 440) || (ay < -40 && by < -40) || (ay > 280 && by > 280)) continue;
        gfx::line(ax, ay, bx, by, 6, 0x6e7080c0);
        if (b.def().sprTop >= 0) { gfx::sprite(b.def().sprTop, ax, ay); gfx::sprite(b.def().sprTop, bx, by); }
    }
    // power lasers (PowerNode.drawLaser)
    for (auto& b : g.builds) {
        if (!b.alive || b.links.empty()) continue;
        for (int32_t l : b.links) {
            if (l < b.id && g.builds[l].def().type == BType::PowerNode) continue;
            Building& o = g.builds[l];
            if (!o.alive) continue;
            float ox = o.def().size % 2 == 0 ? tilesize / 2 : 0;
            float ax, ay, bx, by;
            worldToScreen(*this, b.tx * tilesize, b.ty * tilesize, ax, ay);
            worldToScreen(*this, o.tx * tilesize + ox, o.ty * tilesize + ox, bx, by);
            float sat = b.powerStatus;
            gfx::line(ax, ay, bx, by, 2.5f, sat > 0.5f ? 0xfbd367c0 : 0xa0a0a0a0);  // Pal.powerLight
        }
    }
    // units
    for (size_t i = 0; i < g.units.size(); i++) {
        Unit& u = g.units[i];
        if (!u.alive) continue;
        const UnitDef& d = u.def();
        worldToScreen(*this, u.x, u.y, sx, sy);
        if (sx < -40 || sx > 440 || sy < -40 || sy > 280) continue;
        uint32_t flash = u.hitTime > 0 ? 0xffffffff : 0;
        if (d.flying) {
            // shadow (Drawf.shadow offset)
            gfx::sprite(d.spr, sx + 6, sy + 6, u.rotation - 90, 1, 1, 0x00000060, 1);
        } else {
            if (d.sprLeg >= 0) {
                float sw = std::sin(u.walkTime * 0.6f) * 3.f;
                float r = (u.rotation) * 0.0174533f;
                for (int side = -1; side <= 1; side += 2) {
                    float lx = sx + std::cos(r) * sw * side, ly = sy - std::sin(r) * sw * side;
                    gfx::sprite(d.sprLeg, lx, ly, u.rotation - 90, (float)side, 1);
                }
            }
            if (d.sprBase >= 0) gfx::sprite(d.sprBase, sx, sy, u.rotation - 90);
        }
        if (d.sprWeapon >= 0) {
            float r = (u.rotation - 90) * 0.0174533f;
            for (int side = -1; side <= 1; side += 2) {
                if (!d.weapon.mirror && side < 0) continue;
                float wx = d.weapon.x * side * kZoom, wy = d.weapon.y * kZoom;
                float ox = wx * std::cos(r) - wy * std::sin(r), oy = wx * std::sin(r) + wy * std::cos(r);
                gfx::sprite(d.sprWeapon, sx + ox, sy - oy, u.rotation - 90, (float)side, 1);
            }
        }
        gfx::sprite(d.spr, sx, sy, u.rotation - 90, 1, 1, flash ? flash : 0xffffffff, flash ? 0.5f : 0);
        if (d.sprCell >= 0) gfx::sprite(d.sprCell, sx, sy, u.rotation - 90, 1, 1, kTeamColor[u.team % 3], 1.f);
        if (u.mineTile >= 0) {
            float mx, my;
            worldToScreen(*this, (u.mineTile % g.width) * tilesize, (u.mineTile / g.width) * tilesize, mx, my);
            gfx::line(sx, sy, mx, my, 1.5f, 0xffd37fc0);
            gfx::rectLine(mx - 8, my - 8, 16, 16, 1, 0xffd37fff);
        }
        for (int k = 0; k < u.nstatus; k++) {
            if ((((int)g.tick >> 3) + k + (int)i) % 3) continue;  // effectChance-like flicker
            uint32_t c = (kStatuses[u.statuses[k].id].color << 8) | 0xff;
            float ox = std::sin(g.tick * 0.21f + k * 2.f + i) * d.hitSize * 0.6f, oy = std::cos(g.tick * 0.17f + k * 3.f) * d.hitSize * 0.6f;
            gfx::rect(sx + ox - 1.5f, sy + oy - 1.5f, 3, 3, c);
        }
        if (u.team == TeamCrux && u.health < d.health) {
            gfx::rect(sx - 8, sy - d.hitSize - 4, 16, 2, 0x000000a0);
            gfx::rect(sx - 8, sy - d.hitSize - 4, 16 * u.health / d.health, 2, kRed);
        }
    }
    // bullets
    for (auto& b : g.bullets) {
        if (!b.alive) continue;
        worldToScreen(*this, b.x, b.y, sx, sy);
        if (sx < -10 || sx > 410 || sy < -10 || sy > 250) continue;
        if (b.def.kind == 6) continue;  // lightning nodes are drawn by the bolt
        if (b.def.kind == 5) {         // plain BulletType (Scorch flames): drawn by its shoot effect, a fading flame
            float f = b.time / b.def.lifetime, r = (2.f + 5.f * f) * kZoom;
            gfx::rect(sx - r / 2, sy - r / 2, r, r, withAlpha(f < 0.5f ? 0xffd37fff : 0xff7f50ff, 0.8f * (1 - f)));
            continue;
        }
        float rot = angleDeg(b.vx, b.vy) - 90;
        uint32_t back = b.team == TeamCrux ? 0xf25555ff : 0xf9c27aff;  // Pal.bulletYellowBack
        if (SPR_bullet_back >= 0) gfx::sprite(SPR_bullet_back, sx, sy, rot, 0.5f, 0.6f, back, 1);
        gfx::sprite(SPR_bullet, sx, sy, rot, 0.5f, 0.6f, 0xffffffff, 1);
    }
    // force projector shields (ForceProjector.drawShield: hexagon, team colour, flashes on hits)
    for (auto& b : g.builds) {
        if (!b.alive || b.def().type != BType::ForceProjector || b.broken || b.constructing) continue;
        float rr = g.shieldRadius(b);
        if (rr < 1) continue;
        float off = tilesize / 2 * (b.def().size % 2 == 0);
        worldToScreen(*this, b.tx * tilesize + off, b.ty * tilesize + off, sx, sy);
        float r = rr * kZoom;
        if (sx + r < 0 || sx - r > gfx::TopW || sy + r < 0 || sy - r > gfx::H) continue;
        uint32_t c = kTeamColor[b.team % 3];
        uint32_t edge = withAlpha(c, 0.55f + 0.45f * std::fmax(0.f, b.shieldHit));
        for (int k = 0; k < 6; k++) {
            float a0 = k * 1.0471976f, a1 = (k + 1) * 1.0471976f;
            gfx::line(sx + std::cos(a0) * r, sy - std::sin(a0) * r, sx + std::cos(a1) * r, sy - std::sin(a1) * r, 1.5f, edge);
        }
        // translucent fill: horizontal strips of the hexagon (no triangle primitive in the gfx layer)
        uint32_t fill = withAlpha(c, 0.12f + 0.15f * std::fmax(0.f, b.shieldHit));
        float h = r * 0.8660254f;
        for (float yy = -h; yy < h; yy += 4) {
            float hw = r - std::fabs(yy + 2) / 0.8660254f * 0.5f;
            gfx::rect(sx - hw, sy + yy, hw * 2, std::fmin(4.f, h - yy), fill);
        }
    }
    // tractor beams (TractorBeamTurret.draw: laser from the turret to the target, width = strength)
    for (auto& b : g.builds) {
        if (!b.alive || b.def().type != BType::TractorBeam || b.time <= 0 || b.targetUnit < 0) continue;
        Unit& u = g.units[b.targetUnit];
        if (!u.alive) continue;
        float ax, ay, bx2, by2;
        float off = tilesize / 2 * (b.def().size % 2 == 0);
        worldToScreen(*this, b.tx * tilesize + off, b.ty * tilesize + off, ax, ay);
        worldToScreen(*this, u.x, u.y, bx2, by2);
        gfx::line(ax, ay, bx2, by2, 1.f + 2.f * b.strength, withAlpha(0xa9d8ffff, 0.8f));
    }
    // fires (FireComp.draw: 40 frames, alpha = warmup / 20)
    for (auto& f : g.fires) {
        worldToScreen(*this, (f.tile % g.width) * tilesize, (f.tile / g.width) * tilesize, sx, sy);
        if (sx < -30 || sx > 430 || sy < -30 || sy > 270) continue;
        int frame = std::min(7, (int)f.anim / 5);
        gfx::sprite(SPR_fire0 + frame, sx, sy, 0, 1, 1, withAlpha(0xffffffff, std::fmin(1.f, f.warmup / 20.f)), 0);
    }
    // lightning (Fx.lightning: polyline, width shrinking with fout)
    for (auto& bo : g.bolts) {
        float fout = 1.f - bo.time / bo.life;
        for (int k = 0; k + 1 < bo.n; k++) {
            float ax, ay, bx2, by2;
            worldToScreen(*this, bo.x[k], bo.y[k], ax, ay);
            worldToScreen(*this, bo.x[k + 1], bo.y[k + 1], bx2, by2);
            gfx::line(ax, ay, bx2, by2, 2.5f * fout + 0.5f, withAlpha((bo.color << 8) | 0xff, fout));
            gfx::line(ax, ay, bx2, by2, 1.f * fout + 0.3f, withAlpha(0xffffffff, fout));
        }
    }
    // effects
    for (auto& e : g.effects) {
        worldToScreen(*this, e.x, e.y, sx, sy);
        float f = e.time / e.life;
        if (e.kind == 3 || e.kind == 6) {  // laser (LaserBulletType.draw) / point defense beam
            float r = e.angle * 0.0174533f, L = e.len * kZoom;
            float ex = sx + std::cos(r) * L, ey = sy - std::sin(r) * L;
            float w = (e.kind == 3 ? 7.5f : 1.5f) * (1.f - f);  // width 15 world units / 2 at our scale
            gfx::line(sx, sy, ex, ey, w * 1.6f, withAlpha((e.color << 8) | 0xff, 0.4f * (1 - f)));
            gfx::line(sx, sy, ex, ey, w, withAlpha((e.color << 8) | 0xff, 1 - f));
            gfx::line(sx, sy, ex, ey, w * 0.4f, withAlpha(0xffffffff, 1 - f));
            continue;
        }
        if (e.kind == 7) {  // turret charge (lancerLaserCharge): growing dot
            float r = e.size * kZoom * f;
            gfx::rect(sx - r / 2, sy - r / 2, r, r, withAlpha((e.color << 8) | 0xff, 0.8f));
            continue;
        }
        float r = e.size * kZoom * (e.kind ? (0.4f + f) : 1.f);
        uint32_t c = withAlpha((e.color << 8) | 0xff, 1 - f);
        if (e.kind == 0) gfx::rect(sx - r / 2, sy - r / 2, r, r, c);
        else gfx::rectLine(sx - r, sy - r, r * 2, r * 2, 2, c);
    }
    // build plans
    for (auto& p : g.plans) {
        const BlockDef& d = kBlocks[p.block];
        float off = d.size % 2 == 0 ? tilesize / 2 : 0;
        worldToScreen(*this, p.tx * tilesize + off, p.ty * tilesize + off, sx, sy);
        float w = d.size * tilesize * kZoom;
        if (sx < -w || sx > gfx::TopW + w || sy < -w || sy > gfx::H + w) continue;  // off-screen plan
        if (p.breaking) { gfx::rectLine(sx - w / 2, sy - w / 2, w, w, 1.5f, kRed); continue; }
        // BuildPlan preview: the block as it will look (conveyor curves included), lightly
        // accent-tinted like Mindustry's plan shader; outline only for non-belt blocks
        drawBlock(p.block, sx, sy, d.rotate ? p.rotation : 0, nullptr, 0xffd37f88, 0.25f, p.tx, p.ty);
        if (d.type != BType::Conveyor) gfx::rectLine(sx - w / 2, sy - w / 2, w, w, 1, 0xffd37f90);
    }
    // configuration / hover overlays: laser range, links, candidates (PowerNode.drawConfigure)
    if (screen == Screen::Game && !hideHud) {
        auto centre = [&](const Building& o, float& ox, float& oy) {
            float off = o.def().size % 2 == 0 ? tilesize / 2 : 0;
            worldToScreen(*this, o.tx * tilesize + off, o.ty * tilesize + off, ox, oy);
        };
        auto box = [&](const Building& o, uint32_t c) {
            float ox, oy; centre(o, ox, oy);
            float w = o.def().size * tilesize * kZoom;
            gfx::rectLine(ox - w / 2 - 1, oy - w / 2 - 1, w + 2, w + 2, 1.5f, c);
        };
        auto circle = [&](float x, float y, float r, uint32_t c) {
            for (int k = 0; k < 40; k++) {
                float a0 = k / 40.f * 6.2831853f, a1 = (k + 1) / 40.f * 6.2831853f;
                gfx::line(x + std::cos(a0) * r, y + std::sin(a0) * r, x + std::cos(a1) * r, y + std::sin(a1) * r, 1, c);
            }
        };
        Building* sel = configuring >= 0 && g.builds[configuring].alive ? &g.builds[configuring] : g.buildAt(cursorTX, cursorTY);
        if (sel && sel->team == TeamSharded) {
            const BlockDef& d = sel->def();
            float ox, oy; centre(*sel, ox, oy);
            if (d.type == BType::UnitFactory && sel->rallyTile >= 0) {
                float rx, ry;
                worldToScreen(*this, (sel->rallyTile % g.width) * tilesize, (sel->rallyTile / g.width) * tilesize, rx, ry);
                gfx::line(ox, oy, rx, ry, 1, 0xffd37f90);
                gfx::rectLine(rx - 4, ry - 4, 8, 8, 1.5f, kAccent);
            } else if (d.type == BType::PowerNode) {
                circle(ox, oy, d.laserRange * tilesize * kZoom + d.size * tilesize, configuring >= 0 ? kAccent : 0xffd37f80);
                if (configuring >= 0)
                    for (auto& o : g.builds)
                        if (o.alive && o.id != sel->id && g.powerLinkValid(*sel, o, false)) box(o, 0xffffff50);
                for (int32_t l : sel->links) if (g.builds[l].alive) box(g.builds[l], kAccent);
            } else if (d.type == BType::Bridge || d.type == BType::LiquidBridge) {
                for (int dir = 0; dir < 4; dir++)
                    for (int k = 1; k <= (int)d.range; k++) {
                        static const int dx4[4] = {1, 0, -1, 0}, dy4[4] = {0, 1, 0, -1};
                        float bx, by;
                        worldToScreen(*this, (sel->tx + dx4[dir] * k) * tilesize, (sel->ty + dy4[dir] * k) * tilesize, bx, by);
                        gfx::rect(bx - 2, by - 2, 4, 4, configuring >= 0 ? 0xffd37fb0 : 0xffd37f50);
                    }
                if (sel->link >= 0) { Building* t = g.buildAt(sel->link % g.width, sel->link / g.width); if (t) box(*t, kAccent); }
            } else if (sel->graph >= 0) {
                for (auto& o : g.builds)
                    if (o.alive && o.def().type == BType::PowerNode && std::find(o.links.begin(), o.links.end(), sel->id) != o.links.end()) box(o, kAccent);
            }
            if (configuring >= 0) box(*sel, 0xffffffff);
        }
        // placing a power block: range and the links it will make (PowerNode.getPotentialLinks)
        int blk = selectedBlock();
        if (mode == Mode::Build && configuring < 0 && !g.buildAt(cursorTX, cursorTY) && kBlocks[blk].type == BType::PowerNode) {
            const BlockDef& d = kBlocks[blk];
            float px0, py0;
            worldToScreen(*this, cursorTX * tilesize, cursorTY * tilesize, px0, py0);
            circle(px0, py0, d.laserRange * tilesize * kZoom + tilesize, 0xffd37f90);
            for (int32_t l : g.potentialPowerLinks((int16_t)blk, cursorTX, cursorTY, TeamSharded)) {
                float lx, ly; centre(g.builds[l], lx, ly);
                gfx::line(px0, py0, lx, ly, 1.5f, 0xfbd367a0);
                box(g.builds[l], 0xfbd367c0);
            }
        }
    }
    // cursor
    if (screen == Screen::Game && !hideHud) {
        int px = (int)std::floor(camX / tilesize + 0.5f), py = (int)std::floor(camY / tilesize + 0.5f);
        int cx = px + cursorDX, cy = py + cursorDY;
        Building* hover = g.buildAt(cx, cy);
        if (mode == Mode::Build && hover && (configuring >= 0 || hover->block != selectedBlock() || !kBlocks[hover->block].rotate)) {
            // over an existing building: selection outline (Mindustry hover), not a red ghost
            float off = hover->def().size % 2 == 0 ? tilesize / 2 : 0;
            worldToScreen(*this, hover->tx * tilesize + off, hover->ty * tilesize + off, sx, sy);
            float w = hover->def().size * tilesize * kZoom;
            gfx::rectLine(sx - w / 2 - 1, sy - w / 2 - 1, w + 2, w + 2, 1.5f, 0xffffffd0);
        } else if (mode == Mode::Build) {
            int blk = selectedBlock();
            const BlockDef& d = kBlocks[blk];
            float off = d.size % 2 == 0 ? tilesize / 2 : 0;
            worldToScreen(*this, cx * tilesize + off, cy * tilesize + off, sx, sy);
            bool ok = g.canQueueBuild(cx, cy, (int16_t)blk, rotation);
            float w = d.size * tilesize * kZoom;
            if (ok) drawBlock(blk, sx, sy, d.rotate ? rotation : 0, nullptr, 0xffffffa0, 0, cx, cy);
            gfx::rectLine(sx - w / 2 - 2, sy - w / 2 - 2, w + 4, w + 4, 3.f, 0x252525dc);
            gfx::rectLine(sx - w / 2 - 1, sy - w / 2 - 1, w + 2, w + 2, 1.5f, ok ? kAccent : kRed);
            if (d.rotate) {
                float r = rotation * 1.5707963f;
                gfx::line(sx, sy, sx + std::cos(r) * w * 0.7f, sy - std::sin(r) * w * 0.7f, 2, kAccent);
            }
            if (isTurret(d.type) || d.type == BType::MendProjector || d.type == BType::OverdriveProjector || d.type == BType::ForceProjector) {
                // turret / projector range circle (Drawf.dashCircle)
                float rr = (d.type == BType::ForceProjector ? d.radius : d.range) * kZoom;
                for (int k = 0; k < 32; k++) {
                    float a0 = k / 32.f * 6.2831853f, a1 = (k + 1) / 32.f * 6.2831853f;
                    gfx::line(sx + std::cos(a0) * rr, sy + std::sin(a0) * rr, sx + std::cos(a1) * rr, sy + std::sin(a1) * rr, 1, 0xffd37f80);
                }
            }
        } else {
            worldToScreen(*this, cx * tilesize, cy * tilesize, sx, sy);
            gfx::rectLine(sx - 9, sy - 9, 18, 18, 1.5f, mode == Mode::Break ? kRed : 0x8ae3dfff);
            if (mode == Mode::Schematic && schemDragging) {  // copy area (Pal.accent)
                float ax, ay, bx, by;
                worldToScreen(*this, std::min(schX0, schX1) * tilesize - tilesize / 2, std::max(schY0, schY1) * tilesize + tilesize / 2, ax, ay);
                worldToScreen(*this, std::max(schX0, schX1) * tilesize + tilesize / 2, std::min(schY0, schY1) * tilesize - tilesize / 2, bx, by);
                gfx::rect(ax, ay, bx - ax, by - ay, 0xffd37f30);
                gfx::rectLine(ax, ay, bx - ax, by - ay, 1.5f, kAccent);
            }
            if (mode == Mode::Schematic && !schem.empty()) {  // paste preview: every block as a translucent ghost
                int x0 = cx - schem.w / 2, y0 = cy - schem.h / 2;
                for (auto& t : schem.tiles) {
                    const BlockDef& d = kBlocks[t.block];
                    float off = d.size % 2 == 0 ? tilesize / 2 : 0;
                    float gx, gy;
                    worldToScreen(*this, (x0 + t.dx) * tilesize + off, (y0 + t.dy) * tilesize + off, gx, gy);
                    bool ok = g.validPlace(t.block, x0 + t.dx, y0 + t.dy, t.rotation, TeamSharded);
                    drawBlock(t.block, gx, gy, d.rotate ? t.rotation : 0, nullptr, ok ? 0xffffffa0 : 0xe55454a0, ok ? 0 : 0.5f, x0 + t.dx, y0 + t.dy);
                }
                float ax, ay;
                worldToScreen(*this, x0 * tilesize - tilesize / 2, (y0 + schem.h) * tilesize - tilesize / 2, ax, ay);
                gfx::rectLine(ax, ay, schem.w * tilesize * kZoom, schem.h * tilesize * kZoom, 1, 0xffd37f90);
            }
            if (mode == Mode::Break && (breakDragging || areaPending)) {  // demolition area
                float ax, ay, bx, by;
                worldToScreen(*this, std::min(breakX0, breakX1) * tilesize - tilesize / 2, std::max(breakY0, breakY1) * tilesize + tilesize / 2, ax, ay);
                worldToScreen(*this, std::max(breakX0, breakX1) * tilesize + tilesize / 2, std::min(breakY0, breakY1) * tilesize - tilesize / 2, bx, by);
                gfx::rect(ax, ay, bx - ax, by - ay, 0xe5545430);
                gfx::rectLine(ax, ay, bx - ax, by - ay, 1.5f, kRed);
            }
        }
    }
}

static std::string fmtTime(float ticks) {
    int s = (int)(ticks / 60);
    std::snprintf(buf, sizeof buf, "%d:%02d", s / 60, s % 60);
    return buf;
}

void App::drawHud() {
    Game& g = game;
    // wave panel, like the desktop HUD's top-left wave box
    // HudFragment wave table (Tex.wavepane) with the next wave's composition (wave info: unit icon x amount)
    int previewN = 0;
    for (auto& grp : g.waves) if (grp.getSpawned(g.wave - 1) > 0) previewN++;
    float paneH = previewN > 0 && g.wavesEnabled ? 44.f : 30.f;
    gfx::nine(NINE_WAVEPANE, 0, 0, 150, paneH);
    if (paneH > 30) {
        float px = 4;
        for (auto& grp : g.waves) {
            int n = grp.getSpawned(g.wave - 1) * std::max<int>(1, (int)g.spawns.size());
            if (n <= 0 || px > 130) continue;
            const UnitDef& ud = kUnits[grp.type];
            float sc = 12.f / std::fmax(1.f, (float)gfx::spriteW(ud.spr));
            gfx::sprite(ud.spr, px + 6, 36, 0, sc, sc);
            std::snprintf(buf, sizeof buf, "x%d", n);
            gfx::text(px + 13, 30, 0.36f, grp.getShield(g.wave - 1) > 0 ? 0x8ae3dfff : 0xffffffff, buf);
            px += 20 + gfx::textWidth(buf, 0.36f);
        }
    }
    if (g.winWave > 0) std::snprintf(buf, sizeof buf, "%s %d/%d", lang.ui("wave").c_str(), g.wave, g.winWave);
    else std::snprintf(buf, sizeof buf, "%s %d", lang.ui("wave").c_str(), g.wave);
    gfx::text(4, 2, 0.5f, kAccent, buf);
    int en = g.enemies();
    if (en > 0) std::snprintf(buf, sizeof buf, "%d %s", en, lang.ui("enemies").c_str());
    else std::snprintf(buf, sizeof buf, "%s %s", lang.ui("in").c_str(), fmtTime(g.wavetime).c_str());
    gfx::text(4, 16, 0.4f, 0xffffffff, buf);
    // HudFragment objectives (MapObjectives): text of every active objective, top right, Styles.black6
    {
        std::vector<std::string> lines;
        for (size_t i = 0; i < g.objectives.size() && lines.size() < 8; i++) {
            if (!g.objectiveActive(i)) continue;
            const Objective& o = g.objectives[i];
            std::string t = !o.marker.empty() ? lang.get(o.marker, "") : "";
            if (!o.text.empty()) {
                std::string extra = lang.get(o.text, "");
                size_t p = extra.find("{0}");
                if (p != std::string::npos) extra.replace(p, 3, fmtTime(std::fmax(0.f, o.duration - o.countup)));
                t = t.empty() ? extra : t + "\n" + extra;
            }
            for (auto& l : wrapText(t, 0.36f, 236)) if (lines.size() < 9) lines.push_back(l);
        }
        if (!lines.empty()) {
            float h = lines.size() * 11 + 6;
            gfx::rect(156, 0, 244, h, 0x00000099);
            for (size_t k = 0; k < lines.size(); k++) gfx::text(160, 3 + k * 11, 0.36f, 0xffffffff, lines[k].c_str());
        }
    }
    // CoreItemsDisplay: under the wave table, Styles.black6, icon + amount, 3 per row
    if (Building* core = g.core(TeamSharded)) {
        int n = 0;
        for (int i = 0; i < ITEM_COUNT; i++) if (core->items.amount[i] > 0) n++;
        n = std::min(n, 15);
        if (n > 0) {
            int rows = (n + 2) / 3;
            gfx::rect(0, paneH, 150, rows * 14 + 4, 0x00000099);
            int k = 0;
            for (int i = 0; i < ITEM_COUNT && k < n; i++) {
                if (core->items.amount[i] <= 0) continue;
                float x = 2 + (k % 3) * 50, y = paneH + 2 + (k / 3) * 14;
                gfx::sprite(kItems[i].spr, x + 6, y + 6, 0, 0.75f, 0.75f);
                int a = core->items.amount[i];
                if (a >= 10000) std::snprintf(buf, sizeof buf, "%dk", a / 1000); else std::snprintf(buf, sizeof buf, "%d", a);
                gfx::text(x + 14, y - 1, 0.38f, 0xffffffff, buf);
                k++;
            }
        }
    }
    if (g.player >= 0) {
        Unit& u = g.units[g.player];
        if (u.stackAmount > 0) {
            gfx::sprite(kItems[u.stackItem].spr, 380, 12);
            std::snprintf(buf, sizeof buf, "%d", u.stackAmount);
            gfx::text(368, 4, 0.45f, 0xffffffff, buf, 2);
        }
    }
    if (screen == Screen::Pause) {
        gfx::rect(0, 0, 400, 240, 0x00000090);
        gfx::text(200, 100, 0.9f, kAccent, lang.ui("paused").c_str(), 1);
    }
    if (screen == Screen::End) {
        gfx::rect(0, 80, 400, 70, 0x000000c0);
        bool won = g.state == GameState::Won;
        gfx::text(200, 92, 0.8f, won ? kAccent : kRed, lang.ui(won ? "captured" : "lost").c_str(), 1);
        gfx::text(200, 126, 0.45f, 0xffffffff, modeName().c_str(), 1);
    }
    for (auto& rb : g.builds)
        if (rb.alive && rb.team == TeamSharded && rb.def().type == BType::Reactor && rb.heat > 0.46f) {
            gfx::rect(0, 32, 400, 16, ((int)(g.tick / 15) % 2) ? 0xe55454c0 : 0x80202080);
            gfx::text(200, 33, 0.4f, 0xffffffff, lang.ui("reactoralert").c_str(), 1);
            break;
        }
    if (toastTime > 0 && !toast.empty()) {
        float a = std::fmin(1.f, toastTime / 30.f);
        int lines = 1 + (int)std::count(toast.begin(), toast.end(), '\n');
        gfx::rect(0, 240 - 8 - lines * 14, 400, 8 + lines * 14, withAlpha(0x000000ff, 0.6f * a));
        gfx::text(200, 240 - 4 - lines * 14, 0.42f, withAlpha(0xffffffff, a), toast.c_str(), 1);
    }
}

void App::drawBottom() {
    Game& g = game;
    gfx::begin(gfx::Bottom, 0x000000ff);  // dialogs on Styles.black
    if (screen == Screen::Pause) {
        const char* items[5] = {"resume", "techtree", "database", "savequit", "quit"};
        panelHeader(lang.ui("paused"), 3);
        // measured on this console: frames per second, CPU time of the simulation and of the draw calls
        std::snprintf(buf, sizeof buf, "%.1f FPS   sim %.1f ms   %s %.1f ms", perf.fps, perf.simMs, lang.ui("drawcpu").c_str(), perf.drawMs);
        gfx::text(160, 33, 0.38f, kGray, buf, 1);
        for (int i = 0; i < 5; i++) {
            float y = 72 + i * 27;
            choiceFace(30, y, 260, 24, i == pauseIndex);
            std::string label = i == 1 ? lang.get("techtree", "Tech tree") : i == 2 ? lang.get("database", "Database") : lang.ui(items[i]);
            gfx::text(160, y + 3, 0.46f, 0xffffffff, label.c_str(), 1);
        }
        if (autosaveMinutes) std::snprintf(buf, sizeof buf, "%s %u min", lang.ui("autosave").c_str(), autosaveMinutes);
        else std::snprintf(buf, sizeof buf, "%s %s", lang.ui("autosave").c_str(), lang.ui("off").c_str());
        choiceFace(30, 49, 260, 20, false);
        gfx::text(160, 51, 0.40f, 0xffffffff, buf, 1);
        std::snprintf(buf, sizeof buf, "L   -       BGM  %u%%       +   R", musicVolume);
        gfx::rect(30, 231, 260, 3, kPanelLight);
        gfx::rect(30, 231, 260.f * musicVolume / 100.f, 3, kAccent);
        gfx::text(160, 209, 0.5f, kAccent, buf, 1);
        return;
    }
    if (screen == Screen::End) {
        gfx::text(160, 100, 0.55f, 0xffffffff, lang.ui("menu").c_str(), 1);
        gfx::text(160, 130, 0.45f, kGray, "A", 1);
        return;
    }
    // top bar: wave + next wave button (HudFragment "skip wave")
    gfx::nine(NINE_WAVEPANE, 0, 0, 320, 20);
    std::snprintf(buf, sizeof buf, "%s  %s %d", modeName().c_str(), lang.ui("wave").c_str(), g.wave);
    gfx::text(4, 3, 0.42f, kAccent, buf);
    choiceFace(238, 1, 80, 18, false);
    choiceFace(206, 1, 28, 18, minimap);  // Icon.map: minimap
    gfx::sprite(ICON_MAP, 220, 10, 0, 0.7f, 0.7f, minimap ? kAccent : 0xffffffff, 1.f);
    gfx::text(278, 3, 0.4f, 0xffffffff, lang.ui("nextwave").c_str(), 1);

    Building* c = g.core(TeamSharded);
    if (minimap) drawMinimap();
    else {
    // category tabs: icon of the first block, 16x16 composite (Block.icons())
    auto cats = usedCategories();
    auto list = blocksIn(category);
    PalettePage page(list.size(), selected[category]);
    int margin = page.margin();
    int tw = (320 - 2 * margin) / std::max(1, (int)cats.size());
    if (margin) {
        choiceFace(0, kTabY, margin - 1, kTabH, false);
        gfx::text(margin / 2, kTabY + 5, 0.50f, kAccent, "<", 1);
        choiceFace(321 - margin, kTabY, margin - 1, kTabH, false);
        std::snprintf(buf, sizeof buf, "%d/%d >", page.page + 1, page.pages);
        gfx::text(320 - margin / 2, kTabY + 5, 0.40f, kAccent, buf, 1);
    }
    for (size_t i = 0; i < cats.size(); i++) {
        float x = margin + i * tw;
        bool sel = cats[i] == category;
        // PlacementFragment category buttons: Styles.clearTogglei, checked = Tex.flatDown (gold rim)
        if (sel) gfx::nine(NINE_FLAT_DOWN_BASE, x + 1, kTabY, tw - 2, kTabH);
        auto list = blocksIn(cats[i]);
        if (!list.empty() && kBlocks[list[0]].sprIcon >= 0)
            gfx::sprite(kBlocks[list[0]].sprIcon + 1, x + tw / 2.f, kTabY + (kTabH - 2) / 2.f);
    }
    bool itemGrid = configuring >= 0 && g.builds[configuring].alive &&
                    (g.builds[configuring].def().type == BType::Sorter || g.builds[configuring].def().type == BType::Unloader);
    bool factoryGrid = configuring >= 0 && g.builds[configuring].alive &&
                       g.builds[configuring].def().type == BType::UnitFactory;
    if (factoryGrid) {
        const Building& b = g.builds[configuring];
        for (int i = 0; i < b.def().nplans; ++i) {
            FactoryCell cell = factoryCell(i);
            const auto& plan = b.def().plans[i];
            const UnitDef& unit = kUnits[plan.unit];
            choiceFace(cell.x, cell.y, cell.w, kCellH - 3, b.factorySelected && b.plan == i);
            gfx::sprite(unit.spr, cell.x + 17, cell.y + 18);
            gfx::text(cell.x + 36, cell.y + 1, 0.45f, 0xffffffff, lang.get(std::string("unit.") + unit.name + ".name", unit.name).c_str());
            float x = cell.x + 36;
            for (int j = 0; j < plan.nreq; ++j) {
                const Stack& cost = plan.req[j];
                gfx::sprite(kItems[cost.item].spr, x + 5, cell.y + 25, 0, 0.75f, 0.75f);
                std::snprintf(buf, sizeof buf, "%d", cost.amount);
                gfx::text(x + 12, cell.y + 18, 0.38f, b.items.has(cost.item, cost.amount) ? 0xffffffff : kRed, buf);
                x += 37;
            }
        }
        choiceFace(groupCell.x, groupCell.y, groupCell.w, kCellH - 3, commandDeployed);
        gfx::text(239, kGridY + 10, 0.43f, 0xffffffff, lang.ui("cfg.group").c_str(), 1);
    }
    if (itemGrid) {
        // ItemSelection: 8 x 2 grid of item icons, the selected one framed in accent
        int sel = g.builds[configuring].sortItem;
        for (int i = 0; i < ITEM_COUNT; i++) {
            float x = (i % 8) * 40 + 2, y = kGridY + (i / 8) * kCellH;
            choiceFace(x, y, 37, kCellH - 3, i == sel);
            gfx::sprite(kItems[i].spr, x + 18.5f, y + (kCellH - 3) / 2.f, 0, 1, 1);
        }
    }
    // block grid: 32x32 composite icons at 1:1
    int selIndex = std::clamp(selected[category], 0, std::max(0, (int)list.size() - 1));
    for (int slot = 0; slot < PalettePage::capacity && !itemGrid && !factoryGrid; ++slot) {
        int i = page.first() + slot;
        if (i >= (int)list.size()) break;
        float x = (slot % kCols) * kCellW + 3, y = kGridY + (slot / kCols) * kCellH;  // kRows rows
        const BlockDef& d = kBlocks[list[i]];
        bool afford = c != nullptr;
        for (int r = 0; r < d.nreq && c; r++) if (c->items.amount[d.req[r].item] < d.req[r].amount) afford = false;
        bool sel = (int)i == selIndex && mode == Mode::Build;
        // block buttons: Styles.selecti, the selected one framed by Tex.buttonSelect
        if (sel) gfx::nine(NINE_BUTTON_SELECT, x, y, kCellW - 4, kCellH - 3);
        if (d.sprIcon >= 0)
            gfx::sprite(d.sprIcon, x + (kCellW - 4) / 2.f, y + (kCellH - 3) / 2.f, 0, 1, 1,
                        afford ? 0xffffffff : 0x9a9a9aff, afford ? 0 : 0.55f);  // Pal.gray tint when unaffordable
    }
    // configured or hovered building: status sheet (Building.status / BlockStatus)
    Building* insp = configuring >= 0 && g.builds[configuring].alive ? &g.builds[configuring] : g.buildAt(cursorTX, cursorTY);
    if (insp && insp->team != TeamCrux && mode != Mode::Mine) {
        drawInspect(*insp);
    } else
    // selected block sheet: same icon, localized name, category, requirements (have/need)
    if (!list.empty()) {
        int blk = list[selIndex];
        const BlockDef& d = kBlocks[blk];
        pane(0, kInfoY, 320, 45);
        if (d.sprIcon >= 0) gfx::sprite(d.sprIcon, 21, kInfoY + 22);
        gfx::text(42, kInfoY + 2, 0.45f, kAccent, lang.blockName(blk).c_str());
        gfx::text(316, kInfoY + 3, 0.38f, kGray, (lang.code == "fr" ? kCategoryFr : kCategoryEn)[category], 2);
        float x = 42;
        for (int r = 0; r < d.nreq; r++) {
            int it = d.req[r].item;
            bool ok = c && c->items.amount[it] >= d.req[r].amount;
            gfx::sprite(kItems[it].spr, x + 8, kInfoY + 32);
            std::snprintf(buf, sizeof buf, "%d", d.req[r].amount);
            gfx::text(x + 18, kInfoY + 24, 0.42f, ok ? 0xffffffff : kRed, buf);
            x += 26 + gfx::textWidth(buf, 0.42f);
        }
        if (d.powerUse > 0) { std::snprintf(buf, sizeof buf, "-%.0f/s", d.powerUse * 60); gfx::text(316, kInfoY + 24, 0.4f, 0xfbd367ff, buf, 2); }
        if (d.powerProduction > 0) { std::snprintf(buf, sizeof buf, "+%.0f/s", d.powerProduction * 60); gfx::text(316, kInfoY + 24, 0.4f, 0xfbd367ff, buf, 2); }
    }
    }  // !minimap
    // placement bar (MobileInput.buildPlacementUI): Pal.gray rule, then Styles.clearNoneTogglei icon buttons,
    // the checked one drawn in Pal.accent: break, mine, schematic, rotate (arrow turned with the rotation), confirm
    gfx::rect(0, 211, 320, 2, 0x454545ff);
    bool canConfirm = areaPending || (mode == Mode::Schematic && !schem.empty());
    const int icons[5] = {ICON_HAMMER, ICON_PICK, ICON_COPY, ICON_RIGHT, ICON_OK};
    for (int i = 0; i < 5; i++) {
        bool checked = (i == 0 && mode == Mode::Break) || (i == 1 && mode == Mode::Mine) || (i == 2 && mode == Mode::Schematic);
        uint32_t col = checked ? (i == 0 ? kRed : kAccent) : (i == 4 && !canConfirm) ? 0x707070ff : 0xffffffff;
        float rot = i == 3 ? (mode == Mode::Schematic ? 0.f : rotation * 90.f) : 0.f;
        int ic = (i == 3 && mode == Mode::Schematic) ? ICON_ROTATE : icons[i];
        gfx::sprite(ic, i * 64 + 32, 226, rot, 1, 1, col, 1.f);
        if (checked) gfx::rect(i * 64 + 12, 237, 40, 2, i == 0 ? kRed : kAccent);
    }
}

void App::drawMenu() {
    gfx::begin(gfx::Top, 0x1a1a1aff);
    // scrolling backdrop of upstream floor sprites
    static float t = 0; t += 0.25f;
    for (int y = -1; y < 16; y++)
        for (int x = -1; x < 26; x++) {
            int tx = x + (int)(t / 16), ty = y;
            const BlockDef& d = kBlocks[(hash2(tx / 6, ty / 5) % 3) == 0 ? B_snow : (hash2(tx / 7, ty / 4) % 2 ? B_basalt : B_ice)];
            int s = variantSprite(d, tx, ty);
            if (s >= 0) gfx::sprite(s, x * 16 - std::fmod(t, 16.f) + 8, y * 16 + 8, 0, 1, 1, 0x707070ff, 0.35f);
        }
    gfx::sprite(SPR_logo, 200, 70);
    gfx::text(200, 112, 0.45f, 0xffffffff, "Old 3DS / New 3DS  -  Mindustry v146 (Anuke)", 1);
    gfx::text(200, 214, 0.38f, kGray, "github.com/Anuken/Mindustry  -  GPLv3", 1);
    if (toastTime > 0) gfx::text(200, 190, 0.45f, kRed, toast.c_str(), 1);

    gfx::begin(gfx::Bottom, 0x000000ff);  // dialogs on Styles.black
    if (customOpen) {
        // CustomGameDialog adapted: mode, difficulty, seed (random map), play / continue
        panelHeader(lang.get("customgame", "Custom game"), 1);
        static const char* diffFr[3] = {"Facile", "Normale", "Difficile"}, *diffEn[3] = {"Easy", "Normal", "Hard"};
        std::string rows[5];
        rows[0] = customMode == 1 ? lang.get("mode.survival.name", "Survival") : lang.get("mode.sandbox.name", "Sandbox");
        rows[1] = std::string(lang.code == "fr" ? "Difficulté : " : "Difficulty: ") + (lang.code == "fr" ? diffFr : diffEn)[customDiff];
        std::snprintf(buf, sizeof buf, "%s  #%08X  (X)", lang.get("map.random", "Random map").c_str(), (unsigned)customSeed);
        rows[2] = buf;
        rows[3] = lang.get("newgame", "New game");
        rows[4] = lang.ui("continue");
        for (int i = 0; i < 5; i++) {
            float y = 40 + i * 36;
            bool enabled = i != 4 || hasCustomSave;
            if (i == 1 && customMode == 2) enabled = false;
            choiceFace(8, y, 304, 32, i == customIndex, enabled);
            gfx::text(160, y + 8, 0.46f, i == 3 ? kAccent : 0xffffffff, rows[i].c_str(), 1);
        }
        gfx::text(312, 6, 0.36f, kGray, ("B : " + lang.get("back", "Back")).c_str(), 2);
        return;
    }
    panelHeader(lang.ui("sectors"), 1);
    for (int i = 0; i <= SECTOR_COUNT + 1; i++) {
        float y = 34 + i * 29;
        bool sel = i == menuIndex;
        bool available = i >= SECTOR_COUNT || i == 0 || captured[i - 1] || captured[i] || hasSave[i];
        choiceFace(8, y, 304, 27, sel, available);
        if (i == SECTOR_COUNT + 1) { gfx::text(160, y + 5, 0.48f, 0xffffffff, lang.ui("exit").c_str(), 1); continue; }
        if (i == SECTOR_COUNT) { gfx::text(160, y + 5, 0.48f, kAccent, lang.get("customgame", "Custom game").c_str(), 1); continue; }
        if (!available) {
            gfx::rectLine(295, y + 9, 8, 9, 1, kGray);
            gfx::rect(293, y + 15, 12, 8, kGray);
        }
        gfx::text(16, y + 1, 0.46f, available ? 0xffffffff : kGray, lang.sectorName(i).c_str());
        if (captured[i]) std::snprintf(buf, sizeof buf, "%s", lang.ui("done").c_str());
        else std::snprintf(buf, sizeof buf, "%s %d %s", lang.ui("survive").c_str(), kSectors[i].captureWave, lang.ui("waves").c_str());
        gfx::text(16, y + 14, 0.34f, captured[i] ? kAccent : kGray, buf);
        if (hasSave[i]) {
            gfx::rect(250, y + 2, 60, 23, 0x3a3a3aff);
            gfx::text(280, y + 6, 0.4f, kAccent, lang.ui("continue").c_str(), 1);
        }
    }
}

}  // namespace mdt

// Nintendo 3DS entry point and citro2d backend.
#include <3ds.h>
#include <citro2d.h>
#include <sys/stat.h>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "app.hpp"
#include "music.hpp"
#include "gfx.hpp"
#include "gfx_quad.hpp"
#include "sprites_gen.hpp"

// ---------------------------------------------------------------- gfx backend
namespace {
C3D_RenderTarget* targets[2];
C2D_SpriteSheet sheets[MDT_SHEET_COUNT];
C2D_Image images[MDT_SPRITE_COUNT];
C2D_TextBuf textBuf;
int current = 0;
// One white texel per sheet: rect() and line() are textured quads on the sheet already bound,
// so alternating shapes and sprites never changes citro2d's source mode (each change flushes)
C2D_Image solid[MDT_SHEET_COUNT];
Tex3DS_SubTexture solidSub[MDT_SHEET_COUNT];
C3D_Tex* boundTex = nullptr;

// Off-screen layers: a texture with a render target each, created on first use
struct Layer { C3D_Tex tex; C3D_RenderTarget* target = nullptr; Tex3DS_SubTexture sub; int w = 0, h = 0; bool failed = false; };
Layer layers[gfx::kLayerSlots];
bool inLayer = false;
// Whether texture row 0 (v = 0) holds the bottom of what was drawn into a render target, as
// for t3x sprites (subtexture top = 1). Measured once at start-up (calibrateLayers).
bool layerUpright = true;
const char* layerCalibration = "not run";

void defaultBlend() {
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
}
// inside a layer the alpha channel composites as "over" (a + d(1 - a)): an opaque floor stays opaque
// under a translucent shadow, so the layer drawn on the screen gives the same pixels as direct drawing
void layerBlend() {
    C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA);
}
int pow2(int v) { int p = 8; while (p < v) p <<= 1; return p; }
bool createLayer(Layer& L, int w, int h) {
    int tw = pow2(w), th = pow2(h);
    if (!C3D_TexInitVRAM(&L.tex, tw, th, GPU_RGBA8) && !C3D_TexInit(&L.tex, tw, th, GPU_RGBA8)) { L.failed = true; return false; }
    C3D_TexSetFilter(&L.tex, GPU_NEAREST, GPU_NEAREST);
    C3D_TexSetWrap(&L.tex, GPU_CLAMP_TO_EDGE, GPU_CLAMP_TO_EDGE);
    L.target = C3D_RenderTargetCreateFromTex(&L.tex, GPU_TEXFACE_2D, 0, -1);
    if (!L.target) { C3D_TexDelete(&L.tex); L.failed = true; return false; }
    L.w = tw; L.h = th;
    return true;
}

u32 col(uint32_t c) { return C2D_Color32((c >> 24) & 0xff, (c >> 16) & 0xff, (c >> 8) & 0xff, c & 0xff); }
}

namespace gfx {

void begin(Screen s, uint32_t clear) {
    if (inLayer) layerEnd();
    current = s;
    C2D_TargetClear(targets[s], col(clear));
    C2D_SceneBegin(targets[s]);
}

void sprite(int id, float x, float y, float rot, float sx, float sy, uint32_t color, float blend) {
    if (id < 0 || id >= MDT_SPRITE_COUNT || !images[id].tex) return;
    const C2D_Image& img = images[id];
    QuadParams q = spriteQuad(kSpriteRefs[id][2], kSpriteRefs[id][3], x, y, rot, sx, sy);
    C2D_DrawParams p;
    p.pos.x = q.x; p.pos.y = q.y; p.pos.w = q.w; p.pos.h = q.h;
    p.center.x = q.cx; p.center.y = q.cy;
    p.depth = 0.5f;
    p.angle = q.angle;
    boundTex = img.tex;
    drawCalls++;
    if (color == 0xffffffff && blend == 0) {
        C2D_DrawImage(img, &p, nullptr);
    } else {
        C2D_ImageTint t;
        C2D_PlainImageTint(&t, col(color), blend);
        C2D_DrawImage(img, &p, &t);
    }
}

static const C2D_Image& solidImage() {
    for (int s = 0; s < MDT_SHEET_COUNT; s++) if (solid[s].tex == boundTex) return solid[s];
    return solid[0];
}

static void solidQuad(float x, float y, float w, float h, float angle, uint32_t c) {
    const C2D_Image& img = solidImage();
    if (!img.tex) { C2D_DrawRectSolid(x - w / 2, y - h / 2, 0.5f, w, h, col(c)); return; }
    boundTex = img.tex;
    drawCalls++;
    C2D_DrawParams p;
    p.pos.x = x; p.pos.y = y; p.pos.w = w; p.pos.h = h;
    p.center.x = w / 2; p.center.y = h / 2;
    p.depth = 0.5f; p.angle = angle;
    C2D_ImageTint t;
    C2D_PlainImageTint(&t, col(c), 1.f);
    C2D_DrawImage(img, &p, &t);
}

void rect(float x, float y, float w, float h, uint32_t c) {
    snapRect(x, y, w, h);
    if (w > 0 && h > 0) solidQuad(x + w / 2, y + h / 2, w, h, 0, c);
}

void line(float x0, float y0, float x1, float y1, float width, uint32_t c) {
    float dx = x1 - x0, dy = y1 - y0, len = std::sqrt(dx * dx + dy * dy);
    if (len <= 0) return;
    solidQuad((x0 + x1) / 2, (y0 + y1) / 2, len, width, std::atan2(dy, dx), c);
}

void sysText(float x, float y, float scale, uint32_t c, const char* str, int align) {
    C2D_Text t;
    C2D_TextParse(&t, textBuf, str);
    C2D_TextOptimize(&t);
    u32 flags = C2D_WithColor | (align == 1 ? C2D_AlignCenter : align == 2 ? C2D_AlignRight : C2D_AlignLeft);
    C2D_DrawText(&t, flags, x, y, 0.5f, scale, scale, col(c));
}

float sysTextWidth(const char* str, float scale) {
    C2D_Text t;
    C2D_TextParse(&t, textBuf, str);
    float w = 0, h = 0;
    C2D_TextGetDimensions(&t, scale, scale, &w, &h);
    return w;
}

bool layerBegin(int slot, int w, int h, bool clear, uint32_t clearColor) {
    if (slot < 0 || slot >= kLayerSlots) return false;
    Layer& L = layers[slot];
    if (!L.target && (L.failed || !createLayer(L, w, h))) return false;
    if (w > L.w || h > L.h) return false;
    if (inLayer) C2D_Flush();
    if (clear) C2D_TargetClear(L.target, col(clearColor));
    C2D_SceneBegin(L.target);
    if (!inLayer) layerBlend();
    inLayer = true;
    return true;
}

void layerEnd() {
    if (!inLayer) return;
    C2D_Flush();
    defaultBlend();
    inLayer = false;
}

void layerDraw(int slot, float x, float y, int w, int h) {
    if (slot < 0 || slot >= kLayerSlots || !layers[slot].target) return;
    Layer& L = layers[slot];
    // the w x h top-left part of what was drawn, whichever way the GPU stored the rows
    float u1 = (float)w / L.w, vh = (float)h / L.h;
    L.sub.width = (u16)w; L.sub.height = (u16)h;
    L.sub.left = 0; L.sub.right = u1;
    if (layerUpright) { L.sub.top = 1.f; L.sub.bottom = 1.f - vh; }
    else { L.sub.top = 0.f; L.sub.bottom = vh; }
    C2D_Image img = {&L.tex, &L.sub};
    boundTex = img.tex;
    drawCalls++;
    C2D_DrawImageAt(img, x, y, 0.5f, nullptr, 1.f, 1.f);
}

int spriteW(int id) { return (id >= 0 && id < MDT_SPRITE_COUNT) ? kSpriteRefs[id][2] : 0; }
int spriteH(int id) { return (id >= 0 && id < MDT_SPRITE_COUNT) ? kSpriteRefs[id][3] : 0; }

}  // namespace gfx

// ---------------------------------------------------------------- platform
namespace platform {

bool readFile(const std::string& path, std::vector<uint8_t>& out) {
    FILE* f = std::fopen(path.c_str(), "rb");
    if (!f) return false;
    std::fseek(f, 0, SEEK_END);
    long n = std::ftell(f);
    std::fseek(f, 0, SEEK_SET);
    if (n < 0) { std::fclose(f); return false; }
    out.resize((size_t)n);
    bool ok = n == 0 || std::fread(out.data(), 1, (size_t)n, f) == (size_t)n;
    std::fclose(f);
    return ok;
}

bool writeFileAtomic(const std::string& path, const std::vector<uint8_t>& data) {
    std::string tmp = path + ".tmp";
    FILE* f = std::fopen(tmp.c_str(), "wb");
    if (!f) return false;
    bool ok = data.empty() || std::fwrite(data.data(), 1, data.size(), f) == data.size();
    ok = (std::fclose(f) == 0) && ok;
    if (!ok) { std::remove(tmp.c_str()); return false; }
    std::string bak = path + ".bak";
    std::remove(bak.c_str());
    std::rename(path.c_str(), bak.c_str());  // keep the previous save until the new one is in place
    if (std::rename(tmp.c_str(), path.c_str()) != 0) { std::rename(bak.c_str(), path.c_str()); return false; }
    std::remove(bak.c_str());
    return true;
}

std::string assetPath(const std::string& rel) { return "romfs:/" + rel; }
std::string dataPath(const std::string& rel) { return "sdmc:/3ds/mindustry-3ds/" + rel; }

std::string languageCode() {
    u8 l = CFG_LANGUAGE_EN;
    if (R_FAILED(CFGU_GetSystemLanguage(&l))) return "en";
    switch (l) {
        case CFG_LANGUAGE_FR: return "fr";
        case CFG_LANGUAGE_DE: return "de";
        case CFG_LANGUAGE_IT: return "it";
        case CFG_LANGUAGE_ES: return "es";
        case CFG_LANGUAGE_JP: return "ja";
        default: return "en";
    }
}

uint64_t millis() { return osGetTime(); }
uint64_t micros() { return svcGetSystemTick() / (SYSCLOCK_ARM11 / 1000000ULL); }

}  // namespace platform

// Homebrew Launcher main-thread stack (the CIA sets StackSize 0x40000 in its RSF)
extern "C" { u32 __stacksize__ = 256 * 1024; }

// ---------------------------------------------------------------- backend (shared with the benchmark)
namespace backend {
bool assetsOk = false;
void calibrateLayers();
bool init() {
    romfsInit();
    cfguInit();
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(8192);
    C2D_Prepare();
    osSetSpeedupEnable(true);  // 804 MHz + L2 cache on New 3DS; no effect on Old 3DS
    targets[0] = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    targets[1] = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    textBuf = C2D_TextBufNew(4096);
    mkdir("sdmc:/3ds", 0777);
    mkdir("sdmc:/3ds/mindustry-3ds", 0777);
    assetsOk = true;
    for (int s = 0; s < MDT_SHEET_COUNT; s++) {
        char path[64];
        std::snprintf(path, sizeof path, "romfs:/gfx/sheet%d.t3x", s);
        sheets[s] = C2D_SpriteSheetLoad(path);
        if (!sheets[s]) assetsOk = false;
    }
    for (int i = 0; i < MDT_SPRITE_COUNT && assetsOk; i++) images[i] = C2D_SpriteSheetGetImage(sheets[kSpriteRefs[i][0]], kSpriteRefs[i][1]);
    if (assetsOk) for (int id : {(int)SPR_world_solid, (int)SPR_nine_solid}) {
        // sample the middle of the 4x4 white image only (no neighbour can bleed in)
        int s = kSpriteRefs[id][0];
        solidSub[s] = *images[id].subtex;
        float cu = (solidSub[s].left + solidSub[s].right) / 2, cv = (solidSub[s].top + solidSub[s].bottom) / 2;
        float du = (solidSub[s].right - solidSub[s].left) / 8, dv = (solidSub[s].bottom - solidSub[s].top) / 8;
        solidSub[s].left = cu - du; solidSub[s].right = cu + du; solidSub[s].top = cv - dv; solidSub[s].bottom = cv + dv;
        solid[s].tex = images[id].tex; solid[s].subtex = &solidSub[s];
    }
    calibrateLayers();
    return assetsOk;
}
// Draws red over the top half and blue over the bottom half of a small render target, waits for
// the GPU and reads texture row 0 back: blue means row 0 is the bottom (t3x convention, upright).
void calibrateLayers() {
    C3D_Tex tex;
    if (!C3D_TexInit(&tex, 64, 64, GPU_RGBA8)) { layerCalibration = "no memory (assumed upright)"; return; }
    C3D_RenderTarget* t = C3D_RenderTargetCreateFromTex(&tex, GPU_TEXFACE_2D, 0, -1);
    if (!t) { C3D_TexDelete(&tex); layerCalibration = "no target (assumed upright)"; return; }
    std::memset(tex.data, 0, tex.size);
    GSPGPU_FlushDataCache(tex.data, tex.size);
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    C2D_TargetClear(t, C2D_Color32(0, 0, 0, 255));
    C2D_SceneBegin(t);
    C2D_DrawRectSolid(0, 0, 0.5f, 64, 32, C2D_Color32(255, 0, 0, 255));
    C2D_DrawRectSolid(0, 32, 0.5f, 64, 32, C2D_Color32(0, 0, 255, 255));
    C3D_FrameEnd(0);
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);  // waits for the frame above
    C3D_FrameEnd(0);
    gspWaitForP3D();
    GSPGPU_InvalidateDataCache(tex.data, tex.size);
    const u32* px = (const u32*)tex.data;  // GPU_RGBA8: R in bits 24-31, B in bits 8-15
    u32 first = px[0], last = px[64 * 64 - 1];
    int r0 = (first >> 24) & 0xff, b0 = (first >> 8) & 0xff, r1 = (last >> 24) & 0xff, b1 = (last >> 8) & 0xff;
    if (b0 > 128 && r0 < 128 && r1 > 128 && b1 < 128) { layerUpright = true; layerCalibration = "row 0 = bottom (upright)"; }
    else if (r0 > 128 && b0 < 128 && b1 > 128 && r1 < 128) { layerUpright = false; layerCalibration = "row 0 = top (flipped)"; }
    else { layerUpright = true; layerCalibration = "unreadable (assumed upright)"; }
    C3D_RenderTargetDelete(t);
    C3D_TexDelete(&tex);
}
const char* layerInfo() { return layerCalibration; }
void shutdown() {
    C2D_TextBufDelete(textBuf);
    for (int s = 0; s < MDT_SHEET_COUNT; s++) if (sheets[s]) C2D_SpriteSheetFree(sheets[s]);
    C2D_Fini();
    C3D_Fini();
    gfxExit();
    cfguExit();
    romfsExit();
}
platform::Input readInput() {
    hidScanInput();
    platform::Input in;
    in.down = hidKeysDown(); in.held = hidKeysHeld(); in.up = hidKeysUp();
    circlePosition cp;
    hidCircleRead(&cp);
    float sx = cp.dx / 156.f, sy = cp.dy / 156.f;
    if (std::fabs(sx) < 0.12f) sx = 0;
    if (std::fabs(sy) < 0.12f) sy = 0;
    in.stickX = std::fmax(-1.f, std::fmin(1.f, sx));
    in.stickY = std::fmax(-1.f, std::fmin(1.f, sy));
    touchPosition tp;
    hidTouchRead(&tp);
    in.touching = (in.held & KEY_TOUCH) != 0;
    in.touchStart = (in.down & KEY_TOUCH) != 0;
    in.touchEnd = (in.up & KEY_TOUCH) != 0;
    in.touchX = tp.px; in.touchY = tp.py;
    return in;
}
void frameBegin() { C3D_FrameBegin(C3D_FRAME_SYNCDRAW); C2D_TextBufClear(textBuf); }
void frameEnd() { C3D_FrameEnd(0); }
// draw over what the app drew this frame (no clear)
void overlay(int screen) { C2D_SceneBegin(targets[screen]); }
}  // namespace backend

#ifndef MDT_BENCH
int main() {
    backend::init();
    bool assetsOk = backend::assetsOk;

    if (!assetsOk) {
        consoleInit(GFX_BOTTOM, nullptr);
        std::printf("romfs:/gfx/sheet*.t3x missing.\nRebuild with `make` (see README).\n\nSTART: exit");
        while (aptMainLoop()) { hidScanInput(); if (hidKeysDown() & KEY_START) break; gspWaitForVBlank(); }
    } else {
        mdt::App app;
        app.init();
        music::init();
        bool danger = false;
        u64 checkThreat = 0;
        u64 last = osGetTime();
        while (aptMainLoop() && !app.wantsExit()) {
            platform::Input in = backend::readInput();

            u64 now = osGetTime();
            // Time.delta: frame time in 60 Hz ticks, capped like arc's delta provider
            float delta = (now - last) * 60.f / 1000.f;
            last = now;
            if (delta < 0.25f) delta = 0.25f;
            if (delta > 3.f) delta = 3.f;
            app.frame(in, delta);
            if (app.screen == mdt::Screen::Game && now >= checkThreat) {
                auto* core = app.game.core(mdt::TeamSharded);
                danger = core && core->health < 0.85f * core->def().health;
                checkThreat = now + 1000;
            }
            music::Scene scene = music::Scene::Menu;
            if (app.screen == mdt::Screen::End) scene = music::Scene::Silent;
            else if (app.screen != mdt::Screen::Menu) scene = danger ? music::Scene::Danger : music::Scene::Calm;
            else { checkThreat = 0; danger = false; }
            music::update(scene, app.musicVolume);

            backend::frameBegin();
            app.draw();
            backend::frameEnd();
        }
        if (app.screen == mdt::Screen::Game || app.screen == mdt::Screen::Pause) app.saveCurrent();
        music::shutdown();
    }
    backend::shutdown();
    return 0;
}
#endif  // MDT_BENCH

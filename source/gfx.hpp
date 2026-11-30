// Minimal drawing interface. Implemented by citro2d on the 3DS (gfx_3ds.cpp) and by a
// command recorder on the host (tests/gfx_host.cpp) used to produce screenshots.
#pragma once
#include <cstdint>

namespace gfx {

enum Screen { Top = 0, Bottom = 1 };
constexpr int TopW = 400, BottomW = 320, H = 240;

// colors are 0xRRGGBBAA
void begin(Screen s, uint32_t clear);
// draw sprite `id` centred at (x, y) in screen pixels; rotation in degrees, counter-clockwise
void sprite(int id, float x, float y, float rot = 0, float sx = 1, float sy = 1, uint32_t color = 0xffffffff, float blend = 0);
void rect(float x, float y, float w, float h, uint32_t color);
void line(float x0, float y0, float x1, float y1, float width, uint32_t color);
// text in Mindustry's font (font.cpp, atlas glyphs); align: 0 left, 1 centre, 2 right
void text(float x, float y, float scale, uint32_t color, const char* str, int align = 0);
float textWidth(const char* str, float scale);
float lineHeight(float scale);
// system font, for characters outside the rasterised set (backends)
void sysText(float x, float y, float scale, uint32_t color, const char* str, int align = 0);
float sysTextWidth(const char* str, float scale);
// Mindustry Tex 9-patch drawable (mdt::ui::Nine) stretched over a rectangle
void nine(int which, float x, float y, float w, float h, uint32_t color = 0xffffffff);
int spriteW(int id);
// Off-screen layers (render to texture), for content that changes rarely: the static terrain and
// the minimap. Begin/end before the frame's first begin(). Inside, coordinates are the layer's own
// pixels (origin top-left, y down) and every draw call works as on a screen. layerBegin returns false
// when the layer cannot be created (no memory): draw directly then. clear: 0 keeps the content.
bool layerBegin(int slot, int w, int h, bool clear, uint32_t clearColor = 0);
void layerEnd();
// draw the layer's top-left w x h pixels with their top-left corner at (x, y)
void layerDraw(int slot, float x, float y, int w, int h);
constexpr int kLayerSlots = 48;
// draw calls issued (sprite, rect, line), for the benchmark
inline uint32_t drawCalls = 0;
int spriteH(int id);

inline void rectLine(float x, float y, float w, float h, float t, uint32_t c) {
    rect(x, y, w, t, c); rect(x, y + h - t, w, t, c); rect(x, y, t, h, c); rect(x + w - t, y, t, h, c);
}

}  // namespace gfx

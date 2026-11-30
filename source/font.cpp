// Mindustry's UI drawables on the 3DS: text in the game's own font (core/assets/fonts/font.woff,
// rasterised into the sprite atlas by tools/build_assets.py) and the 9-patch Tex drawables
// (button, pane, underline...). Shared by the citro2d backend and the host recorder.
// Strings with characters outside the rasterised set (Japanese) fall back to the system font.
#include <cmath>
#include <cstring>
#include "gfx.hpp"
#include "ui_gen.hpp"

namespace gfx {
using namespace mdt::ui;

// UTF-8 decoder: next codepoint, advancing p
static uint32_t nextCp(const char*& p) {
    unsigned char c = (unsigned char)*p++;
    if (c < 0x80) return c;
    int n = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
    uint32_t cp = c & (0x3f >> n);
    for (int i = 0; i < n && *p; i++) cp = (cp << 6) | ((unsigned char)*p++ & 0x3f);
    return cp;
}

static const Glyph* search(const FontSize& f, uint32_t cp) {
    int lo = 0, hi = f.count - 1;
    while (lo <= hi) {
        int mid = (lo + hi) / 2;
        if (f.glyphs[mid].cp == cp) return &f.glyphs[mid];
        if (f.glyphs[mid].cp < cp) lo = mid + 1; else hi = mid - 1;
    }
    return nullptr;
}

// ASCII glyphs by direct index (text is mostly ASCII: three lookups per character otherwise)
static const Glyph* find(const FontSize& f, uint32_t cp) {
    static int16_t ascii[kFontCount][128];
    static bool built[kFontCount];
    if (cp >= 128) return search(f, cp);
    int fi = (int)(&f - kFont);
    if (fi < 0 || fi >= kFontCount) return search(f, cp);
    if (!built[fi]) {
        for (int c = 0; c < 128; c++) { const Glyph* g = search(f, c); ascii[fi][c] = g ? (int16_t)(g - f.glyphs) : -1; }
        built[fi] = true;
    }
    int k = ascii[fi][cp];
    return k >= 0 ? &f.glyphs[k] : nullptr;
}

// scale of the old system-font calls -> nearest rasterised pixel size (system font: ~26 px at scale 1)
static const FontSize& pick(float scale) {
    float want = scale * 26.f;
    int best = 0;
    for (int i = 1; i < kFontCount; i++)
        if (std::fabs(kFont[i].px - want) < std::fabs(kFont[best].px - want)) best = i;
    return kFont[best];
}

static bool covered(const FontSize& f, const char* s) {
    for (const char* p = s; *p;) {
        uint32_t cp = nextCp(p);
        if (cp != '\n' && !find(f, cp)) return false;
    }
    return true;
}

static float lineWidth(const FontSize& f, const char* s, const char* end) {
    float w = 0;
    for (const char* p = s; p < end && *p && *p != '\n';) {
        const Glyph* g = find(f, nextCp(p));
        if (g) w += g->adv;
    }
    return w;
}

float textWidth(const char* str, float scale) {
    const FontSize& f = pick(scale);
    if (!covered(f, str)) return sysTextWidth(str, scale);
    float best = 0;
    for (const char* line = str; ; ) {
        const char* nl = std::strchr(line, '\n');
        best = std::fmax(best, lineWidth(f, line, nl ? nl : line + std::strlen(line)));
        if (!nl) break;
        line = nl + 1;
    }
    return std::ceil(best);
}

float lineHeight(float scale) { const FontSize& f = pick(scale); return (float)(f.ascent + f.descent + 2); }

void text(float x, float y, float scale, uint32_t c, const char* str, int align) {
    const FontSize& f = pick(scale);
    if (!covered(f, str)) { sysText(x, y, scale, c, str, align); return; }
    // keep the vertical centre of the system font line (26 * scale) the layout was made for
    float top = y + std::round((26.f * scale - (f.ascent + f.descent)) * 0.5f);
    for (const char* line = str; ; ) {
        const char* nl = std::strchr(line, '\n');
        const char* end = nl ? nl : line + std::strlen(line);
        float w = lineWidth(f, line, end);
        float pen = align == 1 ? x - w / 2 : align == 2 ? x - w : x;
        pen = std::floor(pen + 0.5f);
        for (const char* p = line; p < end;) {
            const Glyph* g = find(f, nextCp(p));
            if (!g) continue;
            if (g->spr >= 0)
                sprite(g->spr, std::floor(pen) + g->x + g->w / 2.f, top + g->y + g->h / 2.f, 0, 1, 1, c, 1.f);
            pen += g->adv;
        }
        if (!nl) break;
        line = nl + 1;
        top += f.ascent + f.descent + 2;
    }
}

// 9-patch: corners at their size, edges and centre stretched (Arc NinePatchDrawable)
void nine(int which, float x, float y, float w, float h, uint32_t color) {
    if (which < 0 || which >= NINE_COUNT) return;
    const NinePatch& n = kNine[which];
    x = std::floor(x + 0.5f); y = std::floor(y + 0.5f); w = std::floor(w + 0.5f); h = std::floor(h + 0.5f);
    float l = n.l, r = n.r, t = n.t, b = n.b;
    if (w < l + r) { l = std::floor(w / 2); r = w - l; }
    if (h < t + b) { t = std::floor(h / 2); b = h - t; }
    float cw = w - l - r, ch = h - t - b;
    const float xs[3] = {x, x + l, x + w - r}, ws[3] = {l, cw, r};
    const float ys[3] = {y, y + t, y + h - b}, hs[3] = {t, ch, b};
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++) {
            if (ws[i] <= 0 || hs[j] <= 0) continue;
            int id = n.spr + j * 3 + i;
            float pw = (float)spriteW(id), ph = (float)spriteH(id);
            if (pw <= 0 || ph <= 0) continue;
            sprite(id, xs[i] + ws[i] / 2, ys[j] + hs[j] / 2, 0, ws[i] / pw, hs[j] / ph, color, 0.f);
        }
}

}  // namespace gfx

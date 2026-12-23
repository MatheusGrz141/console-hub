// =============================================================================
// graphics.cpp - desenho 2D no backbuffer (igual no PS4 e no simulador do PC)
// =============================================================================
// Ideia central das formas suavizadas: para cada pixel calculamos a DISTANCIA
// do centro do pixel ate a borda da forma ("signed distance": negativo = dentro).
//   distancia <= -0.5 -> pixel totalmente dentro  (cobertura 1)
//   distancia >= +0.5 -> totalmente fora           (cobertura 0)
//   no meio           -> parcialmente coberto      (mistura de cores)
// Isso deixa circulos e cantos arredondados lisos, sem "escadinha".
// =============================================================================
#include <math.h>
#include <string.h>

#include "graphics.h"

Scene2D::Scene2D(int w, int h) : width(w), height(h), back(nullptr), plat(nullptr) {}

static inline int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }
static inline float clampf(float v, float lo, float hi) { return v < lo ? lo : (v > hi ? hi : v); }

// cobertura (0..1) a partir da distancia com sinal ate a borda
static inline float coverage(float dist) { return clampf(0.5f - dist, 0.f, 1.f); }

void Scene2D::Clear(Color c) {
    uint32_t v = 0x80000000u | (c.r << 16) | (c.g << 8) | c.b;
    uint32_t *p = back, *end = back + width * height;
    while (p < end) *p++ = v;
}

void Scene2D::VerticalGradient(Color a, Color b) {
    for (int y = 0; y < height; y++) {
        int t = y * 256 / height;   // 0..255 de cima para baixo
        uint32_t v = 0x80000000u |
                     ((a.r + ((b.r - a.r) * t >> 8)) << 16) |
                     ((a.g + ((b.g - a.g) * t >> 8)) << 8) |
                     (a.b + ((b.b - a.b) * t >> 8));
        uint32_t *p = back + y * width;
        for (int x = 0; x < width; x++) p[x] = v;
    }
}

void Scene2D::FillRect(int x, int y, int w, int h, Color c, int alpha) {
    int x0 = clampi(x, 0, width), x1 = clampi(x + w, 0, width);
    int y0 = clampi(y, 0, height), y1 = clampi(y + h, 0, height);
    if (alpha >= 255) {
        uint32_t v = 0x80000000u | (c.r << 16) | (c.g << 8) | c.b;
        for (int yy = y0; yy < y1; yy++) {
            uint32_t *p = back + yy * width;
            for (int xx = x0; xx < x1; xx++) p[xx] = v;
        }
        return;
    }
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) blendPixel(xx, yy, c, alpha);
}

// Distancia com sinal de um ponto ate um retangulo de cantos arredondados.
static float roundRectDist(float px, float py, float x, float y, float w, float h, float r) {
    float cx = x + w * 0.5f, cy = y + h * 0.5f;
    float qx = fabsf(px - cx) - (w * 0.5f - r);
    float qy = fabsf(py - cy) - (h * 0.5f - r);
    float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
    float outside = sqrtf(ox * ox + oy * oy);
    float inside = qx > qy ? qx : qy;
    if (inside > 0) inside = 0;
    return outside + inside - r;
}

void Scene2D::FillRoundRect(int x, int y, int w, int h, int r, Color c, int alpha) {
    if (w <= 0 || h <= 0) return;
    if (r * 2 > w) r = w / 2;
    if (r * 2 > h) r = h / 2;
    if (r <= 0) { FillRect(x, y, w, h, c, alpha); return; }
    // o miolo (sem os cantos) e um retangulo comum: desenho rapido
    FillRect(x, y + r, w, h - 2 * r, c, alpha);
    // faixas de cima e de baixo: so as pontas precisam de calculo por pixel
    for (int band = 0; band < 2; band++) {
        int yStart = band == 0 ? y : y + h - r;
        for (int yy = yStart; yy < yStart + r; yy++) {
            if (yy < 0 || yy >= height) continue;
            float py = yy + 0.5f;
            for (int xx = x; xx < x + w; xx++) {
                if (xx < 0 || xx >= width) continue;
                // no meio da faixa (longe dos cantos) basta a distancia vertical
                if (xx >= x + r && xx < x + w - r) {
                    float d = band == 0 ? (y - py) : (py - (y + h));
                    int a = (int)(coverage(d) * alpha + 0.5f);
                    if (a > 0) blendPixel(xx, yy, c, a);
                    continue;
                }
                float d = roundRectDist(xx + 0.5f, py, x, y, w, h, r);
                int a = (int)(coverage(d) * alpha + 0.5f);
                if (a > 0) blendPixel(xx, yy, c, a);
            }
        }
    }
}

void Scene2D::StrokeRoundRect(int x, int y, int w, int h, int r, float t, Color c, int alpha) {
    int x0 = clampi(x - 1, 0, width), x1 = clampi(x + w + 1, 0, width);
    int y0 = clampi(y - 1, 0, height), y1 = clampi(y + h + 1, 0, height);
    float rr = r * 2 > w ? w * 0.5f : (r * 2 > h ? h * 0.5f : (float)r);
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) {
            float d = roundRectDist(xx + 0.5f, yy + 0.5f, x, y, w, h, rr);
            // anel: dentro da borda externa e fora da interna (espessura t)
            float cov = coverage(fabsf(d + t * 0.5f) - t * 0.5f);
            int a = (int)(cov * alpha + 0.5f);
            if (a > 0) blendPixel(xx, yy, c, a);
        }
}

void Scene2D::FillCircle(float cx, float cy, float r, Color c, int alpha) {
    int x0 = clampi((int)(cx - r - 1), 0, width), x1 = clampi((int)(cx + r + 2), 0, width);
    int y0 = clampi((int)(cy - r - 1), 0, height), y1 = clampi((int)(cy + r + 2), 0, height);
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) {
            float dx = xx + 0.5f - cx, dy = yy + 0.5f - cy;
            float d = sqrtf(dx * dx + dy * dy) - r;
            int a = (int)(coverage(d) * alpha + 0.5f);
            if (a > 0) blendPixel(xx, yy, c, a);
        }
}

void Scene2D::StrokeCircle(float cx, float cy, float r, float t, Color c, int alpha) {
    float R = r + t;
    int x0 = clampi((int)(cx - R - 1), 0, width), x1 = clampi((int)(cx + R + 2), 0, width);
    int y0 = clampi((int)(cy - R - 1), 0, height), y1 = clampi((int)(cy + R + 2), 0, height);
    for (int yy = y0; yy < y1; yy++)
        for (int xx = x0; xx < x1; xx++) {
            float dx = xx + 0.5f - cx, dy = yy + 0.5f - cy;
            float d = fabsf(sqrtf(dx * dx + dy * dy) - r) - t * 0.5f;
            int a = (int)(coverage(d) * alpha + 0.5f);
            if (a > 0) blendPixel(xx, yy, c, a);
        }
}

// Linha grossa com pontas arredondadas (distancia ate um segmento de reta).
void Scene2D::DrawLine(float x0, float y0, float x1, float y1, float t, Color c, int alpha) {
    float hr = t * 0.5f;
    float minx = (x0 < x1 ? x0 : x1) - hr - 1, maxx = (x0 > x1 ? x0 : x1) + hr + 2;
    float miny = (y0 < y1 ? y0 : y1) - hr - 1, maxy = (y0 > y1 ? y0 : y1) + hr + 2;
    int ax = clampi((int)minx, 0, width), bx = clampi((int)maxx, 0, width);
    int ay = clampi((int)miny, 0, height), by = clampi((int)maxy, 0, height);
    float vx = x1 - x0, vy = y1 - y0;
    float len2 = vx * vx + vy * vy;
    for (int yy = ay; yy < by; yy++)
        for (int xx = ax; xx < bx; xx++) {
            float px = xx + 0.5f - x0, py = yy + 0.5f - y0;
            float k = len2 > 0 ? clampf((px * vx + py * vy) / len2, 0.f, 1.f) : 0.f;
            float dx = px - vx * k, dy = py - vy * k;
            float d = sqrtf(dx * dx + dy * dy) - hr;
            int a = (int)(coverage(d) * alpha + 0.5f);
            if (a > 0) blendPixel(xx, yy, c, a);
        }
}

// ---------------------------------------------------------------------------
// TEXTO
// ---------------------------------------------------------------------------
Glyph *Scene2D::getGlyph(Font *f, int ch) {
    if (ch < 32 || ch > 126) ch = '?';   // so ASCII imprimivel
    Glyph &g = f->glyphs[ch];
    if (!g.loaded) {
        memset(&g, 0, sizeof(g));
        g.loaded = true;
        g.ok = renderGlyph(f, ch, g);
    }
    return g.ok ? &g : nullptr;
}

int Scene2D::TextWidth(Font *f, const char *s, int bold) {
    if (!f) return 0;
    int w = 0;
    for (; *s; s++) {
        Glyph *g = getGlyph(f, (unsigned char)*s);
        if (g) w += g->advance;
    }
    return w + bold;
}

void Scene2D::DrawText(Font *f, const char *s, int x, int y, Color c, int bold, int alpha) {
    if (!f) return;
    int pen = x;
    for (; *s; s++) {
        Glyph *g = getGlyph(f, (unsigned char)*s);
        if (!g) continue;
        // "bold" falso: desenha a mesma letra algumas vezes, 1 px para o lado
        for (int b = 0; b <= bold; b++) {
            int gx = pen + g->left + b, gy = y - g->top;
            for (int row = 0; row < g->h; row++) {
                int py = gy + row;
                if (py < 0 || py >= height) continue;
                const uint8_t *src = g->bmp + row * g->w;
                for (int col = 0; col < g->w; col++) {
                    int px = gx + col;
                    if (px < 0 || px >= width) continue;
                    int a = src[col];   // uint8_t: 0..255 (antes era "char", que tem sinal!)
                    if (!a) continue;
                    if (alpha < 255) a = a * alpha / 255;
                    blendPixel(px, py, c, a);
                }
            }
        }
        pen += g->advance;
    }
}

void Scene2D::DrawTextCentered(Font *f, const char *s, int cx, int y, Color c, int bold) {
    DrawText(f, s, cx - TextWidth(f, s, bold) / 2, y, c, bold);
}

void Scene2D::DrawTextRight(Font *f, const char *s, int right, int y, Color c, int bold) {
    DrawText(f, s, right - TextWidth(f, s, bold), y, c, bold);
}

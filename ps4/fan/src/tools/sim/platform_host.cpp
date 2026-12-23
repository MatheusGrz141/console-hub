// Versao "PC" da parte de plataforma do Scene2D: sem video, so um buffer na RAM.
// A fonte e renderizada com stb_truetype (no PS4 e FreeType; o resultado e parecido).
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define STB_TRUETYPE_IMPLEMENTATION
#include "third_party/stb_truetype.h"

#include "../../app/fancontrol/graphics.h"

struct HostFont {
    stbtt_fontinfo info;
    unsigned char *data;
    float scale;
};

bool Scene2D::Init() {
    back = (uint32_t *)calloc((size_t)width * height, 4);
    return back != nullptr;
}

void Scene2D::Present() {}

Font *Scene2D::LoadFont(const char *path, int px) {
    FILE *fp = fopen(path, "rb");
    if (!fp) return nullptr;
    fseek(fp, 0, SEEK_END);
    long sz = ftell(fp);
    fseek(fp, 0, SEEK_SET);
    HostFont *h = new HostFont();
    h->data = (unsigned char *)malloc(sz);
    fread(h->data, 1, sz, fp);
    fclose(fp);
    if (!stbtt_InitFont(&h->info, h->data, 0)) return nullptr;
    // mesmo criterio do FT_Set_Pixel_Sizes(face, 0, px): 1 "em" = px pixels
    h->scale = stbtt_ScaleForMappingEmToPixels(&h->info, (float)px);
    int asc, desc, gap;
    stbtt_GetFontVMetrics(&h->info, &asc, &desc, &gap);
    Font *f = new Font();
    memset(f, 0, sizeof(*f));
    f->size = px;
    f->impl = h;
    f->ascent = (int)lroundf(asc * h->scale);
    f->descent = (int)lroundf(-desc * h->scale);
    return f;
}

bool Scene2D::renderGlyph(Font *f, int ch, Glyph &g) {
    HostFont *h = (HostFont *)f->impl;
    int adv, lsb, x0, y0, x1, y1;
    stbtt_GetCodepointHMetrics(&h->info, ch, &adv, &lsb);
    stbtt_GetCodepointBitmapBox(&h->info, ch, h->scale, h->scale, &x0, &y0, &x1, &y1);
    g.w = x1 - x0;
    g.h = y1 - y0;
    g.left = x0;
    g.top = -y0;
    g.advance = (int)lroundf(adv * h->scale);
    if (g.w > 0 && g.h > 0) {
        g.bmp = (uint8_t *)malloc(g.w * g.h);
        stbtt_MakeCodepointBitmap(&h->info, g.bmp, g.w, g.h, g.w, h->scale, h->scale, ch);
    }
    return true;
}

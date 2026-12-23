// =============================================================================
// platform_ps4.cpp - parte do Scene2D que so existe no PS4: video e fonte
// =============================================================================
// A inicializacao do video veio do sample "graphics" do OpenOrbis. Mudancas:
// - desenhamos num backbuffer na RAM e copiamos para o framebuffer 1x por quadro;
// - as letras sao renderizadas 1x (cache em graphics.cpp) com hinting "light",
//   que deixa o contorno mais fiel ao desenho da fonte.
// =============================================================================
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <orbis/libkernel.h>
#include <orbis/VideoOut.h>
#include <orbis/Sysmodule.h>
#include <proto-include.h>   // FreeType do PS4

#include "graphics.h"

struct Ps4Plat {
    int video;
    OrbisKernelEqueue flipQueue;
    OrbisVideoOutBufferAttribute attr;
    off_t dmemOff;
    size_t dmemSize;
    void *videoMem;
    uint32_t *fb[2];     // os 2 framebuffers (um na tela, outro sendo preparado)
    int active;          // qual framebuffer recebe o proximo quadro
    int frameId;
    bool backInRam;      // false = sem RAM para o backbuffer, desenha direto no video
    FT_Library ft;
};

#define P ((Ps4Plat *)plat)

bool Scene2D::Init() {
    Ps4Plat *p = new Ps4Plat();
    memset(p, 0, sizeof(*p));
    plat = p;

    p->video = sceVideoOutOpen(ORBIS_VIDEO_USER_MAIN, ORBIS_VIDEO_OUT_BUS_MAIN, 0, 0);
    if (p->video < 0) { printf("[gfx] sceVideoOutOpen falhou 0x%x\n", p->video); return false; }

    if (sceSysmoduleLoadModule(ORBIS_SYSMODULE_FREETYPE_OL) < 0) { printf("[gfx] freetype modulo\n"); return false; }
    if (FT_Init_FreeType(&p->ft) != 0) { printf("[gfx] FT_Init_FreeType\n"); return false; }

    if (sceKernelCreateEqueue(&p->flipQueue, "fancontrol flip") < 0) return false;
    sceVideoOutAddFlipEvent(p->flipQueue, p->video, 0);

    // Memoria de video para os 2 framebuffers (alinhada em 2 MB, como o sample)
    size_t fbSize = (size_t)width * height * 4;
    const size_t align = 0x200000;
    p->dmemSize = (fbSize * 2 + align - 1) / align * align;
    if (sceKernelAllocateDirectMemory(0, sceKernelGetDirectMemorySize(), p->dmemSize, align, 3, &p->dmemOff) < 0)
        return false;
    if (sceKernelMapDirectMemory(&p->videoMem, p->dmemSize, 0x33, 0, p->dmemOff, align) < 0) {
        sceKernelReleaseDirectMemory(p->dmemOff, p->dmemSize);
        return false;
    }
    p->fb[0] = (uint32_t *)p->videoMem;
    p->fb[1] = (uint32_t *)((char *)p->videoMem + fbSize);

    // 0x80000000 = formato A8R8G8B8 sRGB; 1 = linear (linha por linha)
    sceVideoOutSetBufferAttribute(&p->attr, 0x80000000, 1, 0, width, height, width);
    if (sceVideoOutRegisterBuffers(p->video, 0, (void **)p->fb, 2, &p->attr) != 0) return false;
    sceVideoOutSetFlipRate(p->video, 0);   // 0 = 60 Hz

    back = (uint32_t *)malloc(fbSize);
    p->backInRam = back != nullptr;
    if (!p->backInRam) back = p->fb[0];    // plano B: lento, mas funciona
    printf("[gfx] ok, backbuffer em RAM=%d\n", p->backInRam);
    return true;
}

void Scene2D::Present() {
    Ps4Plat *p = P;
    if (p->backInRam)
        memcpy(p->fb[p->active], back, (size_t)width * height * 4);   // copia sequencial: rapida

    sceVideoOutSubmitFlip(p->video, p->active, ORBIS_VIDEO_OUT_FLIP_VSYNC, p->frameId);

    // espera o quadro aparecer na TV (sincroniza o loop a 60 quadros/s)
    for (;;) {
        OrbisVideoOutFlipStatus st;
        sceVideoOutGetFlipStatus(p->video, &st);
        if (st.flipArg == p->frameId) break;
        OrbisKernelEvent evt;
        int count;
        if (sceKernelWaitEqueue(p->flipQueue, &evt, 1, &count, 0) != 0) break;
    }
    p->frameId++;
    p->active ^= 1;   // alterna entre 0 e 1
    if (!p->backInRam) back = p->fb[p->active];
}

Font *Scene2D::LoadFont(const char *path, int px) {
    FT_Face face;
    if (FT_New_Face(P->ft, path, 0, &face) != 0) return nullptr;
    if (FT_Set_Pixel_Sizes(face, 0, px) != 0) return nullptr;
    Font *f = new Font();
    memset(f, 0, sizeof(*f));
    f->size = px;
    f->impl = face;
    f->ascent = (int)(face->size->metrics.ascender >> 6);     // valores vem em 1/64 de pixel
    f->descent = (int)(-face->size->metrics.descender >> 6);
    return f;
}

bool Scene2D::renderGlyph(Font *f, int ch, Glyph &g) {
    FT_Face face = (FT_Face)f->impl;
    FT_UInt idx = FT_Get_Char_Index(face, ch);
    if (FT_Load_Glyph(face, idx, FT_LOAD_RENDER | FT_LOAD_TARGET_LIGHT) != 0 &&
        FT_Load_Glyph(face, idx, FT_LOAD_RENDER) != 0)
        return false;
    FT_GlyphSlot slot = face->glyph;
    if (slot->format != FT_GLYPH_FORMAT_BITMAP && FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL) != 0)
        return false;

    g.w = (int)slot->bitmap.width;
    g.h = (int)slot->bitmap.rows;
    g.left = slot->bitmap_left;
    g.top = slot->bitmap_top;
    g.advance = (int)((slot->advance.x + 32) >> 6);
    if (g.w > 0 && g.h > 0) {
        g.bmp = (uint8_t *)malloc(g.w * g.h);
        if (!g.bmp) return false;
        int pitch = slot->bitmap.pitch;   // bytes por linha (pode ser maior que a largura)
        for (int y = 0; y < g.h; y++)
            memcpy(g.bmp + y * g.w, slot->bitmap.buffer + y * pitch, g.w);
    }
    return true;
}

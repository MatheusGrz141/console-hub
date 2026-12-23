// =============================================================================
// graphics.h - mini "engine" de desenho 2D do app
// =============================================================================
// Como funciona (comparando com web):
// - Nao existe DOM/CSS. A tela e uma matriz de 1920x1080 pixels e "desenhar" e
//   escrever numeros (cores) nessa matriz.
// - Desenhamos tudo num "backbuffer" na RAM comum (rapida para ler e escrever)
//   e, no fim do quadro, Present() copia de uma vez para a memoria de video.
//   Ler a memoria de video direto e MUITO lento no PS4 (ela e "write-combined"),
//   e era isso que deixava o app travado antes.
// - As bordas das formas e das letras sao suavizadas (anti-aliasing): o pixel
//   da borda recebe uma mistura da cor da forma com a cor que ja estava ali,
//   proporcional a quanto da forma cobre aquele pixel. E o que o navegador faz.
//
// Este arquivo NAO inclui nada do PS4. Assim o mesmo codigo de layout tambem
// compila no PC (tools/sim) para gerar uma imagem de previa da tela.
//   graphics.cpp      -> desenho (igual no PS4 e no PC)
//   platform_ps4.cpp  -> video + fonte (FreeType) do PS4
//   tools/sim/...     -> versao PC (stb_truetype + PNG)
// =============================================================================
#ifndef GRAPHICS_H
#define GRAPHICS_H

#include <stdint.h>
#include <stddef.h>

struct Color {
    uint8_t r, g, b;
};

// Uma letra ja renderizada (guardada em cache: renderizar com FreeType e caro,
// entao cada letra e gerada so uma vez por tamanho de fonte).
struct Glyph {
    bool loaded;     // ja tentamos gerar?
    bool ok;         // deu certo?
    int w, h;        // tamanho do bitmap em pixels
    int left, top;   // posicao do bitmap em relacao a "caneta" (top = acima da linha base)
    int advance;     // quanto a caneta anda ate a proxima letra
    uint8_t *bmp;    // cobertura de cada pixel: 0 = vazio, 255 = cheio (w*h bytes)
};

struct Font {
    int size;        // tamanho pedido (px)
    int ascent;      // altura acima da linha base
    int descent;     // profundidade abaixo da linha base (positivo)
    void *impl;      // FT_Face no PS4, stbtt_fontinfo no PC
    Glyph glyphs[128];
};

class Scene2D {
public:
    Scene2D(int width, int height);

    // ---- dependem da plataforma (platform_ps4.cpp / tools/sim) ----
    bool  Init();
    Font *LoadFont(const char *path, int pixelSize);
    void  Present();   // mostra o quadro desenhado e espera o vsync

    // ---- desenho (graphics.cpp) ----
    // alpha: 0 = invisivel, 255 = opaco (como a opacidade do CSS, so que 0-255)
    void Clear(Color c);
    void VerticalGradient(Color top, Color bottom);
    void FillRect(int x, int y, int w, int h, Color c, int alpha = 255);
    void FillRoundRect(int x, int y, int w, int h, int radius, Color c, int alpha = 255);
    void StrokeRoundRect(int x, int y, int w, int h, int radius, float thickness, Color c, int alpha = 255);
    void FillCircle(float cx, float cy, float r, Color c, int alpha = 255);
    void StrokeCircle(float cx, float cy, float r, float thickness, Color c, int alpha = 255);
    void DrawLine(float x0, float y0, float x1, float y1, float thickness, Color c, int alpha = 255);

    // Texto (so ASCII). y = linha base (a "linha do caderno" onde as letras se apoiam).
    // bold = quantos pixels "engordar" a letra (a fonte so tem o peso Regular).
    int  TextWidth(Font *f, const char *s, int bold = 0);
    void DrawText(Font *f, const char *s, int x, int y, Color c, int bold = 0, int alpha = 255);
    void DrawTextCentered(Font *f, const char *s, int cx, int y, Color c, int bold = 0);
    void DrawTextRight(Font *f, const char *s, int right, int y, Color c, int bold = 0);

    int Width() const { return width; }
    int Height() const { return height; }
    const uint32_t *Pixels() const { return back; }   // usado pelo simulador

private:
    int width, height;
    uint32_t *back;   // backbuffer: 0xAARRGGBB, linha por linha
    void *plat;       // dados internos da plataforma

    Glyph *getGlyph(Font *f, int ch);
    bool  renderGlyph(Font *f, int ch, Glyph &g);   // plataforma

    // mistura "c" no pixel (x, y) com opacidade a (0-255), sem checar limites
    inline void blendPixel(int x, int y, Color c, int a) {
        uint32_t &d = back[y * width + x];
        if (a >= 255) { d = 0x80000000u | (c.r << 16) | (c.g << 8) | c.b; return; }
        int dr = (d >> 16) & 255, dg = (d >> 8) & 255, db = d & 255;
        dr += ((c.r - dr) * a + 127) / 255;
        dg += ((c.g - dg) * a + 127) / 255;
        db += ((c.b - db) * a + 127) / 255;
        d = 0x80000000u | (dr << 16) | (dg << 8) | db;
    }
};

#endif

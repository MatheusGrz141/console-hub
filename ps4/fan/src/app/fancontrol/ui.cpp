// =============================================================================
// ui.cpp - layout da tela (1920x1080). So ASCII nos textos: a fonte do app nao
// tem acentos garantidos e o "graus" e desenhado como um circulo (drawDegree).
// =============================================================================
#include <stdio.h>
#include <string.h>

#include "ui.h"

// Paleta (como variaveis de CSS)
static const Color BG_TOP    = { 17, 22, 34 };
static const Color BG_BOTTOM = { 8, 10, 16 };
static const Color CARD      = { 24, 30, 44 };
static const Color BORDER    = { 40, 48, 66 };
static const Color TEXT      = { 236, 240, 247 };
static const Color MUTED     = { 140, 150, 168 };
static const Color DIM       = { 98, 108, 126 };
static const Color ACCENT    = { 88, 166, 255 };
static const Color OK        = { 92, 214, 140 };
static const Color WARN      = { 255, 190, 90 };
static const Color HOT       = { 255, 110, 96 };
static const Color TRACK     = { 44, 52, 70 };
static const Color BTN_BG    = { 40, 47, 63 };
static const Color DARK_TEXT = { 16, 20, 30 };

static const int SCREEN_W = 1920;

bool loadUiFonts(Scene2D *s, const char *path, UiFonts &out) {
    out.huge  = s->LoadFont(path, 180);
    out.title = s->LoadFont(path, 52);
    out.body  = s->LoadFont(path, 30);
    out.small = s->LoadFont(path, 26);
    out.tiny  = s->LoadFont(path, 21);
    return out.huge && out.title && out.body && out.small && out.tiny;
}

// Cartao: retangulo arredondado com uma borda fina (como border-radius + border no CSS)
static void card(Scene2D *s, int x, int y, int w, int h) {
    s->FillRoundRect(x, y, w, h, 22, BORDER);
    s->FillRoundRect(x + 2, y + 2, w - 4, h - 4, 20, CARD);
}

// Altura das letras maiusculas (~70% do tamanho na Montserrat/Gontserrat)
static int capHeight(Font *f) { return f ? f->size * 70 / 100 : 0; }

// Simbolo de graus: um anelzinho no alto da linha. Devolve a largura usada.
static int drawDegree(Scene2D *s, Font *f, int x, int baseline, Color c, bool draw) {
    float r = f->size * 0.085f, t = f->size * 0.032f;
    if (t < 2) t = 2;
    if (draw) s->StrokeCircle(x + r + t, baseline - capHeight(f) + r + t * 0.5f, r, t, c);
    return (int)(2 * r + 2 * t + f->size * 0.06f);
}

// Numero grande + unidade menor alinhada pelo topo. unit = "C" (com graus) ou "%".
// Com draw = false so mede a largura (para centralizar).
static int valueWithUnit(Scene2D *s, Font *num, Font *unit, const char *txt, const char *unitTxt, int x,
                         int baseline, Color c, int bold, bool draw = true) {
    int w = s->TextWidth(num, txt, bold) + (int)(num->size * 0.04f);
    int ub = baseline - capHeight(num) + capHeight(unit);   // linha base da unidade
    if (draw) s->DrawText(num, txt, x, baseline, c, bold);
    if (unitTxt[0] == 'C') w += drawDegree(s, unit, x + w, ub, c, draw);
    if (draw) s->DrawText(unit, unitTxt, x + w, ub, c, bold > 0 ? 1 : 0);
    return w + s->TextWidth(unit, unitTxt);
}

// Icone de ventoinha (helice de 3 pas) no cabecalho
static void fanIcon(Scene2D *s, int cx, int cy) {
    s->FillCircle(cx, cy, 27, ACCENT);
    const float dx[3] = { 0.f, -0.866f, 0.866f }, dy[3] = { -1.f, 0.5f, 0.5f };
    for (int i = 0; i < 3; i++)
        s->DrawLine(cx, cy, cx + dx[i] * 15, cy + dy[i] * 15, 9, BG_TOP);
    s->FillCircle(cx, cy, 5, ACCENT);
}

enum Btn { BTN_CROSS, BTN_CIRCLE, BTN_SQUARE, BTN_TRIANGLE, BTN_DPAD, BTN_L1R1, BTN_L2R2, BTN_L1, BTN_R1, BTN_OPTIONS };

static int buttonIconWidth(Btn b) {
    return b == BTN_L1R1 || b == BTN_L2R2 ? 78 : b == BTN_OPTIONS ? 104 : (b == BTN_L1 || b == BTN_R1) ? 48 : 38;
}

// Botoes do controle desenhados com formas (nao da para usar os simbolos na fonte)
static void buttonIcon(Scene2D *s, Font *tiny, int cx, int cy, Btn b) {
    if (b == BTN_L1 || b == BTN_R1 || b == BTN_OPTIONS) {
        int w = buttonIconWidth(b);
        s->FillRoundRect(cx - w / 2, cy - 16, w, 32, 10, BTN_BG);
        s->DrawTextCentered(tiny, b == BTN_L1 ? "L1" : b == BTN_R1 ? "R1" : "OPTIONS", cx, cy + 8, MUTED, 1);
        return;
    }
    if (b == BTN_L1R1 || b == BTN_L2R2) {
        s->FillRoundRect(cx - 39, cy - 16, 78, 32, 10, BTN_BG);
        s->DrawTextCentered(tiny, b == BTN_L1R1 ? "L1  R1" : "L2  R2", cx, cy + 8, MUTED, 1);
        return;
    }
    s->FillCircle(cx, cy, 19, BTN_BG);
    switch (b) {
    case BTN_CROSS:
        s->DrawLine(cx - 7, cy - 7, cx + 7, cy + 7, 3.5f, Color{ 125, 170, 255 });
        s->DrawLine(cx - 7, cy + 7, cx + 7, cy - 7, 3.5f, Color{ 125, 170, 255 });
        break;
    case BTN_CIRCLE:
        s->StrokeCircle(cx, cy, 7.5f, 3.f, Color{ 255, 105, 115 });
        break;
    case BTN_SQUARE:
        s->StrokeRoundRect(cx - 8, cy - 8, 16, 16, 2, 3.f, Color{ 240, 140, 205 });
        break;
    case BTN_TRIANGLE: {
        Color g = { 80, 215, 180 };
        s->DrawLine(cx, cy - 9, cx - 8.5f, cy + 6, 3.f, g);
        s->DrawLine(cx - 8.5f, cy + 6, cx + 8.5f, cy + 6, 3.f, g);
        s->DrawLine(cx + 8.5f, cy + 6, cx, cy - 9, 3.f, g);
        break;
    }
    case BTN_DPAD:
        s->FillRoundRect(cx - 10, cy - 3, 20, 7, 2, MUTED);
        s->FillRoundRect(cx - 3, cy - 10, 7, 20, 2, MUTED);
        break;
    default:
        break;
    }
}

static Color statusColor(StatusKind k) {
    switch (k) {
    case STATUS_OK: return OK;
    case STATUS_WARN: return WARN;
    case STATUS_ERROR: return HOT;
    default: return MUTED;
    }
}

// Corta o texto para caber em maxW pixels (coloca "..." no fim)
static std::string fitText(Scene2D *s, Font *f, const std::string &txt, int maxW) {
    if (s->TextWidth(f, txt.c_str()) <= maxW) return txt;
    std::string t = txt;
    while (!t.empty() && s->TextWidth(f, (t + "...").c_str()) > maxW) t.pop_back();
    return t + "...";
}

// Abas "AUTOMATICO | FIXO | CURVA" (como um segmented control), com L1/R1 nas pontas.
static void modeTabs(Scene2D *s, const UiFonts &f, int cx, int cy, int mode) {
    const char *labels[3] = { "AUTOMATICO", "FIXO", "CURVA" };
    int w[3], total = 0;
    for (int i = 0; i < 3; i++) { w[i] = s->TextWidth(f.small, labels[i], 1) + 64; total += w[i]; }
    int x = cx - total / 2, h = 54, y = cy - h / 2;
    s->FillRoundRect(x - 6, y - 6, total + 12, h + 12, (h + 12) / 2, TRACK);
    for (int i = 0; i < 3; i++) {
        bool on = i == mode;
        Color c = i == 0 ? ACCENT : WARN;
        if (on) s->FillRoundRect(x, y, w[i], h, h / 2, c);
        s->DrawTextCentered(f.small, labels[i], x + w[i] / 2, cy + 10, on ? DARK_TEXT : MUTED, 1);
        x += w[i];
    }
    // badges L1 / R1 nas pontas
    int lx = cx - total / 2 - 48, rx = cx + total / 2 + 48;
    s->FillRoundRect(lx - 24, cy - 16, 48, 32, 10, BTN_BG);
    s->DrawTextCentered(f.tiny, "L1", lx, cy + 8, MUTED, 1);
    s->FillRoundRect(rx - 24, cy - 16, 48, 32, 10, BTN_BG);
    s->DrawTextCentered(f.tiny, "R1", rx, cy + 8, MUTED, 1);
}

// Barra (slider) generica: valor entre minV e maxV, marcas a cada "step".
// dangerBelow: pinta de vermelho a faixa abaixo deste valor (-1 = nenhuma).
static void slider(Scene2D *s, const UiFonts &f, int x0, int x1, int y, int minV, int maxV, int step,
                   int value, int dangerBelow, Color fill, bool active) {
    const int th = 12;
    auto tx = [&](int v) { return x0 + (v - minV) * (x1 - x0) / (maxV - minV); };
    bool danger = dangerBelow >= 0 && value < dangerBelow;
    Color c = danger ? HOT : fill;
    int vx = tx(value);
    s->FillRoundRect(x0, y, x1 - x0, th, th / 2, TRACK);
    if (dangerBelow >= 0) s->FillRoundRect(x0, y, tx(dangerBelow) - x0 + th / 2, th, th / 2, HOT, 70);
    s->FillRoundRect(x0, y, vx - x0 + th / 2, th, th / 2, c);
    char buf[16];
    for (int v = minV; v <= maxV; v += step) {
        int x = tx(v);
        bool w = v == dangerBelow;
        s->FillRect(x - 1, y + th + 12, 2, 10, w ? HOT : DIM);
        snprintf(buf, sizeof(buf), "%d", v);
        s->DrawTextCentered(f.small, buf, x, y + th + 56, v == value ? TEXT : (w ? HOT : DIM));
    }
    float ky = y + th * 0.5f;
    if (active) s->FillCircle(vx, ky, 36, c, 55);
    s->FillCircle(vx, ky, 22, TEXT);
    s->FillCircle(vx, ky, 9, c);
}


// ---------------------------------------------------------------------------
// Cabecalho: icone + titulo a esquerda, abas das telas (L2/R2) a direita.
// ---------------------------------------------------------------------------
static void header(Scene2D *s, const UiFonts &f, const UiState &st, int x0, int x1) {
    fanIcon(s, x0 + 27, 96);
    s->DrawText(f.title, "PS4 Fan Control", x0 + 74, 115, TEXT, 1);
    s->DrawText(f.small, st.version, x0 + 74 + s->TextWidth(f.title, "PS4 Fan Control", 1) + 16, 115, DIM);

    const char *labels[SCREEN_COUNT] = { "VENTOINHA", "PLUGINS", "DIAGNOSTICO", "HISTORICO" };
    int w[SCREEN_COUNT], total = 0;
    for (int i = 0; i < SCREEN_COUNT; i++) { w[i] = s->TextWidth(f.tiny, labels[i], 1) + 34; total += w[i]; }
    const int h = 42, cy = 96;
    int rx = x1 - 24;                      // badge R2
    int x = rx - 24 - 16 - total;          // inicio das abas
    int lx = x - 16 - 24;                  // badge L2
    s->FillRoundRect(x - 5, cy - h / 2 - 5, total + 10, h + 10, (h + 10) / 2, TRACK);
    for (int i = 0; i < SCREEN_COUNT; i++) {
        bool on = i == st.screen;
        if (on) s->FillRoundRect(x, cy - h / 2, w[i], h, h / 2, ACCENT);
        s->DrawTextCentered(f.tiny, labels[i], x + w[i] / 2, cy + 8, on ? DARK_TEXT : MUTED, 1);
        x += w[i];
    }
    s->FillRoundRect(lx - 24, cy - 16, 48, 32, 10, BTN_BG);
    s->DrawTextCentered(f.tiny, "L2", lx, cy + 8, MUTED, 1);
    s->FillRoundRect(rx - 24, cy - 16, 48, 32, 10, BTN_BG);
    s->DrawTextCentered(f.tiny, "R2", rx, cy + 8, MUTED, 1);
}

// Pilula pequena com texto (ex.: "NAO SALVO", "PLUGIN INSTALADO"). Devolve a largura.
static int pill(Scene2D *s, Font *f, const char *t, int x, int y, Color c, bool rightAlign) {
    int tw = s->TextWidth(f, t, 1) + 28;
    if (rightAlign) x -= tw;
    s->FillRoundRect(x, y, tw, 32, 16, c, 45);
    s->DrawText(f, t, x + 14, y + 23, c, 1);
    return tw;
}

// ---------------------------------------------------------------------------
// Grafico da curva: eixo X = temperatura (45-85 C), eixo Y = velocidade (0-100%).
// ---------------------------------------------------------------------------
static void curveChart(Scene2D *s, const UiFonts &f, const UiState &st, int x0, int y0, int x1, int y1) {
    const int T0 = 45, T1 = 85;
    auto px = [&](float t) { return x0 + (t - T0) * (x1 - x0) / (float)(T1 - T0); };
    auto py = [&](float p) { return y1 - p * (y1 - y0) / 100.f; };
    char buf[48];

    // zona de protecao (>= hotC) e grade
    s->FillRect((int)px(st.hotC), y0, x1 - (int)px(st.hotC), y1 - y0, HOT, 28);
    for (int p = 0; p <= 100; p += 25) {
        s->FillRect(x0, (int)py(p), x1 - x0, 1, BORDER);
        snprintf(buf, sizeof(buf), "%d%%", p);
        s->DrawTextRight(f.tiny, buf, x0 - 12, (int)py(p) + 7, DIM);
    }
    for (int i = 0; i < 5; i++) {
        int t = st.curveTemps[i];
        snprintf(buf, sizeof(buf), "%d C", t);
        s->DrawTextCentered(f.tiny, buf, (int)px(t), y1 + 30, i == st.curveSel ? TEXT : DIM, i == st.curveSel ? 1 : 0);
    }
    snprintf(buf, sizeof(buf), "%d C", st.hotC);
    s->DrawTextCentered(f.tiny, buf, (int)px(st.hotC), y1 + 30, HOT);

    // temperatura atual (linha vertical)
    if (st.apuTemp > 0 && st.apuTemp >= T0 && st.apuTemp <= T1) {
        float ax = px(st.apuTemp);
        s->DrawLine(ax, y0, ax, y1, 2, ACCENT, 160);
        snprintf(buf, sizeof(buf), "APU %d C", st.apuTemp);
        s->DrawTextCentered(f.tiny, buf, (int)ax, y0 - 10, ACCENT, 1);
    }

    // linha da curva: antes do 1o ponto e reta, depois sobe ate 100% em hotC
    float lx = px(T0), ly = py(st.curve[0]);
    for (int i = 0; i < 5; i++) {
        float nx = px(st.curveTemps[i]), ny = py(st.curve[i]);
        s->DrawLine(lx, ly, nx, ny, 5, WARN);
        lx = nx; ly = ny;
    }
    s->DrawLine(lx, ly, px(st.hotC), py(100), 5, WARN);
    s->DrawLine(px(st.hotC), py(100), px(T1), py(100), 5, HOT);

    for (int i = 0; i < 5; i++) {
        float cx = px(st.curveTemps[i]), cy = py(st.curve[i]);
        bool sel = i == st.curveSel;
        if (sel && st.sliderActive) s->FillCircle(cx, cy, 30, WARN, 55);
        s->FillCircle(cx, cy, sel ? 17 : 11, sel ? TEXT : WARN);
        if (sel) s->FillCircle(cx, cy, 7, WARN);
    }
    // rotulo do ponto escolhido
    int i = st.curveSel;
    snprintf(buf, sizeof(buf), "%d C -> %d%%", st.curveTemps[i], st.curve[i]);
    int bx = (int)px(st.curveTemps[i]), by = (int)py(st.curve[i]) - 34;
    if (by < y0 + 10) by = (int)py(st.curve[i]) + 64;
    int bw = s->TextWidth(f.small, buf, 1) + 30;
    if (bx - bw / 2 < x0) bx = x0 + bw / 2;
    if (bx + bw / 2 > x1) bx = x1 - bw / 2;
    s->FillRoundRect(bx - bw / 2, by - 32, bw, 44, 12, BTN_BG);
    s->DrawTextCentered(f.small, buf, bx, by - 1, TEXT, 1);
}

// ---------------------------------------------------------------------------
// Tela VENTOINHA
// ---------------------------------------------------------------------------
static void fanScreen(Scene2D *s, const UiFonts &f, const UiState &st, int colX, int colW) {
    char buf[160];
    const int cy0 = 160, ch = 530, cx = colX + colW / 2;
    card(s, colX, cy0, colW, ch);
    modeTabs(s, f, cx, cy0 + 62, st.mode);
    if (st.installed && st.paused)
        pill(s, f.tiny, "PLUGIN PAUSADO", colX + 30, cy0 + 112, WARN, false);
    else
        pill(s, f.tiny, st.installed ? "PLUGIN INSTALADO" : "PLUGIN NAO INSTALADO", colX + 30, cy0 + 112,
             st.installed ? OK : MUTED, false);
    if (st.unsaved) pill(s, f.tiny, "NAO SALVO", colX + colW - 30, cy0 + 112, WARN, true);

    const int sx0 = colX + 90, sx1 = colX + colW - 90, ty = cy0 + 340;
    if (st.mode == MODE_AUTO) {
        s->DrawTextCentered(f.small, "TEMPERATURA PARA A VENTOINHA ACELERAR", cx, cy0 + 136, MUTED, 1);
        bool danger = st.target < st.warnBelow;
        snprintf(buf, sizeof(buf), "%d", st.target);
        int w = valueWithUnit(s, f.huge, f.title, buf, "C", 0, 0, TEXT, 3, false);
        valueWithUnit(s, f.huge, f.title, buf, "C", cx - w / 2, cy0 + 300, danger ? HOT : TEXT, 3);
        slider(s, f, sx0, sx1, ty, st.minT, st.maxT, 5, st.target, st.warnBelow, ACCENT, st.sliderActive);
        if (danger) {
            snprintf(buf, sizeof(buf), "Abaixo de %d C a ventoinha fica acelerada ate com o PS4 parado.", st.warnBelow);
            s->DrawTextCentered(f.small, buf, cx, cy0 + ch - 30, HOT);
        } else {
            s->DrawTextCentered(f.small, "Padrao de fabrica: cerca de 80 C.   Padrao deste app: 65 C.", cx, cy0 + ch - 30, MUTED);
        }
    } else if (st.mode == MODE_FIXED) {
        s->DrawTextCentered(f.small, "VELOCIDADE FIXA (EXPERIMENTAL)", cx, cy0 + 136, MUTED, 1);
        snprintf(buf, sizeof(buf), "%d", st.duty);
        int w = valueWithUnit(s, f.huge, f.title, buf, "%", 0, 0, TEXT, 3, false);
        valueWithUnit(s, f.huge, f.title, buf, "%", cx - w / 2, cy0 + 300, TEXT, 3);
        slider(s, f, sx0, sx1, ty, st.dutyMin, st.dutyMax, 10, st.duty, -1, WARN, st.sliderActive);
        snprintf(buf, sizeof(buf), "Nao confirmado no PS4: rode o DIAGNOSTICO. Protecao: %d C -> 100%%.", st.hotC);
        s->DrawTextCentered(f.small, buf, cx, cy0 + ch - 30, WARN);
    } else {
        s->DrawTextCentered(f.small, "CURVA (EXPERIMENTAL)", cx, cy0 + 136, MUTED, 1);
        curveChart(s, f, st, colX + 130, cy0 + 190, colX + colW - 70, cy0 + ch - 130);
        s->DrawTextCentered(f.small, "Esquerda/Direita: ponto   Cima/Baixo: 5%   A curva nunca desce.", cx,
                            cy0 + ch - 30, WARN);
    }
    s->FillRect(colX + 40, cy0 + ch - 76, colW - 80, 2, BORDER);

    // ---------------- cartoes: APU e ventoinha ----------------
    const int ry = cy0 + ch + 22, rh = 160, gap = 24, cw = (colW - gap) / 2;
    {
        int x = colX;
        card(s, x, ry, cw, rh);
        s->DrawText(f.small, "APU AGORA", x + 34, ry + 50, MUTED, 1);
        if (st.apuTemp > 0) {
            Color c = st.apuTemp < 60 ? OK : st.apuTemp < 75 ? TEXT : st.apuTemp < 85 ? WARN : HOT;
            snprintf(buf, sizeof(buf), "%d", st.apuTemp);
            valueWithUnit(s, f.title, f.body, buf, "C", x + 34, ry + 120, c, 1);
            const char *note;
            Color nc;
            char hotTxt[32];
            snprintf(hotTxt, sizeof(hotTxt), "protecao em %d C", st.hotC);
            if (st.fixedPct >= 0) {
                note = st.hotProtect ? "PROTECAO ATIVA" : hotTxt;
                nc = st.hotProtect ? HOT : DIM;
            } else {
                bool above = st.apuTemp >= st.target;
                note = above ? "acima do limite" : "abaixo do limite";
                nc = above ? WARN : OK;
            }
            s->DrawTextRight(f.small, note, x + cw - 34, ry + 116, nc);
        } else {
            s->DrawText(f.title, "--", x + 34, ry + 120, DIM, 1);
            s->DrawTextRight(f.small, "sem leitura", x + cw - 34, ry + 116, DIM);
        }
    }
    {
        int x = colX + cw + gap;
        card(s, x, ry, cw, rh);
        int pct;
        const char *desc;
        Color c;
        if (st.fixedPct >= 0) {
            s->DrawText(f.small, "VENTOINHA (PEDIDO ATUAL)", x + 34, ry + 50, MUTED, 1);
            pct = st.fixedPct;
            desc = st.hotProtect ? "protecao: 100%" : "experimental";
            c = st.hotProtect ? HOT : WARN;
        } else {
            s->DrawText(f.small, "VENTOINHA (ESTIMATIVA)", x + 34, ry + 50, MUTED, 1);
            pct = st.fanPct;
            desc = pct <= 25 ? "base (silenciosa)" : pct < 100 ? "acelerando" : "maxima";
            c = pct <= 25 ? OK : pct < 100 ? ACCENT : HOT;
        }
        if (pct >= 0) {
            snprintf(buf, sizeof(buf), "%d%%", pct);
            s->DrawText(f.title, buf, x + 34, ry + 110, c, 1);
            s->DrawTextRight(f.small, desc, x + cw - 34, ry + 106, c);
            int bw = cw - 68;
            s->FillRoundRect(x + 34, ry + 128, bw, 10, 5, TRACK);
            s->FillRoundRect(x + 34, ry + 128, bw * pct / 100, 10, 5, c);
        } else {
            s->DrawText(f.title, "--", x + 34, ry + 120, DIM, 1);
            s->DrawTextRight(f.small, "precisa da temp. do APU", x + cw - 34, ry + 116, DIM);
        }
    }
}

// ---------------------------------------------------------------------------
// Tela PLUGINS: lista o plugins.ini do GoldHEN; X ativa/desativa (";" na frente).
// ---------------------------------------------------------------------------
static void pluginsScreen(Scene2D *s, const UiFonts &f, const UiState &st, int colX, int colW) {
    char buf[200];
    const int y0 = 160, h = 712;
    card(s, colX, y0, colW, h);
    s->DrawText(f.small, "PLUGINS DO GOLDHEN  (/data/GoldHEN/plugins.ini)", colX + 40, y0 + 52, MUTED, 1);
    s->DrawTextRight(f.tiny, "R1 backup / L1 2x restaura (config + plugins.ini)", colX + colW - 40, y0 + 52, DIM);
    std::string l1 = fitText(s, f.tiny, "O GoldHEN carrega estes plugins quando um jogo ou app abre. [default] = em TODOS.", colW - 80);
    std::string l2 = fitText(s, f.tiny, "Desligar = comentar a linha com ; (o .prx nao e apagado). Vale no proximo jogo aberto.", colW - 80);
    s->DrawText(f.tiny, l1.c_str(), colX + 40, y0 + 90, DIM);
    s->DrawText(f.tiny, l2.c_str(), colX + 40, y0 + 120, DIM);
    s->FillRect(colX + 40, y0 + 140, colW - 80, 2, BORDER);

    const std::vector<UiPluginRow> empty;
    const std::vector<UiPluginRow> &rows = st.plugins ? *st.plugins : empty;
    if (rows.empty()) {
        s->DrawTextCentered(f.body, "Nenhum plugin listado no plugins.ini.", colX + colW / 2, y0 + 320, MUTED);
        return;
    }
    const int rowH = 58, top = y0 + 160, maxRows = (h - 180) / rowH;
    int n = (int)rows.size();
    int first = st.pluginSel - maxRows / 2;
    if (first > n - maxRows) first = n - maxRows;
    if (first < 0) first = 0;
    for (int i = first; i < n && i < first + maxRows; i++) {
        const UiPluginRow &r = rows[i];
        int y = top + (i - first) * rowH;
        bool sel = i == st.pluginSel;
        if (sel) {
            s->FillRoundRect(colX + 24, y, colW - 48, rowH - 6, 14, ACCENT);
            s->FillRoundRect(colX + 27, y + 3, colW - 54, rowH - 12, 12, TRACK);
        }
        Color pc = r.enabled ? OK : DIM;
        s->FillRoundRect(colX + 44, y + 11, 110, 32, 16, pc, r.enabled ? 60 : 45);
        s->DrawTextCentered(f.tiny, r.enabled ? "ATIVO" : "DESLIG.", colX + 99, y + 34, r.enabled ? OK : MUTED, 1);
        snprintf(buf, sizeof(buf), "[%s]", r.section.c_str());
        int secW = s->TextWidth(f.small, buf);
        s->DrawTextRight(f.small, buf, colX + colW - 50, y + 37, r.section == "default" ? WARN : MUTED);
        int maxName = colW - 180 - secW - 60 - (r.ours ? 150 : 0) - (r.exists ? 0 : 290);
        std::string name = fitText(s, f.body, r.name, maxName);
        s->DrawText(f.body, name.c_str(), colX + 176, y + 38, r.enabled ? TEXT : MUTED, sel ? 1 : 0);
        int nx = colX + 176 + s->TextWidth(f.body, name.c_str(), sel ? 1 : 0) + 20;
        if (r.ours) nx += pill(s, f.tiny, "ESTE APP", nx, y + 11, ACCENT, false) + 10;
        if (!r.exists) pill(s, f.tiny, "ARQUIVO NAO EXISTE", nx, y + 11, HOT, false);
    }
    if (n > maxRows) {
        snprintf(buf, sizeof(buf), "%d de %d", st.pluginSel + 1, n);
        s->DrawTextRight(f.tiny, buf, colX + colW - 40, y0 + 90, DIM);
    }
}

// ---------------------------------------------------------------------------
// Tela DIAGNOSTICO: passo a passo para descobrir se o modo fixo funciona.
// ---------------------------------------------------------------------------
static void diagScreen(Scene2D *s, const UiFonts &f, const UiState &st) {
    char buf[160];
    const int x = 100, w = 1060, y0 = 160, h = 712;
    card(s, x, y0, w, h);
    if (st.diagStep > 0)
        snprintf(buf, sizeof(buf), "PASSO %d DE %d", st.diagStep, st.diagSteps);
    else
        snprintf(buf, sizeof(buf), "DIAGNOSTICO DA VENTOINHA");
    s->DrawText(f.small, buf, x + 40, y0 + 52, st.diagRunning ? WARN : MUTED, 1);
    if (st.diagSteps > 0 && st.diagStep > 0) {
        int bw = w - 80;
        s->FillRoundRect(x + 40, y0 + 72, bw, 8, 4, TRACK);
        s->FillRoundRect(x + 40, y0 + 72, bw * st.diagStep / st.diagSteps, 8, 4, WARN);
    }
    std::string title = fitText(s, f.title, st.diagTitle, w - 80);
    s->DrawText(f.title, title.c_str(), x + 40, y0 + 150, TEXT, 1);
    // muitas linhas (tela inicial com as opcoes): letra menor e mais junta
    bool dense = st.diagText.size() > 4;
    Font *tf = dense ? f.small : f.body;
    int y = y0 + 210, lh = dense ? 36 : 44;
    for (auto &l : st.diagText) {
        std::string t = fitText(s, tf, l, w - 80);
        s->DrawText(tf, t.c_str(), x + 40, y, l.compare(0, 6, "OPCOES") == 0 ? TEXT : MUTED, l.compare(0, 6, "OPCOES") == 0 ? 1 : 0);
        y += lh;
    }
    if (st.apuTemp > 0) snprintf(buf, sizeof(buf), "APU agora: %d C", st.apuTemp);
    else snprintf(buf, sizeof(buf), "APU agora: sem leitura");
    s->DrawText(f.body, buf, x + 40, y0 + h - 160, st.apuTemp >= st.hotC ? HOT : ACCENT, 1);
    if (!st.diagPrompt.empty()) {
        s->FillRoundRect(x + 30, y0 + h - 124, w - 60, 94, 18, WARN, 40);
        std::string p = fitText(s, f.body, st.diagPrompt, w - 120);
        s->DrawText(f.body, p.c_str(), x + 60, y0 + h - 66, WARN, 1);
    }

    // resultados
    const int lx = 1196, lw = 624;
    card(s, lx, y0, lw, h);
    s->DrawText(f.small, "RESULTADOS", lx + 30, y0 + 52, MUTED, 1);
    s->DrawText(f.tiny, "Salvo em /data/GoldHEN/fan_diag.txt", lx + 30, y0 + 88, OK);
    s->FillRect(lx + 30, y0 + 108, lw - 60, 2, BORDER);
    const int lineH = 27, first = y0 + 144;
    int maxLines = (y0 + h - 24 - first) / lineH + 1;
    size_t n = st.diagLog ? st.diagLog->size() : 0;
    size_t from = n > (size_t)maxLines ? n - maxLines : 0;
    int ly = first;
    for (size_t i = from; i < n; i++, ly += lineH) {
        std::string l = fitText(s, f.tiny, (*st.diagLog)[i], lw - 60);
        s->DrawText(f.tiny, l.c_str(), lx + 30, ly, MUTED);
    }
}

// ---------------------------------------------------------------------------
// Tela HISTORICO: jogos vistos pelo plugin, temperaturas e exclusao por jogo.
// ---------------------------------------------------------------------------
static void historyScreen(Scene2D *s, const UiFonts &f, const UiState &st, int colX, int colW) {
    char buf[160];
    const int y0 = 160, h = 712;
    card(s, colX, y0, colW, h);
    s->DrawText(f.small, "HISTORICO POR JOGO", colX + 40, y0 + 52, MUTED, 1);
    std::string info = fitText(s, f.tiny, st.historyInfo, colW - 80);
    s->DrawText(f.tiny, info.c_str(), colX + 40, y0 + 90, DIM);
    s->DrawText(f.tiny, "TRAVOU = o plugin comecou mas nao terminou (o jogo pode ter fechado com erro).", colX + 40,
                y0 + 120, DIM);
    // colunas
    const int cJogo = colX + 50, cSes = colX + colW * 40 / 100, cCr = colX + colW * 52 / 100,
              cMax = colX + colW * 63 / 100, cAvg = colX + colW * 72 / 100, cLast = colX + colW * 81 / 100;
    int hy = y0 + 172;
    s->DrawText(f.tiny, "JOGO", cJogo, hy, MUTED, 1);
    s->DrawText(f.tiny, "SESSOES", cSes, hy, MUTED, 1);
    s->DrawText(f.tiny, "TRAVOU", cCr, hy, MUTED, 1);
    s->DrawText(f.tiny, "MAX", cMax, hy, MUTED, 1);
    s->DrawText(f.tiny, "MEDIA", cAvg, hy, MUTED, 1);
    s->DrawText(f.tiny, "ULTIMA VEZ", cLast, hy, MUTED, 1);
    s->FillRect(colX + 40, hy + 14, colW - 80, 2, BORDER);

    const std::vector<UiGameRow> empty;
    const std::vector<UiGameRow> &rows = st.games ? *st.games : empty;
    if (rows.empty()) {
        s->DrawTextCentered(f.body, "Nenhum jogo ainda. Abra um jogo com o plugin instalado.", colX + colW / 2, y0 + 380, MUTED);
        return;
    }
    const int rowH = 54, top = hy + 28, maxRows = (y0 + h - 20 - top) / rowH;
    int n = (int)rows.size();
    int first = st.gameSel - maxRows / 2;
    if (first > n - maxRows) first = n - maxRows;
    if (first < 0) first = 0;
    for (int i = first; i < n && i < first + maxRows; i++) {
        const UiGameRow &r = rows[i];
        int y = top + (i - first) * rowH;
        bool sel = i == st.gameSel;
        if (sel) {
            s->FillRoundRect(colX + 24, y, colW - 48, rowH - 6, 14, ACCENT);
            s->FillRoundRect(colX + 27, y + 3, colW - 54, rowH - 12, 12, TRACK);
        }
        int by = y + 35;
        Color tc = r.excluded ? MUTED : TEXT;
        s->DrawText(f.body, r.tag.c_str(), cJogo, by, tc, sel ? 1 : 0);
        if (r.excluded) pill(s, f.tiny, "EXCLUIDO", cJogo + s->TextWidth(f.body, r.tag.c_str(), 1) + 16, y + 8, HOT, false);
        snprintf(buf, sizeof(buf), "%d", r.sessions);
        s->DrawText(f.small, buf, cSes, by, tc);
        snprintf(buf, sizeof(buf), "%d", r.crashes);
        s->DrawText(f.small, buf, cCr, by, r.crashes > 0 ? HOT : DIM, r.crashes > 0 ? 1 : 0);
        Color mc = r.maxT < 0 ? DIM : r.maxT >= 80 ? HOT : r.maxT >= 75 ? WARN : TEXT;
        if (r.maxT >= 0) snprintf(buf, sizeof(buf), "%d C", r.maxT); else snprintf(buf, sizeof(buf), "--");
        s->DrawText(f.small, buf, cMax, by, mc);
        if (r.avgT >= 0) snprintf(buf, sizeof(buf), "%d C", r.avgT); else snprintf(buf, sizeof(buf), "--");
        s->DrawText(f.small, buf, cAvg, by, r.avgT < 0 ? DIM : tc);
        std::string last = fitText(s, f.tiny, r.last, colX + colW - 40 - cLast);
        s->DrawText(f.tiny, last.c_str(), cLast, by - 2, DIM);
    }
}

struct Hint { Btn b; const char *label; };

static void footer(Scene2D *s, const UiFonts &f, const Hint *hints, int n) {
    const int iconGap = 12, itemGap = 34;
    int total = 0;
    for (int i = 0; i < n; i++)
        total += buttonIconWidth(hints[i].b) + iconGap + s->TextWidth(f.small, hints[i].label) + (i ? itemGap : 0);
    int x = (SCREEN_W - total) / 2, fy = 1012;
    for (int i = 0; i < n; i++) {
        if (i) x += itemGap;
        int iw = buttonIconWidth(hints[i].b);
        buttonIcon(s, f.tiny, x + iw / 2, fy, hints[i].b);
        x += iw + iconGap;
        s->DrawText(f.small, hints[i].label, x, fy + 9, MUTED);
        x += s->TextWidth(f.small, hints[i].label);
    }
}

void drawUi(Scene2D *s, const UiFonts &f, const UiState &st) {
    s->VerticalGradient(BG_TOP, BG_BOTTOM);

    // Coluna principal: centralizada; com o log aberto (ou no diagnostico), vai para a esquerda.
    bool twoCols = st.showLog || st.screen == SCREEN_DIAG;
    const int colW = twoCols ? 1060 : 1240;
    const int colX = twoCols ? 100 : (SCREEN_W - colW) / 2;
    header(s, f, st, colX, 1820);   // abas sempre ate a borda direita (4 abas)

    if (st.screen == SCREEN_FAN) fanScreen(s, f, st, colX, colW);
    else if (st.screen == SCREEN_PLUGINS) pluginsScreen(s, f, st, colX, colW);
    else if (st.screen == SCREEN_HISTORY) historyScreen(s, f, st, colX, colW);
    else diagScreen(s, f, st);

    // ---------------- mensagem de status ----------------
    const int sy = 894, sh = 60;
    {
        Color c = statusColor(st.statusKind);
        int w = st.screen == SCREEN_DIAG ? 1720 : colW;
        card(s, colX, sy, w, sh);
        s->FillRoundRect(colX + 2, sy + 2, 8, sh - 4, 4, c);
        std::string msg = fitText(s, f.body, st.status, w - 80);
        s->DrawText(f.body, msg.c_str(), colX + 36, sy + 40, st.statusKind == STATUS_INFO ? TEXT : c);
    }

    // ---------------- painel de log (Triangulo) ----------------
    if (st.showLog && st.screen != SCREEN_DIAG) {
        char buf[160];
        const int lx = 1196, lw = 624, ly = 160, lh = sy + sh - ly;
        card(s, lx, ly, lw, lh);
        s->DrawText(f.small, "LOG DE DEBUG", lx + 30, ly + 52, MUTED, 1);
        if (st.logFileOk) {
            snprintf(buf, sizeof(buf), "Salvo em %s", st.logPath);
            s->DrawText(f.tiny, buf, lx + 30, ly + 88, OK);
        } else {
            s->DrawText(f.tiny, "ERRO: nao consegui gravar o log em arquivo", lx + 30, ly + 88, HOT);
        }
        s->FillRect(lx + 30, ly + 108, lw - 60, 2, BORDER);
        const int lineH = 27, first = ly + 144;
        int maxLines = (ly + lh - 24 - first) / lineH + 1;
        size_t n = st.log ? st.log->size() : 0;
        size_t from = n > (size_t)maxLines ? n - maxLines : 0;
        int y = first;
        for (size_t i = from; i < n; i++, y += lineH) {
            std::string l = fitText(s, f.tiny, (*st.log)[i], lw - 60);
            s->DrawText(f.tiny, l.c_str(), lx + 30, y, MUTED);
        }
    }

    // ---------------- rodape: botoes ----------------
    const char *logLbl = st.showLog ? "Esconder log" : "Ver log";
    if (st.screen == SCREEN_FAN) {
        const Hint h[] = {
            { BTN_L1R1, "Modo" },
            { BTN_DPAD, st.mode == MODE_CURVE ? "Ponto / %" : "Ajustar" },
            { BTN_OPTIONS, "Perfil" },
            { BTN_CROSS, "Salvar" },
            { BTN_SQUARE, "Desinstalar" },
            { BTN_TRIANGLE, logLbl },
            { BTN_L2R2, "Telas" },
            { BTN_CIRCLE, "Sair" },
        };
        footer(s, f, h, sizeof(h) / sizeof(h[0]));
    } else if (st.screen == SCREEN_PLUGINS) {
        const Hint h[] = {
            { BTN_DPAD, "Escolher" },
            { BTN_CROSS, "Liga / desliga" },
            { BTN_SQUARE, "Recarregar" },
            { BTN_R1, "Backup" },
            { BTN_L1, "Restaurar" },
            { BTN_L2R2, "Telas" },
            { BTN_CIRCLE, "Voltar" },
        };
        footer(s, f, h, sizeof(h) / sizeof(h[0]));
    } else if (st.screen == SCREEN_HISTORY) {
        const Hint h[] = {
            { BTN_DPAD, "Escolher" },
            { BTN_CROSS, "Excluir / incluir jogo" },
            { BTN_SQUARE, "Gerar pacote de debug" },
            { BTN_TRIANGLE, "Recarregar" },
            { BTN_L2R2, "Telas" },
            { BTN_CIRCLE, "Voltar" },
        };
        footer(s, f, h, sizeof(h) / sizeof(h[0]));
    } else if (st.diagRunning && !st.diagPrompt.empty()) {
        const Hint h[] = {
            { BTN_CROSS, "Mudou" },
            { BTN_SQUARE, "Nao mudou" },
            { BTN_TRIANGLE, "Nao sei" },
            { BTN_CIRCLE, "Cancelar (restaura)" },
        };
        footer(s, f, h, sizeof(h) / sizeof(h[0]));
    } else if (st.diagRunning) {
        const Hint h[] = { { BTN_CROSS, "Continuar" }, { BTN_CIRCLE, "Cancelar (restaura)" } };
        footer(s, f, h, sizeof(h) / sizeof(h[0]));
    } else {
        const Hint h[] = {
            { BTN_CROSS, "Iniciar" },
            { BTN_SQUARE, "Notificacoes" },
            { BTN_TRIANGLE, "Log detalhado" },
            { BTN_L1, "Historico" },
            { BTN_R1, "Pausar" },
            { BTN_L2R2, "Telas" },
            { BTN_CIRCLE, "Voltar" },
        };
        footer(s, f, h, sizeof(h) / sizeof(h[0]));
    }
}

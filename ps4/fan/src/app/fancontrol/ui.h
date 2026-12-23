// =============================================================================
// ui.h - a "tela" do app (layout). Pense nisso como um componente React:
// recebe um "state" (UiState) e desenha tudo a partir dele, do zero, a cada quadro.
// Nao tem nada de PS4 aqui, entao o simulador do PC (tools/sim) usa o mesmo codigo.
// =============================================================================
#ifndef UI_H
#define UI_H

#include <string>
#include <vector>

#include "graphics.h"

struct UiFonts {
    Font *huge;    // numero grande da temperatura
    Font *title;   // titulo e valores dos cartoes
    Font *body;    // textos normais
    Font *small;   // rotulos
    Font *tiny;    // log de debug
};

enum StatusKind { STATUS_INFO, STATUS_OK, STATUS_WARN, STATUS_ERROR };

// As 3 telas do app (L2/R2 troca)
enum UiScreen { SCREEN_FAN = 0, SCREEN_PLUGINS = 1, SCREEN_DIAG = 2, SCREEN_HISTORY = 3, SCREEN_COUNT = 4 };

// Modos da ventoinha (mesmos numeros de FAN_MODE_* em fan_config.h)
enum UiMode { MODE_AUTO = 0, MODE_FIXED = 1, MODE_CURVE = 2 };

// Uma linha da tela de plugins (uma linha do plugins.ini)
struct UiPluginRow {
    std::string name;      // nome do arquivo (ex.: fan_threshold.prx)
    std::string section;   // [default] ou [CUSAxxxxx]
    bool enabled;          // linha ativa (sem ";")
    bool exists;           // o .prx existe no disco?
    bool ours;             // e o plugin deste app?
};

// Uma linha da tela HISTORICO (um jogo visto no log/historico do plugin)
struct UiGameRow {
    std::string tag;       // CUSAxxxxx
    int sessions;          // quantas vezes o plugin carregou neste jogo
    int crashes;           // vezes em que o plugin nao chegou ao FIM (jogo travou no meio?)
    int maxT, avgT;        // temperatura maxima/media no historico (-1 = sem dados)
    std::string last;      // ultima vez visto (data/hora)
    bool excluded;         // plugin desativado neste jogo
};

struct UiState {
    int screen;            // UiScreen

    // ---------- tela VENTOINHA ----------
    int mode;              // UiMode
    bool unsaved;          // o que esta na tela e diferente do que foi salvo
    int target;            // temperatura escolhida (modo automatico)
    int minT, maxT;        // faixa permitida
    int warnBelow;         // abaixo disso a ventoinha acelera ate em idle
    int duty;              // velocidade escolhida em % (modo fixo)
    int dutyMin, dutyMax;
    int hotC;              // fixo/curva: a partir desta temperatura vai para 100%
    int curve[5];          // % de cada ponto da curva
    const int *curveTemps; // temperatura de cada ponto (5)
    int curveSel;          // ponto selecionado
    int fixedPct;          // velocidade ATIVA agora no fixo/curva (-1 = nenhuma)
    bool hotProtect;       // protecao de temperatura ativa (forcando 100%)
    int apuTemp;           // temperatura atual do APU (-1 = sem leitura)
    int fanPct;            // velocidade ESTIMADA no automatico (-1 = sem dados)
    bool installed;        // plugin instalado?
    bool paused;           // plugin pausado (enabled=0)
    bool sliderActive;     // usuario mexendo na barra agora (destaca a alca)
    std::string status;    // mensagem do ultimo comando
    StatusKind statusKind;
    bool showLog;          // painel de debug visivel (Triangulo)
    bool logFileOk;        // conseguiu gravar o log em arquivo?
    const char *logPath;
    const std::vector<std::string> *log;
    const char *version;

    // ---------- tela PLUGINS ----------
    const std::vector<UiPluginRow> *plugins;
    int pluginSel;

    // ---------- tela DIAGNOSTICO ----------
    int diagStep, diagSteps;      // passo atual (0 = nao iniciado) e total
    std::string diagTitle;
    std::vector<std::string> diagText;   // explicacao do passo
    std::string diagPrompt;              // pergunta para o usuario ("" = nenhuma)
    bool diagRunning;
    const std::vector<std::string> *diagLog;   // resultados (fan_diag.txt)

    // ---------- tela HISTORICO ----------
    const std::vector<UiGameRow> *games;
    int gameSel;
    std::string historyInfo;       // linha de resumo (amostras, arquivo...)
};

// Carrega a fonte nos 5 tamanhos usados na tela. false = alguma falhou.
bool loadUiFonts(Scene2D *s, const char *path, UiFonts &out);

void drawUi(Scene2D *s, const UiFonts &f, const UiState &st);

#endif

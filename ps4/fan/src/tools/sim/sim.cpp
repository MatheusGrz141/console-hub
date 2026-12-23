// Simulador da tela do app no PC: desenha a UI (o MESMO ui.cpp do PS4) e grava PNGs.
// Uso: sim <fonte.ttf> <pasta_saida>
// Compilar: veja tools/build_windows.sh (etapa "Previa da tela")
#include <stdio.h>
#include <string>
#include <vector>

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "third_party/stb_image_write.h"

#include "../../app/fancontrol/ui.h"

static bool savePng(const Scene2D &s, const std::string &path) {
    std::vector<unsigned char> rgb((size_t)s.Width() * s.Height() * 3);
    const uint32_t *p = s.Pixels();
    for (size_t i = 0; i < (size_t)s.Width() * s.Height(); i++) {
        rgb[i * 3 + 0] = (p[i] >> 16) & 255;
        rgb[i * 3 + 1] = (p[i] >> 8) & 255;
        rgb[i * 3 + 2] = p[i] & 255;
    }
    return stbi_write_png(path.c_str(), s.Width(), s.Height(), 3, rgb.data(), s.Width() * 3) != 0;
}

int main(int argc, char **argv) {
    if (argc < 3) { fprintf(stderr, "uso: sim fonte.ttf pasta_saida\n"); return 1; }
    Scene2D s(1920, 1080);
    UiFonts f;
    if (!s.Init() || !loadUiFonts(&s, argv[1], f)) { fprintf(stderr, "falhou ao iniciar/carregar fonte\n"); return 1; }
    std::string out = argv[2];
    static const int TEMPS[5] = { 50, 58, 65, 72, 78 };

    std::vector<std::string> log = {
        "PS4 Fan Control 1.50 iniciado. pad=1 userId=268435456",
        "firmware: ret=0x0 versao= 9.000.001 (0x09000001)",
        "loadFile: /app0/assets/misc/fan_threshold.prx = 55488 bytes",
        "jailbreak (syscall 500 cmd 2): ret=0 uid=0 paid=0x3800000000000011",
        "--- log do plugin, ultimo jogo (6 linhas) ---",
        "P [CUSA00001] INICIO v1.30 2026-12-02 20:14:03 | proc_info=0",
        "P [CUSA00001] config: limite=65 modo=auto duty=50",
        "P [CUSA00001] etapa 1: open /dev/icc_fan sem jailbreak: fd=-1 errno=1",
        "ATENCAO: o plugin NAO terminou no ultimo jogo [CUSA00001].",
    };
    std::vector<std::string> diag = {
        "== passo 1/9: Leitura (nao muda nada) (APU 54 C)",
        "app v1.30, firmware 9.000.001 (0x09000001), jailbreak=1",
        "/dev (212 itens), relacionados: icc_fan icc_power icc_thermal",
        "GET params (b2=0): ret=0 [00 00 00 00 00 41 00 00 ...]",
        "GET manual (inicio): ret=-22 [00 00 00 00 00 00]",
        "temperatura: 54 / 54 / 55 C",
        "== passo 2/9: Referencia: limite 55 C (APU 55 C)",
        "icc SET limite 55 C (le-altera-grava): ret=0 errno=0",
        "resposta: MUDOU (APU 55 C)",
        "== passo 3/9: Volta para o seu limite (APU 54 C)",
    };
    std::vector<UiPluginRow> plugins = {
        { "fan_threshold.prx", "default", true, true, true },
        { "game_patch.prx", "default", true, true, false },
        { "afr.prx", "default", false, true, false },
        { "frame_logger.prx", "CUSA00341", true, false, false },
        { "no_share_watermark.prx", "CUSA07408", false, true, false },
    };

    UiState st{};
    st.screen = SCREEN_FAN;
    st.mode = MODE_AUTO; st.unsaved = false;
    st.target = 65; st.minT = 55; st.maxT = 85; st.warnBelow = 60;
    st.duty = 60; st.dutyMin = 30; st.dutyMax = 100; st.hotC = 80;
    int cv[5] = { 30, 40, 55, 75, 95 };
    for (int i = 0; i < 5; i++) st.curve[i] = cv[i];
    st.curveTemps = TEMPS; st.curveSel = 2;
    st.fixedPct = -1; st.hotProtect = false;
    st.apuTemp = 52; st.fanPct = 25; st.installed = true; st.sliderActive = false;
    st.status = "OK! Automatico: acelera a partir de 65 C"; st.statusKind = STATUS_OK;
    st.showLog = false; st.logFileOk = true; st.logPath = "/data/GoldHEN/fan_control_log.txt";
    st.log = &log; st.version = "v1.50";
    st.plugins = &plugins; st.diagLog = &diag; st.diagSteps = 9;

    struct Shot { const char *name; };
    // 1) automatico
    drawUi(&s, f, st);
    if (!savePng(s, out + "/tela_simulada.png")) return 1;

    // 2) fixo aplicado
    st.mode = MODE_FIXED; st.fixedPct = 60; st.apuTemp = 57;
    st.status = "OK! Fixo: 60% enviado e confirmado na leitura. Escute a ventoinha.";
    drawUi(&s, f, st);
    if (!savePng(s, out + "/tela_simulada_fixo.png")) return 1;

    // 3) curva, nao salva, mexendo
    st.mode = MODE_CURVE; st.unsaved = true; st.sliderActive = true; st.fixedPct = 48; st.apuTemp = 62;
    st.status = "Ajuste a curva e aperte X para salvar."; st.statusKind = STATUS_INFO;
    drawUi(&s, f, st);
    if (!savePng(s, out + "/tela_simulada_curva.png")) return 1;

    // 4) aviso do plugin + log aberto
    st.mode = MODE_AUTO; st.unsaved = false; st.sliderActive = false; st.fixedPct = -1;
    st.status = "Aviso: no ultimo jogo [CUSA00001] o plugin parou no meio. Veja o log (Triangulo).";
    st.statusKind = STATUS_WARN; st.showLog = true;
    drawUi(&s, f, st);
    if (!savePng(s, out + "/tela_simulada_log.png")) return 1;

    // 5) plugins
    st.showLog = false; st.screen = SCREEN_PLUGINS; st.pluginSel = 2;
    st.status = "OK! afr.prx desligado. Vale no proximo jogo aberto."; st.statusKind = STATUS_OK;
    drawUi(&s, f, st);
    if (!savePng(s, out + "/tela_simulada_plugins.png")) return 1;

    // 6) diagnostico em andamento
    st.screen = SCREEN_DIAG; st.diagRunning = true; st.diagStep = 3;
    st.diagTitle = "Volta para o seu limite";
    st.diagText = { "Devolve o limite salvo no app.", "A ventoinha deve voltar a ficar mais baixa.", "Limite agora: 65 C." };
    st.diagPrompt = "Espere ~15 s. A ventoinha DESACELEROU?";
    st.status = "Diagnostico em andamento. Fique perto do PS4 para ouvir a ventoinha."; st.statusKind = STATUS_INFO;
    drawUi(&s, f, st);
    if (!savePng(s, out + "/tela_simulada_diag.png")) return 1;

    // 7) diagnostico parado, com as opcoes
    st.diagRunning = false; st.diagStep = 0; st.diagPrompt = "";
    st.diagTitle = "O modo fixo funciona neste PS4?";
    st.diagText = { "O app manda os comandos da ventoinha um por vez e pergunta",
                    "se voce OUVIU a mudanca. Leva ~3 minutos. Tudo e restaurado no fim,",
                    "e se o APU chegar a 80 C o teste para sozinho.", "",
                    "OPCOES DO PLUGIN (gravadas na hora, valem no proximo jogo):",
                    "  Quadrado  - notificacoes: LIGADAS", "  Triangulo - log detalhado: desligado",
                    "  L1        - historico de temperatura: LIGADO",
                    "  R1        - plugin: ATIVO" };
    st.status = "OK! Opcoes gravadas. Valem no proximo jogo aberto."; st.statusKind = STATUS_OK;
    drawUi(&s, f, st);
    if (!savePng(s, out + "/tela_simulada_opcoes.png")) return 1;

    // 8) historico
    std::vector<UiGameRow> games = {
        { "CUSA07408", 6, 0, 78, 66, "2026-12-02 21:40:12", false },
        { "CUSA00341", 3, 2, 82, 71, "2026-12-02 20:05:44", true },
        { "CUSA01127", 1, 0, -1, -1, "2026-12-01 19:12:03", false },
    };
    st.screen = SCREEN_HISTORY; st.games = &games; st.gameSel = 1;
    st.historyInfo = "412 amostras em fan_history.csv (historico ligado). Pacote de debug: Quadrado.";
    st.status = "OK! CUSA00341 excluido: o plugin nao faz nada nesse jogo.";
    drawUi(&s, f, st);
    if (!savePng(s, out + "/tela_simulada_historico.png")) return 1;

    printf("ok: 8 PNGs em %s\n", out.c_str());
    return 0;
}

// =============================================================================
// PS4 Fan Control - app (o "eboot.bin" dentro do .pkg)
// =============================================================================
//
// VISAO GERAL DO PROJETO (leia primeiro)
// --------------------------------------
// O projeto tem DUAS partes:
//
//   1) ESTE APP (C++). E o que aparece no menu do PS4 com icone. Ele mostra uma
//      tela, voce escolhe a temperatura com o controle, e ao apertar X ele
//      "instala" o plugin (copia um arquivo e edita um .ini).
//
//   2) O PLUGIN (plugin/fan_threshold/source/main.c). E uma biblioteca (.prx,
//      parecido com uma .dll do Windows) que o GoldHEN injeta dentro de TODO
//      jogo que voce abre. Ela aplica a configuracao sozinha, sem abrir o app.
//
// COMPARANDO COM WEB
// ------------------
// - Aqui NAO existe navegador: o programa e um loop infinito (o "game loop",
//   no fim do main) que, ~60 vezes por segundo: a) le o controle, b) atualiza o
//   estado, c) desenha a tela (so quando algo mudou, como o React).
// - Os "fetch()" aqui sao chamadas ao sistema operacional do PS4 (que e
//   baseado em FreeBSD, um Unix): open/read/write de arquivos e ioctl.
//
// TELAS (L2 / R2 troca):
//   VENTOINHA    L1/R1 modo (AUTOMATICO, FIXO, CURVA); direcional/analogico ajusta;
//                X salva/instala/aplica; Quadrado desinstala; Triangulo log; O sai.
//   PLUGINS      lista o /data/GoldHEN/plugins.ini; X liga/desliga o plugin
//                escolhido (coloca/tira o ";" na frente da linha).
//   DIAGNOSTICO  passo a passo que testa os comandos da ventoinha e pergunta se
//                voce OUVIU a mudanca. Resultado em /data/GoldHEN/fan_diag.txt.
//
// O desenho da tela fica em ui.cpp (layout) e graphics.cpp (formas e texto).
// Obs.: a fonte do OpenOrbis desenha so ASCII, entao o texto da tela fica sem acento.
// =============================================================================

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <dirent.h>     // opendir/readdir: listar pastas (usado no diagnostico)
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <errno.h>
#include <stdarg.h>
#include <time.h>
#include <ctype.h>     // tolower

#include <string>
#include <vector>

#include <orbis/libkernel.h>
#include <orbis/Pad.h>
#include <orbis/UserService.h>
#include <orbis/SystemService.h>

#include "graphics.h"
#include "ui.h"

// Compartilhados com o plugin (ficam em plugin/fan_threshold/include):
#include "fan_icc.h"      // comandos da ventoinha (/dev/icc_fan)
#include "fan_config.h"   // le/grava /data/GoldHEN/fan_threshold.txt

// Existe no libkernel, mas nao esta nos headers do OpenOrbis (usado na sondagem de RPM).
extern "C" int sysctlbyname(const char *name, void *old, size_t *oldlen, const void *nw, size_t newlen);

#define APP_VERSION "1.50"

#define GOLDHEN_DIR    "/data/GoldHEN"
#define PLUGINS_DIR    "/data/GoldHEN/plugins"
#define PLUGINS_INI    "/data/GoldHEN/plugins.ini"
#define PLUGINS_BAK    "/data/GoldHEN/plugins.ini.bak"        // copia feita antes da 1a mudanca
#define PRX_DEST       "/data/GoldHEN/plugins/fan_threshold.prx"
#define PRX_SRC        "/app0/assets/misc/fan_threshold.prx"
#define FONT_PATH      "/app0/assets/fonts/Gontserrat-Regular.ttf"
#define PLUGIN_LOG     "/data/GoldHEN/fan_threshold_log.txt"  // escrito pelo plugin dentro dos jogos
#define DIAG_PATH      "/data/GoldHEN/fan_diag.txt"
#define STRIKES_PATH   "/data/GoldHEN/fan_strikes.txt"             // faltas (plugin nao terminou)
#define EXPLORE_PATH   "/data/GoldHEN/fan_explore.txt"             // explorador (so leitura)
#define BACKUP_DIR     "/data/GoldHEN/fan_backup"
#define HIST_PATH      "/data/GoldHEN/fan_history.csv"             // escrito pelo plugin (30 em 30 s)
#define TITLE_ID       "FANC00001"

// ---------------------------------------------------------------------------
// LOG DE DEBUG: vai para a tela (Triangulo) e para um arquivo.
// Arquivo: /data/GoldHEN/fan_control_log.txt  (pegue via FTP porta 2121).
// ---------------------------------------------------------------------------
#define LOG_PATH      "/data/GoldHEN/fan_control_log.txt"
#define LOG_PATH_ALT  "/data/fan_control_log.txt"
static std::vector<std::string> g_log;
static int g_logFileOk = -1;   // -1 nao testado, 0 falhou, 1 ok

static void flushLog() {
    const char *paths[] = { LOG_PATH, LOG_PATH_ALT };
    for (const char *p : paths) {
        FILE *f = fopen(p, "w");
        if (!f) continue;
        for (auto &l : g_log) fprintf(f, "%s\n", l.c_str());
        fclose(f);
        g_logFileOk = 1;
        return;
    }
    g_logFileOk = 0;
}

static void LOGF(const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    g_log.push_back(buf);
    printf("[fancontrol] %s\n", buf);
    flushLog();
}

// ---------------------------------------------------------------------------
// GOLDHEN "JAILBREAK" (liberar acesso total) - syscall 500 do GoldHEN.
// cmd 2 tira o app da sandbox; cmd 3 devolve. O layout da struct TEM que ser
// identico ao do GoldHEN.
// ---------------------------------------------------------------------------
struct jailbreak_backup {
    uint32_t cr_uid, cr_ruid, cr_rgid, cr_groups;
    uint64_t cr_paid;
    uint64_t cr_caps[2];
    void *cr_prison;
    void *fd_cdir, *fd_jdir, *fd_rdir;
};

extern "C" long orbis_gh_syscall(long num, long a1, long a2);
__asm__(
    ".globl orbis_gh_syscall\n"
    "orbis_gh_syscall:\n"
    "  movq %rdi, %rax\n"
    "  movq %rsi, %rdi\n"
    "  movq %rdx, %rsi\n"
    "  syscall\n"
    "  jb 1f\n"
    "  retq\n"
    "1:\n"
    "  movq $-1, %rax\n"
    "  retq\n"
);

static jailbreak_backup g_jb;
static bool g_jailbroken = false;

static void jailbreak() {
    memset(&g_jb, 0, sizeof(g_jb));
    long r = orbis_gh_syscall(500, 2, (long)&g_jb);
    g_jailbroken = r == 0;
    LOGF("jailbreak (syscall 500 cmd 2): ret=%ld uid=%u paid=0x%llx", r, g_jb.cr_uid,
         (unsigned long long)g_jb.cr_paid);
}

static void unjailbreak() {
    if (g_jailbroken) {
        long r = orbis_gh_syscall(500, 3, (long)&g_jb);
        LOGF("unjailbreak: ret=%ld", r);
    }
}

// ---------------------------------------------------------------------------
// TEMPERATURA DO APU: sceKernelGetCpuTemperature, buscada em tempo de execucao.
// ---------------------------------------------------------------------------
typedef int (*GetTempFn)(int *);
static GetTempFn g_getTemp = nullptr;

static void resolveTemp() {
    int h = sceKernelLoadStartModule("libkernel.sprx", 0, nullptr, 0, nullptr, nullptr);
    int r = -1;
    if (h > 0) r = sceKernelDlsym(h, "sceKernelGetCpuTemperature", (void **)&g_getTemp);
    LOGF("resolveTemp: handle=0x%x dlsym=0x%x fn=%p", h, r, (void *)g_getTemp);
}

static int currentTemp() {
    int t = -1;
    if (g_getTemp && g_getTemp(&t) == 0) return t;
    return -1;
}

// ---------------------------------------------------------------------------
// ARQUIVOS
// ---------------------------------------------------------------------------
static bool fileExists(const char *p) {
    struct stat st;
    return stat(p, &st) == 0;
}

static bool copyFile(const char *src, const char *dst) {
    FILE *in = fopen(src, "rb");
    if (!in) { LOGF("copyFile: abrir %s falhou errno=%d", src, errno); return false; }
    FILE *out = fopen(dst, "wb");
    if (!out) { LOGF("copyFile: criar %s falhou errno=%d", dst, errno); fclose(in); return false; }
    char buf[16384];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0)
        if (fwrite(buf, 1, n, out) != n) { ok = false; break; }
    fclose(in);
    fclose(out);
    LOGF("copyFile: %s -> %s ok=%d", src, dst, ok);
    return ok;
}

// O .prx e lido para a MEMORIA antes do jailbreak (depois dele o /app0 pode sumir).
static std::vector<char> g_prx;

static bool loadFile(const char *src, std::vector<char> &out) {
    FILE *in = fopen(src, "rb");
    if (!in) { LOGF("loadFile: abrir %s falhou errno=%d", src, errno); return false; }
    char buf[16384];
    size_t n;
    out.clear();
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) out.insert(out.end(), buf, buf + n);
    fclose(in);
    LOGF("loadFile: %s = %u bytes", src, (unsigned)out.size());
    return !out.empty();
}

static bool saveFile(const char *dst, const std::vector<char> &data) {
    FILE *out = fopen(dst, "wb");
    if (!out) { LOGF("saveFile: criar %s falhou errno=%d", dst, errno); return false; }
    bool ok = fwrite(data.data(), 1, data.size(), out) == data.size();
    fclose(out);
    LOGF("saveFile: %s (%u bytes) ok=%d", dst, (unsigned)data.size(), ok);
    return ok;
}

static bool installPrx() {
    if (!g_prx.empty()) return saveFile(PRX_DEST, g_prx);
    char alt[128];
    snprintf(alt, sizeof(alt), "/mnt/sandbox/pfsmnt/%s-app0/assets/misc/fan_threshold.prx", TITLE_ID);
    if (copyFile(alt, PRX_DEST)) return true;
    return copyFile(PRX_SRC, PRX_DEST);
}

static std::vector<std::string> readLines(const char *p) {
    std::vector<std::string> lines;
    FILE *f = fopen(p, "r");
    if (!f) return lines;
    char buf[512];
    while (fgets(buf, sizeof(buf), f)) {
        std::string s(buf);
        while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
        lines.push_back(s);
    }
    fclose(f);
    return lines;
}

static bool writeLines(const char *p, const std::vector<std::string> &lines) {
    FILE *f = fopen(p, "w");
    if (!f) { LOGF("writeLines: criar %s falhou errno=%d", p, errno); return false; }
    for (auto &l : lines) fprintf(f, "%s\n", l.c_str());
    fclose(f);
    LOGF("writeLines: %s (%u linhas)", p, (unsigned)lines.size());
    return true;
}

static std::string trim(const std::string &s) {
    size_t a = s.find_first_not_of(" \t");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t");
    return s.substr(a, b - a + 1);
}

// Linha comentada com ";" ou "#"? Devolve o texto sem o comentario (ou "").
static std::string uncommented(const std::string &line) {
    std::string t = trim(line);
    if (t.empty() || (t[0] != ';' && t[0] != '#')) return "";
    return trim(t.substr(1));
}

static bool endsWithPrx(const std::string &s) {
    if (s.size() < 4) return false;
    std::string e = s.substr(s.size() - 4);
    for (auto &c : e) c = (char)tolower((unsigned char)c);
    return e == ".prx";
}

// Antes da 1a alteracao do plugins.ini nesta sessao, guarda uma copia (.bak).
static bool g_iniBackedUp = false;
static void backupIniOnce() {
    if (g_iniBackedUp) return;
    auto lines = readLines(PLUGINS_INI);
    if (!lines.empty()) writeLines(PLUGINS_BAK, lines);
    g_iniBackedUp = true;
}

// ---------------------------------------------------------------------------
// plugins.ini do GoldHEN:
//   [settings]                                 <- opcoes do carregador (nao sao plugins)
//   [default]                                  <- vale para qualquer jogo
//   /data/GoldHEN/plugins/fan_threshold.prx
//   ;/data/GoldHEN/plugins/desligado.prx       <- ";" = comentario (desligado)
//   [CUSA00001]                                <- vale so para esse jogo
// ---------------------------------------------------------------------------
static bool enablePluginIni() {
    auto lines = readLines(PLUGINS_INI);
    LOGF("plugins.ini antes (%u linhas):", (unsigned)lines.size());
    for (auto &l : lines) LOGF("  | %s", l.c_str());
    for (auto &l : lines)
        if (trim(l) == PRX_DEST) { LOGF("plugins.ini: linha ja existe"); return true; }
    backupIniOnce();
    // estava desligado (comentado)? so tira o ";"
    for (auto &l : lines)
        if (uncommented(l) == PRX_DEST) {
            l = PRX_DEST;
            LOGF("plugins.ini: linha estava comentada, religada");
            return writeLines(PLUGINS_INI, lines);
        }
    int defIdx = -1;
    for (size_t i = 0; i < lines.size(); i++)
        if (trim(lines[i]) == "[default]") { defIdx = (int)i; break; }
    if (defIdx < 0) {
        if (!lines.empty() && !trim(lines.back()).empty()) lines.push_back("");
        lines.push_back("[default]");
        lines.push_back(PRX_DEST);
    } else {
        lines.insert(lines.begin() + defIdx + 1, PRX_DEST);
    }
    return writeLines(PLUGINS_INI, lines);
}

static bool disablePluginIni() {
    auto lines = readLines(PLUGINS_INI);
    std::vector<std::string> out;
    for (auto &l : lines)
        if (trim(l) != PRX_DEST && uncommented(l) != PRX_DEST) out.push_back(l);
    if (out.size() == lines.size()) return true;
    backupIniOnce();
    return writeLines(PLUGINS_INI, out);
}

// ---------------------------------------------------------------------------
// TELA PLUGINS: le o plugins.ini e monta a lista (uma linha da tela = uma
// linha do arquivo que aponta para um .prx).
// ---------------------------------------------------------------------------
static std::vector<UiPluginRow> g_plugins;
static std::vector<int> g_pluginLine;   // em que linha do arquivo esta cada item

static std::string baseName(const std::string &p) {
    size_t s = p.find_last_of('/');
    return s == std::string::npos ? p : p.substr(s + 1);
}

static void loadPluginList() {
    g_plugins.clear();
    g_pluginLine.clear();
    auto lines = readLines(PLUGINS_INI);
    std::string section = "?";
    for (size_t i = 0; i < lines.size(); i++) {
        std::string t = trim(lines[i]);
        if (t.empty()) continue;
        if (t[0] == '[') {
            size_t e = t.find(']');
            section = t.substr(1, e == std::string::npos ? std::string::npos : e - 1);
            continue;
        }
        if (section == "settings") continue;            // opcoes, nao plugins
        bool enabled = t[0] != ';' && t[0] != '#';
        std::string path = enabled ? t : uncommented(t);
        if (path.find('=') != std::string::npos || !endsWithPrx(path)) continue;   // comentario comum
        UiPluginRow r;
        r.name = baseName(path);
        r.section = section;
        r.enabled = enabled;
        r.exists = fileExists(path.c_str());
        r.ours = path == PRX_DEST;
        g_plugins.push_back(r);
        g_pluginLine.push_back((int)i);
    }
    LOGF("plugins.ini: %u plugins listados", (unsigned)g_plugins.size());
    for (size_t i = 0; i < g_plugins.size(); i++)
        LOGF("  [%s] %s %s%s", g_plugins[i].section.c_str(), g_plugins[i].name.c_str(),
             g_plugins[i].enabled ? "ATIVO" : "desligado", g_plugins[i].exists ? "" : " (arquivo nao existe)");
}

// Liga/desliga o item idx. Devolve a mensagem para a tela.
static std::string togglePlugin(int idx) {
    if (idx < 0 || idx >= (int)g_plugins.size()) return "Nenhum plugin escolhido.";
    auto lines = readLines(PLUGINS_INI);
    int li = g_pluginLine[idx];
    if (li >= (int)lines.size()) return "ERRO: o plugins.ini mudou. Aperte Quadrado para recarregar.";
    std::string before = lines[li];
    bool wasOn = g_plugins[idx].enabled;
    if (wasOn) lines[li] = ";" + trim(before);
    else lines[li] = uncommented(before);
    backupIniOnce();
    if (!writeLines(PLUGINS_INI, lines)) return "ERRO: nao consegui gravar o plugins.ini";
    LOGF("plugin %s: \"%s\" -> \"%s\"", wasOn ? "DESLIGADO" : "LIGADO", before.c_str(), lines[li].c_str());
    std::string name = g_plugins[idx].name;
    loadPluginList();
    return std::string("OK! ") + name + (wasOn ? " desligado." : " ligado.") + " Vale no proximo jogo aberto.";
}

// ---------------------------------------------------------------------------
// VENTOINHA
// ---------------------------------------------------------------------------
static bool setManualNow(int pct) {
    int fd = fan_open();
    if (fd < 0) { LOGF("open /dev/icc_fan falhou errno=%d", errno); return false; }
    int r = fan_set_manual(fd, pct, LOGF);
    close(fd);
    return r == 0;
}

// Aplica a configuracao AGORA. wasManual = o modo salvo antes era fixo/curva.
// appliedPct volta com a % enviada (fixo/curva) ou -1.
static std::string applyConfigNow(const fan_config &c, bool wasManual, int &appliedPct) {
    char msg[200];
    appliedPct = -1;
    int fd = fan_open();
    if (fd < 0) {
        LOGF("open /dev/icc_fan falhou errno=%d", errno);
        return "Aviso: salvo, mas nao abri /dev/icc_fan. Vai aplicar ao abrir um jogo.";
    }
    int r = fan_set_threshold(fd, c.threshold, LOGF);

    if (c.mode == FAN_MODE_AUTO) {
        if (wasManual) fan_set_manual(fd, 0, LOGF);
        close(fd);
        if (r == 0) snprintf(msg, sizeof(msg), "OK! Automatico: acelera a partir de %d C", c.threshold);
        else snprintf(msg, sizeof(msg), "Aviso: salvo (%d C), mas o PS4 recusou agora. Vai aplicar ao abrir um jogo.", c.threshold);
        return msg;
    }

    int t = currentTemp();
    int pct = c.mode == FAN_MODE_CURVE ? fan_curve_pct(c.curve, t) : c.duty;
    LOGF("aplicar %s: temp=%d -> %d%%", fan_mode_name(c.mode), t, pct);
    int m = fan_set_manual(fd, pct, LOGF);
    int back = m == 0 ? fan_get_manual(fd, LOGF) : -1;
    close(fd);
    if (m < 0) {
        snprintf(msg, sizeof(msg), "ERRO: este PS4 nao aceitou o comando (errno %d). Use o automatico.", -m);
        return msg;
    }
    appliedPct = pct;
    const char *what = c.mode == FAN_MODE_CURVE ? "Curva" : "Fixo";
    if (back == pct)
        snprintf(msg, sizeof(msg), "OK! %s: %d%% enviado e confirmado na leitura. Escute a ventoinha.", what, pct);
    else if (back < 0)
        snprintf(msg, sizeof(msg), "Aviso: %s %d%% enviado, sem leitura de volta. Rode o DIAGNOSTICO.", what, pct);
    else
        snprintf(msg, sizeof(msg), "Aviso: pedi %d%%, o PS4 respondeu %d%%. Rode o DIAGNOSTICO.", pct, back);
    return msg;
}

static std::string doInstall(const fan_config &c, bool wasManual, bool &saved, int &appliedPct) {
    LOGF("=== X: salvar e aplicar: modo=%s limite=%d duty=%d curva=%d,%d,%d,%d,%d ===", fan_mode_name(c.mode),
         c.threshold, c.duty, c.curve[0], c.curve[1], c.curve[2], c.curve[3], c.curve[4]);
    saved = false;
    appliedPct = -1;
    int m1 = sceKernelMkdir(GOLDHEN_DIR, 0777);
    int m2 = sceKernelMkdir(PLUGINS_DIR, 0777);
    LOGF("mkdir GoldHEN=0x%x plugins=0x%x (0x80020011 = ja existe)", m1, m2);
    if (fan_config_write(FAN_CONFIG_PATH, &c) != 0) {
        LOGF("salvar %s falhou errno=%d", FAN_CONFIG_PATH, errno);
        return "ERRO: nao consegui salvar a configuracao";
    }
    saved = true;
    if (!installPrx())      return "ERRO: nao consegui copiar o plugin";
    if (!enablePluginIni()) return "ERRO: nao consegui editar o plugins.ini";
    return applyConfigNow(c, wasManual, appliedPct);
}

static std::string doUninstall(bool wasManual) {
    LOGF("=== Quadrado: desinstalar ===");
    if (wasManual) setManualNow(0);
    disablePluginIni();
    int u1 = unlink(PRX_DEST);
    int u2 = unlink(FAN_CONFIG_PATH);
    LOGF("unlink prx=%d txt=%d errno=%d", u1, u2, errno);
    return "Plugin removido. Desligue da tomada p/ voltar ao padrao de fabrica.";
}

static int estimateFanPct(int apu, int limit) {
    if (apu <= 0) return -1;
    if (apu < limit) return 25;
    int p = 25 + (apu - limit + 1) * 7;
    return p > 100 ? 100 : p;
}

// Curva: muda o ponto i em d% e empurra os vizinhos para a curva nunca descer.
static void adjustCurve(int *p, int i, int d) {
    p[i] = fan_clamp(p[i] + d, FAN_DUTY_MIN, FAN_DUTY_MAX);
    for (int j = i + 1; j < FAN_CURVE_N; j++) if (p[j] < p[i]) p[j] = p[i];
    for (int j = 0; j < i; j++) if (p[j] > p[i]) p[j] = p[i];
}

// ---------------------------------------------------------------------------
// INFO DO SISTEMA + LOG DO PLUGIN (o que aconteceu no ultimo jogo)
// ---------------------------------------------------------------------------
// Versao do firmware. Struct propria (layout real do PS4) porque cada versao
// do OpenOrbis declara a OrbisKernelSwVersion de um jeito diferente.
struct SwVersion {
    size_t size;            // 0x00: precisa ser preenchido com sizeof
    char str[0x1C];         // 0x08: ex. " 9.000.001"
    uint32_t ver;           // 0x24: ex. 0x09000001
};
static int getFirmware(SwVersion &v) {
    memset(&v, 0, sizeof(v));
    v.size = sizeof(v);
    int r = sceKernelGetSystemSwVersion((OrbisKernelSwVersion *)&v);
    if (r != 0) snprintf(v.str, sizeof(v.str), "?");
    return r;
}

// Versao do GoldHEN: syscall 500, comando 0 (o mesmo que o sys_sdk_version do SDK).
static unsigned goldhenVersion() {
    long r = orbis_gh_syscall(500, 0, 0);
    return r < 0 ? 0 : (unsigned)r;
}

// Uma linha com tudo que ajuda a comparar consoles: firmware, GoldHEN, Pro ou nao, CPU.
static std::string systemInfo() {
    SwVersion v;
    getFirmware(v);
    char model[64] = "?";
    size_t len = sizeof(model) - 1;
    if (sysctlbyname("hw.model", model, &len, nullptr, 0) != 0) snprintf(model, sizeof(model), "?");
    else model[len < sizeof(model) ? len : sizeof(model) - 1] = 0;
    int neo = sceKernelIsNeoMode();
    char b[220];
    snprintf(b, sizeof(b), "app v" APP_VERSION " | firmware%s (0x%08x) | GoldHEN sdk 0x%x | %s | cpu: %s", v.str,
             v.ver, goldhenVersion(), neo ? "PS4 PRO (modo Neo)" : "PS4 Fat/Slim (nao-Pro)", model);
    return b;
}

static void logSystemInfo() {
    LOGF("%s", systemInfo().c_str());
    time_t now = time(NULL);
    struct tm *tmv = localtime(&now);
    char when[32] = "?";
    if (tmv) strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", tmv);
    LOGF("data/hora: %s", when);
}

// O plugin grava "INICIO ..." ao entrar no jogo e "FIM plugin_load" ao terminar.
// Se o ultimo INICIO nao tem FIM, o jogo provavelmente travou DENTRO do plugin.
static std::string checkPluginLog() {
    auto lines = readLines(PLUGIN_LOG);
    auto st = readLines(STRIKES_PATH);
    if (!st.empty()) {
        std::string all;
        for (auto &l : st) all += l + "  ";
        LOGF("faltas do plugin (%s): %s", STRIKES_PATH, all.c_str());
    }
    std::string autoEx;
    for (auto &l : lines)
        if (l.find("EXCLUIDO AUTOMATICAMENTE") != std::string::npos) autoEx = l;
    if (!autoEx.empty()) LOGF("ultima exclusao automatica: %s", autoEx.c_str());
    if (lines.empty()) { LOGF("log do plugin: vazio ou inexistente (nenhum jogo aberto ainda?)"); return ""; }
    int start = -1;
    for (int i = (int)lines.size() - 1; i >= 0; i--)
        if (lines[i].find("] INICIO ") != std::string::npos) { start = i; break; }
    if (start < 0) {
        LOGF("log do plugin: %u linhas, sem INICIO (versao antiga do plugin)", (unsigned)lines.size());
        return "";
    }
    LOGF("--- log do plugin, ultimo jogo (%u linhas) ---", (unsigned)(lines.size() - start));
    bool fim = false;
    int shown = 0;
    for (size_t i = start; i < lines.size(); i++) {
        if (lines[i].find("FIM plugin_load") != std::string::npos) fim = true;
        if (shown++ < 30) LOGF("P %s", lines[i].c_str());
    }
    LOGF("--- fim do log do plugin ---");
    std::string tag = lines[start].substr(0, lines[start].find(']') + 1);
    if (!fim) {
        LOGF("ATENCAO: o plugin NAO terminou no ultimo jogo %s. Ultima linha: %s", tag.c_str(), lines.back().c_str());
        return "Aviso: no ultimo jogo " + tag + " o plugin parou no meio. Veja o log (Triangulo).";
    }
    return "";
}

// ---------------------------------------------------------------------------
// DIAGNOSTICO (tela 3). Cada passo manda UM comando e pergunta se voce ouviu
// a ventoinha mudar. Tudo vai para /data/GoldHEN/fan_diag.txt (mande este
// arquivo junto com os outros logs).
// ---------------------------------------------------------------------------
static std::vector<std::string> g_diag;

static void DLOGF(const char *fmt, ...) {
    char buf[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    g_diag.push_back(buf);
    printf("[fancontrol diag] %s\n", buf);
    FILE *f = fopen(DIAG_PATH, "a");
    if (f) { fprintf(f, "%s\n", buf); fclose(f); }
}

enum DiagKind { D_READ, D_THRESH, D_RAW, D_PROBE, D_END };
struct DiagStep {
    DiagKind kind;
    int arg;              // D_THRESH: temperatura (-1 = a salva)
    uint8_t raw[6];       // D_RAW: os 6 bytes do 0xC0068F05
    const char *title;
    const char *text[3];
    const char *prompt;   // nullptr = so "continuar"
};

static const DiagStep DIAG[] = {
    { D_READ, 0, {}, "Leitura (nao muda nada)",
      { "Le os registros da ventoinha, a temperatura e o firmware.",
        "Tudo vai para o painel da direita e para o fan_diag.txt.",
        "Fique perto do PS4: nos proximos passos voce vai ESCUTAR a ventoinha." },
      nullptr },
    { D_THRESH, 55, {}, "Referencia: limite 55 C (metodo confirmado)",
      { "Muda so o limite do automatico para 55 C.",
        "Com o APU acima de 55 C, a ventoinha deve acelerar em ate ~15 s.",
        "Serve para saber se da para ouvir uma mudanca real." },
      "Espere ~15 s. A ventoinha ACELEROU?" },
    { D_THRESH, -1, {}, "Volta para o seu limite",
      { "Devolve o limite salvo no app.", "A ventoinha deve voltar a ficar mais baixa.", "" },
      "Espere ~15 s. A ventoinha DESACELEROU?" },
    { D_RAW, 0, { 0, 0, 0, 0, 0x00, 0x04 }, "Fixo, formato A: 100%",
      { "Comando 0xC0068F05 (PS5): ventoinha 0, duty 1024/1024 (Q10).",
        "Se funcionar no PS4, a ventoinha vai para o MAXIMO.", "" },
      "Espere ~10 s. A ventoinha foi para o MAXIMO?" },
    { D_RAW, 0, { 0, 0, 0, 0, 0x33, 0x01 }, "Fixo, formato A: 30%",
      { "Mesmo comando com duty 307/1024 (30%).",
        "Compare com o passo anterior.", "" },
      "A ventoinha ficou MAIS BAIXA que no passo anterior?" },
    { D_RAW, 0, { 0, 0, 0, 0, 100, 0 }, "Fixo, formato B: byte 4 = 100",
      { "Mesmo comando, mas com o valor em % direto (100) em vez de Q10.",
        "Testa se o PS4 usa outro formato.", "" },
      "Mudou alguma coisa no som da ventoinha?" },
    { D_RAW, 0, { 0, 0, 1, 0, 0x00, 0x04 }, "Fixo, formato C: ventoinha 1, 100%",
      { "Mesmo comando com o indice da ventoinha = 1 (em vez de 0).", "", "" },
      "Mudou alguma coisa no som da ventoinha?" },
    { D_RAW, 0, { 0, 0, 0, 0, 0, 0 }, "Desliga o fixo (duty 0)",
      { "Duty 0 = devolve o controle para o automatico (hipotese do PS5).", "", "" },
      "A ventoinha voltou ao NORMAL?" },
    { D_PROBE, 0, {}, "Sondagem de RPM (opcional, so leitura)",
      { "Procura um jeito de LER a rotacao real: testa nomes de sysctl e",
        "comandos de leitura (IOC_OUT) no /dev/icc_fan. Nao grava nada,",
        "mas sao comandos desconhecidos. No fim o limite e reaplicado." },
      "X = rodar a sondagem    Quadrado = pular" },
    { D_END, 0, {}, "Fim do diagnostico",
      { "Tudo foi restaurado (limite salvo + duty 0).",
        "Mande por FTP: /data/GoldHEN/fan_diag.txt, fan_control_log.txt",
        "e fan_threshold_log.txt (pasta /data/GoldHEN)." },
      nullptr },
};
static const int DIAG_N = sizeof(DIAG) / sizeof(DIAG[0]);

struct DiagState {
    bool running = false;
    int step = -1;          // indice em DIAG (-1 = nao iniciado)
    int savedThreshold = FAN_TEMP_DEF;
};

static void diagHexParams(int fd) {
    char hex[3 * ICC_FAN_PARAMS_SIZE + 1];
    for (int prof = 0; prof < 4; prof++) {
        uint8_t b[ICC_FAN_PARAMS_SIZE];
        memset(b, 0, sizeof(b));
        b[2] = (uint8_t)prof;
        int r = fan_ioctl_raw(fd, ICC_FAN_GET_PARAMS, b);
        fan_hex(b, ICC_FAN_PARAMS_SIZE, hex, sizeof(hex));
        DLOGF("GET params (b2=%d): ret=%d [%s]", prof, r, hex);
    }
}

static void diagHexManual(int fd, const char *when) {
    uint8_t b[ICC_FAN_MANUAL_SIZE] = { 0 };
    int r = fan_ioctl_raw(fd, ICC_FAN_GET_MANUAL, b);
    char hex[3 * ICC_FAN_MANUAL_SIZE + 1];
    fan_hex(b, ICC_FAN_MANUAL_SIZE, hex, sizeof(hex));
    DLOGF("GET manual (%s): ret=%d [%s]", when, r, hex);
}

static void diagListDev() {
    DIR *d = opendir("/dev");
    if (!d) { DLOGF("/dev: opendir falhou errno=%d", errno); return; }
    std::string acc;
    int total = 0;
    while (struct dirent *e = readdir(d)) {
        std::string n = e->d_name;
        total++;
        if (n.find("icc") != std::string::npos || n.find("fan") != std::string::npos ||
            n.find("therm") != std::string::npos || n.find("temp") != std::string::npos) {
            if (acc.size() > 150) { DLOGF("/dev: %s", acc.c_str()); acc.clear(); }
            acc += n + " ";
        }
    }
    closedir(d);
    DLOGF("/dev (%d itens), relacionados: %s", total, acc.empty() ? "(nenhum)" : acc.c_str());
}

// Sondagem (passo opcional): so LEITURA. Os resultados vao para o fan_diag.txt.
static void diagProbe(int savedThreshold) {
    DLOGF("-- sondagem: sysctl --");
    const char *names[] = { "hw.fan", "hw.fan_speed", "hw.fanspeed", "dev.icc.0.fan", "dev.icc_fan.0.rpm",
                            "hw.sensors", "hw.acpi.thermal.tz0.temperature", "dev.cpu.0.temperature",
                            "machdep.fan", "machdep.cpu_temperature", "hw.thermal", "kern.sdk_version" };
    for (const char *n : names) {
        uint8_t buf[64];
        memset(buf, 0, sizeof(buf));
        size_t len = sizeof(buf);
        int r = sysctlbyname(n, buf, &len, nullptr, 0);
        if (r == 0) {
            char hex[3 * 16 + 1];
            fan_hex(buf, len < 16 ? (int)len : 16, hex, sizeof(hex));
            int iv;
            memcpy(&iv, buf, sizeof(iv));
            DLOGF("sysctl %s: OK len=%u [%s] int=%d", n, (unsigned)len, hex, iv);
        } else {
            DLOGF("sysctl %s: ret=%d errno=%d", n, r, errno);
        }
    }
    int fd = fan_open();
    if (fd < 0) { DLOGF("sondagem: open /dev/icc_fan falhou errno=%d", errno); return; }
    DLOGF("-- sondagem: ioctl de leitura (IOC_OUT) 0x40xx8Fnn --");
    const unsigned sizes[] = { 0x06, 0x08, 0x10, 0x1C };
    int ok = 0, tried = 0;
    for (unsigned sz : sizes) {
        for (unsigned n = 0; n < 0x20; n++) {
            unsigned long cmd = 0x40000000ul | ((unsigned long)sz << 16) | 0x8F00ul | n;
            uint8_t buf[64];
            memset(buf, 0, sizeof(buf));
            int r = fan_ioctl_raw(fd, cmd, buf);
            tried++;
            if (r == 0) {
                ok++;
                char hex[3 * 0x1C + 1];
                fan_hex(buf, (int)sz, hex, sizeof(hex));
                DLOGF("ioctl 0x%08lx: OK [%s]", cmd, hex);
            } else if (-r != EINVAL && -r != ENOTTY) {
                DLOGF("ioctl 0x%08lx: errno=%d", cmd, -r);   // erro diferente do comum: interessante
            }
        }
    }
    DLOGF("sondagem: %d comandos testados, %d responderam OK", tried, ok);
    diagHexManual(fd, "depois da sondagem");
    fan_set_threshold(fd, savedThreshold, DLOGF);   // por garantia
    close(fd);
}

// Executa a acao do passo atual.
static void diagRunStep(DiagState &ds) {
    const DiagStep &s = DIAG[ds.step];
    DLOGF("== passo %d/%d: %s (APU %d C)", ds.step + 1, DIAG_N, s.title, currentTemp());
    int fd = fan_open();
    if (fd < 0) { DLOGF("open /dev/icc_fan falhou errno=%d", errno); return; }
    if (s.kind == D_READ) {
        SwVersion v;
        getFirmware(v);
        DLOGF("%s | jailbreak=%d", systemInfo().c_str(), g_jailbroken);
        (void)v;
        diagListDev();
        diagHexParams(fd);
        diagHexManual(fd, "inicio");
        int t1 = currentTemp(); sceKernelUsleep(300000);
        int t2 = currentTemp(); sceKernelUsleep(300000);
        int t3 = currentTemp();
        DLOGF("temperatura: %d / %d / %d C", t1, t2, t3);
    } else if (s.kind == D_THRESH) {
        int c = s.arg > 0 ? s.arg : ds.savedThreshold;
        int r = fan_set_threshold(fd, c, DLOGF);
        DLOGF("limite %d C: set=%d", c, r);
    } else if (s.kind == D_RAW) {
        uint8_t b[ICC_FAN_MANUAL_SIZE];
        memcpy(b, s.raw, sizeof(b));
        char hex[3 * ICC_FAN_MANUAL_SIZE + 1];
        fan_hex(b, ICC_FAN_MANUAL_SIZE, hex, sizeof(hex));
        int r = fan_ioctl_raw(fd, ICC_FAN_SET_MANUAL, b);
        char hex2[3 * ICC_FAN_MANUAL_SIZE + 1];
        fan_hex(b, ICC_FAN_MANUAL_SIZE, hex2, sizeof(hex2));
        DLOGF("SET manual [%s]: ret=%d resposta=[%s]", hex, r, hex2);
        diagHexManual(fd, "logo depois");
    } else if (s.kind == D_PROBE) {
        DLOGF("(aguardando: X roda, Quadrado pula)");
    } else {   // D_END: restaura tudo
        fan_set_manual(fd, 0, DLOGF);
        fan_set_threshold(fd, ds.savedThreshold, DLOGF);
        diagHexManual(fd, "fim");
    }
    close(fd);
}

static void diagRestore(DiagState &ds, const char *why) {
    DLOGF("RESTAURANDO (%s): duty 0 + limite %d C", why, ds.savedThreshold);
    int fd = fan_open();
    if (fd >= 0) {
        fan_set_manual(fd, 0, DLOGF);
        fan_set_threshold(fd, ds.savedThreshold, DLOGF);
        close(fd);
    }
    ds.running = false;
}

// ---------------------------------------------------------------------------
// HISTORICO POR JOGO (tela 4): junta o log do plugin (sessoes e travamentos)
// com o fan_history.csv (temperaturas).
// ---------------------------------------------------------------------------
static std::vector<UiGameRow> g_games;
static std::vector<std::string> g_crashLines;   // detalhes de cada travamento (para o pacote de debug)
static int g_histSamples = 0;

static int gameIndex(const std::string &tag) {
    for (size_t i = 0; i < g_games.size(); i++) if (g_games[i].tag == tag) return (int)i;
    UiGameRow r;
    r.tag = tag; r.sessions = 0; r.crashes = 0; r.maxT = -1; r.avgT = -1; r.excluded = false;
    g_games.push_back(r);
    return (int)g_games.size() - 1;
}

static void loadGames(const fan_config &cfg) {
    g_games.clear();
    g_crashLines.clear();
    g_histSamples = 0;
    // 1) log do plugin: "[TAG] INICIO v1.40 2026-12-02 20:14:03 | ..." e "[TAG] FIM plugin_load ..."
    auto lines = readLines(PLUGIN_LOG);
    std::vector<std::string> openTag;      // jogos com INICIO sem FIM
    std::vector<std::string> openLast;     // ultima linha de cada um
    for (auto &l : lines) {
        if (l.size() < 3 || l[0] != '[') continue;
        size_t e = l.find(']');
        if (e == std::string::npos) continue;
        std::string tag = l.substr(1, e - 1);
        if (tag == "?" || tag.empty()) continue;
        int idx = -1;
        for (size_t i = 0; i < openTag.size(); i++) if (openTag[i] == tag) idx = (int)i;
        if (l.find("] INICIO ") != std::string::npos) {
            int gi = gameIndex(tag);
            if (idx >= 0) {   // o INICIO anterior nunca chegou ao FIM
                g_games[gi].crashes++;
                g_crashLines.push_back("[" + tag + "] parou em: " + openLast[idx]);
                openTag.erase(openTag.begin() + idx);
                openLast.erase(openLast.begin() + idx);
            }
            g_games[gi].sessions++;
            size_t v = l.find(" INICIO v");
            if (v != std::string::npos && l.size() >= v + 14 + 19) g_games[gi].last = l.substr(v + 14, 19);
            openTag.push_back(tag);
            openLast.push_back(l);
        } else if (l.find("FIM plugin_load") != std::string::npos) {
            if (idx >= 0) { openTag.erase(openTag.begin() + idx); openLast.erase(openLast.begin() + idx); }
        } else if (idx >= 0) {
            openLast[idx] = l;
        }
    }
    for (size_t i = 0; i < openTag.size(); i++) {
        g_games[gameIndex(openTag[i])].crashes++;
        g_crashLines.push_back("[" + openTag[i] + "] parou em: " + openLast[i]);
    }
    // 2) historico: data_hora,jogo,temp_c,ventoinha_pct,modo
    std::vector<long> sum;
    std::vector<int> cnt;
    auto hist = readLines(HIST_PATH);
    for (auto &l : hist) {
        char date[24], tag[24];
        int t = -1, pct = -1;
        if (sscanf(l.c_str(), "%23[^,],%23[^,],%d,%d", date, tag, &t, &pct) < 3 || t <= 0) continue;
        int gi = gameIndex(tag);
        if (sum.size() < g_games.size()) { sum.resize(g_games.size(), 0); cnt.resize(g_games.size(), 0); }
        sum[gi] += t;
        cnt[gi]++;
        if (t > g_games[gi].maxT) g_games[gi].maxT = t;
        if (std::string(date) > g_games[gi].last) g_games[gi].last = date;
        g_histSamples++;
    }
    for (size_t i = 0; i < g_games.size() && i < cnt.size(); i++)
        if (cnt[i] > 0) g_games[i].avgT = (int)(sum[i] / cnt[i]);
    // 3) excluidos (mesmo sem dados ainda)
    std::string ex = cfg.exclude;
    size_t p = 0;
    while (p < ex.size()) {
        size_t c = ex.find(',', p);
        std::string tag = ex.substr(p, c == std::string::npos ? std::string::npos : c - p);
        if (!tag.empty()) gameIndex(tag);
        if (c == std::string::npos) break;
        p = c + 1;
    }
    for (auto &g : g_games) g.excluded = fan_is_excluded(&cfg, g.tag.c_str()) != 0;
    // mais recente primeiro (a data "AAAA-MM-DD HH:MM:SS" ordena como texto)
    for (size_t i = 1; i < g_games.size(); i++)
        for (size_t j = i; j > 0 && g_games[j].last > g_games[j - 1].last; j--) std::swap(g_games[j], g_games[j - 1]);
    int crashes = 0;
    for (auto &g : g_games) crashes += g.crashes;
    LOGF("historico: %u jogos, %d amostras de temperatura, %d travamentos", (unsigned)g_games.size(), g_histSamples, crashes);
    for (auto &g : g_games)
        LOGF("  %s: sessoes=%d travou=%d max=%d media=%d ultima=%s%s", g.tag.c_str(), g.sessions, g.crashes, g.maxT,
             g.avgT, g.last.c_str(), g.excluded ? " EXCLUIDO" : "");
    for (auto &c : g_crashLines) LOGF("  travou: %s", c.c_str());
}

static int totalCrashes() {
    int n = 0;
    for (auto &g : g_games) n += g.crashes;
    return n;
}

// Grava so as opcoes/exclusoes no arquivo (sem mexer no modo/valores salvos).
static bool saveOptions(const fan_config &saved) {
    sceKernelMkdir(GOLDHEN_DIR, 0777);
    bool ok = fan_config_write(FAN_CONFIG_PATH, &saved) == 0;
    LOGF("opcoes salvas: verbose=%d notify=%d historico=%d excluidos=%s ok=%d", saved.verbose, saved.notify,
         saved.history, saved.exclude[0] ? saved.exclude : "-", ok);
    return ok;
}

// ---------------------------------------------------------------------------
// PACOTE DE DEBUG: junta tudo num arquivo so (pegar por FTP).
// ---------------------------------------------------------------------------
static void bundleFile(FILE *out, const char *title, const char *path, size_t tail) {
    auto lines = readLines(path);
    fprintf(out, "\n===== %s (%s, %u linhas%s) =====\n", title, path, (unsigned)lines.size(),
            lines.size() > tail ? ", so as ultimas" : "");
    size_t from = lines.size() > tail ? lines.size() - tail : 0;
    for (size_t i = from; i < lines.size(); i++) fprintf(out, "%s\n", lines[i].c_str());
}

static std::string makeDebugBundle(int apuTemp) {
    char when[32] = "sem_data", path[96];
    time_t now = time(NULL);
    struct tm *tmv = localtime(&now);
    if (tmv) strftime(when, sizeof(when), "%Y%m%d_%H%M%S", tmv);
    snprintf(path, sizeof(path), "/data/GoldHEN/fan_debug_%s.txt", when);
    FILE *out = fopen(path, "w");
    if (!out) { LOGF("pacote de debug: criar %s falhou errno=%d", path, errno); return ""; }
    SwVersion v;
    getFirmware(v);
    fprintf(out, "PS4 Fan Control v" APP_VERSION " - pacote de debug\n");
    fprintf(out, "%s\nfirmware: %s (0x%08x)\njailbreak: %d\nAPU agora: %d C\nplugin instalado: %d\n",
            systemInfo().c_str(), v.str, v.ver, g_jailbroken, apuTemp, fileExists(PRX_DEST));
    fprintf(out, "\n===== jogos (sessoes / travou / max / media / ultima) =====\n");
    for (auto &g : g_games)
        fprintf(out, "%s: %d / %d / %d / %d / %s%s\n", g.tag.c_str(), g.sessions, g.crashes, g.maxT, g.avgT,
                g.last.c_str(), g.excluded ? " EXCLUIDO" : "");
    fprintf(out, "\n===== travamentos (INICIO sem FIM) =====\n");
    for (auto &c : g_crashLines) fprintf(out, "%s\n", c.c_str());
    bundleFile(out, "configuracao", FAN_CONFIG_PATH, 50);
    bundleFile(out, "plugins.ini", PLUGINS_INI, 200);
    bundleFile(out, "diagnostico", DIAG_PATH, 400);
    bundleFile(out, "log do plugin", PLUGIN_LOG, 600);
    bundleFile(out, "historico de temperatura", HIST_PATH, 300);
    bundleFile(out, "faltas do plugin (emergencia)", STRIKES_PATH, 50);
    bundleFile(out, "explorador do sistema", EXPLORE_PATH, 2000);
    bundleFile(out, "backup: info", BACKUP_DIR "/info.txt", 10);
    fprintf(out, "\n===== log do app (esta sessao, %u linhas) =====\n", (unsigned)g_log.size());
    for (auto &l : g_log) fprintf(out, "%s\n", l.c_str());
    fclose(out);
    LOGF("pacote de debug gravado: %s", path);
    return path;
}

// ---------------------------------------------------------------------------
// BACKUP / RESTAURACAO (tela PLUGINS): copia fan_threshold.txt e plugins.ini
// para /data/GoldHEN/fan_backup/ (uma copia so; a nova substitui a anterior).
// ---------------------------------------------------------------------------
static std::string doBackup() {
    sceKernelMkdir(BACKUP_DIR, 0777);
    bool a = !fileExists(FAN_CONFIG_PATH) || copyFile(FAN_CONFIG_PATH, BACKUP_DIR "/fan_threshold.txt");
    bool b = !fileExists(PLUGINS_INI) || copyFile(PLUGINS_INI, BACKUP_DIR "/plugins.ini");
    char when[32] = "?";
    time_t now = time(NULL);
    struct tm *tmv = localtime(&now);
    if (tmv) strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", tmv);
    FILE *f = fopen(BACKUP_DIR "/info.txt", "w");
    if (f) {
        fprintf(f, "backup feito em %s\nconfig=%d plugins.ini=%d\n%s\n", when, fileExists(FAN_CONFIG_PATH),
                fileExists(PLUGINS_INI), systemInfo().c_str());
        fclose(f);
    }
    LOGF("backup em %s: config=%d plugins.ini=%d", BACKUP_DIR, a, b);
    if (!a || !b || !f) return "ERRO: backup incompleto. Veja o log.";
    return std::string("OK! Backup feito em ") + when + " (" BACKUP_DIR ").";
}

static std::string backupDate() {
    auto l = readLines(BACKUP_DIR "/info.txt");
    if (l.empty()) return "";
    std::string s = l[0];
    const char *pre = "backup feito em ";
    return s.compare(0, strlen(pre), pre) == 0 ? s.substr(strlen(pre)) : s;
}

static std::string doRestore() {
    std::string when = backupDate();
    if (when.empty()) return "ERRO: nenhum backup encontrado (faca um com R1).";
    backupIniOnce();   // guarda o plugins.ini atual em .bak antes de sobrescrever
    bool a = !fileExists(BACKUP_DIR "/fan_threshold.txt") || copyFile(BACKUP_DIR "/fan_threshold.txt", FAN_CONFIG_PATH);
    bool b = !fileExists(BACKUP_DIR "/plugins.ini") || copyFile(BACKUP_DIR "/plugins.ini", PLUGINS_INI);
    LOGF("restauracao do backup de %s: config=%d plugins.ini=%d", when.c_str(), a, b);
    if (!a || !b) return "ERRO: restauracao incompleta. Veja o log.";
    return "OK! Restaurado o backup de " + when + ". Aperte X na tela VENTOINHA para aplicar agora.";
}

// ---------------------------------------------------------------------------
// EXPLORADOR (roda toda vez que o app abre): grava /data/GoldHEN/fan_explore.txt
// com tudo que o app consegue LER do sistema. Nao altera nada. Objetivo: entender
// o que o PS4 deixa acessar (sysctl, /dev, pastas, registros da ventoinha...).
// De proposito NAO le identificadores unicos (IDPS, PSID, serial, MAC), para o
// arquivo poder ser compartilhado.
// ---------------------------------------------------------------------------
static FILE *g_ex = nullptr;

static void XLOGF(const char *fmt, ...) {
    char buf[512];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (g_ex) fprintf(g_ex, "%s\n", buf);
}

// sysctl: tenta como texto e como numero
static void exSysctl(const char *name) {
    uint8_t buf[256];
    memset(buf, 0, sizeof(buf));
    size_t len = sizeof(buf) - 1;
    if (sysctlbyname(name, buf, &len, nullptr, 0) != 0) { XLOGF("sysctl %-32s ERRO errno=%d", name, errno); return; }
    bool text = len > 1;
    for (size_t i = 0; i + 1 < len && text; i++)
        if (buf[i] && (buf[i] < 32 || buf[i] > 126) && buf[i] != '\n') text = false;
    if (text && len > 8) { buf[len] = 0; XLOGF("sysctl %-32s \"%s\"", name, (char *)buf); return; }
    long long v = 0;
    memcpy(&v, buf, len < sizeof(v) ? len : sizeof(v));
    char hex[3 * 32 + 1];
    fan_hex(buf, len < 32 ? (int)len : 32, hex, sizeof(hex));
    XLOGF("sysctl %-32s len=%u int=%lld [%s]", name, (unsigned)len, v, hex);
}

// lista uma pasta (nome, tipo, tamanho); max = limite de itens no arquivo
static void exDir(const char *path, int max) {
    DIR *d = opendir(path);
    if (!d) { XLOGF("dir %s: ERRO errno=%d", path, errno); return; }
    int n = 0, shown = 0;
    std::string line;
    while (struct dirent *e = readdir(d)) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        n++;
        if (shown >= max) continue;
        shown++;
        std::string full = std::string(path) + "/" + e->d_name;
        struct stat st;
        char item[160];
        if (stat(full.c_str(), &st) == 0)
            snprintf(item, sizeof(item), "%s%s(%lld)", e->d_name, S_ISDIR(st.st_mode) ? "/" : "", (long long)st.st_size);
        else
            snprintf(item, sizeof(item), "%s(?)", e->d_name);
        if (line.size() + strlen(item) > 400) { XLOGF("  %s", line.c_str()); line.clear(); }
        line += std::string(item) + " ";
    }
    closedir(d);
    if (!line.empty()) XLOGF("  %s", line.c_str());
    XLOGF("dir %s: %d itens%s", path, n, n > shown ? " (lista cortada)" : "");
}

// tenta ABRIR (sem ioctl) e fecha: diz o que o app consegue acessar em /dev
static void exOpenDev(const char *name) {
    std::string p = std::string("/dev/") + name;
    int fd = open(p.c_str(), O_RDONLY, 0);
    int e = fd < 0 ? errno : 0;
    struct stat st;
    int sr = fd >= 0 ? fstat(fd, &st) : -1;
    XLOGF("open %-24s fd=%d errno=%d %s", p.c_str(), fd, e,
          sr == 0 ? (S_ISCHR(st.st_mode) ? "(dispositivo de caractere)" : "(outro tipo)") : "");
    if (fd >= 0) close(fd);
}

static void exploreSystem(const fan_config &cfg) {
    g_ex = fopen(EXPLORE_PATH, "w");
    if (!g_ex) { LOGF("explorador: criar %s falhou errno=%d", EXPLORE_PATH, errno); return; }
    double t0 = sceKernelGetProcessTime() / 1000000.0;
    char when[32] = "?";
    time_t now = time(NULL);
    struct tm *tmv = localtime(&now);
    if (tmv) strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", tmv);
    XLOGF("===== PS4 Fan Control - explorador do sistema (%s) =====", when);
    XLOGF("%s", systemInfo().c_str());
    XLOGF("jailbreak=%d uid=%d gid=%d", g_jailbroken, (int)getuid(), (int)getgid());

    XLOGF("\n----- kernel / CPU -----");
    XLOGF("sceKernelIsNeoMode=%d", sceKernelIsNeoMode());
    XLOGF("sceKernelGetCpuFrequency=%llu Hz", (unsigned long long)sceKernelGetCpuFrequency());
    XLOGF("sceKernelGetTscFrequency=%llu Hz", (unsigned long long)sceKernelGetTscFrequency());
    XLOGF("sceKernelGetProcessTime=%llu us", (unsigned long long)sceKernelGetProcessTime());
    const char *sys[] = {
        "kern.ostype", "kern.osrelease", "kern.osrevision", "kern.version", "kern.boottime", "kern.sdk_version",
        "kern.cpumode", "kern.maxproc", "kern.maxfiles", "kern.openfiles", "kern.hz", "kern.securelevel",
        "hw.machine", "hw.model", "hw.ncpu", "hw.byteorder", "hw.physmem", "hw.usermem", "hw.realmem",
        "hw.pagesize", "hw.floatingpoint", "hw.machine_arch", "machdep.tsc_freq", "machdep.cpu_mode",
        "vm.stats.vm.v_free_count", "vm.stats.vm.v_page_count", "vm.swap_total", "vfs.numvnodes",
        "dev.icc.0.%desc", "dev.icc_fan.0.%desc", "hw.acpi.thermal.tz0.temperature", "dev.cpu.0.freq",
        "dev.cpu.0.temperature", "hw.sensors", "machdep.fan", "hw.fan" };
    for (const char *n : sys) exSysctl(n);

    XLOGF("\n----- temperatura: 10 leituras (tempo de cada chamada) -----");
    std::string ts;
    for (int i = 0; i < 10; i++) {
        uint64_t a = sceKernelGetProcessTime();
        int t = currentTemp();
        uint64_t b = sceKernelGetProcessTime();
        char x[32];
        snprintf(x, sizeof(x), "%dC/%lluus ", t, (unsigned long long)(b - a));
        ts += x;
        sceKernelUsleep(100000);
    }
    XLOGF("%s", ts.c_str());

    XLOGF("\n----- /dev/icc_fan: registros (so leitura) -----");
    int fd = fan_open();
    if (fd < 0) {
        XLOGF("open /dev/icc_fan falhou errno=%d", errno);
    } else {
        struct stat st;
        if (fstat(fd, &st) == 0) XLOGF("fstat: modo=0%o rdev=0x%llx", (unsigned)st.st_mode, (unsigned long long)st.st_rdev);
        for (int prof = 0; prof < 8; prof++) {
            uint8_t b[ICC_FAN_PARAMS_SIZE];
            memset(b, 0, sizeof(b));
            b[2] = (uint8_t)prof;
            int r = fan_ioctl_raw(fd, ICC_FAN_GET_PARAMS, b);
            char hex[3 * ICC_FAN_PARAMS_SIZE + 1];
            fan_hex(b, ICC_FAN_PARAMS_SIZE, hex, sizeof(hex));
            XLOGF("GET params b2=%d ret=%d [%s]", prof, r, hex);
        }
        // byte a byte do perfil 0 (para comparar entre aberturas do app)
        uint8_t b[ICC_FAN_PARAMS_SIZE];
        if (fan_get_params(fd, b) == 0)
            for (int i = 0; i < ICC_FAN_PARAMS_SIZE; i += 7)
                XLOGF("  params[%2d..%2d] = %3d %3d %3d %3d %3d %3d %3d", i, i + 6, b[i], b[i + 1], b[i + 2], b[i + 3],
                      b[i + 4], b[i + 5], b[i + 6]);
        uint8_t m[ICC_FAN_MANUAL_SIZE] = { 0 };
        int r = fan_ioctl_raw(fd, ICC_FAN_GET_MANUAL, m);
        char hex[3 * ICC_FAN_MANUAL_SIZE + 1];
        fan_hex(m, ICC_FAN_MANUAL_SIZE, hex, sizeof(hex));
        XLOGF("GET manual ret=%d [%s]", r, hex);
        close(fd);
    }

    XLOGF("\n----- /dev: o que existe e o que abre (sem ioctl) -----");
    exDir("/dev", 400);
    const char *devs[] = { "icc_fan", "icc_power", "icc_thermal", "icc_configuration", "icc_device_power",
                           "icc_indicator", "icc_nvs", "icc_sc_configuration", "icc_led", "icc_buzzer",
                           "sbl_srv", "notification0", "dipsw", "console", "klog" };
    for (const char *d : devs) exOpenDev(d);

    XLOGF("\n----- pastas -----");
    exDir("/data/GoldHEN", 200);
    exDir("/data/GoldHEN/plugins", 200);
    exDir("/data", 200);
    exDir("/mnt", 100);
    exDir("/mnt/usb0", 50);
    exDir("/user/app", 300);
    exDir("/system/common/lib", 50);
    exDir("/app0", 50);

    XLOGF("\n----- configuracao atual -----");
    char cbuf[600];
    fan_config_format(&cfg, cbuf, sizeof(cbuf));
    XLOGF("%s", cbuf);

    double t1 = sceKernelGetProcessTime() / 1000000.0;
    XLOGF("===== fim (%.2f s) =====", t1 - t0);
    fclose(g_ex);
    g_ex = nullptr;
    LOGF("explorador: %s gravado (%.2f s)", EXPLORE_PATH, t1 - t0);
}

// ---------------------------------------------------------------------------
// PERFIS (botao OPTIONS na tela VENTOINHA): so preenche os valores; o modo
// continua o escolhido e e preciso apertar X para salvar.
// ---------------------------------------------------------------------------
struct Profile { const char *name; int threshold, duty, curve[FAN_CURVE_N]; };
static const Profile PROFILES[] = {
    { "Silencioso",  75, 40, { 30, 30, 40, 60, 85 } },
    { "Equilibrado", 65, 50, { 30, 40, 55, 75, 95 } },
    { "Desempenho",  60, 70, { 40, 55, 70, 90, 100 } },
};
static const int PROFILE_N = sizeof(PROFILES) / sizeof(PROFILES[0]);

// ---------------------------------------------------------------------------
// CONTROLE: "segurar para repetir" medido em TEMPO.
// ---------------------------------------------------------------------------
struct HoldRepeat {
    bool held = false;
    double start = 0, next = 0;
};

static bool holdRepeat(HoldRepeat &r, bool down, double now) {
    if (!down) { r.held = false; return false; }
    if (!r.held) { r.held = true; r.start = now; r.next = now + 0.35; return true; }
    if (now >= r.next) { r.next = now + (now - r.start > 1.5 ? 0.04 : 0.09); return true; }
    return false;
}

static double nowSec() { return sceKernelGetProcessTime() / 1000000.0; }

static StatusKind statusKindOf(const std::string &s) {
    if (s.compare(0, 2, "OK") == 0) return STATUS_OK;
    if (s.compare(0, 4, "ERRO") == 0) return STATUS_ERROR;
    if (s.compare(0, 5, "Aviso") == 0 || s.find("aviso") != std::string::npos) return STATUS_WARN;
    return STATUS_INFO;
}

// As opcoes (verbose/notify/history/exclude) sao gravadas na hora; a tela tem que acompanhar.
static void copyOptions(fan_config &dst, const fan_config &src) {
    dst.verbose = src.verbose;
    dst.notify = src.notify;
    dst.history = src.history;
    memcpy(dst.exclude, src.exclude, sizeof(dst.exclude));
}

static bool sameCurve(const fan_config &a, const fan_config &b) {
    return memcmp(a.curve, b.curve, sizeof(a.curve)) == 0;
}

// ---------------------------------------------------------------------------
// MAIN
// ---------------------------------------------------------------------------
int main() {
    setvbuf(stdout, NULL, _IONBF, 0);

    auto scene = new Scene2D(1920, 1080);
    if (!scene->Init()) for (;;);
    UiFonts fonts;
    if (!loadUiFonts(scene, FONT_PATH, fonts)) for (;;);

    OrbisUserServiceInitializeParams up;
    up.priority = ORBIS_KERNEL_PRIO_FIFO_LOWEST;
    sceUserServiceInitialize(&up);
    int userId = 0;
    sceUserServiceGetInitialUser(&userId);
    scePadInit();
    int pad = scePadOpen(userId, 0, 0, NULL);

    LOGF("PS4 Fan Control " APP_VERSION " iniciado. pad=%d userId=%d", pad, userId);
    loadFile(PRX_SRC, g_prx);   // antes do jailbreak (ver g_prx)
    resolveTemp();              // idem
    jailbreak();
    logSystemInfo();

    fan_config saved;
    fan_config_read(FAN_CONFIG_PATH, &saved);
    fan_config cur = saved;
    bool installed = fileExists(PRX_DEST);
    LOGF("estado: limite=%d modo=%s duty=%d curva=%d,%d,%d,%d,%d prx=%d ini=%d icc_fan=%d", saved.threshold,
         fan_mode_name(saved.mode), saved.duty, saved.curve[0], saved.curve[1], saved.curve[2], saved.curve[3],
         saved.curve[4], installed, fileExists(PLUGINS_INI), fileExists("/dev/icc_fan"));
    std::string plugWarn = checkPluginLog();
    loadPluginList();
    loadGames(saved);
    exploreSystem(saved);   // so leitura: grava fan_explore.txt
    LOGF("opcoes: verbose=%d notify=%d historico=%d excluidos=%s", saved.verbose, saved.notify, saved.history,
         saved.exclude[0] ? saved.exclude : "-");

    std::string status = installed ? "Plugin ja instalado. L1/R1 troca o modo; X salva e aplica."
                                   : "Plugin ainda nao instalado. Escolha o modo e o valor e aperte X.";
    if (!plugWarn.empty()) status = plugWarn;
    else if (totalCrashes() > 0) {
        char b[160];
        snprintf(b, sizeof(b), "Aviso: o plugin parou no meio %d vez(es). Veja a tela HISTORICO (L2/R2).", totalCrashes());
        status = b;
    }
    if (!g_jailbroken) status += " (aviso: GoldHEN SDK nao respondeu)";
    if (g_prx.empty()) status += " (aviso: plugin nao encontrado no pkg)";

    UiState ui{};   // {} = zera todos os campos (C++ nao zera sozinho)
    ui.screen = SCREEN_FAN;
    ui.minT = FAN_TEMP_MIN;
    ui.maxT = FAN_TEMP_MAX;
    ui.warnBelow = 60;
    ui.dutyMin = FAN_DUTY_MIN;
    ui.dutyMax = FAN_DUTY_MAX;
    ui.hotC = FAN_HOT_C;
    ui.curveTemps = FAN_CURVE_TEMPS;
    ui.curveSel = 2;
    ui.showLog = !g_jailbroken || g_prx.empty() || !plugWarn.empty();
    ui.logPath = LOG_PATH;
    ui.log = &g_log;
    ui.version = "v" APP_VERSION;
    ui.plugins = &g_plugins;
    ui.pluginSel = 0;
    ui.diagLog = &g_diag;
    ui.diagSteps = DIAG_N;
    ui.games = &g_games;
    ui.gameSel = 0;
    int profileIdx = -1;         // perfil carregado por ultimo (OPTIONS)
    double restoreArmed = -10;   // L1 na tela PLUGINS: 1o toque arma, 2o (em 3 s) restaura
    double nextVerbose = 0;      // log detalhado do app: temperatura a cada 10 s

    DiagState ds;
    uint32_t prev = 0;
    HoldRepeat repLeft, repRight, repUp, repDown;
    float stickAcc = 0;
    double last = nowSec(), lastChange = -10, nextTempRead = 0;
    int apuTemp = -1;
    bool manualActive = false;   // o app aplicou fixo/curva nesta sessao
    int appliedPct = -1;         // % enviada por ultimo (fixo/curva)
    bool hot = false;            // protecao de temperatura forcando 100%
    unsigned uiVersion = 0;      // muda quando algo na tela muda
    std::string lastSig;

    for (;;) {
        double now = nowSec();
        double dt = now - last;
        last = now;
        if (dt > 0.1) dt = 0.1;

        // (a) LER O CONTROLE
        OrbisPadData pd;
        memset(&pd, 0, sizeof(pd));
        bool padOk = pad >= 0 && scePadReadState(pad, &pd) == 0 && (pd.leftStick.x | pd.leftStick.y) != 0;
        uint32_t held = padOk ? pd.buttons : 0;
        uint32_t pressed = held & ~prev;
        prev = held;
        if (pressed) uiVersion++;

        bool rRight = holdRepeat(repRight, held & ORBIS_PAD_BUTTON_RIGHT, now);
        bool rLeft  = holdRepeat(repLeft,  held & ORBIS_PAD_BUTTON_LEFT,  now);
        bool rUp    = holdRepeat(repUp,    held & ORBIS_PAD_BUTTON_UP,    now);
        bool rDown  = holdRepeat(repDown,  held & ORBIS_PAD_BUTTON_DOWN,  now);
        if (rRight || rLeft || rUp || rDown) uiVersion++;

        // (b) TROCAR DE TELA (L2/R2) - bloqueado durante o diagnostico
        if (!ds.running && (pressed & (ORBIS_PAD_BUTTON_L2 | ORBIS_PAD_BUTTON_R2))) {
            int d = (pressed & ORBIS_PAD_BUTTON_R2) ? 1 : -1;
            ui.screen = (ui.screen + d + SCREEN_COUNT) % SCREEN_COUNT;
            if (ui.screen == SCREEN_PLUGINS) loadPluginList();
            if (ui.screen == SCREEN_HISTORY) loadGames(saved);
            pressed &= ~(ORBIS_PAD_BUTTON_CROSS | ORBIS_PAD_BUTTON_CIRCLE);
        }

        // (c) ATUALIZAR O ESTADO, por tela
        if (ui.screen == SCREEN_FAN) {
            if (pressed & ORBIS_PAD_BUTTON_L1) cur.mode = cur.mode > 0 ? cur.mode - 1 : 0;
            if (pressed & ORBIS_PAD_BUTTON_R1) cur.mode = cur.mode < FAN_MODE_CURVE ? cur.mode + 1 : FAN_MODE_CURVE;
            if (pressed & (ORBIS_PAD_BUTTON_L1 | ORBIS_PAD_BUTTON_R1)) stickAcc = 0;

            if (cur.mode == FAN_MODE_CURVE) {
                if (rRight && ui.curveSel < FAN_CURVE_N - 1) ui.curveSel++;
                if (rLeft && ui.curveSel > 0) ui.curveSel--;
                if (rUp) { adjustCurve(cur.curve, ui.curveSel, 5); lastChange = now; }
                if (rDown) { adjustCurve(cur.curve, ui.curveSel, -5); lastChange = now; }
            } else {
                int *value = cur.mode == FAN_MODE_FIXED ? &cur.duty : &cur.threshold;
                int lo = cur.mode == FAN_MODE_FIXED ? FAN_DUTY_MIN : FAN_TEMP_MIN;
                int hi = cur.mode == FAN_MODE_FIXED ? FAN_DUTY_MAX : FAN_TEMP_MAX;
                int before = *value;
                if (rRight) *value += 1;
                if (rLeft)  *value -= 1;
                if (rUp)    *value += 5;
                if (rDown)  *value -= 5;
                // analogico esquerdo: quanto mais inclinado, mais rapido
                int sx = padOk ? (int)pd.leftStick.x - 128 : 0;
                const int DEAD = 30;
                if (sx > DEAD || sx < -DEAD) {
                    float k = ((sx > 0 ? sx : -sx) - DEAD) / (127.f - DEAD);
                    if (k > 1) k = 1;
                    float speed = (4 + 26 * k * k) * (cur.mode == FAN_MODE_FIXED ? 2 : 1);
                    stickAcc += (sx > 0 ? speed : -speed) * (float)dt;
                    while (stickAcc >= 1)  { (*value)++; stickAcc -= 1; }
                    while (stickAcc <= -1) { (*value)--; stickAcc += 1; }
                } else {
                    stickAcc = 0;
                }
                *value = fan_clamp(*value, lo, hi);
                if (*value != before) { lastChange = now; uiVersion++; }
            }

            if (pressed & ORBIS_PAD_BUTTON_OPTIONS) {
                profileIdx = (profileIdx + 1) % PROFILE_N;
                const Profile &pf = PROFILES[profileIdx];
                cur.threshold = pf.threshold;
                cur.duty = pf.duty;
                memcpy(cur.curve, pf.curve, sizeof(cur.curve));
                lastChange = now;
                char b[160];
                snprintf(b, sizeof(b), "Perfil %s: limite %d C, fixo %d%%, curva ajustada. Aperte X para salvar.",
                         pf.name, pf.threshold, pf.duty);
                status = b;
                LOGF("perfil %s carregado na tela (nao salvo)", pf.name);
            }
            if (pressed & ORBIS_PAD_BUTTON_CROSS) {
                bool wrote = false;
                status = doInstall(cur, saved.mode != FAN_MODE_AUTO || manualActive, wrote, appliedPct);
                if (wrote) saved = cur;
                manualActive = appliedPct >= 0;
                hot = false;
                installed = fileExists(PRX_DEST);
                if (statusKindOf(status) == STATUS_ERROR) ui.showLog = true;
            }
            if (pressed & ORBIS_PAD_BUTTON_SQUARE) {
                status = doUninstall(saved.mode != FAN_MODE_AUTO || manualActive);
                fan_config keep = saved;
                fan_config_defaults(&saved);
                copyOptions(saved, keep);   // opcoes e exclusoes continuam valendo
                cur.mode = FAN_MODE_AUTO;
                manualActive = hot = false;
                appliedPct = -1;
                installed = false;
            }
            if (pressed & ORBIS_PAD_BUTTON_TRIANGLE) ui.showLog = !ui.showLog;
            if (pressed & ORBIS_PAD_BUTTON_CIRCLE) {
                unjailbreak();
                sceSystemServiceLoadExec("exit", NULL);
            }
        } else if (ui.screen == SCREEN_PLUGINS) {
            int n = (int)g_plugins.size();
            if (rDown && ui.pluginSel < n - 1) ui.pluginSel++;
            if (rUp && ui.pluginSel > 0) ui.pluginSel--;
            if (pressed & ORBIS_PAD_BUTTON_CROSS) {
                status = togglePlugin(ui.pluginSel);
                installed = fileExists(PRX_DEST);
            }
            if (pressed & ORBIS_PAD_BUTTON_SQUARE) {
                loadPluginList();
                status = "Lista recarregada do plugins.ini.";
            }
            if (pressed & ORBIS_PAD_BUTTON_R1) status = doBackup();
            if (pressed & ORBIS_PAD_BUTTON_L1) {
                if (now - restoreArmed > 3.0) {
                    restoreArmed = now;
                    std::string when = backupDate();
                    status = when.empty() ? "Nenhum backup ainda. Use R1 para fazer um."
                                          : "Aviso: aperte L1 de novo em 3 s para restaurar o backup de " + when + ".";
                } else {
                    restoreArmed = -10;
                    status = doRestore();
                    if (statusKindOf(status) == STATUS_OK) {
                        fan_config_read(FAN_CONFIG_PATH, &saved);
                        cur = saved;
                        loadPluginList();
                        installed = fileExists(PRX_DEST);
                    }
                }
            }
            if (ui.pluginSel >= (int)g_plugins.size()) ui.pluginSel = g_plugins.empty() ? 0 : (int)g_plugins.size() - 1;
            if (pressed & ORBIS_PAD_BUTTON_TRIANGLE) ui.showLog = !ui.showLog;
            if (pressed & ORBIS_PAD_BUTTON_CIRCLE) ui.screen = SCREEN_FAN;
        } else if (ui.screen == SCREEN_HISTORY) {
            int n = (int)g_games.size();
            if (rDown && ui.gameSel < n - 1) ui.gameSel++;
            if (rUp && ui.gameSel > 0) ui.gameSel--;
            if ((pressed & ORBIS_PAD_BUTTON_CROSS) && ui.gameSel < n) {
                std::string tag = g_games[ui.gameSel].tag;
                int ex = fan_toggle_exclude(&saved, tag.c_str());
                copyOptions(cur, saved);
                bool ok = saveOptions(saved);
                loadGames(saved);
                for (int i = 0; i < (int)g_games.size(); i++) if (g_games[i].tag == tag) ui.gameSel = i;
                status = !ok ? "ERRO: nao consegui gravar o fan_threshold.txt"
                       : ex ? "OK! " + tag + " excluido: o plugin nao faz nada nesse jogo."
                            : "OK! " + tag + " incluido de novo.";
            }
            if (pressed & ORBIS_PAD_BUTTON_SQUARE) {
                loadGames(saved);
                std::string path = makeDebugBundle(apuTemp);
                status = path.empty() ? "ERRO: nao consegui gravar o pacote de debug"
                                      : "OK! Pacote de debug: " + path;
            }
            if (pressed & ORBIS_PAD_BUTTON_TRIANGLE) {
                loadGames(saved);
                status = "Historico recarregado.";
            }
            if (ui.gameSel >= (int)g_games.size()) ui.gameSel = g_games.empty() ? 0 : (int)g_games.size() - 1;
            if (pressed & ORBIS_PAD_BUTTON_CIRCLE) ui.screen = SCREEN_FAN;
        } else {   // DIAGNOSTICO
            const char *answer = nullptr;
            if (!ds.running) {
                if (pressed & ORBIS_PAD_BUTTON_CROSS) {
                    // comeca do zero: apaga o arquivo antigo e pausa o fixo/curva do app
                    FILE *f = fopen(DIAG_PATH, "w");
                    if (f) fclose(f);
                    g_diag.clear();
                    ds.running = true;
                    ds.step = 0;
                    ds.savedThreshold = saved.threshold;
                    manualActive = hot = false;
                    appliedPct = -1;
                    diagRunStep(ds);
                    status = "Diagnostico em andamento. Fique perto do PS4 para ouvir a ventoinha.";
                } else if (pressed & ORBIS_PAD_BUTTON_CIRCLE) {
                    ui.screen = SCREEN_FAN;
                } else if (pressed & (ORBIS_PAD_BUTTON_SQUARE | ORBIS_PAD_BUTTON_TRIANGLE | ORBIS_PAD_BUTTON_L1 |
                                      ORBIS_PAD_BUTTON_R1)) {
                    if (pressed & ORBIS_PAD_BUTTON_R1) saved.enabled = !saved.enabled;
                    if (pressed & ORBIS_PAD_BUTTON_SQUARE) saved.notify = !saved.notify;
                    if (pressed & ORBIS_PAD_BUTTON_TRIANGLE) saved.verbose = !saved.verbose;
                    if (pressed & ORBIS_PAD_BUTTON_L1) saved.history = !saved.history;
                    copyOptions(cur, saved);
                    status = saveOptions(saved) ? "OK! Opcoes gravadas. Valem no proximo jogo aberto."
                                                : "ERRO: nao consegui gravar o fan_threshold.txt";
                }
            } else {
                bool hasPrompt = DIAG[ds.step].prompt != nullptr;
                if (pressed & ORBIS_PAD_BUTTON_CIRCLE) {
                    diagRestore(ds, "cancelado pelo usuario");
                    ds.step = -1;
                    status = "Diagnostico cancelado. Ventoinha restaurada (limite salvo + automatico).";
                } else if (hasPrompt && (pressed & ORBIS_PAD_BUTTON_CROSS)) answer = "MUDOU";
                else if (hasPrompt && (pressed & ORBIS_PAD_BUTTON_SQUARE)) answer = "NAO MUDOU";
                else if (hasPrompt && (pressed & ORBIS_PAD_BUTTON_TRIANGLE)) answer = "NAO SEI";
                else if (!hasPrompt && (pressed & ORBIS_PAD_BUTTON_CROSS)) answer = "-";
                if (answer && ds.running && DIAG[ds.step].kind == D_PROBE) {
                    if (pressed & ORBIS_PAD_BUTTON_CROSS) {
                        status = "Sondagem rodando...";
                        diagProbe(ds.savedThreshold);
                    } else {
                        DLOGF("sondagem pulada pelo usuario");
                    }
                    ds.step++;
                    diagRunStep(ds);
                    DLOGF("== diagnostico concluido ==");
                    answer = nullptr;
                }
                if (answer && ds.running) {
                    if (hasPrompt) {
                        DLOGF("resposta: %s (APU %d C)", answer, currentTemp());
                        int fd = fan_open();
                        if (fd >= 0) { diagHexManual(fd, "na resposta"); close(fd); }
                    }
                    if (DIAG[ds.step].kind == D_END) {
                        ds.running = false;
                        status = "OK! Diagnostico concluido. Mande o fan_diag.txt (pasta /data/GoldHEN).";
                    } else {
                        ds.step++;
                        diagRunStep(ds);
                        if (DIAG[ds.step].kind == D_END) DLOGF("== diagnostico concluido ==");
                    }
                }
            }
        }

        // Le a temperatura 1x por segundo.
        if (now >= nextTempRead) {
            int t = currentTemp();
            if (t != apuTemp) uiVersion++;
            apuTemp = t;
            nextTempRead = now + 1.0;

            if (saved.verbose && now >= nextVerbose) {
                nextVerbose = now + 10.0;
                LOGF("verbose: APU=%d C manualActive=%d pedido=%d%% hot=%d", apuTemp, manualActive, appliedPct, hot);
            }
            // Protecao do diagnostico: APU quente -> aborta e restaura.
            if (ds.running && apuTemp >= FAN_HOT_C) {
                diagRestore(ds, "APU quente");
                ds.step = -1;
                status = "Aviso: APU chegou a 80 C, diagnostico interrompido e ventoinha restaurada.";
            }
            // Fixo/curva enquanto o app esta aberto (no jogo, quem faz isso e o plugin).
            if (manualActive && !ds.running) {
                if (!hot && apuTemp >= FAN_HOT_C) { hot = true; LOGF("protecao: APU %d C -> 100%%", apuTemp); }
                else if (hot && apuTemp > 0 && apuTemp <= FAN_COOL_C) { hot = false; LOGF("protecao: APU %d C -> fim", apuTemp); }
                int want = hot ? 100 : saved.mode == FAN_MODE_CURVE ? fan_curve_pct(saved.curve, apuTemp) : saved.duty;
                int diff = want > appliedPct ? want - appliedPct : appliedPct - want;
                if (diff > 0 && (saved.mode != FAN_MODE_CURVE || diff >= 3 || hot || want == 100)) {
                    LOGF("app: temp=%d C -> %d%%", apuTemp, want);
                    if (setManualNow(want)) appliedPct = want;
                }
            }
        }

        // (d) MONTAR O "STATE" DA TELA
        ui.mode = cur.mode;
        ui.unsaved = cur.mode != saved.mode || cur.threshold != saved.threshold ||
                     (cur.mode == FAN_MODE_FIXED && cur.duty != saved.duty) ||
                     (cur.mode == FAN_MODE_CURVE && !sameCurve(cur, saved));
        ui.target = cur.threshold;
        ui.duty = cur.duty;
        memcpy(ui.curve, cur.curve, sizeof(ui.curve));
        ui.fixedPct = manualActive ? appliedPct : -1;
        ui.hotProtect = hot;
        ui.apuTemp = apuTemp;
        ui.fanPct = estimateFanPct(apuTemp, saved.threshold);
        ui.installed = installed;
        ui.paused = !saved.enabled;
        bool sliderActive = now - lastChange < 0.6;
        if (sliderActive != ui.sliderActive) uiVersion++;
        ui.sliderActive = sliderActive;
        ui.status = status;
        ui.statusKind = statusKindOf(status);
        ui.logFileOk = g_logFileOk == 1;
        ui.diagRunning = ds.running;
        {
            char b[160];
            snprintf(b, sizeof(b), "%d amostras em fan_history.csv (historico %s). Pacote de debug: Quadrado.",
                     g_histSamples, saved.history ? "ligado" : "DESLIGADO");
            ui.historyInfo = b;
        }
        if (ds.step >= 0) {
            const DiagStep &s = DIAG[ds.step];
            ui.diagStep = ds.step + 1;
            ui.diagTitle = s.title;
            ui.diagText.assign(s.text, s.text + 3);
            ui.diagPrompt = ds.running && s.prompt ? s.prompt : "";
            if (s.kind == D_THRESH) {
                char b[96];
                snprintf(b, sizeof(b), "Limite agora: %d C.", s.arg > 0 ? s.arg : ds.savedThreshold);
                ui.diagText[2] = ui.diagText[2].empty() ? b : ui.diagText[2];
            }
        } else {
            ui.diagStep = 0;
            ui.diagTitle = "O modo fixo funciona neste PS4?";
            ui.diagText = { "O app manda os comandos da ventoinha um por vez e pergunta",
                            "se voce OUVIU a mudanca. Leva ~3 minutos. Tudo e restaurado no fim,",
                            "e se o APU chegar a 80 C o teste para sozinho.",
                            "",
                            "OPCOES DO PLUGIN (gravadas na hora, valem no proximo jogo):",
                            std::string("  Quadrado  - notificacoes: ") + (saved.notify ? "LIGADAS" : "desligadas"),
                            std::string("  Triangulo - log detalhado: ") + (saved.verbose ? "LIGADO" : "desligado"),
                            std::string("  L1        - historico de temperatura: ") + (saved.history ? "LIGADO" : "desligado"),
                            std::string("  R1        - plugin: ") + (saved.enabled ? "ATIVO" : "PAUSADO (nao faz nada nos jogos)") };
            ui.diagPrompt = "";
        }

        // (e) DESENHAR so se algo mudou
        char sig[96];
        snprintf(sig, sizeof(sig), "%u|%d|%d|%d|%d|%u|%u|%d|%d%d%d|%u", uiVersion, ui.screen, ui.fixedPct, installed,
                 hot, (unsigned)g_log.size(), (unsigned)g_diag.size(), ds.step, saved.notify, saved.verbose,
                 saved.history + 2 * saved.enabled, (unsigned)g_games.size());
        std::string fullSig = std::string(sig) + status;
        if (fullSig != lastSig) {
            drawUi(scene, fonts, ui);
            scene->Present();
            lastSig = fullSig;
        } else {
            sceKernelUsleep(16000);
        }
    }
    return 0;
}

// =============================================================================
// fan_threshold.prx - plugin GoldHEN que aplica a configuracao da ventoinha do
// PS4 automaticamente sempre que um jogo/app carregado pelo GoldHEN abre.
// =============================================================================
//
// O QUE E UM PLUGIN DO GOLDHEN?
// -----------------------------
// Um .prx e uma biblioteca (como uma .dll do Windows ou um script injetado
// numa pagina por uma extensao do navegador). Ele nao tem tela nem main().
// Quando um jogo abre, o GoldHEN le /data/GoldHEN/plugins.ini, ve que o nosso
// .prx esta na secao [default] e o carrega DENTRO do processo do jogo. Depois
// chama a nossa funcao plugin_load() - pense nela como um
// "window.onload" que roda em todo jogo.
//
// TRES MODOS (escolhidos no app, salvos em /data/GoldHEN/fan_threshold.txt):
//   AUTOMATICO: define a temperatura em que a ventoinha comeca a acelerar.
//               O proprio PS4 cuida do resto. Metodo confirmado.
//   FIXO e CURVA (EXPERIMENTAIS): o comando usado so foi identificado no PS5.
//               Uma thread "vigia" roda durante o jogo: le a temperatura a cada
//               3 s e manda a velocidade (fixa, ou a da curva). A partir de 80 C
//               forca 100%. Se nao der para ler a temperatura ou mandar o
//               comando, o modo e desligado e vale o automatico.
//
// v1.30 - SEGURANCA (erro CE-34878-0 em alguns jogos com a v1.20):
//   - A v1.20 tirava o JOGO INTEIRO da sandbox (sys_sdk_jailbreak) duas vezes
//     durante o carregamento. Nenhum plugin oficial do GoldHEN faz isso: enquanto
//     o processo esta "liberado", a raiz de arquivos dele muda, e o jogo pode
//     falhar ao abrir os proprios arquivos (/app0...). Agora:
//       * o log e gravado SEM jailbreak (sceKernelOpen, como o plugin_loader);
//       * /dev/icc_fan e aberto primeiro SEM jailbreak; so se falhar, o
//         jailbreak e usado durante UMA chamada (open) e desfeito na hora.
//   - Log "migalha de pao": cada etapa e gravada NO ARQUIVO na hora. Se o jogo
//     travar, a ultima linha do log mostra onde parou (o app avisa).
//   - O plugin nao faz nada dentro do proprio app PS4 Fan Control (FANC00001).
//
// Debug: /data/GoldHEN/fan_threshold_log.txt (pegue via FTP do GoldHEN, porta 2121).
//
// Metodo /dev/icc_fan: TheoryWrong, Zer0xFF, Al-Azif (PS4); drakmor (doc. PS5).
// =============================================================================

#include <Common.h>          // do GoldHEN Plugin SDK: sys_sdk_jailbreak, attr_public...
#include "plugin_common.h"   // do repositorio GoldHEN_Plugins: Notify, final_printf

#include <stdio.h>      // snprintf...
#include <stdlib.h>
#include <stdarg.h>     // funcoes com "..." (LOGF)
#include <string.h>     // memset, strcmp
#include <time.h>       // time, localtime (hora no log)
#include <sys/stat.h>   // stat (teste do que a sandbox enxerga)

// errno = codigo do ultimo erro do sistema. No PS4 ele vem da funcao __error()
// do libkernel; o <errno.h> deste toolchain aponta para a versao do Linux
// (glibc), que nao existe no PS4 e quebra o link. Por isso definimos o nosso.
extern int *__error(void);
#define ERRNO (*__error())
#define FAN_ERRNO ERRNO

#include "fan_icc.h"      // comandos da ventoinha (mesmo arquivo usado pelo app)
#include "fan_config.h"   // le o fan_threshold.txt

// Existe no libkernel do PS4, mas nao esta nos headers do OpenOrbis.
extern int sceKernelGetCpuTemperature(int *temp);

#define PLUGIN_VER_STR "1.50"
attr_public const char *g_pluginName    = "fan_threshold";
attr_public const char *g_pluginDesc    = "Aplica a configuracao da ventoinha automaticamente";
attr_public const char *g_pluginAuth    = "voce";
attr_public uint32_t    g_pluginVersion = 0x00000150; // 1.50

#define LOG_PATH       "/data/GoldHEN/fan_threshold_log.txt"
#define LOG_MAX_BYTES  (96 * 1024)   // passou disso, recomeca o arquivo
#define APP_TITLE_ID   "FANC00001"

// flags do open() do FreeBSD (o PS4 usa os mesmos numeros)
#define K_O_WRONLY 0x0001
#define K_O_APPEND 0x0008
#define K_O_CREAT  0x0200
#define K_O_TRUNC  0x0400

// ---------------------------------------------------------------------------
// LOG. Cada linha e gravada no arquivo NA HORA (abre, escreve, fecha). E mais
// lento, mas se o jogo travar logo depois, a linha ja esta salva.
// Se a gravacao direta falhar (sandbox), as linhas ficam num buffer e o
// plugin tenta grava-las no fim (com o jailbreak curto, so se ja foi usado).
// ---------------------------------------------------------------------------
static char g_pending[4096];     // linhas que ainda nao foram para o arquivo
static size_t g_pendingLen = 0;
static int g_logDirect = 1;      // 1 = gravacao direta funcionando
static char g_tag[24] = "?";     // titulo do jogo, vai em toda linha

static int log_write_raw(const char *data, size_t len) {
    int fd = sceKernelOpen(LOG_PATH, K_O_WRONLY | K_O_CREAT | K_O_APPEND, 0777);
    if (fd < 0) return fd;
    // arquivo muito grande? recomeca do zero
    if (sceKernelLseek(fd, 0, SEEK_END) > LOG_MAX_BYTES) {
        sceKernelClose(fd);
        fd = sceKernelOpen(LOG_PATH, K_O_WRONLY | K_O_CREAT | K_O_TRUNC, 0777);
        if (fd < 0) return fd;
    }
    int w = (int)sceKernelWrite(fd, data, len);
    sceKernelClose(fd);
    return w < 0 ? w : 0;
}

static void log_line(const char *line) {
    final_printf("[fan_threshold] %s\n", line);
    char buf[320];
    int n = snprintf(buf, sizeof(buf), "[%s] %s\n", g_tag, line);
    if (n <= 0) return;
    if (n >= (int)sizeof(buf)) n = sizeof(buf) - 1;
    if (g_logDirect && log_write_raw(buf, (size_t)n) == 0) return;
    g_logDirect = 0;
    // guarda no buffer sem passar do tamanho dele (em C nada te impede de
    // escrever fora do array - isso corromperia memoria do jogo!)
    if (g_pendingLen + (size_t)n < sizeof(g_pending)) {
        memcpy(g_pending + g_pendingLen, buf, (size_t)n);
        g_pendingLen += (size_t)n;
    }
}

// LOGF("x=%d", x): igual ao printf.
static void LOGF(const char *fmt, ...) {
    char line[256];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    log_line(line);
}

static int read_temp(void) {
    int t = -1;
    if (sceKernelGetCpuTemperature(&t) != 0) return -1;
    return t;
}

// ---------------------------------------------------------------------------
// HISTORICO: /data/GoldHEN/fan_history.csv (uma linha a cada 30 s durante o jogo)
//   data_hora,jogo,temp_c,ventoinha_pct,modo
// ventoinha_pct = % pedida no fixo/curva, ou -1 no automatico (o PS4 decide).
// ---------------------------------------------------------------------------
static fan_config g_cfg;             // configuracao lida no plugin_load

#define HIST_PATH      "/data/GoldHEN/fan_history.csv"
#define HIST_MAX_BYTES (256 * 1024)

static int hist_write(int t, int pct) {
    int fd = sceKernelOpen(HIST_PATH, K_O_WRONLY | K_O_CREAT | K_O_APPEND, 0777);
    if (fd < 0) return fd;
    long size = (long)sceKernelLseek(fd, 0, SEEK_END);
    if (size > HIST_MAX_BYTES) {
        sceKernelClose(fd);
        fd = sceKernelOpen(HIST_PATH, K_O_WRONLY | K_O_CREAT | K_O_TRUNC, 0777);
        if (fd < 0) return fd;
        size = 0;
    }
    char line[128], when[24] = "?";
    time_t now = time(NULL);
    struct tm *tmv = localtime(&now);
    if (tmv) strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", tmv);
    int n = 0;
    if (size == 0) n = snprintf(line, sizeof(line), "data_hora,jogo,temp_c,ventoinha_pct,modo\n");
    n += snprintf(line + n, sizeof(line) - n, "%s,%s,%d,%d,%s\n", when, g_tag, t, pct, fan_mode_name(g_cfg.mode));
    int w = (int)sceKernelWrite(fd, line, (size_t)n);
    sceKernelClose(fd);
    return w < 0 ? w : 0;
}

// ---------------------------------------------------------------------------
// DESLIGAMENTO AUTOMATICO DE EMERGENCIA
// /data/GoldHEN/fan_strikes.txt guarda:
//   pending=CUSA00001   <- jogo em que o plugin COMECOU e ainda nao chegou ao FIM
//   CUSA00001=1         <- quantas vezes seguidas o plugin nao terminou nesse jogo
// Se ao abrir um jogo ainda existe um "pending", o plugin daquela vez nao
// terminou (o jogo travou/fechou no meio): o jogo leva uma "falta". Com
// FAN_STRIKES_MAX faltas seguidas, o jogo entra sozinho na lista de exclusao.
// ---------------------------------------------------------------------------
#define STRIKES_PATH    "/data/GoldHEN/fan_strikes.txt"
#define FAN_STRIKES_MAX 2
#define STRIKES_N       32

static char g_stTag[STRIKES_N][16];
static int  g_stCount[STRIKES_N];
static int  g_stN = 0;
static char g_stPending[16] = "";

static void strikes_load(void) {
    g_stN = 0;
    g_stPending[0] = 0;
    FILE *f = fopen(STRIKES_PATH, "r");
    if (!f) return;
    char line[64], tag[16];
    int n;
    while (fgets(line, sizeof(line), f)) {
        if (sscanf(line, "pending=%15s", g_stPending) == 1) continue;
        if (sscanf(line, "%15[^=]=%d", tag, &n) == 2 && g_stN < STRIKES_N) {
            snprintf(g_stTag[g_stN], sizeof(g_stTag[0]), "%s", tag);
            g_stCount[g_stN++] = n;
        }
    }
    fclose(f);
}

static int strikes_save(void) {
    char buf[STRIKES_N * 24 + 32];
    int n = snprintf(buf, sizeof(buf), "pending=%s\n", g_stPending[0] ? g_stPending : "-");
    for (int i = 0; i < g_stN && n < (int)sizeof(buf) - 24; i++)
        if (g_stCount[i] > 0) n += snprintf(buf + n, sizeof(buf) - n, "%s=%d\n", g_stTag[i], g_stCount[i]);
    int fd = sceKernelOpen(STRIKES_PATH, K_O_WRONLY | K_O_CREAT | K_O_TRUNC, 0777);
    if (fd < 0) return fd;
    int w = (int)sceKernelWrite(fd, buf, (size_t)n);
    sceKernelClose(fd);
    return w < 0 ? w : 0;
}

static int *strikes_of(const char *tag) {
    for (int i = 0; i < g_stN; i++) if (strcmp(g_stTag[i], tag) == 0) return &g_stCount[i];
    if (g_stN >= STRIKES_N) return NULL;
    snprintf(g_stTag[g_stN], sizeof(g_stTag[0]), "%s", tag);
    g_stCount[g_stN] = 0;
    return &g_stCount[g_stN++];
}

// Grava o fan_threshold.txt (o plugin usa sceKernelOpen: fopen "w" pode falhar dentro do jogo).
static int config_save(const fan_config *c) {
    char buf[600];
    int n = fan_config_format(c, buf, sizeof(buf));
    int fd = sceKernelOpen(FAN_CONFIG_PATH, K_O_WRONLY | K_O_CREAT | K_O_TRUNC, 0777);
    if (fd < 0) return fd;
    int w = (int)sceKernelWrite(fd, buf, (size_t)n);
    sceKernelClose(fd);
    return w < 0 ? w : 0;
}

// Chamada no inicio do plugin_load: confere se a vez anterior terminou.
static void strikes_check(void) {
    strikes_load();
    if (!g_stPending[0] || strcmp(g_stPending, "-") == 0) return;
    int *c = strikes_of(g_stPending);
    if (!c) return;
    (*c)++;
    LOGF("EMERGENCIA: o plugin nao terminou da ultima vez em %s (falta %d de %d)", g_stPending, *c, FAN_STRIKES_MAX);
    if (*c >= FAN_STRIKES_MAX && !fan_is_excluded(&g_cfg, g_stPending)) {
        fan_toggle_exclude(&g_cfg, g_stPending);
        int r = config_save(&g_cfg);
        LOGF("EMERGENCIA: %s EXCLUIDO AUTOMATICAMENTE (gravar config ret=0x%x)", g_stPending, r);
        // aviso importante: aparece mesmo com notify=0
        Notify(TEX_ICON_SYSTEM, "Fan Control: plugin desligado em %s (falhou %d vezes)", g_stPending, *c);
    }
    g_stPending[0] = 0;
}

// Marca que o plugin comecou neste jogo (limpa no FIM).
static void strikes_begin(void) {
    snprintf(g_stPending, sizeof(g_stPending), "%s", g_tag);
    int r = strikes_save();
    if (r < 0) LOGF("aviso: gravar %s falhou (0x%x)", STRIKES_PATH, r);
}

static void strikes_end(void) {
    g_stPending[0] = 0;
    int *c = strikes_of(g_tag);
    if (c) *c = 0;   // terminou bem: zera as faltas deste jogo
    strikes_save();
}

// Notificacao so se o usuario deixou ligado (notify=1)
#define NOTIFY(...) do { if (g_cfg.notify) Notify(TEX_ICON_SYSTEM, __VA_ARGS__); } while (0)

// ---------------------------------------------------------------------------
// THREAD VIGIA. Uma "thread" e uma segunda linha de execucao rodando ao mesmo
// tempo que o jogo (como um setInterval). Faz ate duas coisas:
//   - g_control: modos fixo/curva -> manda a % a cada 3 s (com protecao 80 C)
//   - g_cfg.history: grava a temperatura no csv a cada 30 s
// ---------------------------------------------------------------------------
static volatile int g_running = 0;   // volatile: outra thread muda este valor
static int g_fd = -1;                // /dev/icc_fan fica aberto durante o jogo (so no controle)
static int g_control = 0;            // 1 = esta thread controla a ventoinha
static OrbisPthread g_thread;
static int g_threadStarted = 0;

static void *watchdog(void *arg) {
    (void)arg;
    int hot = 0, applied = -1, tick = 0, errors = 0, minutes = 0, loops = 0, histTick = 9, histErr = 0;
    int tMin = 999, tMax = -1, tempFail = 0;
    LOGF("vigia: iniciou (controle=%d modo=%s historico=%d verbose=%d)", g_control, fan_mode_name(g_cfg.mode),
         g_cfg.history, g_cfg.verbose);
    while (g_running) {
        int t = read_temp();
        if (t >= 0) { if (t < tMin) tMin = t; if (t > tMax) tMax = t; }
        else if (++tempFail == 1) LOGF("vigia: leitura de temperatura falhou (vai continuar tentando)");

        if (g_control) {
            if (!hot && t >= FAN_HOT_C) {
                hot = 1;
                LOGF("vigia: APU %d C -> protecao 100%%", t);
                NOTIFY("Ventoinha: APU em %d C, protecao em 100%%", t);
            } else if (hot && t >= 0 && t <= FAN_COOL_C) {
                hot = 0;
                LOGF("vigia: APU %d C -> fim da protecao", t);
            }
            int want = hot ? 100 : g_cfg.mode == FAN_MODE_CURVE ? fan_curve_pct(g_cfg.curve, t) : g_cfg.duty;
            // na curva, ignora mudancas pequenas (< 3%) para a ventoinha nao ficar "oscilando"
            int diff = want - applied;
            if (diff < 0) diff = -diff;
            bool change = applied < 0 || (g_cfg.mode == FAN_MODE_CURVE ? diff >= 3 : diff > 0) || (hot && want != applied);
            // reaplica quando muda e, por garantia, a cada ~15 s (caso o firmware sobrescreva)
            if (change || ++tick >= 5) {
                int r = fan_set_manual(g_fd, want, NULL);
                if (r < 0 && ++errors <= 5) LOGF("vigia: SET %d%% falhou errno=%d (temp=%d)", want, -r, t);
                if (change || g_cfg.verbose) LOGF("vigia: temp=%d C -> %d%% (ret=%d)", t, want, r);
                applied = want;
                tick = 0;
            }
        } else if (g_cfg.verbose) {
            LOGF("vigia: temp=%d C (automatico)", t);
        }

        // historico a cada 30 s (10 voltas de 3 s)
        if (g_cfg.history && ++histTick >= 10) {
            histTick = 0;
            int r = hist_write(t, g_control ? applied : -1);
            if (r < 0 && ++histErr <= 3) LOGF("vigia: gravar %s falhou (0x%x)", HIST_PATH, r);
        }

        // resumo a cada 5 minutos (para o log nao crescer demais)
        if (++loops >= 100) {
            loops = 0;
            minutes += 5;
            LOGF("vigia: %d min, temp agora=%d min=%d max=%d, ventoinha=%d%%, erros=%d falhas_temp=%d", minutes, t,
                 tMin, tMax, applied, errors, tempFail);
        }
        // espera 3 s em passos de 0,1 s para sair rapido quando o jogo fecha
        for (int i = 0; i < 30 && g_running; i++) sceKernelUsleep(100000);
    }
    LOGF("vigia: parou (%d min, min=%d max=%d)", minutes, tMin, tMax);
    return NULL;
}

// Jailbreak CURTO: so para abrir o /dev/icc_fan (e gravar o log pendente).
static int g_jbUsed = 0;
static int open_fan_with_jb(void) {
    struct jailbreak_backup jb;
    memset(&jb, 0, sizeof(jb));
    int jr = sys_sdk_jailbreak(&jb);
    int fd = fan_open();
    int e = fd < 0 ? ERRNO : 0;
    if (jr == 0) sys_sdk_unjailbreak(&jb);
    g_jbUsed = 1;
    LOGF("open /dev/icc_fan COM jailbreak curto: jb=%d fd=%d errno=%d", jr, fd, e);
    return fd;
}

static void flush_pending_with_jb(void) {
    if (g_pendingLen == 0) return;
    struct jailbreak_backup jb;
    memset(&jb, 0, sizeof(jb));
    int jr = sys_sdk_jailbreak(&jb);
    int r = log_write_raw(g_pending, g_pendingLen);
    if (jr == 0) sys_sdk_unjailbreak(&jb);
    final_printf("[fan_threshold] log pendente gravado com jailbreak: jb=%d r=%d\n", jr, r);
    if (r == 0) g_pendingLen = 0;
}

// O que o jogo enxerga de dentro da sandbox (so leitura, para entender o PS4).
static void sandbox_probe(const struct proc_info *pi, int pr) {
    if (pr == 0)
        LOGF("proc: pid=%d caminho=%.64s content=%.40s base=0x%llx", pi->pid, pi->path, pi->contentid,
             (unsigned long long)pi->base_address);
    const char *paths[] = { "/data", "/data/GoldHEN", "/dev", "/dev/icc_fan", "/app0", "/app0/eboot.bin",
                            "/system", "/user", "/mnt/usb0", "/data/GoldHEN/plugins.ini" };
    char line[400];
    int n = 0;
    for (unsigned i = 0; i < sizeof(paths) / sizeof(paths[0]); i++) {
        struct stat st;
        int r = stat(paths[i], &st);
        n += snprintf(line + n, sizeof(line) - n, "%s=%s ", paths[i], r == 0 ? "ok" : "X");
        if (n >= (int)sizeof(line) - 40) break;
    }
    LOGF("sandbox stat: %s", line);
    uint64_t a = sceKernelGetProcessTime();
    int t = read_temp();
    uint64_t b = sceKernelGetProcessTime();
    LOGF("sandbox: temperatura=%d C (chamada levou %llu us), processo rodando ha %llu ms", t,
         (unsigned long long)(b - a), (unsigned long long)(a / 1000));
}

// Chamada pelo GoldHEN quando o jogo abre. Retornar 0 = "tudo certo".
int32_t attr_public plugin_load(int32_t argc, const char *argv[]) {
    struct proc_info pi;
    memset(&pi, 0, sizeof(pi));
    int pr = sys_sdk_proc_info(&pi);
    if (pr == 0 && pi.titleid[0]) snprintf(g_tag, sizeof(g_tag), "%s", pi.titleid);

    // Dentro do nosso proprio app, quem cuida da ventoinha e o app.
    if (strcmp(g_tag, APP_TITLE_ID) == 0) {
        final_printf("[fan_threshold] dentro do app %s: nada a fazer\n", APP_TITLE_ID);
        return 0;
    }

    char when[32] = "?";
    time_t now = time(NULL);
    struct tm *tmv = localtime(&now);   // (localtime_r nao existe no libc do PS4)
    if (tmv) strftime(when, sizeof(when), "%Y-%m-%d %H:%M:%S", tmv);
    uint32_t ghv = sys_sdk_version();
    LOGF("INICIO v" PLUGIN_VER_STR " %s | proc_info=%d nome=%s versao=%.6s argc=%d goldhen_sdk=0x%x", when, pr,
         pr == 0 ? pi.name : "?", pr == 0 ? pi.version : "?", argc, ghv);

    sandbox_probe(&pi, pr);

    if (fan_config_read(FAN_CONFIG_PATH, &g_cfg) == 0)
        LOGF("config: limite=%d modo=%s duty=%d curva=%d,%d,%d,%d,%d verbose=%d notify=%d historico=%d excluidos=%s",
             g_cfg.threshold, fan_mode_name(g_cfg.mode), g_cfg.duty, g_cfg.curve[0], g_cfg.curve[1], g_cfg.curve[2],
             g_cfg.curve[3], g_cfg.curve[4], g_cfg.verbose, g_cfg.notify, g_cfg.history,
             g_cfg.exclude[0] ? g_cfg.exclude : "-");
    else
        LOGF("config: %s nao lido (errno=%d), usando padrao", FAN_CONFIG_PATH, ERRNO);

    // Plugin pausado pelo app: nao faz NADA em nenhum jogo.
    if (!g_cfg.enabled) {
        LOGF("FIM plugin_load (plugin PAUSADO no app: nada foi feito)");
        return 0;
    }
    // A vez anterior terminou? Se nao, o jogo leva uma falta (2 seguidas = excluido).
    strikes_check();
    // Jogo na lista de exclusao (tela HISTORICO do app ou emergencia): nao faz NADA.
    if (fan_is_excluded(&g_cfg, g_tag)) {
        strikes_save();   // grava a falta (se houve) sem marcar este jogo
        LOGF("FIM plugin_load (jogo EXCLUIDO: nada foi feito)");
        return 0;
    }
    strikes_begin();

    // 1) tenta abrir sem jailbreak (sem mexer nas permissoes do jogo)
    g_fd = fan_open();
    LOGF("etapa 1: open /dev/icc_fan sem jailbreak: fd=%d errno=%d", g_fd, g_fd < 0 ? ERRNO : 0);
    if (g_fd < 0) g_fd = open_fan_with_jb();

    int ret = -1, manualOk = 0, t0 = read_temp();
    const char *manualWhy = "";
    LOGF("temperatura no inicio: %d C", t0);
    if (g_fd >= 0) {
        // 2) o limite do automatico e sempre aplicado: nos modos fixo/curva ele e a rede de seguranca
        LOGF("etapa 2: aplicando limite");
        ret = fan_set_threshold(g_fd, g_cfg.threshold, LOGF);

        // 3) fixo/curva: testa temperatura e o comando de dentro do jogo
        if (g_cfg.mode != FAN_MODE_AUTO) {
            int first = g_cfg.mode == FAN_MODE_CURVE ? fan_curve_pct(g_cfg.curve, t0) : g_cfg.duty;
            LOGF("etapa 3: modo %s, temp=%d C, primeiro valor=%d%%", fan_mode_name(g_cfg.mode), t0, first);
            int r = t0 < 0 ? -1 : fan_set_manual(g_fd, first, LOGF);
            if (t0 < 0) manualWhy = "sem leitura de temperatura no jogo";
            else if (r < 0) manualWhy = "o PS4 nao aceitou o comando";
            else {
                fan_get_manual(g_fd, LOGF);   // so para o log: o valor voltou?
                manualOk = 1;
            }
        }
    }

    // 4) thread vigia: controla (fixo/curva) e/ou grava o historico
    g_control = manualOk;
    if (g_control || g_cfg.history) {
        g_running = 1;
        int tr = scePthreadCreate(&g_thread, NULL, watchdog, NULL, "fan_watchdog");
        g_threadStarted = tr == 0;
        LOGF("etapa 4: thread vigia ret=0x%x (controle=%d historico=%d)", tr, g_control, g_cfg.history);
        if (!g_threadStarted) {
            g_running = 0;
            if (manualOk) { manualOk = 0; manualWhy = "nao consegui criar a thread"; }
        }
    }
    if (g_cfg.mode != FAN_MODE_AUTO && !manualOk) {
        LOGF("modo %s desligado (%s); voltando ao automatico", fan_mode_name(g_cfg.mode), manualWhy);
        if (g_fd >= 0) fan_set_manual(g_fd, 0, LOGF);
    }
    if (!manualOk && g_fd >= 0) { close(g_fd); g_fd = -1; }

    // Notificacao no canto da tela (so se notify=1).
    if (ret < 0)
        NOTIFY("Fan Control: FALHOU. Veja fan_threshold_log.txt");
    else if (manualOk && g_cfg.mode == FAN_MODE_CURVE)
        NOTIFY("Ventoinha: curva ativa (experimental)");
    else if (manualOk)
        NOTIFY("Ventoinha: fixa em %d%% (experimental)", g_cfg.duty);
    else if (g_cfg.mode != FAN_MODE_AUTO)
        NOTIFY("Ventoinha: %s indisponivel (%s). Limite em %d C", fan_mode_name(g_cfg.mode), manualWhy, g_cfg.threshold);
    else
        NOTIFY("Ventoinha: limite em %d C", g_cfg.threshold);

    strikes_end();
    LOGF("FIM plugin_load (limite ret=%d, %s=%s, log %s)", ret, fan_mode_name(g_cfg.mode),
         g_cfg.mode == FAN_MODE_AUTO ? "-" : (manualOk ? "ativo" : "desligado"),
         g_logDirect ? "direto" : "pendente");

    // So usa jailbreak para o log se ele ja foi necessario para abrir a ventoinha.
    if (!g_logDirect && g_jbUsed) flush_pending_with_jb();
    return 0;
}

// Chamada quando o jogo fecha: para o vigia e fecha o dispositivo.
int32_t attr_public plugin_unload(int32_t argc, const char *argv[]) {
    if (g_threadStarted) {
        g_running = 0;
        scePthreadJoin(g_thread, NULL);   // espera a thread terminar (ate ~0,1 s)
        g_threadStarted = 0;
        LOGF("plugin_unload: vigia parado");
    }
    if (g_fd >= 0) { close(g_fd); g_fd = -1; }
    return 0;
}

// Exigidas pelo formato de modulo do PS4 (todo .prx precisa ter). O GoldHEN
// usa plugin_load/plugin_unload, entao estas ficam vazias.
s32 attr_module_hidden module_start(s64 argc, const void *args) {
    return 0;
}

s32 attr_module_hidden module_stop(s64 argc, const void *args) {
    return 0;
}

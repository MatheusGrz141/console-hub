// =============================================================================
// fan_config.h - le/grava /data/GoldHEN/fan_threshold.txt (APP e PLUGIN usam este)
// =============================================================================
// Formato (texto simples, compativel com a v1.0, que so tinha o numero):
//   65                     <- 1a linha: limite do modo automatico (C)
//   mode=auto              <- "auto", "manual" (fixo) ou "curve" (curva) - os 2 ultimos EXPERIMENTAIS
//   duty=60                <- velocidade fixa em % (30-100)
//   curve=30,40,55,75,95   <- % da curva em FAN_CURVE_TEMPS (50,58,65,72,78 C)
//   verbose=0              <- 1 = log detalhado (cada leitura do vigia vai para o log)
//   notify=1               <- 0 = o plugin nao mostra notificacoes
//   history=1              <- 1 = grava a temperatura a cada 30 s em fan_history.csv
//   enabled=1              <- 0 = plugin PAUSADO em todos os jogos
//   exclude=CUSA00001,...  <- jogos em que o plugin NAO faz nada (manual ou automatico)
// =============================================================================
#ifndef FAN_CONFIG_H
#define FAN_CONFIG_H

#include <stdio.h>
#include <string.h>

#include "fan_icc.h"

#define FAN_CONFIG_PATH "/data/GoldHEN/fan_threshold.txt"
#define FAN_TEMP_MIN 55   // abaixo disso a ventoinha fica alta ate em idle
#define FAN_TEMP_MAX 85
#define FAN_TEMP_DEF 65
#define FAN_DUTY_DEF 50

enum { FAN_MODE_AUTO = 0, FAN_MODE_FIXED = 1, FAN_MODE_CURVE = 2 };

// Curva: 5 pontos com temperaturas fixas; o usuario escolhe so a % de cada um.
// Entre os pontos a % e interpolada (linha reta). A partir de FAN_HOT_C e sempre 100%.
#define FAN_CURVE_N 5
static const int FAN_CURVE_TEMPS[FAN_CURVE_N] = { 50, 58, 65, 72, 78 };
static const int FAN_CURVE_DEF[FAN_CURVE_N]   = { 30, 40, 55, 75, 95 };

typedef struct {
    int threshold;              // limite do modo automatico (C)
    int mode;                   // FAN_MODE_*
    int duty;                   // % do modo fixo
    int curve[FAN_CURVE_N];     // % de cada ponto da curva
    int verbose;                // log detalhado
    int notify;                 // notificacoes do plugin
    int history;                // historico de temperatura (csv)
    int enabled;                // 0 = plugin PAUSADO (nao faz nada em nenhum jogo)
    char exclude[256];          // lista de jogos excluidos, separados por virgula
} fan_config;

static inline int fan_clamp(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

static inline const char *fan_mode_name(int m) {
    return m == FAN_MODE_FIXED ? "fixo" : m == FAN_MODE_CURVE ? "curva" : "auto";
}

static inline void fan_config_defaults(fan_config *c) {
    c->threshold = FAN_TEMP_DEF;
    c->mode = FAN_MODE_AUTO;
    c->duty = FAN_DUTY_DEF;
    for (int i = 0; i < FAN_CURVE_N; i++) c->curve[i] = FAN_CURVE_DEF[i];
    c->verbose = 0;
    c->notify = 1;
    c->history = 1;
    c->enabled = 1;
    c->exclude[0] = 0;
}

// O jogo "tid" (ex.: CUSA00001) esta na lista de exclusao?
static inline int fan_is_excluded(const fan_config *c, const char *tid) {
    size_t n = strlen(tid);
    if (n == 0) return 0;
    const char *p = c->exclude;
    while (*p) {
        const char *e = strchr(p, ',');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len == n && strncmp(p, tid, n) == 0) return 1;
        if (!e) break;
        p = e + 1;
    }
    return 0;
}

// Coloca/tira o jogo da lista. Devolve 1 se ficou excluido.
static inline int fan_toggle_exclude(fan_config *c, const char *tid) {
    char out[sizeof(c->exclude)] = "";
    int was = fan_is_excluded(c, tid);
    const char *p = c->exclude;
    while (*p) {   // copia todos menos o tid
        const char *e = strchr(p, ',');
        size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len > 0 && !(len == strlen(tid) && strncmp(p, tid, len) == 0) && strlen(out) + len + 2 < sizeof(out)) {
            if (out[0]) strcat(out, ",");
            strncat(out, p, len);
        }
        if (!e) break;
        p = e + 1;
    }
    if (!was && strlen(out) + strlen(tid) + 2 < sizeof(out)) {
        if (out[0]) strcat(out, ",");
        strcat(out, tid);
    }
    strcpy(c->exclude, out);
    return !was;
}

// A curva nunca pode descer (temperatura maior -> ventoinha igual ou mais rapida)
// e respeita a faixa 30-100%.
static inline void fan_curve_fix(int *p) {
    for (int i = 0; i < FAN_CURVE_N; i++) {
        p[i] = fan_clamp(p[i], FAN_DUTY_MIN, FAN_DUTY_MAX);
        if (i > 0 && p[i] < p[i - 1]) p[i] = p[i - 1];
    }
}

// % que a curva pede para a temperatura t (com a protecao de FAN_HOT_C).
static inline int fan_curve_pct(const int *p, int t) {
    if (t < 0) return 100;                       // sem leitura: na duvida, maximo
    if (t >= FAN_HOT_C) return 100;
    if (t <= FAN_CURVE_TEMPS[0]) return p[0];
    for (int i = 1; i < FAN_CURVE_N; i++) {
        if (t <= FAN_CURVE_TEMPS[i]) {
            int t0 = FAN_CURVE_TEMPS[i - 1], t1 = FAN_CURVE_TEMPS[i];
            return p[i - 1] + (p[i] - p[i - 1]) * (t - t0) / (t1 - t0);
        }
    }
    // entre o ultimo ponto e FAN_HOT_C: sobe ate 100
    int tl = FAN_CURVE_TEMPS[FAN_CURVE_N - 1], pl = p[FAN_CURVE_N - 1];
    return pl + (100 - pl) * (t - tl) / (FAN_HOT_C - tl);
}

// 0 = leu o arquivo, -1 = nao existe (c fica com os padroes)
static inline int fan_config_read(const char *path, fan_config *c) {
    fan_config_defaults(c);
    FILE *f = fopen(path, "r");
    if (!f) return -1;
    char line[300];
    int first = 1;
    while (fgets(line, sizeof(line), f)) {
        int v, p[FAN_CURVE_N];
        if (first && sscanf(line, "%d", &v) == 1) c->threshold = v;
        else if (strncmp(line, "mode=manual", 11) == 0) c->mode = FAN_MODE_FIXED;
        else if (strncmp(line, "mode=curve", 10) == 0) c->mode = FAN_MODE_CURVE;
        else if (strncmp(line, "mode=auto", 9) == 0) c->mode = FAN_MODE_AUTO;
        else if (sscanf(line, "duty=%d", &v) == 1) c->duty = v;
        else if (sscanf(line, "curve=%d,%d,%d,%d,%d", &p[0], &p[1], &p[2], &p[3], &p[4]) == FAN_CURVE_N)
            memcpy(c->curve, p, sizeof(p));
        else if (sscanf(line, "verbose=%d", &v) == 1) c->verbose = v != 0;
        else if (sscanf(line, "notify=%d", &v) == 1) c->notify = v != 0;
        else if (sscanf(line, "history=%d", &v) == 1) c->history = v != 0;
        else if (sscanf(line, "enabled=%d", &v) == 1) c->enabled = v != 0;
        else if (strncmp(line, "exclude=", 8) == 0) {
            snprintf(c->exclude, sizeof(c->exclude), "%s", line + 8);
            size_t n = strlen(c->exclude);   // tira quebra de linha e espacos do fim
            while (n > 0 && (c->exclude[n - 1] == 10 || c->exclude[n - 1] == 13 || c->exclude[n - 1] == ' '))
                c->exclude[--n] = 0;
        }
        first = 0;
    }
    fclose(f);
    // nunca confie em dado de arquivo: limita as faixas seguras
    c->threshold = fan_clamp(c->threshold, FAN_TEMP_MIN, FAN_TEMP_MAX);
    c->duty = fan_clamp(c->duty, FAN_DUTY_MIN, FAN_DUTY_MAX);
    fan_curve_fix(c->curve);
    return 0;
}

// Monta o texto do arquivo em buf (o plugin grava com sceKernelOpen, o app com fopen).
static inline int fan_config_format(const fan_config *c, char *buf, int size) {
    const char *m = c->mode == FAN_MODE_FIXED ? "manual" : c->mode == FAN_MODE_CURVE ? "curve" : "auto";
    return snprintf(buf, size,
                    "%d\nmode=%s\nduty=%d\ncurve=%d,%d,%d,%d,%d\nverbose=%d\nnotify=%d\nhistory=%d\nenabled=%d\nexclude=%s\n",
                    c->threshold, m, c->duty, c->curve[0], c->curve[1], c->curve[2], c->curve[3], c->curve[4],
                    c->verbose, c->notify, c->history, c->enabled, c->exclude);
}

static inline int fan_config_write(const char *path, const fan_config *c) {
    char buf[600];
    int n = fan_config_format(c, buf, sizeof(buf));
    FILE *f = fopen(path, "w");
    if (!f) return -1;
    fwrite(buf, 1, (size_t)n, f);
    fclose(f);
    return 0;
}

#endif

// =============================================================================
// fan_icc.h - comandos da ventoinha via /dev/icc_fan (usado pelo APP e pelo PLUGIN)
// =============================================================================
// Este arquivo e C puro e fica na pasta include/ do plugin. O app (C++) inclui o
// mesmo arquivo (o Makefile do app aponta para ca), entao os dois mandam
// EXATAMENTE os mesmos comandos.
//
// Antes de incluir, defina FAN_ERRNO se o seu errno nao for o "errno" padrao
// (o plugin usa (*__error()), veja main.c do plugin).
//
// IOCTLS (numero = direcao + tamanho + grupo 0x8F + comando):
//   0xC01C8F07  SET parametros do controle automatico (28 bytes). byte 5 = limite em C.
//               Confirmado no PS4 (payloads "Fan Threshold": TheoryWrong, Zer0xFF, Al-Azif).
//   0xC01C8F08  GET dos mesmos parametros (28 bytes). Documentado no PS5; no PS4 o
//               comando ICC equivalente existe (Zer0xFF leu pelo Linux). Se falhar,
//               usamos o metodo antigo.
//   0xC0068F05  SET "duty manual" (6 bytes)  -> EXPERIMENTAL, so identificado no PS5
//   0xC0068F06  GET "duty manual" (6 bytes)  -> idem
//   Fonte PS5: github.com/drakmor/fan_target (ps5_fan_control_technical_reference.md)
//
// IMPORTANTE: o tamanho vem dentro do numero do ioctl (0x1C = 28 bytes, 0x06 = 6).
// O kernel SEMPRE copia esse tamanho. Os payloads antigos passavam um buffer de
// 10 bytes para o 0xC01C8F07: o kernel lia 18 bytes de "lixo" da memoria ao lado
// (e mandava para a ventoinha!) e escrevia 18 bytes alem do buffer. Corrigido aqui.
// =============================================================================
#ifndef FAN_ICC_H
#define FAN_ICC_H

#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/ioctl.h>

#ifndef FAN_ERRNO
#include <errno.h>
#define FAN_ERRNO errno
#endif

#define ICC_FAN_SET_PARAMS  0xC01C8F07u
#define ICC_FAN_GET_PARAMS  0xC01C8F08u
#define ICC_FAN_SET_MANUAL  0xC0068F05u
#define ICC_FAN_GET_MANUAL  0xC0068F06u
#define ICC_FAN_PARAMS_SIZE 28
#define ICC_FAN_MANUAL_SIZE 6

// Faixa permitida no modo fixo. Abaixo de 30% o PS4 pode esquentar demais.
#define FAN_DUTY_MIN 30
#define FAN_DUTY_MAX 100
// Protecao do modo fixo: a partir de FAN_HOT_C forca 100%; volta ao fixo em FAN_COOL_C.
#define FAN_HOT_C  80
#define FAN_COOL_C 72

// Funcao de log do chamador (LOGF do app ou do plugin)
typedef void (*fan_log_fn)(const char *fmt, ...);

#ifdef __cplusplus
extern "C" {
#endif

// Escreve "a1 b2 c3 ..." em out (para o log)
static inline void fan_hex(const uint8_t *b, int n, char *out, int outSize) {
    static const char H[] = "0123456789abcdef";
    int p = 0;
    for (int i = 0; i < n && p + 3 < outSize; i++) {
        out[p++] = H[b[i] >> 4];
        out[p++] = H[b[i] & 15];
        out[p++] = ' ';
    }
    out[p > 0 ? p - 1 : 0] = 0;
}

static inline int fan_open(void) { return open("/dev/icc_fan", O_RDONLY, 0); }

// Le os 28 bytes de parametros do controle automatico. 0 = ok.
static inline int fan_get_params(int fd, uint8_t buf[ICC_FAN_PARAMS_SIZE]) {
    memset(buf, 0, ICC_FAN_PARAMS_SIZE);   // buf[2] = 0 -> perfil/canal principal
    return ioctl(fd, ICC_FAN_GET_PARAMS, buf);
}

// Define o limite de temperatura (modo automatico).
// 1) le os parametros atuais, 2) troca SO o byte 5, 3) grava, 4) le de novo para conferir.
// Se a leitura nao funcionar, cai no metodo antigo (tudo zero + byte 5), agora com 28 bytes.
static inline int fan_set_threshold(int fd, int celsius, fan_log_fn log) {
    uint8_t buf[ICC_FAN_PARAMS_SIZE];
    char hex[3 * ICC_FAN_PARAMS_SIZE + 1];
    int g = fan_get_params(fd, buf);
    int ge = g < 0 ? FAN_ERRNO : 0;
    bool rmw = g == 0 && buf[5] >= 30 && buf[5] <= 110;   // leitura parece valida?
    fan_hex(buf, ICC_FAN_PARAMS_SIZE, hex, sizeof(hex));
    log("icc GET params: ret=%d errno=%d [%s]", g, ge, hex);
    if (rmw) {
        buf[0] = buf[1] = 0;   // bytes de resultado da leitura, nao sao parametros
    } else {
        memset(buf, 0, sizeof(buf));
        log("icc: leitura indisponivel/invalida -> metodo antigo (zeros + byte 5)");
    }
    buf[5] = (uint8_t)celsius;
    int r = ioctl(fd, ICC_FAN_SET_PARAMS, buf);
    int e = r < 0 ? FAN_ERRNO : 0;
    log("icc SET limite %d C (%s): ret=%d errno=%d", celsius, rmw ? "le-altera-grava" : "antigo", r, e);
    if (r == 0 && fan_get_params(fd, buf) == 0)
        log("icc conferencia: limite agora = %d C", buf[5]);
    return r;
}

// Define a velocidade FIXA em % (EXPERIMENTAL). pct = 0 tenta devolver ao automatico
// (no PS5 o registro fica em 0 enquanto o controle automatico funciona).
// Formato (6 bytes): [0-1] resultado, [2] ventoinha (0), [3] 0, [4-5] duty em Q10
// (1024 = 100%), little-endian.
// Devolve 0 = ok, ou -errno (negativo) se falhou: o errno ja vem junto, porque
// o log grava arquivo e poderia mudar o errno antes de quem chamou ler.
static inline int fan_set_manual(int fd, int pct, fan_log_fn log) {
    if (pct != 0 && pct < FAN_DUTY_MIN) pct = FAN_DUTY_MIN;
    if (pct > FAN_DUTY_MAX) pct = FAN_DUTY_MAX;
    unsigned q10 = (unsigned)pct * 1024u / 100u;
    uint8_t buf[ICC_FAN_MANUAL_SIZE] = { 0, 0, 0, 0, (uint8_t)(q10 & 0xFF), (uint8_t)(q10 >> 8) };
    int r = ioctl(fd, ICC_FAN_SET_MANUAL, buf);
    int e = r < 0 ? FAN_ERRNO : 0;
    if (log) log("icc SET manual %d%% (q10=%u): ret=%d errno=%d", pct, q10, r, e);
    return r < 0 ? -(e ? e : 1) : 0;
}

// DIAGNOSTICO: manda os 6 bytes exatamente como vierem (para testar formatos
// diferentes do comando fixo) e devolve 0 ou -errno. buf volta com a resposta.
static inline int fan_ioctl_raw(int fd, unsigned long cmd, uint8_t *buf) {
    int r = ioctl(fd, cmd, buf);
    int e = r < 0 ? FAN_ERRNO : 0;
    return r < 0 ? -(e ? e : 1) : 0;
}

// Le o registro de duty manual. Devolve % (0-100) ou -1. Nao chame em loop:
// no PS5 cada leitura gera uma mensagem no log do kernel.
static inline int fan_get_manual(int fd, fan_log_fn log) {
    uint8_t buf[ICC_FAN_MANUAL_SIZE] = { 0 };
    int r = ioctl(fd, ICC_FAN_GET_MANUAL, buf);
    int e = r < 0 ? FAN_ERRNO : 0;
    char hex[3 * ICC_FAN_MANUAL_SIZE + 1];
    fan_hex(buf, ICC_FAN_MANUAL_SIZE, hex, sizeof(hex));
    if (log) log("icc GET manual: ret=%d errno=%d [%s]", r, e, hex);
    if (r < 0) return -1;
    unsigned q10 = buf[4] | (buf[5] << 8);
    return (int)((q10 * 100u + 512u) / 1024u);
}

#ifdef __cplusplus
}
#endif

#endif

# Contexto do projeto: PS4 Fan Control

Responda sempre em português (Brasil). O usuário estuda desenvolvimento de software
e faz reparo de consoles PlayStation na bancada. Ele tem um PS4 desbloqueado com GoldHEN.

## Objetivo

Substituir o app "PS4 Temperature" (do Lapy, código fechado, distribuído só como PKG no PKG-Zone),
que define a temperatura em que a ventoinha acelera, mas precisa ser aberto toda vez que o console
volta a ter energia. Nosso projeto é um **PKG** com tela que instala e ativa sozinho um **plugin GoldHEN**
(`fan_threshold.prx`), e o plugin reaplica a configuração toda vez que um jogo abre.
O painel web estilo webMAN fica para o futuro, se o usuário pedir.

## >>> ONDE PARAMOS <<<

- **v1.30 (2026-12-02), compilada, ainda não testada no PS4.** O usuário tinha relatado que o fixo
  "não funciona" e que alguns jogos deram **CE-34878-0** com a v1.20. Suspeita principal: o plugin
  v1.20 chamava `sys_sdk_jailbreak` **dentro do jogo** duas vezes (nenhum plugin oficial faz isso).
- **v1.40 (2026-12-02), compilada, não testada no PS4.** O usuário vai testar à noite e pegar os
  arquivos por **FTP** (ele **não** quer uma tela de logs no app). O que entrou:
  - O plugin grava `fan_history.csv` a cada 30 s, inclusive no automático (a thread vigia só lê).
  - 4ª tela, **HISTÓRICO**: sessões, travamentos (INICIO sem FIM), temperatura máxima e média por jogo.
    X exclui ou inclui o jogo (`exclude=`); Quadrado gera o pacote `/data/GoldHEN/fan_debug_AAAAMMDD_HHMMSS.txt`.
  - DIAGNÓSTICO parado: Quadrado = notificações, Triângulo = log detalhado (`verbose`), L1 = histórico.
    As opções são gravadas na hora.
  - Na tela VENTOINHA, OPTIONS troca o perfil (Silencioso 75 °C, Equilibrado 65 °C, Desempenho 60 °C).
    Só preenche os valores; é preciso apertar X para salvar.
  - Diagnóstico com 10 passos: o passo 9 é a sondagem de RPM, opcional e só de leitura (sysctl +
    ioctls IOC_OUT `0x40xx8Fnn`).
- **v1.50 (2026-12-02), compilada, não testada.** **Foco desta versão (pedido do usuário):** entender
  o que o PS4 deixa acessar e mudar, **com muito log**.
  - `enabled=0` pausa o plugin (R1 no DIAGNÓSTICO parado). Segurar L1+R1 ao abrir o jogo **não** foi feito:
    o plugin roda antes de o jogo abrir o controle. Sem o app, a saída é o menu do GoldHEN (Plugins off).
  - Emergência: `fan_strikes.txt`. Com 2 sessões seguidas sem `FIM`, o plugin exclui o jogo sozinho.
  - Versão do GoldHEN (syscall 500 cmd 0), Pro ou não (`sceKernelIsNeoMode`) e `hw.model` no log.
  - Backup/restauração na tela PLUGINS: R1 faz o backup em `/data/GoldHEN/fan_backup/`; L1 duas vezes restaura.
  - **Explorador** (só leitura, roda toda vez que o app abre): `/data/GoldHEN/fan_explore.txt` com
    sysctl, listagem de `/dev` e teste de `open` dos `icc_*`, pastas, perfis 0–7 dos parâmetros da
    ventoinha e tempo das leituras de temperatura. Não lê IDPS, PSID, serial nem MAC.
  - O plugin registra o que enxerga **de dentro da sandbox** (`stat` em vários caminhos, pid/caminho/base).
- **Próximo teste no PS4:** rodar o DIAGNÓSTICO e mandar `fan_diag.txt`, `fan_control_log.txt` e
  `fan_threshold_log.txt` (pasta `/data/GoldHEN`). Para isolar o CE-34878-0, desligar os plugins na
  tela PLUGINS um por vez.
- Recomendar **tirar o PS4 da tomada uma vez**, para limpar parâmetros que o bug de buffer (até a v1.10)
  possa ter gravado.

## Histórico de testes e decisões

- **1º teste (v1.00): "arquivo corrompido".** Faltavam `sce_module/libc.prx` e `libSceFios2.prx` (stubs do
  toolchain, exigidos pelo loader retail). Agora os scripts copiam esses arquivos dos samples do toolchain.
- **2º teste: letras pixeladas e controle travado.** Na **v1.10** a parte gráfica foi reescrita:
  backbuffer na RAM, anti-aliasing, cache de letras, controle com repetição por **tempo** e redesenho
  só quando o estado muda.
- **v1.20: modo FIXO (experimental).** Também corrigiu o buffer do `0xC01C8F07`: são **28 bytes**,
  mas o app, o plugin e o payload original passavam 10.
- **v1.30:** o plugin grava o log **sem jailbreak** (`sceKernelOpen`, como o plugin_loader oficial), abre
  `/dev/icc_fan` primeiro sem jailbreak e só usa um jailbreak curto no `open` se isso falhar. O log é
  gravado linha a linha, com `INICIO`/`FIM plugin_load` e o código do jogo (`sys_sdk_proc_info`), e o app
  avisa se o último jogo não chegou ao FIM. O plugin não faz nada dentro do próprio app (FANC00001).
  O app tem 3 telas (L2/R2): VENTOINHA (AUTO, FIXO e **CURVA**), **PLUGINS** e **DIAGNÓSTICO**.
- O `.prx` fica em `app/assets/misc/` (e não em `assets/plugin`), porque o `create-gp4` só aceita as
  pastas padrão.

## Estrutura

```
app/
  Makefile                    build Linux/WSL (metadados TITLE/VERSION/IDs: fonte única)
  fancontrol/main.cpp         estado, controle, telas, instalação, diagnóstico, logs
  fancontrol/ui.cpp/.h        layout das telas (recebe UiState e desenha; também roda no PC)
  fancontrol/graphics.cpp/.h  desenho 2D no backbuffer (formas suavizadas, texto com cache)
  fancontrol/platform_ps4.cpp vídeo (framebuffers/flip) + FreeType: única parte específica do PS4
  assets/fonts/               Gontserrat-Regular.ttf (OFL)
  assets/misc/                fan_threshold.prx compilado (gerado pelo build do plugin)
  sce_sys/                    icon0.png; about/right.sprx vem do toolchain
plugin/fan_threshold/
  source/main.c               o plugin
  include/fan_icc.h           ioctls da ventoinha (compartilhado com o app)
  include/fan_config.h        lê/grava fan_threshold.txt (compartilhado com o app)
tools/build_windows.sh        build do app no Windows (Git Bash), gera também as prévias
tools/build_plugin_windows.sh build do plugin no Windows
tools/sim/                    simulador da tela no PC -> docs/tela_simulada*.png
build.sh                      build completo no WSL
SETUP_BUILD_WINDOWS.md        passo a passo do build e erros já resolvidos (manter atualizado)
```

Metadados do PKG: TITLE `PS4 Fan Control` · TITLE_ID `FANC00001` ·
CONTENT_ID `IV0000-FANC00001_00-PS4FANCONTROL000` · VERSION no `app/Makefile`.

## Como compilar

- **Windows (preferido), no Git Bash:** `bash tools/build_plugin_windows.sh` e depois
  `bash tools/build_windows.sh`. Usa o clang/lld do pip `ziglang`, os .exe do OpenOrbis e o .NET
  (para o PkgTool). Cache em `%LOCALAPPDATA%/ps4fc-build`. Saída:
  `app/PS4FanControl_v<VERSAO>.pkg` (validado).
- **WSL:** `bash build.sh` (OpenOrbis v0.5.2 para o app; toolchain do illusion0001 + GoldHEN SDK para o plugin).
- Instalar no PS4: Debug Settings > Package Installer, ou pelo FTP do GoldHEN (porta 2121).

## Como funciona tecnicamente

### Ventoinha (`fan_icc.h`)
- **Automático (confirmado):** `open("/dev/icc_fan")`, GET `0xC01C8F08` (28 bytes), troca só o byte 5
  (limite em °C), SET `0xC01C8F07` e GET de conferência. Se o GET falhar, usa 28 bytes zerados + byte 5.
  Créditos: TheoryWrong, Zer0xFF, Al-Azif. Ref.: https://gist.github.com/Zer0xFF/4aa38d836a5696ed1b6486bb8e782b4a
- O limite vale até o console ser **tirado da tomada** (sobrevive a desligar pelo botão). O padrão de
  fábrica é ~79–83 °C. Faixa permitida: **55–85 °C**, padrão **65**.
- **Fixo/curva (EXPERIMENTAL, não confirmado no PS4):** `0xC0068F05`, 6 bytes: `[2]` ventoinha = 0,
  `[4..5]` duty em Q10 little-endian (1024 = 100%). Leitura: `0xC0068F06`. Duty 0 = sem fixo (hipótese).
  Foi identificado só no PS5 (github.com/drakmor/fan_target).
- **Curva:** 5 pontos fixos em 50/58/65/72/78 °C (o usuário escolhe a % de cada um). A curva nunca desce
  e, a partir de 80 °C, é sempre 100%.
- **Proteção (fixo/curva):** APU ≥ 80 °C → 100%, e volta em ≤ 72 °C.
- Não há API conhecida para ler o RPM real. A tela mostra uma **estimativa** (`estimateFanPct`).

### Configuração (`/data/GoldHEN/fan_threshold.txt`)
Na 1ª linha vai o limite. Depois vêm `mode=auto|manual|curve`, `duty=`, `curve=a,b,c,d,e`, `verbose=`,
`notify=`, `history=` e `exclude=CUSA...,...`. O formato antigo (só o número) continua compatível.

### Plugin (`plugin/fan_threshold/source/main.c`)
- Usa o GoldHEN Plugin SDK + `plugin_common.h` do repositório GoldHEN_Plugins.
- Os plugins do GoldHEN **não** rodam no boot. Eles são carregados dentro de cada jogo/app que abre,
  conforme o `/data/GoldHEN/plugins.ini` (`[default]` = todos). Uma linha que começa com `;` é comentário
  (desligada), e a seção `[settings]` traz opções, não plugins.
- O usuário precisa ativar "Plugins" no menu do GoldHEN (2.3 ou mais novo).
- Nos modos fixo/curva, a thread `fan_watchdog` lê a temperatura a cada 3 s e manda a %. Se não
  conseguir ler ou enviar, desliga o modo (duty 0) e fica no automático.
- `sceKernelGetCpuTemperature` está nos stubs do libkernel (só falta no header). `localtime_r` não
  existe no libc do PS4: use `localtime`.

### App (`app/fancontrol/main.cpp`)
- Tela de 1920x1080. O texto é **só ASCII** (o "°" é um anel desenhado por `drawDegree`).
- Pede acesso total com a **syscall 500** do GoldHEN (cmd 2 = jailbreak, cmd 3 = unjailbreak), via asm inline.
- Controles: **L2/R2** trocam de tela. Na tela VENTOINHA: L1/R1 = modo; direcional ou analógico = ajuste
  (na curva: esquerda/direita escolhe o ponto, cima/baixo ±5%); X = salva, instala e aplica;
  Quadrado = desinstala; Triângulo = log; O = sai.
- Na tela PLUGINS, X liga/desliga o plugin (coloca ou tira o `;`), com backup em `plugins.ini.bak`.
- O DIAGNÓSTICO tem passos com pergunta "ouviu mudar?" e grava em `/data/GoldHEN/fan_diag.txt`.
- Logs: `fan_control_log.txt` (app), `fan_threshold_log.txt` (plugin) e `fan_diag.txt`, todos em
  `/data/GoldHEN`. O usuário pega por FTP.

## Regras para este projeto
- Não deixar configurar abaixo de 55 °C, porque a ventoinha passa a rodar no máximo o tempo todo.
- Fixo/curva: mínimo **30%**, e a proteção de 80 °C → 100% fica sempre ligada. Continuam marcados como
  EXPERIMENTAIS até serem confirmados no console do usuário.
- No plugin (que roda dentro dos jogos): nada de jailbreak longo. Se precisar, usar só um jailbreak curto
  e somente quando não houver alternativa.
- O texto da tela do app fica só em ASCII.
- **Git local:** registrar cada alteração ou ajuste em commits locais (pedido do usuário). Não fazer
  push nem publicar nada sem o usuário pedir.
- Antes de entregar, compilar (plugin + app) e conferir as prévias em `docs/`.

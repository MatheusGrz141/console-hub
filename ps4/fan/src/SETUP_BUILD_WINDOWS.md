# Como compilar o PS4 Fan Control em um PC Windows

Há dois jeitos:

- **Só o app, sem WSL (mais rápido):** abra o Git Bash na pasta do projeto e rode
  `bash tools/build_windows.sh`. Ele baixa sozinho o que precisa (toolchain do OpenOrbis
  e clang/lld pelo pacote `ziglang` do pip) para `%LOCALAPPDATA%\ps4fc-build`, gera e valida
  o `.pkg` em `app/` e atualiza a prévia da tela em `docs/`. Precisa de Python e do .NET instalados.
  Ele não compila o plugin: usa o `app/assets/misc/fan_threshold.prx` que já existe. Para
  recompilar o plugin no Windows, rode antes `bash tools/build_plugin_windows.sh` (usa o toolchain
  do illusion0001, que também traz `create-fself.exe`).
- **Tudo (app + plugin), via WSL:** passo a passo abaixo.

## 1. Instalar o WSL + Ubuntu

1. Abra o **PowerShell como administrador** e rode:
   ```
   wsl --install -d Ubuntu
   ```
2. **Reinicie o PC.**
   - Da primeira vez, o comando costuma só ativar os recursos do Windows (WSL e Plataforma de
     Máquina Virtual). Depois do reinício o Ubuntu é **baixado de novo**. Isso é normal, deixe terminar.
   - Se o Ubuntu não abrir sozinho após o reinício, rode `wsl --install -d Ubuntu` de novo
     ou abra "Ubuntu" no menu Iniciar.
3. Na primeira abertura do Ubuntu, crie um **usuário** e uma **senha** (a senha é pedida pelo `sudo`).
4. Confira no PowerShell:
   ```
   wsl -l -v
   ```
   Deve aparecer `Ubuntu   Running   2` (ou `Stopped`, também serve).

## 2. Instalar as dependências (no terminal do Ubuntu)

```
sudo apt-get update && sudo apt-get install -y clang lld llvm make git curl libicu-dev dos2unix
```

O `build.sh` só chama o `sudo` se faltar alguma dessas dependências. Instalando antes, ele não
pede senha durante o build.

## 3. Rodar o build

**Jeito fácil:** dê dois cliques em **`build.bat`** na raiz do projeto. Ele roda o build no
WSL, mostra se deu certo ou errado e abre a pasta `app\` com o `.pkg`. Funciona em qualquer
drive ou pasta.

**Pelo terminal:**

O caminho do Windows vira `/mnt/<letra do drive>/...` dentro do WSL. Por exemplo, se o projeto
estiver em `F:\ps4 fan control`:

```
wsl bash "/mnt/f/ps4 fan control/build.sh"
```

(ou, já dentro do Ubuntu: `bash "/mnt/f/ps4 fan control/build.sh"`)

O script:
- baixa os toolchains (o do OpenOrbis v0.5.2 e o do illusion0001), o GoldHEN Plugins SDK e o
  GoldHEN_Plugins para `~/ps4fc-build`;
- compila o plugin `fan_threshold.prx` e o copia para `app/assets/misc/`;
- compila o app e gera o `.pkg` dentro de `app/`.

Se aparecer o erro `$'\r': command not found`, o arquivo está com quebra de linha do Windows. Converta com:
```
dos2unix "/mnt/f/ps4 fan control/build.sh"
```

## 4. Instalar no PS4

- Copie o `.pkg` gerado em `app/` para um pendrive (FAT32/exFAT) e instale pelo
  **Debug Settings > Package Installer**, ou envie pelo FTP do GoldHEN (porta 2121).
- No menu do GoldHEN, ative **Plugins** (GoldHEN 2.3 ou mais novo).

## 5. Logs de debug (para mandar quando algo der errado)

Pegue os arquivos pelo FTP do GoldHEN (porta 2121), por exemplo com o FileZilla no IP do PS4:

| Arquivo | Quem grava | Quando |
|---|---|---|
| `/data/GoldHEN/fan_control_log.txt` | app (se falhar, vai para `/data/fan_control_log.txt`) | a cada ação no app; o arquivo é reescrito em cada abertura do app |
| `/data/GoldHEN/fan_threshold_log.txt` | plugin | toda vez que um jogo abre; acumula, e recomeça quando passa de 64 KB |

- O app também mostra as últimas linhas do log no lado direito da tela. No topo do painel aparece
  se ele conseguiu ou não salvar o arquivo.
- Se o plugin falhar, a notificação diz `Fan Threshold: FALHOU (jb=...)`.

## Notas / problemas encontrados

Erros que apareceram no primeiro build (2026-11-25). Todos já foram corrigidos no `build.sh` e no
projeto, então em outro PC não devem se repetir:

| Erro | Causa | Correção |
|---|---|---|
| `ld.lld: cannot open output file .../bin/plugins/elf_final/...` | a pasta de saída do GoldHEN_Plugins não existe | o `build.sh` cria `bin/plugins/elf_final` e `prx_final` |
| `Couldn't find a valid ICU package` | o PkgTool.Core usa um .NET antigo que não reconhece o ICU do Ubuntu novo | `export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1` |
| `No usable version of libssl was found` | o .NET antigo precisa da libssl1.1, que o Ubuntu 22+ não tem | o `build.sh` baixa o `.deb` da libssl1.1 do Ubuntu 20.04, extrai em `~/ps4fc-build/ssl11` (sem sudo) e usa via `LD_LIBRARY_PATH` |
| `undefined symbol: __errno_location` (plugin) | o `errno` do `<errno.h>` do toolchain do plugin aponta para a glibc | o plugin usa `*__error()` do libkernel (macro `ERRNO`) |
| `Sequence contains no elements ... PfsProperties.FindDir` | o `create-gp4` só conhece pastas fixas (`assets/fonts`, `assets/misc`, ...) | o `.prx` foi movido de `assets/plugin/` para **`assets/misc/`** |
| Parâmetros da ventoinha com "lixo" (v1.00–1.10) | o ioctl `0xC01C8F07` lê 28 bytes, mas o buffer tinha 10 (o kernel lia 18 bytes da memória ao lado) | v1.20: buffer de 28 bytes, lê-altera-grava (`fan_icc.h`). Tire o PS4 da tomada uma vez para limpar |
| Letras pixeladas e controle travado/lento (v1.00) | o pixel da fonte era lido como `char` com sinal (bordas com cor errada) e a tela era desenhada pixel a pixel direto na memória de vídeo, com as letras renderizadas de novo a cada quadro | v1.10: backbuffer na RAM, cache de letras, anti-aliasing correto, `-O2` e repetição do controle por tempo |
| PKG instala, mas o PS4 diz **"arquivo/dados corrompidos"** e o app nem abre | o loader do PS4 retail exige `sce_module/libc.prx` e `sce_module/libSceFios2.prx` dentro do pacote, e o PKG saiu sem eles | o Makefile copia os stubs de `$OO_PS4_TOOLCHAIN/samples/*/sce_module/` para `app/sce_module/` (se não achar, o make para com erro) |

Saída final esperada: `PRONTO: .../app/PS4FanControl_v<VERSAO>.pkg` (~6,5 MB).
Para rodar a partir do Git Bash do Windows, use `MSYS_NO_PATHCONV=1 wsl.exe bash "/mnt/f/..."`.

### Conferir um PKG sem WSL (Windows)

O toolchain v0.5.2 tem `bin/windows/PkgTool.Core.exe`. Com o .NET instalado, ele roda assim:
```
set DOTNET_ROLL_FORWARD=Major
PkgTool.Core.exe pkg_validate  PS4FanControl_v1.50.pkg
PkgTool.Core.exe pkg_makegp4   PS4FanControl_v1.50.pkg pasta_saida
```
O `pkg_makegp4` extrai tudo. Confira se existem `sce_module/libc.prx` e `sce_module/libSceFios2.prx`.

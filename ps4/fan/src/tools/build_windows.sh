#!/usr/bin/env bash
# =============================================================================
# Build do APP (.pkg) direto no Windows, SEM WSL. Rodar no Git Bash:
#   bash tools/build_windows.sh
#
# Usa:
#   - clang + ld.lld do pacote "ziglang" do pip (instalado num venv proprio);
#   - os binarios Windows do OpenOrbis v0.5.2 (create-fself.exe, PkgTool.Core.exe).
#     O PkgTool precisa do .NET instalado (qualquer versao >= 3; usamos roll-forward).
#
# O PLUGIN (.prx) NAO e compilado aqui: o script usa o app/assets/misc/fan_threshold.prx
# que ja existe (gerado pelo build.sh no WSL). Se mudar o plugin, rode o build.sh.
#
# Tambem gera a previa da tela em docs/tela_simulada*.png (tools/sim).
# =============================================================================
set -euo pipefail
export DOTNET_ROLL_FORWARD=Major   # PkgTool.Core e .NET 3.0; roda no .NET mais novo

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
APP="$ROOT/app"
WORK="${PS4FC_WORK:-$(cygpath -u "$LOCALAPPDATA")/ps4fc-build}"
mkdir -p "$WORK"

PYTHON="$(command -v python || command -v python3)"
command -v dotnet >/dev/null || { echo "ERRO: instale o .NET (https://dotnet.microsoft.com)"; exit 1; }

echo "== Toolchain OpenOrbis v0.5.2 (so a parte necessaria) =="
TC="$WORK/oo/OpenOrbis/PS4Toolchain"
if [ ! -f "$TC/link.x" ]; then
  mkdir -p "$WORK/oo"
  curl -fL -o "$WORK/oo/tc.tar.gz" https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/download/v0.5.2/v0.5.2.tar.gz
  tar xzf "$WORK/oo/tc.tar.gz" -C "$WORK/oo" \
    OpenOrbis/PS4Toolchain/include OpenOrbis/PS4Toolchain/lib OpenOrbis/PS4Toolchain/link.x \
    OpenOrbis/PS4Toolchain/bin/windows \
    OpenOrbis/PS4Toolchain/samples/font/sce_module OpenOrbis/PS4Toolchain/samples/font/sce_sys/about
  rm -f "$WORK/oo/tc.tar.gz"
fi
TCW="$(cygpath -w "$TC")"
BINW="$TC/bin/windows"

echo "== clang/lld (pip ziglang) =="
if [ ! -x "$WORK/venv/Scripts/python" ]; then
  "$PYTHON" -m venv "$WORK/venv"
  "$WORK/venv/Scripts/python" -m pip install -q ziglang==0.17.1
fi
ZIG=("$WORK/venv/Scripts/python" -m ziglang)

# Metadados lidos do app/Makefile (fonte unica da verdade)
mk() { sed -n "s/^$1 *:= *//p" "$APP/Makefile" | head -n1; }
TITLE="$(mk TITLE)"; VERSION="$(mk VERSION)"; TITLE_ID="$(mk TITLE_ID)"; CONTENT_ID="$(mk CONTENT_ID)"
echo "   $TITLE $VERSION ($CONTENT_ID)"

echo "== Compilando =="
OBJ="$WORK/obj"; rm -rf "$OBJ"; mkdir -p "$OBJ"
for f in "$APP"/fancontrol/*.cpp; do
  echo "   $(basename "$f")"
  "${ZIG[@]}" clang --driver-mode=g++ --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -O2 -Wall \
    -c -DGRAPHICS_USES_FONT -I"$ROOT/plugin/fan_threshold/include" \
    -isysroot "$TC" -isystem "$TC/include" -isystem "$TC/include/c++/v1" \
    -o "$OBJ/$(basename "${f%.cpp}").o" "$f"
done

echo "== Linkando + eboot.bin =="
"${ZIG[@]}" ld.lld "$OBJ"/*.o -o "$OBJ/fancontrol.elf" -m elf_x86_64 -pie --script "$TC/link.x" --eh-frame-hdr \
  -L"$TC/lib" -lc -lkernel -lc++ -lSceVideoOut -lSceSysmodule -lSceFreeType -lScePad -lSceUserService \
  -lSceSystemService "$TC/lib/crt1.o"

STAGE="$WORK/stage"; rm -rf "$STAGE"; mkdir -p "$STAGE/sce_sys/about" "$STAGE/sce_module"
( cd "$STAGE" && OO_PS4_TOOLCHAIN="$TCW" "$BINW/create-fself.exe" -in="$(cygpath -w "$OBJ/fancontrol.elf")" \
    -out="$(cygpath -w "$OBJ/fancontrol.oelf")" --eboot "eboot.bin" --paid 0x3800000000000011 >/dev/null )

echo "== Montando o conteudo do pacote =="
cp "$APP/sce_sys/icon0.png" "$STAGE/sce_sys/"
cp "$TC/samples/font/sce_sys/about/right.sprx" "$STAGE/sce_sys/about/"
# OBRIGATORIOS: sem eles o PS4 diz "dados corrompidos" (ver SETUP_BUILD_WINDOWS.md)
cp "$TC/samples/font/sce_module/libc.prx" "$TC/samples/font/sce_module/libSceFios2.prx" "$STAGE/sce_module/"
[ -f "$APP/assets/misc/fan_threshold.prx" ] || { echo "ERRO: falta app/assets/misc/fan_threshold.prx (rode o build.sh no WSL)"; exit 1; }
mkdir -p "$STAGE/assets/fonts" "$STAGE/assets/misc"
cp "$APP"/assets/fonts/*.ttf "$APP"/assets/fonts/*.txt "$STAGE/assets/fonts/"
cp "$APP/assets/misc/fan_threshold.prx" "$STAGE/assets/misc/"

SFO="$(cygpath -w "$STAGE/sce_sys/param.sfo")"
PKGTOOL="$BINW/PkgTool.Core.exe"
"$PKGTOOL" sfo_new "$SFO"
set_sfo() { "$PKGTOOL" sfo_setentry "$SFO" "$1" --type "$2" --maxsize "$3" --value "$4"; }
set_sfo APP_TYPE Integer 4 1
set_sfo APP_VER Utf8 8 "$VERSION"
set_sfo ATTRIBUTE Integer 4 0
set_sfo CATEGORY Utf8 4 gd
set_sfo CONTENT_ID Utf8 48 "$CONTENT_ID"
set_sfo DOWNLOAD_DATA_SIZE Integer 4 0
set_sfo SYSTEM_VER Integer 4 0
set_sfo TITLE Utf8 128 "$TITLE"
set_sfo TITLE_ID Utf8 12 "$TITLE_ID"
set_sfo VERSION Utf8 8 "$VERSION"

# pkg.gp4: a "receita" do pacote (lista de arquivos e pastas), igual ao create-gp4 gera
NOW="$(date '+%Y-%m-%d %H:%M:%S')"; TODAY="$(date '+%Y-%m-%d')"
{
  echo '<?xml version="1.0" encoding="utf-8"?>'
  echo '<psproject xmlns:xsi="http://www.w3.org/2001/XMLSchema-instance" xmlns:xsd="http://www.w3.org/2001/XMLSchema" fmt="gp4" version="1000">'
  echo '  <volume>'
  echo '    <volume_type>pkg_ps4_app</volume_type>'
  echo "    <volume_ts>$NOW</volume_ts>"
  echo "    <package content_id=\"$CONTENT_ID\" passcode=\"00000000000000000000000000000000\" storage_type=\"digital50\" app_type=\"full\" c_date=\"$TODAY\" />"
  echo '    <chunk_info chunk_count="1" scenario_count="1">'
  echo '      <chunks><chunk id="0" layer_no="0" label="Chunk #0" /></chunks>'
  echo '      <scenarios default_id="0"><scenario id="0" type="sp" initial_chunk_count="1" label="Scenario #0">0</scenario></scenarios>'
  echo '    </chunk_info>'
  echo '  </volume>'
  echo '  <files img_no="0">'
  ( cd "$STAGE" && find . -type f ! -name pkg.gp4 | sed 's#^\./##' | sort ) | while read -r p; do
    echo "    <file targ_path=\"$p\" orig_path=\"$p\" />"
  done
  echo '  </files>'
  echo '  <rootdir>'
  echo '    <dir targ_name="sce_sys"><dir targ_name="about" /></dir>'
  echo '    <dir targ_name="sce_module" />'
  echo '    <dir targ_name="assets"><dir targ_name="fonts" /><dir targ_name="misc" /></dir>'
  echo '  </rootdir>'
  echo '</psproject>'
} > "$STAGE/pkg.gp4"

echo "== Gerando o .pkg =="
OUT="$WORK/out"; rm -rf "$OUT"; mkdir -p "$OUT"
( cd "$STAGE" && "$PKGTOOL" pkg_build pkg.gp4 "$(cygpath -w "$OUT")" >/dev/null )
PKG="$OUT/$CONTENT_ID.pkg"
BAD="$("$PKGTOOL" pkg_validate "$(cygpath -w "$PKG")" | grep -v '^\[OK\]' || true)"
[ -z "$BAD" ] || { echo "ERRO na validacao do pkg:"; echo "$BAD"; exit 1; }
# nome final com a versao (o PS4 nao liga para o nome do arquivo)
FINAL="$APP/PS4FanControl_v$VERSION.pkg"
cp "$PKG" "$FINAL"
rm -f "$APP/$CONTENT_ID.pkg"   # nome antigo, sem versao

echo "== Previa da tela (docs/tela_simulada*.png) =="
"${ZIG[@]}" c++ -O2 -std=c++17 -o "$WORK/sim.exe" "$ROOT/tools/sim/sim.cpp" "$ROOT/tools/sim/platform_host.cpp" \
  "$APP/fancontrol/graphics.cpp" "$APP/fancontrol/ui.cpp" 2>/dev/null \
  && "$WORK/sim.exe" "$APP/assets/fonts/Gontserrat-Regular.ttf" "$ROOT/docs" \
  || echo "   (simulador falhou; o pkg foi gerado mesmo assim)"

echo
echo "PRONTO: $FINAL (validado)"

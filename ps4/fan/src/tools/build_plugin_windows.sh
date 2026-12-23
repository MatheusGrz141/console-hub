#!/usr/bin/env bash
# =============================================================================
# Build do PLUGIN (fan_threshold.prx) no Windows, SEM WSL. Rodar no Git Bash:
#   bash tools/build_plugin_windows.sh
#
# Reproduz os Makefiles do GoldHEN_Plugins_SDK e do plugin, mas com:
#   - clang + ld.lld do pip "ziglang";
#   - o toolchain do illusion0001 (o mesmo do CI do GoldHEN), que traz create-fself.exe.
# Saida: app/assets/misc/fan_threshold.prx (depois rode tools/build_windows.sh p/ gerar o pkg)
# =============================================================================
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
WORK="${PS4FC_WORK:-$(cygpath -u "$LOCALAPPDATA")/ps4fc-build}"
mkdir -p "$WORK"
PYTHON="$(command -v python || command -v python3)"

echo "== Toolchain do plugin (illusion0001) =="
TC="$WORK/ill/OpenOrbis/PS4Toolchain"
if [ ! -f "$TC/link.x" ]; then
  mkdir -p "$WORK/ill"
  curl -fL -o "$WORK/ill/tc.tar.gz" https://github.com/illusion0001/OpenOrbis-PS4-Toolchain/releases/latest/download/toolchain.tar.gz
  tar xzf "$WORK/ill/tc.tar.gz" -C "$WORK/ill" OpenOrbis/PS4Toolchain/include OpenOrbis/PS4Toolchain/lib \
    OpenOrbis/PS4Toolchain/link.x OpenOrbis/PS4Toolchain/bin/windows
  rm -f "$WORK/ill/tc.tar.gz"
fi

echo "== GoldHEN SDK + GoldHEN_Plugins (common/) =="
SDK="$WORK/gh/GoldHEN_Plugins_SDK-main"
GHP="$WORK/gh/GoldHEN_Plugins_Repository-main"
mkdir -p "$WORK/gh"
[ -d "$SDK" ] || curl -fsSL https://codeload.github.com/GoldHEN/GoldHEN_Plugins_SDK/tar.gz/refs/heads/main | tar xz -C "$WORK/gh"
[ -d "$GHP" ] || curl -fsSL https://codeload.github.com/GoldHEN/GoldHEN_Plugins/tar.gz/refs/heads/main | tar xz -C "$WORK/gh"

echo "== clang/lld (pip ziglang) =="
if [ ! -x "$WORK/venv/Scripts/python" ]; then
  "$PYTHON" -m venv "$WORK/venv"
  "$WORK/venv/Scripts/python" -m pip install -q ziglang==0.17.1
fi
ZIG=("$WORK/venv/Scripts/python" -m ziglang)
CC=("${ZIG[@]}" clang)

echo "== SDK: crtprx.o + libGoldHEN_Hook.a =="
if [ ! -f "$SDK/libGoldHEN_Hook.a" ]; then
  mkdir -p "$SDK/build"
  "${CC[@]}" -target x86_64-pc-linux-gnu -ffreestanding -nostdlib -fno-builtin -fPIC -isysroot "$TC" \
    -isystem "$TC/include" -c "$SDK/crt/crtprx.c" -o "$SDK/build/crtprx.o"
  for f in "$SDK"/source/*.c; do
    "${CC[@]}" --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -c -DDEBUG=0 -D__USE_KLOG__ \
      -isysroot "$TC" -isystem "$TC/include" -I"$SDK/include" -o "$SDK/build/$(basename "${f%.c}").o" "$f"
  done
  "${ZIG[@]}" ar --format=bsd rcs "$SDK/libGoldHEN_Hook.a" "$SDK/build/crtprx.o" "$SDK"/build/[!c]*.o
fi

echo "== Plugin =="
SRC="$ROOT/plugin/fan_threshold/source"
OBJ="$WORK/plugin_obj"; rm -rf "$OBJ"; mkdir -p "$OBJ"
# o Makefile do plugin gera common/git_ver.h com dados do git; aqui vai um fixo
cat > "$GHP/common/git_ver.h" <<'EOF'
#define GIT_COMMIT "local"
#define GIT_VER "local"
#define GIT_NUM 0
#define BUILD_DATE "local"
EOF
PFLAGS=(-D__FINAL__=1 -D__USE_PRINTF__ -Wall --target=x86_64-pc-freebsd12-elf -fPIC -funwind-tables -c
        -isysroot "$TC" -isystem "$TC/include" -I"$SDK/include" -I"$ROOT/plugin/fan_threshold/include" -I"$GHP/common")
"${CC[@]}" "${PFLAGS[@]}" -o "$OBJ/plugin_common.o" "$GHP/common/plugin_common.c"
for f in "$SRC"/*.c; do
  echo "   $(basename "$f")"
  "${CC[@]}" "${PFLAGS[@]}" -o "$OBJ/$(basename "${f%.c}").o" "$f"
done
"${ZIG[@]}" ld.lld "$SDK/build/crtprx.o" "$OBJ"/*.o -o "$OBJ/fan_threshold.elf" -m elf_x86_64 -pie \
  --script "$TC/link.x" -e _init --eh-frame-hdr -L"$TC/lib" -L"$SDK" \
  -lSceLibcInternal -lGoldHEN_Hook -lkernel -lSceSysmodule
( cd "$OBJ" && OO_PS4_TOOLCHAIN="$(cygpath -w "$TC")" "$TC/bin/windows/create-fself.exe" \
    -in="$(cygpath -w "$OBJ/fan_threshold.elf")" -out="$(cygpath -w "$OBJ/fan_threshold.oelf")" \
    --lib="$(cygpath -w "$OBJ/fan_threshold.prx")" --paid 0x3800000000000011 >/dev/null )

OUT="${PLUGIN_OUT:-$ROOT/app/assets/misc/fan_threshold.prx}"
cp "$OBJ/fan_threshold.prx" "$OUT"
echo
echo "PRONTO: $OUT ($(wc -c < "$OUT") bytes)"

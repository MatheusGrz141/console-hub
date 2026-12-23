#!/usr/bin/env bash
# Build local completo (rodar dentro do WSL/Ubuntu):
#   bash build.sh
# Gera app/PS4FanControl_v<VERSAO>.pkg (versao lida do app/Makefile)
set -euo pipefail
# PkgTool.Core (.NET antigo) nao reconhece o ICU do Ubuntu novo
export DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1

ROOT="$(cd "$(dirname "$0")" && pwd)"
WORK="$HOME/ps4fc-build"          # fora de /mnt/c: mais rapido e sem problema de permissao
mkdir -p "$WORK"
cd "$WORK"

echo "== Dependencias =="
if ! command -v clang >/dev/null || ! command -v ld.lld >/dev/null || ! dpkg -s libicu-dev >/dev/null 2>&1; then
  sudo apt-get update
  sudo apt-get install -y clang lld llvm make git curl libicu-dev
fi

echo "== libssl1.1 local (PkgTool.Core precisa; Ubuntu novo nao tem) =="
if [ ! -f ssl11/usr/lib/x86_64-linux-gnu/libssl.so.1.1 ]; then
  POOL=http://security.ubuntu.com/ubuntu/pool/main/o/openssl/
  DEB=$(curl -fsSL "$POOL" | grep -o 'libssl1.1_1.1.1f[^<>"]*amd64.deb' | sort -uV | tail -1)
  curl -fsSL "$POOL$DEB" -o libssl11.deb
  dpkg-deb -x libssl11.deb ssl11
fi
export LD_LIBRARY_PATH="$WORK/ssl11/usr/lib/x86_64-linux-gnu${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"

echo "== Toolchain do plugin (illusion0001) =="
if [ ! -d plugin-tc ]; then
  mkdir plugin-tc
  curl -fsSL https://github.com/illusion0001/OpenOrbis-PS4-Toolchain/releases/latest/download/toolchain.tar.gz | tar xz -C plugin-tc
fi
PLUGIN_TC=$(dirname "$(find "$WORK/plugin-tc" -name link.x | head -n1)")

echo "== Toolchain do app (OpenOrbis v0.5.2) =="
if [ ! -d app-tc ]; then
  mkdir app-tc
  curl -fsSL https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/download/v0.5.2/v0.5.2.tar.gz | tar xz -C app-tc
fi
APP_TC=$(dirname "$(find "$WORK/app-tc" -name link.x | head -n1)")
chmod +x "$APP_TC"/bin/linux/* "$PLUGIN_TC"/bin/linux/* || true

echo "== GoldHEN SDK + base de plugins =="
[ -d SDK ] || git clone --depth 1 https://github.com/GoldHEN/GoldHEN_Plugins_SDK SDK
[ -d GoldHEN_Plugins ] || git clone --depth 1 https://github.com/GoldHEN/GoldHEN_Plugins

export GOLDHEN_SDK="$WORK/SDK"
OO_PS4_TOOLCHAIN="$PLUGIN_TC" make -C SDK install

echo "== Plugin =="
rm -rf GoldHEN_Plugins/plugin_src/fan_threshold
cp -r "$ROOT/plugin/fan_threshold" GoldHEN_Plugins/plugin_src/
mkdir -p GoldHEN_Plugins/bin/plugins/elf_final GoldHEN_Plugins/bin/plugins/prx_final
( cd GoldHEN_Plugins/plugin_src/fan_threshold && OO_PS4_TOOLCHAIN="$PLUGIN_TC" make )
PRX="$WORK/GoldHEN_Plugins/bin/plugins/prx_final/fan_threshold.prx"
ls -la "$PRX"

echo "== App / PKG =="
rm -rf app && cp -r "$ROOT/app" app
# o app usa os headers compartilhados do plugin (../plugin/fan_threshold/include)
rm -rf plugin && mkdir -p plugin/fan_threshold && cp -r "$ROOT/plugin/fan_threshold/include" plugin/fan_threshold/
cp "$PRX" app/assets/misc/
( cd app && OO_PS4_TOOLCHAIN="$APP_TC" make )

VERSION="$(sed -n 's/^VERSION *:= *//p' "$ROOT/app/Makefile" | head -n1)"
cp app/*.pkg "$ROOT/app/PS4FanControl_v$VERSION.pkg"
rm -f "$ROOT/app/IV0000-FANC00001_00-PS4FANCONTROL000.pkg"   # nome antigo, sem versao
cp "$PRX" "$ROOT/app/assets/misc/"
echo
echo "PRONTO: $ROOT/app/PS4FanControl_v$VERSION.pkg"

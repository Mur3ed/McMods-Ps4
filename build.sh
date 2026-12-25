#!/usr/bin/env bash
# Compila McMods.pkg en Ubuntu 22.04/24.04 (o WSL). Uso:  ./build.sh
set -e
cd "$(dirname "$0")"
VERSION="$(cat VERSION)"
CATALOG_URL="https://raw.githubusercontent.com/Mur3ed/McMods-Catalog/main/catalog.json"   # si no existe, la app usa el catalogo original de Y4LL
TC="$PWD/.toolchain"

if ! command -v clang >/dev/null || ! command -v dotnet >/dev/null; then
  echo ">> Instalando compilador y .NET (pide sudo)..."
  sudo apt-get update
  sudo apt-get install -y --no-install-recommends clang lld make python3 curl libicu-dev libssl-dev dotnet-runtime-8.0
fi
if [ ! -d "$TC/OpenOrbis" ] && [ ! -f "$TC/link.x" ]; then
  echo ">> Descargando OpenOrbis toolchain v0.5.4..."
  mkdir -p "$TC"
  curl -L -o /tmp/oo.tar.gz https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain/releases/download/v0.5.4/toolchain-llvm-18.tar.gz
  tar -xzf /tmp/oo.tar.gz -C "$TC"
  [ -f "$TC/link.x" ] || { inner=$(dirname "$(find "$TC" -name link.x | head -1)"); cp -a "$inner"/. "$TC"/; }
  chmod +x "$TC"/bin/linux/*
fi
# PkgTool.Core necesita OpenSSL 1.1 (en Ubuntu 24.04 ya no existe): se descarga una copia local
if [ ! -f "$TC/ssl11/usr/lib/x86_64-linux-gnu/libssl.so.1.1" ]; then
  mkdir -p "$TC/ssl11"
  curl -L -o /tmp/libssl1.1.deb http://security.ubuntu.com/ubuntu/pool/main/o/openssl/libssl1.1_1.1.1f-1ubuntu2.24_amd64.deb
  dpkg -x /tmp/libssl1.1.deb "$TC/ssl11"
fi
export OO_PS4_TOOLCHAIN="$TC" DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1 CLR_OPENSSL_VERSION_OVERRIDE=1.1
export LD_LIBRARY_PATH="$TC/ssl11/usr/lib/x86_64-linux-gnu:$LD_LIBRARY_PATH"
cd app
rm -f sce_sys/param.sfo pkg.gp4 eboot.bin ./*.pkg; rm -rf build
make VERSION="$VERSION" CATALOG_URL="$CATALOG_URL"
cp ./*.pkg ../McMods.pkg
echo ">> Listo: McMods.pkg (version $VERSION)"

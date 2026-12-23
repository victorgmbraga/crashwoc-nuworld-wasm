#!/bin/sh
# Installs the web build's toolchain into .web-toolchain/: nothing outside the checkout changes.
set -eu
EMSDK_VERSION=6.0.12
cd "$(dirname "$0")/../.."
[ -d .web-toolchain/emsdk ] || git clone --depth 1 https://github.com/emscripten-core/emsdk .web-toolchain/emsdk
if [ ! -f ".web-toolchain/installed-$EMSDK_VERSION" ]; then
  git -C .web-toolchain/emsdk pull --ff-only --quiet || true
  .web-toolchain/emsdk/emsdk install "$EMSDK_VERSION"
  .web-toolchain/emsdk/emsdk activate "$EMSDK_VERSION"
  touch ".web-toolchain/installed-$EMSDK_VERSION"
fi
[ -x .web-toolchain/venv/bin/python3 ] || python3 -m venv .web-toolchain/venv
.web-toolchain/venv/bin/python3 -m pip install --quiet -r tools/requirements.txt cmake ninja
git submodule update --init
echo "Ready: tools/web/build.sh"

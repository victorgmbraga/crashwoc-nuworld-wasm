#!/bin/sh
# tools/web/build.sh [release|debug] [target...]: the web version ends up in build/web-<config>/web.
set -eu
cd "$(dirname "$0")/../.."
config=release
case "${1-}" in release|debug) config=$1; shift ;; esac
if [ ! -d .web-toolchain/venv ]; then
  echo "run tools/web/setup.sh first" >&2
  exit 1
fi
# Not emsdk_env.sh: it does not find itself in every shell.
EMSDK="$PWD/.web-toolchain/emsdk"
NODE=$(echo "$EMSDK"/node/*/bin) # runs the tests
PATH="$PWD/.web-toolchain/venv/bin:$EMSDK/upstream/emscripten:$NODE:$PATH"
export PATH EMSDK
cmake --preset "web-$config"
[ $# -gt 0 ] || set -- nuworld_web
cmake --build --preset "web-$config" --target "$@"

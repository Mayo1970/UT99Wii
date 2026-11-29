#!/bin/sh
# Runs make by default, or cmake/ctest/powerpc-eabi-* with the rest of the args; `--` runs the rest as a raw command.
# MSYS_NO_PATHCONV stops Git Bash from rewriting /src on Windows.
set -e
IMAGE="${UT99WII_IMAGE:-devkitpro/devkitppc:20261102}"
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
TOOLPATH=/opt/devkitpro/devkitPPC/bin:/opt/devkitpro/tools/bin:/usr/local/sbin:/usr/local/bin:/usr/sbin:/usr/bin:/sbin:/bin
case "${1:-}" in
  cmake|ctest|powerpc-eabi-*) ;;
  --) shift ;;
  *) set -- make "$@" ;;
esac
MSYS_NO_PATHCONV=1 exec docker run --rm -e "PATH=$TOOLPATH" -v "$ROOT:/src" -w /src "$IMAGE" "$@"

#!/bin/sh
# UTW-11: exercises WiiDrv file, time, thread, config, and lifecycle paths in Dolphin.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DOLPHIN_IMAGE="${DOLPHIN_IMAGE:-ut99wii-dolphin:2506}"
TIMEOUT="${TIMEOUT:-900}"
OUT=build/wiidrv-test
winpath() { cygpath -w "$1" 2>/dev/null || echo "$1"; }
case $TIMEOUT in *[!0-9]*|'') echo "Invalid TIMEOUT" >&2; exit 2 ;; esac
[ -f "$ROOT/files/System/Core.u" ] || { echo "Missing files/System/Core.u" >&2; exit 2; }

rm -rf "$ROOT/$OUT"
mkdir -p "$ROOT/$OUT"

echo "== WiiDrv test build"
sh "$ROOT/tools/docker-make.sh" cmake -S Source -B build/wii-drv-test -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE=/src/Source/cmake/Wii.toolchain.cmake -DUT99WII_DRV_TEST=ON >/dev/null
sh "$ROOT/tools/docker-make.sh" cmake --build build/wii-drv-test --target UT99Wii >/dev/null

echo "== FAT32 SD image"
MSYS_NO_PATHCONV=1 docker build -q -t "$DOLPHIN_IMAGE" "$(winpath "$ROOT/tools/dolphin_docker")" >/dev/null
MSYS_NO_PATHCONV=1 docker run --rm -v "$(winpath "$ROOT"):/src" -w /src/files "$DOLPHIN_IMAGE" sh -c '
	set -e
	SD=/src/'"$OUT"'/sd.raw
	truncate -s 128M "$SD"
	mkfs.vfat -F 32 "$SD" >/dev/null
	export MTOOLS_SKIP_CHECK=1
	mmd -i "$SD" ::/apps ::/apps/ut99wii ::/apps/ut99wii/System
	for F in System/*.u System/*.int; do
		[ -f "$F" ] || continue
		mcopy -i "$SD" "$F" ::/apps/ut99wii/System/
	done
	mcopy -i "$SD" /src/packaging/wii/System/UnrealTournament.ini /src/packaging/wii/System/User.ini ::/apps/ut99wii/System/
'

mkdir -p "$ROOT/$OUT/user/Config"
printf '[Analytics]\nPermissionAsked = True\nEnabled = False\n' > "$ROOT/$OUT/user/Config/Dolphin.ini"
printf '[Logs]\nOSREPORT = True\n[Options]\nVerbosity = 2\nWriteToConsole = True\n' > "$ROOT/$OUT/user/Config/Logger.ini"
echo "== Dolphin WiiDrv test"
MSYS_NO_PATHCONV=1 docker run --rm --shm-size=4g -v "$(winpath "$ROOT"):/src" -w /src "$DOLPHIN_IMAGE" sh -c '
	LOG=/src/'"$OUT"'/dolphin.log
	: > "$LOG"
	dolphin-emu-nogui -p headless -u /src/'"$OUT"'/user \
		-C "Dolphin.Core.GFXBackend=Null" -C "Dolphin.DSP.Backend=No Audio Output" \
		-C "Dolphin.Core.WiiSDCard=True" -C "Dolphin.General.WiiSDCardPath=/src/'"$OUT"'/sd.raw" \
		-e /src/build/wii-drv-test/boot.dol > "$LOG" 2>&1 &
	PID=$!
	T=0
	while [ $T -lt '"$TIMEOUT"' ] && kill -0 $PID 2>/dev/null && ! grep -q "UT99Wii: exit" "$LOG"; do
		sleep 5; T=$((T+5))
	done
	kill -9 $PID 2>/dev/null || true
	wait $PID 2>/dev/null || true
'

# "UT99Wii: exit" prints after the unmount, so it proves the whole shutdown path.
if grep -q 'UTW_DRV_TEST PASS' "$ROOT/$OUT/dolphin.log" && grep -q 'UT99Wii: exit' "$ROOT/$OUT/dolphin.log" && ! grep -q 'heap check failed' "$ROOT/$OUT/dolphin.log"; then
	echo "wiidrv_test: PASS (file, time, threads, config, lifecycle)"
else
	grep 'UTW_DRV_TEST' "$ROOT/$OUT/dolphin.log" | tail -20 >&2 || true
	echo "wiidrv_test: FAIL (Dolphin test did not complete)" >&2
	exit 1
fi

#!/bin/sh
# UTW-15: runs the GXDrv drawing checks in Dolphin (Vulkan, real EFB and XFB copies).
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
IMAGE="${DOLPHIN_IMAGE:-ut99wii-dolphin:2506}"
TIMEOUT="${TIMEOUT:-300}"
OUT=build/wii-draw-test
winpath() { cygpath -w "$1" 2>/dev/null || echo "$1"; }
fail() { printf 'DRAW FAIL: %s\n' "$*"; exit 1; }

[ -s "$ROOT/files/System/Core.u" ] || fail "missing files/System/Core.u"

echo "== Wii draw test build"
sh "$ROOT/tools/docker-make.sh" cmake -S Source -B "$OUT" -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE=/src/Source/cmake/Wii.toolchain.cmake -DUT99WII_DRAW_TEST=ON >/dev/null \
	|| fail "configuration failed"
sh "$ROOT/tools/docker-make.sh" cmake --build "$OUT" --target UT99Wii >/dev/null \
	|| fail "build failed"
MSYS_NO_PATHCONV=1 docker build -q -t "$IMAGE" "$(winpath "$ROOT/tools/dolphin_docker")" >/dev/null \
	|| fail "Dolphin image build failed"

echo "== Dolphin draw test"
rm -f "$ROOT/$OUT/dolphin.log"
MSYS_NO_PATHCONV=1 docker run --rm --shm-size=4g -v "$(winpath "$ROOT"):/src" -w /src/files "$IMAGE" sh -c '
	OUT=/src/$1
	TIMEOUT=$2
	SD=/tmp/sd.raw
	U=/tmp/user
	mkdir -p $U/Config
	printf "[Analytics]\nPermissionAsked = True\nEnabled = False\n" > $U/Config/Dolphin.ini
	printf "[Logs]\nOSREPORT = True\n[Options]\nVerbosity = 2\nWriteToConsole = True\n" > $U/Config/Logger.ini
	truncate -s 256M $SD
	mkfs.vfat -F 32 $SD >/dev/null
	export MTOOLS_SKIP_CHECK=1
	mmd -i $SD ::/apps ::/apps/ut99wii ::/apps/ut99wii/System
	mcopy -i $SD System/*.u System/*.int /src/packaging/wii/System/UnrealTournament.ini \
		/src/packaging/wii/System/User.ini ::/apps/ut99wii/System/
	export VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json
	LOG=/tmp/dolphin.log
	: > $LOG
	dolphin-emu-nogui -p headless -u $U -C "Dolphin.DSP.Backend=No Audio Output" \
		-C Dolphin.Core.GFXBackend=Vulkan -C Graphics.Hacks.EFBAccessEnable=True \
		-C Graphics.Hacks.EFBToTextureEnable=False -C Graphics.Hacks.XFBToTextureEnable=False \
		-C Graphics.Hacks.DeferEFBCopies=False \
		-C Dolphin.Core.WiiSDCard=True -C Dolphin.General.WiiSDCardPath=$SD \
		-e $OUT/boot.dol > $LOG 2>&1 &
	PID=$!
	T=0
	while [ "$T" -lt "$TIMEOUT" ] && kill -0 "$PID" 2>/dev/null && ! grep -q "UT99Wii: exit" $LOG; do
		sleep 1
		T=$((T+1))
	done
	kill -9 "$PID" 2>/dev/null
	wait "$PID" 2>/dev/null
	cp $LOG "$OUT/dolphin.log"
' sh "$OUT" "$TIMEOUT"

LOG="$ROOT/$OUT/dolphin.log"
[ -f "$LOG" ] || fail "Dolphin log missing"
grep -a 'UTW_DRAW' "$LOG" | tr -d '\r'
grep -aq 'UT99Wii: exit' "$LOG" || fail "exit line missing"
grep -aq 'UTW_DRAW PASS' "$LOG" || fail "UTW_DRAW PASS line missing"
grep -aq 'UTW_DRAW .* FAIL' "$LOG" && fail "a check failed"
grep -aEiq 'Invalid (read|write)' "$LOG" && fail "invalid memory access"
echo "DRAW PASS"

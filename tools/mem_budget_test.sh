#!/bin/sh
# UTW-10: FWiiHeap host stress test, then memory use of the menu packages and three maps on the Wii (Dolphin).
# Needs retail data in files/ (never committed). MEM_TEST_TIMEOUT sets the Dolphin run time in seconds (default 900).
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
HOST_IMAGE=ut99wii-endian-host
DOLPHIN_IMAGE="${DOLPHIN_IMAGE:-ut99wii-dolphin:2506}"
TIMEOUT="${MEM_TEST_TIMEOUT:-900}"
case $TIMEOUT in *[!0-9]*|'') echo "Invalid MEM_TEST_TIMEOUT" >&2; exit 2 ;; esac
OUT=build/mem-budget
winpath() { cygpath -w "$1" 2>/dev/null || echo "$1"; }

for f in System/Core.u System/Engine.u System/BotPack.u System/UTMenu.u \
	"Maps/DM-Deck16][.unr" Maps/CTF-Coret.unr Maps/AS-HiSpeed.unr Maps/Entry.unr Maps/UT-Logo-Map.unr; do
	[ -f "$ROOT/files/$f" ] || { echo "Missing files/$f" >&2; exit 2; }
done
for d in Textures Sounds Music; do
	[ -d "$ROOT/files/$d" ] || { echo "Missing files/$d" >&2; exit 2; }
done
rm -rf "$ROOT/$OUT"
mkdir -p "$ROOT/$OUT"

echo "== host FWiiHeap stress test"
MSYS_NO_PATHCONV=1 docker build -q -t "$HOST_IMAGE" "$(winpath "$ROOT/tools/endian_host_docker")" >/dev/null
if ! MSYS_NO_PATHCONV=1 docker run --rm -v "$(winpath "$ROOT"):/src" -w /src "$HOST_IMAGE" sh -c '
	set -e
	mkdir -p build/mem-budget
	# Probe 32-bit sanitizer support so a missing multilib runtime can use the native host width.
	if printf "int main() { return 0; }\n" | g++ -m32 -fsanitize=address,undefined -x c++ - -o build/mem-budget/probe >/dev/null 2>&1; then
		g++ -std=c++17 -O2 -Wall -Wextra -m32 -fsanitize=address,undefined -fno-sanitize-recover=all -ISource/Core/Inc \
			tools/wii_heap_test.cpp -o build/mem-budget/wii_heap_test
	else
		g++ -std=c++17 -O2 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=all -ISource/Core/Inc \
			tools/wii_heap_test.cpp -o build/mem-budget/wii_heap_test
	fi
	timeout 300 build/mem-budget/wii_heap_test
'; then
	echo "mem_budget: FAIL (host FWiiHeap stress test)" >&2
	exit 1
fi

echo "== Wii memory-test build"
sh "$ROOT/tools/docker-make.sh" cmake -S Source -B build/wii-mem -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE=/src/Source/cmake/Wii.toolchain.cmake -DUT99WII_MEM_TEST=ON >/dev/null
sh "$ROOT/tools/docker-make.sh" cmake --build build/wii-mem --target UT99Wii >/dev/null

echo "== FAT32 SD image"
MSYS_NO_PATHCONV=1 docker build -q -t "$DOLPHIN_IMAGE" "$(winpath "$ROOT/tools/dolphin_docker")" >/dev/null
MSYS_NO_PATHCONV=1 docker run --rm -v "$(winpath "$ROOT"):/src" -w /src/files "$DOLPHIN_IMAGE" sh -c '
	set -e
	SD=/src/'"$OUT"'/sd.raw
	truncate -s 1G "$SD"
	mkfs.vfat -F 32 "$SD" >/dev/null
	export MTOOLS_SKIP_CHECK=1
	mmd -i "$SD" ::/apps ::/apps/ut99wii ::/apps/ut99wii/System ::/apps/ut99wii/Maps \
		::/apps/ut99wii/Textures ::/apps/ut99wii/Sounds ::/apps/ut99wii/Music
	mcopy -i "$SD" System/*.u System/*.int System/*.ini ::/apps/ut99wii/System/
	for MAP in "DM-Deck16][" CTF-Coret AS-HiSpeed Entry UT-Logo-Map; do
		mcopy -i "$SD" "Maps/$MAP.unr" ::/apps/ut99wii/Maps/
	done
	for DIR in Textures Sounds Music; do
		mcopy -s -i "$SD" "$DIR"/* "::/apps/ut99wii/$DIR/"
	done
'

mkdir -p "$ROOT/$OUT/user/Config"
printf '[Analytics]\nPermissionAsked = True\nEnabled = False\n' > "$ROOT/$OUT/user/Config/Dolphin.ini"
printf '[Logs]\nOSREPORT = True\n[Options]\nVerbosity = 2\nWriteToConsole = True\n' > "$ROOT/$OUT/user/Config/Logger.ini"
echo "== Dolphin memory test"
MSYS_NO_PATHCONV=1 docker run --rm --shm-size=4g -v "$(winpath "$ROOT"):/src" -w /src "$DOLPHIN_IMAGE" sh -c '
	LOG=/src/'"$OUT"'/dolphin.log
	: > "$LOG"
	dolphin-emu-nogui -p headless -u /src/'"$OUT"'/user \
		-C "Dolphin.Core.GFXBackend=Null" -C "Dolphin.DSP.Backend=No Audio Output" \
		-C "Dolphin.Core.WiiSDCard=True" -C "Dolphin.General.WiiSDCardPath=/src/'"$OUT"'/sd.raw" \
		-e /src/build/wii-mem/boot.dol > "$LOG" 2>&1 &
	PID=$!
	T=0
	while [ $T -lt '"$TIMEOUT"' ] && kill -0 $PID 2>/dev/null && ! grep -q "UTW_MEM_TEST \(DONE\|FAIL\)" "$LOG"; do
		sleep 5; T=$((T+5))
	done
	kill -9 $PID 2>/dev/null || true
	wait $PID 2>/dev/null || true
'

grep 'Memory \[' "$ROOT/$OUT/dolphin.log" | tr -d '\r' | tee "$ROOT/$OUT/memory.log" || true
if ! grep -q 'UTW_MEM_TEST DONE' "$ROOT/$OUT/dolphin.log"; then
	grep 'UTW_MEM_TEST' "$ROOT/$OUT/dolphin.log" | tail -20 >&2 || true
	echo "mem_budget: FAIL (Dolphin test did not complete)" >&2
	exit 1
fi
echo "mem_budget: PASS (host heap stress and Dolphin map pass)"

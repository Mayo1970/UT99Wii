#!/bin/sh
# UTW-8, UTW-9: dumps Core.u, Engine.u, BotPack.u and DM-Deck16][ on x86 (Docker) and on the Wii (Dolphin), then diffs.
# Needs retail data in files/ (never committed) and the ut99wii-dolphin:2506 image (tools/dolphin_docker).
# DUMP_TIMEOUT sets the Dolphin run time in seconds (default 900); the dump DOL never exits on its own.
set -eu
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
HOST_IMAGE=ut99wii-endian-host
DOLPHIN_IMAGE="${DOLPHIN_IMAGE:-ut99wii-dolphin:2506}"
TIMEOUT="${DUMP_TIMEOUT:-900}"
case $TIMEOUT in *[!0-9]*|'') echo "Invalid DUMP_TIMEOUT" >&2; exit 2 ;; esac
OUT=build/endian
MAP="DM-Deck16][.unr"
winpath() { cygpath -w "$1" 2>/dev/null || echo "$1"; }

for f in System/Core.u System/Engine.u System/BotPack.u "Maps/$MAP"; do
	[ -f "$ROOT/files/$f" ] || { echo "Missing files/$f" >&2; exit 2; }
done
rm -rf "$ROOT/$OUT"
mkdir -p "$ROOT/$OUT"

echo "== host (x86, little-endian)"
MSYS_NO_PATHCONV=1 docker build -q -t "$HOST_IMAGE" "$(winpath "$ROOT/tools/endian_host_docker")" >/dev/null
MSYS_NO_PATHCONV=1 docker run --rm -v "$(winpath "$ROOT"):/src" -w /src "$HOST_IMAGE" sh -c '
	set -e
	[ -f build/endian-host/build.ninja ] || cmake -S Source -B build/endian-host -G Ninja -DCMAKE_BUILD_TYPE=Release \
		-DBUILD_ENDIANDUMP=ON -DBUILD_STATIC=ON -DBUILD_EDITOR=OFF -DBUILD_UNREALTOURNAMENT=OFF -DBUILD_DCUTIL=OFF \
		-DBUILD_AICADRV=OFF -DBUILD_NULLSOUNDDRV=OFF -DBUILD_NOPENGLESDRV=OFF \
		-DSDL2_INCLUDE_DIR=/usr/include/SDL2 -DSDL2_LIBRARY=/usr/lib/i386-linux-gnu/libSDL2.so >/dev/null
	cmake --build build/endian-host --target EndianDump >/dev/null
	build/endian-host/EndianDump/EndianDump /src/files/System /src/'"$OUT"'/host-dump.txt \
		Core.u Engine.u BotPack.u "../Maps/'"$MAP"'"' > "$ROOT/$OUT/host.log" 2>&1 \
	|| { tail -20 "$ROOT/$OUT/host.log" >&2; echo "endian: FAIL (host dump)" >&2; exit 1; }

echo "== wii (PowerPC, big-endian)"
sh "$ROOT/tools/docker-make.sh" cmake -S Source -B build/wii-endian -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE=/src/Source/cmake/Wii.toolchain.cmake -DUT99WII_ENDIAN_DUMP=ON >/dev/null
sh "$ROOT/tools/docker-make.sh" cmake --build build/wii-endian --target UT99Wii >/dev/null

# The SD image holds only the packages the host run loaded, under the documented sd:/apps/ut99wii layout.
sed -n 's/^Loading: Package //p' "$ROOT/$OUT/host.log" | tr -d '\r' | sort -u > "$ROOT/$OUT/packages.txt"
MSYS_NO_PATHCONV=1 docker build -q -t "$DOLPHIN_IMAGE" "$(winpath "$ROOT/tools/dolphin_docker")" >/dev/null
MSYS_NO_PATHCONV=1 docker run --rm -v "$(winpath "$ROOT"):/src" -w /src/files "$DOLPHIN_IMAGE" sh -c '
	set -e
	SD=/src/'"$OUT"'/sd.raw
	truncate -s 1G "$SD"
	mkfs.vfat -F 32 "$SD" >/dev/null
	export MTOOLS_SKIP_CHECK=1
	mmd -i "$SD" ::/apps ::/apps/ut99wii ::/apps/ut99wii/System ::/apps/ut99wii/Maps \
		::/apps/ut99wii/Textures ::/apps/ut99wii/Sounds ::/apps/ut99wii/Music
	# Both sides need the same ini files, or config properties differ.
	mcopy -i "$SD" System/*.int System/*.ini ::/apps/ut99wii/System/
	mcopy -i "$SD" "Maps/'"$MAP"'" ::/apps/ut99wii/Maps/
	while read -r P; do
		[ "$P.unr" = "'"$MAP"'" ] && continue
		F=$(find System Textures Sounds Music -maxdepth 1 \( -iname "$P.u" -o -iname "$P.utx" \
			-o -iname "$P.uax" -o -iname "$P.umx" \) | head -1)
		[ -n "$F" ] || { echo "No file for package $P" >&2; exit 1; }
		mcopy -i "$SD" "$F" "::/apps/ut99wii/$F"
	done < /src/'"$OUT"'/packages.txt'

mkdir -p "$ROOT/$OUT/user/Config"
printf '[Analytics]\nPermissionAsked = True\nEnabled = False\n' > "$ROOT/$OUT/user/Config/Dolphin.ini"
# The dump DOL prints its engine log to the OSReport UART; Dolphin writes it to stdout.
printf '[Logs]\nOSREPORT = True\n[Options]\nVerbosity = 2\nWriteToConsole = True\n' > "$ROOT/$OUT/user/Config/Logger.ini"
# Dolphin's memory arena lives in /dev/shm (64 MB by default), and it ignores SIGTERM.
MSYS_NO_PATHCONV=1 docker run --rm --shm-size=4g -v "$(winpath "$ROOT"):/src" -w /src "$DOLPHIN_IMAGE" sh -c '
	LOG=/src/'"$OUT"'/dolphin.log
	: > "$LOG"
	dolphin-emu-nogui -p headless -u /src/'"$OUT"'/user \
		-C "Dolphin.Core.GFXBackend=Null" -C "Dolphin.DSP.Backend=No Audio Output" \
		-C "Dolphin.Core.WiiSDCard=True" -C "Dolphin.General.WiiSDCardPath=/src/'"$OUT"'/sd.raw" \
		-e /src/build/wii-endian/boot.dol > "$LOG" 2>&1 &
	PID=$!
	T=0
	while [ $T -lt '"$TIMEOUT"' ] && kill -0 $PID 2>/dev/null && ! grep -q "UTW_ENDIAN_DUMP \(DONE\|FAIL\)" "$LOG"; do
		sleep 5; T=$((T+5))
	done
	kill -9 $PID 2>/dev/null || true
	wait $PID 2>/dev/null || true
	MTOOLS_SKIP_CHECK=1 mcopy -n -i /src/'"$OUT"'/sd.raw ::/apps/ut99wii/endian-dump.txt /src/'"$OUT"'/wii-dump.txt' \
	|| { grep OSREPORT "$ROOT/$OUT/dolphin.log" | tail -20 >&2; echo "endian: FAIL (no Wii dump on the SD image)" >&2; exit 1; }

for f in host-dump.txt wii-dump.txt; do
	[ "$(grep -c '^UTW_ENDIAN_DUMP_END' "$ROOT/$OUT/$f")" -eq 4 ] || { echo "endian: FAIL ($f is incomplete)" >&2; exit 1; }
done
if ! diff -u "$ROOT/$OUT/host-dump.txt" "$ROOT/$OUT/wii-dump.txt" > "$ROOT/$OUT/diff.txt"; then
	head -40 "$ROOT/$OUT/diff.txt" >&2
	echo "endian: FAIL (dumps differ, see $OUT/diff.txt)" >&2
	exit 1
fi
echo "endian: PASS ($(wc -l < "$ROOT/$OUT/host-dump.txt") lines match)"

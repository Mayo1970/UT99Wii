#!/bin/sh
# UTW-13: draws the WiiDrv test pattern in Dolphin for each console video mode and aspect.
# Frames land in build/video-test/<mode>/ for a look by eye.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
IMAGE="${DOLPHIN_IMAGE:-ut99wii-dolphin:2506}"
TIMEOUT="${TIMEOUT:-120}"
OUT=build/video-test
winpath() { cygpath -w "$1" 2>/dev/null || echo "$1"; }
fail() { printf 'VIDEO FAIL: %s\n' "$*"; exit 1; }

rm -rf "$ROOT/$OUT"
mkdir -p "$ROOT/$OUT" || fail "cannot create output directory"

echo "== Wii video test build"
sh "$ROOT/tools/docker-make.sh" cmake -S Source -B build/wii-video-test -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE=/src/Source/cmake/Wii.toolchain.cmake -DUT99WII_VIDEO_TEST=ON >/dev/null \
	|| fail "configuration failed"
sh "$ROOT/tools/docker-make.sh" cmake --build build/wii-video-test --target UT99Wii >/dev/null \
	|| fail "build failed"
MSYS_NO_PATHCONV=1 docker build -q -t "$IMAGE" "$(winpath "$ROOT/tools/dolphin_docker")" >/dev/null \
	|| fail "Dolphin image build failed"

# name, region (1 US, 2 EU), progressive, pal60, widescreen, expected log line
run() {
	NAME=$1; REGION=$2; PROGRESSIVE=$3; PAL60=$4; WIDE=$5; EXPECTED=$6
	MSYS_NO_PATHCONV=1 docker run --rm --shm-size=4g -v "$(winpath "$ROOT"):/src" -w /src "$IMAGE" sh -c '
		OUT=/src/$1
		REGION=$2
		TIMEOUT=$6
		U=/tmp/user
		mkdir -p "$OUT" $U/Config
		printf "[Analytics]\nPermissionAsked = True\nEnabled = False\n" > $U/Config/Dolphin.ini
		printf "[Logs]\nOSREPORT = True\n[Options]\nVerbosity = 2\nWriteToConsole = True\n" > $U/Config/Logger.ini
		export VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json
		# Runs the DOL until its exit line or the timeout.
		start() {
			: > "$OUT/dolphin.log"
			dolphin-emu-nogui -p headless -u $U -C "Dolphin.DSP.Backend=No Audio Output" \
				-C Dolphin.Core.FallbackRegion=$REGION "$@" \
				-e /src/build/wii-video-test/boot.dol > "$OUT/dolphin.log" 2>&1 &
			PID=$!
			T=0
			while [ "$T" -lt "$TIMEOUT" ] && kill -0 "$PID" 2>/dev/null && ! grep -q "UT99Wii: exit" "$OUT/dolphin.log"; do
				sleep 1
				T=$((T+1))
			done
			kill -9 "$PID" 2>/dev/null
			wait "$PID" 2>/dev/null
		}
		# Dolphin ignores -C for SYSCONF, so the flags are patched in its file.
		# The first run can leave it incomplete and the next one then rewrites it, so seed twice.
		SYSCONF=$U/Wii/shared2/sys/SYSCONF
		start -C Dolphin.Core.GFXBackend=Null
		start -C Dolphin.Core.GFXBackend=Null
		for KV in PGS=$3 E60=$4 AR=$5; do
			KEY=IPL.${KV%=*}
			POS=$(grep -abo "$KEY" $SYSCONF | head -n 1 | cut -d: -f1)
			[ -n "$POS" ] || { echo "no $KEY in SYSCONF" > "$OUT/dolphin.log"; exit 0; }
			printf "\00${KV#*=}" | dd of=$SYSCONF bs=1 seek=$((POS+${#KEY})) conv=notrunc 2>/dev/null
		done
		start -C Dolphin.Core.GFXBackend=Vulkan \
			-C Dolphin.Movie.DumpFrames=True -C Dolphin.Movie.DumpFramesSilent=True \
			-C Graphics.Settings.DumpFramesAsImages=True
		# Frame 60 is in the vsync batch, 150 in the safe area batch.
		for N in 60 150; do cp $U/Dump/Frames/framedump_$N.png "$OUT/" 2>/dev/null; done
		true
	' sh "$OUT/$NAME" "$REGION" "$PROGRESSIVE" "$PAL60" "$WIDE" "$TIMEOUT"
	LOG="$ROOT/$OUT/$NAME/dolphin.log"
	grep -a 'WiiVideo: mode\|UTW_VIDEO' "$LOG" | sed "s/^/$NAME: /"
	grep -q "WiiVideo: mode $EXPECTED, vsync on, safe area 0%" "$LOG" || fail "$NAME: expected '$EXPECTED'"
	grep -q 'UTW_VIDEO PASS' "$LOG" || fail "$NAME: UTW_VIDEO PASS line missing"
	grep -q 'UT99Wii: exit' "$LOG" || fail "$NAME: exit line missing"
	grep -Eiq 'Invalid (read|write)' "$LOG" && fail "$NAME: invalid memory access"
	[ -s "$ROOT/$OUT/$NAME/framedump_60.png" ] || fail "$NAME: frame dump missing"
}

W43="aspect 4:3, viewport 640x480"
W169="aspect 16:9, viewport 854x480"
run ntsc480i-43    1 0 0 0 "NTSC 480i, EFB 640x480, XFB 640x480, $W43"
run ntsc480i-169   1 0 0 1 "NTSC 480i, EFB 640x480, XFB 640x480, $W169"
run ntsc480p-43    1 1  0 0 "NTSC 480p, EFB 640x480, XFB 640x480, $W43"
run ntsc480p-169   1 1  0 1 "NTSC 480p, EFB 640x480, XFB 640x480, $W169"
run pal576i-43     2 0 0 0 "PAL 576i, EFB 640x480, XFB 640x576, $W43"
run pal576i-169    2 0 0 1 "PAL 576i, EFB 640x480, XFB 640x576, $W169"
run eurgb60-43     2 0 1  0 "EuRGB60 480i, EFB 640x480, XFB 640x480, $W43"
run eurgb60-169    2 0 1  1 "EuRGB60 480i, EFB 640x480, XFB 640x480, $W169"
echo "VIDEO PASS"

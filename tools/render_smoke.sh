#!/bin/sh
# UTW-16: captures Unreal Tournament scenes from the Wii GX renderer in Dolphin.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
IMAGE="$(printenv DOLPHIN_IMAGE)"
[ -n "$IMAGE" ] || IMAGE=ut99wii-dolphin:2506
TIMEOUT="$(printenv TIMEOUT)"
[ -n "$TIMEOUT" ] || TIMEOUT=2400
WIDE="$(printenv WIDE)"
[ -n "$WIDE" ] || WIDE=0
BUILD_OUT=build/wii-render-smoke
if [ "$WIDE" = 1 ]; then
	OUT=build/render-smoke-wide
else
	OUT=build/render-smoke
fi
winpath() { cygpath -w "$1" 2>/dev/null || echo "$1"; }
fail() { printf 'RENDER FAIL: %s\n' "$*"; exit 1; }
missing() { printf 'RENDER FAIL: missing %s\n' "$1"; exit 2; }

case $TIMEOUT in *[!0-9]*|'') fail "invalid TIMEOUT" ;; esac
[ "$TIMEOUT" -gt 0 ] || fail "invalid TIMEOUT"
case $WIDE in 0|1) ;; *) fail "WIDE must be 0 or 1" ;; esac

for f in System/Core.u System/Engine.u System/BotPack.u System/UTMenu.u System/IpDrv.u \
	Maps/CityIntro.unr Maps/Entry.unr "Maps/DM-Deck16][.unr" Maps/DM-Morpheus.unr \
	Maps/DM-Gothic.unr Maps/CTF-Face.unr Maps/DM-Pressure.unr Maps/DOM-Sesmar.unr; do
	[ -s "$ROOT/files/$f" ] || missing "files/$f"
done
[ -s "$ROOT/packaging/wii/System/UnrealTournament.ini" ] || missing "packaging/wii/System/UnrealTournament.ini"
[ -s "$ROOT/packaging/wii/System/User.ini" ] || missing "packaging/wii/System/User.ini"
find "$ROOT/files/System" -maxdepth 1 -type f -name '*.int' -print -quit | grep -q . || missing "files/System/*.int"
for d in Textures Sounds Music; do
	[ -d "$ROOT/files/$d" ] || missing "files/$d/"
	find "$ROOT/files/$d" -type f -print -quit | grep -q . || missing "files/$d contents"
done

mkdir -p "$ROOT/$OUT/ini" || fail "cannot create render output directory"
rm -f "$ROOT/$OUT"/*.png "$ROOT/$OUT/dolphin.log" "$ROOT/$OUT/run.status" \
	"$ROOT/$OUT/shots.txt" "$ROOT/$OUT/ini/UnrealTournament.ini" "$ROOT/$OUT/ini/User.ini"
cp "$ROOT/packaging/wii/System/UnrealTournament.ini" "$ROOT/$OUT/ini/UnrealTournament.ini" \
	|| fail "cannot copy Wii UnrealTournament.ini"
cp "$ROOT/packaging/wii/System/User.ini" "$ROOT/$OUT/ini/User.ini" \
	|| fail "cannot copy Wii User.ini"
# The packaged bindings are empty until UTW-17; the fire shots need one.
sed -i 's/^\[Engine.Input\]/&\nLeftMouse=Button bFire | Fire/' "$ROOT/$OUT/ini/User.ini"
grep -q '^LeftMouse=' "$ROOT/$OUT/ini/User.ini" || fail "cannot bind fire"
cat >> "$ROOT/$OUT/ini/UnrealTournament.ini" <<'RENDER_INI'

[Botpack.DeathMatchPlus]
InitialBots=4
MinPlayers=4
NetWait=0
TimeLimit=0
FragLimit=0
RENDER_INI

echo "== Wii render smoke build"
sh "$ROOT/tools/docker-make.sh" cmake -S Source -B "$BUILD_OUT" -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE=/src/Source/cmake/Wii.toolchain.cmake -DUT99WII_RENDER_SMOKE=ON >/dev/null \
	|| fail "Wii render smoke configuration failed"
sh "$ROOT/tools/docker-make.sh" cmake --build "$BUILD_OUT" --target UT99Wii >/dev/null \
	|| fail "Wii render smoke build failed"

echo "== Dolphin render smoke"
MSYS_NO_PATHCONV=1 docker build -q -t "$IMAGE" "$(winpath "$ROOT/tools/dolphin_docker")" >/dev/null \
	|| fail "Dolphin image build failed"
MSYS_NO_PATHCONV=1 docker run --rm --shm-size=4g -v "$(winpath "$ROOT"):/src" -w /src/files "$IMAGE" sh -c '
	set -u
	OUT=/src/$1
	TIMEOUT=$2
	WIDE=$3
	SD=/tmp/sd.raw
	U=/tmp/user
	: > "$OUT/dolphin.log"
	setup_fail() { printf "setup: %s\n" "$1" > "$OUT/run.status"; exit 0; }
	mkdir -p "$U/Config"
	printf "[Analytics]\nPermissionAsked = True\nEnabled = False\n" > "$U/Config/Dolphin.ini"
	printf "[Logs]\nOSREPORT = True\n[Options]\nVerbosity = 2\nWriteToConsole = True\n" > "$U/Config/Logger.ini"
	truncate -s 2G "$SD" || setup_fail "cannot create 2 GB SD image"
	mkfs.vfat -F 32 "$SD" >/dev/null || setup_fail "cannot format FAT32 SD image"
	export MTOOLS_SKIP_CHECK=1
	mmd -i "$SD" ::/apps ::/apps/ut99wii ::/apps/ut99wii/System ::/apps/ut99wii/Maps \
		::/apps/ut99wii/Textures ::/apps/ut99wii/Sounds ::/apps/ut99wii/Music \
		|| setup_fail "cannot create SD directory tree"
	mcopy -i "$SD" System/*.u System/*.int /src/$1/ini/UnrealTournament.ini /src/$1/ini/User.ini \
		::/apps/ut99wii/System/ || setup_fail "cannot copy System packages or ini files"
	mcopy -i "$SD" Maps/CityIntro.unr Maps/Entry.unr "Maps/DM-Deck16][.unr" \
		Maps/DM-Morpheus.unr Maps/DM-Gothic.unr Maps/CTF-Face.unr Maps/DM-Pressure.unr Maps/DOM-Sesmar.unr \
		::/apps/ut99wii/Maps/ || setup_fail "cannot copy map files"
	for DIR in Textures Sounds Music; do
		mcopy -s -i "$SD" "$DIR"/* "::/apps/ut99wii/$DIR/" || setup_fail "cannot copy $DIR files"
	done

	seed_sysconf() {
		dolphin-emu-nogui -p headless -u "$U" -C Dolphin.Core.GFXBackend=Null -C Dolphin.Core.FallbackRegion=1 \
			-C "Dolphin.DSP.Backend=No Audio Output" -C Dolphin.Core.WiiSDCard=True \
			-C Dolphin.General.WiiSDCardPath="$SD" -e /src/build/wii-render-smoke/boot.dol \
			> /tmp/dolphin-seed.log 2>&1 &
		SEED_PID=$!
		T=0
		while [ "$T" -lt 15 ] && kill -0 "$SEED_PID" 2>/dev/null; do
			sleep 1
			T=$((T+1))
		done
		# A clean stop writes the whole SYSCONF.
		kill -TERM "$SEED_PID" 2>/dev/null
		T=0
		while [ "$T" -lt 15 ] && kill -0 "$SEED_PID" 2>/dev/null; do sleep 1; T=$((T+1)); done
		kill -9 "$SEED_PID" 2>/dev/null || true
		wait "$SEED_PID" 2>/dev/null || true
	}
	seed_sysconf
	seed_sysconf
	SYSCONF="$U/Wii/shared2/sys/SYSCONF"
	[ -s "$SYSCONF" ] || { printf "failed to create SYSCONF\n" > "$OUT/run.status"; exit 0; }
	if [ "$WIDE" = 1 ]; then AR=1; else AR=0; fi
	for KV in PGS=0 E60=0 AR=$AR; do
		KEY=IPL.${KV%=*}
		POS=$(grep -abo "$KEY" "$SYSCONF" | head -n 1 | cut -d: -f1)
		[ -n "$POS" ] || { printf "SYSCONF key missing: %s\n" "$KEY" > "$OUT/run.status"; exit 0; }
		printf "\00${KV#*=}" | dd of="$SYSCONF" bs=1 seek=$((POS+${#KEY})) conv=notrunc 2>/dev/null
	done

	export VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json
	# A bind-mounted log is slow to read back.
	LOG=/tmp/dolphin.log
	: > "$LOG"
	: > /tmp/render-smoke-captured
	CAPTURE_ERROR=
	PNG_END=0000000049454e44ae426082
	newest_dumps() {
		ls "$U/Dump/Frames" 2>/dev/null | grep "^framedump_.*png" | sort -V
	}
	prune_dumps() {
		newest_dumps | head -n -5 | while IFS= read -r OLD; do rm -f "$U/Dump/Frames/$OLD"; done
	}
	wait_stable_png() {
		FILE=$1
		LAST_SIZE=-1
		TRY=0
		while [ "$TRY" -lt 60 ]; do
			if [ -s "$FILE" ]; then
				SIZE=$(stat -c %s "$FILE" 2>/dev/null || echo 0)
				TRAILER=$(tail -c 12 "$FILE" | od -An -tx1 | tr -d " \n")
				if [ "$SIZE" -gt 0 ] && [ "$SIZE" = "$LAST_SIZE" ] && [ "$TRAILER" = "$PNG_END" ]; then
					return 0
				fi
				LAST_SIZE=$SIZE
			fi
			sleep 0.25
			TRY=$((TRY+1))
		done
		return 1
	}
	process_shots() {
		grep -ao "UTW_SHOT [A-Za-z0-9_-]*" "$LOG" | cut -d" " -f2 > /tmp/render-smoke-announced || true
		while IFS= read -r NAME; do
			[ -n "$NAME" ] || continue
			if grep -Fxq "$NAME" /tmp/render-smoke-captured; then continue; fi
			sleep 1
			NEWEST=$(newest_dumps | tail -n 1)
			if [ -z "$NEWEST" ]; then CAPTURE_ERROR="no frame dump for $NAME"; return 1; fi
			DUMP="$U/Dump/Frames/$NEWEST"
			if ! wait_stable_png "$DUMP"; then CAPTURE_ERROR="incomplete frame dump for $NAME"; return 1; fi
			if ! cp "$DUMP" "$OUT/$NAME.png"; then CAPTURE_ERROR="cannot copy frame dump for $NAME"; return 1; fi
			printf "%s\n" "$NAME" >> /tmp/render-smoke-captured
			prune_dumps
		done < /tmp/render-smoke-announced
	}
	PID=
	cleanup() {
		if [ -n "$PID" ]; then kill -9 "$PID" 2>/dev/null || true; wait "$PID" 2>/dev/null || true; fi
	}
	trap cleanup EXIT
	dolphin-emu-nogui -p headless -u "$U" -C Dolphin.Core.GFXBackend=Vulkan -C Dolphin.Core.CPUThread=False \
		-C "Dolphin.DSP.Backend=No Audio Output" \
		-C Dolphin.Movie.DumpFrames=True -C Dolphin.Movie.DumpFramesSilent=True \
		-C Graphics.Settings.DumpFramesAsImages=True -C Graphics.Hacks.SkipDuplicateXFBs=False -C Dolphin.Core.FallbackRegion=1 \
		-C Dolphin.Core.WiiSDCard=True -C Dolphin.General.WiiSDCardPath="$SD" \
		-e /src/build/wii-render-smoke/boot.dol > "$LOG" 2>&1 &
	PID=$!
	MAX_POLLS=$((TIMEOUT*2))
	ELAPSED=0
	STATUS=timeout
	while [ "$ELAPSED" -lt "$MAX_POLLS" ]; do
		if ! process_shots; then STATUS=capture; break; fi
		prune_dumps
		if grep -q "UT99Wii: exit" "$LOG"; then STATUS=exit; break; fi
		if ! kill -0 "$PID" 2>/dev/null; then STATUS=stopped; break; fi
		sleep 0.5
		ELAPSED=$((ELAPSED+1))
	done
	if [ "$STATUS" = exit ]; then sleep 5; fi
	if ! process_shots && [ "$STATUS" != capture ]; then STATUS=capture; fi
	cleanup
	PID=
	cp "$LOG" "$OUT/dolphin.log"
	if [ -n "$CAPTURE_ERROR" ]; then printf "capture: %s\n" "$CAPTURE_ERROR" > "$OUT/run.status"; else printf "%s\n" "$STATUS" > "$OUT/run.status"; fi
' sh "$OUT" "$TIMEOUT" "$WIDE" || fail "Dolphin invocation failed"

LOG="$ROOT/$OUT/dolphin.log"
STATUS="$(cat "$ROOT/$OUT/run.status" 2>/dev/null || true)"
[ "$STATUS" = exit ] || {
	case $STATUS in
		capture:*) fail "${STATUS#capture: }" ;;
		timeout) fail "TIMEOUT after $TIMEOUT seconds (UT99Wii: exit line missing)" ;;
		stopped) fail "Dolphin stopped before the exit line" ;;
		*) fail "$STATUS" ;;
	esac
}
[ -f "$LOG" ] || fail "Dolphin log missing"

PATTERN='Warning:|ScriptWarning:|Critical:|Error|Failed to|Accessed None|assertion|check failed|History:|Guard history|Guard:|Invalid (read|write)'
ERROR_LINE="$(grep -aEi "$PATTERN" "$LOG" | tr -d '\r' | head -n 1 || true)"
[ -z "$ERROR_LINE" ] || fail "engine/Dolphin log: $ERROR_LINE"
grep -aq 'UTW_RENDER FAIL:' "$LOG" && {
	RENDER_LINE="$(grep -a 'UTW_RENDER FAIL:' "$LOG" | tail -n 1 | sed 's/^.*UTW_RENDER FAIL: //' | tr -d '\r')"
	fail "$RENDER_LINE"
}
grep -aq 'UTW_RENDER PASS' "$LOG" || fail "UTW_RENDER PASS line missing"
grep -aq 'UT99Wii: exit' "$LOG" || fail "exit line missing"
grep -ao 'UTW_SHOT [A-Za-z0-9_-]*' "$LOG" | cut -d' ' -f2 > "$ROOT/$OUT/shots.txt"
[ -s "$ROOT/$OUT/shots.txt" ] || fail "no shots were announced"
while IFS= read -r NAME; do
	[ -n "$NAME" ] || continue
	PNG="$ROOT/$OUT/$NAME.png"
	[ -s "$PNG" ] || fail "shot $NAME has no PNG"
	SIZE="$(wc -c < "$PNG" | tr -d ' ')"
	# Entry is an empty black level.
	[ "$NAME" = entry ] || [ "$SIZE" -gt 5120 ] || fail "shot $NAME is under 5 KB"
done < "$ROOT/$OUT/shots.txt"

grep -a 'UTW_SHOT\|UTW_RENDER scene\|UTW_RENDER texture\|UTW_RENDER PASS' "$LOG" | tr -d '\r'
echo "RENDER PASS"

#!/bin/sh
# Builds and runs UT99Wii's headless gameplay smoke in Dolphin from a FAT32 SD image.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
IMAGE="$(printenv DOLPHIN_IMAGE)"
[ -n "$IMAGE" ] || IMAGE=ut99wii-dolphin:2506
TIMEOUT="$(printenv TIMEOUT)"
[ -n "$TIMEOUT" ] || TIMEOUT=900
RENDEV="$(printenv RENDEV)"
[ -n "$RENDEV" ] || RENDEV=WiiDrv.NullRenderDevice
OUT=build/wii-smoke
winpath() { cygpath -w "$1" 2>/dev/null || echo "$1"; }
fail() { printf 'SMOKE FAIL: %s\n' "$*"; exit 1; }
missing() { printf 'SMOKE FAIL: missing %s\n' "$1"; exit 2; }

case $TIMEOUT in *[!0-9]*|'') printf 'SMOKE FAIL: invalid TIMEOUT\n'; exit 2 ;; esac
[ "$TIMEOUT" -gt 0 ] || { printf 'SMOKE FAIL: invalid TIMEOUT\n'; exit 2; }

for f in System/Core.u System/Engine.u System/BotPack.u System/UTMenu.u System/IpDrv.u \
	System/Core.int System/Engine.int System/Botpack.int \
	Maps/Entry.unr "Maps/DM-Deck16][.unr"; do
	[ -s "$ROOT/files/$f" ] || missing "files/$f"
done
for d in Textures Sounds Music; do
	[ -d "$ROOT/files/$d" ] || missing "files/$d/"
	find "$ROOT/files/$d" -type f -print -quit | grep -q . || missing "files/$d contents"
done

mkdir -p "$ROOT/$OUT/ini" "$ROOT/$OUT/user/Config" || fail "cannot create smoke output directory"
# Values away from the defaults prove that the client reads its ini section.
sed "s|^UseVSync=.*|UseVSync=False|; s|^SafeArea=.*|SafeArea=7|; s|^GameRenderDevice=.*|GameRenderDevice=$RENDEV|; s|^WindowedRenderDevice=.*|WindowedRenderDevice=$RENDEV|; s|^RenderDevice=.*|RenderDevice=$RENDEV|" 	"$ROOT/packaging/wii/System/UnrealTournament.ini" > "$ROOT/$OUT/ini/UnrealTournament.ini" || fail "cannot copy Wii UnrealTournament.ini"
cat >> "$ROOT/$OUT/ini/UnrealTournament.ini" <<'SMOKE_INI'
[Botpack.DeathMatchPlus]
InitialBots=4
MinPlayers=4
NetWait=0
TimeLimit=0
FragLimit=0
SMOKE_INI

printf '[Analytics]\nPermissionAsked = True\nEnabled = False\n' > "$ROOT/$OUT/user/Config/Dolphin.ini" || fail "cannot write Dolphin.ini"
printf '[Logs]\nOSREPORT = True\n[Options]\nVerbosity = 2\nWriteToConsole = True\n' > "$ROOT/$OUT/user/Config/Logger.ini" || fail "cannot write Logger.ini"
: > "$ROOT/$OUT/run.status"

echo "== Wii smoke build"
sh "$ROOT/tools/docker-make.sh" cmake -S Source -B "$OUT" -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE=/src/Source/cmake/Wii.toolchain.cmake -DUT99WII_SMOKE_TEST=ON >/dev/null \
	|| fail "Wii smoke configuration failed"
sh "$ROOT/tools/docker-make.sh" cmake --build "$OUT" --target UT99Wii >/dev/null \
	|| fail "Wii smoke build failed"

echo "== FAT32 SD image"
MSYS_NO_PATHCONV=1 docker build -q -t "$IMAGE" "$(winpath "$ROOT/tools/dolphin_docker")" >/dev/null \
	|| fail "Dolphin image build failed"
MSYS_NO_PATHCONV=1 docker run --rm -v "$(winpath "$ROOT"):/src" -w /src/files "$IMAGE" sh -c '
	set -e
	OUT=$1
	SD=/src/$OUT/sd.raw
	truncate -s 1G "$SD"
	mkfs.vfat -F 32 "$SD" >/dev/null
	export MTOOLS_SKIP_CHECK=1
	mmd -i "$SD" ::/apps ::/apps/ut99wii ::/apps/ut99wii/System ::/apps/ut99wii/Maps \
		::/apps/ut99wii/Textures ::/apps/ut99wii/Sounds ::/apps/ut99wii/Music
	mcopy -i "$SD" System/*.u System/*.int ::/apps/ut99wii/System/
	mcopy -i "$SD" /src/'"$OUT"'/ini/UnrealTournament.ini /src/packaging/wii/System/User.ini ::/apps/ut99wii/System/
	mcopy -i "$SD" Maps/Entry.unr "Maps/DM-Deck16][.unr" ::/apps/ut99wii/Maps/
	for DIR in Textures Sounds Music; do
		mcopy -s -i "$SD" "$DIR"/* "::/apps/ut99wii/$DIR/"
	done
' sh "$OUT" || fail "FAT32 SD image creation failed"

echo "== Headless Dolphin gameplay smoke"
MSYS_NO_PATHCONV=1 docker run --rm --shm-size=4g -v "$(winpath "$ROOT"):/src" -w /src "$IMAGE" sh -c '
	OUT=$1
	TIMEOUT=$2
	LOG=/src/$OUT/dolphin.log
	STATUS=/src/$OUT/run.status
	: > "$LOG"
	# Dolphin reads the bind-mounted image very slowly on a Windows host.
	cp "/src/$OUT/sd.raw" /tmp/sd.raw
	dolphin-emu-nogui -p headless -u "/src/$OUT/user" \
		-C "Dolphin.Core.GFXBackend=Null" -C "Dolphin.DSP.Backend=No Audio Output" \
		-C "Dolphin.Core.WiiSDCard=True" -C "Dolphin.General.WiiSDCardPath=/tmp/sd.raw" \
		-e "/src/build/wii-smoke/boot.dol" > "$LOG" 2>&1 &
	PID=$!
	T=0
	while [ "$T" -lt "$TIMEOUT" ] && kill -0 "$PID" 2>/dev/null && ! grep -q "UT99Wii: exit" "$LOG"; do
		sleep 5
		T=$((T+5))
	done
	# A fault on the way back to the loader lands after the exit line.
	sleep 5
	if grep -q "UT99Wii: exit" "$LOG"; then
		printf "exit\n" > "$STATUS"
	elif kill -0 "$PID" 2>/dev/null; then
		printf "timeout\n" > "$STATUS"
	else
		printf "stopped\n" > "$STATUS"
	fi
	kill -9 "$PID" 2>/dev/null || true
	wait "$PID" 2>/dev/null || true
' sh "$OUT" "$TIMEOUT" || fail "Dolphin invocation failed"

LOG="$ROOT/$OUT/dolphin.log"
[ -f "$LOG" ] || fail "Dolphin log missing"
STATUS="$(cat "$ROOT/$OUT/run.status" 2>/dev/null || true)"
[ "$STATUS" = exit ] || {
	if [ "$STATUS" = timeout ]; then
		fail "TIMEOUT after $TIMEOUT seconds (UT99Wii: exit line missing)"
	fi
	fail "UT99Wii: exit line missing"
}

PATTERN='Warning:|ScriptWarning:|Critical:|Error|Failed to|Accessed None|assertion|check failed|History:|Guard history|Guard:|Invalid (read|write)'
ERROR_LINE="$(grep -Ei "$PATTERN" "$LOG" | tr -d '\r' | head -n 1 || true)"
[ -z "$ERROR_LINE" ] || fail "engine/Dolphin log: $ERROR_LINE"

if grep -q 'UTW_SMOKE FAIL:' "$LOG"; then
	SMOKE_LINE="$(grep 'UTW_SMOKE FAIL:' "$LOG" | tail -n 1 | sed 's/^UTW_SMOKE FAIL: //' | tr -d '\r')"
	fail "$SMOKE_LINE"
fi
grep -q 'WiiVideo: mode .*vsync off, safe area 10%' "$LOG" || fail "WiiVideo mode line missing or ini values not applied"
grep -q 'UTW_SMOKE PASS' "$LOG" || fail "UTW_SMOKE PASS line missing"
if [ "$RENDEV" = GXDrv.GXRenderDevice ]; then
	grep -q 'UTW_GXTEX ' "$LOG" || fail "UTW_GXTEX line missing"
fi

echo "SMOKE PASS"

#!/bin/sh
# UTW-19: checks Wii ASND playback, mixing and DSP output in Dolphin.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
IMAGE="$(printenv DOLPHIN_IMAGE)"
[ -n "$IMAGE" ] || IMAGE=ut99wii-dolphin:2506
TIMEOUT="$(printenv TIMEOUT)"
[ -n "$TIMEOUT" ] || TIMEOUT=1200
RENDEV="$(printenv RENDEV)"
[ -n "$RENDEV" ] || RENDEV=Null
case "$RENDEV" in
	Null) RENDEV=WiiDrv.NullRenderDevice ;;
esac
OUT=build/wii-audio-test
winpath() { cygpath -w "$1" 2>/dev/null || echo "$1"; }
fail() { printf 'audio_test: FAIL\n%s\n' "$*"; exit 1; }
missing() { printf 'audio_test: FAIL\nmissing %s\n' "$1"; exit 2; }
cd "$ROOT" || fail "cannot enter repo root"

case $TIMEOUT in *[!0-9]*|'') printf 'audio_test: FAIL\ninvalid TIMEOUT\n'; exit 2 ;; esac
[ "$TIMEOUT" -gt 0 ] || { printf 'audio_test: FAIL\ninvalid TIMEOUT\n'; exit 2; }

for f in System/Core.u System/Engine.u System/BotPack.u System/UTMenu.u System/IpDrv.u \
	System/Core.int System/Engine.int System/Botpack.int Maps/Entry.unr \
	"Maps/DM-Deck16][.unr" "Maps/DM-Curse][.unr" Sounds/Announcer.uax; do
	[ -s "$ROOT/files/$f" ] || missing "files/$f"
done
for d in Textures Sounds Music; do
	[ -d "$ROOT/files/$d" ] || missing "files/$d/"
	find "$ROOT/files/$d" -type f -print -quit | grep -q . || missing "files/$d contents"
done
[ -s "$ROOT/packaging/wii/System/UnrealTournament.ini" ] || missing "packaging/wii/System/UnrealTournament.ini"
[ -s "$ROOT/packaging/wii/System/User.ini" ] || missing "packaging/wii/System/User.ini"

mkdir -p "$ROOT/$OUT/ini" "$ROOT/$OUT/user/Config" || fail "cannot create audio test output directory"
sed "s|^GameRenderDevice=.*|GameRenderDevice=$RENDEV|; s|^WindowedRenderDevice=.*|WindowedRenderDevice=$RENDEV|; s|^RenderDevice=.*|RenderDevice=$RENDEV|" \
	"$ROOT/packaging/wii/System/UnrealTournament.ini" > "$ROOT/$OUT/ini/UnrealTournament.ini" || fail "cannot copy Wii UnrealTournament.ini"
cat >> "$ROOT/$OUT/ini/UnrealTournament.ini" <<'AUDIO_INI'
[Botpack.DeathMatchPlus]
InitialBots=0
MinPlayers=0
NetWait=0
TimeLimit=0
FragLimit=0
AUDIO_INI
cp "$ROOT/packaging/wii/System/User.ini" "$ROOT/$OUT/ini/User.ini" || fail "cannot copy Wii User.ini"
printf '[Analytics]\nPermissionAsked = True\nEnabled = False\n' > "$ROOT/$OUT/user/Config/Dolphin.ini" || fail "cannot write Dolphin.ini"
printf '[Logs]\nOSREPORT = True\n[Options]\nVerbosity = 2\nWriteToConsole = True\n' > "$ROOT/$OUT/user/Config/Logger.ini" || fail "cannot write Logger.ini"
: > "$ROOT/$OUT/run.status"

echo "== Wii audio test build"
sh "$ROOT/tools/docker-make.sh" cmake -S Source -B "$OUT" -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE=/src/Source/cmake/Wii.toolchain.cmake -DUT99WII_AUDIO_TEST=ON >/dev/null \
	|| fail "Wii audio test configuration failed"
sh "$ROOT/tools/docker-make.sh" cmake --build "$OUT" --target UT99Wii >/dev/null \
	|| fail "Wii audio test build failed"

echo "== Dolphin audio test"
MSYS_NO_PATHCONV=1 docker build -q -t "$IMAGE" "$(winpath "$ROOT/tools/dolphin_docker")" >/dev/null \
	|| fail "Dolphin image build failed"
MSYS_NO_PATHCONV=1 docker run --rm --shm-size=4g -v "$(winpath "$ROOT"):/src" -w /src/files "$IMAGE" sh -c '
	set -u
	OUT=$1
	TIMEOUT=$2
	SD=/tmp/sd.raw
	U=/src/$OUT/user
	LOG=/tmp/dolphin.log
	STATUS=/src/$OUT/run.status
	: > "$LOG"
	setup_fail() { printf "setup: %s\n" "$1" > "/src/$OUT/dolphin.log"; printf "setup\n" > "$STATUS"; exit 0; }
	truncate -s 1G "$SD" || setup_fail "cannot create SD image"
	mkfs.vfat -F 32 "$SD" >/dev/null || setup_fail "cannot format FAT32 SD image"
	export MTOOLS_SKIP_CHECK=1
	mmd -i "$SD" ::/apps ::/apps/ut99wii ::/apps/ut99wii/System ::/apps/ut99wii/Maps \
		::/apps/ut99wii/Textures ::/apps/ut99wii/Sounds ::/apps/ut99wii/Music \
		|| setup_fail "cannot create SD directory tree"
	mcopy -i "$SD" System/*.u System/*.int /src/$1/ini/UnrealTournament.ini /src/$1/ini/User.ini \
		::/apps/ut99wii/System/ || setup_fail "cannot copy System packages or ini files"
	mcopy -i "$SD" Maps/Entry.unr "Maps/DM-Deck16][.unr" "Maps/DM-Curse][.unr" ::/apps/ut99wii/Maps/ \
		|| setup_fail "cannot copy map files"
	for DIR in Textures Sounds Music; do
		mcopy -s -i "$SD" "$DIR"/* "::/apps/ut99wii/$DIR/" || setup_fail "cannot copy $DIR files"
	done
	rm -rf "$U/Dump/Audio"
	mkdir -p "$U/Dump/Audio" || setup_fail "cannot create audio dump directory"
	set +u
	dolphin-emu-nogui -p headless -u "$U" \
		-C "Dolphin.Core.GFXBackend=Null" -C "Dolphin.DSP.Backend=No Audio Output" \
		-C "Dolphin.DSP.DumpAudio=True" -C "Dolphin.DSP.DumpAudioSilent=True" \
		-C "Dolphin.Core.WiiSDCard=True" -C "Dolphin.General.WiiSDCardPath=$SD" \
		-e "/src/$OUT/boot.dol" > "$LOG" 2>&1 &
	PID=$!
	set -u
	ELAPSED=0
	STATUS_TEXT=timeout
	while [ "$ELAPSED" -lt "$TIMEOUT" ]; do
		if grep -q "UT99Wii: exit" "$LOG"; then STATUS_TEXT=exit; break; fi
		if ! kill -0 "$PID" 2>/dev/null; then STATUS_TEXT=stopped; break; fi
		sleep 1
		ELAPSED=$((ELAPSED+1))
	done
	if [ "$STATUS_TEXT" = exit ]; then sleep 5; fi
	kill -9 "$PID" 2>/dev/null || true
	wait "$PID" 2>/dev/null || true
	cp "$LOG" "/src/$OUT/dolphin.log"
	printf "%s\n" "$STATUS_TEXT" > "$STATUS"
' sh "$OUT" "$TIMEOUT" || fail "Dolphin invocation failed"

LOG="$ROOT/$OUT/dolphin.log"
STATUS_TEXT="$(tail -n 1 "$ROOT/$OUT/run.status" 2>/dev/null || true)"
if [ "$STATUS_TEXT" != exit ]; then
	FAIL_LINES="$(grep -a 'UTW_AUDIO FAIL\|setup:' "$LOG" 2>/dev/null | tr -d '\r' || true)"
	[ -n "$FAIL_LINES" ] || FAIL_LINES="audio test did not exit cleanly (status: $STATUS_TEXT)"
	fail "$FAIL_LINES"
fi

ERROR_LINE="$(grep -aEi 'Warning:|ScriptWarning:|Critical:|Error|Failed to|Accessed None|assertion|check failed|History:|Guard history|Guard:|Invalid (read|write)' "$LOG" | tr -d '\r' | head -n 1 || true)"
if [ -n "$ERROR_LINE" ]; then
	FAIL_LINES="$(grep -a 'UTW_AUDIO FAIL' "$LOG" | tr -d '\r' || true)"
	[ -n "$FAIL_LINES" ] || FAIL_LINES="$ERROR_LINE"
	fail "$FAIL_LINES"
fi
grep -aq 'UTW_AUDIO PASS' "$LOG" || {
	FAIL_LINES="$(grep -a 'UTW_AUDIO FAIL' "$LOG" | tr -d '\r' || true)"
	[ -n "$FAIL_LINES" ] || FAIL_LINES="UTW_AUDIO PASS line missing"
	fail "$FAIL_LINES"
}

# Dolphin starts a new dump file when ASND changes the DSP rate from 32 to 48 kHz.
MSYS_NO_PATHCONV=1 docker run --rm -v "$(winpath "$ROOT"):/src" "$IMAGE" sh -c '
	for DUMP in "$1"/*dspdump*.wav; do
		od -An -v -t d2 -w4 -j 44 "$DUMP" | awk "
			NF==2 {
				Left += \$1*\$1
				Right += \$2*\$2
				if( ++Frames==4096 )
				{
					if( Left>Right*2 && Left>100000 ) MostlyLeft=1
					if( Right>Left*2 && Right>100000 ) MostlyRight=1
					Left = Right = Frames = 0
				}
			}
			END { exit !(MostlyLeft && MostlyRight) }" && exit 0
	done
	exit 1
' sh "/src/$OUT/user/Dump/Audio" || fail "Dolphin DSP dump is silent or lacks left/right segments"

grep -a 'UTW_AUDIO ok\|UTW_AUDIO PASS' "$LOG" | tr -d '\r'
echo "audio_test: PASS"

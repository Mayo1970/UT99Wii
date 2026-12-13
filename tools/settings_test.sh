#!/bin/sh
# UTW-22: checks embedded settings, migration, persistence, and failed writes in Dolphin.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
IMAGE="$(printenv DOLPHIN_IMAGE)"
[ -n "$IMAGE" ] || IMAGE=ut99wii-dolphin:2506
TIMEOUT="$(printenv TIMEOUT)"
[ -n "$TIMEOUT" ] || TIMEOUT=900
OUT=build/wii-settings-test
winpath() { cygpath -w "$1" 2>/dev/null || echo "$1"; }
fail() { printf 'SETTINGS FAIL %s\n' "$*"; exit 1; }
missing() { fail "missing $1"; }

case $TIMEOUT in *[!0-9]*|'') fail "invalid TIMEOUT" ;; esac
[ "$TIMEOUT" -gt 0 ] || fail "invalid TIMEOUT"
[ -s "$ROOT/files/System/Core.u" ] || missing "files/System/Core.u"

mkdir -p "$ROOT/$OUT/user" || fail "cannot create settings test output directory"
: > "$ROOT/$OUT/run.status"

echo "== Wii settings test build"
sh "$ROOT/tools/docker-make.sh" cmake -S Source -B "$OUT" -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE=/src/Source/cmake/Wii.toolchain.cmake -DUT99WII_SETTINGS_TEST=ON >/dev/null \
	|| fail "Wii settings test configuration failed"
sh "$ROOT/tools/docker-make.sh" cmake --build "$OUT" --target UT99Wii >/dev/null \
	|| fail "Wii settings test build failed"

echo "== Dolphin settings test"
MSYS_NO_PATHCONV=1 docker build -q -t "$IMAGE" "$(winpath "$ROOT/tools/dolphin_docker")" >/dev/null \
	|| fail "Dolphin image build failed"
MSYS_NO_PATHCONV=1 docker run --rm --shm-size=4g -v "$(winpath "$ROOT"):/src" -w /src/files "$IMAGE" sh -c '
	set -eu
	OUT=$1
	TIMEOUT=$2
	SD=/tmp/settings-sd.raw
	USER_ROOT=/src/$OUT/user
	mkdir -p "$USER_ROOT"
	truncate -s 1G "$SD" || { echo "SETTINGS FAIL create SD image"; exit 1; }
	mkfs.vfat -F 32 "$SD" >/dev/null || { echo "SETTINGS FAIL format SD image"; exit 1; }
	export MTOOLS_SKIP_CHECK=1
	mmd -i "$SD" ::/apps ::/apps/ut99wii ::/apps/ut99wii/System
	mcopy -i "$SD" System/*.u System/*.int ::/apps/ut99wii/System/ || { echo "SETTINGS FAIL copy System packages"; exit 1; }
	set_stage() {
		printf "%s\n" "$1" > "/src/$OUT/stage.txt"
		mcopy -o -i "$SD" "/src/$OUT/stage.txt" ::/apps/ut99wii/settings-stage.txt
	}
	prepare_user() {
		mkdir -p "$USER_ROOT/$1/Config"
		printf "[Analytics]\nPermissionAsked = True\nEnabled = False\n" > "$USER_ROOT/$1/Config/Dolphin.ini"
		printf "[Logs]\nOSREPORT = True\n[Options]\nVerbosity = 2\nWriteToConsole = True\n" > "$USER_ROOT/$1/Config/Logger.ini"
	}
	run_phase() {
		PHASE=$1
		prepare_user "$PHASE"
		LOG=/tmp/settings-$PHASE.log
		: > "$LOG"
		dolphin-emu-nogui -p headless -u "$USER_ROOT/$PHASE" \
			-C "Dolphin.Core.GFXBackend=Null" -C "Dolphin.DSP.Backend=No Audio Output" \
			-C "Dolphin.Core.WiiSDCard=True" -C "Dolphin.General.WiiSDCardPath=$SD" \
			-e /src/build/wii-settings-test/boot.dol > "$LOG" 2>&1 &
		PID=$!
		ELAPSED=0
		while [ "$ELAPSED" -lt "$TIMEOUT" ]; do
			if grep -q "UT99Wii: exit" "$LOG"; then break; fi
			if ! kill -0 "$PID" 2>/dev/null; then break; fi
			sleep 1
			ELAPSED=$((ELAPSED+1))
		done
		if ! grep -q "UT99Wii: exit" "$LOG"; then
			kill -9 "$PID" 2>/dev/null || true
			wait "$PID" 2>/dev/null || true
			cp "$LOG" "/src/$OUT/phase-$PHASE.log"
			echo "SETTINGS FAIL phase $PHASE did not exit"
			exit 1
		fi
		sleep 2
		kill -9 "$PID" 2>/dev/null || true
		wait "$PID" 2>/dev/null || true
		cp "$LOG" "/src/$OUT/phase-$PHASE.log"
		grep -q "UTW_SETTINGS phase_$PHASE " "$LOG" || { echo "SETTINGS FAIL phase $PHASE marker missing"; exit 1; }
	}
	# The engine writes CRLF; strip CR so the line-anchored greps match.
	read_sd() {
		mcopy -n -i "$SD" "::/apps/ut99wii/System/$1" - | tr -d "\r" > "/src/$OUT/$2"
	}
	copy_ini_out() {
		read_sd UnrealTournament.ini readback-UnrealTournament.ini
		read_sd User.ini readback-User.ini
	}
	set_stage a
	run_phase a
	copy_ini_out
	grep -q "^SafeArea=17$" "/src/$OUT/readback-UnrealTournament.ini" || { echo "SETTINGS FAIL phase a system write missing"; exit 1; }
	grep -q "^F12=Button bFire | Fire$" "/src/$OUT/readback-User.ini" || { echo "SETTINGS FAIL phase a binding write missing"; exit 1; }

	set_stage b
	run_phase b

	# Retail PC inis (about 10 KB) must still be moved aside.
	mcopy -o -i "$SD" System/UnrealTournament.ini ::/apps/ut99wii/System/UnrealTournament.ini
	mcopy -o -i "$SD" System/User.ini ::/apps/ut99wii/System/User.ini
	set_stage c
	run_phase c
	mcopy -o -i "$SD" ::/apps/ut99wii/System/UnrealTournament.ini.pc.bak "/src/$OUT/readback-pc.bak" || { echo "SETTINGS FAIL phase c PC backup missing"; exit 1; }
	cmp -s System/UnrealTournament.ini "/src/$OUT/readback-pc.bak" || { echo "SETTINGS FAIL phase c PC backup contents"; exit 1; }
	mcopy -o -i "$SD" ::/apps/ut99wii/System/User.ini.pc.bak "/src/$OUT/readback-user-pc.bak" || { echo "SETTINGS FAIL phase c PC User.ini backup missing"; exit 1; }
	cmp -s System/User.ini "/src/$OUT/readback-user-pc.bak" || { echo "SETTINGS FAIL phase c PC User.ini backup contents"; exit 1; }
	copy_ini_out
	grep -q "^ViewportManager=WiiDrv.WiiClient$" "/src/$OUT/readback-UnrealTournament.ini" || { echo "SETTINGS FAIL phase c Wii ini missing"; exit 1; }
	grep -q "^IniVersion=1$" "/src/$OUT/readback-User.ini" || { echo "SETTINGS FAIL phase c User.ini defaults missing"; exit 1; }

	sed -i "/^DefaultServerGame=/d; s/^SafeArea=.*/SafeArea=0/; s/^UpdateServerAddress=.*/UpdateServerAddress=203.0.113.1/; s/^GUIScale=.*/GUIScale=1.000000/; s/^IniVersion=6$/IniVersion=1/" "/src/$OUT/readback-UnrealTournament.ini"
	sed -i "/^IRYawRange=/d; s/^IniVersion=1$/IniVersion=0/" "/src/$OUT/readback-User.ini"
	sed -i "/^\[Engine.Input\]/a F12=Button bFire | Fire" "/src/$OUT/readback-User.ini"
	mcopy -o -i "$SD" "/src/$OUT/readback-UnrealTournament.ini" ::/apps/ut99wii/System/UnrealTournament.ini
	mcopy -o -i "$SD" "/src/$OUT/readback-User.ini" ::/apps/ut99wii/System/User.ini
	set_stage d
	run_phase d
	copy_ini_out
	grep -q "^DefaultServerGame=Botpack.DeathMatchPlus$" "/src/$OUT/readback-UnrealTournament.ini" || { echo "SETTINGS FAIL phase d default key not merged"; exit 1; }
	grep -q "^IniVersion=6$" "/src/$OUT/readback-UnrealTournament.ini" || { echo "SETTINGS FAIL phase d version not updated"; exit 1; }
	grep -q "^SafeArea=7$" "/src/$OUT/readback-UnrealTournament.ini" || { echo "SETTINGS FAIL phase d forced key not updated"; exit 1; }
	grep -q "^GUIScale=1.5$" "/src/$OUT/readback-UnrealTournament.ini" || { echo "SETTINGS FAIL phase d menu scale not forced"; exit 1; }
	[ "$(grep -c "^UpdateServerAddress=0.0.0.0$" "/src/$OUT/readback-UnrealTournament.ini")" -eq 2 ] || { echo "SETTINGS FAIL phase d update server keys not forced"; exit 1; }
	grep -q "^F12=Button bFire | Fire$" "/src/$OUT/readback-User.ini" || { echo "SETTINGS FAIL phase d binding lost"; exit 1; }
	grep -q "^IRYawRange=50.0$" "/src/$OUT/readback-User.ini" || { echo "SETTINGS FAIL phase d User.ini default key not merged"; exit 1; }
	grep -q "^IniVersion=1$" "/src/$OUT/readback-User.ini" || { echo "SETTINGS FAIL phase d User.ini version not updated"; exit 1; }

	mmd -i "$SD" ::/apps/ut99wii/System/UnrealTournament.ini.tmp
	set_stage e
	run_phase e
	grep -q "Config write failed: .*UnrealTournament.ini (temp write)" "/src/$OUT/phase-e.log" || { echo "SETTINGS FAIL phase e write failure not logged"; exit 1; }
	read_sd UnrealTournament.ini readback-UnrealTournament.ini
	grep -q "^SafeArea=7$" "/src/$OUT/readback-UnrealTournament.ini" || { echo "SETTINGS FAIL phase e old file changed"; exit 1; }
	cp "$SD" "/src/$OUT/sd.raw"
' sh "$OUT" "$TIMEOUT" || fail "Dolphin settings phases failed"

echo "SETTINGS PASS"

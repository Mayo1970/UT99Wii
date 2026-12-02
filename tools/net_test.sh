#!/bin/sh
# UTW-21: two Dolphin instances play a LAN match, joined by IP and by the LAN browser.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT" || exit 2
IMAGE="$(printenv DOLPHIN_IMAGE)"
[ -n "$IMAGE" ] || IMAGE=ut99wii-dolphin:2506
TIMEOUT="$(printenv TIMEOUT)"
[ -n "$TIMEOUT" ] || TIMEOUT=900
RENDEV="$(printenv RENDEV)"
[ -n "$RENDEV" ] || RENDEV=WiiDrv.NullRenderDevice
OUT=build/wii-net-test
RUN_ID="$(date +%s)-$$"
NETWORK="utw21-net-$RUN_ID"
HOST_CONTAINER="utw21-host-$RUN_ID"
CLIENT_CONTAINER="utw21-client-$RUN_ID"
NETWORK_CREATED=0
HOST_CREATED=0
CLIENT_CREATED=0
winpath() { cygpath -w "$1" 2>/dev/null || echo "$1"; }
fail() { printf 'NET FAIL: %s\n' "$*"; exit 1; }
missing() { printf 'NET FAIL: missing %s\n' "$1"; exit 2; }

case $TIMEOUT in *[!0-9]*|'') printf 'NET FAIL: invalid TIMEOUT\n'; exit 2 ;; esac
[ "$TIMEOUT" -gt 0 ] || { printf 'NET FAIL: invalid TIMEOUT\n'; exit 2; }

cleanup() {
	for NAME in "$HOST_CONTAINER" "$CLIENT_CONTAINER"; do
		ROLE=${NAME#utw21-}
		ROLE=${ROLE%%-*}
		MSYS_NO_PATHCONV=1 docker exec "$NAME" cat /tmp/dolphin.log > "$ROOT/$OUT/logs/$ROLE.last.log" 2>/dev/null || true
	done
	if [ "$CLIENT_CREATED" -eq 1 ]; then docker rm -f "$CLIENT_CONTAINER" >/dev/null 2>&1 || true; fi
	if [ "$HOST_CREATED" -eq 1 ]; then docker rm -f "$HOST_CONTAINER" >/dev/null 2>&1 || true; fi
	if [ "$NETWORK_CREATED" -eq 1 ]; then docker network rm "$NETWORK" >/dev/null 2>&1 || true; fi
}
trap cleanup EXIT INT TERM

for f in System/Core.u System/Engine.u System/BotPack.u System/UTMenu.u System/IpDrv.u \
	System/IpServer.u System/UBrowser.u System/Core.int System/Engine.int System/Botpack.int \
	Maps/Entry.unr "Maps/DM-Deck16][.unr" Maps/DM-Turbine.unr; do
	[ -s "$ROOT/files/$f" ] || missing "files/$f"
done
for d in Textures Sounds Music; do
	[ -d "$ROOT/files/$d" ] || missing "files/$d/"
	find "$ROOT/files/$d" -type f -print -quit | grep -q . || missing "files/$d contents"
done
[ -s "$ROOT/packaging/wii/System/UnrealTournament.ini" ] || missing "packaging/wii/System/UnrealTournament.ini"
[ -s "$ROOT/packaging/wii/System/User.ini" ] || missing "packaging/wii/System/User.ini"

mkdir -p "$ROOT/$OUT/ini/host" "$ROOT/$OUT/ini/client" "$ROOT/$OUT/logs" \
	"$ROOT/$OUT/user-host/Config" "$ROOT/$OUT/user-client/Config" || fail "cannot create net test output directory"
rm -f "$ROOT/$OUT"/logs/*.log "$ROOT/$OUT"/run-*.status
for ROLE in host client; do
	sed "s|^GameRenderDevice=.*|GameRenderDevice=$RENDEV|; s|^WindowedRenderDevice=.*|WindowedRenderDevice=$RENDEV|; s|^RenderDevice=.*|RenderDevice=$RENDEV|" \
		"$ROOT/packaging/wii/System/UnrealTournament.ini" > "$ROOT/$OUT/ini/$ROLE/UnrealTournament.ini" || fail "cannot write $ROLE ini"
	cat >> "$ROOT/$OUT/ini/$ROLE/UnrealTournament.ini" <<NET_INI
[Botpack.DeathMatchPlus]
InitialBots=2
MinPlayers=4
NetWait=0
TimeLimit=0
FragLimit=0

[UT99Wii.NetTest]
Role=$ROLE
HostName=uthost
HostIP=127.0.0.1
NET_INI
	# The menu asks questions while the name is Player or no ngStats choice is saved.
	sed "s|^Name=Player|Name=Wii$ROLE|" "$ROOT/packaging/wii/System/User.ini" > "$ROOT/$OUT/ini/$ROLE/User.ini" || fail "cannot copy $ROLE User.ini"
	printf '\n[Engine.PlayerPawn]\nngSecretSet=True\n' >> "$ROOT/$OUT/ini/$ROLE/User.ini" || fail "cannot write $ROLE User.ini"
	printf '[Analytics]\nPermissionAsked = True\nEnabled = False\n' > "$ROOT/$OUT/user-$ROLE/Config/Dolphin.ini" || fail "cannot write $ROLE Dolphin.ini"
	printf '[Logs]\nOSREPORT = True\n[Options]\nVerbosity = 2\nWriteToConsole = True\n' > "$ROOT/$OUT/user-$ROLE/Config/Logger.ini" || fail "cannot write $ROLE Logger.ini"
done

echo "== Wii network test build"
sh "$ROOT/tools/docker-make.sh" cmake -S Source -B "$OUT" -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE=/src/Source/cmake/Wii.toolchain.cmake -DUT99WII_NET_TEST=ON >/dev/null \
	|| fail "Wii network test configuration failed"
sh "$ROOT/tools/docker-make.sh" cmake --build "$OUT" --target UT99Wii >/dev/null \
	|| fail "Wii network test build failed"

MSYS_NO_PATHCONV=1 docker build -q -t "$IMAGE" "$(winpath "$ROOT/tools/dolphin_docker")" >/dev/null \
	|| fail "Dolphin image build failed"
MSYS_NO_PATHCONV=1 docker network create "$NETWORK" >/dev/null || fail "Docker network creation failed"
NETWORK_CREATED=1

run_role() {
	ROLE=$1
	NAME=$2
	ALIAS=$3
	MSYS_NO_PATHCONV=1 docker run -d --name "$NAME" --network "$NETWORK" $ALIAS --shm-size=4g \
		-v "$(winpath "$ROOT"):/src" -w /src/files "$IMAGE" sh -c '
		set -u
		ROLE=$1
		OUT=$2
		TIMEOUT=$3
		SD=/tmp/sd.raw
		LOG=/tmp/dolphin.log
		STATUS=/src/$OUT/run-$ROLE.status
		USER_DIR=/src/$OUT/user-$ROLE
		: > "$LOG"
		setup_fail() { printf "setup: %s\n" "$1" >> "$LOG"; cp "$LOG" "/src/$OUT/logs/$ROLE.log"; printf "setup\n" > "$STATUS"; exit 0; }
		truncate -s 1G "$SD" || setup_fail "cannot create SD image"
		mkfs.vfat -F 32 "$SD" >/dev/null || setup_fail "cannot format FAT32 SD image"
		export MTOOLS_SKIP_CHECK=1
		mmd -i "$SD" ::/apps ::/apps/ut99wii ::/apps/ut99wii/System ::/apps/ut99wii/Maps \
			::/apps/ut99wii/Textures ::/apps/ut99wii/Sounds ::/apps/ut99wii/Music \
			|| setup_fail "cannot create SD directory tree"
		mcopy -i "$SD" System/*.u System/*.int "/src/$OUT/ini/$ROLE/UnrealTournament.ini" \
			"/src/$OUT/ini/$ROLE/User.ini" ::/apps/ut99wii/System/ \
			|| setup_fail "cannot copy System packages or ini files"
		mcopy -i "$SD" Maps/Entry.unr "Maps/DM-Deck16][.unr" Maps/DM-Turbine.unr ::/apps/ut99wii/Maps/ \
			|| setup_fail "cannot copy map files"
		for DIR in Textures Sounds Music; do
			mcopy -s -i "$SD" "$DIR"/* "::/apps/ut99wii/$DIR/" || setup_fail "cannot copy $DIR files"
		done
		dolphin-emu-nogui -p headless -u "$USER_DIR" \
			-C "Dolphin.Core.GFXBackend=Null" -C "Dolphin.DSP.Backend=No Audio Output" \
			-C "Dolphin.Core.WiiSDCard=True" -C "Dolphin.General.WiiSDCardPath=$SD" \
			-e "/src/$OUT/boot.dol" > "$LOG" 2>&1 &
		PID=$!
		ELAPSED=0
		RESULT=timeout
		while [ "$ELAPSED" -lt "$TIMEOUT" ]; do
			if grep -q "UT99Wii: exit" "$LOG"; then RESULT=exit; break; fi
			if ! kill -0 "$PID" 2>/dev/null; then RESULT=stopped; break; fi
			sleep 1
			ELAPSED=$((ELAPSED+1))
		done
		if [ "$RESULT" = exit ]; then sleep 5; fi
		kill -9 "$PID" 2>/dev/null || true
		wait "$PID" 2>/dev/null || true
		cp "$LOG" "/src/$OUT/logs/$ROLE.log"
		printf "%s\n" "$RESULT" > "$STATUS"
		cat "$LOG"
		' sh "$ROLE" "$OUT" "$TIMEOUT" >/dev/null
}

wait_host_ready() {
	ELAPSED=0
	while [ "$ELAPSED" -lt 180 ]; do
		if MSYS_NO_PATHCONV=1 docker exec "$HOST_CONTAINER" sh -c 'grep -q "HOST READY" /tmp/dolphin.log' 2>/dev/null; then
			return 0
		fi
		if MSYS_NO_PATHCONV=1 docker exec "$HOST_CONTAINER" sh -c 'grep -q "UTW_NET FAIL" /tmp/dolphin.log' 2>/dev/null; then
			return 1
		fi
		RUNNING="$(MSYS_NO_PATHCONV=1 docker inspect -f '{{.State.Running}}' "$HOST_CONTAINER" 2>/dev/null || true)"
		[ "$RUNNING" = true ] || return 1
		sleep 1
		ELAPSED=$((ELAPSED+1))
	done
	return 1
}

wait_both_exit() {
	ELAPSED=0
	while [ "$ELAPSED" -lt "$TIMEOUT" ]; do
		HOST_EXIT=0
		CLIENT_EXIT=0
		if MSYS_NO_PATHCONV=1 docker exec "$HOST_CONTAINER" sh -c 'grep -q "UT99Wii: exit" /tmp/dolphin.log' 2>/dev/null; then HOST_EXIT=1; fi
		if MSYS_NO_PATHCONV=1 docker exec "$CLIENT_CONTAINER" sh -c 'grep -q "UT99Wii: exit" /tmp/dolphin.log' 2>/dev/null; then CLIENT_EXIT=1; fi
		[ -s "$ROOT/$OUT/logs/host.log" ] && grep -q "UT99Wii: exit" "$ROOT/$OUT/logs/host.log" && HOST_EXIT=1
		[ -s "$ROOT/$OUT/logs/client.log" ] && grep -q "UT99Wii: exit" "$ROOT/$OUT/logs/client.log" && CLIENT_EXIT=1
		if [ "$HOST_EXIT" -eq 1 ] && [ "$CLIENT_EXIT" -eq 1 ] \
			&& [ -s "$ROOT/$OUT/logs/host.log" ] && [ -s "$ROOT/$OUT/logs/client.log" ] \
			&& [ -s "$ROOT/$OUT/run-host.status" ] && [ -s "$ROOT/$OUT/run-client.status" ]; then
			return 0
		fi
		HOST_RUNNING="$(MSYS_NO_PATHCONV=1 docker inspect -f '{{.State.Running}}' "$HOST_CONTAINER" 2>/dev/null || true)"
		CLIENT_RUNNING="$(MSYS_NO_PATHCONV=1 docker inspect -f '{{.State.Running}}' "$CLIENT_CONTAINER" 2>/dev/null || true)"
		if { [ "$HOST_RUNNING" != true ] && [ "$HOST_EXIT" -eq 0 ]; } || { [ "$CLIENT_RUNNING" != true ] && [ "$CLIENT_EXIT" -eq 0 ]; }; then
			return 1
		fi
		sleep 1
		ELAPSED=$((ELAPSED+1))
	done
	return 1
}

run_role host "$HOST_CONTAINER" "--network-alias uthost" || fail "cannot start host container"
HOST_CREATED=1
wait_host_ready || fail "host did not report HOST READY"
HOST_IP="$(MSYS_NO_PATHCONV=1 docker inspect -f '{{range .NetworkSettings.Networks}}{{.IPAddress}}{{end}}' "$HOST_CONTAINER" 2>/dev/null)"
[ -n "$HOST_IP" ] || fail "could not inspect host container IP"
sed "s|^HostIP=.*|HostIP=$HOST_IP|" "$ROOT/$OUT/ini/client/UnrealTournament.ini" > "$ROOT/$OUT/ini/client.tmp" \
	|| fail "cannot set client HostIP"
mv "$ROOT/$OUT/ini/client.tmp" "$ROOT/$OUT/ini/client/UnrealTournament.ini" || fail "cannot update client ini"
run_role client "$CLIENT_CONTAINER" "" || fail "cannot start client container"
CLIENT_CREATED=1
wait_both_exit || fail "both Dolphin instances did not reach UT99Wii: exit"

for ROLE in host client; do
	LOG="$ROOT/$OUT/logs/$ROLE.log"
	[ -s "$LOG" ] || fail "$ROLE log missing"
	STATUS="$(cat "$ROOT/$OUT/run-$ROLE.status" 2>/dev/null || true)"
	[ "$STATUS" = exit ] || fail "$ROLE Dolphin status was $STATUS"
	# The retail shield belt script reads its owner before the client has received it.
	ERROR_LINE="$(grep -v 'UT_ShieldBeltEffect.Timer.*Accessed None' "$LOG" | grep -Ei 'Warning:|ScriptWarning:|Critical:|Error|Failed to|Accessed None|assertion|check failed|History:|Guard history|Guard:|Invalid (read|write)' | tr -d '\r' | head -n 1 || true)"
	[ -z "$ERROR_LINE" ] || fail "$ROLE engine/Dolphin log: $ERROR_LINE"
	if grep -q 'UTW_NET FAIL' "$LOG"; then
		FAIL_LINE="$(grep 'UTW_NET FAIL' "$LOG" | tail -n 1 | tr -d '\r')"
		fail "$ROLE: $FAIL_LINE"
	fi
	grep -q 'UTW_NET PASS' "$LOG" || fail "$ROLE UTW_NET PASS line missing"
done

echo "NET PASS"

#!/bin/sh
# Builds and runs the timed Wii profiler in headless Dolphin.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
IMAGE="$(printenv DOLPHIN_IMAGE)"
[ -n "$IMAGE" ] || IMAGE=ut99wii-dolphin:2506
MAP="$(printenv MAP)"
[ -n "$MAP" ] || MAP='DM-Deck16]['
BOTS="$(printenv BOTS)"
[ -n "$BOTS" ] || BOTS=8
DURATION="$(printenv DURATION)"
# CYCLE: comma list of maps loaded after MAP, DURATION seconds each (long session memory test).
CYCLE="$(printenv CYCLE)"
# SAMPLE=0 drops the CPU sampler, whose buffer (about 70 KB per second) changes memory results.
SAMPLE="$(printenv SAMPLE)"
[ -n "$SAMPLE" ] || SAMPLE=1
case $SAMPLE in 0) NOSAMPLE=ON ;; 1) NOSAMPLE=OFF ;; *) echo "SAMPLE must be 0 or 1"; exit 1 ;; esac
[ -n "$DURATION" ] || DURATION=60
TRACE_VERIFY="$(printenv TRACE_VERIFY)"
[ -n "$TRACE_VERIFY" ] || TRACE_VERIFY=0
VSYNC="$(printenv VSYNC)"
[ -n "$VSYNC" ] || VSYNC=1
SYNCGPU="$(printenv SYNCGPU)"
[ -n "$SYNCGPU" ] || SYNCGPU=0
GFX="$(printenv GFX)"
[ -n "$GFX" ] || GFX=Null
RENDEV="$(printenv RENDEV)"
[ -n "$RENDEV" ] || RENDEV=GXDrv.GXRenderDevice
TIMEOUT="$(printenv TIMEOUT)"
[ -n "$TIMEOUT" ] || TIMEOUT=900
SD_CLUSTER_KB="$(printenv SD_CLUSTER_KB)"
[ -n "$SD_CLUSTER_KB" ] || SD_CLUSTER_KB=32
BUILD_OUT=build/wii-prof-run
OUT=build/prof-run
winpath() { cygpath -w "$1" 2>/dev/null || echo "$1"; }
fail() { printf 'PROF FAIL: %s\n' "$*"; exit 1; }
missing() { printf 'PROF FAIL: missing %s\n' "$1"; exit 2; }

case $BOTS in *[!0-9]*|'') fail "invalid BOTS" ;; esac
case $DURATION in *[!0-9]*|'') fail "invalid DURATION" ;; esac
case $TIMEOUT in *[!0-9]*|'') fail "invalid TIMEOUT" ;; esac
[ "$DURATION" -gt 0 ] || fail "invalid DURATION"
[ "$TIMEOUT" -gt 0 ] || fail "invalid TIMEOUT"
case $VSYNC in 0|1) ;; *) fail "VSYNC must be 0 or 1" ;; esac
case $TRACE_VERIFY in 0|1) ;; *) fail "TRACE_VERIFY must be 0 or 1" ;; esac
case $SYNCGPU in 0|1) ;; *) fail "SYNCGPU must be 0 or 1" ;; esac
case $SD_CLUSTER_KB in 4|8|16|32) ;; *) fail "SD_CLUSTER_KB must be 4, 8, 16 or 32" ;; esac
case $GFX in Null|Vulkan) ;; *) fail "GFX must be Null or Vulkan" ;; esac

for f in System/Core.u System/Engine.u System/BotPack.u System/UTMenu.u System/IpDrv.u \
	System/Core.int System/Engine.int System/Botpack.int Maps/Entry.unr "Maps/$MAP.unr"; do
	[ -s "$ROOT/files/$f" ] || missing "files/$f"
done
OLDIFS=$IFS; IFS=,
for m in $CYCLE; do [ -s "$ROOT/files/Maps/$m.unr" ] || missing "files/Maps/$m.unr"; done
IFS=$OLDIFS
for d in Textures Sounds Music; do
	[ -d "$ROOT/files/$d" ] || missing "files/$d/"
	find "$ROOT/files/$d" -type f -print -quit | grep -q . || missing "files/$d contents"
done

mkdir -p "$ROOT/$OUT/ini" "$ROOT/$OUT/user/Config" || fail "cannot create profiler output directory"
if [ "$VSYNC" = 1 ]; then USE_VSYNC=True; else USE_VSYNC=False; fi
sed "s|^UseVSync=.*|UseVSync=$USE_VSYNC|; s|^GameRenderDevice=.*|GameRenderDevice=$RENDEV|; s|^WindowedRenderDevice=.*|WindowedRenderDevice=$RENDEV|; s|^RenderDevice=.*|RenderDevice=$RENDEV|" \
	"$ROOT/packaging/wii/System/UnrealTournament.ini" > "$ROOT/$OUT/ini/UnrealTournament.ini" \
	|| fail "cannot copy Wii UnrealTournament.ini"
cat >> "$ROOT/$OUT/ini/UnrealTournament.ini" <<PROFILE_INI
[Botpack.DeathMatchPlus]
InitialBots=$BOTS
MinPlayers=$BOTS
NetWait=0
TimeLimit=0
FragLimit=0
PROFILE_INI
cp "$ROOT/packaging/wii/System/User.ini" "$ROOT/$OUT/ini/User.ini" || fail "cannot copy User.ini"
printf '[Analytics]\nPermissionAsked = True\nEnabled = False\n' > "$ROOT/$OUT/user/Config/Dolphin.ini" || fail "cannot write Dolphin.ini"
printf '[Logs]\nOSREPORT = True\n[Options]\nVerbosity = 2\nWriteToConsole = True\n' > "$ROOT/$OUT/user/Config/Logger.ini" || fail "cannot write Logger.ini"
: > "$ROOT/$OUT/run.status"

echo "== Wii profiling build"
sh "$ROOT/tools/docker-make.sh" cmake -S Source -B "$BUILD_OUT" -G Ninja \
	-DCMAKE_TOOLCHAIN_FILE=/src/Source/cmake/Wii.toolchain.cmake \
	-DUT99WII_PROFILE=ON -DUT99WII_PROFILE_RUN=ON -DUT99WII_LOG_FILE=OFF \
	"-DUT99WII_TRACE_VERIFY=$TRACE_VERIFY" \
	"-DUT99WII_PROFILE_MAP=$MAP" "-DUT99WII_PROFILE_SECONDS=$DURATION" "-DUT99WII_PROFILE_CYCLE=$CYCLE" "-DUT99WII_PROFILE_NOSAMPLE=$NOSAMPLE" >/dev/null \
	|| fail "Wii profiling configuration failed"
sh "$ROOT/tools/docker-make.sh" cmake --build "$BUILD_OUT" --target UT99Wii >/dev/null \
	|| fail "Wii profiling build failed"

echo "== Dolphin profiler run ($MAP, $BOTS bots, ${DURATION}s, vsync=$VSYNC, syncgpu=$SYNCGPU, $GFX)"
MSYS_NO_PATHCONV=1 docker build -q -t "$IMAGE" "$(winpath "$ROOT/tools/dolphin_docker")" >/dev/null \
	|| fail "Dolphin image build failed"
rm -f "$ROOT/$OUT/prof_samples.bin" "$ROOT/$OUT/cpu_profile.txt"
MSYS_NO_PATHCONV=1 docker run --rm --shm-size=4g -v "$(winpath "$ROOT"):/src" -w /src/files "$IMAGE" sh -c '
	set -u
	OUT=/src/$1
	BUILD=/src/$2
	TIMEOUT=$3
	MAP=$4
	GFX=$5
	SYNCGPU=$7
	CYCLE=$8
	if [ "$SYNCGPU" = 1 ]; then CPU_THREAD=True; GPU_SYNC=True; else CPU_THREAD=False; GPU_SYNC=False; fi
	SD=/tmp/sd.raw
	U=/tmp/user
	mkdir -p "$U" && cp -r "$OUT/user/Config" "$U/" || { printf "setup: cannot copy Dolphin config\n" > "$OUT/run.status"; exit 0; }
	LOG=$OUT/dolphin.log
	: > "$OUT/dolphin.log"
	setup_fail() { printf "setup: %s\n" "$1" > "$OUT/run.status"; exit 0; }
	# FAT32 needs 65525+ clusters; SD Formatter uses 32 KB clusters on 8-32 GB cards.
	truncate -s $(($6*256))M "$SD" || setup_fail "cannot create SD image"
	mkfs.vfat -F 32 -s $(($6*2)) "$SD" >/dev/null || setup_fail "cannot format FAT32 SD image"
	export MTOOLS_SKIP_CHECK=1
	seed_sysconf() {
		dolphin-emu-nogui -p headless -u "$U" -C Dolphin.Core.GFXBackend=Null \
			-C Dolphin.Core.CPUThread=False -C Dolphin.Core.FallbackRegion=1 \
			-C "Dolphin.DSP.Backend=No Audio Output" -C Dolphin.Core.WiiSDCard=True \
			-C Dolphin.General.WiiSDCardPath="$SD" -e "$BUILD/boot.dol" >/tmp/dolphin-seed.log 2>&1 &
		SEED_PID=$!
		T=0
		while [ "$T" -lt 15 ] && kill -0 "$SEED_PID" 2>/dev/null; do sleep 1; T=$((T+1)); done
		kill -TERM "$SEED_PID" 2>/dev/null || true
		T=0
		while [ "$T" -lt 15 ] && kill -0 "$SEED_PID" 2>/dev/null; do sleep 1; T=$((T+1)); done
		kill -9 "$SEED_PID" 2>/dev/null || true
		wait "$SEED_PID" 2>/dev/null || true
	}
	seed_sysconf
	seed_sysconf
	SYSCONF="$U/Wii/shared2/sys/SYSCONF"
	[ -s "$SYSCONF" ] || setup_fail "failed to create SYSCONF"
	for KV in PGS=0 E60=0 AR=0; do
		KEY=IPL.${KV%=*}
		POS=$(grep -abo "$KEY" "$SYSCONF" | head -n 1 | cut -d: -f1)
		[ -n "$POS" ] || setup_fail "SYSCONF key missing: $KEY"
		printf "\00${KV#*=}" | dd of="$SYSCONF" bs=1 seek=$((POS+${#KEY})) conv=notrunc 2>/dev/null \
			|| setup_fail "cannot update SYSCONF key: $KEY"
	done
	mmd -i "$SD" ::/apps ::/apps/ut99wii ::/apps/ut99wii/System ::/apps/ut99wii/Maps \
		::/apps/ut99wii/Textures ::/apps/ut99wii/Sounds ::/apps/ut99wii/Music \
		|| setup_fail "cannot create SD directory tree"
	mcopy -i "$SD" "$BUILD/boot.dol" /src/packaging/wii/meta.xml /src/packaging/wii/icon.png \
		::/apps/ut99wii/ || setup_fail "cannot copy Wii app files"
	mcopy -i "$SD" System/*.u System/*.int ::/apps/ut99wii/System/ \
		|| setup_fail "cannot copy System packages"
	mcopy -i "$SD" "$OUT/ini/UnrealTournament.ini" "$OUT/ini/User.ini" ::/apps/ut99wii/System/ \
		|| setup_fail "cannot copy benchmark inis"
	mcopy -i "$SD" Maps/Entry.unr "Maps/$MAP.unr" ::/apps/ut99wii/Maps/ || setup_fail "cannot copy maps"
	OLDIFS=$IFS; IFS=,
	for M in $CYCLE; do
		mcopy -D o -i "$SD" "Maps/$M.unr" ::/apps/ut99wii/Maps/ || setup_fail "cannot copy cycle map $M"
	done
	IFS=$OLDIFS
	for DIR in Textures Sounds Music; do
		mcopy -s -i "$SD" "$DIR"/* "::/apps/ut99wii/$DIR/" || setup_fail "cannot copy $DIR files"
	done
	if [ "$GFX" = Vulkan ]; then
		export VK_ICD_FILENAMES=/usr/share/vulkan/icd.d/lvp_icd.json
	fi
	: > "$LOG"
	dolphin-emu-nogui -p headless -u "$U" -C "Dolphin.Core.GFXBackend=$GFX" \
		-C "Dolphin.Core.CPUThread=$CPU_THREAD" -C "Dolphin.Core.SyncGPU=$GPU_SYNC" -C Dolphin.Core.FallbackRegion=1 \
		-C "Dolphin.DSP.Backend=No Audio Output" -C Dolphin.Core.WiiSDCard=True \
		-C Dolphin.General.WiiSDCardPath="$SD" -e "$BUILD/boot.dol" > "$LOG" 2>&1 &
	PID=$!
	T=0
	while [ "$T" -lt "$TIMEOUT" ] && kill -0 "$PID" 2>/dev/null && ! grep -q "UT99Wii: exit" "$LOG"; do
		sleep 5
		T=$((T+5))
	done
	sleep 5
	if grep -q "UT99Wii: exit" "$LOG"; then
		printf "exit\n" > "$OUT/run.status"
	elif kill -0 "$PID" 2>/dev/null; then
		printf "timeout\n" > "$OUT/run.status"
	else
		printf "stopped\n" > "$OUT/run.status"
	fi
	kill -9 "$PID" 2>/dev/null || true
	wait "$PID" 2>/dev/null || true
	# The CPU sampler writes next to the game; the file name is unique on the card.
	SAMPLES=$(mdir -/ -b -i "$SD" :: 2>/dev/null | grep -i "prof_samples.bin" | head -n 1)
	[ -z "$SAMPLES" ] || mcopy -n -i "$SD" "$SAMPLES" "$OUT/prof_samples.bin" || true
' sh "$OUT" "$BUILD_OUT" "$TIMEOUT" "$MAP" "$GFX" "$SD_CLUSTER_KB" "$SYNCGPU" "$CYCLE" || fail "Dolphin invocation failed"
if [ -s "$ROOT/$OUT/prof_samples.bin" ]; then
	sh "$ROOT/tools/docker-make.sh" powerpc-eabi-nm -C -n --defined-only "$BUILD_OUT/WiiLaunch/UT99Wii.elf" > "$ROOT/$OUT/syms.txt" \
		|| fail "cannot read ELF symbols"
	MAIN_THREAD="$(grep -ao 'PROFSAMPLES count=[0-9]* main=[0-9a-f]*' "$ROOT/$OUT/dolphin.log" | sed 's/.*main=//' | head -n 1)"
	(cd "$ROOT" && python3 tools/prof_report.py "$OUT/prof_samples.bin" "$OUT/syms.txt" "$OUT/cpu_profile.txt" $MAIN_THREAD --spikes "$OUT/dolphin.log") \
		|| fail "cannot write CPU profile"
fi

LOG="$ROOT/$OUT/dolphin.log"
[ -f "$LOG" ] || fail "Dolphin log missing"
grep -aE 'PROF(OVERHEAD|LOAD| n=|WORST|SUM|SPIKE|TEX|PRIME|SCRIPTTEX|CYCLE)|TRACECACHE|TRACEVERIFY|Memory \[|out of memory' "$LOG" \
	| sed -E 's/^.*((PROF(OVERHEAD|LOAD| n=|WORST|SUM|SPIKE|TEX|PRIME|SCRIPTTEX|CYCLE)|TRACECACHE|TRACEVERIFY|Memory \[|Wii out of memory).*)$/\1/' \
	| tr -d '\r' > "$ROOT/$OUT/prof.txt" || true
cat "$ROOT/$OUT/prof.txt"
STATUS="$(cat "$ROOT/$OUT/run.status" 2>/dev/null || true)"
[ "$STATUS" = exit ] || {
	if [ "$STATUS" = timeout ]; then printf 'UTW_PROF FAIL: dolphin_timeout\n'; fail "TIMEOUT after $TIMEOUT seconds (UT99Wii: exit line missing)"; fi
	printf 'UTW_PROF FAIL: dolphin_stopped (%s)\n' "$STATUS"
	fail "UT99Wii: exit line missing or Dolphin stopped ($STATUS)"
}
PATTERN='Warning:|ScriptWarning:|Critical:|Error|Failed to|Accessed None|assertion|check failed|History:|Guard history|Guard:|Invalid (read|write)'
ERROR_LINE="$(grep -aEi "$PATTERN" "$LOG" | tr -d '\r' | head -n 1 || true)"
[ -z "$ERROR_LINE" ] || { printf 'UTW_PROF FAIL: engine/Dolphin log: %s\n' "$ERROR_LINE"; fail "engine/Dolphin log: $ERROR_LINE"; }
if grep -aq 'UTW_PROF FAIL:' "$LOG"; then
	PROF_LINE="$(grep -a 'UTW_PROF FAIL:' "$LOG" | tail -n 1 | sed 's/^.*UTW_PROF FAIL: //' | tr -d '\r')"
	fail "$PROF_LINE"
fi
grep -aq 'PROFSUM ' "$LOG" || { printf 'UTW_PROF FAIL: summary_missing\n'; fail "PROFSUM line missing"; }
if [ "$TRACE_VERIFY" = 1 ]; then
	VERIFY_LINE="$(grep -a 'TRACEVERIFY traces=' "$LOG" | tail -n 1 | tr -d '\r')"
	[ -n "$VERIFY_LINE" ] || { printf 'UTW_PROF FAIL: trace_verify_summary_missing\n'; fail "TRACEVERIFY summary line missing"; }
	if printf '%s\n' "$VERIFY_LINE" | grep -Eq 'mismatches=[1-9][0-9]*'; then
		printf 'UTW_PROF FAIL: trace_verify_mismatch\n'
		fail "TRACEVERIFY reported a mismatch"
	fi
	printf '%s\n' "$VERIFY_LINE" | grep -Eq 'mismatches=0' || { printf 'UTW_PROF FAIL: trace_verify_summary_invalid\n'; fail "TRACEVERIFY mismatch count missing"; }
fi
grep -aq 'UTW_PROF PASS' "$LOG" || { printf 'UTW_PROF FAIL: pass_line_missing\n'; fail "UTW_PROF PASS line missing"; }
echo "UTW_PROF PASS"

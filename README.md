# UT99Wii

A native Wii port of Unreal Tournament (v400), built on [ut99dc](https://github.com/maximqaxd/ut99dc) by maximqaxd.

> [!NOTE]
> Unofficial fan port. No game data included.
> Requires legally obtained Unreal Tournament v400 (or v432) PC game files.
> Unreal Tournament, Unreal Engine and related trademarks are owned by Epic Games.
> This project is not affiliated with or endorsed by Epic Games.

## Status

Work in progress. The game does not boot on the Wii yet.

### Planned

- [ ] Native libogc platform layer (`WiiDrv`): video, files on SD/USB, timer, exit to the Homebrew Channel.
- [ ] Native GX/TEV render device (`GXDrv`).
- [ ] Big-endian loading of the PC packages (maps, textures, sounds, music, meshes).
- [ ] NTSC 480i/480p, PAL 576i and EuRGB60. 16:9 and 4:3.
- [ ] Wii Remote + Nunchuk with IR aim, Classic Controller and GameCube controller.
- [ ] USB keyboard and mouse.
- [ ] Sound effects and tracker music (`.umx`).
- [ ] Online play between Wii consoles (LAN and Internet).
- [ ] 60 FPS on a real Wii.
- [ ] Optional: online play with PC v436 servers.

## Install and build

See [INSTALLATION.md](INSTALLATION.md).

Short version:

1. Build with `tools/docker-make.sh dist` (or `tools/docker-make.ps1 dist` on Windows). The build runs in the devkitPPC Docker image.
2. Copy `dist/apps/ut99wii/` to `apps/ut99wii/` on the SD card or USB drive.
3. Add your own Unreal Tournament v400 game data to `apps/ut99wii/`.

The game data is not included. It is copyrighted. You must supply it.

## Profiling build

Run `make prof` to build the instrumented DOL in `dist-prof/apps/ut99wii/`. The matching ELF with symbols stays at `build/wii-prof/WiiLaunch/UT99Wii.elf`; boot that ELF in Dolphin to use the debugger and JIT block profiler. A profile build can also be run with `sh tools/profile_run.sh`; it launches a timed bot match in Dolphin and saves the full log and parsed `PROF*` lines under `build/prof-run/`. Options: MAP (default DM-Deck16][), BOTS (8), DURATION (60 s), VSYNC (1), SYNCGPU (0), GFX (Null or Vulkan), RENDEV. Set `SYNCGPU=1` to run Dolphin with CPU threading and GPU synchronization enabled, so `gpu` records the emulated GX wait; the default run keeps CPU threading off.

Each `PROF` line summarizes a window of 60 frames by default. Enter `PROF` in the console to print the current partial window. `frame` is average/worst frame time; `tick` is level ticks; `script` is top-level UnrealScript time; `render` is the remaining CPU render time; `gx` is GX submission CPU time; `gpu` is CPU wait time for GX; `vsync` is time waiting for retrace; `other` is frame time outside `UGameEngine::Tick`; `tex` is average uploads/converted KiB/upload CPU time (mip reads from SD included); `draws` and `presents` are average draw calls and total presents; and `missed` is missed retraces in the window. Appended counters report `prims` (`GX_Begin` calls), `verts` (submitted vertices), `texobj` (`GX_LoadTexObj` calls), `tlut` (`GX_LoadTlut` calls), `evict` (texture-cache evictions), `traces` (box BSP line traces), and `pchecks` (box BSP point checks), averaged per frame on `PROF` and `PROFSUM` and as the worst frame's counts on `PROFWORST`. `PROFWORST` gives the worst frame's breakdown. Script time overlaps tick and rendering because UnrealScript also runs from HUD and window drawing. `PROFLOAD` marks a level change or a frame over one second; those frames are left out of the windows and of `PROFSUM`. `PROFSUM` reports run averages, worst frame, missed retraces, the share over 16.7 ms, the share of windows with no missed retraces, and average `prims`, `verts`, `texobj`, `tlut`, `evict`, texture uploads (`tex`), `traces`, and `pchecks`. At exit, `TRACECACHE` reports the requested `appMalloc` bytes and plane counts for the active map, while `PROFTEXCACHE` prints the texture cache totals: uploads, light and fog map uploads, realtime re-uploads, `realtime_skips` (realtime textures whose texels did not change), evictions and TLUT uploads. Set `TRACE_VERIFY=1` when running `tools/profile_run.sh` to enable `-DUT99WII_TRACE_VERIFY` for a profile build; it compares level BSP box traces and point checks against the uncached path, prints the first four mismatches and a `TRACEVERIFY` summary, and fails the run if any mismatch is found. The default is `TRACE_VERIFY=0`.

Every build logs `Disc reads: calls=… sectors=… peak file readers=…` after `Startup time`: the SD/USB sector reads during startup and the most package files open at once. In a profile build, `PROFLOAD` also shows the running totals `disc calls`, `sectors` and `disc ms` at each level change. Use them to compare load times on the Wii.

Dolphin timings are emulated and do not predict Wii performance directly. The hardware measurement check is UTW-25.

## LAN play

Set up the Wii's Internet connection in Wii Settings before hosting or joining a LAN match. Allow UDP ports 7777, 7778, and 8777 through the network firewall.

The server browser's news (MOTD) tab is off: its update server no longer exists. The Wii ini sets `UpdateServerAddress=0.0.0.0` in `[UBrowser.UBrowserUpdateServerLink]` and `[UTBrowser.UTBrowserUpdateServerLink]`. Set a working server there if you have one.

## Wii controls

Planned default layout. You can rebind controls in the game options.

| Action | Wiimote + Nunchuk | Classic Controller | GameCube pad | Keyboard and mouse |
| --- | --- | --- | --- | --- |
| Move | Nunchuk stick | Left stick | Main stick | W A S D |
| Look / aim | IR pointer | Right stick | C-stick | Mouse |
| Fire | B | ZR | R | Left mouse button |
| Alt fire | A | ZL | L | Right mouse button |
| Jump | C | B (bottom) | A | Space |
| Crouch | Z | A (right) | B | C |
| Next weapon | D-pad right | R | Z | Mouse wheel |
| Previous weapon | D-pad left | L | D-pad left | Mouse wheel |
| Scores | Minus | Minus | D-pad down | F1 |
| Talk / console | D-pad down | X (top) | D-pad up | T / ~ |
| Menu | Plus | Plus | Start | Esc |
| Exit to Homebrew Channel | HOME | HOME | None | None |

### Menus

- The Wiimote IR pointer moves the menu cursor to the point on the screen where you aim.
- The sticks also move the cursor. A small tilt moves it slowly; a full tilt moves it at the top speed.
- To change the feel, add these keys under `[WiiDrv.WiiInput]` in `User.ini`:
  - `MenuStickSpeed`: top stick speed in pixels per second at 640 pixels wide. Default `900`.
  - `MenuCursorScale`: size of the menu cursor. Default `1.5`. Use `1` for the original size.

## Credits

- Epic Games: Unreal Tournament and the Unreal Engine.
- maximqaxd: [ut99dc](https://github.com/maximqaxd/ut99dc), the GCC/CMake port of the v400 source with static linking.
- Andiweli: [UT99-Android](https://github.com/Andiweli/UT99-Android), reference port on the same base.
- Tanguy Fautré: Tri Stripper.
- Sean Barrett: stb_image_write.
- devkitPro: devkitPPC and libogc.

See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md) for the licences.

## AI Disclosure
This project has been made with the assistance of AI.

## License

This project has no licence. The engine source is copyrighted by Epic Games. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

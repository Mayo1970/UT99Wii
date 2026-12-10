# UT99Wii

A native Wii port of Unreal Tournament (v400), built on [ut99dc](https://github.com/maximqaxd/ut99dc) by maximqaxd.

> [!NOTE]
> Unofficial fan port. No game data included.
> Requires legally obtained Unreal Tournament v400 (or v432) PC game files.
> Unreal Tournament, Unreal Engine and related trademarks are owned by Epic Games.
> This project is not affiliated with or endorsed by Epic Games.

## Status

Work in progress. The game boots and plays on a real Wii, from the menus to a botmatch.

Measured on a real Wii (SD card): startup takes about 28 seconds, and a map loads in 9 to 14 seconds. Most gameplay runs at 60 FPS. Some heavy views still drop frames.

### Features

- Native libogc platform layer (`WiiDrv`): video, files on SD/USB, timer, exit to the Homebrew Channel.
- Native GX/TEV render device (`GXDrv`).
- Big-endian loading of the PC packages (maps, textures, sounds, music, meshes).
- NTSC 480i/480p, PAL 576i and EuRGB60. 16:9 and 4:3. TV safe area (overscan) setting.
- Wii Remote + Nunchuk with IR aim, Classic Controller and GameCube controller.
- USB keyboard and mouse.
- Sound effects and tracker music (`.umx`).
- Settings and saves on SD/USB.
- LAN play between Wii consoles.

## Install and build

See [INSTALLATION.md](INSTALLATION.md).

But in short:
- Copy `dist/apps/ut99wii/` to `apps/ut99wii/` on the SD card or USB drive.
- Add your own Unreal Tournament v400 game data to `apps/ut99wii/`.

The game data is not included. It is copyrighted. You must supply it.

## LAN play

Set up the Wii's Internet connection in Wii Settings before hosting or joining a LAN match. Allow UDP ports 7777, 7778, and 8777 through the network firewall.

The server browser's news (MOTD) tab is off: its update server no longer exists. The Wii ini sets `UpdateServerAddress=0.0.0.0` in `[UBrowser.UBrowserUpdateServerLink]` and `[UTBrowser.UTBrowserUpdateServerLink]`. Set a working server there if you have one.

## Wii controls

Default layout. You can rebind controls in the game options.

| Action | Wiimote + Nunchuk | Classic Controller | GameCube pad | Keyboard and mouse |
| --- | --- | --- | --- | --- |
| Move | Nunchuk stick | Left stick | Main stick | W A S D |
| Look / aim | IR pointer | Right stick | C-stick | Mouse |
| Fire | B | ZR | R | Left mouse button |
| Alt fire | A | ZL | L | Right mouse button |
| Jump | C | B (bottom) | A | Space |
| Crouch | Z | A (right) | B | C |
| Next weapon | D-pad right | X | X | Mouse wheel |
| Previous weapon | D-pad left | Y | Y | Mouse wheel |
| Scores | Minus | Minus | D-pad up | F1 |
| Talk / console | D-pad down (useless) | - | - | T / ~ |
| Menu | Plus | Plus | Start | Esc |
| Exit to Homebrew Channel | HOME | HOME | None | None |

### Menus

- To change the feel, add these keys under `[WiiDrv.WiiInput]` in `User.ini`:
  - `MenuStickSpeed`: top stick speed in pixels per second at 640 pixels wide. Default `765`.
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

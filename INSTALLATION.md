# Installation

The Wii build is in development. The build and data layout below is the target layout. The build steps work from milestone M1.

## Requirements

1. A Wii, or a Wii U in vWii mode.
2. The Homebrew Channel installed on the console.
3. An SD card or a USB drive, formatted as FAT32.
4. Your own copy of Unreal Tournament for PC, version 400 or 432.

## Build

Build the app with one of these commands:

```
tools/docker-make.sh dist
tools/docker-make.ps1 dist
```

The `docker-make` scripts build in the devkitPPC Docker image.

The output is in `dist/apps/ut99wii/`.

There are two builds:

- Release (default): does not write a log file.
- Profile: use `prof` instead of `dist` in the command. It writes `ut99wii.log`. The output is in `dist-prof/apps/ut99wii/`.

## Install

1. Copy the `apps/ut99wii/` folder to the root of the SD card or USB drive.
2. Check the result. The file `sd:/apps/ut99wii/boot.dol` (or `usb:/apps/ut99wii/boot.dol`) must exist.

## Add the game data

The game data is not included. It is copyrighted. You must supply it.

Copy these folders from your Unreal Tournament v400 PC installation to `apps/ut99wii/`:

1. `System/`: copy the `.u` and `.int` files. Do not copy the PC application files. The DOL provides its Wii settings.
2. `Maps/`
3. `Textures/`
4. `Sounds/`
5. `Music/`

The final tree looks like this:

```
apps/ut99wii/
  boot.dol
  meta.xml
  icon.png
  System/
    *.u
    *.int
  Maps/
  Textures/
  Sounds/
  Music/
```

## Data search order

The game looks for the folder that holds `System/Core.u`:

1. The folder that holds `boot.dol`. You can give the app folder any name, for example `apps/MyUT/`. This needs a loader that gives the DOL path, such as the Homebrew Channel.
2. If the data is not there, the game searches the SD card, then the USB drive. It checks folders up to 3 levels deep, for example `sd:/games/UT99/`. The shallowest match wins. This also works when Dolphin boots the DOL directly.

## Settings and logs

The DOL contains its own INI defaults. It writes them to `apps/ut99wii/System/` on first boot.

If the System folder has an old PC settings file, the game keeps it with the `.pc.bak` suffix and writes Wii settings.

The game also writes this file to `apps/ut99wii/System/`:

- `ut99wii.log`: log file. Only in a build with the CMake option `-DUT99WII_LOG_FILE=ON`.

## Launch the game

1. Insert the SD card or USB drive.
2. Start the Homebrew Channel.
3. Select UT99Wii.
4. Press HOME to return to the Homebrew Channel.

## LAN play

Set up the Wii's Internet connection in Wii Settings before hosting or joining a LAN match. Allow UDP ports 7777, 7778, and 8777 through the network firewall.

## Controls

See the "Wii controls" section in [README.md](README.md#wii-controls).

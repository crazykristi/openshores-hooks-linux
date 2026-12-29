# OpenShores hooks

Unofficial add-ons for the Linux client of OpenShores **2.0.9.1**, and a launcher to switch them on and off.
A test version for the Windows client is there too.
Made by players; not by, or supported by, the makers of the game.

![Three holograms on a ship's bridge: the star map, the sensors and the damage](pictures/holograms.jpg)

## What it does

- **Live displays:** screens and holograms on a ship's bridge show its real state: star map and galaxy, sensors, weapons, damage.
- **Viewscreens:** walls that show what is outside, as through a window.
- **Announcer:** seven voices for fights, damage, fuel and alerts, or voice packs of your own.
- **Background music** of your own, by situation, and your own **pictures and videos** on buildings with screens.
- **Civilian traffic:** people and vehicles in the streets of cities. Only you see them.
- **Fast hull volume:** very large ships open in Preview in a second instead of minutes.
- **Settings in the game:** a tab "Hooks" in the game's Settings window, or Ctrl+F11.

Displays, viewscreens and building screens only work in designs that have marked places for them. How to mark them is in
[the notes of the live displays](openshores-linux-hook/live-displays/README.md).

![A bridge with a viewscreen, wall displays and holograms](pictures/bridge.jpg)

![A city whose buildings have screens](pictures/city.jpg)

The pictures on the buildings come from the player's own folder. They belong to their makers and are not part of this project;
use what you have the right to use. Star system names have been painted out of the screenshots.

## Use on Linux

1. Install OpenShores 2.0.9.1 for Linux. Qt 5 has to be on your system, as for the game; videos also need `ffmpeg`.
2. Download the AppImage from Releases, and make it executable.
3. Close the game, start the AppImage, choose what you want, and start the game from there.

To stop using it, start the game the usual way.

## Use on Windows (test version)

1. Install OpenShores 2.0.9.1 with its own launcher.
2. Download the Windows zip from Releases (it's under the pre-releases), and unpack all of it into a folder of your own.
3. Close the game, and start "OpenShores Hook Launcher.exe". If anything is missing, it lists all of it at once.

It has been tried in Proton on Linux, not yet on a real Windows PC. Please tell in Issues how it goes.

## What it does to your game

- Nothing in the game's folder is changed. The hooks are loaded next to the running game and change it in memory only.
- They send nothing, to the game's server or anywhere else, and use only what your own client already has.
  The Windows launcher goes online only to download `ffmpeg`, and only after you say yes.
- They stay off on any version of the game they don't know, so after an update of the game they need an update too.
- It is still a change to a running program: it can crash. If you report a crash to the game's makers, try without the hooks first.
- **Look through logs before you share them.** They are in `~/.local/state/openshores-*/`, on Windows in
  `%LOCALAPPDATA%\openshores-*\`, and name ships, places and the layout of cities.

## Build

With podman, and a clone of the game's source beside this folder or anywhere else:

    podman build -t hazeron-linux-qt5 .
    git clone https://github.com/Open-Shores/OpenShoresMain
    cd openshores-memory-hook && GAME_REPO=/path/to/OpenShoresMain ./build-appimage.sh

- `openshores-memory-hook/`: [the launcher](openshores-memory-hook/README.md), civilian traffic, settings in the game
- `openshores-linux-hook/`: [fast hull volume](openshores-linux-hook/README.md), and in `live-displays/` everything on board

The two folders have to stay beside each other. How to build for Windows is in [the Windows notes](openshores-memory-hook/WINDOWS.md).

## Thanks

Inspired by the Drydock library hook by [ShadowVolt](https://github.com/ShadowVolt/drydock-soh) (Natcorvus), which first showed that the running client could be extended this way.

## Licence

Ours is under the MIT licence (`LICENSE`). What comes from others is in [THIRD-PARTY.md](THIRD-PARTY.md); for what comes from the
game, `LICENSE-Shores-of-Hazeron.txt` applies, also to programs built with it.

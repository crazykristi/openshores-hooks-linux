OpenShores Hook Launcher for Windows
====================================

Unofficial add-ons for the Windows client of OpenShores 2.0.9.1. Made by players; not by, or supported by, the makers of the game.

Use
1. Unpack the whole zip into a folder of your own, for example in Documents. Not into the game's folder.
2. Close the game, and start "OpenShores Hook Launcher.exe".
3. Choose what you want, and press Launch.

Update the game with its own launcher, as before. To stop using the hooks, start the game the usual way; to remove them, delete the folder.

What it needs
- 64-bit Windows 10 or 11.
- OpenShores 2.0.9.1 for Windows, installed with its own launcher. The libraries that this launcher and the hooks use come with the game:
  Qt 5.15 (Qt5Core.dll, Qt5Gui.dll, Qt5Widgets.dll, platforms\qwindows.dll), OpenAL32.dll, libstdc++-6.dll, libgcc_s_seh-1.dll, libwinpthread-1.dll.
- Only for videos on buildings: ffmpeg.exe. The launcher asks whether to download it (119 MB, from github.com/GyanD/codexffmpeg) when there
  are videos. Or get it from ffmpeg.org yourself, and put it beside this launcher or in a folder of PATH.
If something is missing, the launcher lists all of it at once, with what it is for and where to get it.

If Windows warns about an unknown publisher: the program isn't signed. Only go on if you got it from the project's own page:
https://github.com/crazykristi/openshores-hooks-linux

Good to know
- Nothing in the game's folder is changed, and the hooks send nothing anywhere. The launcher only goes online to download ffmpeg, after your yes.
- They do change the running game, so it can crash. Try without them before you report a crash to the game's makers.
- Logs are in %LOCALAPPDATA%: openshores-live-displays, openshores-civilian-traffic, openshores-linux-hook, openshores-ingame-settings and
  openshores-hook-launcher. They name ships and places: look through them before you share them.
- Settings in the game: Ctrl+F11.

# The Windows version: notes

For the Windows client 2.0.9.1, built 2026-12-22 (build `6b2b0b16-038cbfda-030a7000`: time stamp, checksum and size of its .exe).
On any other build the hooks stay off. Tried by a player in Proton, on the server; not yet on real Windows, and not in a real fight.

## How it works

- The game loads `openshoreshooks.dll` as a Qt plugin, asked for through the environment; that loads the chosen hooks. No file of the game changes.
- The client is built with GCC and has its symbol table, so the hooks find its functions by name, as on Linux.
  `windows/shim/compat.h` has the Linux calls the hooks use. Classes have the same layout in both clients.
- "OpenShores Hook Launcher.exe" is a small starter that needs only Windows itself. It checks everything, names all that is missing in one
  message, and otherwise starts `app/launcher.exe`, which uses the game's own Qt.

- Videos need ffmpeg. `src/ffmpeg.cpp` asks yes or no and downloads a fixed release, checked against its SHA-256; for a newer one, change address,
  size and checksum there. `windows/ffmpegtest.cpp` tests it with real downloads.

## Building

The game's source must be that of commit 3be114c, unpacked in `build/game-source-3be114c`. The compiler (the game's own) takes long to make. In this folder:

    podman build -t hazeron-mingw-qt5 windows
    RUN="podman run --rm --security-opt label=disable -v $PWD:/m:ro -v $PWD/../openshores-linux-hook:/hook:ro -v $PWD/build:/out hazeron-mingw-qt5"
    $RUN bash /m/windows/hooks.sh /m/build/game-source-3be114c /hook/live-displays /out/win-hooks
    $RUN bash /m/windows/launcher.sh /hook/live-displays /out/win-launcher
    windows/package.sh build/win-hooks build/win-launcher build/windows/OpenShores-Hook-Launcher

## Tests

The Linux tests also run inside the Windows client: built as a DLL with `windows/shim/testmain.h`, loaded after the hook, with `HOOKTEST` and
`HOOKTEST_OUT` set. Run them one at a time where they change settings: the settings file is shared.

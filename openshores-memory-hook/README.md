# OpenShores Hook Launcher (Linux)

Starts the stock Linux client of OpenShores with the hooks you choose, and with or
without `-exp`. Nothing in the game's folder is changed.

    ./build-appimage.sh        # needs podman; makes OpenShores-Hook-Launcher-x86_64.AppImage

The AppImage uses the system's Qt 5, which the game needs as well.

The game is started through X11 (XWayland on a Wayland desktop). As a Wayland window it
can't move the pointer back to the middle, so the view keeps turning while the pointer is
off-center. To choose another platform, put `QT_QPA_PLATFORM=...` in the Environment field.

## Adding a hook

A hook is a folder with a library and a `hook.json`:

    {
      "name": "Fast hull volume",
      "description": "What it does, in a sentence.",
      "library": "libmyhook.so",
      "log": "my-hook/hook.log",
      "default": true
    }

- To ship it in the AppImage: put the folder in `hooks/` and build again. A hook
  built from source also needs its compile step in `build-appimage.sh`.
- To try it without building: put the folder in
  `~/.local/share/openshores-hook-launcher/hooks/` ("Open hooks folder" under Advanced) and
  start the launcher again. It replaces a bundled hook with the same folder name.

A hook can have choices, shown on tabs of the launcher:

    "options": [{ "id": "announcer", "name": "Voice", "page": "Aboard ships", "group": "Announcer", "default": "tactical",
                  "choices": [{ "value": "off", "name": "Off" }, ...] }]

The launcher writes them at once to `options/<folder>/<id>` in its `settings.ini`; the hook reads them there.

`page` and `group` say on which tab and in which box it is shown, `help` is a line of explanation. All of them are optional.

With `"music": { "folder": "music-folder", "places": [{ "id": "combat", "name": "In a fight" }, ...] }` the page also has the folders for the
user's own music: `options/<folder>/music-folder`, normally `~/.local/share/openshores-hook-launcher/music/`, with a folder for each `id`. The hook plays from them.

A choice can also offer voice packs of the user's own, with `"packs": { "folder": "voice-packs", "lines": [{ "id": "incoming-fire",
"name": "The ship is hit", "group": "Combat" }, ...] }`. Then the value can be `pack:<name>`, and `options/<folder>/voice-packs` is the folder
with the packs, normally `~/.local/share/openshores-hook-launcher/voices/`. A pack is a folder with a WAV file for each line, named after
its id, and `<id>-2.wav` and so on for more of them. The "Voice packs…" window makes them from WAV, MP3, FLAC and Ogg Vorbis files
and imports advisor voices from Stellaris mods: `"stellaris"` of a line has the events that fit it, the best first, with `~` for a loose
fit (`src/stellaris.cpp`). In a folder with only sound files, their names are the events. (`src/voicepacks.cpp`; `src/voicepackstest.sh` tests it; the readers in `src/thirdparty/` are in the public domain).

With `"media": "media-folder"` a choice gets a folder of the user's own pictures, GIFs and videos, normally
`~/.local/share/openshores-hook-launcher/media/`. The launcher makes a file of each that a hook reads easily, in
`~/.cache/openshores-hook-launcher/media/` (`src/media.cpp`; at most 100 files, 60 seconds of a video and 2 GB in all). Videos need the
`ffmpeg` program. `src/voicepackstest.sh` tests this too.

One library per hook, so that each can be switched on and off. It is loaded with
`LD_PRELOAD`, so its constructor should do nothing unless `/proc/self/exe` is
`OpenShores`, and should refuse client builds it doesn't know.

`log` (optional) is relative to `~/.local/state`. When the hook writes a line with
`] on: ...` or `] off: reason` at the start, the launcher shows that next to it.

## Settings in the game

`hooks-src/ingame-settings/`: a tab "Hooks" in the game's own Settings window (Shift+F12), and a key (Ctrl+F11) that
opens it. It uses only Qt: it finds the window by the name of its class, so it isn't bound to one build of the client.
The launcher writes what there is to choose to `~/.cache/openshores-hook-launcher/ingame.json` when it starts the
game: the `options` in each `hook.json`. Choices go to `settings.ini`, which the hooks look at every few seconds, and
the launcher as well while it is open. Another folder of pictures is prepared by `openshores-hook-launcher
--prepare-media`, which the tab starts; an open launcher does it by itself.

    hooks-src/ingame-settings/settingstest.sh FOLDER      # in the client's real window, on a hidden screen and without a network

## Civilian traffic (experiment)

`hooks-src/civilian-traffic/`. Step 7: up to 30 dressed people (120 for who wants them) walk from building to building, and
10 vehicles (or 40: cars, motorbikes, bicycles) drive the roads, with a helicopter now and then. The game's own
code draws them, but they are never part of its world. Only on a planet's ground, not aboard ships or
in orbit. How many is a setting. When they take too long there are fewer by themselves, until another number is
chosen; `MANY=1 segmenttest.sh` tests the most. The hook reads the city around the
player (buildings, entrances, roads) and makes a road map of it (`roads.h`). It writes only to `hook.log` and
`roads.txt` in `~/.local/state/openshores-civilian-traffic/`; `roads.txt` is a map of the city, so look before sharing it.

Where the air can't be breathed they wear a vac suit with its helmet, but not under a dome (the client decides
that itself), and where it is too thin for a helicopter space fighters fly instead.
They stand on the ground, and only on bridges and in tunnels at the road's own height. Roads may go through
buildings, but they don't: before a way is used, the client's own test of what stops a vehicle is asked along
it (`CheckWalls`, some ms in all, spread over the frames). A way then steps around what is there, or another one
is sought. Where a building has no known door, people turn back at its wall. The log has a line `walls:` for it.

    hooks-src/civilian-traffic/segmenttest.sh [building.SoH ...]      # people and vehicles, in the client's program, without the game

It is compiled with the headers of the client's source (`GAME_COMMIT` in
`build-appimage.sh`) and refuses any other client build. For a new client: set that
commit, `kBuildId`, `kNpcSize` and `kVehicleSize`, and look at the result.

## Live displays

Its source, tests and notes are in the hull volume hook's project, in `live-displays/`
(`../openshores-linux-hook`); the build here takes it from there. It reads the ship's state
and the client's star map and draws them on the displays and hologram pads that
soh-easy-designer-v2 puts on bridges. It refuses any client build but 2.0.9.1.

## Files

- Settings: `~/.config/openshores-hook-launcher/settings.ini`
- The game's messages: `~/.local/share/openshores-hook-launcher/game-output.log`
- Copies of the hooks in use: `~/.cache/openshores-hook-launcher/`

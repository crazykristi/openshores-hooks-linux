# Live displays

Draws the ship's real state on the holographic planes that soh-easy-designer-v2 puts
on bridges. Without the hook the planes keep their static picture.

    ./build.sh                 # once; needs podman, and openshores-memory-hook's game source
    ./start.sh                 # starts the installed client with this and the hull volume hook

It is also in the OpenShores Hook Launcher (`../../openshores-memory-hook`), where it can be
switched on and off. After a change here, run that project's `build-appimage.sh` again.

Log: `~/.local/state/openshores-live-displays/hook.log`. It says whether the hook is on,
how many displays it found on the ship, and "drawing works" after the first frames.
To stop using it, start the game the usual way.

## What it does

One entry of `DaSc`'s virtual table, `RenderLast`, points to the hook: the game draws the
ship, then the hook draws its panels over the displays. Only on the ship the player is
aboard, for anyone aboard. It reads the ship's values 2 to 3 times a second and paints a
panel again only when it changed. It sends nothing and changes nothing on disk. It stays
off on a client build it does not know, and goes off at an OpenGL error in its first draws.

## The marker

A mesh part whose group name contains `#osd1-<kind>`; the game allows no `:` in names and
at most 30 characters. After it, optionally, the designer's console style: `-<n>`, with `h`
for holographic panels (`#osd1-status-4h`). At the end, for holograms: `-z<n>` floats it with its
middle n tenths of a foot over the plane, n of 2 or 3 digits (`#osd1-navmap-4h-z45`). Another version or kind is left alone. Parts
named just `Holo Display <deck>` (older ships) count too, and take the first five kinds in
turn by part id.

- nav: place, speed, heading, pitch
- ship: name, design, condition, worst system damage
- tactical: own ship's condition and shields; no contacts
- status: power plant, capacitor, fuel, shields, life support
- ftl: gravity drive, throttle, warp and wormhole drive
- damage: the ship from its side, its damaged systems, rooms without air and the spare parts needed
- navmap, sensmap, damagemap: a hologram over a level plane (HOLOGRAM.md)

The screen is the part's unpainted triangles: one flat rectangle. Its front is the side
the game shows (clockwise), its up the design's +z (+y, the fore, when it lies flat).

## The holograms

Only data that the player's own client has.

- **Star map**, around the ship: the systems and wormholes of the client's map, and the way to
  the ship's next waypoint. When the client has loaded more of the map (asked for in the star
  map's window, or visited), the view goes out to all of it for 10 seconds, every 36.
  Behind it is the galaxy itself, as points of light: made from the picture by which the game places its stars, and as thick as
  the game makes it. Who has loaded a map that reaches farther than a third of its radius from the ship sees the whole galaxy around its core.
- For the player **at the nav station** it follows the station instead: system, zoom, turn,
  names, wormholes, selection, all waypoints.
- **Sensors**: at a sensor station its contacts, zoom, turn, filters, selection and lock. For everyone else aboard
  what is within 32 km, as far as the ship's sensors reach, without ships that have a cloaking shield. For
  everyone: missiles, the ship's own shots, hits with the side they came from, and the words INCOMING FIRE,
  WEAPONS ACTIVE and PDC'S ACTIVE. Under them each weapon bay (numbered as at its console) and the
  turrets together: STANDING BY, ACTIVE, OFF (no power) or DISABLED (shot to pieces).
- With both planes each shows its own. A lone sensors' plane always shows the sensors; a lone star map's plane
  shows them only to the player at a sensor station.

## The viewscreens

`#osd1-view`: an upright plane, often a whole wall and over several decks, that shows what is outside behind it as if the ship were not there.
Before the game draws the scene, `viewscreen.h` asks it for the same scene once more from the player's own eye, into a framebuffer of the
hook's, with the player's ship (and all aboard) left out. A viewscreen then shows the part of that picture behind it on the screen. One
extra picture does for all viewscreens. An arena draws itself, so that is asked in the same way; the design studio is not. The game decides what is drawn, so what it hides stays hidden, and nothing is sent.

The extra picture is only made while a viewscreen is in sight. The log says what it costs, twice a minute. The setting
`options/live-displays/viewscreens` in the launcher's settings.ini, or `LIVE_VIEWSCREENS` in the environment, can be `full` (usual), `half`
(half the window's width and height: cheaper, less sharp) or `off` (the picture of stars in the blueprint). It can change while the game runs.

## The announcer

Speaks up about fights, shields, hull, damage, fuel, alerts and the warp drive, aboard any ship. `announcer.h` decides
what to say, from the same values as the displays; `announcer.cpp` plays it through the OpenAL that the game has set up. The
voice and its volume are chosen in the hook launcher, also during a game: tactical, overmind, ship, droid, comic, station, empire, or off.

A player's own voice pack is a folder with a WAV file for each line, `incoming-fire.wav`, and more for the same line,
`incoming-fire-2.wav`; a line without one stays silent. The hook launcher makes them from other sound files; `wavfile.h` reads them.

Buildings can have screens for the player's own pictures and videos: `#osd1-media` in the name of a mesh part, or outside of a hull part,
whose unpainted triangles are the screen. `media.h` has the shuffle (its own order for each screen, of what fits its shape, and never the same on two within
100 m) and the form of the files, which the hook launcher makes. `build/mediatest` runs hours of it; `MEDIA=FOLDER ./hooktest.sh` draws.

For recordings the launcher can also hide unnamed systems (`system-names`): their names are their coordinates in the galaxy
in another form. `privacy.cpp` takes them out of the holograms and panels, and out of what the client itself paints as text,
such as its navigator's screen and the sector's coordinates there. Not out of its windows, which Qt lays out itself.

The recordings are `voices/voices.pak`. To change the lines, edit `voices/make-voices.py` and run it with a folder that has
Piper (`python3 -m venv venv; venv/bin/pip install piper-tts praat-parselmouth kokoro-onnx soundfile`) and, in `models/`, the voices en_US-ljspeech-high, en_US-norman-medium,
en_US-bryce-medium, en_US-john-medium, en_US-kristin-medium and en_GB-cori-high (huggingface.co/rhasspy/piper-voices; trained
on public domain recordings), and with Kokoro's bm_george (Kokoro-82M, Apache 2.0; github.com/thewh1teagle/kokoro-onnx, in FOLDER/kokoro). It also writes
`voices/listen-*.wav`, to hear them.

## Tests, without opening the game

    ./announcertest.sh                 # what is said when, and that it is heard (into a file, not the speakers)
    ./list.sh ship.SoH ...             # the displays of blueprints, read by the client's own code
    ./hooktest.sh ship.SoH FOLDER      # in the client: values of an empty ship, panels drawn with its shader,
                                       # and the holograms from a map, stations and contacts it made
    QT_QPA_PLATFORM=offscreen build/preview-panels FOLDER      # the panels with made-up values, as PNG

For a new client: the source at its commit, then `kBuildId`, `kShipSize`, `kStarMap` and
`kStarMapLock` in `hook.cpp`.

The fight log: `~/.local/state/openshores-live-displays/fight.log` tells what the hook saw of contacts, shots, hits and
missiles aboard any ship, and why it was shown or not (at most 6000 lines a session). It names ships and places: look
through it before sharing it.

## Background music

`music.cpp` plays the user's own MP3, FLAC, Ogg Vorbis and WAV files, by situation: `combat`, `danger`, `warp`, `ship`, `city` and `planet` are folders in the
music folder; what lies beside them is for everywhere, and for a situation without music. It has a thread and a sound output of its own, so a loading game doesn't
interrupt it. Each situation goes on where it was. Where the player is comes from what they are in (`Where` in `hook.cpp`); near three buildings is a city.
`./musictest.sh` plays tones through all of them and listens to the result. `thirdparty/` has the decoders (public domain), which the hook launcher uses too.

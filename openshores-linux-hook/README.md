# OpenShores Linux hook

Makes the stock Linux client of OpenShores count a ship's hull volume fast. The
game counts it on entering Preview, on Finalize and on Refresh Obstructions. On
very big ships that took minutes and gigabytes, and as the game takes a player it
has not heard from for 30 seconds out of the designer, Preview ended in a broken
scene. The count's result is the same.

Measured in client 2.0.9.1, a 1.6 km ship: Preview's preparation 0.5 s instead of
275 s, 0.2 GB of memory instead of 8.5 GB.

## Use

    ./build.sh                 # once (g++, Qt 5 headers)
    ./start-openshores.sh      # starts the installed client with the hook

Update the game with its own launcher as usual. To stop using the hook, start the
game the usual way. The log is `~/.local/state/openshores-linux-hook/hook.log`;
it says at every start whether the hook is on.

## What it changes

Nothing on disk. In the running client:

1. `AuScHull`'s virtual table entry for `HullVolumeVoxels` points to the hook.
2. The one call of `AuScSilhouette3d::Volume` in the game's `HullVolumeVoxels`
   goes through the hook, which keeps a copy of the silhouette.

The game's own code still gathers the hull, doors, windows and rooms and draws the
silhouettes; the hook only counts the cubes inside them.

It stays off on a client build it does not know. Each count is checked against
the game's own `IsInside` on up to 4,000 cubes; if one differs, that count goes on the
game's way and the hook stays off until the next start.

## After a game update

    ./check-source.sh          # is the code it relies on the same in the newest source?
    test/run.sh ship.SoH ...   # counts in the new client, with the hook and the game's way

When both are fine, add the new build id (in hook.log) to `kKnown` in
`src/openshores_hook.cpp` and build again.

## Licence

The counting method and `src/game/` come from the Shores of Hazeron source, (c)
Hazeron Freehold LLC, under the licence in `LICENSE-Shores-of-Hazeron.txt`. The
idea of fixing the running client is from ShadowVolt's Drydock library hook for
Windows; none of its code is used.

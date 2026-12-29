# The holograms: how they work, and why so

- **Hard rule:** they only use data that the player's own client has. Nothing is asked of the server for them, and nothing
  is shared between players.
- A level plane in the ship's design tells where a hologram may be, and of which kind it is: `navmap`, `sensmap` or
  `damagemap`, 2 to 30 ft wide, in any room. Several of a kind are all drawn. Fore (+y in a blueprint) is the map's up.
- The look: thin glowing lines on nothing, a dashed grid below, stems of light that fade downwards, arcs between places,
  small red accents, a turning ring round what matters. No frame, no filled surfaces. Dark edges keep it readable on light walls.
- Any level plane works, a table too. Floating between floor and ceiling is the mark's `-z<n>`, written by the designer,
  since only it knows the ceiling.
- A ship's only plane shows the sensors while the player is seated at a sensor station, and otherwise what it is marked for.

What reaches a client, from the game's source at 1c3109d:

- The sensor station's contacts: only the client of the player who sits there. Everyone else gets the short range, below.
- The ship's next waypoint: everyone aboard.
- The star map: one for the whole client, with what it has visited or asked for in the star map's window.

## Short range and the fight

- Away from the sensor station the sensors' pad shows everyone aboard what is within 32 km (what the
  game sends every client to draw), from the game's own scan (`SensorScan`, as `DpStationSensor::Rx`
  uses it), with the sensors' own range as a limit. Suns and worlds beyond it stand at the edge.
- Away from the station, everything that has no cloaking ability. So a ship with a
  cloaking shield module is never shown there, cloaked or not. Ships the game calls "hiding" stay hidden,
  as on the station's own screen.
- Shots and hits are the effects the game sends (`DaAtom::m_Effects`): firing effects on the ship are its
  bays, on a gunner at a turret the PDCs, hit effects on the ship are hits. Harvesters and shots
  fired inside the ship don't count.
- Missiles are atoms. Their target isn't sent, so "incoming" is worked out from the course: not fired by
  this ship and passing close by within a minute.
- Words on the pad: INCOMING FIRE when hit, WEAPONS ACTIVE, PDC'S ACTIVE; each for 4 s after the last shot.
- A ship with only a sensors' pad no longer shows the star map on it.
- Status lines: bays and turrets from the ship's design, their power and damage as the
  client has them; the same test the game uses before one may fire. Ammunition isn't sent, so not shown.
  More than six bays become one line.

From fights with it in the arena:
- The game tells where a hit struck a ship, not where it came from. A shot of another ship that ends at the own
  one, seen within 1.5 s, gives the direction; otherwise the side where it struck lights up.
- Other ships' shots are drawn: red at this ship, violet at another. Not those of a ship that could cloak.
- A weapon bay's key is the number of its part in the design; the hologram counts the bays 1, 2, 3 in that order.
- The short-range plot reaches 500 m or 1, 2, 4, 8, 16 or 32 km: in a fight as far as those in it, otherwise all ships.

Damage control, `damage` on a wall and `damagemap` as a hologram:
- The game sends everyone who sees a ship the damage of each of its systems, one total for the hull and the air in
  each room. Where the hull is torn isn't sent: all its lines turn red together, and hits flash where they strike.
- The shape is the hull's longest 1500 edges (blueprint.h), copied for at most about 1 ms a frame, then worked out
  in another thread. A system is shown at its service panel or station, a weapon bay at its emitter.
- A room counts as without air below 15 %, as in the game's own breach alarm.
- A weapon bay's or FTL drive's number is that of the console it belongs to.

# Real Flooding

**Beta.** Rooms keep flooding instead of stopping at a few percent, so vehicles with an open hatch or a hole below the
waterline now flood and sink.

An SWML mod (Stormworks Mod Loader) for Stormworks.

## What it changes

In the game, water coming in through an underwater door, hatch or hole squeezes the air in the room. The air can't
leave through that same opening, and once it pushes back as hard as the sea, the flooding stops (about 4% full for an
opening 2 m down). With this mod the air gets out through the opening the water comes in by:

- While the water inside is below the opening's top edge, and the water on the other side (the sea or the next room)
  stands higher, water comes in and the same volume of air goes out.
- It stops when the water inside reaches the top edge of the opening, or the level on the other side. Air above the
  top edge stays trapped, so a room with a low opening keeps an air pocket and a room with a hatch in its ceiling fills.
- Between two rooms the air moves into the other room, so flooding spreads through open doors.
- It works on open doors and hatches and on holes from hull damage. A hole only lets the sea in where it actually
  opens to the outside below the waterline: damage up on deck does not flood a room under it.
- A door whose sill is above the water doesn't let the sea in. When a wave tops the sill, only the part of the opening
  the water covers lets it in.
- The water height in a room comes from the room's real shape. The game's own number treats every room as a box, which
  in a hull-shaped room made the flooding stop short of the opening's top.
- Through doors and hatches water comes in at a rate set by the opening's real size and how deep it is under water,
  about half of what a clean hole of that size would pass (water and air share the opening).
- Holes from hull damage are much slower than that by default. A blast hole is many square metres, and at a
  true-to-life rate one hit sinks a hull that is a single room within seconds. The `realistic` preset does that.

## Beta: what to expect

- Vehicles that used to float with an open hatch or a hole below the waterline now flood and sink. That's the point.
- The default preset is tested in single player with doors, hatches and a warhead hole. The `pre_space_dlc` and
  `realistic` presets are new and little tested. Multiplayer is untested.
- Once a vehicle has sunk, a little water can pass back and forth between two flooded rooms without changing either.
- Too slow or too fast? Pick another `preset` in the settings, or `custom` to set the speeds yourself.

## Install

Download `real_flooding-<version>.zip` from the [releases](https://github.com/davidnendza/real-flooding/releases).
In the SWML window click **Add Mods...** and pick the zip, then start the game through SWML.

It runs alongside Physics Fixes. Turn the mod off and the normal game behaviour is back; nothing is written into your
saves.

## Settings

`settings.default.ini`, section `[flooding]`. Pick a `preset`:

| Preset | Doors and hatches | Holes from hull damage | How far a room fills |
|---|---|---|---|
| `balanced` (default) | The tested rate for the opening's size and depth | 20 times slower than true to life, so a hit leaves time to react | Up to the top edge of the door, hatch or hole. Air above that edge can't get out and stays as a pocket |
| `realistic` | Same as `balanced` | True-to-life rate: one blast hole sinks a single-room hull in seconds | Up to the top edge of the door, hatch or hole. Air above that edge can't get out and stays as a pocket |
| `pre_space_dlc` | The old game's fixed rate per door size, whatever the depth | The old game's rate, very slow | Up to the sea level outside, however high the opening is. No air pocket |
| `custom` | `speed` | `hole_speed` | Up to the top edge of the door, hatch or hole. Air above that edge can't get out and stays as a pocket |

`pre_space_dlc` follows the rules read from the game as it was before the Space DLC added air pressure. Like every
preset it has `air_returns` on, so a room pumped out again is back at normal pressure, as in the old game.

With `preset=custom`:

- `speed`: doors and hatches, 0.01 to 100. 1 is the tested default; 2 gives the same flow per square metre as
  `hole_speed` 1.
- `hole_speed`: holes from hull damage, 0.0001 to 100. 1 is true to life, `balanced` uses 0.05.
- `min_fill_seconds`: all its openings together never fill a room faster than this, 0.5 to 3600, default 5.

Always:

- `doors`: 1 = act on open doors and hatches.
- `hull_holes`: 1 = act on holes from hull damage.
- `air_returns`: 1 (default) = a flooded room is topped up with air to normal pressure while its water is pumped out,
  as if it had a vent, until it is dry. 0 = a room that is sealed again keeps thin air until a door or hatch to the outside is opened. This is
  forgotten when the vehicle is saved and loaded again.
- `leak_spray`: 1 = show a spray of water inside the hull where the sea comes in through a hole from damage, so you
  can see where a ship is leaking. Off by default: it is new and little tested. It only shows on your own screen.
- `debug`: 1 = write each swap's numbers to the log. Useful for a bug report, not for play.

Restart the game after changing them.

## Game updates

Made on Stormworks build PE `0x6b0b0b98`. At start it checks the game code it relies on and switches itself off if
that code has moved. The SWML window then shows that nothing could be installed, and its log says why.

## Building from source

- `src/flooding.cpp`: the mod (C++, built against the [SWML](https://github.com/kiVts/swml) SDK). `gen/` holds empty
  stand-ins for SWML's per-build headers.
- `build.bat`: set `SWML_SDK_DIR` to the SDK folder and `VCVARS` to your `vcvars64.bat`; needs CMake and Ninja.
- `tools/package.py`: builds the release zip in `dist/` (`--install` also installs it locally).

## Something wrong?

Its log is `real_flooding.log` in `%LOCALAPPDATA%\swml\logs\mods`, or use **Open logs** in the SWML window.

## Licence

All rights reserved; you may download and run the official, unmodified releases. See [LICENSE](LICENSE).

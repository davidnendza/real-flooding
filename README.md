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
- It works on open doors and hatches and on holes from hull damage.
- A door whose sill is above the water doesn't let the sea in. When a wave tops the sill, only the part of the opening
  the water covers lets it in.
- The water height in a room comes from the room's real shape. The game's own number treats every room as a box, which
  in a hull-shaped room made the flooding stop short of the opening's top.
- Water comes in at about the rate a real opening of that size would give.

## Beta: what to expect

- Vehicles that used to float with an open hatch or a hole below the waterline now flood and sink. That's the point.
- Tested in single player with doors and hatches. Holes from hull damage and multiplayer are untested.
- Once a vehicle has sunk, a little water can pass back and forth between two flooded rooms without changing either.
- Too slow or too fast? Change `speed` in the settings (10 is roughly how fast versions before 0.3.0 flooded).

## Install

Download `real_flooding-<version>.zip` from the [releases](https://github.com/davidnendza/real-flooding/releases).
In the SWML window click **Add Mods...** and pick the zip, then start the game through SWML.

It runs alongside Physics Fixes. Turn the mod off and the normal game behaviour is back; nothing is written into your
saves.

## Settings

`settings.default.ini`, section `[flooding]`:

- `speed`: scales how fast water and air swap, 0.01 to 100, default 1 (about what a real opening of that size does).
  Before 0.3.0 the same setting ran 10 times faster.
- `min_fill_seconds`: one opening never fills a room faster than this, default 5.
- `doors`: 1 = act on open doors and hatches.
- `hull_holes`: 1 = act on holes from hull damage.
- `debug`: 1 = write each swap's numbers to the log. Useful for a bug report, not for play.

Restart the game after changing them.

## Game updates

Made on Stormworks build PE `0x6b0b0b98`. At start it checks the game code it relies on and switches itself off if
that code has moved; its log says so. The SWML window can still show "OK" in that case, so check the log if nothing
seems to happen.

## Building from source

- `src/flooding.cpp`: the mod (C++, built against the [SWML](https://github.com/kiVts/swml) SDK). `gen/` holds empty
  stand-ins for SWML's per-build headers.
- `build.bat`: set `SWML_SDK_DIR` to the SDK folder and `VCVARS` to your `vcvars64.bat`; needs CMake and Ninja.
- `tools/package.py`: builds the release zip in `dist/` (`--install` also installs it locally).

## Something wrong?

Its log is `real_flooding.log` in `%LOCALAPPDATA%\swml\logs\mods`, or use **Open logs** in the SWML window.

## Licence

All rights reserved; you may download and run the official, unmodified releases. See [LICENSE](LICENSE).

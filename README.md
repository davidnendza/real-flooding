# Real Flooding

**For Stormworks v1.15.33.** Sets the game's flooding to Real Flooding's tested speeds, so a hit below
the waterline leaves time to react. Damage up on deck no longer floods an intact hold below it.

An SWML mod (Stormworks Mod Loader) for Stormworks.

## What it changes

Stormworks v1.15.28 changed how rooms flood. Water now comes in low and air goes out high through the same door,
hatch or hole, and a room fills up to the top of that opening. Earlier versions of this mod added exactly that. The
game now does it by itself, so the mod works on top of the game's flooding and leaves moving the water to the game.
Two exceptions: the `pre_space_dlc` preset moves door and hole water itself, by the old rules, and air returns tops
up a draining room's air. On top of the game's flooding the mod adds:

- **Speed.** The mod sets each opening's speed to the one we tested and liked. On v1.15.28 the game flooded far
  faster than that (doors about 5 times, hull holes about 14 times). v1.15.29 slowed the game down a lot: its doors
  and hatches now run at about 1.3 times our speed and its hull holes at about 0.9 times. The mod changes the size of
  each opening in the game's own flow, so the water and the air still move the way the game moves them. The speeds
  are the same as with Real Flooding 0.7.1 on v1.15.28.
- **Fill time.** All its openings together never fill a room faster than `min_fill_seconds` (5 s by default).
- **Hole mouths.** A blast hole is one hole in the game, however far it reaches. The game lets the sea in as soon as
  the lowest point of that hole is under water. The mod only lets the sea in where the hole really meets the outside,
  so a deck blast that reaches down into a hold doesn't flood the hold through an intact hull.
- **Door sills.** The game takes a door's opening as reaching an eighth of a metre below the bottom of its frame, so
  a door onto an open deck near the waterline lets the sea in while its real sill is still dry. The mod uses the real
  sill and needs the sea 5 cm over it before water comes in. Water already inside can still run out over the sill.
  This applies to doors and hatches onto the outside; doors between two rooms keep the game's edges.
- **Dry decks.** The game takes the sea level at a door as its outside, even on a deck that bulwarks keep dry. So
  a door onto such a deck floods its room whenever waves reach over its sill. The mod works out how high the sea
  must stand to get onto that deck: the top of the bulwark, or a gap or scupper if one is lower. Until the sea comes
  within 5 cm of that height, no sea comes in through the door. Water already inside can still run out over the sill.
- **Leak spray** (optional): a spray of water inside the hull where the sea comes in through a hole.
- **Air returns:** a room that flooded gets its air back while you pump it out, as if it had a vent.

## Beta: what to expect

- The speeds match the tested `balanced` preset of Real Flooding 0.5, worked out from both versions' formulas. They
  are not timed in game yet on this game version.
- Doors and hatches match Real Flooding 0.5's own door flow. Under 0.5 the old game's door flow still ran as well,
  mostly while a room was starting to fill, so doors may feel slower than in 0.5 at first. If they do, raise `speed`
  with `preset=custom`.
- As in 0.5, water deeper than 10 m over an opening flows as if it were 10 m deep.
- Dry decks are new and not tested in game yet. A bulwark shot away by damage may still count as a wall until the
  vehicle is loaded again (only damage that makes a hole in a room's hull is seen at once).
- Dry decks take the sea's height at the door. In big waves a crest can come over a low part of the bulwark
  further along while the sea at the door is lower, and the deck still counts as dry.
- Multiplayer: only the host needs the mod (it is marked `multiplayer=host` in `mod.ini`). Multiplayer is still
  untested.
- Too slow or too fast? Pick another `preset` in the settings, or `custom` to set the speeds yourself.

## Install

Install it from the **Community** tab of the SWML launcher, then start the game through SWML.

Or download `real_flooding-<version>.zip` from the [releases](https://github.com/davidnendza/real-flooding/releases).
In the SWML window click **Add Mods...** and pick the zip, then start the game through SWML.

It runs alongside Physics Fixes. Turn the mod off and the normal game behaviour is back; nothing is written into your
saves.

## Settings

Change them in the SWML window's settings for this mod, or in `settings.default.ini`, section `[flooding]`.
`settings.schema.json` gives the SWML window each setting's type, range and description. The on/off settings
take 1 or 0 (on, off, true and false work too).

Pick a `preset`:

| Preset | Doors and hatches | Holes from hull damage |
|---|---|---|
| `balanced` (default) | The tested rate: about four fifths of the game's | The tested rate, a little faster than the game's (about 1.1 times) |
| `realistic` | Same as `balanced` | True to life, about 23 times the game's: one blast hole sinks a single-room hull in seconds |
| `vanilla` | The game's own rate | The game's own rate |
| `pre_space_dlc` | The old game's rate, about 2.5 m/s through the opening | The old game's rate: very slow |
| `custom` | `speed` | `hole_speed` |

In `balanced`, `realistic`, `vanilla` and `custom` the game decides how far a room fills: up to the top edge of the
door, hatch or hole. The air above that edge stays as a pocket. `balanced` and `realistic` never fill a room faster
than 5 s; `vanilla` has no such limit.

`pre_space_dlc` floods the way the game did before the Space DLC (June 2023):

- Water runs from the higher water level to the lower one. Pressure plays no part.
- There is no air. A room with an open door or a hole below the waterline fills up to the sea level, with no air
  pocket.
- Doors and hatches pass about 156 L a second for each block of their size, times the part of the opening that is
  under water. A 2x2 hatch fully under water lets in about 625 L a second. (Litres as the game's liquid meter shows
  them.)
- Holes from hull damage are very slow: about 18 L a second for every 100 block faces of the hole. A big hole takes
  many minutes to flood a large room.
- Between two rooms the water evens out, at most half the difference each tick.
- Air returns are off, and there is no fill-time limit. Door sills, dry decks, hole mouths and the leak spray still
  work: they decide whether the sea reaches the opening at all.
- `speed`, `hole_speed` and `min_fill_seconds` do nothing with this preset.

Tested in game on 1.15.28: an open door below the waterline and a hull hole. Not yet tested on 1.15.29 or 1.15.32 (same
speeds, worked out from the game code).

With `preset=custom`:

- `speed`: doors and hatches, 0.01 to 100. 1 is the tested default.
- `hole_speed`: holes from hull damage, 0.0001 to 100. 1 is true to life, `balanced` uses 0.05.
- `min_fill_seconds`: all its openings together never fill a room faster than this, up to 3600. 0 = no limit.

These mean the same flow as in Real Flooding 0.5.

Always:

- `doors`: 1 = set the speed of open doors and hatches. 0 = leave them at the game's speed. With 0, doors are also
  left out of the fill-time limit, but what they let in still counts against it.
- `hull_holes`: 1 = set the speed of holes from hull damage, and only let the sea in where a hole meets the outside.
  0 = the game's own holes. With 0, holes are also left out of the fill-time limit, but what they let in still counts
  against it.
- `door_sill`: 1 (default) = doors and hatches take water only over their real sill, and only once the sea stands
  5 cm over it. Water inside still drains out over the sill, and air still moves. Only doors onto the outside: doors
  between two rooms keep the game's edges. A hatch lying flat in a deck keeps the game's edges, and eases toward the
  sill as the boat heels. 0 = the game's door edges, which reach an eighth of a metre below the frame. Works with `doors=0`
  too (then only the edges change, not the speed).
- `dry_decks`: 1 (default) = a door onto an open deck takes no sea water while the sea is lower than what keeps it
  off that deck. Walls are what seals a room in the game: blocks and windows count, railings don't. Holes from hull
  damage count as open. 0 = the game's outside at every door: the sea level at the door.
- `air_returns`: 1 (default) = a flooded room is topped up with air to normal pressure while its water is pumped out,
  as if it had a vent, until it is dry. Normal pressure is the outside air at the opening the water came in by. 0 = a room that is sealed again keeps thin air until a door or hatch to the
  outside is opened. This is forgotten when the vehicle is saved and loaded again. Always off with `pre_space_dlc`,
  which has no air.
- `leak_spray`: 1 = show a spray of water inside the hull where the sea comes in through a hole from damage, so you
  can see where a ship is leaking. Off by default: it is new and little tested. It only shows on your own screen.
- `debug`: 1 = write the flooding numbers to the log every few seconds. Useful for a bug report, not for play.

Restart the game after changing them.

## Game updates

Made on Stormworks v1.15.33 (build PE `0x6b21ad68`; dedicated server build `0x6b21adec`). Since 0.8.0 the mod finds
the game addresses it uses at run time, so it keeps working after a game update unless the code it relies on
changed; this works on the dedicated server too. Real Flooding 0.7.4 is for v1.15.32, 0.7.2 for v1.15.29, 0.7.1 for
v1.15.28 and 0.5 and older for earlier game versions. At start the mod checks the game code it relies on and
switches itself off if that code has changed. The SWML window then shows it as off, and its log says why.

0.8.1: the mod no longer asks Windows for the game's module handle (GetModuleHandle) when it starts its address
search; it uses the SWML SDK's game_base() instead, which SWML's publishing checks require. Nothing else changed.

## Building from source

- `src/flooding.cpp`: the mod (C++, built against the [SWML](https://github.com/kiVts/swml) SDK 4.9.1 or later).
- `src/game_addrs.h` and `src/addr_find.h`: how the mod finds each game address on the running build (generated;
  don't edit `game_addrs.h` by hand).
- `docs/vanilla-1.15.28-flooding.md`: how the game floods rooms since v1.15.28.
- `build.bat`: set `SWML_SDK_DIR` to the SDK folder and `VCVARS` to your `vcvars64.bat`; needs CMake and Ninja.
- `tools/package.py`: builds the release zip in `dist/` (`--install` also installs it locally).

## Something wrong?

Its log is `real_flooding.log` in `%LOCALAPPDATA%\swml\logs\mods`, or use **Open logs** in the SWML window.

## Licence

MIT. See [LICENSE](LICENSE).

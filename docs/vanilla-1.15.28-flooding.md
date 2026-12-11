# Stormworks 1.15.28 flooding vs Real Flooding

Old exe: build 0x6b0b0b98 (`C:/code/Stormworks/random_idk/stormworks64.exe`). New exe: build 0x6b17ced0 (Steam install).
All of this comes from reading the exes. None of it is tested in game.
**[code]** means I read it in the disassembly. **[inferred]** means I worked it out from the code or from arithmetic.

I re-checked the analysts' main claims against the new exe: the room pre-pass at 0x4ee380-0x4ee490, the door area at 0x4ee97a-0x4eea27, the flow constants in 0x374ff0, the 0.5 and 0.25 limits in 0x3753e0, and the room-state constants in 0x374e20. They all hold. One correction: the base pointer W that the weight function gets is **body+0x6e0** in the new build (`add rcx,0x6e0` at 0x4f99d0; old build `add rcx,0x738` at 0x49a200). One analyst wrote "W = body+0x738 as before", which is wrong. The compartment ring is therefore at body+0xf28 and the door ring at body+0xf10, both 0x58 lower than before. The ported mod source already uses these offsets. **[code]**

Units used below: a "unit" is the game's internal fluid amount. A voxel holds 1.5625 units, so 1 unit is about 10 real litres. The game UI shows units x 10. A tick is 1/60 s.

---

## 1. What vanilla flooding does now

### One model for doors and hull holes **[code]**

Doors and hull holes now call the same helper functions. Only the opening's size and the mixing amount differ.

| Step | Function (new build) | Doors call it at | Holes call it at |
|---|---|---|---|
| Build the outside state (sea + air) | 0x375a90 | 0x4eeb85 | 0x4ff8d7 |
| Build a room's state | 0x374e20 | 0x4eeaa1 / 0x4eeabb | 0x4ff02a / 0x4ff0b9 |
| Move fluid through the opening (liquid, then gas) | 0x3753e0 (with 0x375270 and 0x374ff0) | 0x4eee06 / 0x4eee46 | 0x4ff166 / 0x4ff1a4 |
| Mix like with like (no net volume change) | 0x375910, which calls 0x34fed0 | 0x4eee68 | 0x4ff1bf |
| Oil spill bookkeeping | 0x373300 | | after 0x4ff1bf |

- The door loop runs inside the weight function 0x4ed7c0 (chunk 0x4ed8e5, loop 0x4ee4b0-0x4ef145), once per body per tick.
- The hole pass is 0x4fe330 → 0x4ff2d0 → 0x4fef00, once per group. 0x4ff2d0 sits where the old 0x49f440 was and takes the same arguments.
- Each hole group now runs **every pair of its sides** (outside-room and room-room). The old code had one source side per group.

### Pressure is now a height profile **[code]**

The pressure on each side of an opening depends on height y:

`P(y) = P_surface + 0.0289726 x max(0, level - y)` atm

The slope is 0.0289726 atm per metre, about a third of real water (0.097 atm/m).

**A room** (0x374e20):

- `free = cap - liquid`.
- `cushion = min(0.5 cap, max(8, 0.05 cap))`.
- `gasP = 60 x gas / max(free, cushion)`. This is still Boyle's law; gas is still stored 60 to 1.
- `full = (free <= cushion)`.
- `P_surface = full ? max(gasP, room+0x30) : gasP + room+0x34`.
- `level = low + min(1, liquid/cap) x max(0.01, high - low)`. The game still treats every room as a box.
- The old flat "+0.5 atm from liquid" term is gone.

**The outside** (0x375a90, built over the opening's height from `bottom` to `top`):

- `mid = (bottom + top)/2`.
- `P_air = (1 - max(mid, sea) x 2.24138e-5)^5.3595`, and 0 above 40 km.
- `d = max(0, sea - mid)`.
- `P_surface = P_air + 29 - 29/(1 + d/1000) - 0.0289726 d`, and `level = sea height`.
- So at the opening's middle the pressure is the same as the old sea formula (30 - 29/(1+d/1000) at P_air = 1), but now it varies linearly with height across the opening.
- Contents: 2000 sea water (plus oil) if the sea is above `bottom`, and 2000 x min(1, P_air) air if `top` is above the sea. The outside never runs out and never pushes back (stiffness 0).

The old functions 0x34e040 (room pressure) and 0x374b70 (outside at one point) still exist unchanged, but only tanks, pumps and pipes call them now.

### Flow through an opening **[code]**

The opening is cut into height bands at both sides' water levels (0x3753e0) and again where the pressure difference changes sign (0x375270). For each band (0x374ff0):

- The side with the higher pressure at the band's middle is the source.
- **Liquid** moves only if the source's water stands above the band's middle. **Gas** moves only if it doesn't.
- Liquid: `band area x 8.54 x 16.6667 x sqrt(dP)` units per tick. 8.54 = 0.6 x sqrt(2 x 101325/1000), which is Torricelli's law with discharge coefficient 0.6 and dP in atm **[inferred]**. 16.6667 = 1000/60, per tick.
- Gas: volume `band area x 15 x 16.6667 x sqrt(dP/Psrc)` per tick, stored amount = volume x Psrc/60.
- The square root becomes linear below dP = 1e-5 (0x374f70).
- Band area = band height x (opening area / (top - bottom)).

So one opening can take water in low and let air out high in the same tick. It can also drain water out above the sea.

**Opening sizes** **[code]**

| | Flow area | Height span | Mixing amount |
|---|---|---|---|
| Door / hatch | w x h x 0.03125 m² (w, h = part +0x54/+0x58, door size cut to whole voxels) | lowest corner - 0.125 to highest corner + 0.125, at least 0.1 m | w x h x 15.625/60 |
| Hull hole (per pair of sides) | min(face count of the two sides) x 0.004 m² | world min y of the group box to max(max y, min y + 0.1) | 0.1 |

**Limits per call** (0x3753e0) **[code]**:

1. At most half of what would equalise the two sides: `0.5 x max|dP| / (stiffness_src + stiffness_dst)`.
   - Liquid stiffness: `(full ? 0 : gasP/gas volume) + 0.029 x height/cap`.
   - Gas stiffness: `60/gas volume`.
   - The outside's stiffness is 0.
2. No more than the destination room's free space.
3. Liquid into a room that is not full: at most 0.25 x its free space per tick.
4. No more than the source holds of that phase.

Fluids move in proportion to the source's mix. Both sides' states are then rebuilt.

### New "full room" pressure pass **[code]**

At 0x4ee387-0x4ee490, before the door loop, every tick, for every room:

- If the room is full: `x = clamp(0.5 x (net inflow - 0.05 x max(0, cap - total)) / conductance, ±max dP)`. Then `P = max(gasP, P_surface + x)`, stored at +0x30, with the extra part at +0x34.
- Otherwise the extra part decays: `+0x34 *= 0.95` per tick.
- Then the accumulators +0x38 (net inflow), +0x3c (sum of |flow|/dP) and +0x40 (max dP) are cleared.

A room full of water now behaves as incompressible and passes the sea's pressure on to the next room.

### Why rooms stop at the outside waterline **[inferred]**

I found no code that clamps a room's level to the sea. The cap comes from the head on both sides:

- **Room vented to air:** gas pressure is about P_air, so it settles where its box level equals the sea height. Above that level its pressure is higher at every wet height, and water flows back out.
- **Sealed room behind a submerged opening:** air leaves through the band between the inside water level and the opening's top while water comes in lower down. The room fills to the **top edge of its highest submerged opening**. Above that, the trapped air only compresses, until `gasP ≈ P_air + 0.029 x (sea - level)`.
- **Single small hole low in a sealed room:** this ends about 5.5% full at 2 m depth, 22% at 10 m, 58% at 50 m. The old game gave 4%, 18% and 53%.
- **Room with an opening that reaches above the sea:** it floods to the waterline.

The old door "level stage" pushed water by wet-fraction difference with no pressure check. It is gone, and it is the most likely cause of the old overfill.

### Rates at 1 m head **[inferred, arithmetic from the constants]**

| Opening | New vanilla, per tick | Per second |
|---|---|---|
| Sliding hatch 2x2 (area 0.125 m²) | ~3.0 units | ~180 units (UI ~1800 L) |
| One hole face (0.004 m²) | ~0.097 units | ~5.8 units |
| David's warhead hole (444 faces, 1.78 m²) | ~43 units | ~2600 units, before limits |

- Flow scales with sqrt(depth).
- The game's "litre" in these formulas is one internal unit, which is about 10 real litres. So per square metre the volume is about 10x real.
- Against real water, the door area is half its nominal size and the head is about a third of real. In the end, doors pass roughly 2.7x and hole faces roughly 0.35x a true-to-life orifice of the nominal size.

### Data and constants **[code]**

- No flooding constant is in `game_constants.xml`. The update added only 9 recoil/AI floats; the struct went from 0xa8 to 0xcc bytes.
- No flooding strings were added or removed.
- `water_compartment_force_factor` and `gas_compartment_force_factor` (singleton +0xcc/+0xd0, default 1.0) still only scale buoyancy force, not flow.
- All flow numbers above are compiled in. Changing them needs a code hook.

---

## 2. Old vanilla vs new vanilla

| Behaviour | Old (0x6b0b0b98) | New (0x6b17ced0) | |
|---|---|---|---|
| Doors vs holes | Two separate systems: doors inline in 0x48d5de, holes 0x49f440 | One shared model (0x375a90 / 0x374e20 / 0x3753e0 / 0x375910) | code |
| Pressure per side | One number per side; outside at one point (holes: the group's min corner) | Profile over height, 0.029 atm/m below each side's own water level | code |
| Room pressure | 7.5 x [...] = 60G/(cap-L) + up to 0.5 atm from liquid, spikes in the last 8 units | 60G/max(free, cushion) + head below the level; full rooms get a solved extra pressure | code |
| Outside contents | Doors: a blend by wet fraction. Holes: sea or air at the min corner | Air above the sea and sea water below it, across the opening's real height | code |
| Direction | One way per tick (higher pressure → lower) | Two way: liquid and gas per height band, from either side | code |
| Air out through a submerged opening | Holes: never. Doors: only via the pressure stage split | Yes, through the dry band above the inside water, until the water reaches the opening's top | code + inferred |
| Door rate | Stage 1: clamp(dP,±1) x K x 0.5; stage 2 (\|dP\|<0.1): \|wetA-wetB\| x K x (1-10\|dP\|), capped at 4%/s of free space; K = w x h x 15.625/60 | Orifice: area x 8.54 x 16.67 x sqrt(dP) per band; K is used only for mixing | code |
| Hole rate | min(free, source total, dP x 0.1) per group per tick, size ignored (~0.17 units/s at 1 m) | min(faces) x 0.004 m² orifice per side pair (~5.8 units/s per face at 1 m) | code / inferred |
| Hole size | Ignored | Used (face count) | code |
| Overshoot control | K / 4% caps | Half of what equalises, 0.25 x free for liquid, capacity, source total | code |
| Full room | Nothing special (8-unit floor in the pressure formula) | Incompressible solve each tick (0x4ee387) | code |
| Waterline | Rooms could fill above the outside waterline (the level stage ignored pressure) | Rooms settle at the sea level (vented) or at the opening's top plus compression (sealed) | inferred |
| Trapped air, small floor hole 2 m down | ~4% full | ~5.5% full (fills to the hole's top, then compresses) | inferred |
| Sealed room, submerged hatch | Stalled about half way up the hatch (seen in game 2026-12-05) | Should fill to the hatch top by the box level | inferred |
| Room water level | Box: low + H x fill | Same box formula, unchanged | code |
| Deck blast reaching down into a hold | Hold flooded (min-corner rule) | Probably still floods: the outside counts as wet whenever the sea is above the group box's bottom, whatever the real outside mouth | inferred |
| Hole leak visuals | None | None (doors push a 64-byte record into ring r13+0x360, probably for their spray) | code |
| Data tunables | None for flow | None for flow | code |
| Key RVAs | weight 0x48d5b0, hole 0x49f440, sea 0x2bdfd0, local surface 0x2f75a0, constants 0x296940, oil spill 0x312ca0 | weight 0x4ed7c0, hole 0x4ff2d0/0x4fef00, sea 0x31d900, local surface 0x357c00, constants 0x2f5f40, oil spill 0x373300 | code |
| Struct offsets | W = body+0x738; room contents +0x30 (cap +0x38); door corners +0x70; hole groups body+0x220; rooms body+0xf80; doors body+0xf68 | W = body+0x6e0; room +0x30..+0x40 new pressure fields, contents +0x44 (cap +0x4c); door corners +0x68; groups body+0x1c8; rooms body+0xf28; doors body+0xf10 | code |

---

## 3. Real Flooding, feature by feature

Real Flooding 0.5.0 (commit 1380cb5) adds a swap after the game's transfer: water in, the same volume of air out, until the inside reaches the opening's top. The working copy is being ported right now. It already has the new-build offsets and it switches the swap off on 1.15.28 (`kSwapFitsThisBuild`).

| Mod feature | Vanilla 1.15.28 | Verdict |
|---|---|---|
| Air escapes through the same underwater opening (the core swap) | Does it, by pressure, for doors and holes | **Now vanilla.** Running the swap on top would roughly double the flow and fight the game's pressure balance. Drop it. |
| Fill stops at the opening's top edge, air pocket above | Same (plus a little compression) | **Now vanilla.** |
| Room to room: air moves into the next room | Gas phase pairwise between rooms | **Now vanilla.** |
| Rooms never rise above the other side's level | Hydrostatic balance | **Now vanilla** (by the box level). |
| Wave crest over a sill lets in only a thin sheet (`covered` area) | Bands below the sea level only | **Now vanilla.** |
| Door sill from the real opening (helm door fix: sill = lowest corner + 0.125, need 5 cm of water) | Still uses corners ± 0.125. A frame bottom under the sea lets water in through the thin band up to the sea | **Partly.** Vanilla leaks far less now (area per metre over a short band), but the mod's fix still adds something. Test the helm door first. |
| Hull holes by face mouths (sea only where the cavity meets the outside below the waterline) | Uses the group box bottom for every pair | **Still adds something** (inferred). A deck blast reaching down into a hold probably still floods it. |
| Hole area from face counts | min(faces) x 0.004 m² | **Now vanilla** (different coefficient). |
| Real room shapes for the water level | Box level, unchanged | **Still adds something**, but only if it is fed into the game's own model: patch 0x374e20's level (+0x18) and stiffness (+0x24). Done as a separate swap, it would conflict, because vanilla judges by the box level. |
| Presets / speeds | Fixed compiled rates | **Rates changed a lot.** See below. |
| `balanced`: hole_speed 0.05, door speed 1, min_fill_seconds 5 | Vanilla holes ~14x faster than balanced (≈ 0.7x `realistic`). Vanilla doors ~5x faster than the tested door speed (≈ half of 0.2.x's pace, which David liked). No minimum fill time; only 0.25 x free per tick | **Conflicts** with what David chose ("time to weld the hole"). Only a rate hook can keep it. |
| `realistic` | Vanilla holes ≈ 0.7x of it per face | **Roughly vanilla** for holes. |
| `pre_space_dlc` (fill to the sea level with no air pocket, old fixed rates) | Vanilla keeps the pocket | **Still a different behaviour.** It would have to vent trapped air on top of vanilla. Low value; drop or park it. |
| `custom` (`speed`, `hole_speed`, `min_fill_seconds`) | No knobs | Only useful as multipliers on vanilla flow. |
| `air_returns` vent (refill a pumped-out room to 1 atm) | Vanilla now lets air out too, so a room flooded through a hole, welded and pumped out should also end with thin air **[inferred]**. Vanilla has no vent. | **Still useful, but needs a new trigger.** Today it only marks rooms the mod's own swap vented (`owe()` in `swap()`). |
| `leak_spray` at hull holes | Holes have no spray. Doors have their own | **Still adds something.** Today it is fed by the mod's swap amounts; it needs feeding from vanilla's hole flow instead. Particle hooks are already ported (0x3695b0 tick, 0x3692e0 / 0x3667e0 / 0x92f600). |
| `doors`, `hull_holes`, `debug` toggles | — | Keep if anything survives. |
| Per-room fill cap (`min_fill_seconds`) | — | Same as the speed row: needs a rate hook. |

### Hooks and reads that lose their target

| Mod piece (0.5.0) | Old target | New build | State |
|---|---|---|---|
| Transfer hook | 0x49f440 | 0x4ff2d0 (same slot and arguments) | Target exists, but what it was for (adding the swap) is gone |
| `pressure()` copy of the game's room pressure | 0x2eda10 / 0x2ed970 | 0x34e040: tanks and pipes only | **Lost.** Flooding now uses 0x374e20, so the "air blowing out" skip check is wrong |
| `read_outside()` sea formula at one point | 0x3144c9 | 0x374b70: no longer used by flooding | **Lost.** Replaced by the height profile in 0x375a90 |
| Room contents | room+0x30 | room+0x44 (+0x30..+0x40 now hold pressure state) | Ported. **The old offset would write over the new pressure fields** |
| Door corners | +0x70 | +0x68 | Ported |
| Door ring / matrix | body+0xf68 / +0x10c0 | body+0xf10 / +0x1068 | Ported |
| Sea height / local surface | 0x2bdfd0 / 0x2f75a0 | 0x31d900 / 0x357c00 | Ported |
| Box-level formula reference | 0x4fc51f | Same formula | OK |
| Voxel → room map | (old) | 0x4f0b54.., 0x941dad | Ported |
| Particle hooks | 0x308f20 / 0x308c50 / 0x3060f0 / 0x8ce2d0 | 0x3695b0 / 0x3692e0 / 0x3667e0 / 0x92f600 | Ported |
| Float constant checks (8, 60, 0.5, 0.25, 29, 0.001, 30) | — | Present at the new addresses | OK, but they describe the old pressure model |

Physics Fixes 0.29.0 rewrote the old 0x49f440 in memory ("breach flow" replay). Nobody knows yet what it does on 1.15.28. Its replay of "groups that change nothing" could clash with the new pairwise model until kiVts updates it.

---

## 4. Recommendation

**Do not ship the swap on 1.15.28.** Vanilla now does what the mod was built for: air out through the opening, a fill to its top edge, room-to-room spread and the waterline cap. Keeping the swap off on this build, as the working copy does, is right.

**Re-base Real Flooding as a slim layer on the new model.** It would no longer have a flow model of its own. It would keep only the things vanilla lacks:

1. **Speed presets as multipliers on vanilla flow.**
   - Hook 0x3753e0 and scale its area argument. Tell doors from holes by the return address: doors return to 0x4eee0b / 0x4eee4b, holes to 0x4ff16b / 0x4ff1a9.
   - To match the feel David tested: `balanced` ≈ holes x 0.07 and doors x 0.2; `realistic` ≈ holes x 1.4; `vanilla` = 1. These factors are inferred and need a timing test.
   - Scaling the area leaves the game's anti-overshoot limits intact. Gas uses the same area, so air still escapes in step with the water.
2. **Leak spray:** feed it from vanilla's hole liquid flow. In the same 0x3753e0 hook, record inflow where one side is the outside and the caller is a hole. The rest of the spray code is already ported.
3. **`air_returns`:** mark a room when vanilla moves gas from it to the outside, from the same hook. Then refill it as now.
4. **Optional, later:**
   - Room shapes: after 0x374e20 returns, overwrite the state's level (+0x18) and stiffness (+0x24) with the real-shape values.
   - Hole mouths: shrink the band for a pair whose outside mouth is above the sea.
   - Helm-door sill: raise `bottom` for doors.
5. **Drop `pre_space_dlc`.** Also drop the old `pressure()` / `read_outside()` copies and the swap itself.

**Smallest sensible next step: test vanilla in game first, with Real Flooding off.** Use a small read-only probe that logs each room's contents (+0x44), box level and +0x30/+0x34 once a second. Run these tests:

| Test | What it settles |
|---|---|
| Open sliding hatch fully under the sea on the test boat | Does it now fill past the old half-way stall to the hatch top (≈54% full by box level)? How long does it take (predicted ~15-30 s, vs ~2 min with mod 0.3+)? |
| Warhead hole below the waterline | Sink time vs the balanced feel David liked; is there still time to weld? |
| Deck-only blast above an intact hold | Does vanilla still flood the hold (the mouth issue)? |
| Flood through a hole, weld it, pump the room out | Does vanilla leave thin air? Decides whether `air_returns` is still needed |
| Helm door open in a storm | Does water still creep in over a dry sill? |
| Look at the drawn water vs the hatch top | Does the box level still stop the water short in hull-shaped rooms (decides whether room shapes are worth porting)? |

If vanilla's speed feels fine and the hold and air tests show no problem, Real Flooding can simply retire on 1.15.28. Say so in its README; the GitHub pre-release stays for old builds. If any test fails, build only the parts that test calls for, starting with the 0x3753e0 rate hook.

**Uncertain, flag before relying on it:**
- The 60 ticks/s timing and "once per body per tick" are inferred.
- The unit scale (1 unit ≈ 10 real litres) comes from earlier live reads, not from this build.
- All rate comparisons are arithmetic, not timings.
- Which water height the game draws (box or real shape) is unknown.
- The hole-group builder was not re-read, so grouping is assumed unchanged.
- Physics Fixes on the new build is untested.
- Multiplayer: the update reworked client sync; flooding probably runs on the host only, but that is not checked.

---

## Corrections from the independent check (2026-12-09)

A second agent re-read the new exe. The main code claims hold. These points in the report above are wrong or overstated:

- **Oil spill:** doors call 0x373300 too (at 0x4ef133, after 0x3722d0 at 0x4ef0f2), not only holes.
- **Door rate vs real life:** the 2.7x figure uses the whole-voxel rectangle. The real 2x2 sliding-hatch opening is about 0.53 m², so vanilla's 0.125 m² is about a quarter of it, and a hatch passes about **1.3x** a true-to-life orifice. Doors are still about 5x the mod's tested door speed.
- **Old holes and air:** old holes could let air out when the room's pressure beat the sea's at the min corner. What they could not do is let air out while water came in through the same group (flow went one way per tick).
- **Cause of the old overfill:** the old door level stage only evened out wet fractions and cannot lift a room above the other side. What caused the old overfill is unknown (candidates: the hole min-corner rule, the old flat 0.5 atm liquid term, room-to-room pressure chaining). Only "the level stage is gone" is confirmed.
- **Full-room pass:** x = 0 when the conductance (+0x3c) is not above 0. In the not-full branch +0x30 is rewritten as 0.95 x old +0x34 + gasP. "A full room acts incompressible" is inferred, not read from code.

The recommendation stands: drop the swap, re-base the mod on a 0x3753e0 rate hook only if in-game tests call for it.

## Update: 1.15.29 (build 0x6b1c07cc, 2026-12-11, no release notes)

Same code layout as 1.15.28: every address above and every byte check of Real Flooding still matches, except the two
instructions that load the opening areas:

| Site | 1.15.28 (0x6b17ced0) | 1.15.29 (0x6b1c07cc) | Effect |
|---|---|---|---|
| doors, `mulss xmm6,[rip+..]` at 0x4ee9e2 | 0xc795bc = 0.03125 | 0xc794bc = 0.0078125 | door area w x h x 0.0078125: 1/4 |
| holes, `movss xmm12,[rip+..]` at 0x4fef98 | 0xc79498 = 0.004 | 0xc79428 = 0.00025 | hole area faces x 0.00025: 1/16 |

The flow per band, the limits, the room and outside states, the door edges and the threads are unchanged, so vanilla
doors now pass 1/4 and hull holes 1/16 of what they did on 1.15.28. At 1 m head a full 2x2 sliding hatch passes
about 0.76 units per tick (was 3.03), one hole face about 0.0061 (was 0.097). Both old constants are still in .rdata
(other code uses them), so a value check alone at the old addresses does not notice the change.

Real Flooding 0.7.2 keeps every preset's absolute flow: kHoleFactor x16 (22.854), kDoorFactor x4 (0.36566),
kGameFaceArea 0.00025, kGameDoorArea 0.0078125. Against the new vanilla `balanced` is about 0.78x on a 2x2 hatch
(0.62x on a 2x6 door) and 1.14x on holes; `realistic` holes are about 23x vanilla.

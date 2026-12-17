// Real Flooding 0.8.0, made on Stormworks 1.15.33 (exe build 0x6b21ad68; the dedicated server64.exe runs it too,
// without the leak spray). Every game address below is 0x6b21ad68's: at start game_addrs.h finds each one on the
// running build, client or server, and the byte checks are compared there (addr_find.h).
//
// 1.15.28 rewrote the game's flooding (docs/vanilla-1.15.28-flooding.md). Doors and hull holes now share one model:
// each tick, for every opening and every pair of sides, the game moves liquid and then gas through the opening in
// height bands, both ways, by pressure (water in low, air out high). That already does what Real Flooding's old swap
// was for (air escapes through the opening, rooms fill to its top edge), so the swap is gone. What vanilla lacks, and
// what this mod now adds on top of the game's own model:
// - Speed. On 1.15.28 vanilla doors passed about 5x and hull holes about 14x what our tested `balanced` preset did;
//   1.15.29 cut the game's door area to 1/4 and its hole area to 1/16, so vanilla doors now pass about 1.3x and holes
//   about 0.9x of `balanced`. The mod scales the opening's area in the game's own transfer, so the game's flow, its
//   limits and its air/water balance stay the game's; only the opening is smaller (or bigger). The presets keep the
//   same absolute flow as on 1.15.28 (0.5.0's units); only their factor against the game changed.
// - min_fill_seconds: all openings together never fill a room faster than that.
// - Hole mouths: a blast cavity is one hole group, and the game takes the sea as standing at the hole whenever it is
//   above the group box's bottom. The mod narrows each pair's height span to where the cavity really meets both sides
//   (from their face lists), so damage up on deck no longer floods an intact hold below it.
// - Door sills (door_sill, 0.6.1): the game's door opening runs from the lowest frame corner - 0.125 m to the highest
//   + 0.125 m, so a door onto an open deck at about sea level (the helm door) takes water whenever the sea is over
//   the frame's bottom, well under the real sill. The mod passes 0.3.0's edges instead (sill = lowest corner + 0.125,
//   top = highest corner) and keeps the sea out until it stands 5 cm over the sill. Only doors with the sea on one
//   side; a deck hatch eases from the game's edges (flat) to the sill (upright) with its tilt.
// - Dry decks (dry_decks, 0.6.2): a door onto an open deck that bulwarks keep the sea off takes no sea water while
//   the sea is under the bulwark top (or whatever lets it onto that deck first), waves over its sill or not. See
//   "dry decks" below.
// - leak_spray (the game's door spray at hull holes, from the game's own hole inflow) and air_returns (a room that let
//   its air out while flooding gets air back while it is pumped out).
// - preset pre_space_dlc (0.7.0): the 2023 game's rules (level-based, slow holes, no air) move the water of door and
//   hole liquid calls instead of the game's transfer. See "pre_space_dlc" below.
//
// Game code used (build 0x6b21ad68, all read from the exe; byte checks below; every address below is this build's).
// The 2026-12-16 update changed no flooding code, constant or field the mod reads: code moved by +0x19e0..+0x1b60,
// .rdata by +0x1f00..+0x1f08. Before it, 1.15.32 (0x6b1d3ac3) changed no flooding code or constant of 1.15.29
// (0x6b1c07cc) either; its code moved by +0xf80 (0x34e000..0x376000) to +0x12e0 (0x941da0) and .rdata by +0x1000.
// 1.15.29 had kept every address of 1.15.28 (0x6b17ced0) except two area constants.
// - 0x377d40 move(State* a, State* b, float bottom, float top, float area, int liquid, float* moved, float*, float*):
//   the shared transfer. It cuts [bottom, top] at both sides' levels (State +0x18) and runs the band function
//   0x377bd0 (-> 0x375f70) on each part with area per metre = area / (top - bottom); band flow is area x 8.54 x
//   16.6667 x sqrt(dP) (liquid) or area x 15 x 16.6667 x sqrt(dP / Psrc) (gas). Positive net = a -> b. Then the
//   limits: half of what equalises (0.5 x max dP / stiffness sum, 0x377f44), destination free space, liquid into a
//   room that isn't full at most 0.25 x its free space (State +0x1c, 0x377f86), and what the source holds. *moved
//   (arg 7) gets the signed amount moved (0x3781cb). The raw flow is linear in `area` and every limit comes after it,
//   so scaling `area` scales the flow and keeps the limits. Rooms' accumulators +0x38 (net) and +0x3c (sum
//   |flow|/dP) scale with it too, +0x40 (max dP) doesn't. The full-room solve 0x4ef587 computes
//   x = 0.5 x (net - 0.05 x free) / +0x3c, so its net term is unchanged (a full room still pushes back on its inflow
//   as hard as in vanilla) but its free-space term grows by 1/scale: the solve still aims at vanilla's absolute
//   "5% of the last free space per tick", so the last cushion of a full room (>= 8 units / 5% of cap) fills at about
//   the game's speed, held back by the +-max dP clamp and min_fill_seconds. Left as is on purpose: correcting +0x3c
//   would break the net term, and it would mean writing game memory from the transfer.
// - The mixer 0x376890 that follows each door / hole pair gets the game's full span, not our narrowed one. It
//   exchanges like with like (no net volume), so a mouth kept dry only mixes composition / oil there.
// - Threads: a body's door pass (the weight function 0x4ee9c0, which also clears the rooms' accumulators at 0x4f10d2)
//   is a job on the game's thread pool (vtable 0xbfd720, run 0x4fabc0, queued by 0x51e100, kept at body+0x1458); the
//   same body's hole pass 0x501f20 runs on the vehicle thread at the same time. The vehicle thread waits for the job
//   at 0x5abd8a (0x1853e0 on body+0x1458) and then calls 0x4effd0(body+0x6e0, ...) at 0x5ad80d: that is the first
//   point where both passes of the body are done. The mod restarts the body's fill budgets and runs air_returns there.
// - Door edges (0x4f1170..0x4efb35, then 0x4f165a / 0x4f1691 -> xmm3 / xmm2 at 0x4f1a2d / 0x4f1a3f): the door's four
//   corners (door +0x68, +0x74, +0x80, +0x8c, vec3 floats) go through the body matrix (body+0x6e0+0x988.., world y
//   from +0x990 / +0x9b0 / +0x9d0 / +0x9f0); bottom = min(world y) - 0.125, top = max(world y) + 0.125, then top =
//   max(top, bottom + 0.1) (doubles 0.125 at 0xc7cbe0, 0.1 at 0xc7cbb8). The 0.125 is added in world y after the
//   rotation, so on a tilted boat bottom + 0.25 is still the lowest corner + 0.125 and top - 0.125 the highest corner
//   (the 0.1 floor never bites: top - bottom >= 0.25). The same bottom / top go to the outside state 0x376a10 (its
//   mid-height pressure and whether it holds sea or air), the liquid and gas calls of 0x377d40 and the mixer 0x376890;
//   the mod only changes them in the two transfer calls. The calls are skipped when area <= 0 or bottom >= top.
// - Callers (return addresses tell them apart): doors in the weight function 0x4ee9c0 call it at 0x4f0006 (liquid,
//   returns to 0x4f1a5b) and 0x4f0046 (gas, 0x4f1a9b) with area w x h x 0.0078125 (0x4f1632, constant 0xc7c3bc;
//   0.03125 on 1.15.28); hull holes in 0x501b50 call it at 0x500366 (liquid, 0x501dbb) and 0x5003a4 (gas,
//   0x501df9) with area min(face counts) x 0.00025 (0x501be8 loads it into xmm12 from 0xc7c328, applied at 0x50030d;
//   0.004 on 1.15.28). Each liquid call is followed by the gas call of the same pair.
// - State (0x30 bytes): +0 compartment (0 = outside, 0x378640 with rbp = 0 from 0x3784ac), +8 contents,
//   +0x10 surface pressure, +0x14 gas pressure, +0x18 level (outside: the sea, 0x378632), +0x1c free space,
//   +0x28 full. Rooms: 0x377780 with contents at compartment +0x44 (0x501c68).
// - 0x501b50(body, group, outside state, float bottom, float top, ...) runs one hole group (called from the body's
//   hole pass 0x501f20 at 0x500b1f). Group: ring of sides at +0, voxel box ints at +0x24 / +0x30. Side: ring of
//   24-byte face items at +0 (count +0x10 = face count), compartment index +0x18 (index >= body+0xf38 = outside).
//   Item +0 points at a voxel record whose voxel x, y, z are ints at +8 (read live on the old build, re-checked on
//   this one only through the box test in hole_context()).
// - 0x501f20(body, ...) is the body's hole pass, once per body per tick; the mod runs air_returns after it.
// - Compartments: ring at body+0xf28 (count +0xf38). Contents: capacity +0x08, 13 amounts +0x0c, total +0x40; gas
//   types 3, 4, 7, 10, 11, 12 (jump table 0x34f0e8).
//
// Physics Fixes 0.30.0 on 1.15.28 (its log; the addresses are 1.15.32's): "breach flow" only answers the hole pass's
// outside query and wave ray from a memo (calls 0x500ad7 = +0x607 and 0x500a47 = +0x577 of 0x501f20) and "breach
// cleanup" patches a check at 0x50053d (+0x6d). No byte check below covers those spots; none of the four transfer
// calls, 0x377d40, 0x377bd0 or 0x501b50 is named in its log. A transfer reached through another mod's thunk has a return address we don't know: it
// is passed through untouched and counted ("other" in the debug lines).
#include "game.h"
#include "hooks.h"
#include "log.h"
#include "sdk.h"
#include "sdk_v2.hpp"
#include "game_addrs.h"

#include <windows.h>
#include <intrin.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
constexpr uintptr_t kMoveRva = 0x377d40, kBandRva = 0x377bd0, kGroupRva = 0x501b50, kBodyRva = 0x501f20;
constexpr uintptr_t kEndRva = 0x4effd0, kBodyW = 0x6e0;  // after the door job is waited for; rcx = body+0x6e0
// Return addresses of the four calls of the transfer.
constexpr uintptr_t kRetDoorLiquid = 0x4f1a5b, kRetDoorGas = 0x4f1a9b, kRetHoleLiquid = 0x501dbb, kRetHoleGas = 0x501df9;

constexpr uintptr_t kBodyShape = 0x6c0, kBodyOffset = 0x6c8, kBodyComps = 0xf28;
constexpr uintptr_t kShapeMatrix = 0x18;
constexpr uintptr_t kGroupMin = 0x24, kGroupMax = 0x30, kSideFaces = 0x10, kSideComp = 0x18;
constexpr uintptr_t kCompContents = 0x44;
constexpr uintptr_t kCap = 0x08, kAmounts = 0x0c, kTotal = 0x40;
constexpr int kTypes = 13, kAir = 3;
constexpr uint32_t kGasMask = (1u << 3) | (1u << 4) | (1u << 7) | (1u << 10) | (1u << 11) | (1u << 12);
constexpr float kVoxel = 0.25f;

// The game's state of one side of an opening.
struct State {
    uintptr_t comp;      // +0x00 compartment, 0 = the outside
    uintptr_t contents;  // +0x08
    float p_surface;     // +0x10
    float gas_p;         // +0x14
    float level;         // +0x18 water level (outside: the sea at the opening)
    float free_space;    // +0x1c
    float gas_stiff;     // +0x20
    float liquid_stiff;  // +0x24
    uint8_t full;        // +0x28
};
static_assert(offsetof(State, level) == 0x18 && offsetof(State, full) == 0x28, "State layout");

// Speeds of 0.5.0 against vanilla, from the two formulas (same sqrt of the head in both):
// - 0.5.0 per tick: speed x coef x area x sqrt(2 x 9.81 x head) x 100 / 60, coef 0.3 for holes on their face area
//   (faces x 0.0625 m2), 0.15 for doors on the opening's real rectangle.
// - vanilla per tick: area x 8.54 x 16.6667 x sqrt(0.0289726 x head), area = faces x 0.00025 (holes) or
//   w x h x 0.0078125 (doors, w and h the door size cut to whole voxels). 1.15.28 had 0.004 and 0.03125; both
//   factors below are the 1.15.28 ones times 16 (holes) and 4 (doors), so every preset's absolute flow is unchanged.
// Holes: 0.3 x 0.0625 x 4.42945 x 1.66667 / (0.00025 x 8.54 x 16.6667 x 0.170213) = 0.138420 / 0.0060567 = 22.854
//   (1.4284 on 1.15.28). Over the game's height bands (sea above a 1-face hole's top by 0.25 / 1
//   / 3 / 10 m) 0.5.0 passed 1.66 / 1.51 / 1.46 / 1.42 times the game's flow per unit of area: 0.5.0 took the head
//   at the sill, the game averages it over the hole. So `balanced` (hole_speed 0.05) = 1.143 x vanilla 1.15.29
//   (0.0714 x vanilla 1.15.28), `realistic` (1) = 22.85 x vanilla 1.15.29.
constexpr float kHoleFactor = 22.854f;
// Doors: 0.15 x 4.42945 x 1.66667 x 0.0625 / (0.0078125 x 8.54 x 16.6667 x 0.170213) = 0.069210 / 0.189274 = 0.36566
//   (0.09141 on 1.15.28) per unit of R = real area / (w x h x 0.0625). The real side is (w + 0.92) x 0.25 m
//   (door_size 0.73 m for the 3-voxel hatch, w = 2; 1.73 m for the 7-voxel door, h = 6). The 2x2 sliding hatch has
//   R = 2.131, so speed 1 is 0.779 x vanilla 1.15.29 (0.195 x vanilla 1.15.28; band check on 1.15.28: 0.197 / 0.195 /
//   0.195 / 0.195 for a horizontal hatch at 0.25 / 1 / 3 / 10 m, 0.237 / 0.213 / 0.202 / 0.191 standing in a wall,
//   all x4 now). The 2x6 sliding door has R = 1.684, 0.616 x vanilla 1.15.29 (0.154 x vanilla 1.15.28).
constexpr float kDoorFactor = 0.36566f;
// 0.5.0 capped a hole's area at 16 m2 and at the group box's cross-section (in 0.5.0's face area, 0.0625 per face).
// kGameFaceArea / kGameDoorArea turn the game's area back into face counts / w x h (pre_space_dlc, spray, caps).
constexpr float kOldFaceArea = 0.0625f, kGameFaceArea = 0.00025f, kGameDoorArea = 0.0078125f, kMaxOldHoleArea = 16.f;

struct Check { uintptr_t rva; uint8_t len; uint8_t b[22]; };
// Bytes we rely on, read from the build 0x6b21ad68 exe (as on 0x6b1c07cc but for rel32, rip and jump-table bytes).
// Off the functions' first 16 bytes (hooks go there) and off the spots Physics Fixes patches (see the top of this
// file).
const Check kChecks[] = {
    // the transfer 0x377d40: its arguments, the band call, the accumulator, the limits, *moved
    {0x377d53, 7, {0x8b, 0xbc, 0x24, 0xd8, 0x00, 0x00, 0x00}},                                 // arg 6 = liquid
    {0x377d6c, 9, {0xf3, 0x0f, 0x10, 0xbc, 0x24, 0xd0, 0x00, 0x00, 0x00}},                     // arg 5 = area
    {0x377d85, 6, {0xf3, 0x44, 0x0f, 0x10, 0x49, 0x18}},                                       // level +0x18
    {0x377dd9, 5, {0xe8, 0xf2, 0xfd, 0xff, 0xff}},                                             // call 0x377bd0
    {0x377ea0, 5, {0xf3, 0x0f, 0x58, 0x48, 0x3c}},                                             // room +0x3c
    {0x377f44, 8, {0xf3, 0x0f, 0x59, 0x1d, 0xc4, 0x48, 0x90, 0x00}},                           // x 0.5
    {0x377f81, 5, {0xf3, 0x0f, 0x10, 0x43, 0x1c}},                                             // free +0x1c
    {0x377f86, 8, {0xf3, 0x0f, 0x59, 0x05, 0x6e, 0x47, 0x90, 0x00}},                           // x 0.25
    {0x37808d, 8, {0x48, 0x8b, 0x84, 0x24, 0xe0, 0x00, 0x00, 0x00}},                           // arg 7
    {0x3781cb, 8, {0xf3, 0x0f, 0x58, 0x00, 0xf3, 0x0f, 0x11, 0x00}},                           // *moved +=
    // the band function 0x377bd0 / 0x375f70: arguments, accumulator, 8.54
    {0x377bef, 8, {0x48, 0x8b, 0xb4, 0x24, 0xd0, 0x00, 0x00, 0x00}},
    {0x377bfa, 7, {0x8b, 0xac, 0x24, 0xc8, 0x00, 0x00, 0x00}},
    {0x377c18, 9, {0xf3, 0x0f, 0x10, 0xbc, 0x24, 0xc0, 0x00, 0x00, 0x00}},
    {0x377a6b, 8, {0xf3, 0x0f, 0x59, 0x0d, 0x95, 0x57, 0x90, 0x00}},
    {0x377ae0, 4, {0xf3, 0x0f, 0x58, 0x30}},
    // room state 0x377780 (cushion, full flag, gas pressure, level) and the outside state 0x376a10 (+0 = 0, sea)
    {0x3777db, 8, {0xf3, 0x0f, 0x59, 0x15, 0x25, 0x4d, 0x90, 0x00}},
    {0x3777e6, 8, {0xf3, 0x0f, 0x59, 0x0d, 0x22, 0x50, 0x90, 0x00}},
    {0x377830, 7, {0x0f, 0x93, 0xc0, 0x41, 0x88, 0x42, 0x28}},
    {0x377843, 6, {0xf3, 0x41, 0x0f, 0x11, 0x62, 0x14}},
    {0x377890, 6, {0xf3, 0x41, 0x0f, 0x11, 0x42, 0x18}},
    {0x3784ac, 2, {0x33, 0xed}},
    {0x378640, 3, {0x48, 0x89, 0x2e}},
    {0x378632, 6, {0xf3, 0x44, 0x0f, 0x11, 0x46, 0x18}},
    // doors: area, the two calls with their phase
    {0x4f1632, 8, {0xf3, 0x0f, 0x59, 0x35, 0x82, 0xad, 0x78, 0x00}},   // x 0.0078125 (0xc7c3bc)
    {0x4f1677, 4, {0xf3, 0x0f, 0x59, 0xf0}},
    {0x4f1a48, 8, {0xc7, 0x44, 0x24, 0x28, 0x01, 0x00, 0x00, 0x00}},
    {0x4f1a50, 11, {0xf3, 0x0f, 0x11, 0x74, 0x24, 0x20, 0xe8, 0xe5, 0x62, 0xe8, 0xff}},
    {0x4f1a88, 8, {0xc7, 0x44, 0x24, 0x28, 0x00, 0x00, 0x00, 0x00}},
    {0x4f1a90, 11, {0xf3, 0x0f, 0x11, 0x74, 0x24, 0x20, 0xe8, 0xa5, 0x62, 0xe8, 0xff}},
    // the rooms' per-tick pass clears +0x38..+0x40 (the full-room solve, see the top of this file)
    {0x4f10d2, 8, {0x4c, 0x89, 0x5b, 0x38, 0x44, 0x89, 0x5b, 0x40}},
    // holes: 0x501b50's arguments, face counts, area, the two calls with their phase
    {0x501b74, 10, {0x49, 0x8b, 0xd8, 0x44, 0x8b, 0x42, 0x10, 0x0f, 0x28, 0xfb}},
    {0x501bac, 9, {0xf3, 0x44, 0x0f, 0x10, 0x85, 0x00, 0x01, 0x00, 0x00}},
    {0x501be8, 9, {0xf3, 0x44, 0x0f, 0x10, 0x25, 0x37, 0xa7, 0x77, 0x00}},   // 0.00025 (0xc7c328)
    {0x501c1c, 7, {0x45, 0x8b, 0xa1, 0x38, 0x0f, 0x00, 0x00}},                                 // room count
    {0x501c2d, 4, {0x41, 0x8b, 0x4d, 0x18}},                                                   // side's room
    {0x501c50, 7, {0x49, 0x8b, 0x81, 0x28, 0x0f, 0x00, 0x00}},                                 // room ring
    {0x501c68, 13, {0x48, 0x8b, 0x04, 0xd0, 0x48, 0x89, 0x44, 0x24, 0x60, 0x48, 0x83, 0xc0, 0x44}},
    {0x501d31, 3, {0x8b, 0x4e, 0x10}},
    {0x501d37, 4, {0x41, 0x39, 0x4d, 0x10}},
    {0x501d58, 10, {0xf3, 0x48, 0x0f, 0x2a, 0xf0, 0xf3, 0x41, 0x0f, 0x59, 0xf4}},
    {0x501da8, 8, {0xc7, 0x44, 0x24, 0x28, 0x01, 0x00, 0x00, 0x00}},
    {0x501db0, 11, {0xf3, 0x0f, 0x11, 0x74, 0x24, 0x20, 0xe8, 0x85, 0x5f, 0xe7, 0xff}},
    {0x501de6, 8, {0xc7, 0x44, 0x24, 0x28, 0x00, 0x00, 0x00, 0x00}},
    {0x501dee, 11, {0xf3, 0x0f, 0x11, 0x74, 0x24, 0x20, 0xe8, 0x47, 0x5f, 0xe7, 0xff}},
    // the body's hole pass 0x501f20: its arguments, the group call
    {0x501f68, 19, {0x4d, 0x8b, 0xf8, 0x4c, 0x89, 0x44, 0x24, 0x60, 0x48, 0x8b, 0xf2, 0x48, 0x89, 0x54, 0x24, 0x58,
                    0x4c, 0x8b, 0xe9}},
    {0x502564, 16, {0x4c, 0x8d, 0x45, 0x98, 0x48, 0x8b, 0x14, 0xca, 0x49, 0x8b, 0xcd, 0xe8, 0xdc, 0xf5, 0xff, 0xff}},
};
// Hole mouths: the face items, the body matrix and offset, the group box (0x501f20 computes the box's world height
// from them). If these differ the mouths are off and the game's box is used.
const Check kMouthChecks[] = {
    {0x50208d, 13, {0x4c, 0x8d, 0x04, 0x49, 0x48, 0x8d, 0x0c, 0x52, 0x43, 0x0f, 0x10, 0x04, 0xc1}},  // 24-byte items
    {0x5022ef, 7, {0x41, 0x8b, 0x85, 0xd8, 0x01, 0x00, 0x00}},
    {0x502333, 11, {0x49, 0x8b, 0x95, 0xc0, 0x06, 0x00, 0x00, 0x48, 0x83, 0xc2, 0x18}},       // body matrix
    {0x50236b, 9, {0xf3, 0x41, 0x0f, 0x10, 0xa5, 0xc8, 0x06, 0x00, 0x00}},                    // body offset
    {0x502386, 5, {0x66, 0x0f, 0x6e, 0x42, 0x24}},                                            // group box
    {0x50239a, 5, {0x66, 0x0f, 0x6e, 0x4a, 0x28}},
    {0x5023da, 5, {0x66, 0x0f, 0x6e, 0x4a, 0x30}},
};
// Door edges: the corners -/+ 0.125 (in world y), the 0.1 floor, and that the two transfer calls get them as bottom
// (xmm2) / top (xmm3). If these differ door_sill is off and doors keep the game's edges.
const Check kDoorEdgeChecks[] = {
    {0x4f124f, 22, {0x45, 0x0f, 0x28, 0xf7, 0xf2, 0x44, 0x0f, 0x5c, 0x35, 0x84, 0xb9, 0x78, 0x00, 0xf2, 0x44, 0x0f,
                    0x58, 0x3d, 0x7b, 0xb9, 0x78, 0x00}},                                      // corner 0 -/+ 0.125
    {0x4f156e, 22, {0x41, 0x0f, 0x28, 0xc6, 0xf2, 0x0f, 0x58, 0x05, 0x3e, 0xb6, 0x78, 0x00, 0x66, 0x44, 0x0f, 0x2f,
                    0xe0, 0x77, 0x04, 0x44, 0x0f, 0x28}},                                      // top >= bottom + 0.1
    {0x4f165a, 5, {0x66, 0x41, 0x0f, 0x5a, 0xfc}},                                             // top -> float
    {0x4f167e, 5, {0xf3, 0x0f, 0x11, 0x7d, 0xa0}},
    {0x4f1691, 5, {0x66, 0x45, 0x0f, 0x5a, 0xfe}},                                             // bottom -> float
    {0x4f19ea, 5, {0xf3, 0x44, 0x0f, 0x10, 0x75}},
    {0x4f1a2d, 4, {0x41, 0x0f, 0x28, 0xde}},                                                   // xmm3 = top
    {0x4f1a3f, 4, {0x41, 0x0f, 0x28, 0xd7}},                                                   // xmm2 = bottom
    {0x4f1a60, 4, {0x41, 0x0f, 0x28, 0xde}},                                                   // gas call: top
    {0x4f1a71, 4, {0x41, 0x0f, 0x28, 0xd7}},                                                   // gas call: bottom
};
struct DoubleCheck { uintptr_t rva; double v; };
const DoubleCheck kDoorEdgeDoubles[] = {{0xc7cbe0, 0.125}, {0xc7cbb8, 0.10000000149011612}};

// pre_space_dlc (0.7.0): the mod moves the water of door and hole liquid calls itself, the way the game's transfer
// applies its amount (0x3765e8..0x376822), and then rebuilds both sides' states with the game's 0x377780 (as 0x3781f5
// does). If these differ the preset falls back to balanced.
constexpr uintptr_t kStateRva = 0x377780;
constexpr uintptr_t kRoomLow = 0x24, kRoomHigh = 0x28;   // compartment: the box's world height range
constexpr uintptr_t kMixA = 0x44, kMixB = 0x48;          // contents: mixed toward the source by moved / dest capacity
constexpr uint32_t kOilMask = (1u << 1) | (1u << 2) | (1u << 5);   // kinds the transfer reports in out3 (0x37805d)
const Check kPreChecks[] = {
    // 0x377780(State*): only rcx, returns at once for the outside (+0 = 0)
    {0x377780, 16, {0x48, 0x83, 0xec, 0x58, 0x4c, 0x8b, 0x19, 0x4c, 0x8b, 0xd1, 0x4d, 0x85, 0xdb, 0x0f, 0x84, 0x31}},
    // level = comp+0x24 + min(1, liquid / cap) x max(0.01, comp+0x28 - comp+0x24)
    {0x3777d2, 6, {0xf3, 0x41, 0x0f, 0x10, 0x43, 0x28}},
    {0x3777f2, 6, {0xf3, 0x41, 0x0f, 0x5c, 0x43, 0x24}},
    {0x377884, 6, {0xf3, 0x41, 0x0f, 0x58, 0x43, 0x24}},
    // destination free space = cap (+8) - total (+0x40), skipped for the outside
    {0x377f57, 21, {0x48, 0x83, 0x3b, 0x00, 0x74, 0x43, 0x48, 0x8b, 0x43, 0x08, 0x0f, 0x57, 0xc9, 0xf3, 0x0f, 0x10,
                    0x40, 0x08, 0xf3, 0x0f, 0x5c}},
    // the per-kind loop: phase table, out3 kinds, the +0x44 / +0x48 mix, the two state rebuilds
    {0x378010, 8, {0x41, 0x8b, 0x8c, 0x96, 0x3c, 0x82, 0x37, 0x00}},
    {0x37805d, 12, {0xa9, 0xfa, 0xff, 0xff, 0xff, 0x75, 0x09, 0x83, 0xfa, 0x06, 0x74, 0x04}},
    {0x37818b, 11, {0xf3, 0x41, 0x0f, 0x10, 0x4a, 0x44, 0xf3, 0x0f, 0x5c, 0x4e, 0x44}},
    {0x3781a7, 5, {0xf3, 0x0f, 0x58, 0x4e, 0x44}},
    {0x3781f5, 10, {0xe8, 0x86, 0xf5, 0xff, 0xff, 0x48, 0x8b, 0xcb, 0xe8, 0x7e}},
    // phase per kind (0x376641 liquid, 0x37663d gas): 0 1 2 L, 3 4 G, 5 6 L, 7 G, 8 9 L, 10 11 12 G = kGasMask
    {0x37823c, 20, {0x21, 0x80, 0x37, 0x00, 0x21, 0x80, 0x37, 0x00, 0x21, 0x80, 0x37, 0x00, 0x1d, 0x80, 0x37, 0x00,
                    0x1d, 0x80, 0x37, 0x00}},
    {0x378250, 20, {0x21, 0x80, 0x37, 0x00, 0x21, 0x80, 0x37, 0x00, 0x1d, 0x80, 0x37, 0x00, 0x21, 0x80, 0x37, 0x00,
                    0x21, 0x80, 0x37, 0x00}},
    {0x378264, 12, {0x1d, 0x80, 0x37, 0x00, 0x1d, 0x80, 0x37, 0x00, 0x1d, 0x80, 0x37, 0x00}},
};
// The 2023 rules (read from the 2023-06-21 exe): a door passes
// w x h x 15.625 / 60 per tick (w x h its whole-voxel size, = the game's area / 0.0078125) times the part of the opening
// under the higher water; a hole passes 0.0003 per face on the giving side per tick, split over the group's other sides.
constexpr float kOldDoorRate = 15.625f / 60.f, kOldFaceRate = 0.0003f;

// End of a body's flooding tick: the vehicle thread waits for the body's door job and then calls 0x4effd0 with
// rcx = body+0x6e0 (10 integer / pointer arguments, none in xmm). If these differ the budgets fall back to a 50 ms
// timer and air_returns runs after the hole pass instead.
const Check kEndChecks[] = {
    {0x5ad651, 8, {0x48, 0x83, 0xbb, 0x58, 0x14, 0x00, 0x00, 0x00}},                          // skipped without a job
    {0x5ad7d3, 19, {0x48, 0x8b, 0x8b, 0x58, 0x14, 0x00, 0x00, 0xe8, 0x01, 0x7c, 0xbd, 0xff, 0x48, 0x8d, 0x8b, 0xe0,
                    0x06, 0x00, 0x00}},                                                        // wait, then rcx = W
    {0x5ad80d, 5, {0xe8, 0xbe, 0x27, 0xf4, 0xff}},                                             // call 0x4effd0
    {0x4efffe, 6, {0x48, 0x8b, 0xf2, 0x48, 0x8b, 0xf9}},
};
// The voxel -> room map, for the leak spray (which side of a face the room is): eight octrees, one per sign octant,
// 256 voxels wide, root slots at body+0xf48 (the sub-object at body+0x6e0, +0x868). A node is 8 child pointers (+8 for
// the upper half in x, +0x10 in y, +0x20 in z); at size 1 it holds a pointer to the room's index.
constexpr uintptr_t kBodyVoxelRoots = 0x6e0 + 0x868;
constexpr int kTreeSize = 256;
const Check kMapChecks[] = {
    {0x4f37a4, 8, {0xc7, 0x44, 0x24, 0x20, 0x00, 0x01, 0x00, 0x00}},                          // tree size 256
    {0x4f37f1, 16, {0x48, 0x8d, 0x8b, 0x60, 0x08, 0x00, 0x00, 0x89, 0x54, 0x24, 0x38, 0x48, 0x8d, 0x54, 0x24, 0x40}},
    {0x4f3812, 8, {0x8b, 0x00, 0x3b, 0x83, 0x58, 0x08, 0x00, 0x00}},                          // leaf -> room index
    {0x944bed, 9, {0x4d, 0x8b, 0x20, 0x4c, 0x8b, 0xea, 0x4d, 0x85, 0xe4}},                    // the tree walk
    {0x944c73, 5, {0xb8, 0x20, 0x00, 0x00, 0x00}},
};
// Leak spray: the game's own particle code. The door effects
// make their spray the same way at 0x4fe400..0x4fe5c6. If these differ only the spray is off.
constexpr uintptr_t kEmitCreateRva = 0x36bc40, kEmitSpawnRva = 0x369140, kEmitReleaseRva = 0x932300;
constexpr uintptr_t kMgrTickRva = 0x36bf10, kMgrSkip = 0x1238, kEmitCount = 0x48;
constexpr int kDoorSpray = 0x11;
const Check kSprayChecks[] = {
    {0x36bc57, 9, {0x49, 0x63, 0xf0, 0x4c, 0x8b, 0xf2, 0x48, 0x8b, 0xf9}},                    // create: its arguments
    {0x36bc66, 7, {0x48, 0x81, 0xc1, 0x78, 0x11, 0x00, 0x00}},                                // create: emitter ring
    {0x36bce7, 4, {0x48, 0x6b, 0xce, 0x68}},                                                  // create: definition
    {0x369172, 13, {0x48, 0x8b, 0x02, 0x44, 0x0f, 0x29, 0x54, 0x24, 0x70, 0x48, 0x89, 0x41, 0x60}},  // spawn: position
    {0x369266, 8, {0x48, 0x8b, 0xb4, 0x24, 0x38, 0x01, 0x00, 0x00}},                          // spawn: stack arguments
    {0x36bf2e, 7, {0x44, 0x39, 0xb1, 0x88, 0x11, 0x00, 0x00}},                                // manager tick: ring
    {0x36bf63, 4, {0x83, 0x79, 0x48, 0x00}},                                                  // manager tick: empty ones
    {0x93231f, 3, {0xff, 0x48, 0x08}},                                                        // release
    {0x932357, 5, {0xba, 0x90, 0x00, 0x00, 0x00}},                                            // release: emitter size
    {0x4ffef0, 8, {0x41, 0x80, 0xbf, 0x38, 0x12, 0x00, 0x00, 0x00}},                          // the skip flag
    {0x4ffe63, 6, {0x41, 0xb8, 0x11, 0x00, 0x00, 0x00}},                                      // door spray's type
};
// Constants of the game's flow (0x375f70), room state (0x377780) and opening areas, by address.
struct FloatCheck { uintptr_t rva; float v; };
const FloatCheck kFloats[] = {{0xc7c3bc, 0.0078125f}, {0xc7c328, 0.00025f},  {0xc7d208, 8.54f},
                              {0xc7d2a8, 16.666666f}, {0xc7c4ac, 0.0289726257f}, {0xc7d1e0, 8.f},
                              {0xc7c508, 0.05f},    {0xc7c810, 0.5f},       {0xc7d360, 60.f},
                              {0xc7c6fc, 0.25f}};

using MoveFn = void(__fastcall*)(State* a, State* b, float bottom, float top, float area, int liquid, float* moved,
                                 float* out2, float* out3);
using BandFn = void(__fastcall*)(State* a, State* b, float lo, float hi, float area_per_m, int liquid, float* acc);
using GroupFn = void(__fastcall*)(void* body, void* group, void* outside, float bottom, float top, void* pos, void* a7,
                                  uint32_t a8);
using BodyFn = void(__fastcall*)(void*, void*, void*, void*, void*, uint32_t);
using EndFn = void(__fastcall*)(void*, void*, void*, void*, void*, void*, void*, void*, void*, void*);
// handle = pointer to {emitter*, int references}; create zeroes *handle and then takes a reference for it.
using EmitCreateFn = void*(__fastcall*)(void* mgr, uintptr_t* handle, int type);
using EmitReleaseFn = void(__fastcall*)(uintptr_t* handle);
using EmitSpawnFn = void(__fastcall*)(void* emitter, const double* pos, const float* vel, const float* box,
                                      const float* vel_scale, const float* axis, const float* side_a,
                                      const float* side_b, float size_a, float size_b);
using MgrTickFn = void(__fastcall*)(void* mgr, void* a2);
using StateFn = void(__fastcall*)(State* s);
StateFn g_state = nullptr;
MoveFn g_move = nullptr;
BandFn g_band = nullptr;
GroupFn g_group = nullptr;
BodyFn g_body = nullptr;
EndFn g_end = nullptr;
EmitCreateFn g_emit_create = nullptr;
EmitReleaseFn g_emit_release = nullptr;
EmitSpawnFn g_emit_spawn = nullptr;
MgrTickFn g_mgr_tick = nullptr;
uintptr_t g_base = 0;
// Running in the dedicated server (server64.exe): no leak spray.
bool g_server = false;
// The running build's rva / address for a 0x6b21ad68 rva; 0 when game_addrs.h didn't find it.
uintptr_t rva_here(uintptr_t rva) { return addr_find::here(uint32_t(rva)); }
uintptr_t live(uintptr_t rva) { return addr_find::live(uint32_t(rva)); }
// hook_address() at the running build's address of rva; false when it wasn't found.
bool hook_rva(uintptr_t rva, void* detour, void** original) {
    const uintptr_t at = live(rva);
    return at && hook_address(at, detour, original);
}
uintptr_t g_ret_door_liquid = kRetDoorLiquid, g_ret_door_gas = kRetDoorGas, g_ret_hole_liquid = kRetHoleLiquid,
          g_ret_hole_gas = kRetHoleGas;
std::atomic<bool> g_ready{false};

// Settings.
const char* g_preset = "balanced";
bool g_vanilla = false;      // preset vanilla: the game's speeds, the mod only adds its extras
bool g_pre = false;          // preset pre_space_dlc: the 2023 rules replace the game's liquid transfer
bool g_air_setting = true;   // air_returns as set (pre_space_dlc switches it off)
float g_speed = 1.f;         // doors, in 0.5.0's units (1 = the tested rate)
float g_hole_speed = 0.05f;  // hull holes, in 0.5.0's units (1 = true to life)
float g_min_fill_s = 5.f;    // 0 = no limit
bool g_debug = false;
bool g_doors = true, g_holes = true;
bool g_door_sill = true;     // 0.3.0's door edges and 5 cm rule (checks passed and door_sill=1)
std::atomic<bool> g_air_back{true};
std::atomic<bool> g_mouths{false};  // checks passed and the group hook is in
bool g_end_hook = false;            // 0x4effd0 hooked: budgets restart per tick, air_returns runs there
bool g_map = false;          // the voxel -> room map checks passed (needed by the spray)
std::atomic<bool> g_spray{false};
std::atomic<bool> g_dry{false};     // dry_decks: checks passed, the end hook and the room map are in

std::atomic<bool> g_status_set{false};
std::atomic<uint32_t> g_faults{0}, g_spray_faults{0}, g_mouth_faults{0}, g_air_faults{0}, g_jets_made{0}, g_jets_lost{0};
std::atomic<uint32_t> g_dry_faults{0};
std::atomic<uint64_t> g_known_total{0}, g_other_total{0};  // door + hole calls / other calls, since start

struct Ring { uintptr_t items; uint32_t cap, head, count; };
bool read_ring(uintptr_t at, Ring& r, uint32_t max_count) {
    r.items = *reinterpret_cast<const uintptr_t*>(at);
    r.cap = *reinterpret_cast<const uint32_t*>(at + 8);
    r.head = *reinterpret_cast<const uint32_t*>(at + 0xc);
    r.count = *reinterpret_cast<const uint32_t*>(at + 0x10);
    return r.items && r.cap && r.count && r.count <= r.cap && r.count <= max_count;
}
uintptr_t ring_at(const Ring& r, uint32_t i) {
    return reinterpret_cast<const uintptr_t*>(r.items)[(r.head + i) % r.cap];
}

// Exception filter for every guard: a stale pointer can land on another thread's stack guard page. Touching it
// clears the guard, and that thread would later die instead of growing its stack, so the guard is put back first.
// A stack guard page is a read/write page, so only PAGE_READWRITE pages are re-armed, always as exactly
// PAGE_READWRITE | PAGE_GUARD.
int seh_filter(const EXCEPTION_POINTERS* ep) {
    const EXCEPTION_RECORD* r = ep ? ep->ExceptionRecord : nullptr;
    if (r && r->ExceptionCode == STATUS_GUARD_PAGE_VIOLATION && r->NumberParameters >= 2) {
        void* at = reinterpret_cast<void*>(r->ExceptionInformation[1]);
        MEMORY_BASIC_INFORMATION mi;
        DWORD old;
        if (VirtualQuery(at, &mi, sizeof mi) && !(mi.Protect & PAGE_GUARD) && (mi.Protect & 0xff) == PAGE_READWRITE)
            VirtualProtect(at, 1, PAGE_READWRITE | PAGE_GUARD, &old);
    }
    return EXCEPTION_EXECUTE_HANDLER;
}
#define GUARDED __except (seh_filter(GetExceptionInformation()))

struct Fluid { float* amount; float cap, liquid, gas; bool ok; };
Fluid read_fluid(uintptr_t contents) {
    Fluid f{};
    f.amount = reinterpret_cast<float*>(contents + kAmounts);
    f.cap = *reinterpret_cast<const float*>(contents + kCap);
    f.ok = f.cap > 1.f && f.cap < 1e9f;
    for (int t = 0; t < kTypes && f.ok; ++t) {
        const float a = f.amount[t];
        if (!(a >= 0.f) || !(a < 1e9f)) f.ok = false;
        else if ((kGasMask >> t) & 1) f.gas += a;
        else f.liquid += a;
    }
    return f;
}
// The game's gas pressure of a room (0x377780): 60 x gas / max(free, cushion), cushion = min(0.5 cap, max(8, 0.05 cap)).
float gas_volume(const Fluid& f) {
    const float cushion = fminf(0.5f * f.cap, fmaxf(8.f, 0.05f * f.cap));
    return fmaxf(f.cap - f.liquid, cushion);
}

// ---- debug numbers, logged every 5 s ----
struct Stats {
    std::atomic<uint64_t> door_calls{0}, hole_calls{0}, other_calls{0};
    std::atomic<uint64_t> door_in_mL{0}, hole_in_mL{0};      // liquid from the sea into a room, x1000
    std::atomic<uint64_t> clamps{0}, clamp_zero{0};
    std::atomic<uint64_t> narrowed{0}, kept_dry{0}, no_mouth{0};
    std::atomic<uint64_t> marks{0}, air_mL{0};
    std::atomic<uint64_t> tick_resets{0}, timer_resets{0};
    std::atomic<uint64_t> door_narrowed{0}, door_short{0}, door_sill_dry{0}, door_blocked{0}, door_over{0};
    std::atomic<uint64_t> deck_dry{0}, deck_wet{0}, deck_open{0}, deck_unknown{0};
    std::atomic<uint64_t> floods{0}, flood_cells{0}, grids{0};
    std::atomic<uint32_t> door_scale_bits{0}, hole_scale_bits{0};
    // pre_space_dlc: calls that moved water, water out to the sea and room to room (in from the sea is door_in_mL /
    // hole_in_mL), air taken out as water came in and given back as it left
    std::atomic<uint64_t> pre_door_moves{0}, pre_hole_moves{0}, pre_door_out_mL{0}, pre_hole_out_mL{0};
    std::atomic<uint64_t> pre_door_rr_mL{0}, pre_hole_rr_mL{0}, pre_air_out_mL{0}, pre_air_in_mL{0};
    std::atomic<uint64_t> pre_skipped{0};   // liquid calls skipped because the room read back nonsense or faulted
};
Stats g_stats;
std::atomic<uint64_t> g_next_log{0};
uint32_t fbits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
float bitsf(uint32_t u) { float f; memcpy(&f, &u, 4); return f; }
void add_mL(std::atomic<uint64_t>& to, float v) {
    if (v > 0.f && v < 1e9f) to.fetch_add(uint64_t(double(v) * 1000.0), std::memory_order_relaxed);
}
// One example line of a kind at most every 5 s (debug only).
std::atomic<uint64_t> g_next_mouth_line{0}, g_next_clamp_line{0}, g_next_door_line{0};
bool line_due(std::atomic<uint64_t>& next_at) {
    if (!g_debug) return false;
    const uint64_t now = GetTickCount64();
    uint64_t next = next_at.load(std::memory_order_relaxed);
    return now >= next && next_at.compare_exchange_strong(next, now + 5000);
}
void maybe_log() {
    if (!g_debug) return;
    const uint64_t now = GetTickCount64();
    uint64_t next = g_next_log.load(std::memory_order_relaxed);
    if (now < next || !g_next_log.compare_exchange_strong(next, now + 5000)) return;
    Stats& s = g_stats;
    const uint64_t dc = s.door_calls.exchange(0), hc = s.hole_calls.exchange(0), oc = s.other_calls.exchange(0);
    if (!dc && !hc && !oc) return;
    char head[512];
    if (g_pre)
        snprintf(head, sizeof head,
                 "pre_space_dlc: doors %llu calls, %llu moved water: %.1f in from the sea, %.1f out to the sea, %.1f "
                 "room to room | holes %llu calls, %llu moved water: %.1f in from the sea, %.1f out to the sea, %.1f "
                 "room to room | air: %.2f taken out as water came in, %.2f given back as it left | %llu skipped (bad read)",
                 (unsigned long long)dc, (unsigned long long)s.pre_door_moves.exchange(0),
                 double(s.door_in_mL.exchange(0)) / 1000.0, double(s.pre_door_out_mL.exchange(0)) / 1000.0,
                 double(s.pre_door_rr_mL.exchange(0)) / 1000.0, (unsigned long long)hc,
                 (unsigned long long)s.pre_hole_moves.exchange(0), double(s.hole_in_mL.exchange(0)) / 1000.0,
                 double(s.pre_hole_out_mL.exchange(0)) / 1000.0, double(s.pre_hole_rr_mL.exchange(0)) / 1000.0,
                 double(s.pre_air_out_mL.exchange(0)) / 1000.0, double(s.pre_air_in_mL.exchange(0)) / 1000.0,
                 (unsigned long long)s.pre_skipped.exchange(0));
    else
        snprintf(head, sizeof head, "doors %llu calls x%.3f, %.1f in from the sea | holes %llu calls x%.4f, %.1f in from the sea",
                 (unsigned long long)dc, double(bitsf(s.door_scale_bits.load())), double(s.door_in_mL.exchange(0)) / 1000.0,
                 (unsigned long long)hc, double(bitsf(s.hole_scale_bits.load())), double(s.hole_in_mL.exchange(0)) / 1000.0);
    swlog("5s: %s | other %llu (passed through) | "
          "fill cap hit %llu (%llu to zero) | mouths: %llu pairs narrowed, %llu kept the sea out, %llu sides without "
          "faces | sea doors: %llu calls, %llu partly flat (sill eased toward the game's edges), %llu with the sea between "
          "the game's bottom and the sill, %llu blocked by the 5 cm rule, %llu with the sea over the sill | dry decks: "
          "%llu calls kept out by the rim, %llu with the sea over the rim, %llu at doors open to the sea, %llu "
          "without a usable rim; %llu floods (%llu cells), %llu grids built | air: %llu rooms marked, %.2f added | budgets "
          "restarted: %llu per tick, %llu by timer",
          head, (unsigned long long)oc, (unsigned long long)s.clamps.exchange(0), (unsigned long long)s.clamp_zero.exchange(0),
          (unsigned long long)s.narrowed.exchange(0), (unsigned long long)s.kept_dry.exchange(0),
          (unsigned long long)s.no_mouth.exchange(0), (unsigned long long)s.door_narrowed.exchange(0),
          (unsigned long long)s.door_short.exchange(0), (unsigned long long)s.door_sill_dry.exchange(0),
          (unsigned long long)s.door_blocked.exchange(0), (unsigned long long)s.door_over.exchange(0),
          (unsigned long long)s.deck_dry.exchange(0), (unsigned long long)s.deck_wet.exchange(0),
          (unsigned long long)s.deck_open.exchange(0), (unsigned long long)s.deck_unknown.exchange(0),
          (unsigned long long)s.floods.exchange(0), (unsigned long long)s.flood_cells.exchange(0),
          (unsigned long long)s.grids.exchange(0),
          (unsigned long long)s.marks.exchange(0),
          double(s.air_mL.exchange(0)) / 1000.0, (unsigned long long)s.tick_resets.exchange(0),
          (unsigned long long)s.timer_resets.exchange(0));
}

// ---- hole groups: where the cavity meets each side ----
constexpr int kMaxSides = 64;
struct Mouth {
    uintptr_t comp = 0;     // 0 = outside
    uintptr_t side = 0;     // the side (its face ring), for the spray
    uint32_t index = 0;     // compartment index
    uint32_t faces = 0;     // face count of the side (all sides on this room / the outside together)
    float lo = 0.f, hi = 0.f;
    bool known = false;     // lo / hi come from the side's faces
};
struct HoleCtx {
    uintptr_t body = 0;
    const double* m = nullptr;   // body matrix
    const float* off = nullptr;  // body voxel offset
    float cap_m2 = kMaxOldHoleArea;  // 0.5.0's area cap for this group, in its 0.0625-per-face m2
    int n = 0;
    Mouth s[kMaxSides];
};
thread_local HoleCtx* t_hole = nullptr;

const Mouth* mouth_of(const HoleCtx& h, uintptr_t comp) {
    for (int i = 0; i < h.n; ++i)
        if (h.s[i].comp == comp) return &h.s[i];
    return nullptr;
}

// Lowest and highest world height of a side's faces (0.5.0's mouths). Faces are 24-byte items pointing at a voxel
// record with its voxel x, y, z at +8; a record outside the group box (plus 2 voxels) means the layout isn't what we
// think, and the side keeps the game's box.
void side_mouth(uintptr_t side, const int32_t* lo, const int32_t* hi, const double* m, const float* off, float bottom,
                float top, Mouth& out) {
    out.lo = bottom, out.hi = top, out.known = false;
    Ring items;
    if (!read_ring(side, items, 200000)) return;
    double fl = 1e300, fh = -1e300;
    const uint32_t step = items.count > 1024 ? items.count / 1024 : 1;
    for (uint32_t k = 0; k < items.count; k += step) {
        const uintptr_t rec = *reinterpret_cast<const uintptr_t*>(items.items + 24ull * ((items.head + k) % items.cap));
        if (!rec) continue;
        const int32_t* v = reinterpret_cast<const int32_t*>(rec + 8);
        bool inside = true;
        for (int a = 0; a < 3; ++a) inside = inside && v[a] >= lo[a] - 2 && v[a] <= hi[a] + 2;
        if (!inside) continue;
        const double x = double(float(v[0]) * kVoxel - off[0]), y = double(float(v[1]) * kVoxel - off[1]),
                     z = double(float(v[2]) * kVoxel - off[2]);
        const double wy = m[1] * x + m[5] * y + m[9] * z + m[13];
        if (wy < fl) fl = wy;
        if (wy > fh) fh = wy;
    }
    if (!(fh >= fl)) return;
    out.lo = fmaxf(bottom, float(fl) - 0.125f);
    out.hi = fminf(top, float(fh) + 0.125f);
    if (out.hi < out.lo) out.hi = out.lo;
    out.known = true;
}

bool hole_context(uintptr_t body, uintptr_t group, float bottom, float top, HoleCtx& h) {
    h.body = body, h.n = 0;
    if (!(top > bottom) || !(top - bottom < 1000.f)) return false;
    Ring sides, comps;
    if (!read_ring(group, sides, 4096)) return false;
    const bool rooms = read_ring(body + kBodyComps, comps, 65536);
    const uint32_t room_count = rooms ? comps.count : 0;
    const uintptr_t shape = *reinterpret_cast<const uintptr_t*>(body + kBodyShape);
    if (!shape) return false;
    h.m = reinterpret_cast<const double*>(shape + kShapeMatrix);
    h.off = reinterpret_cast<const float*>(body + kBodyOffset);
    const int32_t* lo = reinterpret_cast<const int32_t*>(group + kGroupMin);
    const int32_t* hi = reinterpret_cast<const int32_t*>(group + kGroupMax);
    float dims[3];
    for (int k = 0; k < 3; ++k) {
        if (hi[k] < lo[k] || hi[k] - lo[k] > 4000) return false;
        dims[k] = fmaxf(float(hi[k] - lo[k]) * kVoxel, kVoxel);
    }
    for (int a = 0; a < 2; ++a)
        for (int b = 0; b < 2 - a; ++b)
            if (dims[b] > dims[b + 1]) { const float t = dims[b]; dims[b] = dims[b + 1]; dims[b + 1] = t; }
    h.cap_m2 = fminf(kMaxOldHoleArea, dims[1] * dims[2]);
    for (uint32_t i = 0; i < sides.count; ++i) {
        if (h.n >= kMaxSides) {  // the rest keep the game's box
            g_stats.no_mouth.fetch_add(sides.count - i, std::memory_order_relaxed);
            break;
        }
        const uintptr_t side = ring_at(sides, i);
        if (!side) continue;
        const uint32_t index = *reinterpret_cast<const uint32_t*>(side + kSideComp);
        const uintptr_t comp = index < room_count ? ring_at(comps, index) : 0;
        Mouth mo;
        mo.comp = comp, mo.side = side, mo.index = index;
        mo.faces = *reinterpret_cast<const uint32_t*>(side + kSideFaces);
        if (mo.faces > 200000) mo.faces = 0;
        side_mouth(side, lo, hi, h.m, h.off, bottom, top, mo);
        if (!mo.known) g_stats.no_mouth.fetch_add(1, std::memory_order_relaxed);
        // Two sides on one room (or two outside sides): one mouth spanning both.
        Mouth* same = nullptr;
        for (int k = 0; k < h.n; ++k) if (h.s[k].comp == comp) same = &h.s[k];
        if (same) {
            same->faces += mo.faces;
            if (same->known && mo.known) same->lo = fminf(same->lo, mo.lo), same->hi = fmaxf(same->hi, mo.hi);
            else same->known = false, same->lo = bottom, same->hi = top;
            continue;
        }
        h.s[h.n++] = mo;
    }
    return h.n >= 2;
}

// ---- min_fill_seconds: liquid into each room per tick ----
// A room's budget starts over at the end of its body's flooding tick (end_detour, once both the door job and the hole
// pass are done). The door job and the hole pass run at the same time on different threads, so a transfer reserves
// what it may move before the game's call and gives back what it didn't use after it: two threads can't spend the
// same allowance. A budget also starts over after 50 ms (no end hook, a body the game skips there, a slow tick).
struct Budget { float used; int64_t since; };
std::mutex g_budget_lock;
std::unordered_map<uintptr_t, Budget> g_budget;  // by compartment
int64_t g_qpf = 1;
int64_t qpc() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }

// Reserve up to `want` of what the room may still take this tick; returns the reserved amount, `left` gets what was
// left before it.
float budget_reserve(uintptr_t comp, float cap, float want, float& left) {
    const int64_t now = qpc();
    std::lock_guard<std::mutex> lock(g_budget_lock);
    if (g_budget.size() > 8192)  // rooms of bodies that are gone
        for (auto it = g_budget.begin(); it != g_budget.end();)
            it = now - it->second.since > g_qpf ? g_budget.erase(it) : ++it;
    auto ins = g_budget.try_emplace(comp, Budget{0.f, now});
    Budget& b = ins.first->second;
    if (!ins.second && now - b.since > g_qpf / 20) {
        b.used = 0.f, b.since = now;
        g_stats.timer_resets.fetch_add(1, std::memory_order_relaxed);
    }
    left = cap / (60.f * g_min_fill_s) - b.used;
    const float got = want < left ? want : left > 0.f ? left : 0.f;
    b.used += got;
    return got;
}
// After the call: `moved` came in (or more than reserved, from an opening that isn't clamped: doors=0 / hull_holes=0).
void budget_settle(uintptr_t comp, float reserved, float moved) {
    if (moved == reserved) return;
    std::lock_guard<std::mutex> lock(g_budget_lock);
    auto it = g_budget.find(comp);
    if (it != g_budget.end()) it->second.used += moved - reserved;
    else if (moved > 0.f) g_budget.emplace(comp, Budget{moved, qpc()});
}
// End of a body's tick: its rooms start over.
void budget_restart(const std::vector<uintptr_t>& rooms) {
    std::lock_guard<std::mutex> lock(g_budget_lock);
    for (uintptr_t comp : rooms)
        if (comp && g_budget.erase(comp)) g_stats.tick_resets.fetch_add(1, std::memory_order_relaxed);
}

// ---- air_returns ----
// A room that let air out through an opening in the same tick water came in through it counts as vented: while it
// holds water and its gas pressure is under the outside air pressure at that opening (1 atm through a room-to-room
// opening), someone is pumping it out, and it is topped up with air to that pressure. Once dry and back at that
// pressure it is forgotten. Rooms never flooded are left alone (one pumped empty of air on purpose, one open to space).
// Forgotten on reload. A mark is refreshed every tick while its body is alive; one not seen for 2 s belongs to a room
// that is gone, and is dropped even if a new room lands on the same address.
struct Mark { float cap, target; uint64_t seen; uint32_t given; };
std::mutex g_mark_lock;
std::unordered_map<uintptr_t, Mark> g_marks;  // by compartment
std::atomic<uint32_t> g_mark_count{0};
constexpr uint64_t kMarkStaleMs = 2000;
constexpr int kMaxAirRooms = 256;   // per body per tick

void mark_vented(uintptr_t comp, float target) {
    const Fluid f = read_fluid(comp + kCompContents);
    if (!f.ok || !(f.liquid > 1.f) || !(f.liquid > 0.005f * f.cap)) return;
    std::lock_guard<std::mutex> lock(g_mark_lock);
    const uint64_t now = GetTickCount64();
    if (g_marks.size() > 4096)
        for (auto it = g_marks.begin(); it != g_marks.end();) it = now - it->second.seen > 60000 ? g_marks.erase(it) : ++it;
    auto it = g_marks.find(comp);
    if (it != g_marks.end() && now - it->second.seen <= kMarkStaleMs) {
        it->second.cap = f.cap, it->second.seen = now;
        if (target > it->second.target) it->second.target = target;  // the highest of its openings
        return;
    }
    g_marks[comp] = Mark{f.cap, target, now, 0};
    g_mark_count.store(uint32_t(g_marks.size()));
    g_stats.marks.fetch_add(1, std::memory_order_relaxed);
}

// The body's rooms (game memory, read before any lock is taken).
bool read_rooms(uintptr_t body, std::vector<uintptr_t>& rooms) {
    rooms.clear();
    Ring comps;
    if (!read_ring(body + kBodyComps, comps, 65536)) return false;
    rooms.resize(comps.count);
    for (uint32_t i = 0; i < comps.count; ++i) rooms[i] = ring_at(comps, i);
    return true;
}

void air_back(const std::vector<uintptr_t>& rooms) {
    if (!g_mark_count.load(std::memory_order_relaxed)) return;
    struct Hit { uintptr_t comp; Mark m; };
    Hit hits[kMaxAirRooms];
    int n = 0;
    {
        std::lock_guard<std::mutex> lock(g_mark_lock);
        const uint64_t now = GetTickCount64();
        for (size_t i = 0; i < rooms.size() && n < kMaxAirRooms; ++i) {
            const uintptr_t comp = rooms[i];
            auto it = comp ? g_marks.find(comp) : g_marks.end();
            if (it == g_marks.end()) continue;
            if (now - it->second.seen > kMarkStaleMs) { g_marks.erase(it); continue; }  // an earlier room's mark
            it->second.seen = now;
            hits[n++] = Hit{comp, it->second};
        }
    }
    for (int i = 0; i < n; ++i) {
        Hit& h = hits[i];
        const uintptr_t contents = h.comp + kCompContents;
        Fluid f = read_fluid(contents);
        if (!f.ok || f.cap != h.m.cap) { h.m.cap = 0.f; continue; }  // not the room we marked any more
        const float target = h.m.target;
        const float vol = gas_volume(f), p = 60.f * f.gas / vol;
        if (f.liquid < 1.f && p >= target - 0.001f) { h.m.cap = 0.f; continue; }  // dry and back at pressure: done
        if (!(p < target)) continue;
        float add = (target - p) * vol / 60.f;
        const float lacks = f.cap * target / 60.f - f.gas;  // never past a dry room's fill of air at that pressure
        if (add > lacks) add = lacks;
        if (!(add > 1e-5f)) continue;
        f.amount[kAir] += add;
        float sum = 0.f;
        for (int t = 0; t < kTypes; ++t) sum += f.amount[t];
        *reinterpret_cast<float*>(contents + kTotal) = sum;
        add_mL(g_stats.air_mL, add);
        if (g_debug && (h.m.given < 3 || h.m.given % 600 == 0))
            swlog("air back: room cap %.0f liquid %.0f at %.3f atm (to %.3f) gets %.3f gas", f.cap, f.liquid, p, target,
                  add);
        ++h.m.given;
    }
    std::lock_guard<std::mutex> lock(g_mark_lock);
    for (int i = 0; i < n; ++i) {
        auto it = g_marks.find(hits[i].comp);
        if (it == g_marks.end()) continue;
        if (hits[i].m.cap == 0.f) g_marks.erase(it);
        else it->second.given = hits[i].m.given;
    }
    g_mark_count.store(uint32_t(g_marks.size()));
}

// ---- leak spray ----
// The game's sparse voxel trees (walk 0x943080): eight roots, one per sign octant (x >= 0 | y >= 0 << 1 | z >= 0
// << 2), `size` voxels wide. A node is 8 child pointers (+8 for the upper half in x, +0x10 in y, +0x20 in z); at size
// 1 its first qword is the leaf's data pointer. Returns that pointer, or 0.
uintptr_t tree_leaf(uintptr_t roots, int size, int x, int y, int z) {
    if (x < -size || y < -size || z < -size || x >= size || y >= size || z >= size) return 0;
    const int o = (x >= 0 ? 1 : 0) | (y >= 0 ? 2 : 0) | (z >= 0 ? 4 : 0);
    int rx = x >= 0 ? x : x + size, ry = y >= 0 ? y : y + size, rz = z >= 0 ? z : z + size;
    uintptr_t slot = roots + 8 * o;
    for (int s = size;; s /= 2) {
        const uintptr_t node = *reinterpret_cast<const uintptr_t*>(slot);
        if (!node) return 0;
        if (s == 1) return *reinterpret_cast<const uintptr_t*>(node);
        const int half = s / 2;
        slot = node + (rx >= half ? 8 : 0) + (ry >= half ? 0x10 : 0) + (rz >= half ? 0x20 : 0);
        if (rx >= half) rx -= half;
        if (ry >= half) ry -= half;
        if (rz >= half) rz -= half;
    }
}
// Which room the body's voxel -> room map has at a voxel, or -1.
int64_t room_at(uintptr_t body, int x, int y, int z) {
    const uintptr_t leaf = tree_leaf(body + kBodyVoxelRoots, kTreeSize, x, y, z);
    return leaf ? int64_t(*reinterpret_cast<const uint32_t*>(leaf)) : -1;
}

// One particle of spray to make: where, which way, how hard. The transfer runs on worker threads and the game's
// particle code has no locks, so the workers only queue these; they are made on the thread that runs the particle
// manager (mgr_tick_detour).
struct Jet { double pos[3]; float dir[3], side_a[3], side_b[3]; float speed, size; };
std::mutex g_jet_lock;
std::vector<Jet> g_jets;
constexpr size_t kMaxJets = 400;     // per tick, over all vehicles

uint32_t rnd() {
    thread_local uint32_t s = 0x9e3779b9u ^ GetCurrentThreadId();
    s ^= s << 13, s ^= s >> 17, s ^= s << 5;
    return s;
}

// Particles per room this tick, over all its holes (many hits on one patch of hull are many holes). Cleared per body
// in body_detour.
thread_local std::vector<std::pair<uintptr_t, int>> t_sprayed;

// Water is coming into room `room` through the hole whose faces on that room's side are listed in `side`: queue spray
// at some of those faces, pointing into the room. `water` is the sea level at the hole, `area` the hole in m2 (0.0625
// per face). `inside` is the water level in the room: below it the water comes in under water and nothing shows.
void spray_hole(uintptr_t body, uintptr_t side, uint32_t room, float water, float inside, const double* m,
                const float* off, float area, int& sprayed) {
    Ring items;
    if (!read_ring(side, items, 200000)) return;
    float rate = 0.5f + 4.f * area;                        // particles per tick: a one-block hole 0.75, a big one 6
    if (rate > 6.f) rate = 6.f;
    int want = int(rate);
    if (float(rnd() & 0xffff) / 65536.f < rate - float(want)) ++want;
    if (want > 6 - sprayed) want = 6 - sprayed;
    if (want <= 0) return;
    Jet made[6];
    int n = 0;
    for (int tries = want * 4; tries > 0 && n < want; --tries) {
        const uintptr_t item = items.items + 24ull * ((items.head + rnd() % items.count) % items.cap);
        const uintptr_t rec = *reinterpret_cast<const uintptr_t*>(item);
        if (!rec) continue;
        // item+8 (face normal) and rec+8 (voxel x,y,z): live reads from build 0x6b0b0b98; on 0x6b17ced0 the mouths'
        // box test is the only check of rec+8, and a normal that isn't one of the six directions is skipped.
        const int32_t* nv = reinterpret_cast<const int32_t*>(item + 8);
        const int32_t* v = reinterpret_cast<const int32_t*>(rec + 8);
        int axis = -1;
        if (nv[0] * nv[0] + nv[1] * nv[1] + nv[2] * nv[2] != 1) continue;
        for (int a = 0; a < 3; ++a) if (nv[a]) axis = a;
        // Which way is the room from this face? The map says where the room's voxels are.
        float face = 0.f;   // the face's centre, in voxels along the normal from the record's voxel
        int into = 0;       // the room is this way along the normal
        if (room_at(body, v[0] + nv[0], v[1] + nv[1], v[2] + nv[2]) == int64_t(room)) face = 0.5f, into = 1;
        else if (room_at(body, v[0] - nv[0], v[1] - nv[1], v[2] - nv[2]) == int64_t(room)) face = -0.5f, into = -1;
        else if (room_at(body, v[0], v[1], v[2]) == int64_t(room)) face = 0.5f, into = -1;
        else { g_jets_lost.fetch_add(1, std::memory_order_relaxed); continue; }
        double local[3];
        for (int a = 0; a < 3; ++a) {
            float at = float(v[a]) + (a == axis ? face * float(nv[a]) : (float(rnd() & 0xff) / 255.f - 0.5f) * 0.8f);
            local[a] = double(at * kVoxel - off[a]);
        }
        Jet& j = made[n];
        for (int r = 0; r < 3; ++r)
            j.pos[r] = m[r] * local[0] + m[4 + r] * local[1] + m[8 + r] * local[2] + m[12 + r];
        const float depth = water - float(j.pos[1]);
        if (!(depth > 0.f)) continue;                      // this face is above the water outside: nothing comes in here
        if (float(j.pos[1]) < inside) continue;            // under the room's own water
        const int a1 = (axis + 1) % 3, a2 = (axis + 2) % 3;
        const float sign = float(into * nv[axis]);
        for (int r = 0; r < 3; ++r) {
            j.dir[r] = float(m[4 * axis + r]) * sign;
            j.side_a[r] = float(m[4 * a1 + r]);
            j.side_b[r] = float(m[4 * a2 + r]);
        }
        const float speed = sqrtf(2.f * 9.81f * (depth < 3.f ? depth : 3.f)) * 0.5f;   // m/s, on top of the spray's own
        j.speed = speed < 0.3f ? 0.3f : speed;
        const float size = 0.15f + 0.1f * depth;
        j.size = size > 0.5f ? 0.5f : size;
        ++n;
    }
    if (!n) return;
    sprayed += n;
    std::lock_guard<std::mutex> lock(g_jet_lock);
    for (int i = 0; i < n && g_jets.size() < kMaxJets; ++i) g_jets.push_back(made[i]);
}

// On the particle manager's thread, before the manager updates its emitters: make the queued spray.
uintptr_t g_emit_handle = 0;   // our emitter; only touched on that thread
void* g_emit_mgr = nullptr;
std::vector<Jet> g_jets_now;    // that thread's own list

void make_jets(void* mgr) {
    g_jets_now.clear();
    {
        std::lock_guard<std::mutex> lock(g_jet_lock);
        g_jets_now.swap(g_jets);
    }
    if (g_jets_now.empty()) return;
    if (*reinterpret_cast<const uint8_t*>(reinterpret_cast<uintptr_t>(mgr) + kMgrSkip)) return;  // the game skips too
    if (g_emit_mgr != mgr) {
        // Another world's manager: these were queued in the world that is gone. Releasing only touches the emitter.
        if (g_emit_handle) g_emit_release(&g_emit_handle);
        g_emit_handle = 0, g_emit_mgr = mgr;
        return;
    }
    uintptr_t emitter = g_emit_handle ? *reinterpret_cast<const uintptr_t*>(g_emit_handle) : 0;
    // The handle counts its holders: 2 = the manager's list and us. Under 2 the manager no longer has the emitter (it
    // drops one with no particles left, and a manager that is destroyed drops them all, even if the next world's
    // manager lands on the same address), so nothing would update or draw it. A fresh one is made then, as the door
    // code does.
    if (!emitter || *reinterpret_cast<const int32_t*>(g_emit_handle + 8) < 2 ||
        !*reinterpret_cast<const uint32_t*>(emitter + kEmitCount)) {
        if (g_emit_handle) g_emit_release(&g_emit_handle);
        g_emit_handle = 0;
        g_emit_create(mgr, &g_emit_handle, kDoorSpray);
        emitter = g_emit_handle ? *reinterpret_cast<const uintptr_t*>(g_emit_handle) : 0;
        if (!emitter) return;
    }
    const float box[3] = {0.f, 0.f, 0.f}, scale = 1.f;
    for (const Jet& j : g_jets_now) {
        const float vel[3] = {j.dir[0] * j.speed, j.dir[1] * j.speed, j.dir[2] * j.speed};
        g_emit_spawn(reinterpret_cast<void*>(emitter), j.pos, vel, box, &scale, j.dir, j.side_a, j.side_b, j.size,
                     j.size);
    }
    const uint32_t before = g_jets_made.fetch_add(uint32_t(g_jets_now.size()));
    if (before == 0) swlog("leak spray: first particles made");
    if (g_debug && (before / 3000) != ((before + uint32_t(g_jets_now.size())) / 3000))
        swlog("leak spray: %u particles so far, %u faces could not be placed", before + uint32_t(g_jets_now.size()),
              g_jets_lost.load());
}

void make_jets_guarded(void* mgr) {
    __try {
        make_jets(mgr);
    } GUARDED {
        g_emit_handle = 0;
        if (g_spray_faults.fetch_add(1) + 1 >= 3 && g_spray.exchange(false))
            swlog("making the leak spray faulted 3 times; the spray is off, flooding carries on");
    }
}

void __fastcall mgr_tick_detour(void* mgr, void* a2) {
    if (g_spray.load(std::memory_order_relaxed) && mgr) make_jets_guarded(mgr);
    g_mgr_tick(mgr, a2);
}

// ---- dry decks (0.6.2) ----
// The game has no "the hull keeps the sea off this deck" state: a door onto
// an open deck behind bulwarks gets the sea level at the door as its outside, so waves over its sill flood the room
// while the sea is still well under the bulwark top. The mod works out, per sea door, how high the sea must stand to
// reach the door's outside at all: the rim, the lowest height over which water can get from beyond the body to the
// door (a bulwark top, a gap, a scupper). While the sea is more than 5 cm under the rim, no sea comes in through that
// door, the way door_sill's 5 cm rule keeps it out: water inside can still run out over the sill, air is left alone.
//
// Walls are the room builder's sealing faces, built once at load from the blocks' buoyancy surfaces (the builder
// 0x4ea920 gets W = body+0x6e0 at 0x50d2c2 / 0x50d2d0). So the flood treats as a wall exactly what seals a room:
// blocks and windows do, railings don't. The grid is cleared only at build start (0x4e8219) and in body teardown
// (0x4fe525); the game's debug drawer 0x4e5120 reads it at run time.
// - W+0x630: ring of every face record (0x20 bytes: +0 u64 mask of face types, +0x10 int3 cell); W+0x618 / +0x624:
//   int3 min / max of their cells (all written in the face insert 0x4e3db0).
// - Face type t: 0 +x, 1 -x, 2 +y (up), 3 -y, 4 +z, 5 -z (0x3549a0); 6..29 quarter squares with normal (t - 6) % 6;
//   30..57 slopes. 0x4e4440 puts each face in both cells it separates ((cell, t) and (cell + dir(t), opposite(t))),
//   so bit d in cell c closes the square between c and c + dir(d). Closed = the full square or all four quarters
//   (0x356a00 splits a square into quarters when a quarter joins it). Slopes count as open: only ever wetter.
// - W+0x6a8 / roots W+0x6b0: the same kind of tree with only door faces (0x4e5b6d). Faces of a door item that has a
//   room stay walls; other door faces (a gate in a bulwark) are opened.
// - Hull damage isn't in the grid: every hole group's box (ring body+0x1c8, ints +0x24 / +0x30, read by the hole
//   pass at 0x50252c) is opened, 2 voxels wider. A destroyed block that is no room's wall may make no hole group: a
//   shot-away bulwark can still count as a wall until the vehicle is reloaded.
// - Doors: ring W+0x830; item +0x48 / +0x50 rooms (pointers into the body's room ring, null = outside), +0x58 group
//   (+0x7a open; +0x79 with a partner at +0x70 takes the partner's room: skipped), corners +0x68 / +0x74 / +0x80 /
//   +0x8c vec3 floats = 0.25 x voxel; world y = m1 x + m5 y + m9 z + m13 from W+0x988 (+0x990 / +0x9b0 / +0x9d0 /
//   +0x9f0), as the door pass computes its edges.
// At the end of a body's tick (0x4effd0, vehicle thread, after its door job and hole pass) the mod copies the grid
// into its own bytes once per body (again when faces, doors, rooms or hole groups change), finds each sea door's
// outside cells (next to its door faces; the voxel -> room map says which side is the room), and a min-max flood in
// world height from those cells to the grid's edge gives the rim. Heights only need the body's up row (m1, m5, m9);
// heave (m13) is added in the door hook, which also reads the rim cell's height through the live matrix. The flood
// is redone for open doors once the body has tilted 0.11 degrees (at most every 250 ms), within a per-tick budget; the
// hook adds the tilt since (times the box's diagonal) as a margin and ignores a rim more than 2 degrees old. All reads of game memory are guarded; nothing is written.
constexpr uintptr_t kWFaceLo = 0x618, kWFaceHi = 0x624, kWFaceRing = 0x630, kWDoorFaceRoots = 0x6b0;
constexpr uintptr_t kWDoorRing = 0x830, kWRooms = 0x848, kWUp = 0x990, kBodyHoles = 0x1c8;
constexpr uintptr_t kDoorRoomA = 0x48, kDoorRoomB = 0x50, kDoorGroup = 0x58, kDoorCorners = 0x68;
constexpr uintptr_t kGroupOpen = 0x7a, kGroupHasPartner = 0x79, kGroupPartner = 0x70;
constexpr uintptr_t kFaceCell = 0x10;
constexpr int kFaceTreeSize = 512;
constexpr uint64_t kMaxGridCells = 32ull << 20, kMaxGridBytes = 512ull << 20;
constexpr uint32_t kMaxFaces = 16u << 20, kMaxDoors = 4096, kMaxHoleBoxes = 1024, kMaxDoorFaces = 65536;
constexpr uint32_t kMaxFloodCells = 500000, kFloodBudget = 150000;   // per flood / per body per tick
constexpr double kRedoTilt = 0.002, kStaleTilt = 0.035;                // radians of the up row
constexpr uint64_t kRedoMs = 250, kRebuildMs = 1000, kViewMs = 500;   // per door / per body / views' age
constexpr int kMaxViews = 16;                                         // published doors per room the hook looks at
// a is more than ms older than now (false when a is newer: another thread read the clock later).
bool older_than(uint64_t now, uint64_t a, uint64_t ms) { return now > a && now - a > ms; }
constexpr float kRimMargin = 0.05f;
const Check kDryChecks[] = {
    {0x50d2c2, 7, {0x48, 0x8d, 0x8f, 0xe0, 0x06, 0x00, 0x00}},                                // builder: rcx = W
    {0x50d2d0, 5, {0xe8, 0x9b, 0xf0, 0xfd, 0xff}},                                             // call 0x4ea920
    {0x4e583b, 7, {0x4c, 0x8d, 0x81, 0x68, 0x06, 0x00, 0x00}},                                // face roots W+0x668
    {0x4e58ad, 8, {0xc7, 0x44, 0x24, 0x20, 0x00, 0x02, 0x00, 0x00}},                          // 512 wide
    {0x4e58bd, 7, {0x49, 0x8d, 0x8f, 0x60, 0x06, 0x00, 0x00}},
    {0x4e58de, 9, {0xf2, 0x41, 0x0f, 0x11, 0x87, 0x18, 0x06, 0x00, 0x00}},                    // box min
    {0x4e58f1, 9, {0xf2, 0x41, 0x0f, 0x11, 0x87, 0x24, 0x06, 0x00, 0x00}},                    // box max
    {0x4e5917, 15, {0xf2, 0x0f, 0x10, 0x06, 0xf2, 0x0f, 0x11, 0x40, 0x10, 0x8b, 0x46, 0x08, 0x89, 0x43, 0x18}},  // cell
    {0x4e5941, 7, {0x49, 0x8d, 0xbf, 0x30, 0x06, 0x00, 0x00}},                                // record ring
    {0x4e5a20, 10, {0x48, 0x8b, 0x03, 0x48, 0x0f, 0xab, 0xc8, 0x48, 0x89, 0x03}},             // mask +0
    {0x4e5b6d, 7, {0x4d, 0x8d, 0x87, 0xb0, 0x06, 0x00, 0x00}},                                // door face roots
    {0x4e5c37, 10, {0x48, 0x8b, 0x03, 0x4c, 0x0f, 0xab, 0xe0, 0x48, 0x89, 0x03}},
    {0x4e60d3, 5, {0xe8, 0x28, 0xf7, 0xff, 0xff}},                                             // front and back faces
    {0x4e6162, 5, {0xe8, 0x99, 0xf6, 0xff, 0xff}},
    {0x4e6196, 5, {0xe8, 0x65, 0xf6, 0xff, 0xff}},
    {0x4e6225, 5, {0xe8, 0xd6, 0xf5, 0xff, 0xff}},
    {0x358434, 6, {0x48, 0x0d, 0x40, 0x10, 0x04, 0x01}},                                       // quarters
    {0x3549a0, 6, {0x48, 0x63, 0x01, 0x83, 0xf8, 0x39}},                                       // type -> normal
    {0x354c30, 18, {0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 4, 5}},
    {0x354c42, 12, {0, 1, 2, 3, 4, 5, 0, 1, 2, 3, 4, 5}},
    {0x354bc8, 12, {0xc9, 0x49, 0x35, 0x00, 0xd9, 0x49, 0x35, 0x00, 0xb5, 0x4b, 0x35, 0x00}},
    {0x354bd4, 12, {0xe9, 0x49, 0x35, 0x00, 0xfb, 0x49, 0x35, 0x00, 0x0b, 0x4a, 0x35, 0x00}},
    {0x4fe525, 12, {0x48, 0x8d, 0x8b, 0xe0, 0x06, 0x00, 0x00, 0xe8, 0x2f, 0x70, 0xfe, 0xff}}, // teardown clears it
    {0x944bfc, 16, {0x8b, 0x84, 0x24, 0xa0, 0x00, 0x00, 0x00, 0x83, 0xf8, 0x01, 0x75, 0x0d, 0x49, 0x8b, 0x04, 0x24}},
    {0x4f1111, 7, {0x48, 0x8b, 0x86, 0x30, 0x08, 0x00, 0x00}},                                // door ring
    {0x4f1162, 8, {0x48, 0x8b, 0x47, 0x58, 0x80, 0x78, 0x7a, 0x00}},                          // group, open
    {0x4f1170, 8, {0xf2, 0x0f, 0x10, 0x8e, 0xd0, 0x09, 0x00, 0x00}},                          // m9
    {0x4f1184, 9, {0xf2, 0x44, 0x0f, 0x10, 0xa6, 0xb0, 0x09, 0x00, 0x00}},                    // m5
    {0x4f1191, 6, {0xf3, 0x44, 0x0f, 0x10, 0x5f, 0x68}},                                       // corner 0
    {0x4f11e1, 5, {0xf3, 0x0f, 0x10, 0x67, 0x74}},                                             // corner 1
    {0x4f139a, 8, {0xf3, 0x0f, 0x10, 0xa7, 0x80, 0x00, 0x00, 0x00}},                          // corner 2
    {0x4f148b, 8, {0xf3, 0x0f, 0x10, 0xa7, 0x8c, 0x00, 0x00, 0x00}},                          // corner 3
    {0x4f0c89, 7, {0x48, 0x8b, 0x86, 0x48, 0x08, 0x00, 0x00}},                                // room ring W+0x848
    {0x4f11ea, 8, {0xf2, 0x0f, 0x59, 0x86, 0x90, 0x09, 0x00, 0x00}},                          // m1
    {0x4f123f, 9, {0xf2, 0x44, 0x0f, 0x58, 0xbe, 0xf0, 0x09, 0x00, 0x00}},                    // m13
    {0x4f158d, 4, {0x48, 0x8b, 0x5f, 0x48}},                                                   // rooms
    {0x4f159b, 4, {0x48, 0x8b, 0x7f, 0x50}},
    {0x4f15f9, 4, {0x80, 0x78, 0x79, 0x00}},                                                   // partner
    {0x4f15ff, 4, {0x48, 0x8b, 0x48, 0x70}},
    {0x50252c, 7, {0x41, 0x8b, 0x85, 0xd4, 0x01, 0x00, 0x00}},                                // hole group ring
    {0x502538, 7, {0x41, 0xf7, 0xb5, 0xd0, 0x01, 0x00, 0x00}},
    {0x502541, 7, {0x49, 0x8b, 0x95, 0xc8, 0x01, 0x00, 0x00}},
};

// Game memory, read under guards into plain structs (no C++ objects in the guarded frames).
struct DryKey {
    uintptr_t faces, doors, rooms;
    uint32_t face_count, door_count, room_count, hole_count;
    int32_t lo[3], hi[3];
    uint64_t holes;   // hash of the hole group boxes
};
bool same_key(const DryKey& a, const DryKey& b) {
    return a.faces == b.faces && a.doors == b.doors && a.rooms == b.rooms && a.face_count == b.face_count && a.door_count == b.door_count &&
           a.room_count == b.room_count && a.hole_count == b.hole_count && a.holes == b.holes &&
           !memcmp(a.lo, b.lo, sizeof a.lo) && !memcmp(a.hi, b.hi, sizeof a.hi);
}
struct RawDoor { uintptr_t item, room_a, room_b; float corner[4][3]; bool partner; };
struct FaceRec { int32_t c[3]; uint64_t mask; };
struct HoleBox { int32_t lo[3], hi[3]; };

bool dry_key(uintptr_t body, DryKey& k, HoleBox* boxes) {
    const uintptr_t w = body + kBodyW;
    memset(&k, 0, sizeof k);
    k.faces = *reinterpret_cast<const uintptr_t*>(w + kWFaceRing);
    k.face_count = *reinterpret_cast<const uint32_t*>(w + kWFaceRing + 0x10);
    k.doors = *reinterpret_cast<const uintptr_t*>(w + kWDoorRing);
    k.door_count = *reinterpret_cast<const uint32_t*>(w + kWDoorRing + 0x10);
    k.rooms = *reinterpret_cast<const uintptr_t*>(w + kWRooms);
    k.room_count = *reinterpret_cast<const uint32_t*>(w + kWRooms + 0x10);
    memcpy(k.lo, reinterpret_cast<const void*>(w + kWFaceLo), 12);
    memcpy(k.hi, reinterpret_cast<const void*>(w + kWFaceHi), 12);
    Ring holes;
    uint64_t h = 1469598103934665603ull;
    if (read_ring(body + kBodyHoles, holes, 1u << 20)) {
        k.hole_count = holes.count;
        for (uint32_t i = 0; i < holes.count && i < kMaxHoleBoxes; ++i) {
            const uintptr_t g = ring_at(holes, i);
            HoleBox& b = boxes[i];
            memset(&b, 0, sizeof b);
            if (g) {
                memcpy(b.lo, reinterpret_cast<const void*>(g + kGroupMin), 12);
                memcpy(b.hi, reinterpret_cast<const void*>(g + kGroupMax), 12);
            }
            for (int a = 0; a < 3; ++a) h = (h ^ uint32_t(b.lo[a])) * 1099511628211ull, h = (h ^ uint32_t(b.hi[a])) * 1099511628211ull;
        }
    }
    k.holes = h;
    return true;
}
uint32_t dry_doors(uintptr_t w, RawDoor* out) {
    Ring doors;
    if (!read_ring(w + kWDoorRing, doors, kMaxDoors)) return 0;
    uint32_t n = 0;
    for (uint32_t i = 0; i < doors.count; ++i) {
        const uintptr_t item = ring_at(doors, i);
        if (!item) continue;
        RawDoor& d = out[n++];
        d.item = item;
        d.room_a = *reinterpret_cast<const uintptr_t*>(item + kDoorRoomA);
        d.room_b = *reinterpret_cast<const uintptr_t*>(item + kDoorRoomB);
        memcpy(d.corner, reinterpret_cast<const void*>(item + kDoorCorners), sizeof d.corner);
        const uintptr_t group = *reinterpret_cast<const uintptr_t*>(item + kDoorGroup);
        d.partner = group && *reinterpret_cast<const uint8_t*>(group + kGroupHasPartner) &&
                    *reinterpret_cast<const uintptr_t*>(group + kGroupPartner);
    }
    return n;
}
// The sealing faces into the mod's grid: bit d = side d closed. `bad` counts records outside the box.
void dry_fill(uintptr_t w, const int32_t* lo, const int* dims, uint8_t* grid, uint32_t& records, uint32_t& bad) {
    Ring faces;
    records = bad = 0;
    if (!read_ring(w + kWFaceRing, faces, kMaxFaces)) return;
    for (uint32_t i = 0; i < faces.count; ++i) {
        const uintptr_t rec = ring_at(faces, i);
        if (!rec) continue;
        const uint64_t mask = *reinterpret_cast<const uint64_t*>(rec);
        const int32_t* c = reinterpret_cast<const int32_t*>(rec + kFaceCell);
        int ijk[3];
        bool inside = true;
        for (int a = 0; a < 3; ++a) ijk[a] = c[a] - lo[a] + 1, inside = inside && ijk[a] >= 1 && ijk[a] <= dims[a] - 2;
        if (!inside) { ++bad; continue; }
        uint8_t bits = 0;
        for (int d = 0; d < 6; ++d) {
            const uint64_t quarters = (1ull << (6 + d)) | (1ull << (12 + d)) | (1ull << (18 + d)) | (1ull << (24 + d));
            if (((mask >> d) & 1) || (mask & quarters) == quarters) bits |= uint8_t(1u << d);
        }
        grid[(size_t(ijk[0]) * dims[1] + ijk[1]) * dims[2] + ijk[2]] |= bits;
        ++records;
    }
}
// Every record of the door-face tree. False when there are more than `max` or the tree looks wrong.
bool door_face_node(uintptr_t node, int size, FaceRec* out, uint32_t& n, uint32_t max, uint32_t& nodes) {
    if (++nodes > 4000000) return false;
    if (size == 1) {
        const uintptr_t rec = *reinterpret_cast<const uintptr_t*>(node);
        if (!rec) return true;
        if (n >= max) return false;
        FaceRec& f = out[n++];
        memcpy(f.c, reinterpret_cast<const void*>(rec + kFaceCell), sizeof f.c);
        f.mask = *reinterpret_cast<const uint64_t*>(rec);
        return true;
    }
    for (int k = 0; k < 8; ++k) {
        const uintptr_t child = *reinterpret_cast<const uintptr_t*>(node + 8 * k);
        if (child && !door_face_node(child, size / 2, out, n, max, nodes)) return false;
    }
    return true;
}
bool door_faces(uintptr_t w, FaceRec* out, uint32_t& n) {
    n = 0;
    uint32_t nodes = 0;
    for (int o = 0; o < 8; ++o) {
        const uintptr_t root = *reinterpret_cast<const uintptr_t*>(w + kWDoorFaceRoots + 8 * o);
        if (root && !door_face_node(root, kFaceTreeSize, out, n, kMaxDoorFaces, nodes)) return false;
    }
    return true;
}
// The body's up row and heave: world y = u0 x + u1 y + u2 z + u3 for x, y, z = 0.25 x voxel.
bool read_up(uintptr_t w, double* u) {
    for (int k = 0; k < 4; ++k) u[k] = *reinterpret_cast<const double*>(w + kWUp + 0x20 * k);
    const double n = u[0] * u[0] + u[1] * u[1] + u[2] * u[2];
    return n > 0.9 && n < 1.1 && u[3] == u[3] && fabs(u[3]) < 1e7;
}

// The guarded readers. A fault switches dry_decks off after 3.
void part_fault(std::atomic<uint32_t>& count, std::atomic<bool>& on, const char* what);
bool dry_guard_fault() {
    part_fault(g_dry_faults, g_dry, "dry decks");
    return false;
}
bool dry_key_guarded(uintptr_t body, DryKey& k, HoleBox* boxes) {
    __try { return dry_key(body, k, boxes); } GUARDED { return dry_guard_fault(); }
}
bool dry_doors_guarded(uintptr_t w, RawDoor* out, uint32_t& n) {
    __try { n = dry_doors(w, out); return true; } GUARDED { n = 0; return dry_guard_fault(); }
}
bool dry_fill_guarded(uintptr_t w, const int32_t* lo, const int* dims, uint8_t* grid, uint32_t& records, uint32_t& bad) {
    __try { dry_fill(w, lo, dims, grid, records, bad); return true; } GUARDED { return dry_guard_fault(); }
}
bool door_faces_guarded(uintptr_t w, FaceRec* out, uint32_t& n) {
    __try { return door_faces(w, out, n); } GUARDED { n = 0; return dry_guard_fault(); }
}
bool read_up_guarded(uintptr_t w, double* u) {
    __try { return read_up(w, u); } GUARDED { return dry_guard_fault(); }
}
bool room_at_guarded(uintptr_t body, int x, int y, int z, int64_t& room) {
    __try { room = room_at(body, x, y, z); return true; } GUARDED { room = -1; return dry_guard_fault(); }
}
bool rooms_guarded(uintptr_t body, uintptr_t* out, uint32_t max, uint32_t& n) {
    __try {
        Ring comps;
        n = 0;
        if (!read_ring(body + kBodyComps, comps, max)) return true;
        for (uint32_t i = 0; i < comps.count; ++i) out[n++] = ring_at(comps, i);
        return true;
    } GUARDED { n = 0; return dry_guard_fault(); }
}
bool door_open_guarded(uintptr_t item, bool& open) {
    __try {
        const uintptr_t group = *reinterpret_cast<const uintptr_t*>(item + kDoorGroup);
        open = group && *reinterpret_cast<const uint8_t*>(group + kGroupOpen);
        return true;
    } GUARDED { open = false; return dry_guard_fault(); }
}
// Debug: one voxel's world y through the door matrix (W+0x988, 0.25 x v) and through the hull's (shape+0x18 with the
// body offset, as the hole code does); they should agree.
bool voxel_heights_guarded(uintptr_t body, const int32_t* v, double& by_door, double& by_hull) {
    __try {
        const double* m = reinterpret_cast<const double*>(body + kBodyW + kWUp - 8);
        by_door = m[1] * 0.25 * v[0] + m[5] * 0.25 * v[1] + m[9] * 0.25 * v[2] + m[13];
        const uintptr_t shape = *reinterpret_cast<const uintptr_t*>(body + kBodyShape);
        const float* off = reinterpret_cast<const float*>(body + kBodyOffset);
        if (!shape) return false;
        const double* h = reinterpret_cast<const double*>(shape + kShapeMatrix);
        by_hull = h[1] * double(float(v[0]) * kVoxel - off[0]) + h[5] * double(float(v[1]) * kVoxel - off[1]) +
                  h[9] * double(float(v[2]) * kVoxel - off[2]) + h[13];
        return true;
    } GUARDED { return false; }
}

// One sea door of a body, in the mod's own memory.
enum DeckState : uint8_t { kDeckNone, kDeckRim, kDeckOpen, kDeckBig, kDeckShut, kDeckNoSeeds, kDeckPartner };
struct SeaDoor {
    uintptr_t item = 0, room = 0;
    int index = 0;
    float corner[4][3] = {};
    std::vector<uint32_t> seeds;   // grid cells just outside the door
    uint8_t state = kDeckNone;
    float rim_rel = 0.f, sill_rel = 0.f;
    float rim_p[3] = {};           // the rim cell's centre, 0.25 x voxel
    int rim_v[3] = {}, esc_v[3] = {};   // the rim cell and the cell that left the box, in voxels (debug)
    double u[3] = {};              // the up row the flood ran with
    uint32_t visited = 0;
    uint64_t at = 0;               // when the flood ran
    bool open = false;
};
struct BodyDry {
    DryKey key{};
    bool built = false;
    int32_t lo[3] = {};
    int dims[3] = {};
    std::vector<uint8_t> grid;     // bits 0..5 closed sides, bit 7 visited (during a flood)
    std::vector<SeaDoor> doors;
    std::vector<uintptr_t> rooms;  // the rooms published in g_pub
    float len = 0.f;               // the box's diagonal, m
    uint32_t records = 0, closed = 0;
    uint64_t seen = 0, built_at = 0;
    size_t next = 0;               // the door the next tick's floods start at
    bool logged = false;
};
std::mutex g_body_lock;
std::unordered_map<uintptr_t, std::unique_ptr<BodyDry>> g_bodies;   // by body
std::atomic<uint64_t> g_grid_bytes{0}, g_next_sweep{0};

// What the door hook needs, by room. Published at the end of each body tick.
struct DoorView {
    uintptr_t w, item;
    int index;
    float corner[4][3];
    uint8_t state;
    float rim_p[3];
    double u[3];
    float len;
};
struct PubRoom { uint64_t seen; std::vector<DoorView> doors; };
std::mutex g_pub_lock;
std::unordered_map<uintptr_t, PubRoom> g_pub;   // by room
struct Flip { int8_t dry; uint64_t at; uint32_t muted; };
std::unordered_map<uintptr_t, Flip> g_flips;     // by door item

void unpublish(const std::vector<uintptr_t>& rooms) {
    std::lock_guard<std::mutex> lock(g_pub_lock);
    for (uintptr_t r : rooms) g_pub.erase(r);
}
void publish(BodyDry& bd, uintptr_t w, uint64_t now) {
    std::lock_guard<std::mutex> lock(g_pub_lock);
    for (uintptr_t r : bd.rooms) {
        PubRoom& p = g_pub[r];
        p.seen = now;
        p.doors.clear();
    }
    for (const SeaDoor& d : bd.doors) {
        DoorView v;
        v.w = w, v.item = d.item, v.index = d.index, v.state = d.state, v.len = bd.len;
        memcpy(v.corner, d.corner, sizeof v.corner);
        memcpy(v.rim_p, d.rim_p, sizeof v.rim_p);
        memcpy(v.u, d.u, sizeof v.u);
        g_pub[d.room].doors.push_back(v);
    }
}

// Opens side d of cell c (and the same square seen from the neighbour).
void open_side(BodyDry& bd, size_t c, int d) {
    const size_t sx = size_t(bd.dims[1]) * bd.dims[2], sy = size_t(bd.dims[2]);
    const size_t stride[3] = {sx, sy, 1};
    const int axis = d >> 1;
    const size_t ijk[3] = {c / sx, (c % sx) / sy, c % sy};
    bd.grid[c] &= uint8_t(~(1u << d));
    if (d & 1) { if (ijk[axis] > 0) bd.grid[c - stride[axis]] &= uint8_t(~(1u << (d ^ 1))); }
    else if (ijk[axis] + 1 < size_t(bd.dims[axis])) bd.grid[c + stride[axis]] &= uint8_t(~(1u << (d ^ 1)));
}
bool cell_index(const BodyDry& bd, const int32_t* v, size_t& c) {
    int ijk[3];
    for (int a = 0; a < 3; ++a) {
        ijk[a] = v[a] - bd.lo[a] + 1;
        if (ijk[a] < 0 || ijk[a] >= bd.dims[a]) return false;
    }
    c = (size_t(ijk[0]) * bd.dims[1] + ijk[1]) * bd.dims[2] + ijk[2];
    return true;
}
void door_box(const float (*corner)[3], int32_t* lo, int32_t* hi, int pad) {
    for (int a = 0; a < 3; ++a) {
        float mn = corner[0][a], mx = corner[0][a];
        for (int k = 1; k < 4; ++k) mn = fminf(mn, corner[k][a]), mx = fmaxf(mx, corner[k][a]);
        lo[a] = int32_t(floorf(mn / kVoxel + 0.5f)) - pad, hi[a] = int32_t(floorf(mx / kVoxel + 0.5f)) + pad;
    }
}
bool in_box(const int32_t* c, const int32_t* lo, const int32_t* hi) {
    return c[0] >= lo[0] && c[0] <= hi[0] && c[1] >= lo[1] && c[1] <= hi[1] && c[2] >= lo[2] && c[2] <= hi[2];
}
uint8_t face_sides(uint64_t mask) {   // sides a door record has any face on (full or quarter)
    uint8_t s = 0;
    for (int d = 0; d < 6; ++d)
        if (((mask >> d) & 1) || ((mask >> (6 + d)) & 1) || ((mask >> (12 + d)) & 1) || ((mask >> (18 + d)) & 1) ||
            ((mask >> (24 + d)) & 1))
            s |= uint8_t(1u << d);
    return s;
}
const int kDir[6][3] = {{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}};

// Copies the body's sealing faces and finds its sea doors' outside cells. False = nothing usable (the body keeps the
// game's doors).
bool dry_build(uintptr_t body, BodyDry& bd, const DryKey& key, const HoleBox* boxes) {
    const uintptr_t w = body + kBodyW;
    // Start over (all but `seen`, which the sweep reads under its lock).
    g_grid_bytes.fetch_sub(bd.grid.size());
    std::vector<uint8_t>().swap(bd.grid);
    bd.doors.clear(), bd.rooms.clear();
    bd.key = key, bd.built = true, bd.logged = false, bd.len = 0.f, bd.records = bd.closed = 0;
    thread_local std::vector<RawDoor> raw;
    raw.resize(kMaxDoors);
    uint32_t nd = 0;
    if (!dry_doors_guarded(w, raw.data(), nd)) return false;
    thread_local std::vector<uintptr_t> rooms;
    rooms.resize(65536);
    uint32_t nr = 0;
    if (!rooms_guarded(body, rooms.data(), 65536, nr)) return false;
    // Sea doors: exactly one room, and not one whose room the game takes from a partner door. A partner door can
    // still make a sea call for its own room (0x4f15f9: the partner's room is null) with its own edges, so it is
    // published as kDeckPartner: a call matching it is left to the game rather than borrowing another door's rim.
    std::vector<SeaDoor> sea;
    bool any_sea = false;
    for (uint32_t i = 0; i < nd; ++i) {
        const RawDoor& r = raw[i];
        if (!r.partner && (r.room_a != 0) == (r.room_b != 0)) continue;
        if (r.partner && !r.room_a && !r.room_b) continue;
        bool finite = true;
        for (int k = 0; k < 4; ++k)
            for (int a = 0; a < 3; ++a) finite = finite && fabsf(r.corner[k][a]) < 1000.f;
        if (!finite) continue;
        SeaDoor d;
        d.item = r.item, d.room = r.room_a ? r.room_a : r.room_b, d.index = int(i);
        if (r.partner) d.state = kDeckPartner;
        else any_sea = true;
        memcpy(d.corner, r.corner, sizeof d.corner);
        sea.push_back(std::move(d));
    }
    if (!any_sea) return true;   // nothing to do for this body
    for (int a = 0; a < 3; ++a) {
        if (key.lo[a] > key.hi[a] || key.lo[a] < -kFaceTreeSize || key.hi[a] >= kFaceTreeSize) {
            if (g_debug) swlog("dry decks: body %p: face box %d..%d on axis %d is not usable; its doors keep the game's "
                               "outside", reinterpret_cast<void*>(body), key.lo[a], key.hi[a], a);
            return false;
        }
        bd.lo[a] = key.lo[a], bd.dims[a] = key.hi[a] - key.lo[a] + 3;
    }
    const uint64_t cells = uint64_t(bd.dims[0]) * bd.dims[1] * bd.dims[2];
    if (cells > kMaxGridCells || g_grid_bytes.load() + cells > kMaxGridBytes) {
        swlog("dry decks: body %p is too big (%dx%dx%d voxels); its doors keep the game's outside",
              reinterpret_cast<void*>(body), bd.dims[0], bd.dims[1], bd.dims[2]);
        return false;
    }
    // The box's diagonal: after a tilt t since the flood, no cell's height moves against the rim cell's by more than
    // t x this, so the hook's margin len x t covers a different cell becoming the rim.
    bd.len = sqrtf(float(bd.dims[0]) * bd.dims[0] + float(bd.dims[1]) * bd.dims[1] + float(bd.dims[2]) * bd.dims[2]) * kVoxel;
    bd.grid.assign(size_t(cells), 0);
    g_grid_bytes.fetch_add(cells);
    uint32_t bad = 0;
    if (!dry_fill_guarded(w, bd.lo, bd.dims, bd.grid.data(), bd.records, bad)) return false;
    if (bad || !bd.records) {
        swlog("dry decks: body %p: %u of its sealing faces are outside their own box (%u inside); its doors keep the "
              "game's outside", reinterpret_cast<void*>(body), bad, bd.records);
        return false;
    }
    // Door faces: walls where a door with a room is (in its box and next to a room cell), open elsewhere (a gate in a
    // bulwark, even one right beside a room's door).
    thread_local std::vector<FaceRec> dfaces;
    dfaces.resize(kMaxDoorFaces);
    uint32_t nf = 0;
    if (!door_faces_guarded(w, dfaces.data(), nf)) {
        if (g_debug) swlog("dry decks: body %p: its door faces could not be read; its doors keep the game's outside",
                           reinterpret_cast<void*>(body));
        return false;
    }
    std::vector<std::pair<std::array<int32_t, 3>, std::array<int32_t, 3>>> kept;
    for (uint32_t i = 0; i < nd; ++i) {
        if (!raw[i].room_a && !raw[i].room_b) continue;
        std::array<int32_t, 3> lo, hi;
        door_box(raw[i].corner, lo.data(), hi.data(), 1);
        kept.emplace_back(lo, hi);
    }
    for (uint32_t i = 0; i < nf; ++i) {
        const FaceRec& f = dfaces[i];
        const uint8_t sides = face_sides(f.mask);
        bool keep = false;
        for (const auto& b : kept) keep = keep || in_box(f.c, b.first.data(), b.second.data());
        if (keep) {
            int64_t r0 = -1;
            if (!room_at_guarded(body, f.c[0], f.c[1], f.c[2], r0)) return false;
            keep = r0 >= 0;
            for (int s = 0; s < 6 && !keep; ++s) {
                if (!((sides >> s) & 1)) continue;
                int64_t r1 = -1;
                if (!room_at_guarded(body, f.c[0] + kDir[s][0], f.c[1] + kDir[s][1], f.c[2] + kDir[s][2], r1))
                    return false;
                keep = r1 >= 0;
            }
        }
        size_t c;
        if (keep || !cell_index(bd, f.c, c)) continue;
        for (int d = 0; d < 6; ++d) if ((sides >> d) & 1) open_side(bd, c, d);
    }
    // Hull damage: the hole groups' boxes, 2 voxels wider, are open.
    for (uint32_t i = 0; i < key.hole_count && i < kMaxHoleBoxes; ++i) {
        const HoleBox& b = boxes[i];
        int32_t lo[3], hi[3];
        bool ok = true;
        for (int a = 0; a < 3; ++a) {
            lo[a] = std::max(b.lo[a] - 2, bd.lo[a] - 1), hi[a] = std::min(b.hi[a] + 2, key.hi[a] + 1);
            ok = ok && lo[a] <= hi[a] && b.hi[a] - b.lo[a] < 4096;
        }
        if (!ok) continue;
        int32_t v[3];
        for (v[0] = lo[0]; v[0] <= hi[0]; ++v[0])
            for (v[1] = lo[1]; v[1] <= hi[1]; ++v[1])
                for (v[2] = lo[2]; v[2] <= hi[2]; ++v[2]) {
                    size_t c;
                    if (cell_index(bd, v, c))
                        for (int d = 0; d < 6; ++d) open_side(bd, c, d);
                }
    }
    if (key.hole_count > kMaxHoleBoxes) {
        if (g_debug) swlog("dry decks: body %p has %u hole groups; its doors keep the game's outside",
                           reinterpret_cast<void*>(body), key.hole_count);
        return false;
    }
    // Each sea door's outside cells: next to its door faces, on the side the room map doesn't give to its room.
    for (SeaDoor& d : sea) {
        if (d.state == kDeckPartner) continue;
        int64_t ri = -1;
        for (uint32_t i = 0; i < nr; ++i) if (rooms[i] == d.room) ri = int64_t(i);
        if (ri < 0) { d.state = kDeckNoSeeds; continue; }
        int32_t lo[3], hi[3];
        door_box(d.corner, lo, hi, 1);
        for (uint32_t i = 0; i < nf; ++i) {
            const FaceRec& f = dfaces[i];
            if (!in_box(f.c, lo, hi)) continue;
            const uint8_t sides = face_sides(f.mask);
            for (int s = 0; s < 6; ++s) {
                if (!((sides >> s) & 1)) continue;
                const int32_t n[3] = {f.c[0] + kDir[s][0], f.c[1] + kDir[s][1], f.c[2] + kDir[s][2]};
                int64_t ra = -1, rb = -1;
                if (!room_at_guarded(body, f.c[0], f.c[1], f.c[2], ra) || !room_at_guarded(body, n[0], n[1], n[2], rb))
                    return false;
                const int32_t* out = ra == ri && rb < 0 ? n : rb == ri && ra < 0 ? f.c : nullptr;
                size_t c;
                if (out && cell_index(bd, out, c)) d.seeds.push_back(uint32_t(c));
            }
        }
        std::sort(d.seeds.begin(), d.seeds.end());
        d.seeds.erase(std::unique(d.seeds.begin(), d.seeds.end()), d.seeds.end());
        if (d.seeds.empty()) d.state = kDeckNoSeeds;
    }
    for (uint8_t g : bd.grid) bd.closed += g ? 1 : 0;
    bd.doors = std::move(sea);
    std::vector<uintptr_t> pub;
    for (const SeaDoor& d : bd.doors) if (std::find(pub.begin(), pub.end(), d.room) == pub.end()) pub.push_back(d.room);
    bd.rooms = std::move(pub);
    g_stats.grids.fetch_add(1, std::memory_order_relaxed);
    return true;
}

// Min-max flood from the door's outside cells, in world height relative to the body's origin (u = the up row): the
// first cell that leaves the box has escaped, and the highest cell bottom on the way there is the rim.
void dry_flood(BodyDry& bd, SeaDoor& d, const double* u, uint32_t& budget) {
    struct Item { float key, h; uint32_t cell, arg; };
    const auto later = [](const Item& a, const Item& b) { return a.key > b.key; };
    thread_local std::vector<Item> heap;
    thread_local std::vector<uint32_t> seen;
    heap.clear(), seen.clear();
    const size_t sx = size_t(bd.dims[1]) * bd.dims[2], sy = size_t(bd.dims[2]);
    const int64_t stride[6] = {int64_t(sx), -int64_t(sx), int64_t(sy), -int64_t(sy), 1, -1};
    const float step[6] = {float(0.25 * u[0]), float(-0.25 * u[0]), float(0.25 * u[1]), float(-0.25 * u[1]),
                           float(0.25 * u[2]), float(-0.25 * u[2])};
    const double half = 0.125 * (fabs(u[0]) + fabs(u[1]) + fabs(u[2]));
    const auto ijk_of = [&](uint32_t c, int* ijk) {
        ijk[0] = int(c / sx), ijk[1] = int((c % sx) / sy), ijk[2] = int(c % sy);
    };
    double sill = 1e300;
    for (int k = 0; k < 4; ++k)
        sill = std::min(sill, u[0] * d.corner[k][0] + u[1] * d.corner[k][1] + u[2] * d.corner[k][2]);
    d.sill_rel = float(sill + 0.125);
    for (uint32_t s : d.seeds) {
        if (bd.grid[s] & 0x80) continue;
        bd.grid[s] |= 0x80;
        seen.push_back(s);
        int ijk[3];
        ijk_of(s, ijk);
        double y = 0.;
        for (int a = 0; a < 3; ++a) y += u[a] * kVoxel * double(bd.lo[a] + ijk[a] - 1);
        const float h = float(y - half);
        heap.push_back(Item{h, h, s, s});
        std::push_heap(heap.begin(), heap.end(), later);
    }
    uint8_t state = kDeckShut;   // nothing escaped: the outside is closed in, keep the game's
    while (!heap.empty()) {
        std::pop_heap(heap.begin(), heap.end(), later);
        const Item e = heap.back();
        heap.pop_back();
        int ijk[3];
        ijk_of(e.cell, ijk);
        if (ijk[0] == 0 || ijk[1] == 0 || ijk[2] == 0 || ijk[0] == bd.dims[0] - 1 || ijk[1] == bd.dims[1] - 1 ||
            ijk[2] == bd.dims[2] - 1) {
            state = e.key <= d.sill_rel + kRimMargin ? kDeckOpen : kDeckRim;
            d.rim_rel = e.key;
            for (int a = 0; a < 3; ++a) d.esc_v[a] = bd.lo[a] + ijk[a] - 1;
            ijk_of(e.arg, ijk);
            for (int a = 0; a < 3; ++a) d.rim_v[a] = bd.lo[a] + ijk[a] - 1;
            for (int a = 0; a < 3; ++a) d.rim_p[a] = kVoxel * float(bd.lo[a] + ijk[a] - 1);
            break;
        }
        if (seen.size() > kMaxFloodCells) { state = kDeckBig; break; }
        const uint8_t g = bd.grid[e.cell];
        for (int s = 0; s < 6; ++s) {
            if ((g >> s) & 1) continue;
            const uint32_t n = uint32_t(int64_t(e.cell) + stride[s]);
            if (bd.grid[n] & 0x80) continue;
            bd.grid[n] |= 0x80;
            seen.push_back(n);
            const float h = e.h + step[s];
            heap.push_back(h > e.key ? Item{h, h, n, n} : Item{e.key, h, n, e.arg});
            std::push_heap(heap.begin(), heap.end(), later);
        }
    }
    for (uint32_t c : seen) bd.grid[c] &= 0x7f;
    d.state = state, d.visited = uint32_t(seen.size());
    memcpy(d.u, u, sizeof d.u);
    budget -= std::min(budget, d.visited);
    g_stats.floods.fetch_add(1, std::memory_order_relaxed);
    g_stats.flood_cells.fetch_add(d.visited, std::memory_order_relaxed);
}

const char* deck_state_name(uint8_t s) {
    switch (s) {
        case kDeckOpen: return "open to the sea";
        case kDeckBig: return "too big to flood, keeps the game's outside";
        case kDeckShut: return "closed in, keeps the game's outside";
        case kDeckNoSeeds: return "no outside cells found, keeps the game's outside";
        case kDeckNone: return "not worked out yet";
        case kDeckPartner: return "partner door, keeps the game's outside";
        default: return "rim";
    }
}
double tilt_since(const double* now, const double* then) {
    const double a = now[0] - then[0], b = now[1] - then[1], c = now[2] - then[2];
    return sqrt(a * a + b * b + c * c);
}

BodyDry* dry_body(uintptr_t body, uint64_t now) {
    std::lock_guard<std::mutex> lock(g_body_lock);
    auto& p = g_bodies[body];
    if (!p) p = std::make_unique<BodyDry>();
    p->seen = now;
    return p.get();
}
// Bodies not seen for 3 s are gone (or asleep): their grids are freed and their doors unpublished.
void dry_sweep(uint64_t now) {
    uint64_t next = g_next_sweep.load(std::memory_order_relaxed);
    if (now < next || !g_next_sweep.compare_exchange_strong(next, now + 2000)) return;
    std::vector<uintptr_t> rooms;
    {
        std::lock_guard<std::mutex> lock(g_body_lock);
        for (auto it = g_bodies.begin(); it != g_bodies.end();) {
            // older_than, not now - seen: a body another thread stamped after this `now` was read is in use.
            if (!older_than(now, it->second->seen, 3000)) { ++it; continue; }
            rooms.insert(rooms.end(), it->second->rooms.begin(), it->second->rooms.end());
            g_grid_bytes.fetch_sub(it->second->grid.size());
            it = g_bodies.erase(it);
        }
    }
    std::lock_guard<std::mutex> lock(g_pub_lock);
    for (uintptr_t r : rooms) g_pub.erase(r);
    for (auto it = g_pub.begin(); it != g_pub.end();) it = older_than(now, it->second.seen, 3000) ? g_pub.erase(it) : ++it;
    for (auto it = g_flips.begin(); it != g_flips.end();) it = older_than(now, it->second.at, 60000) ? g_flips.erase(it) : ++it;
}

// End of a body's tick (vehicle thread, the body's door job and hole pass are done).
void dry_tick(uintptr_t body) {
    const uint64_t now = GetTickCount64();
    dry_sweep(now);
    const uintptr_t w = body + kBodyW;
    BodyDry& bd = *dry_body(body, now);
    thread_local std::vector<HoleBox> boxes;
    boxes.resize(kMaxHoleBoxes);
    DryKey key;
    if (!dry_key_guarded(body, key, boxes.data())) return;
    if (!bd.built || !same_key(key, bd.key)) {
        const std::vector<uintptr_t> old = bd.rooms;
        if (!old.empty()) unpublish(old);
        const auto drop = [&bd] {
            g_grid_bytes.fetch_sub(bd.grid.size());
            std::vector<uint8_t>().swap(bd.grid);
            bd.doors.clear(), bd.rooms.clear();
        };
        // At most one build a second per body (hole groups change often in a fight or while sinking); its doors keep
        // the game's outside until then.
        if (bd.built_at && !older_than(now, bd.built_at, kRebuildMs - 1)) {
            drop();
            bd.built = false;
            return;
        }
        bd.built_at = now;
        if (!dry_build(body, bd, key, boxes.data())) drop();
    }
    if (bd.doors.empty()) return;
    double u[4];
    if (!read_up_guarded(w, u)) return;
    // Floods: a door the game hasn't worked out yet once; an open door again once the body has tilted kRedoTilt, at
    // most every kRedoMs. 'Closed in' and 'too big' don't depend on the tilt and are never redone. The first flood of
    // a tick may use up to kMaxFloodCells; later ones only run if the budget left covers what they took last time.
    uint32_t budget = kFloodBudget;
    bool all = true, deferred = false;
    const size_t nd = bd.doors.size();
    for (size_t k = 0; k < nd; ++k) {
        const size_t j = (bd.next + k) % nd;
        SeaDoor& d = bd.doors[j];
        if (d.seeds.empty()) continue;
        if (!door_open_guarded(d.item, d.open)) return;
        if (d.state == kDeckBig || d.state == kDeckShut) continue;
        if (d.state != kDeckNone && (!d.open || tilt_since(u, d.u) <= kRedoTilt || !older_than(now, d.at, kRedoMs - 1)))
            continue;
        if (budget == kFloodBudget || (d.visited && budget >= d.visited)) {
            dry_flood(bd, d, u, budget);
            d.at = now;
        } else if (!deferred) {
            bd.next = j, deferred = true;   // the next tick starts with this door
        }
        if (d.state == kDeckNone) all = false;
    }
    publish(bd, w, now);
    if (g_debug && !bd.logged && all) {
        bd.logged = true;
        std::string s;
        char buf[384];
        for (const SeaDoor& d : bd.doors) {
            if (d.state == kDeckRim)
                snprintf(buf, sizeof buf, "; door %d: sill %.2f, rim %.2f (%.2f over the sill), %zu outside cells, "
                         "%u cells flooded, the sea gets in over voxel (%d %d %d) and leaves the hull at (%d %d %d)",
                         d.index, d.sill_rel + u[3], d.rim_rel + u[3], d.rim_rel - d.sill_rel, d.seeds.size(),
                         d.visited, d.rim_v[0], d.rim_v[1], d.rim_v[2], d.esc_v[0], d.esc_v[1], d.esc_v[2]);
            else
                snprintf(buf, sizeof buf, "; door %d: %s (sill %.2f, %zu outside cells, %u cells flooded)", d.index,
                         deck_state_name(d.state), d.sill_rel + u[3], d.seeds.size(), d.visited);
            s += buf;
        }
        double by_door = 0., by_hull = 0.;
        const bool hv = voxel_heights_guarded(body, bd.key.lo, by_door, by_hull);
        swlog("dry decks: body %p: %u face records, box (%d %d %d)..(%d %d %d), %u cells with a wall, voxel (%d %d %d) "
              "at y %.3f by the door matrix / %.3f by the hull matrix%s, %zu sea doors%s",
              reinterpret_cast<void*>(body), bd.records, bd.key.lo[0], bd.key.lo[1], bd.key.lo[2], bd.key.hi[0],
              bd.key.hi[1], bd.key.hi[2], bd.closed, bd.key.lo[0], bd.key.lo[1], bd.key.lo[2], by_door, by_hull,
              hv ? "" : " (unread)", bd.doors.size(), s.c_str());
    }
}

// ---- the transfer hook ----
enum class Kind { door, hole, other };
struct Call {
    Kind kind;
    float bottom, top, area;
    float scale;            // speed scale before the head cap and the fill cap
    float game_area;        // the area the game passed
    float edge_factor;      // doors under the 5 cm rule: the part of the opening left, to keep the area per metre
    uintptr_t res_comp;     // the room a fill-cap reservation was made for (0 = none)
    float reserved;
    bool res_into_b;        // that room is side b (positive *moved)
};
Call make_call(Kind kind, float bottom, float top, float area) {
    return Call{kind, bottom, top, area, 1.f, area, 1.f, 0, 0.f, false};
}
thread_local float t_gas_factor = 1.f;     // the liquid call's factor, for the gas call of the same pair that follows
thread_local uintptr_t t_flooded = 0;      // the room the liquid call of this pair moved water into, if any

void fault() {
    if (g_faults.fetch_add(1) + 1 >= 3 && g_ready.exchange(false)) {
        swlog("reading the game's flooding state faulted 3 times; Real Flooding turns itself off");
        mod_status("Off: reading the game's flooding state faulted (see real_flooding.log)");
    }
}
// The optional parts switch off on their own.
void part_fault(std::atomic<uint32_t>& count, std::atomic<bool>& on, const char* what) {
    if (count.fetch_add(1) + 1 >= 3 && on.exchange(false))
        swlog("reading the game's state for %s faulted 3 times; %s is off, flooding carries on", what, what);
}

// 0.5.0's door speed for a door whose game area is `area` (w x h x 0.0078125): see kDoorFactor. Small doors (up to 12
// voxels, the 2x2 hatch and the 2x6 door) are taken as 2 voxels on their short side (1 under 4 voxels), bigger ones
// as square: the game only passes w x h.
float door_scale(float area) {
    const float wh = floorf(area / kGameDoorArea + 0.5f);
    if (!(wh >= 1.f) || wh > 1e6f) return g_speed * kDoorFactor * 2.131f;
    float shorter = wh >= 4.f ? 2.f : 1.f;
    if (wh > 12.f) shorter = sqrtf(wh);
    const float longer = wh / shorter;
    return g_speed * kDoorFactor * (shorter + 0.92f) * (longer + 0.92f) / wh;
}
float hole_scale(float area, const HoleCtx* h) {
    const float old_area = area / kGameFaceArea * kOldFaceArea;
    const float cap = h ? h->cap_m2 : kMaxOldHoleArea;
    return g_hole_speed * kHoleFactor * (old_area > cap ? cap / old_area : 1.f);
}
constexpr float kMaxHead = 10.f;   // 0.5.0 took the head as at most 10 m

// Door edges (0.3.0's helm door fix), only for a door with the sea on one side: doors between two rooms keep the
// game's edges, as they did in 0.3.0 and 0.6.0. The game passes bottom = lowest frame corner - 0.125, top = highest
// + 0.125; for an upright door the real sill is the lowest corner + 0.125 and the top the highest corner. The total
// area stays the game's: it stands for the whole opening (w x h x 0.0078125), so a door fully under water passes what it
// does in vanilla (and door_scale's factors still hold). The area per metre of height is then higher than vanilla's
// (by span / narrowed span: about 1.25x for a 1.5 m door, 1.6x for an upright hatch), which is the opening's real
// width; a door only partly under water passes that much more for the same depth over the sill.
// Upright or flat: the hook only gets the corners' height range H, not the door's orientation. A hatch lying in a
// deck has H = 0 and keeps the game's edges; as the boat heels its H grows with the sine of the tilt, and an upright
// door has H >= 0.75 (the 2x2 hatch, the smallest door). So the sill's shift, the top's shift and the 5 cm margin are
// all scaled by f = min(1, H / 0.75): full for upright doors, eased in for a tilted deck hatch, with no step.
// The 5 cm rule: on the liquid call, while the sea stands less than f x 5 cm over the sill, nothing comes in from the
// outside. The opening's bottom is raised to the sea level: no band then has the sea's water over its middle, so the
// game moves no liquid from the outside, while a room whose water stands over the sea still drains out over the
// sill. The area is cut with the span, so the area per metre (what a band passes) stays as it was.
constexpr float kUprightSpan = 0.75f;
void door_edges(Call& c, const State* a, const State* b, int liquid) {
    const State* out = !a->comp ? a : !b->comp ? b : nullptr;
    if (!out) return;
    const float game_bottom = c.bottom, game_top = c.top;
    const float span = game_top - game_bottom - 0.25f;  // the corners' height range
    if (!(span > 0.f)) return;
    const float f = fminf(span / kUprightSpan, 1.f);
    const float sill = game_bottom + 0.25f * f, lid = game_top - 0.125f * f, margin = 0.05f * f;
    // lid - sill = span + 0.25 - 0.375 f >= 0.25 (f < 1) or span - 0.125 >= 0.625 (f = 1)
    c.bottom = sill, c.top = lid;
    if (!liquid) return;
    g_stats.door_narrowed.fetch_add(1, std::memory_order_relaxed);
    if (f < 1.f) g_stats.door_short.fetch_add(1, std::memory_order_relaxed);
    const float sea = out->level;
    const char* what = nullptr;
    if (sea > game_bottom && sea <= sill) {
        g_stats.door_sill_dry.fetch_add(1, std::memory_order_relaxed);
        what = "the sill keeps it out";
    } else if (sea > sill && sea < sill + margin) {
        g_stats.door_blocked.fetch_add(1, std::memory_order_relaxed);
        what = "the 5 cm rule keeps it out";
        c.edge_factor = (lid - sea) / (lid - sill), c.bottom = sea;  // lid - sea > 0.2: the span stays open
    } else if (sea >= sill + margin) {
        g_stats.door_over.fetch_add(1, std::memory_order_relaxed);
        what = "the sea is over the sill (it can come in)";
    }
    if (what && line_due(g_next_door_line)) {
        const State* room = out == a ? b : a;
        swlog("sea door: game's edges %.2f..%.2f, sill %.2f, top %.2f (upright x%.2f), sea %.2f, room level %.2f: %s",
              game_bottom, game_top, sill, lid, f, sea, room->level, what);
    }
}

// Dry decks in the door hook. The hook only gets the room and the opening's edges, so the door is found among the
// room's sea doors by its edges (its corners through the live matrix, as the door pass computes them). Two doors of
// one room at the same height (port and starboard) both match; the lower rim counts.
// Returns how many the room has (more than max: only max are copied). Views older than kViewMs are ignored: a body
// that stops ticking (gone, or a new one at the same room address) must not lend its doors.
int dry_views(uintptr_t room, DoorView* out, int max, uint64_t now) {
    std::lock_guard<std::mutex> lock(g_pub_lock);
    auto it = g_pub.find(room);
    if (it == g_pub.end() || older_than(now, it->second.seen, kViewMs)) return 0;
    int n = 0;
    for (const DoorView& v : it->second.doors)
        if (n < max) out[n] = v, ++n;
    return int(it->second.doors.size());
}
// Debug: a line when a door's state flips, at most every 2 s per door.
void dry_flip(const DoorView& v, bool dry, float sill, float rim, float margin, float sea) {
    if (!g_debug) return;
    const uint64_t now = GetTickCount64();
    uint32_t muted = 0;
    {
        std::lock_guard<std::mutex> lock(g_pub_lock);
        Flip& f = g_flips.try_emplace(v.item, Flip{int8_t(-1), 0, 0}).first->second;
        if (f.dry == int8_t(dry)) return;
        f.dry = int8_t(dry);
        if (now < f.at + 2000) { ++f.muted; return; }
        muted = f.muted, f.muted = 0, f.at = now;
    }
    swlog("dry deck: door %d (body %p): sill %.2f, rim %.2f (margin %.2f), sea %.2f: %s%s", v.index,
          reinterpret_cast<void*>(v.w - kBodyW), sill, rim, margin, sea,
          dry ? "the sea is under the rim, kept out" : "the sea is over the rim, it can come in",
          muted ? " (flipped more often than logged)" : "");
}
void dry_deck(Call& c, const State* a, const State* b, float game_bottom, float game_top) {
    const State* out = !a->comp ? a : !b->comp ? b : nullptr;
    if (!out) return;
    const State* room = out == a ? b : a;
    const float sea = out->level;
    if (!(sea > c.bottom) || !room->comp) return;   // nothing would come in anyway
    DoorView v[kMaxViews];
    const int n = dry_views(room->comp, v, kMaxViews, GetTickCount64());
    if (!n) return;
    if (n > kMaxViews) { g_stats.deck_unknown.fetch_add(1, std::memory_order_relaxed); return; }
    int matched = 0, first = -1;
    bool open = false, usable = true;
    float limit = 1e30f, rim_shown = 0.f, margin_shown = 0.f;
    for (int i = 0; i < n; ++i) {
        double u[4];
        if (!read_up_guarded(v[i].w, u)) return;
        double lo = 1e300, hi = -1e300;
        for (int k = 0; k < 4; ++k) {
            const double y = u[0] * v[i].corner[k][0] + u[1] * v[i].corner[k][1] + u[2] * v[i].corner[k][2] + u[3];
            lo = std::min(lo, y), hi = std::max(hi, y);
        }
        if (fabs(lo - 0.125 - game_bottom) > 0.02 || fabs(hi + 0.125 - game_top) > 0.02) continue;
        ++matched;
        if (first < 0) first = i;
        if (v[i].state == kDeckOpen) { open = true; continue; }
        const double tilt = tilt_since(u, v[i].u);
        if (v[i].state != kDeckRim || tilt > kStaleTilt) { usable = false; continue; }
        const double rim = u[0] * v[i].rim_p[0] + u[1] * v[i].rim_p[1] + u[2] * v[i].rim_p[2] -
                           0.125 * (fabs(u[0]) + fabs(u[1]) + fabs(u[2])) + u[3];
        const float margin = kRimMargin + v[i].len * float(tilt);
        if (float(rim) - margin < limit) limit = float(rim) - margin, rim_shown = float(rim), margin_shown = margin, first = i;
    }
    if (!matched) { g_stats.deck_unknown.fetch_add(1, std::memory_order_relaxed); return; }
    if (open) { g_stats.deck_open.fetch_add(1, std::memory_order_relaxed); return; }
    if (!usable) { g_stats.deck_unknown.fetch_add(1, std::memory_order_relaxed); return; }
    const bool dry = sea < limit;
    dry_flip(v[first], dry, c.bottom, rim_shown, margin_shown, sea);
    if (!dry) { g_stats.deck_wet.fetch_add(1, std::memory_order_relaxed); return; }
    g_stats.deck_dry.fetch_add(1, std::memory_order_relaxed);
    // As the 5 cm rule: the opening starts at the sea, so no band has the sea's water in it; the area is cut with the
    // span to keep the area per metre. Sea at the top: nothing moves.
    if (c.top - sea > 0.05f) c.edge_factor *= (c.top - sea) / (c.top - c.bottom), c.bottom = sea;
    else c.edge_factor = 0.f;
}

// The opening's edges: door sills, dry decks, hole mouths. `pre` (pre_space_dlc): a door that door_edges leaves alone
// (between two rooms, or door_sill=0) gets the 2023 game's edges, its corners (top at least bottom + 0.1) instead of
// the corners -/+ 0.125.
void shape(Call& c, State* a, State* b, int liquid, bool pre) {
    const HoleCtx* h = c.kind == Kind::hole ? t_hole : nullptr;
    const float game_bottom = c.bottom, game_top = c.top;
    if (c.kind == Kind::door && g_door_sill) door_edges(c, a, b, liquid);
    if (pre && c.kind == Kind::door && c.bottom == game_bottom && c.top == game_top)
        c.bottom = game_bottom + 0.125f, c.top = fmaxf(game_top - 0.125f, c.bottom + 0.1f);
    if (c.kind == Kind::door && liquid && g_dry.load(std::memory_order_relaxed))
        dry_deck(c, a, b, game_bottom, game_top);
    const float bottom = c.bottom, top = c.top;
    // Hole mouths: the pair only meets where both sides' faces are, so water from either side has to stand over the
    // higher of the two mouths' bottoms, and the opening ends at the lower of their tops.
    if (h && g_mouths.load(std::memory_order_relaxed)) {
        const Mouth* ma = mouth_of(*h, a->comp);
        const Mouth* mb = mouth_of(*h, b->comp);
        if (ma && mb && ma->known && mb->known) {
            float nb = fminf(fmaxf(fmaxf(ma->lo, mb->lo), bottom), top);
            float nt = fminf(fmaxf(fminf(ma->hi, mb->hi), bottom), top);
            if (nt < nb + 0.1f) {  // the game's own minimum span
                nt = nb + 0.1f;
                if (nt > top) nt = top, nb = fmaxf(bottom, top - 0.1f);
            }
            if (nb > bottom + 1e-3f || nt < top - 1e-3f) {
                c.bottom = nb, c.top = nt;
                if (liquid) {
                    g_stats.narrowed.fetch_add(1, std::memory_order_relaxed);
                    const State* out = !a->comp ? a : !b->comp ? b : nullptr;
                    const bool dry = out && out->level > bottom && out->level <= nb;
                    if (dry) g_stats.kept_dry.fetch_add(1, std::memory_order_relaxed);
                    if (line_due(g_next_mouth_line))
                        swlog("mouth: hole box %.2f..%.2f, %s mouth %.2f..%.2f, %s mouth %.2f..%.2f -> %.2f..%.2f%s "
                              "(levels %.2f / %.2f)",
                              bottom, top, a->comp ? "room" : "sea", ma->lo, ma->hi, b->comp ? "room" : "sea", mb->lo,
                              mb->hi, nb, nt, dry ? ": the sea stays out" : "", a->level, b->level);
                }
            }
        }
    }
}

void prepare(Call& c, State* a, State* b, int liquid) {
    const HoleCtx* h = c.kind == Kind::hole ? t_hole : nullptr;
    shape(c, a, b, liquid, false);
    // doors=0 with door_sill=1: the door gets its edges and keeps the game's speed, out of the fill-time limit.
    const bool rate = c.kind != Kind::door || g_doors;
    if (g_vanilla || !rate) c.scale = 1.f;
    else if (c.kind == Kind::door) c.scale = door_scale(c.area);
    else c.scale = hole_scale(c.area, h);
    float factor = 1.f;
    if (!liquid) {
        factor = t_gas_factor;
        t_gas_factor = 1.f;
    } else if (rate && c.top > c.bottom) {
        const float l1 = fminf(fmaxf(fminf(a->level, b->level), c.bottom), c.top);
        const float l2 = fminf(fmaxf(fmaxf(a->level, b->level), c.bottom), c.top);
        // 0.5.0's 10 m head cap: deeper than that it flowed as at 10 m.
        const float head = fmaxf(a->level, b->level) - l1;
        if (!g_vanilla && head > kMaxHead) factor = sqrtf(kMaxHead / head);
        if (g_min_fill_s > 0.f) {
            // What the game will move before its own limits, from its own band function on the same cuts as 0x377d40.
            const float scaled = c.area * c.scale * factor * c.edge_factor, per_m = scaled / (c.top - c.bottom);
            float acc[4] = {0.f, 0.f, 0.f, 0.f};
            g_band(a, b, c.bottom, l1, per_m, 1, acc);
            g_band(a, b, l1, l2, per_m, 1, acc);
            g_band(a, b, l2, c.top, per_m, 1, acc);
            const float net = acc[0];
            const State* dest = net > 0.f ? b : a;
            if (dest->comp && net != 0.f && net == net) {
                const Fluid f = read_fluid(dest->comp + kCompContents);
                if (f.ok) {
                    const float want = fabsf(net);
                    float left = 0.f;
                    c.reserved = budget_reserve(dest->comp, f.cap, want, left);
                    c.res_comp = dest->comp, c.res_into_b = dest == b;
                    if (c.reserved < want) {
                        const float clamp = c.reserved / want;
                        g_stats.clamps.fetch_add(1, std::memory_order_relaxed);
                        if (clamp == 0.f) g_stats.clamp_zero.fetch_add(1, std::memory_order_relaxed);
                        if (line_due(g_next_clamp_line))
                            swlog("fill cap: %s into a room of %.0f that may take %.2f more this tick; the game would "
                                  "move %.2f (x%.4f of its flow): x%.3f of that",
                                  c.kind == Kind::door ? "door" : "hole", f.cap, fmaxf(left, 0.f), want,
                                  c.scale * factor, clamp);
                        factor *= clamp;
                    }
                }
            }
        }
    }
    if (liquid) t_gas_factor = factor;  // air leaves in step with the water that comes in
    c.area *= c.scale * factor * c.edge_factor;
}

// ---- pre_space_dlc: the 2023 rules in place of the game's liquid transfer ----
// Level-based, no pressure, no air (the 2023-06-21 exe's rules):
// - The side whose water stands higher gives, if its water is over the opening's bottom (the sill, or a hole's mouth).
// - Doors: w x h x 15.625 / 60 per tick, times the part of the opening under the higher water.
// - Holes: 0.0003 per tick per face on the giving side, split over the group's other sides.
// - At most what the giver holds and what the taker has free. Room to room at most half of what evens the two levels;
//   from the sea at most what brings the room to the sea level (or fills it, if the sea is over its top); to the sea at
//   most what brings the room down to the sea level or the sill. So a holed or door-open room fills to the sea level.
// - Air: none in the 2023 game. Water coming into a room takes out air in step with the space it fills, and water
//   leaving gives it back, so each room keeps its air pressure and trapped air never stops the water. (The game's own
//   gas call for the same pair still runs, unscaled, and can only move air: nothing here reads pressure.)
// Amounts move the way the game's transfer applies them: each liquid kind in proportion to the giver's mix, totals
// summed again, the taker's +0x44 / +0x48 mixed toward the giver's by moved / taker capacity, *moved / out2 / out3 as
// the game fills them, and both states rebuilt with 0x377780. The game's per-room accumulators (+0x38..+0x40, the
// full-room solve) are left alone: nothing in this preset uses that pressure.
struct PreSide {
    float* amount;
    uintptr_t contents;
    float cap, liquid, gas, per_m, high;
};
bool pre_side(const State* s, PreSide& o) {
    if (!s->contents) return false;
    o.contents = s->contents;
    o.amount = reinterpret_cast<float*>(s->contents + kAmounts);
    o.cap = *reinterpret_cast<const float*>(s->contents + kCap);
    o.liquid = o.gas = 0.f;
    for (int t = 0; t < kTypes; ++t) {
        float v = o.amount[t];
        if (!(v > -1.f) || !(v < 1e9f)) return false;   // NaN, huge or clearly broken
        v = fmaxf(v, 0.f);                               // a tiny negative from a race or a pump counts as empty
        if ((kGasMask >> t) & 1) o.gas += v;
        else o.liquid += v;
    }
    o.per_m = 0.f, o.high = 1e30f;
    if (!s->comp) return true;
    if (!(o.cap > 1.f) || !(o.cap < 1e9f)) return false;
    const float lo = *reinterpret_cast<const float*>(s->comp + kRoomLow);
    o.high = *reinterpret_cast<const float*>(s->comp + kRoomHigh);
    const float h = fmaxf(0.01f, o.high - lo);
    if (!(h < 1e5f)) return false;
    o.per_m = o.cap / h;   // the box level: liquid per metre
    return true;
}
void pre_sum(uintptr_t contents) {
    const float* a = reinterpret_cast<const float*>(contents + kAmounts);
    float sum = 0.f;
    for (int t = 0; t < kTypes; ++t) sum += a[t];
    *reinterpret_cast<float*>(contents + kTotal) = sum;
}
// Returns false if it read nonsense before writing anything (the call is then skipped this tick). `delta` = the signed
// amount moved (positive a -> b).
bool pre_move(const Call& c, State* a, State* b, float* moved, float* out2, float* out3, float& delta) {
    delta = 0.f;
    if (!(c.edge_factor > 0.f) || !(c.top > c.bottom)) return true;   // a dry deck with the sea at the door's top
    const bool a_gives = a->level > b->level;
    State* src = a_gives ? a : b;
    State* dst = a_gives ? b : a;
    const float hi = src->level, lo = dst->level;
    if (!(hi > lo) || !(hi > c.bottom)) return true;
    PreSide s, d;
    if (!pre_side(src, s) || !pre_side(dst, d)) return false;
    if (!(s.liquid > 0.f)) return true;
    float rate, cov = 1.f;
    if (c.kind == Kind::door) {
        float wh = floorf(c.game_area / kGameDoorArea + 0.5f);
        if (!(wh >= 1.f)) wh = 1.f;
        cov = fminf(fmaxf((hi - c.bottom) / (c.top - c.bottom), 0.f), 1.f);
        rate = wh * kOldDoorRate * cov;
    } else {
        const HoleCtx* h = t_hole;
        const Mouth* m = h ? mouth_of(*h, src->comp) : nullptr;
        float faces = m && m->faces ? float(m->faces) : floorf(c.game_area / kGameFaceArea + 0.5f);
        if (!(faces >= 1.f)) faces = 1.f;
        const int others = h && h->n > 2 ? h->n - 1 : 1;
        rate = faces * kOldFaceRate / float(others);
    }
    float amt = fminf(rate, s.liquid);
    if (dst->comp) amt = fminf(amt, fmaxf(0.f, d.cap - d.liquid));
    if (src->comp && dst->comp) {
        amt = fminf(amt, 0.5f * (hi - lo) / (1.f / s.per_m + 1.f / d.per_m));   // half of what evens the levels
        amt = fminf(amt, (hi - c.bottom) * s.per_m);                             // not below the sill
    } else if (dst->comp) {
        if (hi < d.high) amt = fminf(amt, 0.5f * (hi - lo) * d.per_m);           // half way to the sea level (2023 exe: 0x3ca851)
    } else {
        amt = fminf(amt, 0.5f * (hi - fmaxf(lo, c.bottom)) * s.per_m);           // half way down to the sea or the sill (2023 exe: 0x3caa22)
    }
    if (!(amt > 1e-7f)) return true;
    // The liquid kinds, in proportion to the giver's mix (as 0x37664a).
    const float d_free = d.cap - d.liquid, s_free = s.cap - s.liquid;
    float done = 0.f, oil = 0.f;
    for (int t = 0; t < kTypes; ++t) {
        if ((kGasMask >> t) & 1) continue;
        const float have = fmaxf(s.amount[t], 0.f);
        const float m = fminf(fmaxf(have * amt / s.liquid, 0.f), have);
        s.amount[t] -= m;
        d.amount[t] += m;
        done += m;
        if ((kOilMask >> t) & 1) oil += m;
    }
    // No air: the taker loses air with the space the water fills, the giver gets it back.
    float air_out = 0.f, air_in = 0.f;
    if (dst->comp && d.gas > 0.f && d_free > 0.f) {
        const float k = fmaxf(0.f, d_free - done) / d_free;
        for (int t = 0; t < kTypes; ++t)
            if ((kGasMask >> t) & 1) air_out += d.amount[t] * (1.f - k), d.amount[t] *= k;
    }
    if (src->comp) {
        if (s.gas > 0.f && s_free >= 1.f) {
            const float k = (s_free + done) / s_free;
            for (int t = 0; t < kTypes; ++t)
                if ((kGasMask >> t) & 1) air_in += s.amount[t] * (k - 1.f), s.amount[t] *= k;
        } else {
            s.amount[kAir] += done / 60.f;   // a room that was full: air at 1 atm into the space the water left
            air_in += done / 60.f;
        }
    }
    pre_sum(s.contents);
    pre_sum(d.contents);
    // The taker's +0x44 / +0x48 move toward the giver's (0x37818b).
    float* sm = reinterpret_cast<float*>(s.contents);
    float* dm = reinterpret_cast<float*>(d.contents);
    const float frac = d.cap > 0.f ? fminf(1.f, done / d.cap) : 1.f;
    dm[kMixA / 4] += (sm[kMixA / 4] - dm[kMixA / 4]) * frac;
    dm[kMixB / 4] += (sm[kMixB / 4] - dm[kMixB / 4]) * frac;
    const float sign = a_gives ? 1.f : -1.f;
    delta = sign * done;
    if (moved) *moved += delta;
    // out2: the game's mean sqrt(dP) over the opening times the part of the flow it moved (the door turns it into the
    // spray's speed at 0x4f008f); here from the head over the opening's bottom.
    if (out2 && rate > 0.f) *out2 += sign * cov * sqrtf(0.0289726f * fmaxf(0.f, hi - fmaxf(lo, c.bottom))) * (done / rate);
    if (out3) *out3 += sign * oil;
    g_state(src);
    g_state(dst);
    const bool door = c.kind == Kind::door;
    (door ? g_stats.pre_door_moves : g_stats.pre_hole_moves).fetch_add(1, std::memory_order_relaxed);
    if (!dst->comp) add_mL(door ? g_stats.pre_door_out_mL : g_stats.pre_hole_out_mL, done);
    else if (src->comp) add_mL(door ? g_stats.pre_door_rr_mL : g_stats.pre_hole_rr_mL, done);
    add_mL(g_stats.pre_air_out_mL, air_out);
    add_mL(g_stats.pre_air_in_mL, air_in);
    return true;
}
// 0 = moved by the 2023 rules, 1 = bad read (nothing written), 2 = faulted. 1 and 2 skip the call: handing it to the
// game would run it at vanilla speed with no sill, dry deck or mouth, and after a fault could move the water twice.
int pre_guarded(Call& c, State* a, State* b, float* moved, float* out2, float* out3, float& delta) {
    __try {
        shape(c, a, b, 1, true);
        return pre_move(c, a, b, moved, out2, out3, delta) ? 0 : 1;
    } GUARDED {
        fault();
        return 2;
    }
}

void spray_guarded(uintptr_t body, uintptr_t side, uint32_t room, float water, float inside, const double* m,
                   const float* off, float area, int& sprayed) {
    __try {
        spray_hole(body, side, room, water, inside, m, off, area, sprayed);
    } GUARDED {
        part_fault(g_spray_faults, g_spray, "the leak spray");
    }
}

void after(const Call& c, State* a, State* b, int liquid, float moved) {
    if (!(moved == moved) || moved == 0.f) return;
    State* src = moved > 0.f ? a : b;
    State* dest = moved > 0.f ? b : a;
    const float v = fabsf(moved);
    if (liquid) {
        if (!src->comp && dest->comp) add_mL(c.kind == Kind::door ? g_stats.door_in_mL : g_stats.hole_in_mL, v);
        if (dest->comp) t_flooded = dest->comp;
        const HoleCtx* h = c.kind == Kind::hole ? t_hole : nullptr;
        if (h && !src->comp && dest->comp && g_spray.load(std::memory_order_relaxed)) {
            const Mouth* m = mouth_of(*h, dest->comp);
            if (m && m->side) {
                int* count = nullptr;
                for (auto& e : t_sprayed) if (e.first == dest->comp) count = &e.second;
                if (!count) t_sprayed.emplace_back(dest->comp, 0), count = &t_sprayed.back().second;
                const float area = c.game_area / kGameFaceArea * kOldFaceArea;
                spray_guarded(h->body, m->side, m->index, src->level, dest->level, h->m, h->off, area, *count);
            }
        }
    } else if (src->comp && src->comp == t_flooded && g_air_back.load(std::memory_order_relaxed)) {
        // Air left the room through the opening its water came in by this tick. The pressure to give it back later:
        // the outside air at that opening (0x376a10: (1 - max(mid, sea) x 2.24138e-5)^5.3595), or 1 atm room to room.
        float target = 1.f;
        if (!dest->comp) {
            const float y = fmaxf(0.5f * (c.bottom + c.top), dest->level);
            target = y > 0.f ? powf(fmaxf(1.f - y * 2.24138e-5f, 0.f), 5.3595f) : 1.f;
            target = fminf(fmaxf(target, 0.5f), 1.f);
        }
        mark_vented(src->comp, target);
    }
}

bool prepare_guarded(Call& c, State* a, State* b, int liquid) {
    __try {
        prepare(c, a, b, liquid);
        return true;
    } GUARDED {
        fault();
        return false;
    }
}
void after_guarded(const Call& c, State* a, State* b, int liquid, float moved) {
    __try {
        after(c, a, b, liquid, moved);
        maybe_log();
    } GUARDED {
        fault();
    }
}

// Doors and holes are told apart by where the game calls from. A call from anywhere else (another mod's thunk in front
// of ours) is passed through; if that is all we ever see, the mod says so instead of claiming to work.
void count_call(Kind kind) {
    if (kind != Kind::other) {
        g_known_total.fetch_add(1, std::memory_order_relaxed);
        if (!g_status_set.exchange(true)) {
            // The SDK sets a plain "OK" after setup; the preset goes into the status here, once the game calls us.
            if (g_pre) mod_status("OK - preset pre_space_dlc (the 2023 rules: slow holes, rooms fill to sea level, no air)");
            else if (g_vanilla) mod_status("OK - preset vanilla (the game's speeds plus hole mouths, spray, air returns)");
            else mod_status("OK - preset %s (doors x%.2f, holes x%.3f of the game's flow)", g_preset,
                            double(door_scale(4.f * kGameDoorArea)), double(hole_scale(kGameFaceArea, nullptr)));
        }
        return;
    }
    if (g_other_total.fetch_add(1, std::memory_order_relaxed) + 1 == 5000 &&
        !g_known_total.load(std::memory_order_relaxed)) {
        swlog("5000 flooding transfers came from code this mod doesn't know and none from the game's doors or holes: "
              "probably another mod hooks the game's transfer (rva %llx) in front of this one. Speeds are the game's.",
              static_cast<unsigned long long>(kMoveRva));
        mod_status("Not active: another mod's hook sits in front of the flooding transfer (see real_flooding.log)");
    }
}

__declspec(noinline) void __fastcall move_detour(State* a, State* b, float bottom, float top, float area, int liquid,
                                                 float* moved, float* out2, float* out3) {
    const uintptr_t ret = reinterpret_cast<uintptr_t>(_ReturnAddress()) - g_base;
    if (!g_ready.load(std::memory_order_relaxed) || !a || !b) {
        g_move(a, b, bottom, top, area, liquid, moved, out2, out3);
        return;
    }
    Kind kind = Kind::other;
    if (ret == g_ret_door_liquid || ret == g_ret_door_gas) kind = Kind::door;
    else if (ret == g_ret_hole_liquid || ret == g_ret_hole_gas) kind = Kind::hole;
    Call c = make_call(kind, bottom, top, area);
    count_call(kind);
    if (liquid) t_flooded = 0;
    bool act = c.kind == Kind::door ? g_doors || g_door_sill || g_dry.load(std::memory_order_relaxed)
                                    : c.kind == Kind::hole ? g_holes : false;
    (c.kind == Kind::door ? g_stats.door_calls : c.kind == Kind::hole ? g_stats.hole_calls : g_stats.other_calls)
        .fetch_add(1, std::memory_order_relaxed);
    // pre_space_dlc: door / hole liquid calls move water by the 2023 rules instead of the game's transfer; their gas
    // calls go to the game as they are (edges and area unchanged). doors=0 / hull_holes=0 leave that kind to the
    // normal path below (the game's speed).
    if (g_pre && ((c.kind == Kind::door && g_doors) || (c.kind == Kind::hole && g_holes))) {
        if (liquid) {
            float delta = 0.f;
            const int r = pre_guarded(c, a, b, moved, out2, out3, delta);
            if (r == 0) after_guarded(c, a, b, 1, delta);
            else g_stats.pre_skipped.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        g_move(a, b, bottom, top, area, liquid, moved, out2, out3);
        return;
    }
    if (act && !prepare_guarded(c, a, b, liquid)) {
        if (c.res_comp) budget_settle(c.res_comp, c.reserved, 0.f);
        c = make_call(kind, bottom, top, area), act = false;
    }
    if (act && liquid) {
        (c.kind == Kind::door ? g_stats.door_scale_bits : g_stats.hole_scale_bits)
            .store(fbits(c.scale), std::memory_order_relaxed);
    }
    const float before = moved ? *moved : 0.f;
    // Area 0 (the fill cap is used up): the game would move nothing (acc[0] = 0 exits at 0x37646c before any write),
    // but it divides by the area first, so it isn't called.
    if (!(c.area > 0.f) && act) {
        if (c.res_comp) budget_settle(c.res_comp, c.reserved, 0.f);
        return;
    }
    g_move(a, b, c.bottom, c.top, c.area, liquid, moved, out2, out3);
    if (!moved || c.kind == Kind::other) return;
    const float delta = *moved - before;
    if (liquid && g_min_fill_s > 0.f) {
        // What came into the room the budget was reserved for (or, unclamped, into whichever room took water).
        if (c.res_comp) {
            const float in = (delta > 0.f) == c.res_into_b && delta == delta ? fabsf(delta) : 0.f;
            budget_settle(c.res_comp, c.reserved, in);
        } else if (delta == delta && delta != 0.f) {
            const uintptr_t dest = delta > 0.f ? b->comp : a->comp;
            if (dest) budget_settle(dest, 0.f, fabsf(delta));
        }
    }
    after_guarded(c, a, b, liquid, delta);
}

// ---- the hole group hook: mouths for the transfers of this group ----
bool hole_context_guarded(uintptr_t body, uintptr_t group, float bottom, float top, HoleCtx& h) {
    __try {
        return hole_context(body, group, bottom, top, h);
    } GUARDED {
        part_fault(g_mouth_faults, g_mouths, "the hole mouths");
        return false;
    }
}
void __fastcall group_detour(void* body, void* group, void* outside, float bottom, float top, void* pos, void* a7,
                             uint32_t a8) {
    HoleCtx ctx;
    HoleCtx* prev = t_hole;
    bool ok = false;
    if (g_ready.load(std::memory_order_relaxed) && g_holes && body && group && g_mouth_faults.load() < 3)
        ok = hole_context_guarded(reinterpret_cast<uintptr_t>(body), reinterpret_cast<uintptr_t>(group), bottom, top,
                                  ctx);
    t_hole = ok ? &ctx : nullptr;
    t_gas_factor = 1.f;
    t_flooded = 0;
    g_group(body, group, outside, bottom, top, pos, a7, a8);
    t_hole = prev;
}

// ---- end of a body's tick: budgets start over, air returns ----
bool read_rooms_guarded(uintptr_t body, std::vector<uintptr_t>& rooms) {
    __try {
        return read_rooms(body, rooms);
    } GUARDED {
        part_fault(g_air_faults, g_air_back, "air returns");
        return false;
    }
}
void air_back_guarded(const std::vector<uintptr_t>& rooms) {
    __try {
        air_back(rooms);
    } GUARDED {
        part_fault(g_air_faults, g_air_back, "air returns");
    }
}
void body_tick_done(uintptr_t body) {
    thread_local std::vector<uintptr_t> rooms;
    if (!read_rooms_guarded(body, rooms)) return;
    if (g_end_hook && g_min_fill_s > 0.f) budget_restart(rooms);
    if (g_air_back.load(std::memory_order_relaxed)) air_back_guarded(rooms);
}

// The body's hole pass (vehicle thread). Without the end hook air_returns runs after it, as in 0.6.0's first build.
void __fastcall body_detour(void* body, void* a2, void* a3, void* world, void* a5, uint32_t a6) {
    t_sprayed.clear();
    g_body(body, a2, a3, world, a5, a6);
    if (!g_end_hook && g_ready.load(std::memory_order_relaxed) && g_air_back.load(std::memory_order_relaxed) && body)
        body_tick_done(reinterpret_cast<uintptr_t>(body));
}
// 0x4effd0(body+0x6e0, ...): the body's door job has been waited for and its hole pass is done.
// dry_tick only reads game memory through its own guards; this one is for the mod's own mistakes. A fault here may
// leave a body's bytes half built, so dry_decks switches off for good.
void dry_tick_guarded(uintptr_t body) {
    __try {
        dry_tick(body);
    } GUARDED {
        g_dry_faults.store(3);
        if (g_dry.exchange(false)) swlog("dry decks faulted at the end of a body's tick; dry_decks is off, flooding carries on");
    }
}
void __fastcall end_detour(void* w, void* a2, void* a3, void* a4, void* a5, void* a6, void* a7, void* a8, void* a9,
                           void* a10) {
    if (g_ready.load(std::memory_order_relaxed) && w) {
        body_tick_done(reinterpret_cast<uintptr_t>(w) - kBodyW);
        if (g_dry.load(std::memory_order_relaxed)) dry_tick_guarded(reinterpret_cast<uintptr_t>(w) - kBodyW);
    }
    g_end(w, a2, a3, a4, a5, a6, a7, a8, a9, a10);
}

bool checks_pass(const Check* list, size_t n, const char* what) {
    for (size_t i = 0; i < n; ++i) {
        if (!addr_find::same(uint32_t(list[i].rva), list[i].b, list[i].len)) {
            swlog("code at rva %llx doesn't match: %s", static_cast<unsigned long long>(list[i].rva), what);
            return false;
        }
    }
    return true;
}
template <size_t N> bool checks_pass(const Check (&list)[N], const char* what) { return checks_pass(list, N, what); }

bool install_hook() {
    if (!g_ready) return false;  // switched off in setup(): the SDK then reports that nothing could be installed
    // Again here: another mod may have changed the game code after our setup ran.
    if (!checks_pass(kChecks, "off")) {
        g_ready = false;
        mod_status("Off: the game's flooding code isn't what this version was made for (see real_flooding.log)");
        return false;
    }
    if (g_pre && !checks_pass(kPreChecks, "pre_space_dlc can't run on this game version, using balanced")) {
        g_pre = false, g_preset = "balanced", g_min_fill_s = 5.f;
        g_air_back = g_air_setting;
        // setup() decided the end-of-tick hook with pre_space_dlc's settings; balanced wants it for budgets + air.
        if (!g_end_hook)
            g_end_hook = checks_pass(kEndChecks, "no end-of-tick hook: fill budgets restart by a 50 ms timer, air "
                                                 "returns run after the hole pass");
    }
    if (!hook_rva(kMoveRva, reinterpret_cast<void*>(&move_detour), reinterpret_cast<void**>(&g_move))) {
        g_ready = false;
        mod_status("Off: couldn't hook the game's flooding code (see real_flooding.log)");
        swlog("hook at rva %llx failed", static_cast<unsigned long long>(kMoveRva));
        return false;
    }
    if (g_holes && g_mouths &&
        !hook_rva(kGroupRva, reinterpret_cast<void*>(&group_detour), reinterpret_cast<void**>(&g_group))) {
        g_mouths = false, g_spray = false;
        swlog("hook at rva %llx failed: no hole mouths or leak spray, the speeds carry on",
              static_cast<unsigned long long>(kGroupRva));
    }
    if (g_end_hook &&
        !hook_rva(kEndRva, reinterpret_cast<void*>(&end_detour), reinterpret_cast<void**>(&g_end))) {
        g_end_hook = false;
        g_dry = false;
        swlog("hook at rva %llx failed: fill budgets restart by a 50 ms timer, air returns run after the hole pass, "
              "no dry decks", static_cast<unsigned long long>(kEndRva));
    }
    if (((g_air_back && !g_end_hook) || g_spray) &&
        !hook_rva(kBodyRva, reinterpret_cast<void*>(&body_detour), reinterpret_cast<void**>(&g_body))) {
        if (!g_end_hook) g_air_back = false;
        g_spray = false;
        swlog("hook at rva %llx failed: no leak spray%s, the speeds carry on", static_cast<unsigned long long>(kBodyRva),
              g_end_hook ? "" : " or air returns");
    }
    if (g_spray && !hook_rva(kMgrTickRva, reinterpret_cast<void*>(&mgr_tick_detour),
                             reinterpret_cast<void**>(&g_mgr_tick))) {
        g_spray = false;
        swlog("hook at rva %llx failed: no leak spray, flooding carries on",
              static_cast<unsigned long long>(kMgrTickRva));
    }
    return true;
}
HookRegistrar g_reg{{"real flooding transfer", false, &install_hook}};

bool setting_number(const wchar_t* name, double lo, double hi, float& out) {
    std::wstring v;
    if (swml2::setting(L"flooding", name, v) != SWML_OK || v.empty()) return false;
    const double d = _wtof(v.c_str());
    if (!(d >= lo && d <= hi)) {
        swlog("setting %ls='%ls' is not between %g and %g; keeping %g", name, v.c_str(), lo, hi, double(out));
        return false;
    }
    out = float(d);
    return true;
}
// The flags are schema bools: the SWML 4.9 launcher writes true/false, older launchers and hand edits 1/0.
// Anything else is logged and keeps the default.
void setting_flag(const wchar_t* name, bool& out) { out = swml2::boolean(L"flooding", name, out); }

bool setup() {
    g_base = game_base();
    LARGE_INTEGER f;
    QueryPerformanceFrequency(&f);
    g_qpf = f.QuadPart > 0 ? f.QuadPart : 1;
    const int missing = addr_find::init(game_addrs::kRecipes, game_addrs::kChecks,
                                        [](const char* name) { swlog("not found on this build: %s", name); });
    swlog("game build %08x; addresses found at run time (reference build %08x), %d of %zu not found", game_build(),
          game_addrs::kRefBuild, missing, std::size(game_addrs::kRecipes));
    if (dedicated_server()) {
        g_server = true;
        swlog("dedicated server: no leak spray");
    }
    g_ret_door_liquid = rva_here(kRetDoorLiquid), g_ret_door_gas = rva_here(kRetDoorGas);
    g_ret_hole_liquid = rva_here(kRetHoleLiquid), g_ret_hole_gas = rva_here(kRetHoleGas);
    const char* off = "Off: this game version's flooding code isn't the one Real Flooding 0.8 was made for (see real_flooding.log)";
    if (!checks_pass(kChecks, "off")) return mod_status("%s", off), true;
    // The transfer, its band function and the four calls' return addresses: not all covered by a byte check.
    for (uintptr_t rva : {kMoveRva, kBandRva, kRetDoorLiquid, kRetDoorGas, kRetHoleLiquid, kRetHoleGas})
        if (!rva_here(rva)) {
            swlog("code at rva %llx wasn't found on this build: off", static_cast<unsigned long long>(rva));
            return mod_status("%s", off), true;
        }
    for (const FloatCheck& c : kFloats)
        if (!live(c.rva) || *reinterpret_cast<const float*>(live(c.rva)) != c.v) {
            swlog("constant at rva %llx isn't %g: off", static_cast<unsigned long long>(c.rva), double(c.v));
            return mod_status("%s", off), true;
        }
    std::wstring v;
    if (swml2::setting(L"flooding", L"preset", v) == SWML_OK && !v.empty()) {
        if (v == L"realistic") g_preset = "realistic", g_hole_speed = 1.f;
        else if (v == L"vanilla") g_preset = "vanilla", g_vanilla = true, g_min_fill_s = 0.f;
        else if (v == L"custom") {
            g_preset = "custom";
            setting_number(L"speed", 0.01, 100.0, g_speed);
            setting_number(L"hole_speed", 0.0001, 100.0, g_hole_speed);
            setting_number(L"min_fill_seconds", 0.0, 3600.0, g_min_fill_s);
        } else if (v == L"pre_space_dlc") {
            bool ok = checks_pass(kPreChecks, "pre_space_dlc can't run on this game version, using balanced");
            constexpr uintptr_t kLevelSpanRva = 0xc7c3e4;   // 0.01
            if (ok && (!live(kLevelSpanRva) || *reinterpret_cast<const float*>(live(kLevelSpanRva)) != 0.01f)) {
                swlog("constant at rva %llx isn't 0.01: pre_space_dlc can't run on this game version, using balanced",
                      static_cast<unsigned long long>(kLevelSpanRva));
                ok = false;
            }
            if (ok && !live(kStateRva)) {
                swlog("code at rva %llx wasn't found on this build: pre_space_dlc can't run on this game version, "
                      "using balanced", static_cast<unsigned long long>(kStateRva));
                ok = false;
            }
            if (ok) g_preset = "pre_space_dlc", g_pre = true, g_min_fill_s = 0.f;
        } else if (v != L"balanced") swlog("setting preset='%ls' is not a preset; using balanced", v.c_str());
    }
    if (strcmp(g_preset, "custom") != 0) {
        // Someone who set these without preset=custom should learn why they do nothing.
        float sp = 1.f, hs = 0.05f, mf = 5.f;
        setting_number(L"speed", 0.01, 100.0, sp);
        setting_number(L"hole_speed", 0.0001, 100.0, hs);
        setting_number(L"min_fill_seconds", 0.0, 3600.0, mf);
        if (sp != 1.f || hs != 0.05f || mf != 5.f)
            swlog("speed, hole_speed or min_fill_seconds is set, but preset is %s: they only count with preset=custom",
                  g_preset);
    }
    setting_flag(L"debug", g_debug);
    setting_flag(L"doors", g_doors);
    setting_flag(L"hull_holes", g_holes);
    setting_flag(L"door_sill", g_door_sill);
    if (g_door_sill && !checks_pass(kDoorEdgeChecks, "door_sill off, doors keep the game's edges")) g_door_sill = false;
    for (const DoubleCheck& c : kDoorEdgeDoubles)
        if (g_door_sill && (!live(c.rva) || *reinterpret_cast<const double*>(live(c.rva)) != c.v)) {
            swlog("constant at rva %llx isn't %g: door_sill off, doors keep the game's edges",
                  static_cast<unsigned long long>(c.rva), c.v);
            g_door_sill = false;
        }
    bool air = true;
    setting_flag(L"air_returns", air);
    g_air_setting = air;
    g_air_back = air && !g_pre;   // pre_space_dlc has no air to give back
    g_mouths = g_holes && checks_pass(kMouthChecks, "hole mouths off, the game's hole box is used");
    bool dry = true;
    setting_flag(L"dry_decks", dry);
    g_end_hook = (g_air_back || g_min_fill_s > 0.f || dry) &&
                 checks_pass(kEndChecks, "no end-of-tick hook: fill budgets restart by a 50 ms timer, air returns run "
                                         "after the hole pass");
    g_map = checks_pass(kMapChecks, "leak spray can't place particles and dry decks can't find doors' outsides: off");
    if (dry && !(g_end_hook && g_map)) dry = false, swlog("dry decks needs the end-of-tick hook and the room map: off");
    if (dry && !checks_pass(kDryChecks, "dry decks off, doors keep the game's outside")) dry = false;
    g_dry = dry;
    bool spray = false;
    setting_flag(L"leak_spray", spray);
    if (spray && !(g_mouths && g_map)) spray = false, swlog("leak spray needs the hole mouths and the room map: off");
    if (spray && g_server) spray = false, swlog("leak spray: not on a dedicated server (nothing to draw it): off");
    if (spray && !checks_pass(kSprayChecks, "leak spray off")) spray = false;
    if (spray && !(live(kEmitCreateRva) && live(kEmitReleaseRva) && live(kEmitSpawnRva))) {
        spray = false;
        swlog("the game's particle functions weren't found on this build: leak spray off");
    }
    g_emit_create = reinterpret_cast<EmitCreateFn>(live(kEmitCreateRva));
    g_emit_release = reinterpret_cast<EmitReleaseFn>(live(kEmitReleaseRva));
    g_emit_spawn = reinterpret_cast<EmitSpawnFn>(live(kEmitSpawnRva));
    g_band = reinterpret_cast<BandFn>(live(kBandRva));
    g_state = reinterpret_cast<StateFn>(live(kStateRva));
    g_spray = spray && g_holes;
    g_ready = true;
    if (g_pre) {
        swlog("ready: preset pre_space_dlc (the 2023 rules: doors 15.625 per door voxel per second times the covered "
              "part, holes 0.0003 per face per tick, level-based, rooms fill to the sea level, no air; air returns off, "
              "no fill-time limit), doors %d, hull holes %d, hole mouths %d, door sills %d, dry decks %d, leak spray %d, "
              "debug %d, end-of-tick hook %d",
              int(g_doors), int(g_holes), int(g_mouths.load()), int(g_door_sill), int(g_dry.load()),
              int(g_spray.load()), int(g_debug), int(g_end_hook));
        return true;
    }
    swlog("ready: preset %s, doors x%.3f (2x2 hatch; speed %.2f), holes x%.4f (hole_speed %.4f) of the game's flow, "
          "a room fills in no less than %.1f s (0 = no limit), doors %d, hull holes %d, hole mouths %d, air returns %d, "
          "door sills %d, dry decks %d, leak spray %d, debug %d, end-of-tick hook %d",
          g_preset, g_vanilla ? 1.0 : double(door_scale(4.f * kGameDoorArea)), double(g_speed),
          g_vanilla ? 1.0 : double(hole_scale(kGameFaceArea, nullptr)), double(g_hole_speed), double(g_min_fill_s),
          int(g_doors), int(g_holes), int(g_mouths.load()), int(g_air_back.load()), int(g_door_sill),
          int(g_dry.load()), int(g_spray.load()), int(g_debug),
          int(g_end_hook));
    return true;
}
ModSetup registration{setup};
} // namespace

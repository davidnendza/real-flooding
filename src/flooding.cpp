// Real Flooding: air gets out of a flooding room through the same opening the water comes in by.
//
// The game (build 0x6b0b0b98; vault note reference-compartment-flooding-model) treats every opening as one point
// with one pressure on each side, and each tick moves fluid one way only, from the higher pressure to the lower.
// Water coming in squeezes the room's air, the air can't leave through that opening, and once it pushes back as
// hard as the sea the flooding stops: about 4% full for a hole 2 m down.
//
// The rule added here: while the water inside is below the top edge of an opening, and the water on the other side
// (the sea, or the next room) stands higher than the water inside, that much water comes in and the same volume of
// air goes out. The swap leaves the room's pressure alone, so the game's own flow carries on untouched. It ends
// when the water inside reaches the opening's top edge or the level outside; air above the top edge stays trapped.
//
// How:
// - 0x49f440 (body, a2, a3, world, a5, a6) is the game's per-body transfer through openings. We run after it.
// - body+0x220 is a ring of opening groups. Group: ring of sides at +0, voxel bounds (6 ints, 0.25 m) at +0x24.
//   Side: compartment index at +0x18; an index past the compartment count (body+0xf90) means "outside".
// - body+0xf80 is the ring of compartments. Compartment: world height of its lowest and highest point at +0x24 and
//   +0x28 (the game writes them every tick at 0x48dec2), fluid contents at +0x30. The game's own water level for a
//   room is lowest + (highest - lowest) x liquid / capacity (door code, 0x49c9b7), and we use the same.
// - Contents: capacity (litres) at +0x08, 13 fluid amounts at +0x0c, their total at +0x40. Gas is stored 60 to a
//   litre at 1 atm.
// - Sea height comes from the game's own lookup 0x2bdfd0, called the way the transfer function calls it.
//
// Doors and hatches are a second system (vault note reference-door-fluid-transfer): the door ring at body+0xf68,
// moved by the second half of 0x48d5de. That code knows how much of the door is under water on each side, but in
// game an open hatch fully under the sea still stalls with the water inside half way up it (seen 2026-12-05). The
// same swap is applied to every open door: door +0x48 / +0x50 are the two rooms (null = outside), +0x58 the
// component (open flag +0x7a, size in voxels +0x54 / +0x58, linked door +0x70 when +0x79 is set), +0x70.. four
// corner points in the frame of the matrix at body+0x10c0. The game takes door bottom / top as the lowest / highest
// corner -/+ 0.125 m; the swap uses a sill 0.125 m above the lowest corner (see doors()).
//
// Water level: the game's number for a room treats it as a box. The swap uses the room's real shape instead, from the
// body's voxel -> room map (Shape below), so it stops when the water really is at the opening's top edge.
#include "game.h"
#include "hooks.h"
#include "log.h"
#include "sdk.h"
#include "sdk_v2.hpp"

#include <windows.h>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace {
constexpr uint32_t kMadeOnBuild = 0x6b0b0b98;
constexpr uintptr_t kTransferRva = 0x49f440, kSeaRva = 0x2bdfd0;

constexpr uintptr_t kBodyGroups = 0x220, kBodyShape = 0x718, kBodyOffset = 0x720, kBodyComps = 0xf80;
constexpr uintptr_t kBodyDoors = 0xf68, kBodyLocalWater = 0xef8, kBodyDoorMatrix = 0x10c0;
constexpr uintptr_t kDoorRoomA = 0x48, kDoorRoomB = 0x50, kDoorComponent = 0x58, kDoorCorners = 0x70;
constexpr uintptr_t kPartWidth = 0x54, kPartHeight = 0x58, kPartLink = 0x70, kPartLinked = 0x79, kPartOpen = 0x7a;
constexpr uintptr_t kLinkDoor = 0x10;
constexpr uintptr_t kLocalWaterRva = 0x2f75a0;
constexpr uintptr_t kShapeMatrix = 0x18;
constexpr uintptr_t kGroupMin = 0x24, kGroupMax = 0x30, kSideComp = 0x18;
constexpr uintptr_t kCompLow = 0x24, kCompHigh = 0x28, kCompContents = 0x30;
constexpr uintptr_t kCap = 0x08, kAmounts = 0x0c, kTotal = 0x40;
constexpr int kTypes = 13, kSeaWater = 6;
constexpr uint32_t kGasMask = (1u << 3) | (1u << 4) | (1u << 7) | (1u << 10) | (1u << 11) | (1u << 12);
constexpr float kVoxel = 0.25f;
// The body's voxel -> room map (read by the game at 0x491306): eight octrees, one per sign octant, 256 voxels wide,
// root slots at body+0xfa0. A node is 8 child pointers (+8 for the upper half in x, +0x10 in y, +0x20 in z); at
// size 1 it holds a pointer to the room's index. Voxel (i, j, k) has its centre at (i, j, k) x 0.25 m in the frame of
// the matrix at body+0x10c0.
constexpr uintptr_t kBodyVoxelRoots = 0x738 + 0x868;
constexpr int kTreeSize = 256;

// Bytes we rely on, inside the functions (not their entries: other mods hook those). Physics Fixes 0.29 ("breach
// flow") rewrites 0x49f4d1 and 0x49f8b0 in the transfer function and redirects its calls (0x49fa34, 0x49fb51,
// 0x49ff15, 0x49ff20, 0x49ff75), so none of the checks sit on those.
struct Check { uintptr_t rva; uint8_t len; uint8_t b[22]; };
const Check kChecks[] = {
    {0x49f846, 7, {0x41, 0x8b, 0x85, 0x30, 0x02, 0x00, 0x00}},                                // group count
    {0x49f8bc, 11, {0x49, 0x8b, 0x95, 0x18, 0x07, 0x00, 0x00, 0x48, 0x83, 0xc2, 0x18}},       // body matrix
    {0x49f8e2, 9, {0xf3, 0x41, 0x0f, 0x10, 0xa5, 0x20, 0x07, 0x00, 0x00}},                    // body offset
    {0x49f8fd, 5, {0x66, 0x0f, 0x6e, 0x40, 0x24}},                                            // group bounds
    {0x49f911, 5, {0x66, 0x0f, 0x6e, 0x48, 0x28}},
    {0x49f951, 5, {0x66, 0x0f, 0x6e, 0x48, 0x30}},
    {0x49fa6b, 7, {0x41, 0x8b, 0x9d, 0x90, 0x0f, 0x00, 0x00}},                                // compartment count
    {0x49fa97, 3, {0x8b, 0x51, 0x18}},                                                        // side's compartment
    {0x49fab0, 15, {0x49, 0x8b, 0x85, 0x80, 0x0f, 0x00, 0x00, 0x48, 0x8b, 0x0c, 0xd0, 0x48, 0x83, 0xc1, 0x30}},
    // the sea height call's arguments: (world, out, position, out, &height); the function's wave setting
    {0x49fb41, 16, {0x4c, 0x8d, 0x4c, 0x24, 0x70, 0x4c, 0x8d, 0x45, 0x80, 0x48, 0x8d, 0x55, 0xf0, 0x48, 0x8b, 0xce}},
    {0x2bdfe4, 8, {0xf3, 0x0f, 0x10, 0x81, 0xc4, 0x3b, 0x0b, 0x00}},
    // door code: water level from compartment +0x24 / +0x28 / liquid / capacity
    {0x49c9b7, 22, {0x48, 0x8d, 0x48, 0x30, 0xe8, 0x30, 0x11, 0xe5, 0xff, 0x0f, 0x28, 0xd8, 0xf3, 0x0f, 0x5e, 0x58,
                    0x38, 0xeb, 0x03, 0x0f, 0x57, 0xdb}},
    {0x48dec2, 5, {0xf3, 0x0f, 0x11, 0x41, 0x24}},                                            // heights written
    {0x48dee3, 5, {0xf3, 0x0f, 0x11, 0x49, 0x28}},
    // door transfer: component and its open flag, matrix, corners, the two rooms, size, linked door, local water
    {0x48e1a6, 8, {0x49, 0x8b, 0x4f, 0x58, 0x80, 0x79, 0x7a, 0x00}},
    {0x48e1c7, 9, {0xf2, 0x44, 0x0f, 0x10, 0xbe, 0xb0, 0x09, 0x00, 0x00}},
    {0x48e1e2, 6, {0xf3, 0x41, 0x0f, 0x10, 0x57, 0x74}},
    {0x48e4fb, 4, {0x4d, 0x8b, 0x6f, 0x48}},
    {0x48e511, 4, {0x4d, 0x8b, 0x7f, 0x50}},
    {0x48e61c, 19, {0x0f, 0x57, 0xc0, 0xf3, 0x0f, 0x2a, 0x41, 0x58, 0xf2, 0x0f, 0x58, 0xe1, 0x0f, 0x57, 0xc9, 0xf3,
                    0x0f, 0x2a, 0x49}},
    {0x48e695, 4, {0x80, 0x79, 0x79, 0x00}},
    {0x48e69e, 13, {0x48, 0x8b, 0x41, 0x70, 0x48, 0x85, 0xc0, 0x74, 0x3f, 0x80, 0x78, 0x7a, 0x00}},
    {0x48e6c1, 4, {0x48, 0x8b, 0x40, 0x10}},
    {0x48e6d0, 4, {0x4c, 0x8b, 0x78, 0x48}},
    {0x48e7a5, 7, {0x48, 0x8d, 0x8e, 0xc0, 0x07, 0x00, 0x00}},
    {0x2f75a4, 4, {0x80, 0x79, 0x18, 0x00}},
};
// The voxel -> room map; if these differ the mod falls back to the game's own (box) water level.
const Check kMapChecks[] = {
    {0x491364, 8, {0xc7, 0x44, 0x24, 0x20, 0x00, 0x01, 0x00, 0x00}},                          // tree size 256
    {0x4913b1, 16, {0x48, 0x8d, 0x8b, 0x60, 0x08, 0x00, 0x00, 0x89, 0x54, 0x24, 0x38, 0x48, 0x8d, 0x54, 0x24, 0x40}},
    {0x4913d2, 8, {0x8b, 0x00, 0x3b, 0x83, 0x58, 0x08, 0x00, 0x00}},                          // leaf -> room index
    {0x8e15ad, 9, {0x4d, 0x8b, 0x20, 0x4c, 0x8b, 0xea, 0x4d, 0x85, 0xe4}},                    // the tree walk
    {0x8e1633, 5, {0xb8, 0x20, 0x00, 0x00, 0x00}},
};
// Leak spray: the game's own particle code, used to show water coming in through hull holes (vault note
// reference-leak-visuals-particles-damage-draw). The door code makes its spray the same way at 0x49d6a6..0x49d884.
// If these differ only the spray is off.
constexpr uintptr_t kEmitCreateRva = 0x308c50, kEmitSpawnRva = 0x3060f0, kEmitReleaseRva = 0x8ce2d0;
constexpr uintptr_t kMgrTickRva = 0x308f20, kMgrSkip = 0x1238, kEmitCount = 0x48;
constexpr int kDoorSpray = 0x11;
const Check kSprayChecks[] = {
    {0x308c67, 9, {0x49, 0x63, 0xf0, 0x4c, 0x8b, 0xf2, 0x48, 0x8b, 0xf9}},                    // create: its arguments
    {0x308c76, 7, {0x48, 0x81, 0xc1, 0x78, 0x11, 0x00, 0x00}},                                // create: emitter ring
    {0x308cf7, 4, {0x48, 0x6b, 0xce, 0x68}},                                                  // create: definition
    {0x306122, 13, {0x48, 0x8b, 0x02, 0x44, 0x0f, 0x29, 0x54, 0x24, 0x70, 0x48, 0x89, 0x41, 0x60}},  // spawn: position
    {0x306216, 8, {0x48, 0x8b, 0xb4, 0x24, 0x38, 0x01, 0x00, 0x00}},                          // spawn: stack arguments
    {0x308f3e, 7, {0x44, 0x39, 0xb1, 0x88, 0x11, 0x00, 0x00}},                                // manager tick: ring
    {0x308f73, 4, {0x83, 0x79, 0x48, 0x00}},                                                  // manager tick: empty ones
    {0x8ce2ef, 3, {0xff, 0x48, 0x08}},                                                        // release
    {0x8ce327, 5, {0xba, 0x90, 0x00, 0x00, 0x00}},                                            // release: emitter size
    {0x49d760, 8, {0x41, 0x80, 0xbf, 0x38, 0x12, 0x00, 0x00, 0x00}},                          // the skip flag
    {0x49d6c0, 6, {0x41, 0xb8, 0x11, 0x00, 0x00, 0x00}},                                      // door spray's type
};
// Constants of the game's pressure formulas, by address.
struct FloatCheck { uintptr_t rva; float v; };
const FloatCheck kFloats[] = {{0xbb4a88, 8.f}, {0xbb4be8, 60.f}, {0xbb413c, 0.5f}, {0xbb403c, 0.25f},
                              {0xbb4b88, 29.f}, {0xbb3d78, 0.001f}, {0xbb4b98, 30.f}};

using TransferFn = void(__fastcall*)(void*, void*, void*, void*, void*, uint32_t);
using SeaFn = void(__fastcall*)(void* world, void* out_a, const double* pos, void* out_b, float* height);
using LocalWaterFn = bool(__fastcall*)(void* local_water, const double* pos, float* height);
// handle = pointer to {emitter*, int references}; create zeroes *handle and then takes a reference for it.
using EmitCreateFn = void*(__fastcall*)(void* mgr, uintptr_t* handle, int type);
using EmitReleaseFn = void(__fastcall*)(uintptr_t* handle);
using EmitSpawnFn = void(__fastcall*)(void* emitter, const double* pos, const float* vel, const float* box,
                                      const float* vel_scale, const float* axis, const float* side_a,
                                      const float* side_b, float size_a, float size_b);
using MgrTickFn = void(__fastcall*)(void* mgr, void* a2);
EmitCreateFn g_emit_create = nullptr;
EmitReleaseFn g_emit_release = nullptr;
EmitSpawnFn g_emit_spawn = nullptr;
MgrTickFn g_mgr_tick = nullptr;
TransferFn g_transfer = nullptr;
SeaFn g_sea = nullptr;
LocalWaterFn g_local_water = nullptr;
std::atomic<bool> g_ready{false};

// Settings.
float g_speed = 1.f;        // multiplies the flow
float g_hole_speed = 0.05f;  // the same for holes from hull damage: far below true to life, or one hit sinks a hull
float g_min_fill_s = 5.f;
// Preset "pre_space_dlc": the rules of the game before its gas model (read from the 2023-06 exe). Water runs to the
// level on the other side, no air pocket; a door passes 15.625 per voxel of its opening per second whatever the
// depth, a damage hole 0.0003 per block face per tick.
bool g_classic = false;
const char* g_preset = "balanced";   // one opening never fills a room faster than this
bool g_debug = false;
// A room the swap flooded gets its air back when its pressure drops below 1 atm (water pumped out of a room that is
// sealed again), as if the room had a vent. Off: such a room keeps thin air until something opens it.
bool g_air_back = true;

// Show the game's door spray where water comes in through a hull hole.
std::atomic<bool> g_spray{false};

bool g_doors = true, g_breaches = true;
bool g_shapes = false;      // the voxel -> room map checks passed: use each room's real shape for its water level

std::atomic<bool> g_status_set{false};
std::atomic<uint32_t> g_swaps{0}, g_faults{0}, g_logged{0}, g_door_looks{0}, g_hole_looks{0};
std::atomic<uint32_t> g_spray_faults{0}, g_jets_made{0}, g_jets_lost{0};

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

struct Fluid {
    float* amount;  // 13 floats
    float cap, liquid, gas;
    bool ok;
};
Fluid read_fluid(uintptr_t contents) {
    Fluid f{};
    f.amount = reinterpret_cast<float*>(contents + kAmounts);
    f.cap = *reinterpret_cast<const float*>(contents + kCap);
    f.ok = f.cap > 16.f && f.cap < 1e9f;
    for (int t = 0; t < kTypes && f.ok; ++t) {
        const float a = f.amount[t];
        if (!(a >= 0.f) || !(a < 1e9f)) f.ok = false;
        else if ((kGasMask >> t) & 1) f.gas += a;
        else f.liquid += a;
    }
    return f;
}
void write_total(uintptr_t contents) {
    const float* a = reinterpret_cast<const float*>(contents + kAmounts);
    float sum = 0.f;
    for (int t = 0; t < kTypes; ++t) sum += a[t];
    *reinterpret_cast<float*>(contents + kTotal) = sum;
}
// The game's pressure in atm (0x2ed970 x 7.5), for capacity above 8.
float pressure(const Fluid& f) {
    const float space = f.cap - f.liquid;
    const float squeeze = space > 8.f ? 8.f / space : 1.f;
    const float a = f.liquid * 4.f / (f.cap * 60.f), b = f.liquid - (f.cap - 8.f);
    return 7.5f * (f.gas * squeeze + (a > b ? a : b));
}

// A room's shape: its voxels, and how much of the room lies below each height for the body's current tilt.
// The game's own water level treats every room as a box (lowest + height x fill). In a room that isn't one (a hull,
// a room with a trunk going up) that number runs ahead of or behind the water, so the swap would stop early or late.
struct Shape {
    uintptr_t body = 0;
    uint32_t index = 0;
    int32_t box[6] = {};
    float cap = 0.f;
    std::vector<int16_t> vox;        // x, y, z per voxel
    // profile for the tilt it was last built for
    double up[3] = {2, 2, 2};
    float base = 0.f;                // height of bin 0's lower edge, relative to the matrix origin
    size_t lowest = 0;               // the voxel that was lowest when the profile was built
    std::vector<float> below;        // litres below the upper edge of each bin
};
constexpr float kBin = 0.025f;
constexpr int kSpread = 10;          // a voxel is kSpread bins tall

std::mutex g_shapes_lock;
std::unordered_map<uintptr_t, std::shared_ptr<Shape>> g_shape_of;  // by compartment

constexpr size_t kMaxRoomVoxels = 400000;

// Every leaf of the voxel -> room map, sorted into its room's list. One walk serves all rooms of the body.
void walk(uintptr_t slot, int ox, int oy, int oz, int size, std::vector<std::vector<int16_t>>& rooms) {
    const uintptr_t node = *reinterpret_cast<const uintptr_t*>(slot);
    if (!node) return;
    if (size == 1) {
        const uint32_t* leaf = *reinterpret_cast<const uint32_t* const*>(node);
        if (leaf && *leaf < rooms.size()) {
            std::vector<int16_t>& out = rooms[*leaf];
            if (out.size() <= 3 * kMaxRoomVoxels) {  // one past the limit marks the list as cut short
                out.push_back(int16_t(ox)), out.push_back(int16_t(oy)), out.push_back(int16_t(oz));
            }
        }
        return;
    }
    const int half = size / 2;
    for (int c = 0; c < 8; ++c)
        walk(node + ((c & 1) ? 8 : 0) + ((c & 2) ? 0x10 : 0) + ((c & 4) ? 0x20 : 0), ox + ((c & 1) ? half : 0),
             oy + ((c & 2) ? half : 0), oz + ((c & 4) ? half : 0), half, rooms);
}

// The room's shape with its profile for the body's tilt now, or null (then the box level is used).
std::shared_ptr<Shape> shape_of(uintptr_t body, uintptr_t comp, float cap) {
    if (!g_shapes) return nullptr;
    const int32_t* box = reinterpret_cast<const int32_t*>(comp);
    std::shared_ptr<Shape> sh;
    {
        std::lock_guard<std::mutex> lock(g_shapes_lock);
        auto it = g_shape_of.find(comp);
        if (it != g_shape_of.end()) sh = it->second;
    }
    if (!sh || sh->body != body || sh->cap != cap || memcmp(sh->box, box, sizeof sh->box) != 0) {
        // Build every room of this body from one walk of the map: a walk visits the whole vehicle, so one per room
        // would stall a tick on a ship with many rooms.
        Ring comps;
        if (!read_ring(body + kBodyComps, comps, 65536)) return nullptr;
        bool known = false;  // a room that isn't this body's would cost a whole walk on every call
        for (uint32_t i = 0; i < comps.count && !known; ++i) known = ring_at(comps, i) == comp;
        if (!known) return nullptr;
        std::vector<std::vector<int16_t>> rooms(comps.count);
        for (int o = 0; o < 8; ++o)
            walk(body + kBodyVoxelRoots + 8 * o, (o & 1) ? 0 : -kTreeSize, (o & 2) ? 0 : -kTreeSize,
                 (o & 4) ? 0 : -kTreeSize, kTreeSize, rooms);
        std::vector<std::pair<uintptr_t, std::shared_ptr<Shape>>> built;
        built.reserve(comps.count);
        sh = nullptr;
        for (uint32_t i = 0; i < comps.count; ++i) {
            const uintptr_t room = ring_at(comps, i);
            if (!room) continue;
            auto made = std::make_shared<Shape>();
            made->body = body, made->index = i;
            made->cap = room == comp ? cap : *reinterpret_cast<const float*>(room + kCompContents + kCap);
            memcpy(made->box, reinterpret_cast<const void*>(room), sizeof made->box);
            made->vox = std::move(rooms[i]);
            // The voxels must account for the room's capacity, or the map isn't what we think: 1.5625 per voxel
            // (seen live: 3115 voxels, capacity 4861). A list that hit the limit is only part of the room.
            const float litres = float(made->vox.size() / 3) * 1.5625f;
            if (made->vox.size() > 3 * kMaxRoomVoxels || litres < made->cap * 0.5f || litres > made->cap * 2.f)
                made->vox.clear();
            if (room == comp) sh = made;
            built.emplace_back(room, std::move(made));
        }
        if (!sh) return nullptr;
        std::lock_guard<std::mutex> lock(g_shapes_lock);
        // Drop old entries now and then, but not so often that a scene with more rooms than this re-walks every tick.
        static uint64_t last_wipe = 0;  // guarded by g_shapes_lock
        const uint64_t now = GetTickCount64();
        if (g_shape_of.size() > 4000 && now - last_wipe > 60000) g_shape_of.clear(), last_wipe = now;
        for (auto& b : built) g_shape_of[b.first] = std::move(b.second);
    }
    const size_t n = sh->vox.size() / 3;
    if (!n) return nullptr;

    // A body is handled by one thread at a time, so its rooms' profiles are only ever rebuilt by that thread.
    const double* m = reinterpret_cast<const double*>(body + kBodyDoorMatrix);
    const double up[3] = {m[1], m[5], m[9]};
    const double d = fabs(up[0] - sh->up[0]) + fabs(up[1] - sh->up[1]) + fabs(up[2] - sh->up[2]);
    const double q = double(kVoxel);
    const int16_t* v = sh->vox.data();
    if (d > 0.004 || sh->below.empty()) {
        double lo = 1e300, hi = -1e300;
        size_t lowest = 0;
        for (size_t i = 0; i < n; ++i) {
            const double y = (up[0] * v[3 * i] + up[1] * v[3 * i + 1] + up[2] * v[3 * i + 2]) * q;
            if (y < lo) lo = y, lowest = i;
            if (y > hi) hi = y;
        }
        if (!(hi - lo < 300.0)) return nullptr;
        const size_t bins = size_t((hi - lo) / kBin) + kSpread + 2;
        sh->below.assign(bins, 0.f);
        const float each = sh->cap / float(n) / float(kSpread);
        for (size_t i = 0; i < n; ++i) {
            const double y = (up[0] * v[3 * i] + up[1] * v[3 * i + 1] + up[2] * v[3 * i + 2]) * q;
            size_t b = size_t((y - lo) / kBin);
            for (int k = 0; k < kSpread && b + k < bins; ++k) sh->below[b + k] += each;
        }
        float sum = 0.f;
        for (float& x : sh->below) { sum += x; x = sum; }
        sh->up[0] = up[0], sh->up[1] = up[1], sh->up[2] = up[2];
        sh->lowest = lowest;
    }
    // The profile's height above the matrix origin, from its lowest voxel under the tilt right now: between
    // rebuilds a small trim still moves a room far from the origin up or down by centimetres.
    const size_t k = sh->lowest < n ? sh->lowest : 0;
    sh->base = float((up[0] * v[3 * k] + up[1] * v[3 * k + 1] + up[2] * v[3 * k + 2]) * q) - 0.5f * kVoxel;
    return sh;
}

struct Side {
    uintptr_t contents = 0;  // 0 = outside
    Fluid f{};
    float low = 0.f, high = 0.f, level = 0.f, p = 0.f;
    float box_level = 0.f;   // the game's own level for the room
    float origin = 0.f;      // world height of the body matrix origin
    bool wet = false;        // has water standing at `level` that can come through
    std::shared_ptr<Shape> shape;
};
// World height of the water surface when the room holds `litres` of liquid.
float level_of(const Side& e, float litres) {
    if (!e.shape) {
        float fill = litres / e.f.cap;
        if (fill > 1.f) fill = 1.f;
        return e.low + (e.high - e.low) * fill;
    }
    const std::vector<float>& b = e.shape->below;
    size_t lo = 0, hi = b.size() - 1;
    if (litres >= b[hi]) return e.origin + e.shape->base + float(hi + 1) * kBin;
    while (lo < hi) {
        const size_t mid = (lo + hi) / 2;
        if (b[mid] < litres) lo = mid + 1; else hi = mid;
    }
    const float under = lo ? b[lo - 1] : 0.f, in_bin = b[lo] - under;
    const float part = in_bin > 1e-6f ? (litres - under) / in_bin : 0.f;
    return e.origin + e.shape->base + (float(lo) + part) * kBin;
}
// Litres of the room that lie below world height `y`.
float litres_below(const Side& e, float y) {
    if (!e.shape) {
        float fill = (y - e.low) / (e.high - e.low);
        fill = fill < 0.f ? 0.f : fill > 1.f ? 1.f : fill;
        return fill * e.f.cap;
    }
    const std::vector<float>& b = e.shape->below;
    const float x = (y - e.origin - e.shape->base) / kBin;
    if (x <= 0.f) return 0.f;
    const size_t i = size_t(x);
    if (i >= b.size()) return b.back();
    const float under = i ? b[i - 1] : 0.f;
    return under + (b[i] - under) * (x - float(i));
}
constexpr int kMaxSides = 8;

// What each room has taken in this tick, over all its openings: the fill cap is per room, so a room torn open by
// twenty holes doesn't fill twenty times as fast as the cap allows. Reset per body per tick (after_transfer).
thread_local std::vector<std::pair<uintptr_t, int>> t_sprayed;   // leak spray particles per room this tick
thread_local std::vector<std::pair<uintptr_t, float>> t_taken;
float& taken(uintptr_t contents) {
    for (auto& e : t_taken) if (e.first == contents) return e.second;
    t_taken.emplace_back(contents, 0.f);
    return t_taken.back().second;
}

// Rooms the swap has let air out of, per body. Such a room counts as vented: while it holds water and its pressure
// is under 1 atm (someone is pumping it out), it is topped up with air to 1 atm, however much that takes. Air it
// passes on to a neighbour through an open door is replaced too. Once the room is dry and at 1 atm it is forgotten.
// Rooms the swap never filled are left alone: one someone pumped the air out of on purpose, or one open to space.
// Forgotten when the vehicle is reloaded.
struct Owed { uintptr_t contents; float cap; uint32_t given; };
struct Debts { uint64_t seen = 0; std::vector<Owed> list; };
std::mutex g_owed_lock;
std::unordered_map<uintptr_t, Debts> g_owed;  // by body
std::atomic<uint32_t> g_owed_bodies{0};

// The swap let air out of room `to`.
void owe(uintptr_t body, uintptr_t to, float to_cap) {
    std::lock_guard<std::mutex> lock(g_owed_lock);
    const uint64_t now = GetTickCount64();
    if (g_owed.size() > 512 && !g_owed.count(body))  // drop bodies that are gone: a live one is seen every tick
        for (auto it = g_owed.begin(); it != g_owed.end();) it = now - it->second.seen > 60000 ? g_owed.erase(it) : ++it;
    Debts& d = g_owed[body];
    if (d.list.empty()) d.seen = now;
    g_owed_bodies.store(uint32_t(g_owed.size()));
    for (Owed& e : d.list)
        if (e.contents == to) { e.cap = to_cap; return; }
    if (d.list.size() < 4096) d.list.push_back({to, to_cap, 0});
}

// Top the body's vented rooms up to 1 atm.
void air_back(uintptr_t body) {
    if (!g_owed_bodies.load(std::memory_order_relaxed)) return;
    std::vector<Owed> list;
    {
        std::lock_guard<std::mutex> lock(g_owed_lock);
        auto it = g_owed.find(body);
        if (it == g_owed.end()) return;
        it->second.seen = GetTickCount64();
        list = it->second.list;
    }
    // The game's memory is read and written outside the lock: a fault in there must not leave it held.
    Ring comps;
    const bool rooms = read_ring(body + kBodyComps, comps, 65536);
    for (Owed& e : list) {
        const float cap = e.cap;
        e.cap = 0.f;  // 0 = forget this room
        bool live = false;
        for (uint32_t i = 0; rooms && i < comps.count && !live; ++i) {
            const uintptr_t comp = ring_at(comps, i);
            live = comp && comp + kCompContents == e.contents;
        }
        if (!live) continue;
        Fluid f = read_fluid(e.contents);
        if (!f.ok || f.cap != cap) continue;
        const float space = f.cap - f.liquid, p = pressure(f);
        if (f.liquid < 1.f && p >= 0.999f) continue;      // dry and back at 1 atm: done
        e.cap = cap;
        if (!(space > 8.f) || !(p < 1.f)) continue;
        float add = (1.f - p) * space / 60.f;  // above 8 of free space the gas term is 60 x gas / space
        const float lacks = f.cap / 60.f - f.gas;         // never past a dry room's fill of air at 1 atm
        if (add > lacks) add = lacks;
        if (!(add > 1e-5f)) continue;
        f.amount[3] += add;
        write_total(e.contents);
        const uint32_t k = e.given++;
        if (g_debug && (k < 3 || k % 600 == 0))
            swlog("air back: room cap %.0f liquid %.0f at %.3f atm gets %.3f gas", f.cap, f.liquid, p, add);
    }
    std::lock_guard<std::mutex> lock(g_owed_lock);
    auto it = g_owed.find(body);
    if (it == g_owed.end()) return;
    // A body is handled by one thread at a time, so nothing else has touched its list in between.
    it->second.list.clear();
    for (const Owed& e : list) if (e.cap > 0.f) it->second.list.push_back(e);
    if (it->second.list.empty()) g_owed.erase(it), g_owed_bodies.store(uint32_t(g_owed.size()));
}

void log_swap(uintptr_t body, bool hole, const float* dims, float bottom, float top, const Side& c, const Side& o,
              float litres) {
    const uint32_t n = g_swaps.fetch_add(1) + 1;
    if (n == 1) swlog("first swap: air is escaping through an underwater opening");
    if (!g_debug) return;
    const uint32_t k = g_logged.load();
    if (k >= 60 && n % 600 != 0) return;
    g_logged.store(k + 1);
    swlog("swap #%u body %p %s %.2fx%.2fx%.2f m, edge %.2f..%.2f | room cap %.0f L level %.2f (%.2f..%.2f) "
          "p %.3f | %s level %.2f p %.3f | %.2f L this tick",
          n, reinterpret_cast<void*>(body), hole ? "hole" : "door", dims[0], dims[1], dims[2], bottom, top, c.f.cap, c.level, c.low,
          c.high,
          c.p, o.contents ? "room" : "sea", o.level, o.p, litres);
}

// Water from `o` into `c`, the same volume of air from `c` out (into `o` when it's a room).
// `area` is the opening in m2, `speed` the flow scale (doors: g_speed, damage holes: g_hole_speed). `fixed` is the
// pre-Space-DLC flow per tick for this opening, `hole` says it's hull damage.
// Returns what came in this tick, in the game's units.
float swap(uintptr_t body, const float* dims, float area, float speed, float fixed, bool hole, float bottom, float top,
           Side& c, Side& o) {
    // the water inside can rise this far
    const float limit = g_classic ? o.level : (o.level < top ? o.level : top);
    if (!(c.level < limit - 0.01f)) return 0.f;
    const float base = c.level > bottom ? c.level : bottom;
    const float head = o.level - base;
    if (!(head > 0.05f)) return 0.f;                           // the water must stand clearly over the sill
    if (c.p > o.p + head * 0.1f + 0.1f) return 0.f;            // the room's air is blowing out: nothing comes in
    const float space = c.f.cap - c.f.liquid;
    if (!(space > 9.f) || !(c.f.gas > 0.f)) return 0.f;

    // Two-way flow through one opening is a fraction of a clean one-way orifice flow: `coef` of it. Holes use 0.3 on
    // their face area. Doors use 0.15 on the real opening: about the flow of the 0.3 on the smaller whole-voxel area
    // that the door speed was tuned and tested with (sliding hatch about 7% more, sliding door about 16% less).
    const float coef = hole ? 0.3f : 0.15f;
    if (area > 16.f) area = 16.f;
    // Only the part of the opening the outside water covers lets it in: a wave crest a hand above a door sill is a
    // thin sheet over the sill, not the whole doorway.
    const float tall = top - bottom;
    float covered = 1.f;
    if (tall > 0.05f) {
        covered = (o.level - bottom) / tall;
        covered = covered < 0.f ? 0.f : covered > 1.f ? 1.f : covered;
        area *= covered;
    }
    const float h = head < 10.f ? head : 10.f;
    // In the game's capacity units, which are tenths of a litre's worth: a 15.625 litre voxel counts 1.5625.
    float v = speed * coef * area * sqrtf(2.f * 9.81f * h) * 100.f / 60.f;   // per tick
    float& had = taken(c.contents);
    const float per_tick_cap = c.f.cap / (60.f * g_min_fill_s) - had;
    if (g_classic) v = hole ? fixed : fixed * covered;
    else if (v > per_tick_cap) v = per_tick_cap;
    float room = litres_below(c, limit) - c.f.liquid;     // litres until the water inside reaches the limit
    if (g_classic && !hole) room *= 0.5f;                 // the old door rule: at most half of what closes the gap
    if (o.contents) {
        // don't overshoot the level the two rooms would share: move at most a quarter of what closes the gap
        const float step = c.f.cap * 0.01f < o.f.liquid * 0.5f ? c.f.cap * 0.01f : o.f.liquid * 0.5f;
        const float closes = (level_of(c, c.f.liquid + step) - c.level) + (o.level - level_of(o, o.f.liquid - step));
        const float meet = closes > 1e-5f ? 0.25f * (o.level - c.level) / closes * step : step;
        if (room > meet) room = meet;
        if (room > o.f.liquid * 0.5f) room = o.f.liquid * 0.5f;
    }
    if (v > room) v = room;
    if (v > space - 8.f) v = space - 8.f;
    if (!(v > 1e-4f)) return 0.f;

    const float gas_part = v / space;
    float gas_out = 0.f;
    for (int t = 0; t < kTypes; ++t) {
        if (!((kGasMask >> t) & 1)) continue;
        const float d = c.f.amount[t] * gas_part;
        c.f.amount[t] -= d;
        gas_out += d;
        if (o.contents) o.f.amount[t] += d;
    }
    if (g_air_back && gas_out > 0.f) owe(body, c.contents, c.f.cap);
    if (o.contents) {
        const float liquid_part = v / o.f.liquid;
        for (int t = 0; t < kTypes; ++t) {
            if ((kGasMask >> t) & 1) continue;
            const float d = o.f.amount[t] * liquid_part;
            o.f.amount[t] -= d;
            c.f.amount[t] += d;
        }
        write_total(o.contents);
    } else {
        c.f.amount[kSeaWater] += v;
    }
    write_total(c.contents);
    had += v;
    log_swap(body, hole, dims, bottom, top, c, o, v);

    // Keep the snapshots right for the next pair in this group.
    c.f = read_fluid(c.contents);
    c.level = level_of(c, c.f.liquid);
    c.p = pressure(c.f);
    if (o.contents) {
        o.f = read_fluid(o.contents);
        o.level = level_of(o, o.f.liquid);
        o.p = pressure(o.f);
        o.wet = o.f.ok && o.f.liquid > 1.f;
    }
    return v;
}

bool read_room(uintptr_t body, uintptr_t comp, Side& e) {
    e = Side{};
    e.contents = comp + kCompContents;
    e.f = read_fluid(e.contents);
    e.low = *reinterpret_cast<const float*>(comp + kCompLow);
    e.high = *reinterpret_cast<const float*>(comp + kCompHigh);
    if (!e.f.ok || !(e.high > e.low + 0.01f) || !(e.high - e.low < 1000.f)) return false;
    float fill = e.f.liquid / e.f.cap;
    if (fill > 1.f) fill = 1.f;
    e.box_level = e.low + (e.high - e.low) * fill;
    e.origin = float(reinterpret_cast<const double*>(body + kBodyDoorMatrix)[13]);
    e.shape = shape_of(body, comp, e.f.cap);
    e.level = level_of(e, e.f.liquid);
    e.p = pressure(e.f);
    e.wet = e.f.liquid > 1.f;
    return true;
}

// The outside at an opening whose lowest point is `pos`: sea level there, and the game's sea pressure.
bool read_outside(uintptr_t body, void* world, const double* pos, Side& e) {
    e = Side{};
    float height = 0.f;
    if (!g_local_water(reinterpret_cast<void*>(body + kBodyLocalWater), pos, &height)) {
        double out_a[8] = {}, out_b[8] = {};
        height = 0.f;
        g_sea(world, out_a, pos, out_b, &height);
    }
    if (!(height == height)) return false;
    e.level = e.box_level = height;
    e.wet = double(height) > pos[1];
    const float depth = e.wet ? height - float(pos[1]) : 0.f;
    e.p = 30.f - 29.f / (1.f + depth * 0.001f);  // 0x3144c9
    return true;
}

void doors(uintptr_t body, void* world) {
    Ring ring;
    if (!read_ring(body + kBodyDoors, ring, 4096)) return;
    const double* m = reinterpret_cast<const double*>(body + kBodyDoorMatrix);
    for (uint32_t di = 0; di < ring.count; ++di) {
        const uintptr_t door = ring_at(ring, di);
        if (!door) continue;
        const uintptr_t part = *reinterpret_cast<const uintptr_t*>(door + kDoorComponent);
        if (!part || !*reinterpret_cast<const uint8_t*>(part + kPartOpen)) continue;
        uintptr_t a = *reinterpret_cast<const uintptr_t*>(door + kDoorRoomA);
        uintptr_t b = *reinterpret_cast<const uintptr_t*>(door + kDoorRoomB);
        if (!a && !b) continue;
        // A door linked to a second one (the game's rule at 0x48e695): both must be open, and the far side is the
        // other door's room.
        const uintptr_t link = *reinterpret_cast<const uint8_t*>(part + kPartLinked)
                                   ? *reinterpret_cast<const uintptr_t*>(part + kPartLink) : 0;
        if (link) {
            if (!*reinterpret_cast<const uint8_t*>(link + kPartOpen)) continue;
            if (!a) a = b;
            b = 0;
            const uintptr_t other = *reinterpret_cast<const uintptr_t*>(link + kLinkDoor);
            if (other) {
                b = *reinterpret_cast<const uintptr_t*>(other + kDoorRoomA);
                if (!b) b = *reinterpret_cast<const uintptr_t*>(other + kDoorRoomB);
            }
        }
        if (a == b) continue;

        const float* corner = reinterpret_cast<const float*>(door + kDoorCorners);
        double pos[3] = {0, 0, 0}, bottom = 1e300, top = -1e300;
        for (int c = 0; c < 4; ++c) {
            const double x = corner[3 * c], y = corner[3 * c + 1], z = corner[3 * c + 2];
            pos[0] += 0.25 * (m[0] * x + m[4] * y + m[8] * z + m[12]);
            pos[2] += 0.25 * (m[2] * x + m[6] * y + m[10] * z + m[14]);
            const double wy = m[1] * x + m[5] * y + m[9] * z + m[13];
            if (wy < bottom) bottom = wy;
            if (wy > top) top = wy;
        }
        if (!(bottom == bottom) || !(top == top) || top - bottom > 1000.0) continue;
        const int32_t w = *reinterpret_cast<const int32_t*>(part + kPartWidth);
        const int32_t h = *reinterpret_cast<const int32_t*>(part + kPartHeight);
        if (w < 1 || h < 1 || w > 4000 || h > 4000) continue;
        // The corners are the opening's own rectangle from the part definition (door_base_pos / door_size: 0.73 m
        // for the 3-voxel sliding hatch, 1.73 m for the 7-voxel sliding door; the two ints at +0x54 / +0x58 are those
        // sizes cut down to whole voxels). The game widens that by 0.125 m each way. For the swap the top is the
        // corners' top, and the sill sits 0.125 m above their bottom: with the game's lower edge a door whose sill
        // is just above the waves (an open deck at sea level) pulls water in.
        if (top - bottom > 0.3) bottom += 0.125;
        if (top < bottom + 0.05) top = bottom + 0.05;
        pos[1] = bottom;
        float dims[3] = {kVoxel, float(w < h ? w : h) * kVoxel, float(w < h ? h : w) * kVoxel};
        // The opening's real area, from its corner rectangle: the two shorter of the three distances from one
        // corner to the others are its sides (the longest is the diagonal). w and h are those sides cut down to
        // whole voxels, which is about half the area for a hatch.
        float door_area = dims[1] * dims[2];
        {
            float e[3];
            for (int c = 1; c < 4; ++c) {
                const float dx = corner[3 * c] - corner[0], dy = corner[3 * c + 1] - corner[1],
                            dz = corner[3 * c + 2] - corner[2];
                e[c - 1] = sqrtf(dx * dx + dy * dy + dz * dz);
            }
            const float longest = e[0] > e[1] ? (e[0] > e[2] ? e[0] : e[2]) : (e[1] > e[2] ? e[1] : e[2]);
            const float real = e[0] * e[1] * e[2] / (longest > 1e-3f ? longest : 1e-3f);
            if (real > 0.01f && real < 400.f) door_area = real;
        }

        Side s[2];
        if (a ? !read_room(body, a, s[0]) : !read_outside(body, world, pos, s[0])) continue;
        if (b ? !read_room(body, b, s[1]) : !read_outside(body, world, pos, s[1])) continue;
        if (g_debug && (s[0].wet || s[1].wet) && g_door_looks.fetch_add(1) % 120 == 0)
            swlog("door %p %dx%d voxels, edge %.2f..%.2f | %s level %.2f (game's %.2f, %s) p %.3f cap %.0f liquid "
                  "%.0f gas %.1f | %s level %.2f (game's %.2f, %s) p %.3f cap %.0f liquid %.0f gas %.1f",
                  reinterpret_cast<void*>(door), w, h, bottom, top, a ? "room" : "sea", s[0].level, s[0].box_level,
                  s[0].shape ? "shape" : "box", s[0].p, s[0].f.cap, s[0].f.liquid, s[0].f.gas, b ? "room" : "sea",
                  s[1].level, s[1].box_level, s[1].shape ? "shape" : "box", s[1].p, s[1].f.cap, s[1].f.liquid,
                  s[1].f.gas);
        const float old_rate = float(w) * float(h) * 15.625f / 60.f;
        if (a && s[1].wet) swap(body, dims, door_area, g_speed, old_rate, false, float(bottom), float(top), s[0], s[1]);
        if (b && s[0].wet) swap(body, dims, door_area, g_speed, old_rate, false, float(bottom), float(top), s[1], s[0]);
    }
}

// Which room the body's voxel -> room map has at a voxel, or -1.
int64_t room_at(uintptr_t body, int x, int y, int z) {
    if (x < -kTreeSize || y < -kTreeSize || z < -kTreeSize || x >= kTreeSize || y >= kTreeSize || z >= kTreeSize) return -1;
    const int o = (x >= 0 ? 1 : 0) | (y >= 0 ? 2 : 0) | (z >= 0 ? 4 : 0);
    int rx = x >= 0 ? x : x + kTreeSize, ry = y >= 0 ? y : y + kTreeSize, rz = z >= 0 ? z : z + kTreeSize;
    uintptr_t slot = body + kBodyVoxelRoots + 8 * o;
    for (int size = kTreeSize;; size /= 2) {
        const uintptr_t node = *reinterpret_cast<const uintptr_t*>(slot);
        if (!node) return -1;
        if (size == 1) {
            const uint32_t* leaf = *reinterpret_cast<const uint32_t* const*>(node);
            return leaf ? int64_t(*leaf) : -1;
        }
        const int half = size / 2;
        slot = node + (rx >= half ? 8 : 0) + (ry >= half ? 0x10 : 0) + (rz >= half ? 0x20 : 0);
        if (rx >= half) rx -= half;
        if (ry >= half) ry -= half;
        if (rz >= half) rz -= half;
    }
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

// Water is coming into room `room` through the hole whose faces on that room's side are listed in `side`: queue spray
// at some of those faces, pointing into the room. `water` is the level of the water coming in, `area` the hole in m2.
// `inside` is the water level in the room: below it the water comes in under water and nothing shows. `sprayed` counts
// the room's particles this tick, over all its holes (many hits on one patch of hull are many holes).
void spray_hole(uintptr_t body, uintptr_t side, uint32_t room, float water, float inside, const double* m,
                const float* off, float area, int& sprayed) {
    Ring items;
    if (!read_ring(side, items, 100000)) return;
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
        const int32_t* nv = reinterpret_cast<const int32_t*>(item + 8);
        const int32_t* v = reinterpret_cast<const int32_t*>(rec + 8);
        int axis = -1;
        if (nv[0] * nv[0] + nv[1] * nv[1] + nv[2] * nv[2] != 1) continue;  // a face normal: one of the six directions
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
        float speed = sqrtf(2.f * 9.81f * (depth < 3.f ? depth : 3.f)) * 0.5f;   // m/s, on top of the spray's own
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
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        g_emit_handle = 0;
        if (g_spray_faults.fetch_add(1) + 1 >= 3 && g_spray.exchange(false))
            swlog("making the leak spray faulted 3 times; the spray is off, flooding carries on");
    }
}

void __fastcall mgr_tick_detour(void* mgr, void* a2) {
    if (g_spray.load(std::memory_order_relaxed) && mgr) make_jets_guarded(mgr);
    g_mgr_tick(mgr, a2);
}

void breaches(uintptr_t body, void* world) {
    Ring groups, comps;
    if (!read_ring(body + kBodyGroups, groups, 4096) || !read_ring(body + kBodyComps, comps, 65536)) return;
    const uintptr_t shape = *reinterpret_cast<const uintptr_t*>(body + kBodyShape);
    if (!shape) return;
    const double* m = reinterpret_cast<const double*>(shape + kShapeMatrix);
    const float* off = reinterpret_cast<const float*>(body + kBodyOffset);

    for (uint32_t gi = 0; gi < groups.count; ++gi) {
        const uintptr_t group = ring_at(groups, gi);
        Ring sides;
        if (!group || !read_ring(group, sides, kMaxSides) || sides.count < 2) continue;

        // The opening's box in the world: lowest and highest point, and its size.
        const int32_t* lo = reinterpret_cast<const int32_t*>(group + kGroupMin);
        const int32_t* hi = reinterpret_cast<const int32_t*>(group + kGroupMax);
        float dims[3];
        double corner[2][3];
        bool sane = true;
        for (int k = 0; k < 3; ++k) {
            if (hi[k] < lo[k] || hi[k] - lo[k] > 4000) sane = false;
            dims[k] = float(hi[k] - lo[k]) * kVoxel;
            if (dims[k] < kVoxel) dims[k] = kVoxel;
            corner[0][k] = double(float(lo[k]) * kVoxel - off[k]);
            corner[1][k] = double(float(hi[k]) * kVoxel - off[k]);
        }
        if (!sane) continue;
        for (int a = 0; a < 2; ++a)  // sort the three sizes, smallest first
            for (int b = 0; b < 2 - a; ++b)
                if (dims[b] > dims[b + 1]) { const float t = dims[b]; dims[b] = dims[b + 1]; dims[b + 1] = t; }
        double pos[3] = {0, 0, 0};
        double bottom = 1e300, top = -1e300;
        for (int c = 0; c < 8; ++c) {
            const double x = corner[c & 1][0], y = corner[(c >> 1) & 1][1], z = corner[(c >> 2) & 1][2];
            const double wx = m[0] * x + m[4] * y + m[8] * z + m[12];
            const double wy = m[1] * x + m[5] * y + m[9] * z + m[13];
            const double wz = m[2] * x + m[6] * y + m[10] * z + m[14];
            pos[0] += wx * 0.125, pos[2] += wz * 0.125;
            if (wy < bottom) bottom = wy;
            if (wy > top) top = wy;
        }
        if (!(bottom == bottom) || !(top == top) || top - bottom > 1000.0) continue;
        pos[1] = bottom;

        Side s[kMaxSides];
        uint32_t faces[kMaxSides] = {};  // block faces where the hole touches each side, 0.0625 m2 each
        // Where the cavity meets each side: lowest and highest world height of that side's faces. One group is a
        // whole blast cavity, so its box can reach below the waterline inside the hull while it only meets the sea
        // up on deck; the box alone would then let the sea in through an intact hull.
        float mouth_lo[kMaxSides], mouth_hi[kMaxSides];
        uintptr_t side_of[kMaxSides] = {};
        uint32_t room_of[kMaxSides] = {};
        int n = 0;
        bool outside_seen = false, any_room = false;
        for (uint32_t si = 0; si < sides.count; ++si) {
            const uintptr_t side = ring_at(sides, si);
            if (!side) continue;
            const uint32_t index = *reinterpret_cast<const uint32_t*>(side + kSideComp);
            Side& e = s[n];
            // This side's mouth, from its face list (24-byte items: pointer to a voxel record with its voxel
            // x, y, z as ints at +8). Falls back to the group's box when the list can't be read.
            float lo_y = float(bottom), hi_y = float(top);
            Ring items;
            if (read_ring(side, items, 100000)) {
                double fl = 1e300, fh = -1e300;
                const uint32_t step = items.count > 2048 ? items.count / 2048 : 1;  // sample very long lists
                for (uint32_t k = 0; k < items.count; k += step) {
                    const uintptr_t rec =
                        *reinterpret_cast<const uintptr_t*>(items.items + 24ull * ((items.head + k) % items.cap));
                    if (!rec) continue;
                    const int32_t* vx = reinterpret_cast<const int32_t*>(rec + 8);
                    bool inside = true;  // the record must be a voxel of this hole
                    for (int a = 0; a < 3; ++a) inside = inside && vx[a] >= lo[a] - 2 && vx[a] <= hi[a] + 2;
                    if (!inside) continue;
                    const double x = double(float(vx[0]) * kVoxel - off[0]), y = double(float(vx[1]) * kVoxel - off[1]),
                                 z = double(float(vx[2]) * kVoxel - off[2]);
                    const double wy = m[1] * x + m[5] * y + m[9] * z + m[13];
                    if (wy < fl) fl = wy;
                    if (wy > fh) fh = wy;
                }
                if (fh >= fl) {
                    if (float(fl) - 0.125f > lo_y) lo_y = float(fl) - 0.125f;
                    if (float(fh) + 0.125f < hi_y) hi_y = float(fh) + 0.125f;
                    if (hi_y < lo_y + 0.05f) hi_y = lo_y + 0.05f;
                }
            }
            mouth_lo[n] = lo_y, mouth_hi[n] = hi_y;
            if (index >= comps.count) {
                if (outside_seen) continue;
                outside_seen = true;
                double at[3] = {pos[0], double(lo_y), pos[2]};
                if (!read_outside(body, world, at, e)) continue;
            } else {
                const uintptr_t comp = ring_at(comps, index);
                if (!comp || !read_room(body, comp, e)) continue;
                any_room = true;
            }
            faces[n] = *reinterpret_cast<const uint32_t*>(side + 0x10);
            side_of[n] = side, room_of[n] = index;
            ++n;
        }
        if (!any_room || n < 2) continue;
        if (g_debug) {
            bool wet = false;
            for (int i = 0; i < n; ++i) wet = wet || s[i].wet;
            const uint32_t k = g_hole_looks.fetch_add(1);
            if (wet && (k < 200 || k % 601 == 0)) {  // 601: with several holes open the lines rotate among them
                swlog("hole %p box %d,%d,%d..%d,%d,%d edge %.2f..%.2f, %d sides",
                      reinterpret_cast<void*>(group), lo[0], lo[1], lo[2], hi[0], hi[1], hi[2], bottom, top, n);
                for (int i = 0; i < n; ++i)
                    swlog("  %s faces %u mouth %.2f..%.2f level %.2f (game's %.2f, %s) span %.2f..%.2f p %.3f cap %.0f "
                          "liquid %.0f gas %.1f",
                          s[i].contents ? "room" : "sea", faces[i], mouth_lo[i], mouth_hi[i], s[i].level, s[i].box_level, s[i].shape ? "shape" : "box",
                          s[i].low, s[i].high, s[i].p, s[i].f.cap, s[i].f.liquid, s[i].f.gas);
            }
        }
        for (int c = 0; c < n; ++c) {
            if (!s[c].contents) continue;
            // The old game's rule: only the side with the highest water gives. Picked per receiving room, among the
            // sides whose water stands over both mouths: a room with a puddle below its own mouth must not shut
            // out the sea.
            int src = -1;
            if (g_classic)
                for (int i = 0; i < n; ++i) {
                    if (i == c || !s[i].wet || s[i].contents == s[c].contents) continue;
                    const float over = mouth_lo[c] > mouth_lo[i] ? mouth_lo[c] : mouth_lo[i];
                    if (s[i].level > over + 0.05f && (src < 0 || s[i].level > s[src].level)) src = i;
                }
            for (int o = 0; o < n; ++o)
                if (o != c && s[o].wet && s[c].contents != s[o].contents && (!g_classic || o == src)) {
                    // The hole is as wide as the narrower of its two mouths. The box can be far bigger than the
                    // hole (one blast is one box), so it only bounds the area.
                    const uint32_t f = faces[c] < faces[o] ? faces[c] : faces[o];
                    float area = float(f < 100000u ? f : 100000u) * kVoxel * kVoxel;
                    if (area > dims[1] * dims[2]) area = dims[1] * dims[2];
                    if (area < kVoxel * kVoxel) area = kVoxel * kVoxel;
                    // Water has to get over both mouths' lower edges; air gets out up to the lower of their tops.
                    const float sill = mouth_lo[c] > mouth_lo[o] ? mouth_lo[c] : mouth_lo[o];
                    float lid = mouth_hi[c] < mouth_hi[o] ? mouth_hi[c] : mouth_hi[o];
                    if (lid < sill + 0.05f) lid = sill + 0.05f;
                    const float from = s[o].level;
                    const float came = swap(body, dims, area, g_hole_speed, float(faces[o]) * 0.0003f / float(n - 1),
                                            true, sill, lid, s[c], s[o]);
                    if (came > 0.f && g_shapes && g_spray.load(std::memory_order_relaxed)) {
                        int* count = nullptr;
                        for (auto& e : t_sprayed) if (e.first == s[c].contents) count = &e.second;
                        if (!count) t_sprayed.emplace_back(s[c].contents, 0), count = &t_sprayed.back().second;
                        spray_hole(body, side_of[c], room_of[c], from, s[c].level, m, off, area, *count);
                    }
                }
        }
    }
}

void after_transfer(uintptr_t body, void* world) {
    t_taken.clear();
    t_sprayed.clear();
    __try {
        if (g_doors) doors(body, world);
        if (g_breaches) breaches(body, world);
        if (g_air_back) air_back(body);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (g_faults.fetch_add(1) + 1 >= 3 && g_ready.exchange(false)) {
            swlog("reading the game's compartments faulted 3 times; Real Flooding turns itself off");
            mod_status("Off: reading the game's compartments faulted (see real_flooding.log)");
        }
    }
}

void __fastcall transfer_detour(void* body, void* a2, void* a3, void* world, void* a5, uint32_t a6) {
    g_transfer(body, a2, a3, world, a5, a6);
    if (g_ready.load(std::memory_order_relaxed) && body && world) {
        // The SDK sets a plain "OK" after setup, so the preset goes into the status here, once.
        if (!g_status_set.exchange(true)) mod_status("OK - rooms keep flooding (preset %s)", g_preset);
        after_transfer(reinterpret_cast<uintptr_t>(body), world);
    }
}

bool install_hook() {
    if (!g_ready) return false;  // switched off in setup(): the SDK then reports that nothing could be installed
    if (!hook_address(game_base() + kTransferRva, reinterpret_cast<void*>(&transfer_detour),
                      reinterpret_cast<void**>(&g_transfer))) {
        g_ready = false;
        mod_status("Off: couldn't hook the game's flooding code (see real_flooding.log)");
        swlog("hook at rva %llx failed", static_cast<unsigned long long>(kTransferRva));
        return false;
    }
    if (g_spray && !hook_address(game_base() + kMgrTickRva, reinterpret_cast<void*>(&mgr_tick_detour),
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

bool setup() {
    const uintptr_t base = game_base();
    swlog("game build %08x (made on %08x)", game_build(), kMadeOnBuild);
    for (const Check& c : kChecks)
        if (memcmp(reinterpret_cast<const void*>(base + c.rva), c.b, c.len) != 0) {
            swlog("code at rva %llx doesn't match: off", static_cast<unsigned long long>(c.rva));
            return true;
        }
    for (const FloatCheck& f : kFloats)
        if (*reinterpret_cast<const float*>(base + f.rva) != f.v) {
            swlog("constant at rva %llx isn't %g: off", static_cast<unsigned long long>(f.rva), double(f.v));
            return true;
        }
    std::wstring v;
    if (swml2::setting(L"flooding", L"preset", v) == SWML_OK && !v.empty()) {
        if (v == L"realistic") g_preset = "realistic", g_hole_speed = 1.f;
        else if (v == L"pre_space_dlc") g_preset = "pre_space_dlc", g_classic = true;
        else if (v == L"custom") {
            g_preset = "custom";
            setting_number(L"speed", 0.01, 100.0, g_speed);
            setting_number(L"hole_speed", 0.0001, 100.0, g_hole_speed);
            setting_number(L"min_fill_seconds", 0.5, 3600.0, g_min_fill_s);
        } else if (v != L"balanced") swlog("setting preset='%ls' is not a preset; using balanced", v.c_str());
    }
    if (strcmp(g_preset, "custom") != 0) {
        // Someone who set these before presets existed should learn why they no longer do anything.
        float sp = 1.f, hs = 0.05f, mf = 5.f;
        setting_number(L"speed", 0.01, 100.0, sp);
        setting_number(L"hole_speed", 0.0001, 100.0, hs);
        setting_number(L"min_fill_seconds", 0.5, 3600.0, mf);
        if (sp != 1.f || hs != 0.05f || mf != 5.f)
            swlog("speed, hole_speed or min_fill_seconds is set, but preset is %s: they only count with preset=custom",
                  g_preset);
    }
    if (swml2::setting(L"flooding", L"debug", v) == SWML_OK && !v.empty()) g_debug = v[0] == L'1';
    if (swml2::setting(L"flooding", L"doors", v) == SWML_OK && !v.empty()) g_doors = v[0] == L'1';
    if (swml2::setting(L"flooding", L"hull_holes", v) == SWML_OK && !v.empty()) g_breaches = v[0] == L'1';
    if (swml2::setting(L"flooding", L"air_returns", v) == SWML_OK && !v.empty()) g_air_back = v[0] == L'1';
    g_shapes = true;
    for (const Check& c : kMapChecks)
        if (memcmp(reinterpret_cast<const void*>(base + c.rva), c.b, c.len) != 0) {
            swlog("code at rva %llx doesn't match: room shapes off, using the game's box water level",
                  static_cast<unsigned long long>(c.rva));
            g_shapes = false;
            break;
        }
    bool spray = false;
    if (swml2::setting(L"flooding", L"leak_spray", v) == SWML_OK && !v.empty()) spray = v[0] == L'1';
    if (spray && !g_shapes) spray = false, swlog("leak spray needs the room shapes: off");
    if (spray)
        for (const Check& c : kSprayChecks)
            if (memcmp(reinterpret_cast<const void*>(base + c.rva), c.b, c.len) != 0) {
                swlog("code at rva %llx doesn't match: leak spray off", static_cast<unsigned long long>(c.rva));
                spray = false;
                break;
            }
    g_emit_create = reinterpret_cast<EmitCreateFn>(base + kEmitCreateRva);
    g_emit_release = reinterpret_cast<EmitReleaseFn>(base + kEmitReleaseRva);
    g_emit_spawn = reinterpret_cast<EmitSpawnFn>(base + kEmitSpawnRva);
    g_spray = spray && g_breaches;
    swlog("leak spray %d", int(g_spray.load()));
    g_sea = reinterpret_cast<SeaFn>(base + kSeaRva);
    g_local_water = reinterpret_cast<LocalWaterFn>(base + kLocalWaterRva);
    g_ready = true;
    if (g_classic)
        swlog("ready: preset %s (the old game's rates, no fill-time limit), doors %d, hull holes %d, room shapes %d, air returns %d, debug %d",
              g_preset, int(g_doors), int(g_breaches), int(g_shapes), int(g_air_back), int(g_debug));
    else
        swlog("ready: preset %s, speed %.2f, hole speed %.3f, a room fills in no less than %.1f s, doors %d, hull holes %d, room shapes %d, air returns %d, debug %d",
              g_preset, double(g_speed), double(g_hole_speed), double(g_min_fill_s), int(g_doors), int(g_breaches),
              int(g_shapes), int(g_air_back), int(g_debug));
    return true;
}
ModSetup registration{setup};
} // namespace

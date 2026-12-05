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
// corner -/+ 0.125 m; the swap uses the opening's real sill and lintel instead (see doors()).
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
#include <string>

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
// Constants of the game's pressure formulas, by address.
struct FloatCheck { uintptr_t rva; float v; };
const FloatCheck kFloats[] = {{0xbb4a88, 8.f}, {0xbb4be8, 60.f}, {0xbb413c, 0.5f}, {0xbb403c, 0.25f},
                              {0xbb4b88, 29.f}, {0xbb3d78, 0.001f}, {0xbb4b98, 30.f}};

using TransferFn = void(__fastcall*)(void*, void*, void*, void*, void*, uint32_t);
using SeaFn = void(__fastcall*)(void* world, void* out_a, const double* pos, void* out_b, float* height);
using LocalWaterFn = bool(__fastcall*)(void* local_water, const double* pos, float* height);
TransferFn g_transfer = nullptr;
SeaFn g_sea = nullptr;
LocalWaterFn g_local_water = nullptr;
std::atomic<bool> g_ready{false};

// Settings.
float g_speed = 1.f;        // multiplies the flow
float g_min_fill_s = 5.f;   // one opening never fills a room faster than this
bool g_debug = false;

bool g_doors = true, g_breaches = true;

std::atomic<uint32_t> g_swaps{0}, g_faults{0}, g_logged{0}, g_door_looks{0};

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

struct Side {
    uintptr_t contents;  // 0 = outside
    Fluid f;
    float low, high, level, p;
    bool wet;            // has water standing at `level` that can come through
};
constexpr int kMaxSides = 8;

const char* g_kind = "hole";  // what the swap being logged goes through; only read for the debug log

void log_swap(uintptr_t body, const float* dims, float bottom, float top, const Side& c, const Side& o, float litres) {
    const uint32_t n = g_swaps.fetch_add(1) + 1;
    if (n == 1) swlog("first swap: air is escaping through an underwater opening");
    if (!g_debug) return;
    const uint32_t k = g_logged.load();
    if (k >= 60 && n % 600 != 0) return;
    g_logged.store(k + 1);
    swlog("swap #%u body %p %s %.2fx%.2fx%.2f m, edge %.2f..%.2f | room cap %.0f L level %.2f (%.2f..%.2f) "
          "p %.3f | %s level %.2f p %.3f | %.2f L this tick",
          n, reinterpret_cast<void*>(body), g_kind, dims[0], dims[1], dims[2], bottom, top, c.f.cap, c.level, c.low,
          c.high,
          c.p, o.contents ? "room" : "sea", o.level, o.p, litres);
}

// Water from `o` into `c`, the same volume of air from `c` out (into `o` when it's a room).
void swap(uintptr_t body, const float* dims, float bottom, float top, Side& c, Side& o) {
    const float limit = o.level < top ? o.level : top;    // the water inside can rise this far
    if (!(c.level < limit - 0.01f)) return;
    const float base = c.level > bottom ? c.level : bottom;
    const float head = o.level - base;
    if (!(head > 0.05f)) return;                           // the water must stand clearly over the sill
    if (c.p > o.p + head * 0.1f + 0.1f) return;            // the room's air is blowing out: nothing comes in
    const float space = c.f.cap - c.f.liquid;
    if (!(space > 9.f) || !(c.f.gas > 0.f)) return;

    // Two-way flow through one opening: about a third of a clean one-way orifice flow.
    const float area = dims[1] * dims[2] < 16.f ? dims[1] * dims[2] : 16.f;  // the two largest sides, m2
    const float h = head < 10.f ? head : 10.f;
    float v = g_speed * 0.3f * area * sqrtf(2.f * 9.81f * h) * 1000.f / 60.f;  // litres this tick
    const float per_tick_cap = c.f.cap / (60.f * g_min_fill_s);
    if (v > per_tick_cap) v = per_tick_cap;
    const float rise = (c.high - c.low) / c.f.cap;        // metres of level per litre
    float room = (limit - c.level) / rise;
    if (o.contents) {
        const float fall = (o.high - o.low) / o.f.cap;
        const float meet = 0.5f * (o.level - c.level) / (rise + fall);  // don't overshoot the shared level
        if (room > meet) room = meet;
        if (room > o.f.liquid * 0.5f) room = o.f.liquid * 0.5f;
    }
    if (v > room) v = room;
    if (v > space - 8.f) v = space - 8.f;
    if (!(v > 1e-4f)) return;

    const float gas_part = v / space;
    for (int t = 0; t < kTypes; ++t) {
        if (!((kGasMask >> t) & 1)) continue;
        const float d = c.f.amount[t] * gas_part;
        c.f.amount[t] -= d;
        if (o.contents) o.f.amount[t] += d;
    }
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
    log_swap(body, dims, bottom, top, c, o, v);

    // Keep the snapshots right for the next pair in this group.
    c.f = read_fluid(c.contents);
    c.level = c.low + (c.high - c.low) * (c.f.liquid / c.f.cap);
    c.p = pressure(c.f);
    if (o.contents) {
        o.f = read_fluid(o.contents);
        o.level = o.low + (o.high - o.low) * (o.f.liquid / o.f.cap);
        o.p = pressure(o.f);
        o.wet = o.f.ok && o.f.liquid > 1.f;
    }
}

bool read_room(uintptr_t comp, Side& e) {
    memset(&e, 0, sizeof e);
    e.contents = comp + kCompContents;
    e.f = read_fluid(e.contents);
    e.low = *reinterpret_cast<const float*>(comp + kCompLow);
    e.high = *reinterpret_cast<const float*>(comp + kCompHigh);
    if (!e.f.ok || !(e.high > e.low + 0.01f) || !(e.high - e.low < 1000.f)) return false;
    float fill = e.f.liquid / e.f.cap;
    if (fill > 1.f) fill = 1.f;
    e.level = e.low + (e.high - e.low) * fill;
    e.p = pressure(e.f);
    e.wet = e.f.liquid > 1.f;
    return true;
}

// The outside at an opening whose lowest point is `pos`: sea level there, and the game's sea pressure.
bool read_outside(uintptr_t body, void* world, const double* pos, Side& e) {
    memset(&e, 0, sizeof e);
    float height = 0.f;
    if (!g_local_water(reinterpret_cast<void*>(body + kBodyLocalWater), pos, &height)) {
        double out_a[8] = {}, out_b[8] = {};
        height = 0.f;
        g_sea(world, out_a, pos, out_b, &height);
    }
    if (!(height == height)) return false;
    e.level = height;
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
        // The corners sit on the frame (0.75 m for a 0.5 m hatch, 1.76 m for a 1.5 m door), and the game widens
        // that by another 0.125 m each way. For the swap we want the real sill and lintel: the opening's own size
        // (the larger of its two sizes that fits between the corners), centred on them. Otherwise a door whose
        // sill is just above the sea pulls water in.
        {
            const double span = top - bottom, mid = 0.5 * (top + bottom);
            const double a_m = w * double(kVoxel), b_m = h * double(kVoxel);
            double open = -1.0;
            if (a_m <= span + 0.01) open = a_m;
            if (b_m <= span + 0.01 && b_m > open) open = b_m;
            if (open < 0.0) open = span;  // lying flat or tilted: the corners' own height
            if (open < 0.05) open = 0.05;
            bottom = mid - 0.5 * open, top = mid + 0.5 * open;
        }
        pos[1] = bottom;
        float dims[3] = {kVoxel, float(w < h ? w : h) * kVoxel, float(w < h ? h : w) * kVoxel};

        Side s[2];
        if (a ? !read_room(a, s[0]) : !read_outside(body, world, pos, s[0])) continue;
        if (b ? !read_room(b, s[1]) : !read_outside(body, world, pos, s[1])) continue;
        if (g_debug && (s[0].wet || s[1].wet) && g_door_looks.fetch_add(1) % 300 == 0)
            swlog("door %p %dx%d voxels, edge %.2f..%.2f | %s level %.2f p %.3f cap %.0f liquid %.0f gas %.1f | "
                  "%s level %.2f p %.3f cap %.0f liquid %.0f gas %.1f",
                  reinterpret_cast<void*>(door), w, h, bottom, top, a ? "room" : "sea", s[0].level, s[0].p,
                  s[0].f.cap, s[0].f.liquid, s[0].f.gas, b ? "room" : "sea", s[1].level, s[1].p, s[1].f.cap,
                  s[1].f.liquid, s[1].f.gas);
        g_kind = "door";
        if (a && s[1].wet) swap(body, dims, float(bottom), float(top), s[0], s[1]);
        if (b && s[0].wet) swap(body, dims, float(bottom), float(top), s[1], s[0]);
    }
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
        int n = 0;
        bool outside_seen = false, any_room = false;
        for (uint32_t si = 0; si < sides.count; ++si) {
            const uintptr_t side = ring_at(sides, si);
            if (!side) continue;
            const uint32_t index = *reinterpret_cast<const uint32_t*>(side + kSideComp);
            Side& e = s[n];
            if (index >= comps.count) {
                if (outside_seen) continue;
                outside_seen = true;
                if (!read_outside(body, world, pos, e)) continue;
            } else {
                const uintptr_t comp = ring_at(comps, index);
                if (!comp || !read_room(comp, e)) continue;
                any_room = true;
            }
            ++n;
        }
        if (!any_room || n < 2) continue;
        g_kind = "hole";
        for (int c = 0; c < n; ++c) {
            if (!s[c].contents) continue;
            for (int o = 0; o < n; ++o)
                if (o != c && s[o].wet && s[c].contents != s[o].contents)
                    swap(body, dims, float(bottom), float(top), s[c], s[o]);
        }
    }
}

void after_transfer(uintptr_t body, void* world) {
    __try {
        if (g_doors) doors(body, world);
        if (g_breaches) breaches(body, world);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        if (g_faults.fetch_add(1) + 1 >= 3 && g_ready.exchange(false)) {
            swlog("reading the game's compartments faulted 3 times; Real Flooding turns itself off");
            mod_status("Off: reading the game's compartments faulted (see real_flooding.log)");
        }
    }
}

void __fastcall transfer_detour(void* body, void* a2, void* a3, void* world, void* a5, uint32_t a6) {
    g_transfer(body, a2, a3, world, a5, a6);
    if (g_ready.load(std::memory_order_relaxed) && body && world)
        after_transfer(reinterpret_cast<uintptr_t>(body), world);
}

bool install_hook() {
    if (!g_ready) return true;  // switched off in setup(); nothing to hook
    if (!hook_address(game_base() + kTransferRva, reinterpret_cast<void*>(&transfer_detour),
                      reinterpret_cast<void**>(&g_transfer))) {
        g_ready = false;
        mod_status("Off: couldn't hook the game's flooding code (see real_flooding.log)");
        swlog("hook at rva %llx failed", static_cast<unsigned long long>(kTransferRva));
        return false;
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
            mod_status("Off: the game code it needs looks different");
            return true;
        }
    for (const FloatCheck& f : kFloats)
        if (*reinterpret_cast<const float*>(base + f.rva) != f.v) {
            swlog("constant at rva %llx isn't %g: off", static_cast<unsigned long long>(f.rva), double(f.v));
            mod_status("Off: the game's pressure numbers look different");
            return true;
        }
    setting_number(L"speed", 0.01, 100.0, g_speed);
    setting_number(L"min_fill_seconds", 0.5, 3600.0, g_min_fill_s);
    std::wstring v;
    if (swml2::setting(L"flooding", L"debug", v) == SWML_OK && !v.empty()) g_debug = v[0] == L'1';
    if (swml2::setting(L"flooding", L"doors", v) == SWML_OK && !v.empty()) g_doors = v[0] == L'1';
    if (swml2::setting(L"flooding", L"hull_holes", v) == SWML_OK && !v.empty()) g_breaches = v[0] == L'1';
    g_sea = reinterpret_cast<SeaFn>(base + kSeaRva);
    g_local_water = reinterpret_cast<LocalWaterFn>(base + kLocalWaterRva);
    g_ready = true;
    swlog("ready: speed %.2f, a room fills in no less than %.1f s per opening, doors %d, hull holes %d, debug %d",
          double(g_speed), double(g_min_fill_s), int(g_doors), int(g_breaches), int(g_debug));
    mod_status("OK - air escapes through underwater openings (speed %.2gx)", double(g_speed));
    return true;
}
ModSetup registration{setup};
} // namespace

// SPDX-License-Identifier: MIT
//
// Going Commando's Gravity Boots in place of Ratchet & Clank's Magneboots.
//
// Going Commando has no state of its own for magnetic surfaces: Ratchet walks, runs, jumps,
// strafes and fights on them as on any ground, and only his gravity changes, along the surface's
// normal, held while a magnetic surface is within 2.5 units under him (in the air too, so a jump
// comes back down onto the wall). Ratchet & Clank instead puts him in a slow magnet walk (state
// 0x3F), turns X into a hop (0x71), locks his items, and lets go of the surface 0.3 units off it.
//
// What decides all of that is one flag, the hero's "held by the Magneboots" (Hero.unk308). His
// state machine asks for the magnet walk and the hop by it; the mod turns those into the run and
// the jump as they are entered, with the flag hidden from the state change (MagnetFlagHidden), and
// hides it from his item update. His collision keeps it: it lets him walk from the floor up a
// magnetic wall. His gravity mode gets Going Commando's rule (holds).
//
// Memory is anything with read<T>(address) and write(address, value), openrac::Memory in the game
// and a plain buffer in the tests.
#pragma once

#include <cmath>
#include <cstdint>

#include "layout.hpp"

namespace magneboots {

// How far under him a magnetic surface still holds him (Going Commando's).
constexpr float kHoldDistance = 2.5f;
// Off a magnetic surface (a jump, a double jump, a step off its edge) its gravity stays, as in
// Going Commando's jumps on one (its states 59, 109, 110 hold gravity whatever the distance), until
// he lands or this many frames have gone by; then the world's.
constexpr int kAirHoldFrames = 90;
// In the air, held, with no magnetic surface on the line of its gravity under him (the probe, cast
// along it, finds none at any distance: he has gone past the side of a narrow track), its gravity
// stays only this many frames, enough to cross a gap in the track; then the world's. Held for the
// whole kAirHoldFrames, that gravity pulled him on away from everything: off the side of a track
// upside down, up into the sky for a second and a half. Going Commando's own magnet flag wants a
// magnetic surface under him (within 2.5, UpdateHeroGroundMaterialFlags at hero+0x348): it never
// pulls him toward one that is not there.
constexpr int kOffSurfaceFrames = 20;
// Held, on the ground and tilted more than 45 degrees from upright (its normal's z below this), he
// keeps the surface's gravity on any ground, magnetic or not, as Ratchet & Clank's magnet walk does
// (resolve_hero_gravity_mode is 1 in state 0x3F whatever the ground; 0x3F gives way to the run only
// on plain ground within 45 degrees of upright): the pad under the Oltanis elevator (class 685),
// which he rides upside down at the top of a magnetic track.
constexpr float kUprightNormalZ = 0.70710678f;
// ...and only as long as that ground goes on from the surface he was held on: no deeper behind its
// plane than kFlushStep, no prouder of it than kProudStep. Plain rock a raised track stands proud of
// (Orxon's ceiling track by 0.8) is not the track: dropped onto it off the track's edge, he falls, as
// in Going Commando, whose magnet flag wants a magnetic surface under him; held there, he hung on the
// rock below a ledge he could only jump back up. A plain ledge on the track (the beams 0.52 proud of
// Drek's Fleet's underside track, the platform 0.5 proud at the end of Batalia's) holds him as the
// magnet walk would (its gravity is the surface's whatever the ground): a jump onto one is no fall.
constexpr float kFlushStep = 0.3f;
constexpr float kProudStep = 0.6f;

// While alive, the hero's Magneboots flag reads 0; then it is put back, unless the game set it
// meanwhile. Nests: an inner one finds it hidden and changes nothing.
template <class Memory>
class MagnetFlagHidden {
public:
    MagnetFlagHidden(const Memory& memory, std::uint32_t hero)
        : m_memory(memory), m_flag(hero + kMagnetFlag), m_saved(memory.template read<std::int16_t>(m_flag)) {
        if (m_saved != 0) {
            memory.write(m_flag, std::int16_t{0});
        }
    }

    ~MagnetFlagHidden() {
        if (m_saved != 0 && m_memory.template read<std::int16_t>(m_flag) == 0) {
            m_memory.write(m_flag, m_saved);
        }
    }

    // The flag as it was before it was hidden (0 when it was clear, or already hidden).
    std::int16_t saved() const { return m_saved; }

    MagnetFlagHidden(const MagnetFlagHidden&) = delete;
    MagnetFlagHidden& operator=(const MagnetFlagHidden&) = delete;

private:
    const Memory& m_memory;
    std::uint32_t m_flag;
    std::int16_t m_saved;
};

// Alive across a state change on a magnetic surface (enter_move_state, the flag hidden): the state
// change takes the Magneboots off when they are on, the flag reads 0 and another foot item waits to
// go back on (Hero.saved_item[1]: the Grindboots, or whatever he wore when the boots were forced
// in), so with the flag hidden it would ask for that on every state change on the surface (a step,
// a weapon, a jump). The boots off, the surface lets go of him. Made before the flag is hidden: when
// the flag was really set and the boots on, a take-off asked for meanwhile is withdrawn, which is
// what the game itself does with the flag set (it never asks). The item code acts on the request
// later in the tick, outside the state change, so withdrawing it here is in time. `flag` is the flag
// as the game set it (magnet_flag_as_set): a state change can come from inside his item update,
// where the mod hides the flag too.
template <class Memory>
class BootsKeptOn {
public:
    BootsKeptOn(const Memory& memory, std::uint32_t hero, std::int16_t flag)
        : m_memory(memory),
          m_hero(hero),
          m_watch(flag != 0 &&
                  memory.template read<std::int32_t>(hero + kFeetItem) == kMagnebootsItem &&
                  memory.template read<std::int32_t>(hero + kRestoreFeetItem) == 0) {}

    ~BootsKeptOn() {
        if (m_watch && m_memory.template read<std::int32_t>(m_hero + kFeetItem) == kMagnebootsItem) {
            m_memory.write(m_hero + kRestoreFeetItem, std::int32_t{0});
        }
    }

    BootsKeptOn(const BootsKeptOn&) = delete;
    BootsKeptOn& operator=(const BootsKeptOn&) = delete;

private:
    const Memory& m_memory;
    std::uint32_t m_hero;
    bool m_watch;
};

// The flag as the game set it: what memory reads, or, while his item update hides it
// (MagnetFlagHidden around update_equipped_items), the value hidden there. A state change made
// from inside his item update (a weapon's update turning the first-person look, state 0x1, into
// LOOK_RELEASE_WAIT 0x1E the tick it starts) reads the hidden 0 otherwise.
inline std::int16_t magnet_flag_as_set(std::int16_t read, std::int16_t hidden) { return read != 0 ? read : hidden; }

// The state the game asked for, as Going Commando would have it: its own on plain ground.
inline std::int32_t plain_ground_state(std::int32_t state) {
    switch (state) {
    case kMagnetWalk:
        return kRun;
    case kMagnetHop:
        return kJump;
    default:
        return state;
    }
}

// Whether a request for `asked` is one to leave out: the magnet walk asked for while he already
// runs (the run's tick asks for it every tick on a magnetic surface), which entered again would
// restart his run.
inline bool already_there(std::int32_t asked, std::int32_t current) {
    return asked == kMagnetWalk && current == kRun;
}

struct Vec3 {
    float x = 0.0f, y = 0.0f, z = 0.0f;

    float length() const { return std::sqrt(x * x + y * y + z * z); }
};

struct Probe {
    // The collision type found under him (kMagneticGround for a magnetic surface).
    std::int16_t ground_type;
    // How far it is, along his gravity.
    float ground_distance;
    // The Magneboots on his feet.
    bool wearing_boots;
    // In a vehicle, as Clank, on a board: the boots do nothing.
    bool in_vehicle;
    // Where the probe met the ground (its point; nothing found, no matter).
    Vec3 point{};
};

// How far into the surface the probe may find him and he is still on it, not past it. On the ground
// his gravity pushes him into the surface every tick (54 dt^2 along its normal, 0.015 at 60 a second),
// the probe after his move finds the surface over his feet (a negative ground_distance) and the game
// puts him back on it after the probe (correct_hero_ground_penetration), leaving the distance as it
// was. Read at 0 or more only, a run on a magnetic surface never held him: only a stop (his idle
// states put him on the ground point, at 0) did, and the hold went on over steep ground (keeps_tilted)
// only once it was on.
constexpr float kSinkTolerance = 0.1f;

// Going Commando's rule: the surface's gravity while a magnetic surface is within kHoldDistance
// under him, in the air too (or he is sunk into it by less than kSinkTolerance).
inline bool holds(const Probe& p) {
    return p.wearing_boots && !p.in_vehicle && p.ground_type == kMagneticGround &&
           p.ground_distance > -kSinkTolerance && p.ground_distance < kHoldDistance;
}

// Whether a magnetic surface is anywhere on the probe's line under him (its gravity's line, up to
// 48 units), not only within kHoldDistance: high in a jump over the track he is still above it.
inline bool over_surface(const Probe& p) {
    return !p.in_vehicle && p.ground_type == kMagneticGround && p.ground_distance > -kSinkTolerance;
}

// A normal the game can pull against: about unit length.
inline bool usable(const Vec3& n) {
    const float l = n.length();
    return std::isfinite(l) && l > 0.5f && l < 1.5f;
}

// Whether a hold already on goes on over ground that is not magnetic: on it (no frames in the air),
// tilted more than 45 degrees from upright (kUprightNormalZ), the boots on and not in a vehicle.
inline bool keeps_tilted(const Probe& p, int air_frames, const Vec3& normal) {
    return p.wearing_boots && !p.in_vehicle && air_frames == 0 && usable(normal) && normal.z < kUprightNormalZ;
}

inline float dot3(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }

// Whether `point` goes on from the plane through `on` with unit normal `normal` (pointing at him):
// at most kFlushStep behind it, at most kProudStep in front of it.
inline bool flush(const Vec3& point, const Vec3& on, const Vec3& normal) {
    const Vec3 d{point.x - on.x, point.y - on.y, point.z - on.z};
    const float offset = dot3(d, normal);
    return offset >= -kFlushStep && offset <= kProudStep;
}

// The surface's gravity, from one update to the next: on a magnetic surface within kHoldDistance,
// on any ground tilted past 45 degrees he is on while held (keeps_tilted) flush with the surface
// (flush, against the plane where it last found it), and on, with that
// surface's normal, through the air until he lands elsewhere, kAirHoldFrames go by or he has been
// kOffSurfaceFrames with no magnetic surface under him (over_surface).
class SurfaceHold {
public:
    // After his update: what the probe found, his frames in the air and the probe's normal.
    void update(const Probe& probe, int air_frames, const Vec3& normal) {
        m_magnetic = holds(probe);
        m_found = m_magnetic || (m_active && keeps_tilted(probe, air_frames, normal) &&
                                 flush(probe.point, m_point, m_normal));
        if (m_found) {
            m_active = true;
            m_off_surface = 0;
            m_point = probe.point;
            if (usable(normal)) {
                m_normal = normal;
            }
            return;
        }
        if (m_active && air_frames > 0 && air_frames <= kAirHoldFrames && !probe.in_vehicle) {
            m_off_surface = over_surface(probe) ? 0 : m_off_surface + 1;
            if (m_off_surface <= kOffSurfaceFrames) {
                return;  // off the surface, in the air, over it or not for long: its gravity stays
            }
        }
        m_active = false;
        m_off_surface = 0;
    }

    bool active() const { return m_active; }

    // Whether this update's probe found a magnetic surface within kHoldDistance (not just tilted
    // ground the hold goes on over).
    bool magnetic() const { return m_magnetic; }

    // Whether this update's probe found the surface itself (or tilted ground it goes on over); if not, the game's ground normal is
    // what is left of the probe's clearing (no direction, or a wrong one on a sloped wall), and
    // normal() stands in for it.
    bool found() const { return m_found; }

    // The normal to pull against when the probe did not find the surface.
    const Vec3& normal() const { return m_normal; }

private:
    bool m_active = false;
    bool m_found = false;
    bool m_magnetic = false;
    // Updates in a row, in the air and held, with no magnetic surface under him.
    int m_off_surface = 0;
    // Where the probe last found the surface (or flush ground the hold went on over).
    Vec3 m_point{};
    Vec3 m_normal{0.0f, 0.0f, 1.0f};
};

// The run on a magnetic surface, moved as the magnet walk (state 0x3F) it stands in for: the game's
// run (hero_update_movement, its RUN case) is written for the world's gravity, and two of its lines
// do something else under the surface's.
//
// On a moving platform (Drek's Fleet's flipping magnet elevators, class 1380) the magnet walk puts
// him on the ground point the probe found on it every tick (with ground_moby set: position, ground
// distance 0, no frames in the air), as his idle states do on magnetic ground; the run does not, so
// the platform turned out from under him, and a crouch (an idle state) put him back on it.
//
// In the air, the run takes his velocity from resolved_velocity_z (the part of last tick's movement
// along his gravity) plus gravity (add_hero_gravity_offset): under the world's gravity that replaces
// only the z of the velocity it has just set along the ground, under the surface's (case 1) all of
// it, and he stops dead for every tick off the ground. A seam between two track pieces is such a
// tick: the next piece sits a few hundredths deeper (Drek's Fleet's at 0.046 and 0.032), past the
// probe's 0.02, and the magnet walk, which starts from resolved_velocity (all of last tick's
// movement), carries on over it where the run stalls; a jump, whose air movement keeps his speed,
// takes him over.
//
// Within this of a moving platform under him, he is put on it.
constexpr float kGlueDistance = 0.5f;

struct RunStep {
    // Put him on the ground point (the platform under him).
    bool glue = false;
    // Off the ground: keep his run's velocity along the surface (run_air_base).
    bool keep_speed = false;
};

// What the run needs this tick: running (states 2, 0x73), held by the surface's gravity, a moby
// under him (ground_moby) at `ground_distance`, and his frames in the air.
inline RunStep run_on_surface(bool running, bool held, bool on_moby, float ground_distance, int air_frames) {
    RunStep step;
    if (!running || !held) {
        return step;
    }
    step.glue = on_moby && std::fabs(ground_distance) <= kGlueDistance;
    step.keep_speed = !step.glue && air_frames != 0;
    return step;
}

// What to put in resolved_velocity_z so that the run's airborne line (velocity = that + gravity) keeps
// what it means under the world's gravity: his velocity along the surface (plane of unit `normal`), as
// the run just set it, plus the part of his movement along his gravity (`along_gravity`).
inline Vec3 run_air_base(const Vec3& velocity, const Vec3& along_gravity, const Vec3& normal) {
    const float l = normal.length();
    if (!(l > 0.0f)) {
        return along_gravity;
    }
    const Vec3 n{normal.x / l, normal.y / l, normal.z / l};
    const float out = dot3(velocity, n);
    return {velocity.x - n.x * out + along_gravity.x, velocity.y - n.y * out + along_gravity.y,
            velocity.z - n.z * out + along_gravity.z};
}

}  // namespace magneboots

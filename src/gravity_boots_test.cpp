// SPDX-License-Identifier: MIT
//
// The Gravity Boots' rules (gravity_boots.hpp) on a plain buffer standing in for game memory.
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <vector>

#include "gravity_boots.hpp"

namespace {

using namespace magneboots;

struct Buffer {
    std::vector<std::uint8_t> bytes = std::vector<std::uint8_t>(0x4000);

    template <class T>
    T read(std::uint32_t address) const {
        T value;
        std::memcpy(&value, bytes.data() + address, sizeof value);
        return value;
    }

    template <class T>
    void write(std::uint32_t address, const T& value) const {
        std::memcpy(const_cast<std::uint8_t*>(bytes.data()) + address, &value, sizeof value);
    }
};

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

constexpr std::uint32_t kHero = 0x100u;

std::int16_t flag(const Buffer& b) { return b.read<std::int16_t>(kHero + kMagnetFlag); }

void the_flag_is_hidden_and_put_back() {
    Buffer b;
    b.write(kHero + kMagnetFlag, std::int16_t{1});
    {
        const MagnetFlagHidden<Buffer> hidden(b, kHero);
        check(flag(b) == 0, "hidden while alive");
        {
            const MagnetFlagHidden<Buffer> inner(b, kHero);
            check(flag(b) == 0, "nested: still hidden");
        }
        check(flag(b) == 0, "nested: the inner one puts nothing back");
    }
    check(flag(b) == 1, "put back");
}

void a_flag_the_game_sets_meanwhile_stays() {
    Buffer b;
    b.write(kHero + kMagnetFlag, std::int16_t{1});
    {
        const MagnetFlagHidden<Buffer> hidden(b, kHero);
        b.write(kHero + kMagnetFlag, std::int16_t{2});
    }
    check(flag(b) == 2, "the game's value kept");
}

void a_clear_flag_is_left_alone() {
    Buffer b;
    {
        const MagnetFlagHidden<Buffer> hidden(b, kHero);
    }
    check(flag(b) == 0, "clear stays clear");
}

void magnet_states_become_plain_ground_ones() {
    check(plain_ground_state(kMagnetWalk) == kRun, "magnet walk: run");
    check(plain_ground_state(kMagnetHop) == kJump, "hop: jump");
    check(plain_ground_state(kJump) == kJump, "others as asked");
    check(already_there(kMagnetWalk, kRun), "the run's tick asking for the walk: left out");
    check(!already_there(kMagnetWalk, 0), "from idle: entered (as the run)");
    check(!already_there(kRun, kRun), "a run asked for: the game's to decide");
}

void the_surface_holds_within_2_5() {
    const Probe on{kMagneticGround, 0.0f, true, false};
    check(holds(on), "standing on it");
    check(holds({kMagneticGround, 2.4f, true, false}), "2.4 above it (a jump)");
    check(!holds({kMagneticGround, 2.5f, true, false}), "2.5 above it: let go");
    check(!holds({1, 0.0f, true, false}), "plain ground");
    check(!holds({-1, 32.0f, true, false}), "nothing under him");
    check(!holds({kMagneticGround, 0.0f, false, false}), "no boots");
    check(!holds({kMagneticGround, 0.0f, true, true}), "in a vehicle");
    check(!holds({kMagneticGround, -1.0f, true, false}), "a bad distance");
    // Running, his gravity sinks him 0.015 into the surface before the probe looks.
    check(holds({kMagneticGround, -0.015f, true, false}), "sunk into it by his gravity's push: held");
}

void the_hold_lasts_through_a_jump_until_landing() {
    SurfaceHold h;
    const Vec3 wall{1.0f, 0.0f, 0.0f};
    h.update({kMagneticGround, 0.0f, true, false}, 0, wall);
    check(h.active() && h.found() && h.normal().x == 1.0f, "on the wall: held, its normal kept");
    h.update({-1, 32.0f, true, false}, 30, Vec3{});
    check(h.active() && !h.found(), "high in a double jump, nothing found: still held, normal stands in");
    check(h.normal().x == 1.0f, "the wall's normal still");
    h.update({kMagneticGround, 1.0f, true, false}, 40, wall);
    check(h.active(), "coming back down onto it");
    h.update({kMagneticGround, 0.0f, true, false}, 0, wall);
    check(h.active(), "landed on it");
}

void the_hold_ends_on_other_ground_or_after_a_while() {
    SurfaceHold h;
    h.update({kMagneticGround, 0.0f, true, false}, 0, Vec3{0, 0, 1});
    h.update({1, 0.0f, true, false}, 0, Vec3{0, 0, 1});
    check(!h.active(), "landed on plain ground: let go");
    h.update({kMagneticGround, 0.0f, true, false}, 0, Vec3{0, 0, 1});
    h.update({-1, 32.0f, true, false}, kAirHoldFrames + 1, Vec3{});
    check(!h.active(), "too long in the air: let go");
    h.update({kMagneticGround, 0.0f, true, false}, 0, Vec3{0, 0, 1});
    h.update({-1, 32.0f, true, true}, 5, Vec3{});
    check(!h.active(), "into a vehicle: let go");
}

void off_the_side_of_the_track_the_hold_lets_go() {
    // Upside down under a track (its normal the world's down), a double jump that drifts past its
    // side: the probe, cast along the held gravity, finds no magnetic surface any more.
    SurfaceHold h;
    const Vec3 ceiling{0.0f, 0.0f, -1.0f};
    h.update({kMagneticGround, 0.0f, true, false}, 0, ceiling);
    int air = 1;
    for (; air <= kOffSurfaceFrames; ++air) {
        h.update({-1, 32.0f, true, false}, air, Vec3{});
    }
    check(h.active(), "a moment past the side: still held");
    h.update({0, 6.0f, true, false}, air, Vec3{});
    check(!h.active(), "longer past it (rock beyond, not magnetic): let go, long before kAirHoldFrames");
    check(air < kAirHoldFrames, "well short of the air hold");
}

void over_the_track_or_across_a_gap_the_hold_stays() {
    SurfaceHold h;
    const Vec3 wall{1.0f, 0.0f, 0.0f};
    h.update({kMagneticGround, 0.0f, true, false}, 0, wall);
    int air = 1;
    // High in a jump over it: the track still under him, farther than kHoldDistance.
    for (; air <= 40; ++air) {
        h.update({kMagneticGround, 6.0f, true, false}, air, Vec3{});
    }
    check(h.active() && !h.found(), "over the track, 6 units off it: held all along");
    // A gap in the track, shorter than kOffSurfaceFrames, then the track again.
    for (int i = 0; i < kOffSurfaceFrames; ++i, ++air) {
        h.update({-1, 32.0f, true, false}, air, Vec3{});
    }
    h.update({kMagneticGround, 3.0f, true, false}, air++, Vec3{});
    check(h.active(), "across a gap: held");
    for (int i = 0; i < kOffSurfaceFrames; ++i, ++air) {
        h.update({-1, 32.0f, true, false}, air, Vec3{});
    }
    check(h.active(), "the count starts again after the track was under him");
    check(over_surface({kMagneticGround, 40.0f, true, false}) && !over_surface({kMagneticGround, -1.0f, true, false}) &&
              !over_surface({1, 2.0f, true, false}) && !over_surface({kMagneticGround, 1.0f, true, true}),
          "over_surface");
}

void a_bad_normal_is_not_remembered() {
    SurfaceHold h;
    h.update({kMagneticGround, 0.0f, true, false}, 0, Vec3{0, 0, 1});
    h.update({kMagneticGround, 0.0f, true, false}, 0, Vec3{0, 0, 0});
    check(h.normal().z == 1.0f, "a zero normal: the last good one kept");
    check(!usable(Vec3{0, 0, 0}) && usable(Vec3{0, 1, 0}), "usable");
}

void the_hold_goes_on_over_tilted_plain_ground() {
    SurfaceHold h;
    const Vec3 wall{1.0f, 0.0f, 0.0f};
    h.update({kMagneticGround, 0.0f, true, false}, 0, wall);
    // Onto the underside of a plain pad (facing down), on the ground.
    const Vec3 down{0.0f, 0.1f, -0.995f};
    h.update({0, 0.0f, true, false}, 0, down);
    check(h.active() && h.found() && !h.magnetic(), "held on, upside down on plain ground: held");
    check(h.normal().z < -0.9f, "its normal taken");
    // Steep plain ground (60 degrees from upright).
    h.update({0, 0.0f, true, false}, 0, Vec3{0.866f, 0.0f, 0.5f});
    check(h.active() && h.found(), "60 degrees from upright: held");
    // Back near upright: the old rule, plain ground lets go.
    h.update({0, 0.0f, true, false}, 0, Vec3{0.5f, 0.0f, 0.866f});
    check(!h.active() && !h.found(), "30 degrees from upright, plain ground: let go");
}

void plain_rock_behind_a_raised_track_lets_go() {
    // Orxon's ceiling track: magnetic, facing down at z = 58, standing 0.8 proud of the plain rock
    // ceiling beside it (z = 58.8). Off its edge he drops onto the rock.
    SurfaceHold h;
    const Vec3 ceiling{0.0f, 0.0f, -1.0f};
    h.update({kMagneticGround, 0.0f, true, false, {310.0f, 329.0f, 58.0f}}, 0, ceiling);
    check(h.active(), "on the track: held");
    for (int air = 1; air <= 8; ++air) {
        h.update({0, 0.8f, true, false, {310.5f, 328.5f, 58.8f}}, air, ceiling);
    }
    check(h.active(), "off the edge, in the air: still held (over the rock, not long)");
    h.update({0, 0.0f, true, false, {310.6f, 328.4f, 58.8f}}, 0, ceiling);
    check(!h.active(), "landed on the rock 0.8 behind the track: let go, he falls");
}

void flush_plain_ground_is_followed_where_it_goes() {
    // A plain pad flush with the end of a wall track, curving away a little each step: held all the
    // way, as the plane follows him.
    SurfaceHold h;
    const Vec3 wall{1.0f, 0.0f, 0.0f};
    h.update({kMagneticGround, 0.0f, true, false, {0.0f, 0.0f, 0.0f}}, 0, wall);
    for (int i = 1; i <= 10; ++i) {
        h.update({0, 0.0f, true, false, {0.1f * static_cast<float>(i), 0.0f, 0.15f * static_cast<float>(i)}}, 0, wall);
        check(h.active() && h.found(), "flush plain ground, step by step: held");
    }
    h.update({0, 0.0f, true, false, {1.0f + 0.25f, 0.0f, 1.5f}}, 0, wall);
    check(h.active(), "a step of 0.25: flush still");
    // A plain ledge 0.5 proud of it (toward him, along the normal), as the beams on Drek's Fleet's
    // underside track: held.
    h.update({0, 0.0f, true, false, {1.25f + 0.5f, 0.0f, 1.5f}}, 0, wall);
    check(h.active(), "a ledge 0.5 proud of the surface: held");
    // From there 0.5 behind it, onto plain rock: let go.
    h.update({0, 0.0f, true, false, {1.75f - 0.5f, 0.0f, 1.6f}}, 0, wall);
    check(!h.active(), "a step of 0.5 behind the surface onto plain rock: let go");
    const Vec3 up{0.0f, 0.0f, 1.0f};
    check(flush({0.0f, 0.0f, -0.3f}, {}, up) && !flush({0.0f, 0.0f, -0.31f}, {}, up), "flush: at most kFlushStep behind");
    check(flush({0.0f, 0.0f, 0.6f}, {}, up) && !flush({0.0f, 0.0f, 0.61f}, {}, up), "flush: at most kProudStep in front");
}

void the_run_moves_as_the_magnet_walk() {
    // Off his surface or not running: nothing.
    check(!run_on_surface(false, true, true, 0.0f, 0).glue && !run_on_surface(true, false, true, 0.0f, 3).keep_speed,
          "not running or not held: left alone");
    // On a moving platform: put on it, and so on the ground.
    RunStep step = run_on_surface(true, true, true, 0.1f, 0);
    check(step.glue && !step.keep_speed, "on a platform (a magnet elevator): put on it");
    check(run_on_surface(true, true, true, -0.3f, 0).glue, "a little into it: put on it");
    step = run_on_surface(true, true, true, 3.0f, 4);
    check(!step.glue && step.keep_speed, "a platform far under him: not pulled onto it, his speed kept in the air");
    step = run_on_surface(true, true, false, 0.05f, 1);
    check(!step.glue && step.keep_speed, "a tick off the ground at a seam: his speed kept");
    check(!run_on_surface(true, true, false, 0.0f, 0).keep_speed, "on the ground: the run's own");
    // The airborne base: his velocity along the surface, plus his movement along gravity.
    const Vec3 b = run_air_base({0.1f, 0.0f, 0.02f}, {0.0f, 0.0f, -0.01f}, {0.0f, 0.0f, 1.0f});
    check(b.x == 0.1f && b.y == 0.0f && std::fabs(b.z + 0.01f) < 1e-6f, "on a floor: x, y kept, z from the resolved part");
    // On a ceiling, running along x.
    const Vec3 c = run_air_base({0.0f, 0.12f, 0.03f}, {0.0f, 0.0f, 0.02f}, {0.0f, 0.0f, -1.0f});
    check(c.y == 0.12f && std::fabs(c.z - 0.02f) < 1e-6f, "on a ceiling: along it kept, the part into it from the resolved");
    // On a wall facing +x, a little into it.
    const Vec3 w = run_air_base({0.02f, 0.1f, 0.05f}, {-0.01f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f});
    check(std::fabs(w.x + 0.01f) < 1e-6f && w.y == 0.1f && w.z == 0.05f, "on a wall: the normal need not be unit");
}

void tilted_plain_ground_never_starts_a_hold() {
    SurfaceHold h;
    h.update({0, 0.0f, true, false}, 0, Vec3{0.0f, 0.0f, -1.0f});
    check(!h.active() && !h.found(), "never held: plain ground upside down starts nothing");
    h.update({kMagneticGround, 0.0f, true, false}, 0, Vec3{1.0f, 0.0f, 0.0f});
    h.update({0, 0.0f, true, true}, 0, Vec3{0.0f, 0.0f, -1.0f});
    check(!h.active(), "in a vehicle: let go");
    h.update({kMagneticGround, 0.0f, true, false}, 0, Vec3{1.0f, 0.0f, 0.0f});
    h.update({0, 0.0f, false, false}, 0, Vec3{0.0f, 0.0f, -1.0f});
    check(!h.active(), "boots off: let go");
}

}  // namespace

// What hero_set_state does with the feet slot (hero_idle_and_items.c): the Magneboots on, the flag
// reading 0 and another foot item waiting: the take-off is asked for.
void game_state_change(const Buffer& b) {
    if (b.read<std::int16_t>(kHero + kMagnetFlag) == 0 && b.read<std::int32_t>(kHero + kFeetItem) == kMagnebootsItem) {
        b.write(kHero + kRestoreFeetItem, std::int32_t{1});
    }
}

std::int32_t restore(const Buffer& b) { return b.read<std::int32_t>(kHero + kRestoreFeetItem); }

void the_boots_stay_on_through_a_state_change_on_the_surface() {
    Buffer b;
    b.write(kHero + kMagnetFlag, std::int16_t{1});
    b.write(kHero + kFeetItem, kMagnebootsItem);
    {
        const BootsKeptOn<Buffer> boots(b, kHero, flag(b));
        const MagnetFlagHidden<Buffer> hidden(b, kHero);
        game_state_change(b);
        check(restore(b) == 1, "the game asks for the take-off with the flag hidden");
    }
    check(restore(b) == 0, "on the surface: the take-off is withdrawn");
    check(flag(b) == 1, "and the flag is back");
}

void off_the_surface_the_boots_come_off_as_ever() {
    Buffer b;
    b.write(kHero + kFeetItem, kMagnebootsItem);
    {
        const BootsKeptOn<Buffer> boots(b, kHero, flag(b));
        const MagnetFlagHidden<Buffer> hidden(b, kHero);
        game_state_change(b);
    }
    check(restore(b) == 1, "off the surface: the game's take-off stands");
}

void a_take_off_asked_for_before_stands() {
    Buffer b;
    b.write(kHero + kMagnetFlag, std::int16_t{1});
    b.write(kHero + kFeetItem, kMagnebootsItem);
    b.write(kHero + kRestoreFeetItem, std::int32_t{1});
    {
        const BootsKeptOn<Buffer> boots(b, kHero, flag(b));
        const MagnetFlagHidden<Buffer> hidden(b, kHero);
        game_state_change(b);
    }
    check(restore(b) == 1, "a request from before the state change is left alone");
}

void the_flag_as_set_through_the_item_update() {
    check(magnet_flag_as_set(1, 0) == 1, "read: as read");
    check(magnet_flag_as_set(0, 1) == 1, "hidden by the item update: the hidden value");
    check(magnet_flag_as_set(0, 0) == 0, "clear: clear");
}

// The first-person look with a gun: the weapon's update, inside his item update (the flag hidden
// there), turns LOOK into LOOK_RELEASE_WAIT; the state change must still keep the boots on.
void the_boots_stay_on_through_a_state_change_from_the_item_update() {
    Buffer b;
    b.write(kHero + kMagnetFlag, std::int16_t{1});
    b.write(kHero + kFeetItem, kMagnebootsItem);
    {
        const MagnetFlagHidden<Buffer> items(b, kHero);
        {
            // What 1.0.3 did: the flag read as it is, hidden, so nothing watched.
            const BootsKeptOn<Buffer> boots(b, kHero, flag(b));
            const MagnetFlagHidden<Buffer> hidden(b, kHero);
            game_state_change(b);
        }
        check(restore(b) == 1, "read under the item update's hiding: the take-off stood (the bug)");
        b.write(kHero + kRestoreFeetItem, std::int32_t{0});
        {
            const BootsKeptOn<Buffer> boots(b, kHero, magnet_flag_as_set(flag(b), items.saved()));
            const MagnetFlagHidden<Buffer> hidden(b, kHero);
            game_state_change(b);
        }
        check(restore(b) == 0, "told the flag as set: the take-off is withdrawn");
    }
    check(flag(b) == 1, "and the flag is back after the item update");
}

void other_foot_items_are_left_alone() {
    Buffer b;
    b.write(kHero + kMagnetFlag, std::int16_t{1});
    b.write(kHero + kFeetItem, std::int32_t{0x1D});
    {
        const BootsKeptOn<Buffer> boots(b, kHero, flag(b));
        b.write(kHero + kRestoreFeetItem, std::int32_t{1});  // the Grindboots' own take-off
    }
    check(restore(b) == 1, "the Grindboots' take-off stands");
}

int main() {
    the_flag_is_hidden_and_put_back();
    a_flag_the_game_sets_meanwhile_stays();
    a_clear_flag_is_left_alone();
    magnet_states_become_plain_ground_ones();
    the_surface_holds_within_2_5();
    the_hold_lasts_through_a_jump_until_landing();
    the_hold_ends_on_other_ground_or_after_a_while();
    off_the_side_of_the_track_the_hold_lets_go();
    over_the_track_or_across_a_gap_the_hold_stays();
    a_bad_normal_is_not_remembered();
    the_hold_goes_on_over_tilted_plain_ground();
    tilted_plain_ground_never_starts_a_hold();
    plain_rock_behind_a_raised_track_lets_go();
    flush_plain_ground_is_followed_where_it_goes();
    the_run_moves_as_the_magnet_walk();
    the_boots_stay_on_through_a_state_change_on_the_surface();
    off_the_surface_the_boots_come_off_as_ever();
    a_take_off_asked_for_before_stands();
    the_flag_as_set_through_the_item_update();
    the_boots_stay_on_through_a_state_change_from_the_item_update();
    other_foot_items_are_left_alone();
    if (failures == 0) {
        std::printf("gravity_boots: all passed\n");
    }
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

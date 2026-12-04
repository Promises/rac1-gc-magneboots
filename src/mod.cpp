// SPDX-License-Identifier: MIT
//
// Going Commando Magneboots: Going Commando's Gravity Boots in place of Ratchet & Clank's
// Magneboots (gravity_boots.hpp says what that is and how).
//
// Five hook points:
//   rac1.player.update_motion_input     after his state machine and movement, the ground probe
//                                       says whether the surface holds him next tick
//   rac1.player.enter_move_state        each state change, flag hidden, the magnet walk and hop
//                                       asked for as the run and the jump (his state machine asks
//                                       for them on a magnetic surface: walk, X), and the boots
//                                       kept on (BootsKeptOn)
//   rac1.player.resolve_gravity_mode    the surface's gravity while a magnetic surface holds him
//                                       (Going Commando's 2.5, not 0.3), on any ground tilted past
//                                       45 degrees he walks on while held (as the magnet walk), and
//                                       on through a jump or a step off its edge until he lands
//                                       (SurfaceHold)
//   rac1.player.update_equipped_items   his items, flag hidden: no lock on weapons or quick select (a
//                                       state change his weapons make in it is told the flag as set)
//   rac1.player.set_planar_velocity     his run on a magnetic surface, just set: moved as the magnet
//                                       walk moves (put on a moving platform under him, his speed kept
//                                       off the ground: run_on_surface), and the edge assist
//                                       (edge_assist.hpp, setting "edge_assist") turning it along an
//                                       edge ahead, before his movement and collision use it
// update_motion_input, after the probe, also stands him on the wider tracks' wings (wide_tracks.hpp,
// setting "wide_tracks"): past a magnetic strip's edge, over its wing, he is put on the wing as the
// probe puts him on ground it found; set_planar_velocity takes where he was before his move for it.
// enter_move_state, resolve_gravity_mode and update_equipped_items need mod interface 1.22 or
// later; a game without them refuses the mod with the reason. The edge assist's collision rays
// (collision_line) need 1.17, the wider tracks' collision triangles 1.12.
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "openrac/games/rac1.hpp"
#include "openrac/mod.hpp"

#include "edge_assist.hpp"
#include "gravity_boots.hpp"
#include "layout.hpp"
#include "wide_tracks.hpp"

namespace {

namespace mb = magneboots;

// Hero_UpdateMovement (rac1.player.update_movement): the hero's movement for his state, his turn and
// velocity set, before his move, the tilt and the ground probe. In the SDK after the one this mod
// pins (sdk.lock), so declared here as the generated openrac/games/rac1.hpp declares its hook points.
struct Hero_UpdateMovement {
    static constexpr const char* id = "rac1.player.update_movement";
    static constexpr const char* name = "Hero_UpdateMovement";
    static constexpr const char* signature = "void()";
    using fn = void (*)();
};
using Hidden = mb::MagnetFlagHidden<openrac::Memory>;

struct State {
    openrac::Mod* mod = nullptr;
    mb::Disc disc{};
    // The magnetic surface's gravity from one update to the next (gravity_boots.hpp).
    mb::SurfaceHold hold;
    // The Magneboots flag as the game set it while his item update has it hidden (0 otherwise):
    // a state change from inside that update (a weapon's) reads it here (BootsKeptOn).
    std::int16_t items_flag = 0;
    // The edge assist, and its setting (read again when the launcher changes it).
    mb::EdgeAssist assist;
    bool edge_assist = true;
    // Stopping dead on a magnetic surface (setting "hard_stop").
    bool hard_stop = true;
    // The wider tracks (wide_tracks.hpp), and their setting.
    mb::WideTracks tracks;
    bool wide_tracks = true;
    // Taken at the start of his update each tick (update_motion_input, before the game's), before his
    // move, the tilt and the probe: where he was, his rotation and his frames on the ground.
    struct BeforeMove {
        mb::Vec3 pos{};
        float rot[4]{};
        float spring[4]{};
        std::int32_t grounded = 0;
        // His rotation once his movement has turned him (update_movement), before the tilt.
        bool turned = false;
        float turned_rot[4]{};
        float turned_spring[4]{};
    } before;
    // The wings' width (setting "wing_width").
    float width = mb::kWingWidth;
    // On a wing last tick, and his frames on the ground as the mod left them.
    bool on_wing = false;
    std::int32_t wing_grounded = 0;
    // On the ground (no frames in the air) at the end of last tick's update_motion_input.
    bool was_grounded = false;
};

State& state() {
    static State s;
    return s;
}

openrac::Memory memory() { return state().mod->memory(); }

mb::Vec3 read_normal(const openrac::Memory& m, std::uint32_t hero) {
    return {m.read<float>(hero + mb::kGroundNormal), m.read<float>(hero + mb::kGroundNormal + 4),
            m.read<float>(hero + mb::kGroundNormal + 8)};
}

mb::Vec3 read_vec3(const openrac::Memory& m, std::uint32_t address) {
    return {m.read<float>(address), m.read<float>(address + 4), m.read<float>(address + 8)};
}

// The ground probe of the update that just ran: what is under him and how far.
mb::Probe probe(const openrac::Memory& m, std::uint32_t hero) {
    const auto feet = m.read<std::uint32_t>(hero + mb::kFeetModel);
    const bool boots = feet != 0 && m.read<std::int16_t>(feet + mb::kMobyClass) == mb::kMagnebootsClass;
    return {
        m.read<std::int16_t>(hero + mb::kGroundType),
        m.read<float>(hero + mb::kGroundDistance),
        boots,
        m.read<std::uint8_t>(hero + mb::kVehicleMode) != 0,
        read_vec3(m, hero + mb::kGroundPoint),
    };
}

// The game's collision on a line, the level's faces and the mobys' (a moving magnetic platform is
// one), his own moby passed over; with the wider tracks on, their wings too (the nearer wins).
struct GameRay {
    const openrac::Mod& mod;
    int ignore;
    const mb::WideTracks* tracks = nullptr;

    mb::LineHit operator()(const mb::Vec3& from, const mb::Vec3& to) const {
        const float a[3] = {from.x, from.y, from.z};
        const float b[3] = {to.x, to.y, to.z};
        openrac_line_hit out{};
        mb::LineHit game;
        if (mod.collision_line(a, b, out, OPENRAC_LINE_LEVEL | OPENRAC_LINE_MOBYS, ignore) && out.hit != 0) {
            game = {true, out.surface, {out.normal[0], out.normal[1], out.normal[2]}, {out.point[0], out.point[1], out.point[2]}};
        }
        return tracks != nullptr ? mb::nearer(game, tracks->hit(from, to), from) : game;
    }
};

int hero_slot(const openrac::Memory& m) { return state().mod->moby_slot_of(m.read<std::uint32_t>(state().disc.hero + mb::kHeroMoby)); }

const mb::WideTracks* wings_in_use() { return state().wide_tracks ? &state().tracks : nullptr; }

// After his state's movement has set his velocity along the ground (Hero_SetPlanarVelocity): on a
// magnetic surface, running, the edge assist may turn it along an edge ahead.
void assist_at_edges() {
    State& s = state();
    const openrac::Memory m = memory();
    const std::uint32_t hero = s.disc.hero;
    const std::int32_t hero_state = m.read<std::int32_t>(hero + mb::kHeroState);
    mb::AssistInput in;
    in.enabled = s.edge_assist && s.mod->has_collision_line();
    // Magnetic ground under him, not just tilted ground the hold goes on over (keeps_tilted).
    in.on_magnetic = s.hold.magnetic();
    in.grounded = m.read<std::int16_t>(hero + mb::kAirFrames) == 0 && m.read<std::uint8_t>(hero + mb::kVehicleMode) == 0;
    in.running = hero_state == mb::kRun || hero_state == mb::kRunToo;
    if (!in.enabled || !in.on_magnetic || !in.grounded || !in.running) {
        s.assist.reset();
        return;
    }
    in.position = read_vec3(m, hero + mb::kPosition);
    in.normal = s.hold.normal();
    in.velocity = read_vec3(m, hero + mb::kVelocity);
    in.stick_x = m.read<float>(hero + mb::kStick);
    in.stick_y = m.read<float>(hero + mb::kStick + 4);
    GameRay ray{*s.mod, hero_slot(m), wings_in_use()};
    mb::Vec3 velocity;
    if (s.assist.step(in, ray, velocity)) {
        m.write(hero + mb::kVelocity, velocity.x);
        m.write(hero + mb::kVelocity + 4, velocity.y);
        m.write(hero + mb::kVelocity + 8, velocity.z);
    }
}

void write_vec3(const openrac::Memory& m, std::uint32_t address, const mb::Vec3& v) {
    m.write(address, v.x);
    m.write(address + 4, v.y);
    m.write(address + 8, v.z);
}

void read_vec4(const openrac::Memory& m, std::uint32_t address, float out[4]) {
    for (int i = 0; i < 4; ++i) {
        out[i] = m.read<float>(address + 4u * static_cast<std::uint32_t>(i));
    }
}

void write_vec4(const openrac::Memory& m, std::uint32_t address, const float v[4]) {
    for (int i = 0; i < 4; ++i) {
        m.write(address + 4u * static_cast<std::uint32_t>(i), v[i]);
    }
}

mb::Vec3 along_plane(const mb::Vec3& v, const mb::Vec3& n) { return v - n * mb::dot(v, n); }

// At the start of his update (before his move): what stand_on_wing starts from, standing or running.
void take_before_move() {
    State& s = state();
    const openrac::Memory m = memory();
    const std::uint32_t hero = s.disc.hero;
    s.before.pos = read_vec3(m, hero + mb::kPosition);
    read_vec4(m, hero + mb::kRotation, s.before.rot);
    read_vec4(m, hero + mb::kRotationSpring, s.before.spring);
    s.before.grounded = m.read<std::int32_t>(hero + mb::kGroundedFrames);
    s.before.turned = false;
}

// Let go of the stick on a magnetic surface, he stops where he is. The game's stop (STOP, and the
// stand after it) bleeds his run's speed off along the way he was running (a move impulse, and what
// is left of his velocity), which under the surface's gravity is the plane his run was in: on a
// curl or a slope, by the time it has bled off the surface has turned under him and the slide goes
// somewhere he did not expect. With hard_stop on, held to the surface (or a wing) and on the ground,
// in those states his movement along the surface goes; what goes along its normal stays (the
// surface's gravity holding him to it). Run once his state's movement has set it, before his move.
void stop_dead(const openrac::Memory& m, std::uint32_t hero) {
    State& s = state();
    if (!s.hard_stop || !s.hold.active() || m.read<std::int16_t>(hero + mb::kAirFrames) != 0) {
        return;
    }
    const std::int32_t hero_state = m.read<std::int32_t>(hero + mb::kHeroState);
    if (hero_state != mb::kStop && hero_state != mb::kIdle) {
        return;
    }
    const mb::Vec3 n = s.hold.normal() * (1.0f / s.hold.normal().length());
    const mb::Vec3 v = read_vec3(m, hero + mb::kVelocity);
    write_vec3(m, hero + mb::kVelocity, n * mb::dot(v, n));
    write_vec3(m, hero + mb::kMoveImpulse, mb::Vec3{});
}

// The collision around him, for the wings.
std::vector<mb::Face> collision_around(const mb::Vec3& lo, const mb::Vec3& hi) {
    const float a[3] = {lo.x, lo.y, lo.z};
    const float b[3] = {hi.x, hi.y, hi.z};
    std::vector<mb::Face> faces;
    for (const openrac_collision_triangle& t : state().mod->collision_triangles(a, b, mb::kMaxTriangles)) {
        faces.push_back(mb::face_from_game(t.corners, t.normal, t.type, t.moby));
    }
    return faces;
}

// After his move and the ground probe (update_motion_input), before the hold, his magnet flag and
// his state machine read what the probe found: past the edge of a magnetic strip, over its wing,
// he is put on the wing as the probe would put him on ground it found (wide_tracks.hpp).
void stand_on_wing() {
    State& s = state();
    const openrac::Memory m = memory();
    const std::uint32_t hero = s.disc.hero;
    const State::BeforeMove before = s.before;
    const bool was_on_wing = s.on_wing;
    s.on_wing = false;
    const mb::Probe p = probe(m, hero);
    const mb::Vec3 now = read_vec3(m, hero + mb::kPosition);
    if (!s.wide_tracks || !s.mod->has_collision() || !p.wearing_boots || p.in_vehicle) {
        s.tracks.clear();
        return;
    }
    if (!s.hold.active()) {
        s.tracks.clear();
        return;
    }
    s.tracks.update(now, collision_around);
    const mb::Vec3 up = s.hold.normal();
    // Where his move took him: from where he was, the velocity the move went by, along the surface.
    // Not the game's place: that has gravity's sink in it and, the probe having found nothing, the
    // tilt's turn about his middle toward the world's up, which put on the wing and kept as his
    // movement (displacement, resolved_velocity) carried on into the next tick: a slide.
    const mb::Vec3 to = before.pos + along_plane(read_vec3(m, hero + mb::kVelocity), up);
    // Real ground the probe found right there, going on from the surface (facing within 60 degrees
    // of it): the game's. Not the side of the strip, at 90 degrees to it along its edge: past it is
    // where the wing goes, and put on the wing first, the hold never takes the side face's normal
    // (keeps_tilted would: Batalia's curl down to the floor, by (273.6, 274.2, 37.8), its plain side
    // face at 88 degrees to it, pulled him sideways off the track).
    const mb::Vec3 found_normal = read_normal(m, hero);
    const bool real_near = std::fabs(p.ground_distance) <= mb::kRealGroundNear &&
                           mb::dot(found_normal, up) >= mb::kRealFacing * found_normal.length() * up.length();
    const float away = mb::dot(read_vec3(m, hero + mb::kVelocity), up);
    const mb::OnWing w = mb::stand_on_wing(s.tracks.wings(), to, up, away, real_near, s.was_grounded || was_on_wing);
    if (!w.on) {
        s.wing_grounded = m.read<std::int32_t>(hero + mb::kGroundedFrames);
        return;
    }
    // A wall in the way of the move: the game's collision has pushed him off it; leave that be.
    {
        const GameRay ray{*s.mod, hero_slot(m), nullptr};
        if (ray(before.pos + up * 0.3f, w.pos + up * 0.3f).hit) {
            s.wing_grounded = m.read<std::int32_t>(hero + mb::kGroundedFrames);
            return;
        }
    }
    const mb::Vec3& n = w.n;
    const mb::Vec3 moved = w.pos - before.pos;
    write_vec3(m, hero + mb::kPosition, w.pos);
    write_vec3(m, hero + mb::kGroundPoint, w.pos);
    write_vec3(m, hero + mb::kLastGroundPoint, w.pos);
    m.write(hero + mb::kGroundZ, w.pos.z);
    m.write(hero + mb::kGroundDistance, 0.0f);
    const float normal[4] = {n.x, n.y, n.z, 0.0f};
    const float gravity[4] = {-n.x, -n.y, -n.z, 0.0f};
    write_vec4(m, hero + mb::kGroundNormal, normal);
    write_vec4(m, hero + mb::kGravityDir, gravity);
    m.write(hero + mb::kGroundSlope, 0.0f);
    m.write(hero + mb::kGroundMoby, std::uint32_t{0});
    m.write(hero + mb::kGroundType, mb::kMagneticGround);
    m.write(hero + mb::kAirFrames, std::int16_t{0});
    m.write(hero + mb::kFramesOffGround, std::int16_t{0});
    s.wing_grounded = before.grounded + 1;
    m.write(hero + mb::kGroundedFrames, s.wing_grounded);
    write_vec3(m, hero + mb::kVelocity, along_plane(read_vec3(m, hero + mb::kVelocity), n));
    write_vec3(m, hero + mb::kDisplacement, moved);
    write_vec3(m, hero + mb::kResolvedVelocity, moved);
    write_vec3(m, hero + mb::kResolvedVelocityZ, mb::Vec3{});
    // The tilt eased him toward the normal the probe left (the world's up): his rotation as his
    // movement left it, turned this tick, before the tilt (update_movement). All of it: on a tilted
    // surface the tilt's turn toward the world's up is in the yaw too, and keeping the yaw while
    // putting back the rest turned him round and round standing on the curl's wing at
    // (263.0, 259.7, 46.7). Without that hook point, his rotation at the start of the tick.
    write_vec4(m, hero + mb::kRotation, before.turned ? before.turned_rot : before.rot);
    write_vec4(m, hero + mb::kRotationSpring, before.turned ? before.turned_spring : before.spring);
    s.on_wing = true;
}

// After the run has set his velocity along the ground (Hero_SetPlanarVelocity), held by the surface's
// gravity: what the magnet walk does there and the run does not (gravity_boots.hpp, run_on_surface).
void run_as_the_magnet_walk() {
    State& s = state();
    const openrac::Memory m = memory();
    const std::uint32_t hero = s.disc.hero;
    const std::int32_t hero_state = m.read<std::int32_t>(hero + mb::kHeroState);
    const mb::RunStep step = mb::run_on_surface(
        hero_state == mb::kRun || hero_state == mb::kRunToo, s.hold.active(), m.read<std::uint32_t>(hero + mb::kGroundMoby) != 0,
        m.read<float>(hero + mb::kGroundDistance), m.read<std::int16_t>(hero + mb::kAirFrames));
    if (step.glue) {
        write_vec3(m, hero + mb::kPosition, read_vec3(m, hero + mb::kGroundPoint));
        m.write(hero + mb::kGroundDistance, 0.0f);
        m.write(hero + mb::kAirFrames, std::int16_t{0});
    } else if (step.keep_speed) {
        write_vec3(m, hero + mb::kResolvedVelocityZ,
                   mb::run_air_base(read_vec3(m, hero + mb::kVelocity), read_vec3(m, hero + mb::kResolvedVelocityZ),
                                    s.hold.normal()));
    }
}

void load(openrac::Mod& mod) {
    if (mod.game() != "rac1") {
        throw openrac::Error("this mod is for Ratchet & Clank");
    }
    const bool ntsc = mod.version() == "ntsc";
    if (!ntsc && mod.version() != "pal") {
        throw openrac::Error("this mod knows the PAL and NTSC-U discs only");
    }
    state().mod = &mod;
    state().disc = mb::disc_for(ntsc);
    namespace rac1 = openrac::rac1;

    // Not hidden here: his collision reads the flag too, to let him walk from the floor up a
    // magnetic wall (clip_hero_horizontal_velocity, clip_hero_velocity_against_probed_surfaces),
    // and hidden it stops him at the corner. His state machine's magnet walk and hop come through
    // enter_move_state, where they are turned into the run and the jump.
    mod.hook<rac1::Hero_UpdateMotionInput>([](auto original) {
        take_before_move();
        original();
        stand_on_wing();
        const openrac::Memory m = memory();
        const std::uint32_t hero = state().disc.hero;
        state().hold.update(probe(m, hero), m.read<std::int16_t>(hero + mb::kAirFrames), read_normal(m, hero));
        state().was_grounded = m.read<std::int16_t>(hero + mb::kAirFrames) == 0;
    });

    mod.hook<rac1::Hero_EnterMoveState>([](auto original, std::int32_t asked, std::int32_t force) -> std::int32_t {
        const openrac::Memory m = memory();
        const std::uint32_t hero = state().disc.hero;
        if (mb::already_there(asked, m.read<std::int32_t>(hero + mb::kHeroState))) {
            return 0;
        }
        // Made first, so it sees the flag as the game set it, and gone last.
        const mb::BootsKeptOn<openrac::Memory> boots(
            m, hero, mb::magnet_flag_as_set(m.read<std::int16_t>(hero + mb::kMagnetFlag), state().items_flag));
        const Hidden hidden(m, hero);
        return original(mb::plain_ground_state(asked), force);
    });

    // Its gravity pulls against the ground normal, which the probe clears when it finds nothing
    // (off an edge, high in a jump): the surface's, remembered, stands in, and the probe's line
    // (gravity_dir, which that clearing turned to the world's down) is put back along it, so the
    // next probe looks for the surface where the gravity pulls him.
    mod.hook<rac1::Hero_ResolveGravityMode>([](auto original) -> std::int32_t {
        const std::int32_t mode = original();
        if (mode != 0 || !state().hold.active()) {
            return mode;
        }
        if (!state().hold.found()) {
            const openrac::Memory m = memory();
            const std::uint32_t hero = state().disc.hero;
            const mb::Vec3& n = state().hold.normal();
            m.write(hero + mb::kGroundNormal, n.x);
            m.write(hero + mb::kGroundNormal + 4, n.y);
            m.write(hero + mb::kGroundNormal + 8, n.z);
            m.write(hero + mb::kGravityDir, -n.x);
            m.write(hero + mb::kGravityDir + 4, -n.y);
            m.write(hero + mb::kGravityDir + 8, -n.z);
        }
        return 1;
    });

    // The weapons' updates run in it, and some change his state there: the first-person look
    // (state 0x1) becomes LOOK_RELEASE_WAIT (0x1E) the tick it starts with a gun in hand. Those
    // state changes are told the flag as it was (items_flag), or the Magneboots would come off.
    mod.hook<rac1::Hero_UpdateEquippedItems>([](auto original) {
        State& s = state();
        const Hidden hidden(memory(), s.disc.hero);
        s.items_flag = hidden.saved();
        original();
        s.items_flag = 0;
    });

    // His rotation once his movement has turned him, before the tilt (stand_on_wing puts it back), and
    // the stop made dead (stop_dead).
    try {
        mod.hook<Hero_UpdateMovement>([](auto original) {
            original();
            State& s = state();
            const openrac::Memory m = memory();
            stop_dead(m, s.disc.hero);
            read_vec4(m, s.disc.hero + mb::kRotation, s.before.turned_rot);
            read_vec4(m, s.disc.hero + mb::kRotationSpring, s.before.turned_spring);
            s.before.turned = true;
        });
    } catch (const openrac::Error&) {
        mod.warn("no rac1.player.update_movement hook point: on a wing his rotation is put back as the tick began");
    }

    // Set by the run's movement (hero_update_movement, every level's copy of it) before the run
    // clips it, adds gravity and his collision moves him by it, all in the same tick.
    mod.hook<rac1::Hero_SetPlanarVelocity>([](auto original, float angle) {
        original(angle);
        run_as_the_magnet_walk();
        assist_at_edges();
    });

    const auto read_settings = [] {
        State& s = state();
        s.edge_assist = s.mod->setting<bool>("edge_assist");
        s.hard_stop = s.mod->setting<bool>("hard_stop");
        s.wide_tracks = s.mod->setting<bool>("wide_tracks") && s.mod->has_collision();
        s.width = std::fmin(std::fmax(static_cast<float>(s.mod->setting<double>("wing_width")), 0.0f), 2.5f);
        s.tracks.set_width(s.width);
        if (!s.wide_tracks) {
            s.tracks.clear();
        }
    };
    read_settings();
    if (mod.has_settings_set()) {
        mod.on_settings(read_settings);
    }

    mod.info(std::string("Gravity Boots in place of the Magneboots") +
             (state().edge_assist ? ", with the edge assist" : "") + (state().wide_tracks ? ", wider tracks" : ""));
}

}  // namespace

OPENRAC_MOD_CPP("gc-magneboots", "1.1.0", load)

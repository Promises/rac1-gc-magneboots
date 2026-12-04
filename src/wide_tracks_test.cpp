// SPDX-License-Identifier: MIT
//
// The wider tracks (wide_tracks.hpp) on made-up faces standing in for the level's collision.
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

#include "wide_tracks.hpp"

namespace {

using namespace magneboots;

int failures = 0;

void check(bool ok, const char* what) {
    if (!ok) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

bool near(float a, float b, float within = 1e-3f) { return std::fabs(a - b) <= within; }

Face face(const Vec3& a, const Vec3& b, const Vec3& c, std::uint32_t type, std::int32_t moby = -1) {
    Vec3 n = cross(b - a, c - a);
    n = n * (1.0f / n.length());
    return {a, b, c, n, type, moby};
}

// A quad a b c d (counter-clockwise seen from the solid side) as two faces.
void quad(std::vector<Face>& out, const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d, std::uint32_t type,
          std::int32_t moby = -1) {
    out.push_back(face(a, b, c, type, moby));
    out.push_back(face(a, c, d, type, moby));
}

constexpr std::uint32_t kMagnetic = 2;
constexpr std::uint32_t kPlain = 0x1f;

// A floor track 1.5 wide (x from 0 to 1.5) along y from 0 to 10, at z = 0, over nothing.
std::vector<Face> floor_track() {
    std::vector<Face> f;
    quad(f, {0, 0, 0}, {1.5f, 0, 0}, {1.5f, 10, 0}, {0, 10, 0}, kMagnetic);
    return f;
}

// The wings' reach past the strip: the most of |x| outside it, on each side.
void reach(const std::vector<Wing>& wings, float& left, float& right) {
    left = right = 0.0f;
    for (const Wing& w : wings) {
        for (const Vec3& p : {w.a, w.b, w.c}) {
            left = std::max(left, -p.x);
            right = std::max(right, p.x - 1.5f);
        }
    }
}

void a_strip_gets_a_wing_each_side() {
    const auto wings = make_wings(floor_track(), {0.75f, 5, 0}, 100.0f);
    float left, right;
    reach(wings, left, right);
    check(near(left, kWingWidth) && near(right, kWingWidth), "kWingWidth past each side");
    bool flat = true, up = true;
    for (const Wing& w : wings) {
        flat = flat && near(w.a.z, 0) && near(w.b.z, 0) && near(w.c.z, 0);
        up = up && w.n.z > 0.99f;
    }
    check(flat, "in the strip's plane");
    check(up, "solid on the strip's side");
}

void the_wings_are_magnetic_ground_from_above_only() {
    const auto wings = make_wings(floor_track(), {0.75f, 5, 0}, 100.0f);
    const LineHit h = wing_hit(wings, {-0.5f, 5, 0.5f}, {-0.5f, 5, -1});
    check(h.hit && h.surface == kMagneticGround, "beside the strip: magnetic ground");
    check(near(h.point.z, 0) && h.normal.z > 0.99f, "on the strip's plane, its normal");
    check(!wing_hit(wings, {-0.5f, 5, -1}, {-0.5f, 5, 0.5f}).hit, "from below: nothing");
    check(!wing_hit(wings, {-1.5f, 5, 0.5f}, {-1.5f, 5, -1}).hit, "past the wing: nothing");
}

void a_seam_between_pieces_gets_no_wing() {
    // Two pieces end to end at y = 5, 0.02 apart (Drek's Fleet's meet 0.03 to 0.05 apart).
    std::vector<Face> f;
    quad(f, {0, 0, 0}, {1.5f, 0, 0}, {1.5f, 5, 0}, {0, 5, 0}, kMagnetic);
    quad(f, {0, 5.02f, 0}, {1.5f, 5.02f, 0}, {1.5f, 10, 0}, {0, 10, 0}, kMagnetic);
    const auto wings = make_wings(f, {0.75f, 5, 0}, 100.0f);
    bool across = false;
    for (const Wing& w : wings) {
        // A wing out of the seam would reach into the other piece, between x 0.3 and 1.2.
        for (const Vec3& p : {w.a, w.b, w.c}) {
            across = across || (p.x > 0.3f && p.x < 1.2f && p.y > 4.9f && p.y < 5.2f && !near(p.y, 5) && !near(p.y, 5.02f));
        }
    }
    check(!across, "no wing across a seam");
    float left, right;
    reach(wings, left, right);
    check(near(left, kWingWidth) && near(right, kWingWidth), "the pieces' sides still get wings");
}

void ground_going_on_gets_no_wing() {
    // Plain floor on from the strip's left side, level with it.
    std::vector<Face> f = floor_track();
    quad(f, {-5, 0, 0}, {0, 0, 0}, {0, 10, 0}, {-5, 10, 0}, kPlain);
    float left, right;
    reach(make_wings(f, {0.75f, 5, 0}, 100.0f), left, right);
    check(near(left, 0), "no wing over floor that goes on from the edge");
    check(near(right, kWingWidth), "the other side still gets one");
}

void a_wall_cuts_a_wing_short() {
    // A wall facing -x at x = 2.0, 0.5 past the strip's right side, longer than the strip.
    std::vector<Face> f = floor_track();
    quad(f, {2.0f, -5, -2}, {2.0f, -5, 2}, {2.0f, 15, 2}, {2.0f, 15, -2}, kPlain);
    float left, right;
    reach(make_wings(f, {0.75f, 5, 0}, 100.0f), left, right);
    check(right < 0.5f && right > 0.3f, "cut short before the wall");
    check(near(left, kWingWidth), "the open side whole");
}

void a_wall_strip_gets_wings_in_its_plane() {
    // A strip up a wall facing -y: x from 0 to 10, z from 0 to 1.5, at y = 0 (Batalia's beam side).
    std::vector<Face> f;
    quad(f, {0, 0, 0}, {10, 0, 0}, {10, 0, 1.5f}, {0, 0, 1.5f}, kMagnetic);
    const auto wings = make_wings(f, {5, 0, 0.75f}, 100.0f);
    float lo = 0, hi = 0;
    bool in_plane = true;
    for (const Wing& w : wings) {
        for (const Vec3& p : {w.a, w.b, w.c}) {
            lo = std::min(lo, p.z);
            hi = std::max(hi, p.z - 1.5f);
            in_plane = in_plane && near(p.y, 0);
        }
        in_plane = in_plane && w.n.y < -0.99f;
    }
    check(in_plane, "a wall strip's wings in the wall's plane, facing out");
    check(near(-lo, kWingWidth) && near(hi, kWingWidth), "below and above it");
}

void a_moving_platform_keeps_its_size() {
    std::vector<Face> f;
    quad(f, {0, 0, 0}, {1.5f, 0, 0}, {1.5f, 10, 0}, {0, 10, 0}, kMagnetic, 7);
    check(make_wings(f, {0.75f, 5, 0}, 100.0f).empty(), "a moby's magnetic faces get no wings");
}

void only_faces_near_him_get_wings() {
    // Two strips 30 apart; kept within 9 of the first.
    std::vector<Face> f = floor_track();
    quad(f, {30, 0, 0}, {31.5f, 0, 0}, {31.5f, 10, 0}, {30, 10, 0}, kMagnetic);
    bool far = false;
    for (const Wing& w : make_wings(f, {0.75f, 5, 0}, kKeepRadius)) {
        far = far || w.a.x > 20;
    }
    check(!far, "the far strip's wings are left for later");
}

void they_are_made_again_only_after_he_moves() {
    WideTracks tracks;
    int reads = 0;
    const auto read = [&](const Vec3&, const Vec3&) {
        ++reads;
        return floor_track();
    };
    tracks.update({0.75f, 2, 0}, read);
    tracks.update({0.75f, 4, 0}, read);
    check(reads == 1 && !tracks.wings().empty(), "made once, kept for a short way");
    tracks.update({0.75f, 2 + kRebuildDistance + 0.1f, 0}, read);
    check(reads == 2, "made again past kRebuildDistance");
    tracks.clear();
    check(tracks.wings().empty(), "cleared");
}

void the_nearer_hit_wins() {
    const LineHit game{true, 0x1f, {0, 0, 1}, {0, 0, -0.5f}};
    const LineHit wing{true, kMagneticGround, {0, 0, 1}, {0, 0, 0}};
    const Vec3 from{0, 0, 1};
    check(nearer(game, wing, from).surface == kMagneticGround, "the wing, nearer");
    check(nearer(game, LineHit{}, from).surface == 0x1f, "no wing: the game's");
    check(nearer(LineHit{}, wing, from).surface == kMagneticGround, "nothing of the game's: the wing");
}

void he_stands_on_a_wing_past_the_strip() {
    const auto wings = make_wings(floor_track(), {0.75f, 5, 0}, 100.0f);
    const Vec3 up{0, 0, 1};
    // Run off the left side: his move (with gravity's sink) took him to 0.5 past it, 0.015 down.
    const OnWing w = stand_on_wing(wings, {-0.5f, 5, -0.015f}, up, -0.015f, false);
    check(w.on, "past the strip, over its wing: on it");
    check(near(w.pos.x, -0.5f) && near(w.pos.y, 5) && near(w.pos.z, 0), "put on the wing's plane, where he got to");
    check(w.n.z > 0.99f, "the wing's normal");
}

void not_when_the_strip_or_a_jump_or_nothing() {
    const auto wings = make_wings(floor_track(), {0.75f, 5, 0}, 100.0f);
    const Vec3 up{0, 0, 1};
    check(!stand_on_wing(wings, {0.75f, 5, -0.015f}, up, -0.015f, false).on, "over the strip itself: no wing there");
    check(!stand_on_wing(wings, {-0.5f, 5, -0.015f}, up, -0.015f, true).on, "the probe found real ground near: the game's");
    check(!stand_on_wing(wings, {-0.5f, 5, 0.1f}, up, 0.2f, false).on, "moving up off it (a jump): left alone");
    check(!stand_on_wing(wings, {-0.5f, 5, 0.3f}, up, -0.05f, false).on, "coming down, still above it: not yet");
    check(stand_on_wing(wings, {-0.5f, 5, -0.2f}, up, -0.25f, false).on, "coming down through it: landed");
    check(!stand_on_wing(wings, {-1.5f, 5, -0.015f}, up, -0.015f, false).on, "past the wing: nothing, he falls");
    check(!stand_on_wing(wings, {-0.5f, 5, -0.015f}, {1, 0, 0}, -0.015f, false).on, "held to a wall: not a floor's wing");
}

void stepping_off_where_the_track_bends() {
    // Batalia, where the wall strip comes down a curl onto a floor strip (by (273, 281, 37.1) in the
    // game): the hold's normal still leans with the curl, 45 degrees off the floor's, the tick he
    // steps off the floor strip's edge, and the move along the curl's plane left him a little over
    // the floor's.
    const auto wings = make_wings(floor_track(), {0.75f, 5, 0}, 100.0f);
    const Vec3 leaning{0.7071f, 0, 0.7071f};
    const OnWing w = stand_on_wing(wings, {-0.5f, 5, 0.1f}, leaning, -0.01f, false, true);
    check(w.on, "stepping off with the hold's normal leaning: on the wing");
    check(near(w.pos.z, 0) && w.n.z > 0.99f, "on the wing's own plane, its own normal");
    check(!stand_on_wing(wings, {-0.5f, 5, 0.1f}, leaning, -0.01f, false, false).on,
          "in the air 0.1 over it: not yet (a landing waits for the plane)");
    check(!stand_on_wing(wings, {-0.5f, 5, 0.5f}, {0, 0, 1}, -0.01f, false, true).on, "0.5 over it: no");
}

void faces_read_once_per_cell_still_get_wings() {
    // collision_triangles gives a face once for every 4-unit cell it touches: the strip's faces span
    // three cells along y (and in another corner order, as another cell may keep them).
    std::vector<Face> f;
    for (const Face& t : floor_track()) {
        f.push_back(t);
        f.push_back(t);
        f.push_back(face(t.b, t.c, t.a, t.type));
    }
    float left, right;
    reach(make_wings(f, {0.75f, 5, 0}, 100.0f), left, right);
    check(near(left, kWingWidth) && near(right, kWingWidth), "a face read once per cell: still its wings");
    check(make_wings(f, {0.75f, 5, 0}, 100.0f).size() == make_wings(floor_track(), {0.75f, 5, 0}, 100.0f).size(),
          "and no more of them");
}

void the_games_faces_are_turned_the_right_way() {
    // A floor strip as collision_triangles gives it (Batalia's at z 37.14 in the game): corners in
    // the game's order, clockwise seen from above, and (b - a) x (c - a) pointing down into it.
    std::vector<Face> f;
    const float corners1[3][3] = {{0, 0, 0}, {0, 10, 0}, {1.5f, 10, 0}};
    const float corners2[3][3] = {{0, 0, 0}, {1.5f, 10, 0}, {1.5f, 0, 0}};
    const float down[3] = {0, 0, -1};
    f.push_back(face_from_game(corners1, down, kMagnetic, -1));
    f.push_back(face_from_game(corners2, down, kMagnetic, -1));
    check(f[0].n.z > 0.99f && cross(f[0].b - f[0].a, f[0].c - f[0].a).z > 0.0f, "the floor faces up, wound to match");
    const auto wings = make_wings(f, {0.75f, 5, 0}, 100.0f);
    float left, right;
    reach(wings, left, right);
    check(near(left, kWingWidth) && near(right, kWingWidth), "its wings");
    const OnWing w = stand_on_wing(wings, {-0.5f, 5, 0.0f}, {0, 0, 0.99f}, -0.015f, false, true);
    check(w.on && w.n.z > 0.99f, "running off it: on a wing facing up");
}

void the_width_can_be_set() {
    WideTracks tracks;
    int reads = 0;
    const auto read = [&](const Vec3&, const Vec3&) {
        ++reads;
        return floor_track();
    };
    tracks.update({0.75f, 2, 0}, read);
    tracks.set_width(0.5f);
    check(tracks.wings().empty() && tracks.width() == 0.5f, "a new width: the wings made again");
    tracks.update({0.75f, 2, 0}, read);
    float left, right;
    reach(tracks.wings(), left, right);
    check(reads == 2 && near(left, 0.5f) && near(right, 0.5f), "0.5 past each side");
}

}  // namespace

int main() {
    a_strip_gets_a_wing_each_side();
    the_wings_are_magnetic_ground_from_above_only();
    a_seam_between_pieces_gets_no_wing();
    ground_going_on_gets_no_wing();
    a_wall_cuts_a_wing_short();
    a_wall_strip_gets_wings_in_its_plane();
    a_moving_platform_keeps_its_size();
    only_faces_near_him_get_wings();
    they_are_made_again_only_after_he_moves();
    the_nearer_hit_wins();
    he_stands_on_a_wing_past_the_strip();
    not_when_the_strip_or_a_jump_or_nothing();
    stepping_off_where_the_track_bends();
    faces_read_once_per_cell_still_get_wings();
    the_games_faces_are_turned_the_right_way();
    the_width_can_be_set();
    if (failures == 0) {
        std::printf("wide_tracks: all passed\n");
    }
    return failures == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}

// SPDX-License-Identifier: MIT
//
// Wider magnetic tracks: Going Commando's are about twice as wide as Ratchet & Clank's (by their
// collision, the median strip is 3.7 wide there and 1.8 here; Batalia's beam strip is 1.5). The
// level's collision cannot be changed from a mod, so the mod keeps strips of its own beside the
// game's: past each free edge of a magnetic face (no face of any kind goes on from it), a wing
// kWingWidth wide in the face's plane, magnetic. The game's collision never sees them; the mod
// stands him on them (mod.cpp) and its edge assist and hold count them as the surface.
//
// The wings are made from the collision around him (openrac::Mod::collision_triangles in the game,
// made-up faces in the tests), the level's own faces only (a moving platform keeps its size), and
// made again when he has gone kRebuildDistance from where they were made. Only the faces well inside
// the box read (kKeepRadius of its kQueryRadius) get wings: an edge near the box's side may go on
// into a face outside it.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <set>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "edge_assist.hpp"
#include "gravity_boots.hpp"
#include "layout.hpp"

namespace magneboots {

// How far past each free edge the track goes on: 1.5 + 2 x 1.1 = 3.7, Going Commando's median.
constexpr float kWingWidth = 1.1f;
// A free edge: nothing within kFreeGap of a point kFreeProbe past its middle, in the face's plane.
constexpr float kFreeProbe = 0.10f;
constexpr float kFreeGap = 0.04f;
// A wing is cut short this far before anything a ray along it (kWingLift off the face) meets.
constexpr float kWingLift = 0.05f;
constexpr float kWingClearance = 0.05f;
// At a sharp corner of the outline, a wing's corner goes at most this many times kWingWidth out.
constexpr float kMaxMiter = 2.0f;
// The box read around him, the part of it whose faces get wings, and how far he goes before the
// wings are made again: kQueryRadius - kKeepRadius covers the free-edge probe, and kKeepRadius -
// kRebuildDistance covers the widest wing (kMaxMiter * kWingWidth) and the look ahead.
constexpr float kQueryRadius = 12.0f;
constexpr float kKeepRadius = 9.0f;
constexpr float kRebuildDistance = 4.0f;
// The most collision triangles read from the box.
constexpr int kMaxTriangles = 8192;

// One collision triangle as the game has it: corners, unit normal (solid side), type byte, and
// whether it is the level's (moby < 0) or a moby's.
struct Face {
    Vec3 a, b, c, n;
    std::uint32_t type = 0;
    std::int32_t moby = -1;
};

// A triangle as openrac::Mod::collision_triangles gives it: its corners in the order the game's data
// has them and the normal (b - a) x (c - a). The game winds its faces the other way (its own normal,
// the solid side's, is (c - a) x (b - a): extractor/collision.py, decode), so that normal points into
// the surface: a floor's points down. The Face has two corners swapped and the game's normal.
inline Face face_from_game(const float corners[3][3], const float normal[3], std::uint32_t type, std::int32_t moby) {
    return {{corners[0][0], corners[0][1], corners[0][2]},
            {corners[2][0], corners[2][1], corners[2][2]},
            {corners[1][0], corners[1][1], corners[1][2]},
            {-normal[0], -normal[1], -normal[2]},
            type,
            moby};
}

inline bool is_magnetic(std::uint32_t type) { return (type & 0x1fu) == static_cast<std::uint32_t>(kMagneticGround); }

namespace wide_detail {

inline Vec3 unit(const Vec3& v) {
    const float l = v.length();
    return l > 1e-9f ? v * (1.0f / l) : Vec3{};
}

inline float segment_distance(const Vec3& p, const Vec3& a, const Vec3& b) {
    const Vec3 ab = b - a;
    const float len2 = dot(ab, ab);
    const float t = len2 > 0.0f ? std::clamp(dot(p - a, ab) / len2, 0.0f, 1.0f) : 0.0f;
    return (p - (a + ab * t)).length();
}

// From p to the triangle.
inline float triangle_distance(const Vec3& p, const Face& f) {
    const float d = dot(p - f.a, f.n);
    const Vec3 q = p - f.n * d;
    const auto inside = [&](const Vec3& x, const Vec3& y) { return dot(cross(y - x, q - x), f.n) >= -1e-6f; };
    if (inside(f.a, f.b) && inside(f.b, f.c) && inside(f.c, f.a)) {
        return std::fabs(d);
    }
    return std::min({segment_distance(p, f.a, f.b), segment_distance(p, f.b, f.c), segment_distance(p, f.c, f.a)});
}

// Where the segment from->to meets the triangle (either side), as a fraction of it; negative: not.
inline float segment_hit(const Vec3& from, const Vec3& to, const Vec3& a, const Vec3& b, const Vec3& c) {
    const Vec3 d = to - from, e1 = b - a, e2 = c - a, p = cross(d, e2);
    const float det = dot(e1, p);
    if (std::fabs(det) < 1e-12f) {
        return -1.0f;
    }
    const float inv = 1.0f / det;
    const Vec3 s = from - a;
    const float u = dot(s, p) * inv;
    if (u < 0.0f || u > 1.0f) {
        return -1.0f;
    }
    const Vec3 q = cross(s, e1);
    const float v = dot(d, q) * inv;
    if (v < 0.0f || u + v > 1.0f) {
        return -1.0f;
    }
    const float t = dot(e2, q) * inv;
    return t >= 0.0f && t <= 1.0f ? t : -1.0f;
}

// A point on the game's collision grid (1/64 unit), for telling shared corners apart.
using Key = std::tuple<std::int32_t, std::int32_t, std::int32_t>;
inline Key key_of(const Vec3& v) {
    return {static_cast<std::int32_t>(std::lround(v.x * 64.0f)), static_cast<std::int32_t>(std::lround(v.y * 64.0f)),
            static_cast<std::int32_t>(std::lround(v.z * 64.0f))};
}

// The faces by 2-unit cell, for the free-edge and clipping tests.
class Grid {
public:
    explicit Grid(const std::vector<Face>& faces) : m_faces(faces) {
        for (std::size_t i = 0; i < faces.size(); ++i) {
            const Face& f = faces[i];
            const Vec3 lo{std::min({f.a.x, f.b.x, f.c.x}), std::min({f.a.y, f.b.y, f.c.y}), std::min({f.a.z, f.b.z, f.c.z})};
            const Vec3 hi{std::max({f.a.x, f.b.x, f.c.x}), std::max({f.a.y, f.b.y, f.c.y}), std::max({f.a.z, f.b.z, f.c.z})};
            each_cell(lo, hi, [&](std::int64_t k) { m_cells[k].push_back(static_cast<int>(i)); });
        }
    }

    // The faces whose cells meet the box around a and b.
    template <class Fn>
    void near(const Vec3& a, const Vec3& b, Fn&& fn) const {
        m_seen.assign(m_faces.size(), false);
        const Vec3 lo{std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)};
        const Vec3 hi{std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
        each_cell(lo, hi, [&](std::int64_t k) {
            const auto it = m_cells.find(k);
            if (it == m_cells.end()) {
                return;
            }
            for (const int i : it->second) {
                if (!m_seen[i]) {
                    m_seen[i] = true;
                    fn(i);
                }
            }
        });
    }

private:
    static constexpr float kCell = 2.0f;
    static std::int64_t cell_key(int x, int y, int z) {
        return (static_cast<std::int64_t>(x & 0x1fffff) << 42) | (static_cast<std::int64_t>(y & 0x1fffff) << 21) |
               static_cast<std::int64_t>(z & 0x1fffff);
    }
    template <class Fn>
    static void each_cell(const Vec3& lo, const Vec3& hi, Fn&& fn) {
        const int x0 = static_cast<int>(std::floor(lo.x / kCell)), x1 = static_cast<int>(std::floor(hi.x / kCell));
        const int y0 = static_cast<int>(std::floor(lo.y / kCell)), y1 = static_cast<int>(std::floor(hi.y / kCell));
        const int z0 = static_cast<int>(std::floor(lo.z / kCell)), z1 = static_cast<int>(std::floor(hi.z / kCell));
        for (int x = x0; x <= x1; ++x) {
            for (int y = y0; y <= y1; ++y) {
                for (int z = z0; z <= z1; ++z) {
                    fn(cell_key(x, y, z));
                }
            }
        }
    }

    const std::vector<Face>& m_faces;
    std::unordered_map<std::int64_t, std::vector<int>> m_cells;
    mutable std::vector<bool> m_seen;
};

}  // namespace wide_detail

// A triangle of the mod's own magnetic ground, solid on the side `n` points to.
struct Wing {
    Vec3 a, b, c, n;
};

// The wings of the magnetic faces among `faces` (the level's), each `width` wide, of the faces whose
// middle is within `keep` of `centre` (the edges of the others still shape their corners).
inline std::vector<Wing> make_wings(const std::vector<Face>& faces, const Vec3& centre, float keep, float width = kWingWidth) {
    using namespace wide_detail;
    // The level's faces, each once: the game keeps its collision in 4-unit cells, a face in every
    // cell it touches, and collision_triangles reads it cell by cell, so a face that spans several
    // cells comes once for each (106 of Batalia's 154 magnetic faces do). Counted twice, every edge
    // of such a face would look shared with another face, and none of them free.
    std::vector<Face> level;
    level.reserve(faces.size());
    std::set<std::tuple<Key, Key, Key, std::uint32_t>> seen;
    for (const Face& f : faces) {
        if (f.moby >= 0) {
            continue;
        }
        Key k[3] = {key_of(f.a), key_of(f.b), key_of(f.c)};
        std::sort(k, k + 3);
        if (seen.insert({k[0], k[1], k[2], f.type}).second) {
            level.push_back(f);
        }
    }
    const Grid grid(level);
    // Each magnetic face's edges, by their corners: an edge two faces share is not free.
    std::map<std::pair<Key, Key>, std::vector<std::pair<int, int>>> edges;
    for (std::size_t i = 0; i < level.size(); ++i) {
        const Face& f = level[i];
        if (!is_magnetic(f.type)) {
            continue;
        }
        const Vec3 v[3] = {f.a, f.b, f.c};
        for (int e = 0; e < 3; ++e) {
            Key p = key_of(v[e]), q = key_of(v[(e + 1) % 3]);
            if (q < p) {
                std::swap(p, q);
            }
            edges[{p, q}].push_back({static_cast<int>(i), e});
        }
    }
    // Every free edge in the box shapes the corners; only those of faces within `keep` get wings.
    struct Free {
        int face;
        Vec3 a, b, out;
    };
    std::vector<Free> free;
    for (const auto& [corners, uses] : edges) {
        if (uses.size() != 1) {
            continue;
        }
        const auto [i, e] = uses.front();
        const Face& f = level[i];
        const Vec3 v[3] = {f.a, f.b, f.c};
        const Vec3 a = v[e], b = v[(e + 1) % 3], other = v[(e + 2) % 3];
        Vec3 out = unit(cross(b - a, f.n));
        if (dot(out, other - a) > 0.0f) {
            out = out * -1.0f;
        }
        const Vec3 probe = (a + b) * 0.5f + out * kFreeProbe;
        bool goes_on = false;
        grid.near(probe, probe, [&](int j) {
            goes_on = goes_on || (j != i && triangle_distance(probe, level[j]) < kFreeGap);
        });
        if (!goes_on) {
            free.push_back({i, a, b, out});
        }
    }
    // A corner of the outline goes out along the mean of its free edges' outward directions, far
    // enough that the wings keep their width along both (capped at kMaxMiter).
    std::map<Key, std::vector<Vec3>> at;
    for (const Free& e : free) {
        at[key_of(e.a)].push_back(e.out);
        at[key_of(e.b)].push_back(e.out);
    }
    std::map<Key, Vec3> miter;
    for (const auto& [k, outs] : at) {
        Vec3 sum{};
        for (const Vec3& o : outs) {
            sum = sum + o;
        }
        const Vec3 m = unit(sum);
        float least = 1.0f;
        for (const Vec3& o : outs) {
            least = std::min(least, dot(m, o));
        }
        miter[k] = m * (1.0f / std::max(least, 1.0f / kMaxMiter));
    }
    std::vector<Wing> wings;
    for (const Free& e : free) {
        const Face& f = level[e.face];
        if (((f.a + f.b + f.c) * (1.0f / 3.0f) - centre).length() > keep) {
            continue;
        }
        Vec3 ends[2];
        const Vec3 starts[2] = {e.a, e.b};
        for (int s = 0; s < 2; ++s) {
            const Vec3 off = miter[key_of(starts[s])] * width;
            const Vec3 from = starts[s] + f.n * kWingLift, to = starts[s] + off + f.n * kWingLift;
            float first = 1.0f;
            grid.near(from, to, [&](int j) {
                if (j == e.face) {
                    return;
                }
                const Face& g = level[j];
                const float t = segment_hit(from, to, g.a, g.b, g.c);
                if (t > 1e-4f) {
                    first = std::min(first, t);
                }
            });
            if (first < 1.0f) {
                first = std::max(0.0f, first - kWingClearance / std::max(off.length(), 1e-6f));
            }
            ends[s] = starts[s] + off * first;
        }
        if ((ends[0] - e.a).length() < 0.05f && (ends[1] - e.b).length() < 0.05f) {
            continue;
        }
        for (const auto& [p, q, r] : {std::tuple{e.a, e.b, ends[1]}, std::tuple{e.a, ends[1], ends[0]}}) {
            const Vec3 nn = cross(q - p, r - p);
            if (nn.length() < 1e-4f) {
                continue;
            }
            // Solid on the side the face is.
            wings.push_back(dot(nn, f.n) >= 0.0f ? Wing{p, q, r, unit(nn)} : Wing{p, r, q, unit(nn) * -1.0f});
        }
    }
    return wings;
}

// Where the segment from->to first meets a wing from its solid side: a LineHit with the magnetic
// surface (the edge assist's rays and the ground under him).
inline LineHit wing_hit(const std::vector<Wing>& wings, const Vec3& from, const Vec3& to) {
    LineHit best;
    float best_t = 2.0f;
    const Vec3 d = to - from;
    for (const Wing& w : wings) {
        if (dot(d, w.n) >= 0.0f) {
            continue;  // from behind: the inside of the wing's track, nothing to stand on
        }
        const float t = wide_detail::segment_hit(from, to, w.a, w.b, w.c);
        if (t >= 0.0f && t < best_t) {
            best_t = t;
            best = {true, kMagneticGround, w.n, from + d * t};
        }
    }
    return best;
}

// The nearer of what the game's collision and the wings meet on a line.
inline LineHit nearer(const LineHit& game, const LineHit& wing, const Vec3& from) {
    if (!wing.hit) {
        return game;
    }
    if (!game.hit) {
        return wing;
    }
    return (wing.point - from).length() < (game.point - from).length() ? wing : game;
}

// Standing on a wing. The game's ground probe (one ray along his gravity, after his move) never
// finds one, so after it the mod puts him on it as the probe would have: where his move took him,
// on the wing's plane, ground found there (mod.cpp, stand_on_wing). Only when the real surface is
// not right there (the game's own wins at a seam), and not moving up off the surface (a jump leaves
// as from the real track; coming down, it lands him as the probe would).
//
// The wing is looked for along its own normal, not along the surface's he was held to: stepping off
// a strip where the track bends (off a floor strip that has just come down a curl), the hold's normal
// still leans with the curl, and a line along it passes beside the wing. He is on a wing when where
// his move took him, put on the wing's plane, falls inside it (within kWingInside: the seams between neighbouring wings, and
// where a wing was cut short beside one that was not), and is at most
// kWingBelow behind the plane (sunk into it, or come down through it this tick) and in front of it by
// at most kWingAbove, or kStepOffAbove when he was on the ground the tick before (a step off the edge:
// the move is along the surface he left, which may lean away from the wing's plane).
constexpr float kWingAbove = 0.02f;
constexpr float kStepOffAbove = 0.35f;
constexpr float kWingBelow = 0.5f;
constexpr float kWingInside = 0.15f;
// Real ground the probe found this near, facing within 60 degrees of the surface he is held to: the
// game's, not a wing (mod.cpp, stand_on_wing).
constexpr float kRealGroundNear = 0.3f;
constexpr float kRealFacing = 0.5f;
// Moving off the surface faster than this (units a tick): a jump, left alone.
constexpr float kLeaveSpeed = 0.01f;
// A wing facing more than 60 degrees away from the surface he is held to is not his.
constexpr float kWingFacing = 0.5f;

struct OnWing {
    bool on = false;
    // Where he stands, and the wing's normal.
    Vec3 pos{};
    Vec3 n{};
    // Why he is or is not on one (for diagnostics), and the nearest wing looked at: how far in front of
    // its plane he was (negative: behind it) and how far outside it, on the plane.
    const char* why = "";
    float offset = 0.0f;
    float outside = -1.0f;
};

namespace wide_detail {

// How far p (on the triangle's plane) is outside triangle a b c (unit normal n): 0 inside.
inline float outside_by(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& n) {
    const bool in = dot(cross(b - a, p - a), n) >= 0.0f && dot(cross(c - b, p - b), n) >= 0.0f &&
                    dot(cross(a - c, p - c), n) >= 0.0f;
    if (in) {
        return 0.0f;
    }
    return std::min({segment_distance(p, a, b), segment_distance(p, b, c), segment_distance(p, c, a)});
}

}  // namespace wide_detail

// Whether he stands on one of `wings` this tick: his move took him to `to`, held to a surface with
// unit normal `up`, moving `away` along it, on the ground the tick before or not (`was_grounded`);
// `real_near`: the probe found ground within kRealGroundNear.
inline OnWing stand_on_wing(const std::vector<Wing>& wings, const Vec3& to, const Vec3& up, float away,
                            bool real_near, bool was_grounded = false) {
    OnWing best;
    if (wings.empty()) {
        best.why = "no wings here";
        return best;
    }
    if (real_near) {
        best.why = "real ground under him";
        return best;
    }
    if (away > kLeaveSpeed) {
        best.why = "moving off the surface";
        return best;
    }
    const float above = was_grounded ? kStepOffAbove : kWingAbove;
    best.why = "no wing under him";
    float best_rank = 1e9f;
    for (const Wing& w : wings) {
        if (dot(w.n, up) < kWingFacing) {
            continue;
        }
        const float offset = dot(to - w.a, w.n);
        const Vec3 on_plane = to - w.n * offset;
        const float outside = wide_detail::outside_by(on_plane, w.a, w.b, w.c, w.n);
        const bool fits = outside <= kWingInside && offset >= -kWingBelow && offset <= above;
        // The nearest that fits wins; else the nearest one (for the diagnostics).
        const float rank = (fits ? 0.0f : 1000.0f) + std::fabs(offset) + outside;
        if (rank < best_rank) {
            best_rank = rank;
            best.offset = offset;
            best.outside = outside;
            if (fits) {
                best.on = true;
                best.pos = on_plane;
                best.n = w.n;
                best.why = "on a wing";
            } else {
                best.on = false;
                best.why = "no wing under him";
            }
        }
    }
    return best;
}

// The wings around him, made again as he goes. `Read` is a callable (lo, hi) -> std::vector<Face>
// (the collision in the box).
class WideTracks {
public:
    template <class Read>
    void update(const Vec3& at, Read&& read) {
        if (m_made && (at - m_centre).length() < kRebuildDistance) {
            return;
        }
        const Vec3 r{kQueryRadius, kQueryRadius, kQueryRadius};
        m_wings = make_wings(read(at - r, at + r), at, kKeepRadius, m_width);
        m_centre = at;
        m_made = true;
    }

    void clear() {
        m_wings.clear();
        m_made = false;
    }

    // How far past each free edge the wings go (kWingWidth unless set): made again at once.
    void set_width(float width) {
        if (width != m_width) {
            m_width = width;
            clear();
        }
    }

    float width() const { return m_width; }

    const std::vector<Wing>& wings() const { return m_wings; }

    LineHit hit(const Vec3& from, const Vec3& to) const { return wing_hit(m_wings, from, to); }

private:
    std::vector<Wing> m_wings;
    Vec3 m_centre{};
    bool m_made = false;
    float m_width = kWingWidth;
};

}  // namespace magneboots

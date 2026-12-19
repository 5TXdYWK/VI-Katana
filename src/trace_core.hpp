// Pure blade-trace helpers shared by vi-katana.asi and the offline tests (no game/VISE deps).
//
// The controller sends trace windows as clip-progress fractions "a:b;c:d" where the progress
// u = clip_time / pose_duration and pose_duration = (frames - 1) / fps (the .vian playback span:
// time 0 is frame 0, time pose_duration is the last frame). Sweep/blade geometry:
//
//   blade local frame (prop model space, metres): grip/origin at 0, blade along +Y, flats +-Z,
//   and the cutting edge on -X (the thin convex side of the blade cross-section; the thick +X
//   side is the spine). The controller supplies per-weapon sample points in that same
//   prop-local frame on the `vi_katana:pose` play event (`trace_samples = "x,y,z;x,y,z;..."`,
//   1..kMaxSamples). kBladeSamples below is the built-in katana fallback (used when an older
//   controller omits `trace_samples`) measured from the cutting-edge polyline of
//   assets/katana/frost_spirit.obj blade mesh rings (material frost_spirit_blade, y
//   0.1706..0.8925): the edge is the minimum-x (thin z) vertex of each ring; it starts at
//   x=-0.0150 just above the guard and curves toward +X with the sori, ending at the tip.
//
//   Between two ticks the prop moves as a rigid body. The plugin samples three prop anchors
//   (origin, +X, +Y) each tick, reconstructs the rigid frame, derives all blade sample world
//   points from that frame, and sweeps each point's previous->current path as `steps` chords
//   along the rotation arc (steps = angle / kArcStepRad, capped at kArcMaxSteps). Separate from
//   the engine line probes, nearby ped capsules are tested analytically against a densified
//   swept edge so thin/graze contacts and fast swings cannot tunnel between samples or chords.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <string>
#include <utility>
#include <vector>

namespace vktrace {

constexpr int kSamples = 9;
constexpr int kMaxSamples = 32;
// Cutting-edge polyline of frost_spirit_blade (thin low-X side; matches the controller profile).
constexpr float kBladeSamples[kSamples][3] = {
    {-0.0150f, 0.2800f, -0.0006f}, // cutting edge (-X side) just above the guard
    {-0.0119f, 0.3600f, -0.0005f},
    {-0.0084f, 0.4400f, -0.0003f},
    {-0.0009f, 0.5400f, 0.0002f},
    {0.0091f, 0.6400f, 0.0005f},
    {0.0215f, 0.7400f, 0.0008f},
    {0.0361f, 0.8230f, 0.0017f},
    {0.0515f, 0.8729f, 0.0020f},
    {0.0704f, 0.8925f, 0.0021f}, // tip
};
constexpr int kMaxEventsPerWindow = 32;
constexpr int kMaxWorldEventsPerWindow = 8;
// Arc sweep subdivision: one chord per ~37 degrees, at most 6 chords per tick (covers
// ~223 deg/tick; tip sagitta stays <= ~4.7 cm at the 6-step cap).
constexpr float kArcStepRad = 0.65f;
constexpr int kArcMaxSteps = 6;
constexpr float kArcWrapAmbiguousRad = 2.6f; // ~149 deg: beyond this the shortest-arc sign may flip

struct alignas(16) Vec3w {
    float x = 0.0f, y = 0.0f, z = 0.0f, w = 0.0f;
};
static_assert(alignof(Vec3w) == 16u && sizeof(Vec3w) == 16u, "shape-test out vectors use vmovaps");

// "a:b;c:d" (fractions clamped to [0,1], b > a required). Returns false when nothing valid parsed.
inline bool parse_windows(const std::string& s, std::vector<std::pair<float, float>>& out)
{
    out.clear();
    size_t pos = 0;
    while (pos < s.size()) {
        const size_t semi = s.find(';', pos);
        const std::string part = s.substr(pos, semi == std::string::npos ? std::string::npos : semi - pos);
        const size_t colon = part.find(':');
        if (colon != std::string::npos) {
            float a = std::strtof(part.substr(0, colon).c_str(), nullptr);
            float b = std::strtof(part.substr(colon + 1).c_str(), nullptr);
            if (std::isfinite(a) && std::isfinite(b)) {
                a = std::fmax(0.0f, std::fmin(1.0f, a));
                b = std::fmax(0.0f, std::fmin(1.0f, b));
                if (b > a)
                    out.emplace_back(a, b);
            }
        }
        if (semi == std::string::npos)
            break;
        pos = semi + 1;
    }
    return !out.empty();
}

inline bool window_active(const std::vector<std::pair<float, float>>& win, float u)
{
    for (const auto& w : win)
        if (u >= w.first && u <= w.second)
            return true;
    return false;
}

// Clip-progress fraction u in [0,1] for the .vian playback span [0, (frames-1)/fps].
inline float clip_progress(float clip_t, uint32_t frames, float fps)
{
    const float dur = frames > 1 ? static_cast<float>(frames - 1) / (fps > 0.0f ? fps : 30.0f) : 0.0f;
    if (!(dur > 0.0f) || !std::isfinite(clip_t))
        return 0.0f;
    return std::fmax(0.0f, std::fmin(1.0f, clip_t / dur));
}

// ---- rigid-motion arc sweep between two ticks ----------------------------------------------------

struct V3f {
    float x = 0.0f, y = 0.0f, z = 0.0f;
};

inline V3f v3f(float x, float y, float z) { return V3f{x, y, z}; }
inline V3f vadd(V3f a, V3f b) { return V3f{a.x + b.x, a.y + b.y, a.z + b.z}; }
inline V3f vsub(V3f a, V3f b) { return V3f{a.x - b.x, a.y - b.y, a.z - b.z}; }
inline V3f vmul(V3f a, float s) { return V3f{a.x * s, a.y * s, a.z * s}; }
inline float vdot(V3f a, V3f b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline V3f vcross(V3f a, V3f b) { return V3f{a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x}; }
inline float vlen(V3f a) { return std::sqrt(vdot(a, a)); }
inline bool vnorm(V3f a, V3f& out)
{
    const float l = vlen(a);
    if (!(l > 1e-6f) || !std::isfinite(l))
        return false;
    out = vmul(a, 1.0f / l);
    return true;
}

// Clip names may contain forward-slash subfolders ("pack/attack_right"); no absolute paths,
// backslashes, "..", empty segments or characters outside [A-Za-z0-9_/-].
inline bool valid_clip_name(const std::string& n)
{
    if (n.empty() || n.size() > 160 || n.front() == '/' || n.back() == '/')
        return false;
    if (n.find("..") != std::string::npos || n.find("//") != std::string::npos)
        return false;
    for (const char c : n) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' ||
                        c == '/';
        if (!ok)
            return false;
    }
    return true;
}

// Parses prop-local blade sample points "x,y,z;x,y,z;..." (metres). Accepts 1..max_count
// finite points; rejects empty, malformed, non-finite or oversized strings.
inline bool parse_samples(const std::string& s, std::vector<V3f>& out, int max_count = kMaxSamples)
{
    out.clear();
    if (max_count <= 0 || s.empty() || s.size() > 4096)
        return false;
    const char* p = s.c_str();
    for (;;) {
        float v[3] = {0.0f, 0.0f, 0.0f};
        for (int k = 0; k < 3; ++k) {
            while (*p == ' ' || *p == '\t')
                ++p;
            char* end = nullptr;
            v[k] = std::strtof(p, &end);
            if (end == p || !std::isfinite(v[k])) {
                out.clear();
                return false;
            }
            p = end;
            while (*p == ' ' || *p == '\t')
                ++p;
            if (k < 2) {
                if (*p != ',') {
                    out.clear();
                    return false;
                }
                ++p;
            }
        }
        if (static_cast<int>(out.size()) >= max_count) {
            out.clear();
            return false;
        }
        out.push_back(V3f{v[0], v[1], v[2]});
        if (*p == ';') {
            ++p;
            while (*p == ' ' || *p == '\t')
                ++p;
            if (*p == '\0')
                break;
            continue;
        }
        if (*p == '\0')
            break;
        out.clear();
        return false;
    }
    if (out.empty()) {
        out.clear();
        return false;
    }
    return true;
}

// Built-in katana edge samples (used as the plugin fallback when a play event omits
// `trace_samples`, and by the katana profile).
inline void default_samples(std::vector<V3f>& out)
{
    out.clear();
    out.reserve(kSamples);
    for (int i = 0; i < kSamples; ++i)
        out.push_back(V3f{kBladeSamples[i][0], kBladeSamples[i][1], kBladeSamples[i][2]});
}

// Orthonormal prop frame built from three local anchors: origin, a point on local +X, a point on
// local +Y. All three are sampled in world space via GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS.
struct RigidFrame {
    V3f o, ex, ey, ez;
    bool valid = false;
};

inline RigidFrame frame_from_anchors(V3f o, V3f px, V3f py)
{
    RigidFrame f;
    f.o = o;
    if (!vnorm(vsub(px, o), f.ex))
        return f;
    const V3f y = vsub(py, o);
    if (!vnorm(vsub(y, vmul(f.ex, vdot(y, f.ex))), f.ey))
        return f;
    f.ez = vcross(f.ex, f.ey);
    f.valid = true;
    return f;
}

// Relative motion from the previous tick's frame to the current one, expressed as a rotation of
// `angle` radians about the unit world `axis` around the previous origin, plus an origin shift.
struct ArcSweep {
    V3f o0, o1;
    V3f axis;
    float angle = 0.0f;
    int steps = 1;
    bool valid = false;
};

inline int arc_steps(float angle)
{
    if (!(angle > 0.0f) || !std::isfinite(angle))
        return 1;
    int n = static_cast<int>(std::ceil(angle / kArcStepRad));
    if (n < 1)
        n = 1;
    if (n > kArcMaxSteps)
        n = kArcMaxSteps;
    return n;
}

inline ArcSweep arc_between(const RigidFrame& fp, const RigidFrame& fc)
{
    ArcSweep a;
    a.o0 = fp.o;
    a.o1 = fc.o;
    a.steps = 1;
    if (!fp.valid || !fc.valid)
        return a;
    // R = Fc.R * Fp.R^T maps previous-tick world directions to current-tick world directions.
    const V3f c[3] = {fc.ex, fc.ey, fc.ez};
    const V3f p[3] = {fp.ex, fp.ey, fp.ez};
    float M[3][3];
    for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
            float s = 0.0f;
            for (int k = 0; k < 3; ++k) {
                const float ci = i == 0 ? c[k].x : (i == 1 ? c[k].y : c[k].z);
                const float pj = j == 0 ? p[k].x : (j == 1 ? p[k].y : p[k].z);
                s += ci * pj;
            }
            M[i][j] = s;
        }
    }
    const float tr = M[0][0] + M[1][1] + M[2][2];
    float qx, qy, qz, qw;
    if (tr > 0.0f) {
        const float s = std::sqrt(tr + 1.0f) * 2.0f;
        qw = 0.25f * s;
        qx = (M[2][1] - M[1][2]) / s;
        qy = (M[0][2] - M[2][0]) / s;
        qz = (M[1][0] - M[0][1]) / s;
    } else if (M[0][0] > M[1][1] && M[0][0] > M[2][2]) {
        const float s = std::sqrt(std::fmax(1e-12f, 1.0f + M[0][0] - M[1][1] - M[2][2])) * 2.0f;
        qw = (M[2][1] - M[1][2]) / s;
        qx = 0.25f * s;
        qy = (M[0][1] + M[1][0]) / s;
        qz = (M[0][2] + M[2][0]) / s;
    } else if (M[1][1] > M[2][2]) {
        const float s = std::sqrt(std::fmax(1e-12f, 1.0f + M[1][1] - M[0][0] - M[2][2])) * 2.0f;
        qw = (M[0][2] - M[2][0]) / s;
        qx = (M[0][1] + M[1][0]) / s;
        qy = 0.25f * s;
        qz = (M[1][2] + M[2][1]) / s;
    } else {
        const float s = std::sqrt(std::fmax(1e-12f, 1.0f + M[2][2] - M[0][0] - M[1][1])) * 2.0f;
        qw = (M[1][0] - M[0][1]) / s;
        qx = (M[0][2] + M[2][0]) / s;
        qy = (M[1][2] + M[2][1]) / s;
        qz = 0.25f * s;
    }
    if (qw < 0.0f) {
        qx = -qx;
        qy = -qy;
        qz = -qz;
        qw = -qw;
    }
    const float qn = std::sqrt(qx * qx + qy * qy + qz * qz + qw * qw);
    if (!(qn > 1e-6f) || !std::isfinite(qn))
        return a;
    qx /= qn;
    qy /= qn;
    qz /= qn;
    qw /= qn;
    a.angle = 2.0f * std::acos(std::fmax(-1.0f, std::fmin(1.0f, qw)));
    const float sn = std::sqrt(std::fmax(0.0f, 1.0f - qw * qw));
    if (sn > 1e-5f)
        a.axis = V3f{qx / sn, qy / sn, qz / sn};
    else {
        a.axis = V3f{0.0f, 0.0f, 1.0f};
        if (a.angle < 1e-5f)
            a.angle = 0.0f;
    }
    a.steps = arc_steps(a.angle);
    a.valid = true;
    return a;
}

// Knockback shove (m/s) for a ped blade-trace hit: fast/power hits push harder.
inline float knockback_speed(float speed, bool power)
{
    float t = (speed - 4.0f) / 30.0f;
    if (!(t > 0.0f) || !std::isfinite(t))
        t = 0.0f;
    if (t > 1.0f)
        t = 1.0f;
    if (power)
        t = std::fmin(1.0f, t + 0.25f);
    return 2.0f + 8.0f * t;
}

inline float knockback_up(float speed, bool power)
{
    return 0.40f * knockback_speed(speed, power);
}

// Engine dismemberment chance for one blade-trace ped hit: slow taps never dismember,
// fast swings ramp to 0.85, and power/charge/sprint clips use a lower speed curve.
inline float dismember_chance(float speed, bool power)
{
    if (!(speed > 0.0f) || !std::isfinite(speed))
        return 0.0f;
    const float lo = power ? 6.0f : 12.0f;
    const float hi = power ? 22.0f : 34.0f;
    float t = (speed - lo) / (hi - lo);
    if (!(t > 0.0f))
        return 0.0f;
    if (t > 1.0f)
        t = 1.0f;
    return 0.85f * t;
}

// Densify an ordered prop-local polyline so consecutive points are at most max_gap apart.
// src_index receives the source segment index of each emitted point (for hit reporting).
inline void densify_edge(const std::vector<V3f>& in, float max_gap, std::vector<V3f>& out, std::vector<int>* src_index = nullptr)
{
    out.clear();
    if (src_index)
        src_index->clear();
    if (in.empty())
        return;
    if (in.size() == 1) {
        out.push_back(in[0]);
        if (src_index)
            src_index->push_back(0);
        return;
    }
    const float gap = max_gap > 1e-4f ? max_gap : 1e-4f;
    for (size_t i = 0; i + 1 < in.size(); ++i) {
        const V3f seg = vsub(in[i + 1], in[i]);
        const float len = vlen(seg);
        int parts = 1;
        if (len > gap && std::isfinite(len))
            parts = static_cast<int>(std::ceil(len / gap));
        if (parts < 1)
            parts = 1;
        if (parts > 64)
            parts = 64;
        for (int k = 0; k < parts; ++k) {
            const float t = static_cast<float>(k) / static_cast<float>(parts);
            out.push_back(vadd(in[i], vmul(seg, t)));
            if (src_index)
                src_index->push_back(static_cast<int>(i));
        }
    }
    out.push_back(in.back());
    if (src_index)
        src_index->push_back(static_cast<int>(in.size() - 1));
}

struct SegmentClosest {
    float dist2 = 0.0f;
    V3f a; // closest point on segment 1 (swept blade chord)
    V3f b; // closest point on segment 2 (ped capsule axis)
};

// Closest points between two 3D segments (Ericson, Real-Time Collision Detection).
inline SegmentClosest segment_segment_closest(V3f p1, V3f q1, V3f p2, V3f q2)
{
    const V3f d1 = vsub(q1, p1), d2 = vsub(q2, p2), r = vsub(p1, p2);
    const float a = vdot(d1, d1), e = vdot(d2, d2), f = vdot(d2, r);
    float s = 0.0f, t = 0.0f;
    if (a <= 1e-12f && e <= 1e-12f) {
        s = t = 0.0f;
    } else if (a <= 1e-12f) {
        s = 0.0f;
        t = std::fmax(0.0f, std::fmin(1.0f, f / e));
    } else {
        const float c = vdot(d1, r);
        if (e <= 1e-12f) {
            t = 0.0f;
            s = std::fmax(0.0f, std::fmin(1.0f, -c / a));
        } else {
            const float b = vdot(d1, d2);
            const float denom = a * e - b * b;
            s = denom > 1e-12f ? std::fmax(0.0f, std::fmin(1.0f, (b * f - c * e) / denom)) : 0.0f;
            t = (b * s + f) / e;
            if (t < 0.0f) {
                t = 0.0f;
                s = std::fmax(0.0f, std::fmin(1.0f, -c / a));
            } else if (t > 1.0f) {
                t = 1.0f;
                s = std::fmax(0.0f, std::fmin(1.0f, (b - c) / a));
            }
        }
    }
    SegmentClosest out;
    out.a = vadd(p1, vmul(d1, s));
    out.b = vadd(p2, vmul(d2, t));
    const V3f diff = vsub(out.a, out.b);
    out.dist2 = vdot(diff, diff);
    return out;
}

// Swept blade chord (a->b) against a ped capsule (segment c->d, radius). On contact returns
// the contact point on the chord and an outward capsule normal.
inline bool segment_hits_capsule(V3f a, V3f b, V3f c, V3f d, float radius, V3f& contact, V3f& normal)
{
    const SegmentClosest cl = segment_segment_closest(a, b, c, d);
    if (!(cl.dist2 <= radius * radius))
        return false;
    contact = cl.a;
    V3f n = vsub(cl.a, cl.b);
    float len = vlen(n);
    if (len > 1e-5f && std::isfinite(len)) {
        normal = vmul(n, 1.0f / len);
    } else {
        V3f dir;
        if (vnorm(vsub(b, a), dir))
            normal = vmul(dir, -1.0f);
        else
            normal = V3f{0.0f, 0.0f, 1.0f};
    }
    return true;
}

// Position of a point rigidly attached to the prop at fraction s in [0,1] of the tick's motion.
// s=1 reproduces the current-tick world position; s=0 returns p.
inline V3f arc_point(const ArcSweep& a, V3f p, float s)
{
    if (s <= 0.0f)
        return p;
    const float shift_t = s;
    V3f rot = vsub(p, a.o0);
    if (a.valid && a.angle > 1e-6f) {
        const float half = a.angle * s * 0.5f;
        const float sw = std::sin(half), cw = std::cos(half);
        const V3f qv = vmul(a.axis, sw);
        const V3f t1 = vcross(qv, rot);
        const V3f t2 = vcross(qv, t1);
        rot = vadd(rot, vadd(vmul(t1, 2.0f * cw), vmul(t2, 2.0f)));
    }
    return vadd(vadd(a.o0, vmul(vsub(a.o1, a.o0), shift_t)), rot);
}

inline V3f arc_point_w(const ArcSweep& a, const Vec3w& p, float s)
{
    const V3f r = arc_point(a, V3f{p.x, p.y, p.z}, s);
    return r;
}

} // namespace vktrace

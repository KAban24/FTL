#include "math/core.hpp"
#include "math/geo.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace {

using ftl::Size;
using ftl::Uint32;
using namespace ftl::ma;

int gChecks = 0;

#define CHECK(condition)                                                       \
    do {                                                                       \
        ++gChecks;                                                             \
        if (!(condition)) {                                                    \
            std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__,         \
                         __LINE__, #condition);                                \
            std::abort();                                                      \
        }                                                                      \
    } while (false)

struct Rng {
    Uint32 state;

    explicit Rng(Uint32 seed) noexcept : state(seed) {}

    Uint32 Next() noexcept {
        state = state * 1664525u + 1013904223u;
        return state;
    }
    float Signed() noexcept {
        return (static_cast<float>(Next() >> 8u) / 16777216.0f) * 2.0f - 1.0f;
    }
    float Unit() noexcept {
        return static_cast<float>(Next() >> 8u) / 16777216.0f;
    }
    int Range(int low, int high) noexcept {
        const Uint32 span = static_cast<Uint32>(high - low + 1);
        return low + static_cast<int>((Next() >> 8u) % span);
    }
};

float FltFromBits(Uint32 bits) noexcept {
    return core::FloatFromBits(bits);
}

double DAbs(double value) noexcept {
    return value < 0.0 ? -value : value;
}

double DSqrt(double value) noexcept {
    return std::sqrt(value);
}

double DSin(double value) noexcept {
    return std::sin(value);
}

double DCos(double value) noexcept {
    return std::cos(value);
}

double DAcos(double value) noexcept {
    return std::acos(value);
}

bool NearD(double a, double b, double eps) noexcept {
    return DAbs(a - b) <= eps;
}

bool NearF(float a, float b, float eps) noexcept {
    return Abs(a - b) <= eps;
}

bool NearVec(const Vec3& a, const Vec3& b, float eps) noexcept {
    return NearF(a.x, b.x, eps) && NearF(a.y, b.y, eps) && NearF(a.z, b.z, eps);
}

bool SameBits(float a, float b) noexcept {
    return std::memcmp(&a, &b, sizeof(float)) == 0;
}

bool SameVecBatch(const Vec3Batch& a, const Vec3Batch& b) noexcept {
    for (int lane = 0; lane < 8; ++lane) {
        if (!SameBits(a.x[lane], b.x[lane]) || !SameBits(a.y[lane], b.y[lane]) ||
            !SameBits(a.z[lane], b.z[lane])) {
            return false;
        }
    }
    return true;
}

bool SameMat4Batch(const Mat4Batch& a, const Mat4Batch& b) noexcept {
    for (int cell = 0; cell < 16; ++cell) {
        for (int lane = 0; lane < 8; ++lane) {
            if (!SameBits(a.m[cell][lane], b.m[cell][lane])) {
                return false;
            }
        }
    }
    return true;
}

bool Avx2DirectCallable() noexcept {
    return (FTL_MA_AVX2_COMPILED == 0) || ftl::ma::avx2::Available();
}

struct DVec3 {
    double x;
    double y;
    double z;
};

DVec3 ToD(const Vec3& v) noexcept {
    return {static_cast<double>(v.x), static_cast<double>(v.y), static_cast<double>(v.z)};
}

Vec3 FromD(const DVec3& v) noexcept {
    return {static_cast<float>(v.x), static_cast<float>(v.y), static_cast<float>(v.z)};
}

DVec3 DAdd(const DVec3& a, const DVec3& b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}

DVec3 DSub(const DVec3& a, const DVec3& b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}

DVec3 DScale(const DVec3& a, double s) noexcept {
    return {a.x * s, a.y * s, a.z * s};
}

double DDot(const DVec3& a, const DVec3& b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

DVec3 DCross(const DVec3& a, const DVec3& b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}

double DLength(const DVec3& a) noexcept {
    return DSqrt(DDot(a, a));
}

DVec3 DNormalize(const DVec3& a) noexcept {
    const double len = DLength(a);
    if (len <= 1e-30) {
        return {0.0, 0.0, 0.0};
    }
    return DScale(a, 1.0 / len);
}

struct DMat4 {
    double m[4][4];
};

DMat4 ToD(const Mat4& matrix) noexcept {
    DMat4 result{};
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            result.m[row][col] = static_cast<double>(matrix(row, col));
        }
    }
    return result;
}

DVec3 DTransformPoint(const DMat4& matrix, const DVec3& p) noexcept {
    return {
        matrix.m[0][0] * p.x + matrix.m[0][1] * p.y + matrix.m[0][2] * p.z + matrix.m[0][3],
        matrix.m[1][0] * p.x + matrix.m[1][1] * p.y + matrix.m[1][2] * p.z + matrix.m[1][3],
        matrix.m[2][0] * p.x + matrix.m[2][1] * p.y + matrix.m[2][2] * p.z + matrix.m[2][3]};
}

bool DInverse(const DMat4& input, DMat4& out) noexcept {
    double aug[4][8];
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            aug[row][col] = input.m[row][col];
            aug[row][col + 4] = row == col ? 1.0 : 0.0;
        }
    }
    for (int col = 0; col < 4; ++col) {
        int pivot = col;
        double best = DAbs(aug[col][col]);
        for (int row = col + 1; row < 4; ++row) {
            const double candidate = DAbs(aug[row][col]);
            if (candidate > best) {
                best = candidate;
                pivot = row;
            }
        }
        if (best < 1e-14) {
            return false;
        }
        if (pivot != col) {
            for (int j = 0; j < 8; ++j) {
                const double tmp = aug[pivot][j];
                aug[pivot][j] = aug[col][j];
                aug[col][j] = tmp;
            }
        }
        const double invPivot = 1.0 / aug[col][col];
        for (int j = 0; j < 8; ++j) {
            aug[col][j] *= invPivot;
        }
        for (int row = 0; row < 4; ++row) {
            if (row == col) {
                continue;
            }
            const double factor = aug[row][col];
            if (factor == 0.0) {
                continue;
            }
            for (int j = 0; j < 8; ++j) {
                aug[row][j] -= factor * aug[col][j];
            }
        }
    }
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            out.m[row][col] = aug[row][col + 4];
        }
    }
    return true;
}

struct DQuat {
    double x;
    double y;
    double z;
    double w;
};

DQuat ToD(const Quat& q) noexcept {
    return {static_cast<double>(q.x), static_cast<double>(q.y), static_cast<double>(q.z),
            static_cast<double>(q.w)};
}

DQuat DQuatMul(const DQuat& a, const DQuat& b) noexcept {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

DQuat DQuatNormalize(const DQuat& q) noexcept {
    const double len = DSqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (len <= 1e-30) {
        return {0.0, 0.0, 0.0, 1.0};
    }
    return {q.x / len, q.y / len, q.z / len, q.w / len};
}

DVec3 DRotate(const DQuat& qIn, const DVec3& v) noexcept {
    const DQuat q = DQuatNormalize(qIn);
    const DVec3 qv{q.x, q.y, q.z};
    const DVec3 t = DCross(qv, v);
    const DVec3 t2 = DScale(t, 2.0);
    return DAdd(v, DAdd(DScale(t2, q.w), DCross(qv, t2)));
}

Quat NormQuat(const Quat& q) noexcept {
    Quat result = q;
    NormalizeSafe(result);
    return result;
}

Quat SlerpDoubleRef(const Quat& aIn, const Quat& bIn, float tIn) noexcept {
    DQuat a = DQuatNormalize(ToD(aIn));
    DQuat b = DQuatNormalize(ToD(bIn));
    const double t = static_cast<double>(tIn);
    double dot = a.x * b.x + a.y * b.y + a.z * b.z + a.w * b.w;
    if (dot < 0.0) {
        b = {-b.x, -b.y, -b.z, -b.w};
        dot = -dot;
    }
    if (dot > 0.9995) {
        DQuat r{a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t, a.z + (b.z - a.z) * t,
                a.w + (b.w - a.w) * t};
        r = DQuatNormalize(r);
        return {static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.z),
                static_cast<float>(r.w)};
    }
    if (dot > 1.0) {
        dot = 1.0;
    }
    if (dot < -1.0) {
        dot = -1.0;
    }
    const double theta = DAcos(dot);
    const double sinTheta = DSin(theta);
    const double wa = DSin((1.0 - t) * theta) / sinTheta;
    const double wb = DSin(t * theta) / sinTheta;
    DQuat r{a.x * wa + b.x * wb, a.y * wa + b.y * wb, a.z * wa + b.z * wb,
            a.w * wa + b.w * wb};
    r = DQuatNormalize(r);
    return {static_cast<float>(r.x), static_cast<float>(r.y), static_cast<float>(r.z),
            static_cast<float>(r.w)};
}

Vec3 RodriguesDoubleRef(const Vec3& vIn, const Vec3& axisIn, float angle) noexcept {
    const DVec3 v = ToD(vIn);
    const DVec3 axis = DNormalize(ToD(axisIn));
    const double c = DCos(static_cast<double>(angle));
    const double s = DSin(static_cast<double>(angle));
    const DVec3 result = DAdd(DAdd(DScale(v, c), DScale(DCross(axis, v), s)),
                              DScale(axis, DDot(axis, v) * (1.0 - c)));
    return FromD(result);
}

bool RayAabbRef(const Ray& ray, const Aabb& box, bool& hit, double& tNear,
                double& tFar) noexcept {
    hit = false;
    tNear = 0.0;
    tFar = 0.0;
    if (!IsFinite(ray.origin) || !IsFinite(ray.direction) || IsZero(ray.direction) ||
        !box.IsValid()) {
        return false;
    }
    double tMin = -std::numeric_limits<double>::infinity();
    double tMax = std::numeric_limits<double>::infinity();
    const DVec3 origin = ToD(ray.origin);
    const DVec3 direction = ToD(ray.direction);
    const DVec3 boxMin = ToD(box.min);
    const DVec3 boxMax = ToD(box.max);
    const double origins[3] = {origin.x, origin.y, origin.z};
    const double directions[3] = {direction.x, direction.y, direction.z};
    const double mins[3] = {boxMin.x, boxMin.y, boxMin.z};
    const double maxs[3] = {boxMax.x, boxMax.y, boxMax.z};
    for (int axis = 0; axis < 3; ++axis) {
        if (directions[axis] == 0.0) {
            if (origins[axis] < mins[axis] || origins[axis] > maxs[axis]) {
                return false;
            }
            continue;
        }
        const double inv = 1.0 / directions[axis];
        double t1 = (mins[axis] - origins[axis]) * inv;
        double t2 = (maxs[axis] - origins[axis]) * inv;
        if (t1 > t2) {
            const double tmp = t1;
            t1 = t2;
            t2 = tmp;
        }
        if (t1 > tMin) {
            tMin = t1;
        }
        if (t2 < tMax) {
            tMax = t2;
        }
        if (tMin > tMax) {
            return false;
        }
    }
    if (tMax < 0.0) {
        return false;
    }
    hit = true;
    tNear = tMin > 0.0 ? tMin : 0.0;
    tFar = tMax;
    return true;
}

bool RaySphereRef(const Ray& ray, const Sphere& sphere, double& outT) noexcept {
    outT = 0.0;
    const DVec3 o = ToD(ray.origin);
    const DVec3 d = ToD(ray.direction);
    const DVec3 c = ToD(sphere.center);
    const DVec3 oc = DSub(o, c);
    const double a = DDot(d, d);
    const double b = DDot(oc, d);
    const double radiusD = static_cast<double>(sphere.radius);
    const double cc = DDot(oc, oc) - radiusD * radiusD;
    const double disc = b * b - a * cc;
    if (disc < 0.0) {
        return false;
    }
    const double root = DSqrt(disc > 0.0 ? disc : 0.0);
    const double t0 = (-b - root) / a;
    const double t1 = (-b + root) / a;
    if (t0 >= 0.0) {
        outT = t0;
        return true;
    }
    if (t1 >= 0.0) {
        outT = t1;
        return true;
    }
    return false;
}

bool RayTriangleDoubleRef(const Ray& ray, const Triangle& tri, bool cullBackface,
                          double& outT, double& outU, double& outV) noexcept {
    outT = 0.0;
    outU = 0.0;
    outV = 0.0;
    const DVec3 o = ToD(ray.origin);
    const DVec3 d = ToD(ray.direction);
    const DVec3 a = ToD(tri.a);
    const DVec3 e1 = DSub(ToD(tri.b), a);
    const DVec3 e2 = DSub(ToD(tri.c), a);
    const DVec3 pvec = DCross(d, e2);
    const double det = DDot(e1, pvec);
    const double absDet = DAbs(det);
    if (absDet <= 1e-30) {
        return false;
    }
    if (cullBackface && det <= 0.0) {
        return false;
    }
    const double invDet = 1.0 / det;
    const DVec3 tvec = DSub(o, a);
    const double u = DDot(tvec, pvec) * invDet;
    if (u < 0.0 || u > 1.0) {
        return false;
    }
    const DVec3 qvec = DCross(tvec, e1);
    const double v = DDot(d, qvec) * invDet;
    if (v < 0.0 || u + v > 1.0) {
        return false;
    }
    const double t = DDot(e2, qvec) * invDet;
    if (t < 0.0) {
        return false;
    }
    outT = t;
    outU = u;
    outV = v;
    return true;
}

double ClosestPointSegmentDoubleRef(const DVec3& p, const DVec3& a, const DVec3& b,
                                    DVec3& out) noexcept {
    const DVec3 ab = DSub(b, a);
    const double denom = DDot(ab, ab);
    if (denom <= 1e-30) {
        out = a;
        return 0.0;
    }
    double t = DDot(DSub(p, a), ab) / denom;
    if (t < 0.0) {
        t = 0.0;
    } else if (t > 1.0) {
        t = 1.0;
    }
    out = DAdd(a, DScale(ab, t));
    return DDot(DSub(p, out), DSub(p, out));
}

double SegmentSegmentDoubleRef(const DVec3& p1, const DVec3& q1, const DVec3& p2,
                               const DVec3& q2, DVec3& out1, DVec3& out2) noexcept {
    const DVec3 d1 = DSub(q1, p1);
    const DVec3 d2 = DSub(q2, p2);
    const DVec3 r = DSub(p1, p2);
    const double a = DDot(d1, d1);
    const double e = DDot(d2, d2);
    const double f = DDot(d2, r);
    double s = 0.0;
    double t = 0.0;
    if (a <= 1e-30 && e <= 1e-30) {
        s = 0.0;
        t = 0.0;
    } else if (a <= 1e-30) {
        s = 0.0;
        t = f / e;
        if (t < 0.0) {
            t = 0.0;
        } else if (t > 1.0) {
            t = 1.0;
        }
    } else if (e <= 1e-30) {
        t = 0.0;
        s = -DDot(d1, r) / a;
        if (s < 0.0) {
            s = 0.0;
        } else if (s > 1.0) {
            s = 1.0;
        }
    } else {
        const double c = DDot(d1, r);
        const double b = DDot(d1, d2);
        const double denom = a * e - b * b;
        if (denom > 1e-12 * a * e) {
            s = (b * f - c * e) / denom;
        } else {
            s = 0.0;
        }
        if (s < 0.0) {
            s = 0.0;
        } else if (s > 1.0) {
            s = 1.0;
        }
        t = (b * s + f) / e;
        if (t < 0.0) {
            t = 0.0;
            s = -c / a;
            if (s < 0.0) {
                s = 0.0;
            } else if (s > 1.0) {
                s = 1.0;
            }
        } else if (t > 1.0) {
            t = 1.0;
            s = (b - c) / a;
            if (s < 0.0) {
                s = 0.0;
            } else if (s > 1.0) {
                s = 1.0;
            }
        }
    }
    out1 = DAdd(p1, DScale(d1, s));
    out2 = DAdd(p2, DScale(d2, t));
    return DDot(DSub(out2, out1), DSub(out2, out1));
}

double ClosestPointTriangleDoubleRef(const DVec3& p, const DVec3& a, const DVec3& b,
                                     const DVec3& c) noexcept {
    DVec3 closest{0.0, 0.0, 0.0};
    const DVec3 ab = DSub(b, a);
    const DVec3 ac = DSub(c, a);
    const DVec3 area = DCross(ab, ac);
    if (DDot(area, area) <= 1e-30) {
        DVec3 p1{};
        DVec3 p2{};
        DVec3 p3{};
        const double d1 = ClosestPointSegmentDoubleRef(p, a, b, p1);
        const double d2 = ClosestPointSegmentDoubleRef(p, b, c, p2);
        const double d3 = ClosestPointSegmentDoubleRef(p, c, a, p3);
        if (d1 <= d2 && d1 <= d3) {
            return d1;
        }
        if (d2 <= d3) {
            return d2;
        }
        return d3;
    }
    const DVec3 ap = DSub(p, a);
    const double d1 = DDot(ab, ap);
    const double d2 = DDot(ac, ap);
    if (d1 <= 0.0 && d2 <= 0.0) {
        closest = a;
    }
    const DVec3 bp = DSub(p, b);
    const double d3 = DDot(ab, bp);
    const double d4 = DDot(ac, bp);
    if (d3 >= 0.0 && d4 <= d3) {
        closest = b;
    }
    const double vc = d1 * d4 - d3 * d2;
    if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
        const double v = d1 / (d1 - d3);
        closest = DAdd(a, DScale(ab, v));
    }
    const DVec3 cp = DSub(p, c);
    const double d5 = DDot(ab, cp);
    const double d6 = DDot(ac, cp);
    if (d6 >= 0.0 && d5 <= d6) {
        closest = c;
    }
    const double vb = d5 * d2 - d1 * d6;
    if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
        const double w = d2 / (d2 - d6);
        closest = DAdd(a, DScale(ac, w));
    }
    const double va = d3 * d6 - d5 * d4;
    if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0) {
        const double w = (d4 - d3) / ((d4 - d3) + (d5 - d6));
        closest = DAdd(b, DScale(DSub(c, b), w));
    }
    if (!(d1 <= 0.0 && d2 <= 0.0) && !(d3 >= 0.0 && d4 <= d3) &&
        !(vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) && !(d6 >= 0.0 && d5 <= d6) &&
        !(vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) &&
        !(va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0)) {
        const double denom = 1.0 / (va + vb + vc);
        const double v = vb * denom;
        const double w = vc * denom;
        closest = DAdd(a, DAdd(DScale(ab, v), DScale(ac, w)));
    }
    return DDot(DSub(p, closest), DSub(p, closest));
}

struct DSatResult {
    bool intersects;
    double penetration;
    DVec3 normal;
};

DSatResult SatDoubleRef(const Obb& a, const Obb& b) noexcept {
    const DVec3 delta = DSub(ToD(b.center), ToD(a.center));
    DVec3 axesA[3] = {DNormalize(ToD(a.axes.c[0])), DNormalize(ToD(a.axes.c[1])),
                      DNormalize(ToD(a.axes.c[2]))};
    DVec3 axesB[3] = {DNormalize(ToD(b.axes.c[0])), DNormalize(ToD(b.axes.c[1])),
                      DNormalize(ToD(b.axes.c[2]))};
    const double extA[3] = {static_cast<double>(a.halfExtents.x),
                            static_cast<double>(a.halfExtents.y),
                            static_cast<double>(a.halfExtents.z)};
    const double extB[3] = {static_cast<double>(b.halfExtents.x),
                            static_cast<double>(b.halfExtents.y),
                            static_cast<double>(b.halfExtents.z)};
    double best = std::numeric_limits<double>::infinity();
    DVec3 bestAxis{1.0, 0.0, 0.0};
    bool separated = false;
    auto testAxis = [&](const DVec3& raw) {
        if (separated) {
            return;
        }
        const double lenSq = DDot(raw, raw);
        if (lenSq <= 1e-24) {
            return;
        }
        const DVec3 axis = DScale(raw, 1.0 / DSqrt(lenSq));
        const double dist = DAbs(DDot(delta, axis));
        double ra = 0.0;
        double rb = 0.0;
        for (int i = 0; i < 3; ++i) {
            ra += DAbs(DDot(axesA[i], axis)) * extA[i];
            rb += DAbs(DDot(axesB[i], axis)) * extB[i];
        }
        const double overlap = ra + rb - dist;
        if (overlap < -1e-12) {
            separated = true;
            return;
        }
        if (overlap < best) {
            best = overlap;
            bestAxis = axis;
        }
    };
    for (int i = 0; i < 3; ++i) {
        testAxis(axesA[i]);
    }
    for (int i = 0; i < 3; ++i) {
        testAxis(axesB[i]);
    }
    for (int i = 0; i < 3 && !separated; ++i) {
        for (int j = 0; j < 3 && !separated; ++j) {
            testAxis(DCross(axesA[i], axesB[j]));
        }
    }
    if (separated) {
        return {false, 0.0, {1.0, 0.0, 0.0}};
    }
    if (DDot(bestAxis, delta) < 0.0) {
        bestAxis = DScale(bestAxis, -1.0);
    }
    return {true, best > 0.0 ? best : 0.0, bestAxis};
}

char gDiagBuffer[16384];
Size gDiagLength = 0;
int gDiagCalls = 0;

void CaptureDiag(const char* text, Size length, void* user) noexcept {
    (void)user;
    ++gDiagCalls;
    if (text == nullptr || length == 0) {
        return;
    }
    const Size room = sizeof(gDiagBuffer) - 1u - gDiagLength;
    const Size copy = length < room ? length : room;
    std::memcpy(gDiagBuffer + gDiagLength, text, copy);
    gDiagLength += copy;
    gDiagBuffer[gDiagLength] = '\0';
}

void ResetDiag() noexcept {
    gDiagBuffer[0] = '\0';
    gDiagLength = 0;
    gDiagCalls = 0;
}

[[maybe_unused]] bool DiagContains(const char* needle) noexcept {
    return std::strstr(gDiagBuffer, needle) != nullptr;
}

void SetupDiag() noexcept {
    diag::SetSink(&CaptureDiag, nullptr);
    diag::SetEnabled(true);
    diag::ResetStats();
    ResetDiag();
}

void TestBasicsAndDiagnostics() {
    static_assert(alignof(Vec2) >= 8, "Vec2 alignment");
    static_assert(alignof(Vec3) >= 16, "Vec3 alignment");
    static_assert(alignof(Vec4) >= 16, "Vec4 alignment");
    static_assert(alignof(Mat3) >= 16, "Mat3 alignment");
    static_assert(alignof(Mat4) >= 32, "Mat4 alignment");
    static_assert(alignof(Quat) >= 16, "Quat alignment");
    static_assert(alignof(DualQuat) >= 16, "DualQuat alignment");
    static_assert(alignof(Vec3Batch) == 32, "Vec3Batch alignment");
    static_assert(alignof(Mat4Batch) == 32, "Mat4Batch alignment");
    static_assert(alignof(RayBatch) == 32, "RayBatch alignment");
    static_assert(Sqrt(4.0f) > 1.999f && Sqrt(4.0f) < 2.001f, "constexpr Sqrt");
    static_assert(Sqrt(-1.0f) != Sqrt(-1.0f), "constexpr Sqrt negative NaN");

    const Vec3 a{1.0f, -2.0f, 3.0f};
    const Vec3 b{4.0f, 5.0f, -6.0f};
    CHECK(NearD(static_cast<double>(Dot(a, b)), DDot(ToD(a), ToD(b)), 1e-6));
    CHECK(NearD(static_cast<double>(LengthSq(a)), DDot(ToD(a), ToD(a)), 1e-6));
    CHECK(NearD(static_cast<double>(Length(a)), DLength(ToD(a)), 1e-6));
    CHECK(NearVec(Cross(a, b), FromD(DCross(ToD(a), ToD(b))), 1e-5f));
    CHECK(NearVec(a + b, {5.0f, 3.0f, -3.0f}, 1e-6f));
    CHECK(NearVec(a - b, {-3.0f, -7.0f, 9.0f}, 1e-6f));
    CHECK(NearVec(a * 2.0f, {2.0f, -4.0f, 6.0f}, 1e-6f));
    CHECK(a[0] == 1.0f && a[1] == -2.0f && a[2] == 3.0f);
    CHECK(Dot(Vec2{3.0f, 4.0f}, Vec2{1.0f, 2.0f}) == 11.0f);
    CHECK(NearF(Length(Vec2{3.0f, 4.0f}), 5.0f, 1e-6f));
    CHECK(Dot(Vec4{1.0f, 2.0f, 3.0f, 4.0f}, Vec4{5.0f, 6.0f, 7.0f, 8.0f}) == 70.0f);

    Vec3 zero{0.0f, 0.0f, 0.0f};
    Vec3 normalized = {3.0f, 0.0f, 4.0f};
    CHECK(NormalizeSafe(normalized));
    CHECK(NearF(Length(normalized), 1.0f, 1e-6f));
    CHECK(!NormalizeSafe(zero));
    CHECK(IsZero(zero));
    Vec3 tiny{1e-25f, 0.0f, 0.0f};
    CHECK(!NormalizeSafe(tiny));
    CHECK(IsZero(tiny));
    Vec3 bad{std::numeric_limits<float>::quiet_NaN(), 1.0f, 2.0f};
    CHECK(!NormalizeSafe(bad));
    CHECK(IsZero(bad));

    const Vec3 reflected = Reflect({1.0f, -1.0f, 0.0f}, {0.0f, 1.0f, 0.0f});
    CHECK(NearVec(reflected, {1.0f, 1.0f, 0.0f}, 1e-6f));

    Vec3 refracted{};
    const float sin60 = 0.8660254037844386f;
    const Vec3 incident{sin60, 0.0f, -0.5f};
    const Vec3 normal{0.0f, 0.0f, 1.0f};
    CHECK(Refract(incident, normal, 0.5f, refracted));
    const double etaD = 0.5;
    const double cosI = 0.5;
    const double sin2 = 1.0 - cosI * cosI;
    const double cosT = DSqrt(1.0 - etaD * etaD * sin2);
    const DVec3 expectedRefract =
        DAdd(DScale(ToD(incident), etaD), DScale(ToD(normal), etaD * cosI - cosT));
    CHECK(NearVec(refracted, FromD(expectedRefract), 1e-5f));
    CHECK(NearF(Length(refracted), 1.0f, 1e-5f));

    Vec3 tirOut{};
    CHECK(!Refract(incident, normal, 1.5f, tirOut));
    CHECK(NearVec(tirOut, Reflect(incident, normal), 1e-5f));
    CHECK(Refract({0.0f, 0.0f, -1.0f}, normal, 1.5f, refracted));
    CHECK(NearVec(refracted, {0.0f, 0.0f, -1.0f}, 1e-5f));

    Vec3 g0{};
    Vec3 g1{};
    Vec3 g2{};
    CHECK(GramSchmidt({1.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 0.0f}, {1.0f, 2.0f, 3.0f},
                      g0, g1, g2));
    CHECK(NearF(Dot(g0, g1), 0.0f, 1e-5f));
    CHECK(NearF(Dot(g0, g2), 0.0f, 1e-5f));
    CHECK(NearF(Dot(g1, g2), 0.0f, 1e-5f));
    CHECK(NearVec(Cross(g0, g1), g2, 1e-5f));
    CHECK(NearF(Length(g0), 1.0f, 1e-5f) && NearF(Length(g1), 1.0f, 1e-5f) &&
          NearF(Length(g2), 1.0f, 1e-5f));
    CHECK(!GramSchmidt({1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f},
                       g0, g1, g2));
    CHECK(IsZero(g0) && IsZero(g1) && IsZero(g2));
    CHECK(!GramSchmidt({1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}, {2.0f, 3.0f, 0.0f},
                       g0, g1, g2));

    const Vec3 rv{0.3f, -0.7f, 1.1f};
    const Vec3 axis{1.0f, 2.0f, -3.0f};
    const float angle = 0.73f;
    CHECK(NearVec(Rodrigues(rv, axis, angle), RodriguesDoubleRef(rv, axis, angle), 2e-5f));
    const Mat3 rmat = RodriguesMatrix(axis, angle);
    CHECK(NearVec(rmat * rv, Rodrigues(rv, axis, angle), 2e-5f));
    const Quat rq = FromAxisAngle(axis, angle);
    CHECK(NearVec(rmat * rv, RotateVector(rq, rv), 2e-5f));
    CHECK(NearVec(Rodrigues(rv, {0.0f, 0.0f, 0.0f}, angle), rv, 0.0f));
    CHECK(NearVec(RodriguesMatrix({0.0f, 0.0f, 0.0f}, angle) * rv, rv, 0.0f));

    SetupDiag();
    if constexpr (diag::IsCompiledIn()) {
        ResetDiag();
        Vec3 degenerate{0.0f, 0.0f, 0.0f};
        (void)NormalizeSafe(degenerate);
        CHECK(gDiagCalls > 0);
        CHECK(DiagContains(": warning: [FTL-MA-01] EN: "));
        CHECK(DiagContains(" | RU: "));
        CHECK(DiagContains("core.hpp:"));
        const diag::Stats stats = diag::GetStats();
        CHECK(stats.Warnings > 0u && stats.Messages >= stats.Warnings);
        ResetDiag();
        (void)Acos(2.0f);
        CHECK(DiagContains("FTL-MA-07"));
        ResetDiag();
        (void)Rsqrt(FltFromBits(1u));
        CHECK(DiagContains("FTL-MA-06"));
        diag::SetEnabled(false);
        ResetDiag();
        (void)NormalizeSafe(degenerate);
        CHECK(gDiagCalls == 0);
        CHECK(diag::GetStats().Suppressed > 0u);
        diag::SetEnabled(true);
    } else {
        ResetDiag();
        Vec3 degenerate{0.0f, 0.0f, 0.0f};
        (void)NormalizeSafe(degenerate);
        CHECK(gDiagCalls == 0);
        CHECK(diag::GetStats().Messages == 0u);
    }
    diag::ResetStats();
}

void TestMatrices() {
    const Vec3 translation{3.0f, -4.0f, 5.0f};
    const Vec3 scale{2.0f, 0.5f, 3.0f};
    const Quat rotation = FromAxisAngle({1.0f, 2.0f, 3.0f}, 0.7f);
    const Mat4 trs = Mat4::Translate(translation) * Mat4::Rotate(rotation) * Mat4::Scale(scale);
    const Mat4 identity = Mat4::Identity();
    const Mat4 multiplyWrapper = Multiply(Mat4::Translate(translation), Mat4::Scale(scale));
    CHECK(NearVec(TransformPoint(multiplyWrapper, {1.0f, 2.0f, 3.0f}),
                  {5.0f, -3.0f, 14.0f}, 1e-5f));
    const Mat4 identityProduct = trs * identity;
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            CHECK(identityProduct(row, col) == trs(row, col));
        }
    }
    CHECK(NearVec(TransformPoint(identity, {1.0f, 2.0f, 3.0f}), {1.0f, 2.0f, 3.0f}, 0.0f));
    CHECK(NearVec(TransformVector(Mat4::Translate(translation), {1.0f, 2.0f, 3.0f}),
                  {1.0f, 2.0f, 3.0f}, 0.0f));

    const Vec3 probe{0.3f, -1.2f, 2.1f};
    const DMat4 dTrs = ToD(trs);
    const Vec3 pointResult = TransformPoint(trs, probe);
    CHECK(NearVec(pointResult, FromD(DTransformPoint(dTrs, ToD(probe))), 5e-5f));

    const Mat4 composed = Mat4::Translate({1.0f, 2.0f, 3.0f}) *
                          Mat4::Rotate(FromAxisAngle({0.0f, 1.0f, 0.0f}, 0.5f)) *
                          Mat4::Scale({2.0f, 2.0f, 2.0f});
    const Mat4 refComposed = Mat4::Translate({1.0f, 2.0f, 3.0f}) *
                             (Mat4::Rotate(FromAxisAngle({0.0f, 1.0f, 0.0f}, 0.5f)) *
                              Mat4::Scale({2.0f, 2.0f, 2.0f}));
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            CHECK(NearF(composed(row, col), refComposed(row, col), 1e-5f));
        }
    }
    const Mat4 made = Mat4::Make(composed.c[0], composed.c[1], composed.c[2], composed.c[3]);
    CHECK(TransformPoint(made, probe).x == TransformPoint(composed, probe).x);

    const Mat4 transpose = Transpose(composed);
    const DMat4 dTranspose = ToD(transpose);
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            CHECK(NearD(dTranspose.m[row][col],
                        static_cast<double>(composed(col, row)), 0.0));
        }
    }

    // LookAt basis checks.
    const Vec3 eye{3.0f, 4.0f, 5.0f};
    const Vec3 target{-1.0f, 0.5f, -2.0f};
    const Mat4 view = LookAt(eye, target, {0.0f, 1.0f, 0.0f});
    CHECK(NearVec(TransformPoint(view, eye), {0.0f, 0.0f, 0.0f}, 1e-5f));
    const Vec3 targetView = TransformPoint(view, target);
    CHECK(targetView.x == 0.0f || NearF(targetView.x, 0.0f, 1e-5f));
    CHECK(targetView.y == 0.0f || NearF(targetView.y, 0.0f, 1e-5f));
    CHECK(targetView.z < 0.0f);
    // Camera target goes to -Z; check transform of a point right of target.
    const Vec3 rightWorld = NormalizedOr(Cross(target - eye, {0.0f, 1.0f, 0.0f}));
    const Vec3 rightView = TransformVector(view, rightWorld);
    CHECK(NearVec(rightView, {1.0f, 0.0f, 0.0f}, 1e-5f));
    CHECK(NearVec(TransformPoint(LookAt({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}),
                                {1.0f, 0.0f, 0.0f}),
                  {1.0f, 0.0f, 0.0f}, 0.0f));

    // Reverse-Z finite and infinite perspective.
    const float fov = 1.04719755f;
    const float aspect = 16.0f / 9.0f;
    const float nearPlane = 0.1f;
    const float farPlane = 100.0f;
    const Mat4 proj = PerspectiveReverseZ(fov, aspect, nearPlane, farPlane);
    const auto ndcOf = [&](const Mat4& matrix, const Vec3& viewPoint) {
        const Vec4 clip = Transform(matrix, Vec4{viewPoint, 1.0f});
        return Vec3{clip.x / clip.w, clip.y / clip.w, clip.z / clip.w};
    };
    CHECK(NearF(ndcOf(proj, {0.0f, 0.0f, -nearPlane}).z, 1.0f, 1e-5f));
    CHECK(NearF(ndcOf(proj, {0.0f, 0.0f, -farPlane}).z, 0.0f, 1e-5f));
    const float f = 1.0f / std::tan(fov * 0.5f);
    const Vec3 sample{0.5f, -0.25f, -4.0f};
    const Vec3 ndcSample = ndcOf(proj, sample);
    CHECK(NearF(ndcSample.x, f * sample.x / (-sample.z * aspect), 1e-5f));
    CHECK(NearF(ndcSample.y, f * sample.y / (-sample.z), 1e-5f));
    const double nearD = static_cast<double>(nearPlane);
    const double farD = static_cast<double>(farPlane);
    const double expectedZ =
        (nearD * farD + nearD * static_cast<double>(sample.z)) /
        ((farD - nearD) * (-static_cast<double>(sample.z)));
    CHECK(NearD(static_cast<double>(ndcSample.z), expectedZ, 2e-5));

    const Mat4 projInf = PerspectiveReverseZInfinite(fov, aspect, nearPlane);
    CHECK(NearF(ndcOf(PerspectiveReverseZ(fov, aspect, nearPlane), {0.0f, 0.0f, -nearPlane}).z,
                1.0f, 1e-5f));
    CHECK(NearF(ndcOf(projInf, {0.0f, 0.0f, -nearPlane}).z, 1.0f, 1e-5f));
    CHECK(NearF(ndcOf(projInf, {0.0f, 0.0f, -100000.0f}).z, nearPlane / 100000.0f, 1e-7f));
    CHECK(NearF(ndcOf(projInf, {0.0f, 0.0f, -farPlane}).z,
                nearPlane / farPlane, 1e-5f));

    const Mat4 ortho = Ortho(-2.0f, 6.0f, -1.0f, 3.0f, 0.5f, 50.0f);
    const Vec3 ndcOrtho = ndcOf(ortho, {2.0f, 1.0f, -10.0f});
    CHECK(NearF(ndcOrtho.x, (2.0f - 2.0f) / 4.0f, 1e-5f));
    CHECK(NearF(ndcOrtho.y, (1.0f - 1.0f) / 2.0f, 1e-5f));
    CHECK(NearF(ndcOrtho.z, static_cast<float>((50.0 - 10.0) / 49.5), 1e-5f));
    CHECK(NearF(ndcOf(ortho, {0.0f, 0.0f, -0.5f}).z, 1.0f, 1e-5f));
    CHECK(NearF(ndcOf(ortho, {0.0f, 0.0f, -50.0f}).z, 0.0f, 1e-5f));

    SetupDiag();
    CHECK(TransformPoint(PerspectiveReverseZ(-1.0f, aspect, nearPlane, farPlane),
                         {1.0f, 2.0f, 3.0f}).x == 1.0f);
    CHECK(TransformPoint(Ortho(0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 2.0f), {1.0f, 2.0f, 3.0f}).x == 1.0f);
    if constexpr (diag::IsCompiledIn()) {
        CHECK(gDiagCalls > 0);
    }

    // Inverse via cofactor/Cramer against double Gauss-Jordan reference.
    Rng rng(0x1234u);
    for (int trial = 0; trial < 24; ++trial) {
        Mat4 matrix = Mat4::Identity();
        if ((trial & 1) == 0) {
            matrix = Mat4::Translate({rng.Signed() * 4.0f, rng.Signed() * 4.0f,
                                      rng.Signed() * 4.0f}) *
                     Mat4::Rotate(FromAxisAngle({rng.Signed() + 0.2f, rng.Signed() + 0.2f,
                                                 rng.Signed() + 0.2f},
                                                rng.Signed() * 3.0f)) *
                     Mat4::Scale({rng.Signed() * 2.0f + 0.5f, rng.Signed() * 2.0f + 0.5f,
                                  rng.Signed() * 2.0f + 0.5f});
        } else {
            for (int row = 0; row < 4; ++row) {
                for (int col = 0; col < 4; ++col) {
                    matrix(row, col) = rng.Signed();
                }
            }
            matrix(3, 3) += 2.5f;
            for (int diagonal = 0; diagonal < 4; ++diagonal) {
                matrix(diagonal, diagonal) += 2.0f;
            }
        }
        Mat4 inverse{};
        const bool ok = Inverse(matrix, inverse);
        CHECK(ok);
        const Mat4 productA = matrix * inverse;
        const Mat4 productB = inverse * matrix;
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                const float expected = row == col ? 1.0f : 0.0f;
                CHECK(NearF(productA(row, col), expected, 3e-4f));
                CHECK(NearF(productB(row, col), expected, 3e-4f));
            }
        }
        DMat4 reference{};
        CHECK(DInverse(ToD(matrix), reference));
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                CHECK(NearD(static_cast<double>(inverse(row, col)),
                            reference.m[row][col],
                            3e-4 + 2e-4 * DAbs(reference.m[row][col])));
            }
        }
    }

    const Mat4 zero{};
    Mat4 unchanged = Mat4::Translate({9.0f, 8.0f, 7.0f});
    const Mat4 saved = unchanged;
    ResetDiag();
    CHECK(!Inverse(zero, unchanged));
    CHECK(unchanged.c[3].x == saved.c[3].x && unchanged.c[3].y == saved.c[3].y &&
          unchanged.c[3].z == saved.c[3].z);
    if constexpr (diag::IsCompiledIn()) {
        CHECK(DiagContains("FTL-MA-03"));
    }
    Mat4 duplicate = Mat4::Identity();
    duplicate.c[1] = duplicate.c[0];
    CHECK(!Inverse(duplicate, unchanged));
    Mat4 nearSingular{};
    nearSingular.c[0] = {1.0f, 0.0f, 0.0f, 0.0f};
    nearSingular.c[1] = {2.0f, 0.0f, 0.0f, 0.0f};
    nearSingular.c[2] = {0.0f, 1.0f, 0.0f, 0.0f};
    nearSingular.c[3] = {0.0f, 0.0f, 0.0f, 1.0f};
    CHECK(!Inverse(nearSingular, unchanged));

    // Mat3 inverse and determinant.
    Mat3 m3 = RodriguesMatrix({1.0f, 1.0f, 0.0f}, 0.6f) *
              Mat3{{2.0f, 0.0f, 0.0f}, {0.0f, 3.0f, 0.0f}, {0.0f, 0.0f, 4.0f}};
    CHECK(NearD(static_cast<double>(Determinant(m3)), 24.0, 1e-4));
    Mat3 inv3{};
    CHECK(Inverse(m3, inv3));
    const Mat3 ident3 = m3 * inv3;
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            CHECK(NearF(ident3(row, col), row == col ? 1.0f : 0.0f, 1e-4f));
        }
    }
    CHECK(!Inverse(Mat3{}, inv3));

    // TRS decomposition reconstruction and shear policy.
    for (int trial = 0; trial < 20; ++trial) {
        const Vec3 trans{rng.Signed() * 3.0f, rng.Signed() * 3.0f, rng.Signed() * 3.0f};
        const Quat rot = NormQuat(FromEulerXYZ(rng.Signed() * 2.5f, rng.Signed() * 1.2f,
                                               rng.Signed() * 2.5f));
        Vec3 sc{Abs(rng.Signed() * 2.0f + 0.4f), Abs(rng.Signed() * 2.0f + 0.4f),
                Abs(rng.Signed() * 2.0f + 0.4f)};
        if ((trial % 3) == 0) {
            sc.x = -Abs(sc.x);
        }
        const Mat4 source = Mat4::Translate(trans) * Mat4::Rotate(rot) * Mat4::Scale(sc);
        Vec3 outT{};
        Quat outQ{};
        Vec3 outS{};
        CHECK(DecomposeTRS(source, outT, outQ, outS));
        CHECK(NearVec(outT, trans, 1e-4f));
        const Mat4 rebuilt = Mat4::Translate(outT) * Mat4::Rotate(outQ) * Mat4::Scale(outS);
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                CHECK(NearF(rebuilt(row, col), source(row, col), 2e-4f));
            }
        }
        const Quat dotCheck = rot * Conjugate(outQ);
        CHECK(Abs(dotCheck.w) >= 0.999f);
        CHECK((sc.x < 0.0f) == (outS.x < 0.0f));
        CHECK(NearVec(Vec3{Abs(outS.x), Abs(outS.y), Abs(outS.z)},
                      Vec3{Abs(sc.x), Abs(sc.y), Abs(sc.z)}, 2e-4f));
    }
    {
        const Vec3 trans{0.5f, -1.0f, 2.0f};
        const Quat rot = NormQuat(FromAxisAngle({0.0f, 1.0f, 0.0f}, 0.4f));
        const Mat4 negY = Mat4::Translate(trans) * Mat4::Rotate(rot) * Mat4::Scale({2.0f, -3.0f, 4.0f});
        Vec3 outT{};
        Quat outQ{};
        Vec3 outS{};
        CHECK(DecomposeTRS(negY, outT, outQ, outS));
        CHECK(NearVec(outT, trans, 1e-4f));
        CHECK(NearVec(outS, {-2.0f, 3.0f, 4.0f}, 2e-4f));
        const Mat4 rebuilt = Mat4::Translate(outT) * Mat4::Rotate(outQ) * Mat4::Scale(outS);
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                CHECK(NearF(rebuilt(row, col), negY(row, col), 2e-4f));
            }
        }
    }
    Mat4 shear = Mat4::Rotate(FromAxisAngle({0.0f, 1.0f, 0.0f}, 0.5f));
    shear(0, 1) += 0.3f;
    Vec3 tShear{};
    Quat qShear{};
    Vec3 sShear{};
    ResetDiag();
    CHECK(!DecomposeTRS(shear, tShear, qShear, sShear));
    if constexpr (diag::IsCompiledIn()) {
        CHECK(DiagContains("FTL-MA-08"));
    }
    Mat4 perspective = proj * view;
    CHECK(!DecomposeTRS(perspective, tShear, qShear, sShear));
    CHECK(!DecomposeTRS(Mat4::Scale({1.0f, 0.0f, 1.0f}), tShear, qShear, sShear));
    diag::ResetStats();
}

void TestQuaternions() {
    const Quat qa = NormQuat(FromAxisAngle({1.0f, 2.0f, 3.0f}, 0.8f));
    const Quat qb = NormQuat(FromAxisAngle({-2.0f, 1.0f, 0.5f}, 1.4f));
    const Quat qc = NormQuat(FromAxisAngle({0.3f, -1.0f, 2.0f}, 2.1f));
    const Quat ab = qa * qb;
    const Quat bc = qb * qc;
    CHECK(NearD(static_cast<double>(Dot(ab, ab)), 1.0, 1e-5));
    CHECK(NearD(static_cast<double>(Length(ab)), 1.0, 1e-5));
    const Quat leftAssoc = (qa * qb) * qc;
    const Quat rightAssoc = qa * (qb * qc);
    CHECK(NearF(Dot(leftAssoc, rightAssoc), 1.0f, 1e-5f));
    const DQuat dProd = DQuatMul(ToD(qa), ToD(qb));
    CHECK(NearD(static_cast<double>(ab.x), dProd.x, 1e-6));
    CHECK(NearD(static_cast<double>(ab.y), dProd.y, 1e-6));
    CHECK(NearD(static_cast<double>(ab.z), dProd.z, 1e-6));
    CHECK(NearD(static_cast<double>(ab.w), dProd.w, 1e-6));
    const Quat qInv = Inverse(qa);
    CHECK(NearF(Dot(qa, qa), 1.0f, 1e-5f));
    const Quat identityCheck = qa * qInv;
    CHECK(NearF(Abs(identityCheck.w), 1.0f, 1e-5f));
    CHECK(NearF(identityCheck.x, 0.0f, 1e-5f));
    (void)ab;
    (void)bc;

    const Vec3 v{0.4f, -1.3f, 2.2f};
    const Vec3 rotated = RotateVector(qa, v);
    const Mat3 qMat = FromQuat(qa);
    CHECK(NearVec(rotated, qMat * v, 1e-5f));
    CHECK(NearVec(rotated, FromD(DRotate(ToD(qa), ToD(v))), 1e-5f));
    CHECK(NearVec(rotated, Rodrigues(v, {1.0f, 2.0f, 3.0f}, 0.8f), 2e-5f));
    CHECK(NearD(static_cast<double>(Dot(rotated, rotated)),
                static_cast<double>(Dot(v, v)),
                1e-5 * (1.0 + static_cast<double>(Dot(v, v)))));
    const Quat axisQ = FromAxisAngle({0.0f, 0.0f, 0.0f}, 1.0f);
    CHECK(axisQ.w == 1.0f && axisQ.x == 0.0f && axisQ.y == 0.0f && axisQ.z == 0.0f);
    const Quat fromMat = QuatFromMat3(qMat);
    CHECK(Abs(Dot(fromMat, qa)) > 0.99999f);

    // Euler XYZ roundtrip and gimbal lock.
    Rng rng(0x9988u);
    for (int trial = 0; trial < 60; ++trial) {
        const float ex = rng.Signed() * 2.6f;
        const float ey = rng.Signed() * 1.3f;
        const float ez = rng.Signed() * 2.6f;
        const Quat q = FromEulerXYZ(ex, ey, ez);
        float ox = 0.0f;
        float oy = 0.0f;
        float oz = 0.0f;
        CHECK(ToEulerXYZ(q, ox, oy, oz));
        const Quat rebuilt = FromEulerXYZ(ox, oy, oz);
        CHECK(Abs(Dot(q, rebuilt)) > 0.99999f);
        CHECK(NearF(ox, ex, 4e-4f));
        CHECK(NearF(oy, ey, 4e-4f));
        CHECK(NearF(oz, ez, 4e-4f));
        const Quat aliasQ = FromEuler(ex, ey, ez);
        CHECK(NearF(Dot(aliasQ, q), 1.0f, 1e-5f));
    }
    const float lockAngles[2] = {1.57079632679f, -1.57079632679f};
    for (int lock = 0; lock < 2; ++lock) {
        for (int i = 0; i < 4; ++i) {
            const float ex = -1.0f + static_cast<float>(i) * 0.6f;
            const float ez = 0.8f - static_cast<float>(i) * 0.4f;
            const Quat locked = FromEulerXYZ(ex, lockAngles[lock], ez);
            float ox = 0.0f;
            float oy = 0.0f;
            float oz = 0.0f;
            CHECK(ToEulerXYZ(locked, ox, oy, oz));
            CHECK(NearF(oz, 0.0f, 0.0f));
            CHECK(NearF(Abs(oy), kHalfPi, 1e-4f));
            const Quat rebuilt = FromEulerXYZ(ox, oy, oz);
            CHECK(Abs(Dot(locked, rebuilt)) > 0.99999f);
        }
        float aliasX = 0.0f;
        float aliasY = 0.0f;
        float aliasZ = 0.0f;
        CHECK(ToEuler(FromEulerXYZ(0.2f, lockAngles[lock], -0.4f), aliasX, aliasY, aliasZ));
        CHECK(NearF(aliasZ, 0.0f, 0.0f));
        (void)aliasX;
        (void)aliasY;
        (void)aliasZ;
    }

    // NLERP / SLERP semantics.
    const Quat qI{};
    const Quat q90 = FromAxisAngle({0.0f, 1.0f, 0.0f}, kHalfPi);
    const Quat q90neg = -q90;
    const Quat half1 = Slerp(qI, q90, 0.5f);
    const Quat half2 = Slerp(qI, q90neg, 0.5f);
    CHECK(NearF(Dot(half1, half2), 1.0f, 1e-5f));
    const Quat expectedHalf = FromAxisAngle({0.0f, 1.0f, 0.0f}, kQuarterPi);
    CHECK(NearF(Abs(Dot(half1, expectedHalf)), 1.0f, 1e-5f));
    const Quat nlerpHalf = Nlerp(qI, q90neg, 0.5f);
    CHECK(NearF(Dot(nlerpHalf, expectedHalf) < 0.0f ? -Dot(nlerpHalf, expectedHalf)
                                                     : Dot(nlerpHalf, expectedHalf),
                1.0f, 1e-5f));
    CHECK(Abs(Dot(Slerp(qa, qb, 0.0f), qa)) > 0.99999f);
    CHECK(Abs(Dot(Slerp(qa, qb, 1.0f), qb)) > 0.99999f);
    const Quat nearA = FromAxisAngle({1.0f, 0.0f, 0.0f}, 0.2f);
    const Quat nearB = FromAxisAngle({1.0f, 0.0001f, 0.0f}, 0.20001f);
    CHECK(NearF(Dot(Slerp(nearA, nearB, 0.5f), Nlerp(nearA, nearB, 0.5f)), 1.0f, 1e-6f));
    const Quat opposite = -nearA;
    const Quat degenerateLerp = Slerp(nearA, opposite, 0.5f);
    CHECK(NearF(Abs(Dot(degenerateLerp, nearA)), 1.0f, 1e-5f));
    for (int trial = 0; trial < 40; ++trial) {
        const Quat a = NormQuat(FromAxisAngle({rng.Signed() + 0.1f, rng.Signed() + 0.1f,
                                               rng.Signed() + 0.1f},
                                              rng.Signed() * 3.0f));
        const Quat b = NormQuat(FromAxisAngle({rng.Signed() + 0.1f, rng.Signed() + 0.1f,
                                               rng.Signed() + 0.1f},
                                              rng.Signed() * 3.0f));
        const float t = rng.Unit();
        const Quat s = Slerp(a, b, t);
        const Quat ref = SlerpDoubleRef(a, b, t);
        CHECK(Abs(Dot(s, ref)) > 0.99999f);
        CHECK(NearF(Length(s), 1.0f, 1e-5f));
    }

    // Dual quaternions.
    const Vec3 dqT{1.5f, -2.0f, 3.5f};
    const Quat dqQ = NormQuat(FromAxisAngle({1.0f, -2.0f, 0.5f}, 1.1f));
    const DualQuat dq = FromRigidTransform(dqQ, dqT);
    CHECK(NearF(Length(dq.Real), 1.0f, 1e-5f));
    CHECK(NearF(Dot(dq.Real, dq.Dual), 0.0f, 1e-5f));
    CHECK(NearVec(TransformPoint(dq, v), TransformPoint(Mat4::Translate(dqT) * Mat4::Rotate(dqQ), v),
                  1e-5f));
    CHECK(NearVec(TransformPoint(dq, v),
                  RotateVector(dqQ, v) + core::Translation(dq), 1e-5f));
    CHECK(NearVec(core::Translation(dq), dqT, 1e-5f));
    const DualQuat dq2 = FromRigidTransform(FromAxisAngle({0.0f, 1.0f, 0.0f}, 0.4f),
                                            {-0.5f, 1.0f, 0.25f});
    const DualQuat dqComposed = dq * dq2;
    const Vec3 pComposed = TransformPoint(dqComposed, v);
    const Vec3 pMatrices = TransformPoint(
        (Mat4::Translate(dqT) * Mat4::Rotate(dqQ)) *
            (Mat4::Translate({-0.5f, 1.0f, 0.25f}) * Mat4::Rotate(FromAxisAngle({0.0f, 1.0f, 0.0f}, 0.4f))),
        v);
    CHECK(NearVec(pComposed, pMatrices, 2e-5f));

    const Quat zeroQ{0.0f, 0.0f, 0.0f, 0.0f};
    Quat zeroNorm = zeroQ;
    CHECK(!NormalizeSafe(zeroNorm));
    CHECK(zeroNorm.w == 1.0f);
    CHECK(Inverse(zeroQ).w == 1.0f);
    DualQuat dqUnscaled = dq;
    dqUnscaled.Real = dqUnscaled.Real * 3.0f;
    dqUnscaled.Dual = dqUnscaled.Dual * 3.0f;
    CHECK(NormalizeSafe(dqUnscaled));
    CHECK(NearVec(TransformPoint(dqUnscaled, v), TransformPoint(dq, v), 3e-5f));

    // Dual-quaternion skinning: rigid volume/distance preservation.
    const DualQuat aDq = FromRigidTransform(FromAxisAngle({0.0f, 1.0f, 0.0f}, 0.3f),
                                            {0.0f, 0.0f, 0.0f});
    const DualQuat bDq = FromRigidTransform(FromAxisAngle({1.0f, 0.5f, 0.0f}, 2.4f),
                                            {2.0f, 1.0f, -1.0f});
    const DualQuat cDq = FromRigidTransform(FromAxisAngle({0.0f, 0.0f, 1.0f}, -1.7f),
                                            {-1.0f, 2.0f, 0.5f});
    const DualQuat blendTwo = BlendTwoDualQuat(aDq, bDq, 0.35f, 0.65f);
    const DualQuat blendTwoScaled = BlendTwoDualQuat(aDq, bDq, 3.5f, 6.5f);
    CHECK(NearVec(TransformPoint(blendTwo, v), TransformPoint(blendTwoScaled, v), 1e-5f));
    const DualQuat values3[3] = {aDq, bDq, cDq};
    const float weights3[3] = {0.2f, 0.5f, 0.3f};
    const DualQuat blendThree = BlendDualQuat(values3, weights3, 3);
    CHECK(NearF(Length(blendThree.Real), 1.0f, 1e-5f));
    CHECK(NearF(Dot(blendThree.Real, blendThree.Dual), 0.0f, 1e-5f));
    const Vec3 testPoints[4] = {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
                                {0.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 3.0f}};
    for (int i = 0; i < 4; ++i) {
        for (int j = i + 1; j < 4; ++j) {
            const float before = Length(testPoints[i] - testPoints[j]);
            const float after = Length(TransformPoint(blendThree, testPoints[i]) -
                                       TransformPoint(blendThree, testPoints[j]));
            CHECK(NearF(before, after, 1e-4f));
        }
    }
    const float volumeBefore = Dot(testPoints[1] - testPoints[0],
                                   Cross(testPoints[2] - testPoints[0],
                                         testPoints[3] - testPoints[0]));
    const Vec3 p0 = TransformPoint(blendThree, testPoints[0]);
    const Vec3 p1 = TransformPoint(blendThree, testPoints[1]);
    const Vec3 p2 = TransformPoint(blendThree, testPoints[2]);
    const Vec3 p3 = TransformPoint(blendThree, testPoints[3]);
    const float volumeAfter = Dot(p1 - p0, Cross(p2 - p0, p3 - p0));
    CHECK(NearF(volumeBefore, volumeAfter, 1e-3f));

    DualQuat negated = bDq;
    negated.Real = -negated.Real;
    negated.Dual = -negated.Dual;
    const DualQuat blendNeg = BlendTwoDualQuat(aDq, negated, 0.4f, 0.6f);
    const DualQuat blendPos = BlendTwoDualQuat(aDq, bDq, 0.4f, 0.6f);
    CHECK(NearVec(TransformPoint(blendNeg, v), TransformPoint(blendPos, v), 2e-5f));
    ResetDiag();
    CHECK(BlendTwoDualQuat(aDq, bDq, 0.0f, 0.0f).Real.w == 1.0f);
    if constexpr (diag::IsCompiledIn()) {
        CHECK(DiagContains("FTL-MA-01"));
    }
    diag::ResetStats();
}

void TestMathApproximations() {
    struct Metrics {
        double MaxAbs;
        double MaxRel;
    };

    // Accurate Sqrt and Rsqrt bounds.
    Metrics sqrtMetric{0.0, 0.0};
    Metrics rsqrtMetric{0.0, 0.0};
    Rng rng(0x51a7u);
    for (int i = 0; i < 30000; ++i) {
        Uint32 bits = 0;
        if (i < 1000) {
            bits = static_cast<Uint32>(1u + static_cast<Uint32>(i) * 131u);
        } else if (i < 2000) {
            bits = static_cast<Uint32>(0x7f7fffffu - static_cast<Uint32>(i - 1000) * 977u);
        } else {
            bits = (rng.Next() & 0x7f7fffffu) | 0x3f800000u;
            if ((i & 3) == 0) {
                bits = rng.Next() & 0x7fffffffu;
            }
            if ((bits & 0x7fffffffu) == 0u) {
                bits = 0x3f800000u;
            }
        }
        const float x = FltFromBits(bits);
        if (!(x > 0.0f) || !IsFinite(x)) {
            continue;
        }
        const double refSqrt = std::sqrt(static_cast<double>(x));
        const double gotSqrt = static_cast<double>(Sqrt(x));
        const double relSqrt = DAbs(gotSqrt - refSqrt) / (refSqrt > 0.0 ? refSqrt : 1.0);
        if (relSqrt > sqrtMetric.MaxRel) {
            sqrtMetric.MaxRel = relSqrt;
        }
        const double refRsqrt = 1.0 / std::sqrt(static_cast<double>(x));
        const double gotRsqrt = static_cast<double>(Rsqrt(x));
        const double relRsqrt = DAbs(gotRsqrt - refRsqrt) / refRsqrt;
        if (relRsqrt > rsqrtMetric.MaxRel) {
            rsqrtMetric.MaxRel = relRsqrt;
        }
    }
    CHECK(sqrtMetric.MaxRel <= 1.5e-7);
    CHECK(rsqrtMetric.MaxRel <= 3.0e-7);
    CHECK(Sqrt(0.0f) == 0.0f);
    CHECK(Sqrt(-1.0f) != Sqrt(-1.0f));
    CHECK(Sqrt(core::PositiveInfinity()) == core::PositiveInfinity());
    CHECK(Sqrt(core::QuietNaN()) != Sqrt(core::QuietNaN()));
    CHECK(Rsqrt(0.0f) == core::PositiveInfinity());
    CHECK(Rsqrt(core::PositiveInfinity()) == 0.0f);
    CHECK(Rsqrt(-1.0f) != Rsqrt(-1.0f));
    CHECK(Rsqrt(FltFromBits(1u)) > 2.0e22f && Rsqrt(FltFromBits(1u)) < 4.0e22f);

    // Trig accurate and fast bounds including huge finite float arguments.
    Metrics sinAcc{0.0, 0.0};
    Metrics sinFast{0.0, 0.0};
    double cosAccMax = 0.0;
    double cosFastMax = 0.0;
    const auto sampleTrig = [&](float x) {
        const double refS = std::sin(static_cast<double>(x));
        const double refC = std::cos(static_cast<double>(x));
        double e = DAbs(static_cast<double>(Sin(x)) - refS);
        if (e > sinAcc.MaxAbs) {
            sinAcc.MaxAbs = e;
        }
        e = DAbs(static_cast<double>(Cos(x)) - refC);
        if (e > cosAccMax) {
            cosAccMax = e;
        }
        e = DAbs(static_cast<double>(FastSin(x)) - refS);
        if (e > sinFast.MaxAbs) {
            sinFast.MaxAbs = e;
        }
        e = DAbs(static_cast<double>(FastCos(x)) - refC);
        if (e > cosFastMax) {
            cosFastMax = e;
        }
    };
    for (int i = -20000; i <= 20000; ++i) {
        sampleTrig(static_cast<float>(i) * 0.0005f);
    }
    const float hugeAngles[8] = {1e6f, 123456.789f, 1e10f, 1e20f, 1e30f,
                                 3.402823466e38f, -1e20f, -3.402823466e38f};
    for (int i = 0; i < 8; ++i) {
        sampleTrig(hugeAngles[i]);
    }
    for (int i = 0; i < 4000; ++i) {
        sampleTrig(rng.Signed() * static_cast<float>(i + 1) * 100.0f);
    }
    CHECK(sinAcc.MaxAbs <= 2.0e-7);
    CHECK(cosAccMax <= 2.0e-7);
    CHECK(sinFast.MaxAbs <= 5.0e-7);
    CHECK(cosFastMax <= 5.0e-7);
    float sinOut = 0.0f;
    float cosOut = 0.0f;
    SinCos(1.2345f, sinOut, cosOut);
    CHECK(NearF(sinOut, Sin(1.2345f), 1e-6f));
    CHECK(NearF(cosOut, Cos(1.2345f), 1e-6f));
    FastSinCos(1.2345f, sinOut, cosOut);
    CHECK(NearF(sinOut, FastSin(1.2345f), 0.0f));
    CHECK(NearF(cosOut, FastCos(1.2345f), 0.0f));
    CHECK(IsNan(Sin(core::QuietNaN())));
    CHECK(IsNan(Cos(core::PositiveInfinity())));
    CHECK(IsNan(FastSin(core::NegativeInfinity())));
    CHECK(IsNan(FastCos(core::QuietNaN())));
    CHECK(SignBit(Sin(-0.0f)));

    // Atan2 accurate/fast.
    double atanAcc = 0.0;
    double atanFast = 0.0;
    for (int iy = -80; iy <= 80; ++iy) {
        for (int ix = -80; ix <= 80; ++ix) {
            if (ix == 0 && iy == 0) {
                continue;
            }
            const float y = static_cast<float>(iy) / 31.0f;
            const float x = static_cast<float>(ix) / 37.0f;
            const double ref = std::atan2(static_cast<double>(y), static_cast<double>(x));
            const double e1 = DAbs(static_cast<double>(Atan2(y, x)) - ref);
            const double e2 = DAbs(static_cast<double>(FastAtan2(y, x)) - ref);
            if (e1 > atanAcc) {
                atanAcc = e1;
            }
            if (e2 > atanFast) {
                atanFast = e2;
            }
        }
    }
    for (int i = 0; i < 2000; ++i) {
        const float y = rng.Signed() * 1e5f;
        const float x = rng.Signed() * 1e5f;
        if (x == 0.0f && y == 0.0f) {
            continue;
        }
        const double ref = std::atan2(static_cast<double>(y), static_cast<double>(x));
        const double e1 = DAbs(static_cast<double>(Atan2(y, x)) - ref);
        const double e2 = DAbs(static_cast<double>(FastAtan2(y, x)) - ref);
        if (e1 > atanAcc) {
            atanAcc = e1;
        }
        if (e2 > atanFast) {
            atanFast = e2;
        }
    }
    CHECK(atanAcc <= 3.0e-7);
    CHECK(atanFast <= 1.0e-6);
    CHECK(NearD(static_cast<double>(Atan2(1.0f, 0.0f)),
                static_cast<double>(kHalfPi), 2e-6));
    CHECK(NearD(static_cast<double>(Atan2(-1.0f, 0.0f)),
                -static_cast<double>(kHalfPi), 2e-6));
    CHECK(NearD(static_cast<double>(Atan2(0.0f, -1.0f)),
                static_cast<double>(kPi), 2e-6));
    CHECK(NearD(static_cast<double>(Atan2(-0.0f, -1.0f)),
                -static_cast<double>(kPi), 2e-6));
    CHECK(Atan2(0.0f, 0.0f) == 0.0f);
    CHECK(Atan2(0.0f, 1.0f) == 0.0f);
    CHECK(IsNan(Atan2(core::QuietNaN(), 1.0f)));
    CHECK(IsNan(Atan2(1.0f, core::QuietNaN())));
    CHECK(!IsNan(Atan2(core::PositiveInfinity(), core::PositiveInfinity())));
    CHECK(NearD(static_cast<double>(Atan2(core::PositiveInfinity(),
                                          core::PositiveInfinity())),
                static_cast<double>(kQuarterPi), 2e-6));
    CHECK(NearD(static_cast<double>(Atan2(core::PositiveInfinity(),
                                          core::NegativeInfinity())),
                static_cast<double>(kPi - kQuarterPi), 2e-6));
    CHECK(IsNan(FastAtan2(core::QuietNaN(), 1.0f)));
    CHECK(FastAtan2(0.0f, 0.0f) == 0.0f);

    // Asin/Acos accurate + clamped fast versions.
    double asinAcc = 0.0;
    double acosAcc = 0.0;
    double asinFast = 0.0;
    double acosFast = 0.0;
    for (int i = -20000; i <= 20000; ++i) {
        const float x = static_cast<float>(i) / 20000.0f;
        const double refA = std::asin(static_cast<double>(x));
        const double refC = std::acos(static_cast<double>(x));
        const double eAs = DAbs(static_cast<double>(Asin(x)) - refA);
        const double eAc = DAbs(static_cast<double>(Acos(x)) - refC);
        const double fAs = DAbs(static_cast<double>(FastAsin(x)) - refA);
        const double fAc = DAbs(static_cast<double>(FastAcos(x)) - refC);
        if (eAs > asinAcc) {
            asinAcc = eAs;
        }
        if (eAc > acosAcc) {
            acosAcc = eAc;
        }
        if (fAs > asinFast) {
            asinFast = fAs;
        }
        if (fAc > acosFast) {
            acosFast = fAc;
        }
    }
    CHECK(asinAcc <= 3.0e-7);
    CHECK(acosAcc <= 3.0e-7);
    CHECK(asinFast <= 2.0e-6);
    CHECK(acosFast <= 2.0e-6);
    CHECK(Acos(2.0f) == 0.0f);
    CHECK(NearF(Acos(-2.0f), kPi, 1e-6f));
    CHECK(NearF(Asin(2.0f), kHalfPi, 1e-6f));
    CHECK(NearF(Asin(-2.0f), -kHalfPi, 1e-6f));
    CHECK(NearF(FastAcos(2.0f), 0.0f, 1e-6f));
    CHECK(NearF(FastAsin(-2.0f), -kHalfPi, 1e-6f));

    // Exp / FastExp.
    double expAcc = 0.0;
    double expFast = 0.0;
    for (int i = -10400; i <= 8870; ++i) {
        const float x = static_cast<float>(i) * 0.01f;
        const double ref = std::exp(static_cast<double>(x));
        const float got = Exp(x);
        if (ref >= static_cast<double>(std::numeric_limits<float>::min())) {
            const double rel = DAbs(static_cast<double>(got) - ref) / ref;
            if (rel > expAcc) {
                expAcc = rel;
            }
        } else {
            CHECK(DAbs(static_cast<double>(got) - ref) <=
                  static_cast<double>(std::numeric_limits<float>::denorm_min()) * 2.0);
        }
        if (x >= -87.33654f && x <= 88.72284f) {
            const float fast = FastExp(x);
            if (fast != 0.0f) {
                const double rel = DAbs(static_cast<double>(fast) - ref) / ref;
                if (rel > expFast) {
                    expFast = rel;
                }
            }
        }
    }
    CHECK(expAcc <= 2.0e-7);
    CHECK(expFast <= 5.0e-7);
    CHECK(Exp(100.0f) == core::PositiveInfinity());
    CHECK(Exp(-200.0f) == 0.0f);
    CHECK(Exp(core::PositiveInfinity()) == core::PositiveInfinity());
    CHECK(Exp(core::NegativeInfinity()) == 0.0f);
    CHECK(IsNan(Exp(core::QuietNaN())));
    CHECK(FastExp(100.0f) == core::PositiveInfinity());
    CHECK(FastExp(-100.0f) == 0.0f);
    CHECK(FastExp(core::PositiveInfinity()) == core::PositiveInfinity());
    CHECK(FastExp(core::NegativeInfinity()) == 0.0f);
    CHECK(IsNan(FastExp(core::QuietNaN())));
    CHECK(IsDenormal(FastExp(-88.0f)) == false);

    // Log / FastLog including subnormals.
    double logAcc = 0.0;
    double logFast = 0.0;
    double logFastSub = 0.0;
    double logAccRel = 0.0;
    double logFastRel = 0.0;
    double logAccNear = 0.0;
    double logFastNear = 0.0;
    for (int i = 1; i <= 50000; ++i) {
        Uint32 bits = 0;
        if (i < 2000) {
            bits = static_cast<Uint32>(1u + static_cast<Uint32>(i) * 37u);
        } else if (i < 4000) {
            bits = static_cast<Uint32>(0x7f7fffffu - static_cast<Uint32>(i - 2000) * 61u);
        } else {
            bits = static_cast<Uint32>(0x3f800000u + static_cast<Uint32>(i) * 997u);
        }
        const float x = FltFromBits(bits);
        if (!(x > 0.0f) || !IsFinite(x)) {
            continue;
        }
        const double ref = std::log(static_cast<double>(x));
        const double e1 = DAbs(static_cast<double>(Log(x)) - ref);
        const double e2 = DAbs(static_cast<double>(FastLog(x)) - ref);
        if (x < std::numeric_limits<float>::min()) {
            if (e1 > logAcc) {
                logAcc = e1;
            }
            if (e2 > logFastSub) {
                logFastSub = e2;
            }
        } else {
            if (e1 > logAcc) {
                logAcc = e1;
            }
            if (e2 > logFast) {
                logFast = e2;
            }
            if (DAbs(ref) >= 0.25) {
                const double rel1 = e1 / DAbs(ref);
                const double rel2 = e2 / DAbs(ref);
                if (rel1 > logAccRel) {
                    logAccRel = rel1;
                }
                if (rel2 > logFastRel) {
                    logFastRel = rel2;
                }
            } else {
                if (e1 > logAccNear) {
                    logAccNear = e1;
                }
                if (e2 > logFastNear) {
                    logFastNear = e2;
                }
            }
        }
    }
    CHECK(logAcc <= 5.0e-6);
    CHECK(logFast <= 5.0e-6);
    CHECK(logFastSub <= 8.0e-6);
    CHECK(logAccRel <= 5.0e-7);
    CHECK(logFastRel <= 5.0e-7);
    CHECK(logAccNear <= 2.0e-7);
    CHECK(logFastNear <= 2.0e-7);
    CHECK(Log(0.0f) == core::NegativeInfinity());
    CHECK(FastLog(0.0f) == core::NegativeInfinity());
    CHECK(Log(1.0f) == 0.0f);
    CHECK(FastLog(1.0f) == 0.0f);
    CHECK(Log(core::PositiveInfinity()) == core::PositiveInfinity());
    CHECK(FastLog(core::PositiveInfinity()) == core::PositiveInfinity());
    CHECK(IsNan(Log(-1.0f)));
    CHECK(IsNan(FastLog(-1.0f)));
    CHECK(IsNan(Log(core::QuietNaN())));
    CHECK(IsNan(FastLog(core::QuietNaN())));
    diag::ResetStats();
}

void TestGeometryIntersections() {
    SetupDiag();

    // Ray-AABB: analytic, parallel, degenerate, batch-random vs double.
    const Aabb unitBox{{-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}};
    RayInterval hit = RayAabb(Ray{{-5.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}}, unitBox);
    CHECK(hit.hit && NearF(hit.tNear, 4.0f, 1e-5f) && NearF(hit.tFar, 6.0f, 1e-5f));
    hit = RayAabb(Ray{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 1.0f}}, unitBox);
    CHECK(hit.hit && NearF(hit.tNear, 0.0f, 0.0f) && NearF(hit.tFar, 1.0f, 1e-5f));
    hit = RayAabb(Ray{{5.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}}, unitBox);
    CHECK(!hit.hit);
    hit = RayAabb(Ray{{-5.0f, 0.0f, 0.0f}, {-1.0f, 0.0f, 0.0f}}, unitBox);
    CHECK(!hit.hit);
    hit = RayAabb(Ray{{-5.0f, 0.0f, 2.0f}, {1.0f, 0.0f, 0.0f}}, unitBox);
    CHECK(!hit.hit);
    hit = RayAabb(Ray{{-5.0f, 2.0f, 0.0f}, {1.0f, 0.0f, 0.0f}}, unitBox);
    CHECK(!hit.hit);
    hit = RayAabb(Ray{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}}, unitBox);
    CHECK(!hit.hit);
    ResetDiag();
    hit = RayAabb(Ray{{core::QuietNaN(), 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}}, unitBox);
    CHECK(!hit.hit);
    if constexpr (diag::IsCompiledIn()) {
        CHECK(DiagContains("FTL-MA-05"));
    }
    hit = RayAabb(Ray{{-5.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}},
                  Aabb{{2.0f, 0.0f, 0.0f}, {-2.0f, 1.0f, 1.0f}});
    CHECK(!hit.hit);

    Rng rng(0x7711u);
    for (int trial = 0; trial < 250; ++trial) {
        const Vec3 center{rng.Signed() * 4.0f, rng.Signed() * 4.0f, rng.Signed() * 4.0f};
        const Vec3 extents{rng.Unit() * 2.0f + 0.05f, rng.Unit() * 2.0f + 0.05f,
                           rng.Unit() * 2.0f + 0.05f};
        const Aabb box{center - extents, center + extents};
        Vec3 origin{rng.Signed() * 6.0f, rng.Signed() * 6.0f, rng.Signed() * 6.0f};
        Vec3 direction{rng.Signed() * 2.0f, rng.Signed() * 2.0f, rng.Signed() * 2.0f};
        if (trial % 13 == 0) {
            origin = center + Vec3{0.0f, 1.2f, -0.5f};
        }
        if (trial % 17 == 0) {
            direction.y = 0.0f;
        }
        if (trial % 19 == 0) {
            direction.z = 0.0f;
        }
        if ((direction.x == 0.0f && direction.y == 0.0f && direction.z == 0.0f) ||
            !IsFinite(origin) || !IsFinite(direction)) {
            direction.x = 1.0f;
        }
        const Ray ray{origin, direction};
        const RayInterval got = RayAabb(ray, box);
        bool refHit = false;
        double refNear = 0.0;
        double refFar = 0.0;
        (void)RayAabbRef(ray, box, refHit, refNear, refFar);
        CHECK(got.hit == refHit);
        if (got.hit) {
            CHECK(NearD(static_cast<double>(got.tNear), refNear, 3e-4));
            CHECK(NearD(static_cast<double>(got.tFar), refFar,
                        3e-4 + 3e-4 * DAbs(refFar)));
        }
    }

    // Ray-Sphere.
    const Sphere sphere{{0.0f, 0.0f, 0.0f}, 1.0f};
    float tSphere = -1.0f;
    CHECK(RaySphere(Ray{{-5.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}}, sphere, tSphere));
    CHECK(NearF(tSphere, 4.0f, 1e-5f));
    CHECK(RaySphere(Ray{{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}}, sphere, tSphere));
    CHECK(NearF(tSphere, 1.0f, 1e-5f));
    CHECK(RaySphere(Ray{{-2.0f, 1.0f, 0.0f}, {1.0f, 0.0f, 0.0f}}, sphere, tSphere));
    CHECK(NearF(tSphere, 2.0f, 1e-5f));
    CHECK(!RaySphere(Ray{{-2.0f, 1.1f, 0.0f}, {1.0f, 0.0f, 0.0f}}, sphere, tSphere));
    CHECK(!RaySphere(Ray{{2.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}}, sphere, tSphere));
    ResetDiag();
    CHECK(!RaySphere(Ray{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}}, sphere, tSphere));
    if constexpr (diag::IsCompiledIn()) {
        CHECK(DiagContains("FTL-MA-05"));
    }
    for (int trial = 0; trial < 150; ++trial) {
        const Sphere s{{rng.Signed() * 3.0f, rng.Signed() * 3.0f, rng.Signed() * 3.0f},
                       rng.Unit() * 2.0f + 0.05f};
        const Ray r{{rng.Signed() * 6.0f, rng.Signed() * 6.0f, rng.Signed() * 6.0f},
                    {rng.Signed() * 2.0f, rng.Signed() * 2.0f, rng.Signed() * 2.0f}};
        if (IsZero(r.direction)) {
            continue;
        }
        float gotT = -1.0f;
        const bool gotHit = RaySphere(r, s, gotT);
        double refT = 0.0;
        const bool refHit = RaySphereRef(r, s, refT);
        CHECK(gotHit == refHit);
        if (gotHit) {
            CHECK(NearD(static_cast<double>(gotT), refT,
                        2e-4 + 2e-4 * DAbs(refT)));
        }
    }

    // Ray-Plane.
    const Plane ground{{0.0f, 1.0f, 0.0f}, 0.0f};
    float tPlane = -1.0f;
    CHECK(RayPlane(Ray{{0.0f, 5.0f, 0.0f}, {0.0f, -2.0f, 0.0f}}, ground, tPlane));
    CHECK(NearF(tPlane, 2.5f, 1e-5f));
    CHECK(!RayPlane(Ray{{0.0f, 5.0f, 0.0f}, {0.0f, 1.0f, 0.0f}}, ground, tPlane));
    ResetDiag();
    CHECK(!RayPlane(Ray{{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}}, ground, tPlane));
    if constexpr (diag::IsCompiledIn()) {
        CHECK(DiagContains("FTL-MA-05"));
    }
    CHECK(RayPlane(Ray{{2.0f, 0.0f, -1.0f}, {0.0f, 2.0f, 1.0f}}, ground, tPlane));
    CHECK(NearF(tPlane, 0.0f, 1e-5f));
    const Plane tilted = PlaneFromPointNormal({1.0f, 2.0f, 3.0f}, {1.0f, 2.0f, 2.0f});
    CHECK(NearF(tilted.SignedDistance({1.0f, 2.0f, 3.0f}), 0.0f, 1e-5f));
    CHECK(NearF(Length(tilted.normal), 1.0f, 1e-5f));
    const Plane scaledPlane = Plane{{0.0f, 2.0f, 0.0f}, -2.0f}.Normalized();
    CHECK(NearF(Length(scaledPlane.normal), 1.0f, 1e-5f));
    CHECK(NearF(scaledPlane.SignedDistance({5.0f, 1.0f, -3.0f}), 0.0f, 1e-5f));
    const Ray testRay{{1.0f, 2.0f, 3.0f}, {2.0f, 0.0f, 0.0f}};
    CHECK(NearVec(testRay.At(2.0f), {5.0f, 2.0f, 3.0f}, 1e-6f));

    // Ray-Triangle front/back/cull/degenerate.
    const Triangle tri{{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 1.0f, 0.0f}};
    RayTriangleHit triHit = RayTriangle(Ray{{0.25f, 0.25f, 2.0f}, {0.0f, 0.0f, -1.0f}},
                                        tri, true);
    CHECK(triHit.hit);
    CHECK(NearF(triHit.t, 2.0f, 1e-5f));
    CHECK(NearF(triHit.u, 0.25f, 1e-5f));
    CHECK(NearF(triHit.v, 0.25f, 1e-5f));
    triHit = RayTriangle(Ray{{0.25f, 0.25f, -2.0f}, {0.0f, 0.0f, 1.0f}}, tri, true);
    CHECK(!triHit.hit);
    triHit = RayTriangle(Ray{{0.25f, 0.25f, -2.0f}, {0.0f, 0.0f, 1.0f}}, tri, false);
    CHECK(triHit.hit);
    CHECK(RayTriangle(Ray{{0.0f, 0.0f, 2.0f}, {0.0f, 0.0f, -1.0f}}, tri, true).hit);
    CHECK(RayTriangle(Ray{{1.0f, 0.0f, 2.0f}, {0.0f, 0.0f, -1.0f}}, tri, true).hit);
    CHECK(!RayTriangle(Ray{{1.1f, 0.0f, 2.0f}, {0.0f, 0.0f, -1.0f}}, tri, true).hit);
    CHECK(!RayTriangle(Ray{{0.25f, 0.25f, 2.0f}, {0.0f, 0.0f, 1.0f}}, tri, true).hit);
    CHECK(!RayTriangle(Ray{{0.25f, 0.25f, -2.0f}, {0.0f, 0.0f, -1.0f}}, tri, true).hit);
    triHit = RayTriangle(Ray{{0.25f, 0.25f, 2.0f}, {0.0f, 0.0f, 0.0f}}, tri, true);
    CHECK(!triHit.hit);
    ResetDiag();
    const Triangle degenerateTri{{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {2.0f, 0.0f, 0.0f}};
    triHit = RayTriangle(Ray{{0.25f, 0.0f, 2.0f}, {0.0f, 0.0f, -1.0f}}, degenerateTri, true);
    CHECK(!triHit.hit);
    if constexpr (diag::IsCompiledIn()) {
        CHECK(DiagContains("FTL-MA-05"));
    }
    for (int trial = 0; trial < 120; ++trial) {
        const Triangle t{{rng.Signed() * 2.0f, rng.Signed() * 2.0f, rng.Signed() * 2.0f},
                         {rng.Signed() * 2.0f, rng.Signed() * 2.0f, rng.Signed() * 2.0f},
                         {rng.Signed() * 2.0f, rng.Signed() * 2.0f, rng.Signed() * 2.0f}};
        const Ray r{{rng.Signed() * 4.0f, rng.Signed() * 4.0f, rng.Signed() * 4.0f},
                    {rng.Signed() * 2.0f, rng.Signed() * 2.0f, rng.Signed() * 2.0f}};
        if (IsZero(r.direction)) {
            continue;
        }
        const bool cull = (trial & 1) != 0;
        const RayTriangleHit got = RayTriangle(r, t, cull);
        if (got.hit) {
            CHECK(got.u >= 0.0f && got.v >= 0.0f && got.u + got.v <= 1.0f + 1e-5f);
            CHECK(got.t >= 0.0f);
            const Vec3 expectedPoint = t.a + (t.b - t.a) * got.u + (t.c - t.a) * got.v;
            const Vec3 rayPoint = r.origin + r.direction * got.t;
            CHECK(NearVec(expectedPoint, rayPoint, 2e-4f));
            const Vec3 bary = Barycentric(rayPoint, t.a, t.b, t.c);
            CHECK(NearVec(bary, {1.0f - got.u - got.v, got.u, got.v}, 2e-4f));
        }
    }

    // Sphere-AABB.
    Vec3 closest{};
    CHECK(SphereAabb({{2.0f, 0.0f, 0.0f}, 1.5f}, unitBox, &closest));
    CHECK(NearVec(closest, {1.0f, 0.0f, 0.0f}, 1e-6f));
    CHECK(SphereAabb({{2.0f, 0.0f, 0.0f}, 1.0f}, unitBox, &closest));
    CHECK(!SphereAabb({{2.0f, 0.0f, 0.0f}, 0.9f}, unitBox, &closest));
    CHECK(SphereAabb({{0.0f, 0.0f, 0.0f}, 0.0f}, unitBox, &closest));
    CHECK(NearVec(closest, {0.0f, 0.0f, 0.0f}, 0.0f));
    CHECK(AabbSphere(unitBox, {{2.0f, 0.0f, 0.0f}, 1.1f}));
    CHECK(!SphereAabb({{0.0f, 0.0f, 0.0f}, -1.0f}, unitBox));

    // Segment-segment, capsules, closest points.
    Vec3 cp1{};
    Vec3 cp2{};
    float distSq = DistanceSqSegmentSegment({0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f},
                                            {0.0f, 1.0f, 0.0f}, {1.0f, 1.0f, 0.0f},
                                            &cp1, &cp2);
    CHECK(NearF(distSq, 1.0f, 1e-5f));
    CHECK(NearVec(cp1, {0.0f, 0.0f, 0.0f}, 1e-5f) || NearVec(cp1, {1.0f, 0.0f, 0.0f}, 1e-5f));
    CHECK(NearVec(cp2, {0.0f, 1.0f, 0.0f}, 1e-5f) || NearVec(cp2, {1.0f, 1.0f, 0.0f}, 1e-5f));
    distSq = DistanceSqSegmentSegment({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
                                      {3.0f, 0.0f, 0.0f}, {3.0f, 4.0f, 0.0f});
    CHECK(NearF(distSq, 9.0f, 1e-4f));
    for (int trial = 0; trial < 120; ++trial) {
        const Vec3 p1{rng.Signed() * 3.0f, rng.Signed() * 3.0f, rng.Signed() * 3.0f};
        const Vec3 q1{rng.Signed() * 3.0f, rng.Signed() * 3.0f, rng.Signed() * 3.0f};
        const Vec3 p2{rng.Signed() * 3.0f, rng.Signed() * 3.0f, rng.Signed() * 3.0f};
        const Vec3 q2{rng.Signed() * 3.0f, rng.Signed() * 3.0f, rng.Signed() * 3.0f};
        if (trial % 11 == 0) {
            const Vec3 delta = q1 - p1;
            const Vec3 q2Adj = p2 + delta * 0.8f;
            const float got = DistanceSqSegmentSegment(p1, q1, p2, q2Adj, &cp1, &cp2);
            DVec3 d1{};
            DVec3 d2{};
            const double ref = SegmentSegmentDoubleRef(ToD(p1), ToD(q1), ToD(p2), ToD(q2Adj), d1, d2);
            (void)got;
            CHECK(NearD(static_cast<double>(LengthSq(cp2 - cp1)), ref, 5e-4));
        } else {
            const float got = DistanceSqSegmentSegment(p1, q1, p2, q2, &cp1, &cp2);
            DVec3 d1{};
            DVec3 d2{};
            const double ref = SegmentSegmentDoubleRef(ToD(p1), ToD(q1), ToD(p2), ToD(q2), d1, d2);
            CHECK(NearD(static_cast<double>(got), ref, 1e-3));
            CHECK(NearD(static_cast<double>(LengthSq(cp2 - cp1)), ref, 1e-3));
        }
    }
    CapsuleCapsuleResult capResult{};
    const Capsule capA{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 4.0f}, 1.0f};
    const Capsule capB{{2.2f, 0.0f, 0.0f}, {2.2f, 0.0f, 4.0f}, 1.0f};
    CHECK(!CapsuleCapsule(capA, capB, &capResult));
    CHECK(NearF(capResult.centerlineDistance, 2.2f, 1e-5f));
    CHECK(capResult.penetration < 0.0f);
    const Capsule capC{{1.5f, 0.0f, 2.0f}, {1.5f, 0.0f, 3.0f}, 1.0f};
    CHECK(CapsuleCapsule(capA, capC, &capResult));
    CHECK(capResult.penetration > 0.0f);
    CHECK(NearF(capResult.centerlineDistance, 1.5f, 1e-5f));
    const Capsule pointA{{0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, 0.0f}, 1.0f};
    const Capsule pointB{{2.5f, 0.0f, 0.0f}, {2.5f, 0.0f, 0.0f}, 1.0f};
    CHECK(!CapsuleCapsule(pointA, pointB, &capResult));
    CHECK(NearF(capResult.centerlineDistance, 2.5f, 1e-5f));
    CHECK(CapsuleCapsule(pointA, {{1.5f, 0.0f, 0.0f}, {1.5f, 0.0f, 0.0f}, 1.0f}, &capResult));
    CHECK(!CapsuleCapsule(Capsule{{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, -1.0f},
                          capB, &capResult));

    CHECK(NearVec(ClosestPointOnSegment({0.5f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
                                        {2.0f, 0.0f, 0.0f}),
                  {0.5f, 0.0f, 0.0f}, 1e-6f));
    CHECK(NearVec(ClosestPointOnSegment({-1.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
                                        {2.0f, 0.0f, 0.0f}),
                  {0.0f, 0.0f, 0.0f}, 1e-6f));
    CHECK(NearVec(ClosestPointOnSegment({1.5f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
                                        {0.0f, 0.0f, 0.0f}),
                  {0.0f, 0.0f, 0.0f}, 1e-6f));
    for (int trial = 0; trial < 100; ++trial) {
        const Vec3 p{rng.Signed() * 3.0f, rng.Signed() * 3.0f, rng.Signed() * 3.0f};
        const Vec3 a{rng.Signed() * 2.0f, rng.Signed() * 2.0f, rng.Signed() * 2.0f};
        const Vec3 b{rng.Signed() * 2.0f, rng.Signed() * 2.0f, rng.Signed() * 2.0f};
        const Vec3 got = ClosestPointOnSegment(p, a, b);
        DVec3 ref{};
        const double refDist = ClosestPointSegmentDoubleRef(ToD(p), ToD(a), ToD(b), ref);
        CHECK(NearD(static_cast<double>(LengthSq(p - got)), refDist, 1e-4));
    }

    // Closest point on triangle, including degenerate fallback.
    CHECK(NearVec(ClosestPointOnTriangle({0.25f, 0.25f, 0.0f}, tri.a, tri.b, tri.c),
                  {0.25f, 0.25f, 0.0f}, 1e-5f));
    CHECK(NearVec(ClosestPointOnTriangle({0.25f, 0.25f, 2.0f}, tri.a, tri.b, tri.c),
                  {0.25f, 0.25f, 0.0f}, 1e-5f));
    CHECK(NearVec(ClosestPointOnTriangle({-1.0f, -1.0f, 0.0f}, tri.a, tri.b, tri.c),
                  {0.0f, 0.0f, 0.0f}, 1e-5f));
    CHECK(NearVec(ClosestPointOnTriangle({2.0f, 2.0f, 0.0f}, tri.a, tri.b, tri.c),
                  {0.5f, 0.5f, 0.0f}, 1e-5f));
    ResetDiag();
    CHECK(NearVec(ClosestPointOnTriangle({1.0f, 2.0f, 0.0f}, {0.0f, 0.0f, 0.0f},
                                         {1.0f, 1.0f, 0.0f}, {2.0f, 2.0f, 0.0f}),
                  {1.5f, 1.5f, 0.0f}, 1e-5f));
    if constexpr (diag::IsCompiledIn()) {
        CHECK(DiagContains("FTL-MA-05"));
    }
    for (int trial = 0; trial < 100; ++trial) {
        const Vec3 a{rng.Signed() * 2.0f, rng.Signed() * 2.0f, rng.Signed() * 2.0f};
        const Vec3 b{rng.Signed() * 2.0f, rng.Signed() * 2.0f, rng.Signed() * 2.0f};
        const Vec3 c{rng.Signed() * 2.0f, rng.Signed() * 2.0f, rng.Signed() * 2.0f};
        const Vec3 p{rng.Signed() * 3.0f, rng.Signed() * 3.0f, rng.Signed() * 3.0f};
        if (LengthSq(Cross(b - a, c - a)) <= 1e-6f) {
            continue;
        }
        const Vec3 got = ClosestPointOnTriangle(p, a, b, c);
        const double refDist = ClosestPointTriangleDoubleRef(ToD(p), ToD(a), ToD(b), ToD(c));
        CHECK(NearD(static_cast<double>(LengthSq(p - got)), refDist,
                    1e-4 + 1e-4 * refDist));
    }

    // Barycentric coordinates.
    const Vec3 triBary = Barycentric({0.25f, 0.25f, 0.0f}, tri.a, tri.b, tri.c);
    CHECK(NearF(triBary.x, 0.5f, 1e-5f) && NearF(triBary.y, 0.25f, 1e-5f) &&
          NearF(triBary.z, 0.25f, 1e-5f));
    const Vec3 outsideBary = Barycentric({2.0f, -1.0f, 0.0f}, tri.a, tri.b, tri.c);
    CHECK(NearF(outsideBary.x + outsideBary.y + outsideBary.z, 1.0f, 1e-5f));
    const Vec3 vertexBary = Barycentric(tri.c, tri.a, tri.b, tri.c);
    CHECK(NearF(vertexBary.x, 0.0f, 1e-5f) && NearF(vertexBary.y, 0.0f, 1e-5f) &&
          NearF(vertexBary.z, 1.0f, 1e-5f));
    ResetDiag();
    const Vec3 degenerateBary = Barycentric({0.0f, 0.0f, 0.0f}, degenerateTri.a, degenerateTri.b,
                                            degenerateTri.c);
    CHECK(degenerateBary.x < 0.0f && degenerateBary.y < 0.0f && degenerateBary.z < 0.0f);
    if constexpr (diag::IsCompiledIn()) {
        CHECK(DiagContains("FTL-MA-05"));
    }
    diag::ResetStats();
}

void TestFrustumAndSat() {
    SetupDiag();

    const float fov = 1.0f;
    const float aspect = 1.5f;
    const float nearPlane = 0.1f;
    const float farPlane = 50.0f;
    const Mat4 view = LookAt({0.0f, 0.0f, 0.0f}, {0.0f, 0.0f, -1.0f}, {0.0f, 1.0f, 0.0f});
    const Mat4 proj = PerspectiveReverseZ(fov, aspect, nearPlane, farPlane);
    const Mat4 viewProj = proj * view;
    const Frustum frustum = Frustum::FromViewProj(viewProj);
    CHECK(frustum[FrustumPlane::Near].normal.z < 0.0f);
    CHECK(NearF(frustum[FrustumPlane::Far].normal.z, 1.0f, 1e-5f));
    for (int i = 0; i < 6; ++i) {
        CHECK(NearF(Length(frustum.planes[i].normal), 1.0f, 1e-5f));
        const Vec3 insidePoint{0.0f, 0.0f, -5.0f};
        CHECK(frustum.planes[i].SignedDistance(insidePoint) >= 0.0f);
    }
    const Aabb insideBox{{-0.2f, -0.2f, -5.2f}, {0.2f, 0.2f, -4.8f}};
    CHECK(IntersectAabb(frustum, insideBox) == Containment::Inside);
    CHECK(Intersects(frustum, insideBox));
    const Aabb behindBox{{-0.2f, -0.2f, 0.2f}, {0.2f, 0.2f, 1.0f}};
    CHECK(IntersectAabb(frustum, behindBox) == Containment::Outside);
    const Aabb beyondFarBox{{-0.2f, -0.2f, -60.0f}, {0.2f, 0.2f, -55.0f}};
    CHECK(IntersectAabb(frustum, beyondFarBox) == Containment::Outside);
    const float halfWidthAt5 = 5.0f * std::tan(fov * 0.5f) * aspect;
    const float halfHeightAt5 = 5.0f * std::tan(fov * 0.5f);
    const Aabb partlyBox{{halfWidthAt5 + 2.0f, -0.5f, -5.5f}, {halfWidthAt5 + 5.0f, 0.5f, -4.5f}};
    CHECK(IntersectAabb(frustum, partlyBox) == Containment::Outside ||
          IntersectAabb(frustum, partlyBox) == Containment::Intersect);
    const Aabb straddleBox{{halfWidthAt5 - 0.5f, -0.5f, -5.5f},
                           {halfWidthAt5 + 0.5f, 0.5f, -4.5f}};
    CHECK(IntersectAabb(frustum, straddleBox) == Containment::Intersect);
    const Aabb farRightBox{{halfWidthAt5 + 2.0f, -0.2f, -5.1f},
                           {halfWidthAt5 + 3.0f, 0.2f, -4.9f}};
    CHECK(IntersectAabb(frustum, farRightBox) == Containment::Outside);
    const Aabb aboveBox{{-0.2f, halfHeightAt5 + 1.0f, -5.1f},
                        {0.2f, halfHeightAt5 + 2.0f, -4.9f}};
    CHECK(IntersectAabb(frustum, aboveBox) == Containment::Outside);
    CHECK(!Intersects(frustum, aboveBox));

    // Infinite reverse-Z frustum.
    const Frustum infFrustum = Frustum::FromViewProj(
        PerspectiveReverseZInfinite(fov, aspect, nearPlane) * view);
    CHECK(IntersectAabb(infFrustum, Aabb{{-0.2f, -0.2f, -5000.0f}, {0.2f, 0.2f, -4999.0f}}) ==
          Containment::Inside);
    CHECK(IntersectAabb(infFrustum, Aabb{{-0.2f, -0.2f, 0.2f}, {0.2f, 0.2f, 1.0f}}) ==
          Containment::Outside);

    // Non-reverse OpenGL clip branch.
    const float f = 1.0f / std::tan(fov * 0.5f);
    Mat4 glProj{};
    glProj(0, 0) = f / aspect;
    glProj(1, 1) = f;
    glProj(2, 2) = (farPlane + nearPlane) / (nearPlane - farPlane);
    glProj(2, 3) = (2.0f * farPlane * nearPlane) / (nearPlane - farPlane);
    glProj(3, 2) = -1.0f;
    const Frustum glFrustum = Frustum::FromViewProj(glProj * view, false);
    CHECK(IntersectAabb(glFrustum, insideBox) == Containment::Inside);
    CHECK(IntersectAabb(glFrustum, behindBox) == Containment::Outside);
    CHECK(IntersectAabb(glFrustum, beyondFarBox) == Containment::Outside);

    // SAT OBB-OBB.
    const Obb a{{0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, Mat3::Identity()};
    const Obb b{{1.5f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, Mat3::Identity()};
    SatResult sat = ObbObb(a, b);
    CHECK(sat.intersects);
    CHECK(NearF(sat.penetration, 0.5f, 1e-5f));
    CHECK(NearVec(sat.normal, {1.0f, 0.0f, 0.0f}, 1e-5f));
    const Obb c{{3.5f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, Mat3::Identity()};
    CHECK(!ObbObb(a, c).intersects);
    const Obb touching{{2.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, Mat3::Identity()};
    sat = ObbObb(a, touching);
    CHECK(sat.intersects && NearF(sat.penetration, 0.0f, 2e-5f));
    const Obb contained{{0.2f, 0.1f, -0.3f}, {0.25f, 0.25f, 0.25f}, Mat3::Identity()};
    sat = ObbObb(a, contained);
    CHECK(sat.intersects);
    CHECK(NearF(sat.penetration, 0.95f, 1e-5f));
    sat = ObbObb(a, b);
    const Obb movedB = Obb{b.center + sat.normal * (sat.penetration + 1e-3f), b.halfExtents,
                           b.axes};
    CHECK(!ObbObb(a, movedB).intersects);
    const Obb movedPartial = Obb{b.center + sat.normal * (sat.penetration - 0.05f),
                                 b.halfExtents, b.axes};
    CHECK(ObbObb(a, movedPartial).intersects);

    const Mat3 rotZ = RodriguesMatrix({0.0f, 0.0f, 1.0f}, kQuarterPi);
    const Obb rotated{{1.2f, 0.3f, 0.0f}, {1.0f, 1.0f, 1.0f}, rotZ};
    sat = ObbObb(a, rotated);
    const DSatResult ref = SatDoubleRef(a, rotated);
    CHECK(sat.intersects == ref.intersects);
    if (sat.intersects) {
        CHECK(NearD(static_cast<double>(sat.penetration), ref.penetration,
                    2e-4 + 2e-4 * ref.penetration));
        CHECK(NearF(Length(sat.normal), 1.0f, 1e-4f));
        const Obb separated = Obb{rotated.center + sat.normal * (sat.penetration + 1e-3f),
                                  rotated.halfExtents, rotated.axes};
        CHECK(!ObbObb(a, separated).intersects);
    }

    Rng rng(0x51a0u);
    int overlapCount = 0;
    for (int trial = 0; trial < 240; ++trial) {
        const Quat qa = NormQuat(FromAxisAngle({rng.Signed() + 0.1f, rng.Signed() + 0.1f,
                                                rng.Signed() + 0.1f},
                                               rng.Signed() * 3.0f));
        const Quat qb = NormQuat(FromAxisAngle({rng.Signed() + 0.1f, rng.Signed() + 0.1f,
                                                rng.Signed() + 0.1f},
                                               rng.Signed() * 3.0f));
        const Obb oa{{rng.Signed() * 1.5f, rng.Signed() * 1.5f, rng.Signed() * 1.5f},
                     {rng.Unit() * 1.5f + 0.1f, rng.Unit() * 1.5f + 0.1f,
                      rng.Unit() * 1.5f + 0.1f},
                     FromQuat(qa)};
        const Obb ob{{rng.Signed() * 2.5f, rng.Signed() * 2.5f, rng.Signed() * 2.5f},
                     {rng.Unit() * 1.5f + 0.1f, rng.Unit() * 1.5f + 0.1f,
                      rng.Unit() * 1.5f + 0.1f},
                     FromQuat(qb)};
        const SatResult got = ObbObb(oa, ob);
        const DSatResult dref = SatDoubleRef(oa, ob);
        CHECK(got.intersects == dref.intersects);
        if (got.intersects) {
            ++overlapCount;
            CHECK(got.penetration >= 0.0f);
            CHECK(NearF(Length(got.normal), 1.0f, 1e-4f));
            if (got.penetration > 2e-5f) {
                const Obb moved{ob.center + got.normal * (got.penetration + 2e-3f),
                                ob.halfExtents, ob.axes};
                CHECK(!ObbObb(oa, moved).intersects);
            }
        }
    }
    CHECK(overlapCount > 20);

    ResetDiag();
    const Obb badAxes{{0.0f, 0.0f, 0.0f}, {1.0f, 1.0f, 1.0f}, Mat3::Zero()};
    CHECK(!ObbObb(a, badAxes).intersects);
    if constexpr (diag::IsCompiledIn()) {
        CHECK(DiagContains("FTL-MA-09"));
    }
    diag::ResetStats();
}

void TestBatchGeometry() {
    SetupDiag();
    static_assert(alignof(AabbBatch) == 32, "AabbBatch alignment");
    static_assert(alignof(TriangleBatch) == 32, "TriangleBatch alignment");
    static_assert(alignof(RayAabbResultBatch) == 32, "RayAabbResultBatch alignment");
    static_assert(alignof(RayTriangleResultBatch) == 32, "RayTriangleResultBatch alignment");

    Rng rng(0xba7cu);
    constexpr int kCount = 13;
    Ray rays[kCount];
    Aabb boxes[kCount];
    Triangle triangles[kCount];
    for (int i = 0; i < kCount; ++i) {
        Vec3 origin{rng.Signed() * 5.0f, rng.Signed() * 5.0f, rng.Signed() * 5.0f};
        Vec3 direction{rng.Signed(), rng.Signed(), rng.Signed()};
        if (i == 2) {
            origin = Vec3{0.2f, 0.2f, 2.0f};
            direction = Vec3{0.0f, 0.0f, -1.0f};
        } else if (i == 4) {
            direction = Vec3{0.0f, 0.0f, 0.0f};
        } else if (i == 5) {
            origin.x = core::QuietNaN();
        } else if (i == 8) {
            direction = Vec3{0.0f, 0.0f, 0.0f};
        } else if (i == 10) {
            origin = Vec3{0.0f, 0.0f, 0.0f};
            direction = Vec3{0.0f, 0.0f, -1.0f};
        }
        if (IsZero(direction) && i != 4 && i != 8) {
            direction.x = 1.0f;
        }
        rays[i] = Ray{origin, direction};
        boxes[i] = Aabb{Vec3{-1.0f, -1.0f, -1.0f}, Vec3{1.0f, 1.0f, 1.0f}};
        if (i == 6) {
            boxes[i] = Aabb{Vec3{2.0f, 2.0f, 2.0f}, Vec3{1.0f, 1.0f, 1.0f}};
        } else if (i == 7) {
            boxes[i] = Aabb{Vec3{2.0f, 2.0f, 2.0f}, Vec3{1.0f, 1.0f, 1.0f}};
        }
        triangles[i] = Triangle{Vec3{0.0f, 0.0f, 0.0f}, Vec3{1.0f, 0.0f, 0.0f},
                               Vec3{0.0f, 1.0f, 0.0f}};
        if (i == 4) {
            triangles[i] = Triangle{Vec3{0.0f, 0.0f, 0.0f}, Vec3{1.0f, 0.0f, 0.0f},
                                    Vec3{2.0f, 0.0f, 0.0f}};
        } else if (i == 11) {
            triangles[i] = Triangle{Vec3{2.0f, 2.0f, 0.0f}, Vec3{3.0f, 2.0f, 0.0f},
                                    Vec3{2.0f, 3.0f, 0.0f}};
        }
    }

    RayInterval batchAabb[kCount];
    RayTriangleHit batchTri[kCount];
    RayTriangleHit batchTriCull[kCount];
    RayAabbBatch(rays, boxes, batchAabb, kCount);
    RayTriangleBatch(rays, triangles, batchTri, false, kCount);
    RayTriangleBatch(rays, triangles, batchTriCull, true, kCount);
    for (int i = 0; i < kCount; ++i) {
        const RayInterval expected = RayAabb(rays[i], boxes[i]);
        CHECK(batchAabb[i].hit == expected.hit);
        if (expected.hit) {
            CHECK(NearF(batchAabb[i].tNear, expected.tNear, 1e-5f));
            CHECK(NearF(batchAabb[i].tFar, expected.tFar, 1e-5f));
        }
        const RayTriangleHit expectedTri = RayTriangle(rays[i], triangles[i], false);
        CHECK(batchTri[i].hit == expectedTri.hit);
        const RayTriangleHit expectedCull = RayTriangle(rays[i], triangles[i], true);
        CHECK(batchTriCull[i].hit == expectedCull.hit);
        if (expectedTri.hit) {
            CHECK(NearF(batchTri[i].t, expectedTri.t, 1e-5f));
            CHECK(NearF(batchTri[i].u, expectedTri.u, 1e-5f));
            CHECK(NearF(batchTri[i].v, expectedTri.v, 1e-5f));
        }
        if (expectedCull.hit) {
            CHECK(NearF(batchTriCull[i].t, expectedCull.t, 1e-5f));
            CHECK(NearF(batchTriCull[i].u, expectedCull.u, 1e-5f));
            CHECK(NearF(batchTriCull[i].v, expectedCull.v, 1e-5f));
        }
    }

    // Direct scalar/AVX2 namespace kernels vs scalar reference and aliases.
    RayBatch rayBlock{};
    AabbBatch boxBlock{};
    TriangleBatch triBlock{};
    for (int lane = 0; lane < 8; ++lane) {
        const int source = (lane * 2) % kCount;
        rayBlock.Set(static_cast<Size>(lane), rays[source].origin, rays[source].direction);
        boxBlock.Set(static_cast<Size>(lane), boxes[source]);
        triBlock.Set(static_cast<Size>(lane), triangles[source]);
    }
    const auto sameAabb = [](const RayAabbResultBatch& lhs, const RayAabbResultBatch& rhs,
                             float eps) noexcept {
        if (lhs.hitMask != rhs.hitMask) {
            return false;
        }
        for (int lane = 0; lane < 8; ++lane) {
            if (!NearF(lhs.tNear[lane], rhs.tNear[lane], eps) ||
                !NearF(lhs.tFar[lane], rhs.tFar[lane], eps)) {
                return false;
            }
        }
        return true;
    };
    const auto sameTri = [](const RayTriangleResultBatch& lhs, const RayTriangleResultBatch& rhs,
                            float eps) noexcept {
        if (lhs.hitMask != rhs.hitMask) {
            return false;
        }
        for (int lane = 0; lane < 8; ++lane) {
            if (!NearF(lhs.t[lane], rhs.t[lane], eps) ||
                !NearF(lhs.u[lane], rhs.u[lane], eps) ||
                !NearF(lhs.v[lane], rhs.v[lane], eps)) {
                return false;
            }
        }
        return true;
    };

    RayAabbResultBatch scalarAabb{};
    RayAabbResultBatch scalarDirectAabb{};
    geo::Simd::Scalar::RayAabb8(rayBlock, boxBlock, scalarAabb);
    ftl::ma::scalar::RayAabb8(rayBlock, boxBlock, scalarDirectAabb);
    CHECK(sameAabb(scalarAabb, scalarDirectAabb, 0.0f));
    const bool directAvx2 = Avx2DirectCallable();
    if (directAvx2) {
        RayAabbResultBatch avx2Aabb{};
        RayAabbResultBatch avx2DirectAabb{};
        geo::Simd::Avx2::RayAabb8(rayBlock, boxBlock, avx2Aabb);
        ftl::ma::avx2::RayAabb8(rayBlock, boxBlock, avx2DirectAabb);
        CHECK(sameAabb(avx2Aabb, avx2DirectAabb, 0.0f));
        CHECK(scalarAabb.hitMask == avx2Aabb.hitMask);
        for (int lane = 0; lane < 8; ++lane) {
            if ((scalarAabb.hitMask >> static_cast<unsigned>(lane)) & 1u) {
                CHECK(NearF(scalarAabb.tNear[lane], avx2Aabb.tNear[lane], 1e-5f));
                CHECK(NearF(scalarAabb.tFar[lane], avx2Aabb.tFar[lane], 1e-5f));
            }
        }
    }

    RayTriangleResultBatch scalarTri{};
    RayTriangleResultBatch scalarDirectTri{};
    for (int cull = 0; cull < 2; ++cull) {
        geo::Simd::Scalar::RayTriangle8(rayBlock, triBlock, cull != 0, scalarTri);
        ftl::ma::scalar::RayTriangle8(rayBlock, triBlock, cull != 0, scalarDirectTri);
        CHECK(sameTri(scalarTri, scalarDirectTri, 0.0f));
        if (directAvx2) {
            RayTriangleResultBatch avx2Tri{};
            RayTriangleResultBatch avx2DirectTri{};
            geo::Simd::Avx2::RayTriangle8(rayBlock, triBlock, cull != 0, avx2Tri);
            ftl::ma::avx2::RayTriangle8(rayBlock, triBlock, cull != 0, avx2DirectTri);
            CHECK(sameTri(avx2Tri, avx2DirectTri, 0.0f));
            CHECK(scalarTri.hitMask == avx2Tri.hitMask);
            for (int lane = 0; lane < 8; ++lane) {
                if ((scalarTri.hitMask >> static_cast<unsigned>(lane)) & 1u) {
                    CHECK(NearF(scalarTri.t[lane], avx2Tri.t[lane], 1e-5f));
                    CHECK(NearF(scalarTri.u[lane], avx2Tri.u[lane], 1e-5f));
                    CHECK(NearF(scalarTri.v[lane], avx2Tri.v[lane], 1e-5f));
                }
            }
        }
    }
    CHECK(geo::Simd::HasAvx2() == Simd::HasAvx2());
    CHECK(geo::Simd::Avx2::Available() == Simd::Avx2::Available());

    // Null pointer with non-zero count emits a batch warning.
    ResetDiag();
    RayAabbBatch(nullptr, boxes, batchAabb, 3);
    if constexpr (diag::IsCompiledIn()) {
        CHECK(DiagContains("FTL-MA-10"));
    }
    diag::ResetStats();
}

void TestCoreSimdBatches() {
    SetupDiag();
    Rng rng(0x51d0u);
    Vec3Batch a{};
    Vec3Batch b{};
    Vec3Batch points{};
    Mat4Batch matrices{};
    for (int lane = 0; lane < 8; ++lane) {
        Vec3 va{rng.Signed() * 3.0f, rng.Signed() * 3.0f, rng.Signed() * 3.0f};
        Vec3 vb{rng.Signed() * 3.0f, rng.Signed() * 3.0f, rng.Signed() * 3.0f};
        if (lane == 1) {
            va = Vec3{0.0f, 0.0f, 0.0f};
        } else if (lane == 2) {
            va = Vec3{1e-25f, 0.0f, 0.0f};
        } else if (lane == 3) {
            va.x = core::QuietNaN();
        }
        a.Set(static_cast<Size>(lane), va);
        b.Set(static_cast<Size>(lane), vb);
        points.Set(static_cast<Size>(lane),
                   Vec3{rng.Signed() * 4.0f, rng.Signed() * 4.0f, rng.Signed() * 4.0f});
        const Quat q = NormQuat(FromEulerXYZ(rng.Signed() * 2.0f, rng.Signed() * 1.3f,
                                             rng.Signed() * 2.0f));
        const Mat4 matrix = Mat4::Translate({rng.Signed() * 2.0f, rng.Signed() * 2.0f,
                                             rng.Signed() * 2.0f}) *
                            Mat4::Rotate(q) *
                            Mat4::Scale({rng.Unit() * 2.0f + 0.5f, rng.Unit() * 2.0f + 0.5f,
                                         rng.Unit() * 2.0f + 0.5f});
        matrices.Set(static_cast<Size>(lane), matrix);
    }
    const bool directAvx2 = Avx2DirectCallable();

    // Dot8: Simd::Scalar, ftl::ma::scalar, Simd::Avx2, ftl::ma::avx2.
    float dotS[8] = {};
    float dotScalar[8] = {};
    float dotA[8] = {};
    float dotAlias[8] = {};
    Simd::Scalar::Dot8(a, b, dotS);
    ftl::ma::scalar::Dot8(a, b, dotScalar);
    CHECK(std::memcmp(dotS, dotScalar, sizeof(dotS)) == 0);
    if (directAvx2) {
        Simd::Avx2::Dot8(a, b, dotA);
        ftl::ma::avx2::Dot8(a, b, dotAlias);
        CHECK(std::memcmp(dotA, dotAlias, sizeof(dotA)) == 0);
    }
    for (int lane = 0; lane < 8; ++lane) {
        if (lane == 3) {
            CHECK(IsNan(dotS[lane]));
            if (directAvx2) {
                CHECK(IsNan(dotA[lane]));
            }
        } else {
            const double expected = DDot(ToD(a.Get(static_cast<Size>(lane))),
                                         ToD(b.Get(static_cast<Size>(lane))));
            CHECK(NearD(static_cast<double>(dotS[lane]), expected, 1e-4));
            if (directAvx2) {
                CHECK(NearF(dotA[lane], dotS[lane], 1e-5f));
            }
        }
    }

    // Cross8.
    Vec3Batch crossS{};
    Vec3Batch crossScalar{};
    Vec3Batch crossA{};
    Vec3Batch crossAlias{};
    Simd::Scalar::Cross8(a, b, crossS);
    ftl::ma::scalar::Cross8(a, b, crossScalar);
    CHECK(SameVecBatch(crossS, crossScalar));
    if (directAvx2) {
        Simd::Avx2::Cross8(a, b, crossA);
        ftl::ma::avx2::Cross8(a, b, crossAlias);
        CHECK(SameVecBatch(crossA, crossAlias));
    }
    for (int lane = 0; lane < 8; ++lane) {
        const Vec3 expected = crossS.Get(static_cast<Size>(lane));
        const Vec3 got = directAvx2 ? crossA.Get(static_cast<Size>(lane)) : expected;
        if (lane == 3) {
            CHECK(NearF(got.x, expected.x, 1e-5f));
            CHECK(IsNan(got.y) && IsNan(expected.y));
            CHECK(IsNan(got.z) && IsNan(expected.z));
        } else {
            CHECK(NearVec(got, expected, 1e-5f));
            const Vec3 ref = FromD(DCross(ToD(a.Get(static_cast<Size>(lane))),
                                          ToD(b.Get(static_cast<Size>(lane)))));
            CHECK(NearVec(expected, ref, 1e-5f));
        }
    }

    // Normalize8.
    Vec3Batch normS{};
    Vec3Batch normScalar{};
    Vec3Batch normA{};
    Vec3Batch normAlias{};
    Simd::Scalar::Normalize8(a, normS);
    ftl::ma::scalar::Normalize8(a, normScalar);
    CHECK(SameVecBatch(normS, normScalar));
    if (directAvx2) {
        Simd::Avx2::Normalize8(a, normA);
        ftl::ma::avx2::Normalize8(a, normAlias);
        CHECK(SameVecBatch(normA, normAlias));
    }
    for (int lane = 0; lane < 8; ++lane) {
        const Vec3 expected = normS.Get(static_cast<Size>(lane));
        const Vec3 got = directAvx2 ? normA.Get(static_cast<Size>(lane)) : expected;
        if (lane == 1 || lane == 2 || lane == 3) {
            CHECK(IsZero(expected) && IsZero(got));
        } else {
            CHECK(NearVec(got, expected, 1e-5f));
            CHECK(NearF(Length(expected), 1.0f, 1e-5f));
        }
    }

    // TransformPoints8.
    Vec3Batch transformS{};
    Vec3Batch transformScalar{};
    Vec3Batch transformA{};
    Vec3Batch transformAlias{};
    Simd::Scalar::TransformPoints8(matrices, points, transformS);
    ftl::ma::scalar::TransformPoints8(matrices, points, transformScalar);
    CHECK(SameVecBatch(transformS, transformScalar));
    if (directAvx2) {
        Simd::Avx2::TransformPoints8(matrices, points, transformA);
        ftl::ma::avx2::TransformPoints8(matrices, points, transformAlias);
        CHECK(SameVecBatch(transformA, transformAlias));
    }
    for (int lane = 0; lane < 8; ++lane) {
        const Size idx = static_cast<Size>(lane);
        const Vec3 expected = transformS.Get(idx);
        const Vec3 got = directAvx2 ? transformA.Get(idx) : expected;
        CHECK(NearVec(got, expected, 1e-4f));
        CHECK(NearVec(expected,
                      FromD(DTransformPoint(ToD(matrices.Get(idx)), ToD(points.Get(idx)))),
                      2e-4f));
    }

    // TransformPointsBroadcast8.
    const Mat4 broadcast = matrices.Get(0);
    Vec3Batch broadcastS{};
    Vec3Batch broadcastScalar{};
    Vec3Batch broadcastA{};
    Vec3Batch broadcastAlias{};
    Simd::Scalar::TransformPointsBroadcast8(broadcast, points, broadcastS);
    ftl::ma::scalar::TransformPointsBroadcast8(broadcast, points, broadcastScalar);
    CHECK(SameVecBatch(broadcastS, broadcastScalar));
    if (directAvx2) {
        Simd::Avx2::TransformPointsBroadcast8(broadcast, points, broadcastA);
        ftl::ma::avx2::TransformPointsBroadcast8(broadcast, points, broadcastAlias);
        CHECK(SameVecBatch(broadcastA, broadcastAlias));
    }
    for (int lane = 0; lane < 8; ++lane) {
        const Size idx = static_cast<Size>(lane);
        const Vec3 expected = broadcastS.Get(idx);
        const Vec3 got = directAvx2 ? broadcastA.Get(idx) : expected;
        CHECK(NearVec(got, expected, 1e-4f));
        CHECK(NearVec(expected, TransformPoint(broadcast, points.Get(idx)), 1e-4f));
    }

    // Mat4Multiply8.
    Mat4Batch second{};
    Mat4Batch mulS{};
    Mat4Batch mulScalar{};
    Mat4Batch mulA{};
    Mat4Batch mulAlias{};
    for (int lane = 0; lane < 8; ++lane) {
        second.Set(static_cast<Size>(lane),
                   Mat4::Translate({rng.Signed() * 2.0f, rng.Signed() * 2.0f,
                                    rng.Signed() * 2.0f}) *
                       Mat4::Rotate(FromAxisAngle({rng.Signed() + 0.1f, rng.Signed() + 0.1f,
                                                   rng.Signed() + 0.1f},
                                                  rng.Signed() * 2.0f)));
    }
    Simd::Scalar::Mat4Multiply8(matrices, second, mulS);
    ftl::ma::scalar::Mat4Multiply8(matrices, second, mulScalar);
    CHECK(SameMat4Batch(mulS, mulScalar));
    if (directAvx2) {
        Simd::Avx2::Mat4Multiply8(matrices, second, mulA);
        ftl::ma::avx2::Mat4Multiply8(matrices, second, mulAlias);
        CHECK(SameMat4Batch(mulA, mulAlias));
    }
    for (int lane = 0; lane < 8; ++lane) {
        const Size idx = static_cast<Size>(lane);
        const Mat4 expected = mulS.Get(idx);
        const Mat4 got = directAvx2 ? mulA.Get(idx) : expected;
        const Mat4 direct = matrices.Get(idx) * second.Get(idx);
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                CHECK(NearF(got(row, col), expected(row, col), 1e-4f));
                CHECK(NearF(expected(row, col), direct(row, col), 1e-4f));
            }
        }
    }

    // Runtime dispatch count handling and scalar tails.
    float runtimeDot[8] = {};
    Simd::Dot(a, b, runtimeDot, 5u);
    for (int lane = 0; lane < 5; ++lane) {
        CHECK(NearF(runtimeDot[lane], dotS[lane], 1e-5f) ||
              (lane == 3 && IsNan(runtimeDot[lane])));
    }
    CHECK(runtimeDot[7] == 0.0f);
    float runtimeDotFull[8] = {};
    Simd::Dot(a, b, runtimeDotFull, 8u);
    if (Simd::HasAvx2() && directAvx2) {
        CHECK(std::memcmp(runtimeDotFull, dotA, sizeof(runtimeDotFull)) == 0);
    } else {
        CHECK(std::memcmp(runtimeDotFull, dotS, sizeof(runtimeDotFull)) == 0);
    }
    Vec3Batch runtimeCross{};
    for (int lane = 0; lane < 8; ++lane) {
        runtimeCross.Set(static_cast<Size>(lane),
                         Vec3{777.0f, 777.0f, 777.0f});
    }
    Simd::Cross(a, b, runtimeCross, 3u);
    for (int lane = 0; lane < 3; ++lane) {
        CHECK(NearVec(runtimeCross.Get(static_cast<Size>(lane)),
                      crossS.Get(static_cast<Size>(lane)), 1e-4f));
    }
    CHECK(NearVec(runtimeCross.Get(5u), {777.0f, 777.0f, 777.0f}, 0.0f));
    Vec3Batch runtimeNorm{};
    Simd::Normalize(a, runtimeNorm, 4u);
    for (int lane = 0; lane < 4; ++lane) {
        CHECK(NearVec(runtimeNorm.Get(static_cast<Size>(lane)),
                      normS.Get(static_cast<Size>(lane)), 1e-4f));
    }
    Vec3Batch runtimeTransform{};
    Simd::TransformPoints(matrices, points, runtimeTransform, 7u);
    for (int lane = 0; lane < 7; ++lane) {
        CHECK(NearVec(runtimeTransform.Get(static_cast<Size>(lane)),
                      transformS.Get(static_cast<Size>(lane)), 1e-4f));
    }
    Vec3Batch runtimeBroadcast{};
    Simd::TransformPointsBroadcast(broadcast, points, runtimeBroadcast, 6u);
    for (int lane = 0; lane < 6; ++lane) {
        CHECK(NearVec(runtimeBroadcast.Get(static_cast<Size>(lane)),
                      broadcastS.Get(static_cast<Size>(lane)), 1e-4f));
    }
    Mat4Batch runtimeMul{};
    Simd::Mat4Multiply(matrices, second, runtimeMul, 8u);
    for (int lane = 0; lane < 8; ++lane) {
        const Size idx = static_cast<Size>(lane);
        const Mat4 expected = mulS.Get(idx);
        const Mat4 got = runtimeMul.Get(idx);
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                CHECK(NearF(got(row, col), expected(row, col), 1e-4f));
            }
        }
    }
    CHECK(Simd::BackendName() != nullptr);
    diag::ResetStats();
}

void TestSimdSelectors() {
    static_assert(FTL_MA_AVX2_COMPILED == 0 || FTL_MA_AVX2_COMPILED == 1,
                  "FTL_MA_AVX2_COMPILED must be 0 or 1");
    CHECK(Simd::Avx2Compiled() == (FTL_MA_AVX2_COMPILED != 0));
    CHECK(Simd::CpuSupportsAvx2() == ftl::ma::avx2::Available());
    CHECK(Simd::HasAvx2() ==
          (FTL_MA_AVX2_COMPILED != 0 && Simd::CpuSupportsAvx2()));
    CHECK(Simd::Scalar::Available());
    CHECK(ftl::ma::scalar::Available());
    CHECK(std::strcmp(Simd::BackendName(), Simd::HasAvx2() ? "avx2" : "scalar") == 0);
    CHECK(geo::Simd::HasAvx2() == Simd::HasAvx2());
    CHECK(geo::Simd::Avx2::Available() == Simd::Avx2::Available());
#if FTL_MA_FORCE_SCALAR
    CHECK(FTL_MA_AVX2_COMPILED == 0);
    CHECK(!Simd::HasAvx2());
    CHECK(std::strcmp(Simd::BackendName(), "scalar") == 0);
    CHECK(!ftl::ma::avx2::Available());
#endif
#if defined(FTL_MA_DISABLE_AVX2)
    CHECK(FTL_MA_AVX2_COMPILED == 0);
    CHECK(!Simd::HasAvx2());
    CHECK(std::strcmp(Simd::BackendName(), "scalar") == 0);
#endif
#if FTL_MA_FORCE_AVX2
    CHECK(Simd::HasAvx2() == Simd::CpuSupportsAvx2());
    CHECK(ftl::ma::avx2::Available() == Simd::CpuSupportsAvx2());
#endif
}

void TestAdversarialRegressions() {
    // 1. NormalizeSafe on huge finite inputs must normalize, not return zero.
    SetupDiag();
    ResetDiag();
    const float hugeValues[2] = {1e30f, std::numeric_limits<float>::max()};
    for (int hv = 0; hv < 2; ++hv) {
        const float h = hugeValues[hv];
        const Vec3 huge3{h, h * 0.5f, -h * 0.25f};
        Vec3 n3 = huge3;
        CHECK(NormalizeSafe(n3));
        CHECK(IsFinite(n3));
        CHECK(NearF(Length(n3), 1.0f, 1e-5f));
        const DVec3 ref3 = DNormalize(ToD(huge3));
        CHECK(NearVec(n3, FromD(ref3), 1e-4f));

        Vec2 n2{h, -h};
        CHECK(NormalizeSafe(n2));
        CHECK(NearF(Length(n2), 1.0f, 1e-5f));
        CHECK(NearF(n2.x, 0.70710678f, 1e-4f));
        CHECK(NearF(n2.y, -0.70710678f, 1e-4f));

        Vec4 n4{h, -h, h, h};
        CHECK(NormalizeSafe(n4));
        CHECK(NearF(Length(n4), 1.0f, 1e-5f));
        CHECK(NearF(n4.x, 0.5f, 1e-4f) && NearF(n4.y, -0.5f, 1e-4f) &&
              NearF(n4.z, 0.5f, 1e-4f) && NearF(n4.w, 0.5f, 1e-4f));

        Quat nq{h, h, 0.0f, 0.0f};
        CHECK(NormalizeSafe(nq));
        CHECK(IsFinite(nq.x) && IsFinite(nq.y) && IsFinite(nq.z) && IsFinite(nq.w));
        CHECK(NearF(Length(nq), 1.0f, 1e-5f));
        CHECK(NearF(nq.x, 0.70710678f, 1e-4f) && NearF(nq.y, 0.70710678f, 1e-4f));

        DualQuat ndq{Quat{h, h, h, h}, Quat{h, -h, 0.0f, 0.0f}};
        CHECK(NormalizeSafe(ndq));
        CHECK(IsFinite(ndq.Real.x) && IsFinite(ndq.Real.y) && IsFinite(ndq.Real.z) &&
              IsFinite(ndq.Real.w));
        CHECK(IsFinite(ndq.Dual.x) && IsFinite(ndq.Dual.y) && IsFinite(ndq.Dual.z) &&
              IsFinite(ndq.Dual.w));
        CHECK(NearF(Length(ndq.Real), 1.0f, 1e-5f));
        CHECK(NearF(Dot(ndq.Real, ndq.Dual), 0.0f, 1e-4f));
    }
    if constexpr (diag::IsCompiledIn()) {
        CHECK(gDiagCalls == 0);
    }

    // Scalar vs AVX2 Normalize8 consistency on huge finite lanes.
    Vec3Batch hugeBatch{};
    const Vec3 hugeLaneValues[8] = {
        Vec3{1e30f, 1e30f, 0.0f},
        Vec3{std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), 0.0f},
        Vec3{std::numeric_limits<float>::max(), 0.0f, 0.0f},
        Vec3{std::numeric_limits<float>::max(), -std::numeric_limits<float>::max(),
             std::numeric_limits<float>::max()},
        Vec3{-1e30f, 0.0f, 1e30f},
        Vec3{3.0f, 4.0f, 0.0f},
        Vec3{0.0f, 0.0f, 0.0f},
        Vec3{1e-25f, 0.0f, 0.0f}};
    for (int lane = 0; lane < 8; ++lane) {
        hugeBatch.Set(static_cast<Size>(lane), hugeLaneValues[lane]);
    }
    ResetDiag();
    Vec3Batch normScalar{};
    ftl::ma::scalar::Normalize8(hugeBatch, normScalar);
    for (int lane = 0; lane < 6; ++lane) {
        const Vec3 got = normScalar.Get(static_cast<Size>(lane));
        CHECK(IsFinite(got));
        CHECK(NearF(Length(got), 1.0f, 1e-5f));
        const Vec3 ref = FromD(DNormalize(ToD(hugeLaneValues[lane])));
        CHECK(NearVec(got, ref, 1e-4f));
    }
    CHECK(IsZero(normScalar.Get(6u)) && IsZero(normScalar.Get(7u)));
    ResetDiag();
    Vec3Batch normRuntime{};
    Simd::Normalize(hugeBatch, normRuntime, 8u);
    for (int lane = 0; lane < 8; ++lane) {
        CHECK(NearVec(normRuntime.Get(static_cast<Size>(lane)),
                      normScalar.Get(static_cast<Size>(lane)), 1e-5f));
    }
    if (Avx2DirectCallable()) {
        ResetDiag();
        Vec3Batch normAvx2{};
        ftl::ma::avx2::Normalize8(hugeBatch, normAvx2);
        for (int lane = 0; lane < 8; ++lane) {
            const Vec3 got = normAvx2.Get(static_cast<Size>(lane));
            CHECK(NearVec(got, normScalar.Get(static_cast<Size>(lane)), 1e-5f));
            if (lane < 6) {
                CHECK(IsFinite(got));
                CHECK(NearF(Length(got), 1.0f, 1e-5f));
            } else {
                CHECK(IsZero(got));
            }
        }
    }

    // 2. Tiny triangles, relative determinant/area checks and ray scale invariance.
    ResetDiag();
    const float tinyScale = 1e-5f;
    const Triangle tinyTri{Vec3{0.0f, 0.0f, 0.0f}, Vec3{tinyScale, 0.0f, 0.0f},
                           Vec3{0.0f, tinyScale, 0.0f}};
    const Vec3 tinyOrigin{tinyScale * 0.25f, tinyScale * 0.25f, 2.0f};
    const Ray tinyRay{tinyOrigin, Vec3{0.0f, 0.0f, -1.0f}};
    const RayTriangleHit tinyHit = RayTriangle(tinyRay, tinyTri, true);
    CHECK(tinyHit.hit);
    CHECK(NearF(tinyHit.t, 2.0f, 1e-4f));
    CHECK(NearF(tinyHit.u, 0.25f, 1e-4f));
    CHECK(NearF(tinyHit.v, 0.25f, 1e-4f));
    double refTinyT = 0.0;
    double refTinyU = 0.0;
    double refTinyV = 0.0;
    CHECK(RayTriangleDoubleRef(tinyRay, tinyTri, true, refTinyT, refTinyU, refTinyV));
    CHECK(NearD(static_cast<double>(tinyHit.t), refTinyT, 1e-5));
    CHECK(NearD(static_cast<double>(tinyHit.u), refTinyU, 1e-5));
    CHECK(NearD(static_cast<double>(tinyHit.v), refTinyV, 1e-5));
    const RayTriangleHit tinyBackCull = RayTriangle(
        Ray{{tinyScale * 0.25f, tinyScale * 0.25f, -2.0f}, {0.0f, 0.0f, 1.0f}}, tinyTri, true);
    CHECK(!tinyBackCull.hit);
    const RayTriangleHit tinyBackNoCull = RayTriangle(
        Ray{{tinyScale * 0.25f, tinyScale * 0.25f, -2.0f}, {0.0f, 0.0f, 1.0f}}, tinyTri, false);
    CHECK(tinyBackNoCull.hit && NearF(tinyBackNoCull.t, 2.0f, 1e-4f));
    if constexpr (diag::IsCompiledIn()) {
        CHECK(gDiagCalls == 0);
    }

    const float dirScales[8] = {1e-6f, 1e-5f, 1e-4f, 1e-3f, 1e-2f, 1.0f, 100.0f, 2000.0f};
    const float triScales[8] = {1e-5f, 1e-4f, 1e-3f, 1e-2f, 1e-1f, 1.0f, 10.0f, 100.0f};
    core::RayBatch tinyRayBatch{};
    TriangleBatch tinyTriBatch{};
    Ray tinyRays[8];
    Triangle tinyTris[8];
    for (int lane = 0; lane < 8; ++lane) {
        const float ts = triScales[lane];
        const Triangle triL{Vec3{0.0f, 0.0f, 0.0f}, Vec3{ts, 0.0f, 0.0f},
                            Vec3{0.0f, ts, 0.0f}};
        const Vec3 originL{ts * 0.25f, ts * 0.25f, 2.0f};
        const Vec3 dir{0.0f, 0.0f, -dirScales[lane]};
        tinyRays[lane] = Ray{originL, dir};
        tinyTris[lane] = triL;
        tinyRayBatch.Set(static_cast<Size>(lane), originL, dir);
        tinyTriBatch.Set(static_cast<Size>(lane), triL);
        const RayTriangleHit one = RayTriangle(tinyRays[lane], triL, true);
        CHECK(one.hit);
        double refT = 0.0;
        double refU = 0.0;
        double refV = 0.0;
        CHECK(RayTriangleDoubleRef(tinyRays[lane], triL, true, refT, refU, refV));
        CHECK(NearD(static_cast<double>(one.t), refT, 1e-4 + 1e-5 * DAbs(refT)));
        CHECK(NearF(one.u, 0.25f, 1e-4f));
        CHECK(NearF(one.v, 0.25f, 1e-4f));
        const Vec3 hitPoint = tinyRays[lane].At(one.t);
        CHECK(NearF(hitPoint.x, ts * 0.25f, 1e-5f * Max(1.0f, ts)));
        CHECK(NearF(hitPoint.y, ts * 0.25f, 1e-5f * Max(1.0f, ts)));
        CHECK(NearF(hitPoint.z, 0.0f, 1e-3f));
    }
    for (int cull = 0; cull < 2; ++cull) {
        RayTriangleResultBatch tinyScalarBatch{};
        ftl::ma::scalar::RayTriangle8(tinyRayBatch, tinyTriBatch, cull != 0, tinyScalarBatch);
        CHECK(tinyScalarBatch.hitMask == 0xffu);
        for (int lane = 0; lane < 8; ++lane) {
            const RayTriangleHit expected = RayTriangle(tinyRays[lane], tinyTris[lane], cull != 0);
            double refT = 0.0;
            double refU = 0.0;
            double refV = 0.0;
            CHECK(RayTriangleDoubleRef(tinyRays[lane], tinyTris[lane], cull != 0, refT, refU,
                                       refV));
            CHECK(NearD(static_cast<double>(tinyScalarBatch.t[lane]),
                        static_cast<double>(expected.t),
                        1e-4 + 1e-5 * DAbs(static_cast<double>(expected.t))));
            CHECK(NearD(static_cast<double>(tinyScalarBatch.t[lane]), refT,
                        1e-4 + 1e-5 * DAbs(refT)));
            CHECK(NearF(tinyScalarBatch.u[lane], 0.25f, 1e-4f));
            CHECK(NearF(tinyScalarBatch.v[lane], 0.25f, 1e-4f));
        }
        RayTriangleHit runtimeTinyOut[8];
        RayTriangleBatch(tinyRays, tinyTris, runtimeTinyOut, cull != 0, 8u);
        for (int lane = 0; lane < 8; ++lane) {
            CHECK(runtimeTinyOut[lane].hit);
            CHECK(NearD(static_cast<double>(runtimeTinyOut[lane].t),
                        static_cast<double>(tinyScalarBatch.t[lane]),
                        1e-4 + 1e-5 * DAbs(static_cast<double>(tinyScalarBatch.t[lane]))));
            CHECK(NearF(runtimeTinyOut[lane].u, 0.25f, 1e-4f));
            CHECK(NearF(runtimeTinyOut[lane].v, 0.25f, 1e-4f));
        }
        if (Avx2DirectCallable()) {
            RayTriangleResultBatch tinyAvx2Batch{};
            ftl::ma::avx2::RayTriangle8(tinyRayBatch, tinyTriBatch, cull != 0, tinyAvx2Batch);
            CHECK(tinyAvx2Batch.hitMask == 0xffu);
            for (int lane = 0; lane < 8; ++lane) {
                CHECK(NearD(static_cast<double>(tinyAvx2Batch.t[lane]),
                            static_cast<double>(tinyScalarBatch.t[lane]),
                            1e-4 + 1e-5 * DAbs(static_cast<double>(tinyScalarBatch.t[lane]))));
                CHECK(NearF(tinyAvx2Batch.u[lane], 0.25f, 1e-4f));
                CHECK(NearF(tinyAvx2Batch.v[lane], 0.25f, 1e-4f));
            }
        }
    }

    // Barycentric and ClosestPointOnTriangle on tiny triangles (no absolute eps).
    const Vec3 tinyInside{tinyScale * 0.25f, tinyScale * 0.25f, 0.0f};
    ResetDiag();
    const Vec3 tinyBary = Barycentric(tinyInside, tinyTri.a, tinyTri.b, tinyTri.c);
    CHECK(NearVec(tinyBary, {0.5f, 0.25f, 0.25f}, 1e-4f));
    const Vec3 tinyAbove{tinyScale * 0.25f, tinyScale * 0.25f, tinyScale};
    const Vec3 tinyClosest = ClosestPointOnTriangle(tinyAbove, tinyTri.a, tinyTri.b, tinyTri.c);
    CHECK(NearVec(tinyClosest, tinyInside, 1e-9f));
    const Vec3 tinyOutside{tinyScale * 2.0f, tinyScale * 2.0f, 0.0f};
    const Vec3 tinyClosestEdge =
        ClosestPointOnTriangle(tinyOutside, tinyTri.a, tinyTri.b, tinyTri.c);
    CHECK(NearVec(tinyClosestEdge, {tinyScale * 0.5f, tinyScale * 0.5f, 0.0f}, 1e-9f));
    const double refDist = ClosestPointTriangleDoubleRef(ToD(tinyOutside), ToD(tinyTri.a),
                                                         ToD(tinyTri.b), ToD(tinyTri.c));
    CHECK(NearD(static_cast<double>(LengthSq(tinyOutside - tinyClosestEdge)), refDist,
                1e-6 * (refDist + 1e-12)));
    if constexpr (diag::IsCompiledIn()) {
        CHECK(gDiagCalls == 0);
    }
    ResetDiag();
    const Vec3 tinyDegenerateBary = Barycentric(
        tinyInside, tinyTri.a, tinyTri.b, Vec3{tinyScale * 2.0f, 0.0f, 0.0f});
    CHECK(tinyDegenerateBary.x < 0.0f);
    if constexpr (diag::IsCompiledIn()) {
        CHECK(DiagContains("FTL-MA-05"));
    }

    // 3. Refract with huge finite eta: normal incidence finite, oblique TIR reflect.
    Vec3 refractOut{};
    for (int ev = 0; ev < 2; ++ev) {
        const float eta = ev == 0 ? 1e20f : std::numeric_limits<float>::max();
        CHECK(Refract({0.0f, 0.0f, -1.0f}, {0.0f, 0.0f, 1.0f}, eta, refractOut));
        CHECK(IsFinite(refractOut));
        CHECK(NearVec(refractOut, {0.0f, 0.0f, -1.0f}, 1e-5f));
        CHECK(NearF(Length(refractOut), 1.0f, 1e-5f));
        const Vec3 oblique = NormalizedOr({0.6f, 0.0f, -0.8f});
        CHECK(!Refract(oblique, {0.0f, 0.0f, 1.0f}, eta, refractOut));
        CHECK(IsFinite(refractOut));
        CHECK(NearVec(refractOut, Reflect(oblique, {0.0f, 0.0f, 1.0f}), 1e-5f));
        CHECK(NearF(Length(refractOut), 1.0f, 1e-5f));
    }
    diag::ResetStats();
}

void TestReReviewRegressions() {
    SetupDiag();

    // 1. DualQuat NormalizeSafe: huge finite dual stay finite; overflow rejects.
    const float huge = std::numeric_limits<float>::max();
    DualQuat dqHuge{Quat{0.6f, 0.8f, 0.0f, 0.0f}, Quat{huge, huge, 0.0f, 0.0f}};
    CHECK(NormalizeSafe(dqHuge));
    CHECK(IsFinite(dqHuge.Real.x) && IsFinite(dqHuge.Real.y) && IsFinite(dqHuge.Real.z) &&
          IsFinite(dqHuge.Real.w));
    CHECK(IsFinite(dqHuge.Dual.x) && IsFinite(dqHuge.Dual.y) && IsFinite(dqHuge.Dual.z) &&
          IsFinite(dqHuge.Dual.w));
    CHECK(NearF(Length(dqHuge.Real), 1.0f, 1e-5f));
    {
        const double rx = static_cast<double>(dqHuge.Real.x);
        const double ry = static_cast<double>(dqHuge.Real.y);
        const double rz = static_cast<double>(dqHuge.Real.z);
        const double rw = static_cast<double>(dqHuge.Real.w);
        const double dx = static_cast<double>(dqHuge.Dual.x);
        const double dy = static_cast<double>(dqHuge.Dual.y);
        const double dz = static_cast<double>(dqHuge.Dual.z);
        const double dw = static_cast<double>(dqHuge.Dual.w);
        const double dotRD = rx * dx + ry * dy + rz * dz + rw * dw;
        const double dualLen = DSqrt(dx * dx + dy * dy + dz * dz + dw * dw);
        CHECK(DAbs(dotRD) <= 1e-4 * dualLen + 1.0);
    }
    DualQuat dqOverflow{Quat{0.8f, -0.6f, 0.0f, 0.0f}, Quat{huge, huge, 0.0f, 0.0f}};
    ResetDiag();
    CHECK(!NormalizeSafe(dqOverflow));
    CHECK(dqOverflow.Real.x == 0.0f && dqOverflow.Real.y == 0.0f &&
          dqOverflow.Real.z == 0.0f && dqOverflow.Real.w == 1.0f);
    CHECK(dqOverflow.Dual.x == 0.0f && dqOverflow.Dual.y == 0.0f &&
          dqOverflow.Dual.z == 0.0f && dqOverflow.Dual.w == 0.0f);
    if constexpr (diag::IsCompiledIn()) {
        CHECK(DiagContains("FTL-MA-02"));
    }
    diag::ResetStats();

    // 2. Quat::Inverse: huge finite quaternions use double norm, not float overflow.
    const Quat hugeQ{1e30f, 0.0f, 0.0f, 0.0f};
    const Quat hugeInv = Inverse(hugeQ);
    CHECK(IsFinite(hugeInv.x) && IsFinite(hugeInv.y) && IsFinite(hugeInv.z) &&
          IsFinite(hugeInv.w));
    CHECK(hugeInv.x < 0.0f && hugeInv.x != 0.0f);
    CHECK(NearD(static_cast<double>(hugeInv.x), -1e-30, 2e-36));
    const Quat hugeProd = hugeQ * hugeInv;
    CHECK(NearF(hugeProd.w, 1.0f, 1e-5f));
    CHECK(NearF(hugeProd.x, 0.0f, 1e-5f));
    CHECK(NearF(hugeProd.y, 0.0f, 1e-5f));
    CHECK(NearF(hugeProd.z, 0.0f, 1e-5f));
    const Quat hugeMix{1e30f, -2e30f, 3e30f, -4e30f};
    const Quat hugeMixInv = Inverse(hugeMix);
    CHECK(IsFinite(hugeMixInv.x) && IsFinite(hugeMixInv.y) && IsFinite(hugeMixInv.z) &&
          IsFinite(hugeMixInv.w));
    const Quat hugeMixProd = hugeMix * hugeMixInv;
    CHECK(NearF(hugeMixProd.w, 1.0f, 2e-4f));
    CHECK(NearF(hugeMixProd.x, 0.0f, 2e-4f));
    CHECK(NearF(hugeMixProd.y, 0.0f, 2e-4f));
    CHECK(NearF(hugeMixProd.z, 0.0f, 2e-4f));
    const Quat tinyQ{1e-20f, 0.0f, 0.0f, 0.0f};
    const Quat tinyInv = Inverse(tinyQ);
    CHECK(IsFinite(tinyInv.x) && tinyInv.x != 0.0f);
    const Quat tinyProd = tinyQ * tinyInv;
    CHECK(NearF(tinyProd.w, 1.0f, 1e-5f));
    const Quat badQ{core::QuietNaN(), 0.0f, 0.0f, 1.0f};
    CHECK(Inverse(badQ).w == 1.0f && Inverse(Quat{0.0f, 0.0f, 0.0f, 0.0f}).w == 1.0f);

    // 3. RayTriangle large finite triangles / directions.
    ResetDiag();
    const Triangle hugeTri{Vec3{0.0f, 0.0f, 0.0f}, Vec3{1e20f, 0.0f, 0.0f},
                           Vec3{0.0f, 1e20f, 0.0f}};
    const Ray hugeRay{Vec3{2.5e19f, 2.5e19f, 2.0f}, Vec3{0.0f, 0.0f, -1.0f}};
    const RayTriangleHit hugeHit = RayTriangle(hugeRay, hugeTri, true);
    CHECK(hugeHit.hit);
    CHECK(NearF(hugeHit.t, 2.0f, 1e-4f));
    CHECK(NearF(hugeHit.u, 0.25f, 1e-4f));
    CHECK(NearF(hugeHit.v, 0.25f, 1e-4f));
    double hugeRefT = 0.0;
    double hugeRefU = 0.0;
    double hugeRefV = 0.0;
    CHECK(RayTriangleDoubleRef(hugeRay, hugeTri, true, hugeRefT, hugeRefU, hugeRefV));
    CHECK(NearD(static_cast<double>(hugeHit.t), hugeRefT, 1e-5));
    CHECK(NearD(static_cast<double>(hugeHit.u), hugeRefU, 1e-5));
    CHECK(NearD(static_cast<double>(hugeHit.v), hugeRefV, 1e-5));

    const Triangle longEdgeTri{Vec3{0.0f, 0.0f, 0.0f}, Vec3{1e10f, 0.0f, 0.0f},
                               Vec3{0.0f, 1e10f, 0.0f}};
    const Ray longEdgeRay{Vec3{2.5e9f, 2.5e9f, 2.0f}, Vec3{0.0f, 0.0f, -1e20f}};
    const RayTriangleHit longEdgeHit = RayTriangle(longEdgeRay, longEdgeTri, true);
    CHECK(longEdgeHit.hit);
    CHECK(IsFinite(longEdgeHit.t) && longEdgeHit.t > 0.0f);
    CHECK(NearF(longEdgeHit.u, 0.25f, 1e-4f));
    CHECK(NearF(longEdgeHit.v, 0.25f, 1e-4f));
    double longRefT = 0.0;
    double longRefU = 0.0;
    double longRefV = 0.0;
    CHECK(RayTriangleDoubleRef(longEdgeRay, longEdgeTri, true, longRefT, longRefU, longRefV));
    CHECK(NearD(static_cast<double>(longEdgeHit.t), longRefT, 1e-4 * DAbs(longRefT)));
    CHECK(longRefT > 0.0);
    if constexpr (diag::IsCompiledIn()) {
        CHECK(gDiagCalls == 0);
    }

    core::RayBatch largeRayBatch{};
    TriangleBatch largeTriBatch{};
    Ray largeRays[8];
    Triangle largeTris[8];
    double largeRefT[8];
    for (int lane = 0; lane < 8; ++lane) {
        if (lane < 4) {
            largeRays[lane] = hugeRay;
            largeTris[lane] = hugeTri;
        } else {
            const float dirMag = (lane == 4) ? 1e20f : (lane == 5 ? 1e10f : (lane == 6 ? 1e5f : 1.0f));
            largeRays[lane] =
                Ray{Vec3{2.5e9f, 2.5e9f, 2.0f}, Vec3{0.0f, 0.0f, -dirMag}};
            largeTris[lane] = longEdgeTri;
        }
        const Vec3 originL = largeRays[lane].origin;
        const Vec3 dirL = largeRays[lane].direction;
        largeRayBatch.Set(static_cast<Size>(lane), originL, dirL);
        largeTriBatch.Set(static_cast<Size>(lane), largeTris[lane]);
        double refT = 0.0;
        double refU = 0.0;
        double refV = 0.0;
        CHECK(RayTriangleDoubleRef(largeRays[lane], largeTris[lane], true, refT, refU, refV));
        largeRefT[lane] = refT;
    }
    for (int cull = 0; cull < 2; ++cull) {
        RayTriangleResultBatch largeScalar{};
        ftl::ma::scalar::RayTriangle8(largeRayBatch, largeTriBatch, cull != 0, largeScalar);
        CHECK(largeScalar.hitMask == 0xffu);
        for (int lane = 0; lane < 8; ++lane) {
            CHECK(NearD(static_cast<double>(largeScalar.t[lane]), largeRefT[lane],
                        1e-4 * DAbs(largeRefT[lane])));
            CHECK(NearF(largeScalar.u[lane], 0.25f, 1e-4f));
            CHECK(NearF(largeScalar.v[lane], 0.25f, 1e-4f));
        }
        RayTriangleHit largeRuntime[8];
        RayTriangleBatch(largeRays, largeTris, largeRuntime, cull != 0, 8u);
        for (int lane = 0; lane < 8; ++lane) {
            CHECK(largeRuntime[lane].hit);
            CHECK(NearD(static_cast<double>(largeRuntime[lane].t), largeRefT[lane],
                        1e-4 * DAbs(largeRefT[lane])));
            CHECK(NearF(largeRuntime[lane].u, 0.25f, 1e-4f));
            CHECK(NearF(largeRuntime[lane].v, 0.25f, 1e-4f));
        }
        if (Avx2DirectCallable()) {
            RayTriangleResultBatch largeAvx2{};
            ftl::ma::avx2::RayTriangle8(largeRayBatch, largeTriBatch, cull != 0, largeAvx2);
            CHECK(largeAvx2.hitMask == 0xffu);
            for (int lane = 0; lane < 8; ++lane) {
                CHECK(NearD(static_cast<double>(largeAvx2.t[lane]), largeRefT[lane],
                            1e-4 * DAbs(largeRefT[lane])));
                CHECK(NearF(largeAvx2.u[lane], 0.25f, 1e-4f));
                CHECK(NearF(largeAvx2.v[lane], 0.25f, 1e-4f));
            }
        }
    }

    // 3b. RayTriangle t > FLT_MAX matches scalar miss in AVX2 batch kernel.
    const Triangle unitTri{Vec3{0.0f, 0.0f, 0.0f}, Vec3{1.0f, 0.0f, 0.0f},
                           Vec3{0.0f, 1.0f, 0.0f}};
    const Ray overflowTRay{Vec3{0.25f, 0.25f, 1.0f}, Vec3{0.0f, 0.0f, -1e-40f}};
    CHECK(!RayTriangle(overflowTRay, unitTri, true).hit);
    const Ray normalTRay{Vec3{0.25f, 0.25f, 2.0f}, Vec3{0.0f, 0.0f, -1.0f}};
    core::RayBatch overflowRayBatch{};
    TriangleBatch overflowTriBatch{};
    Ray overflowRays[8];
    Triangle overflowTris[8];
    for (int lane = 0; lane < 8; ++lane) {
        const Ray rayL = (lane & 1) == 0 ? overflowTRay : normalTRay;
        overflowRays[lane] = rayL;
        overflowTris[lane] = unitTri;
        overflowRayBatch.Set(static_cast<Size>(lane), rayL.origin, rayL.direction);
        overflowTriBatch.Set(static_cast<Size>(lane), unitTri);
    }
    for (int cull = 0; cull < 2; ++cull) {
        RayTriangleResultBatch overflowScalar{};
        ftl::ma::scalar::RayTriangle8(overflowRayBatch, overflowTriBatch, cull != 0,
                                      overflowScalar);
        CHECK(overflowScalar.hitMask == 0xaau);
        for (int lane = 0; lane < 8; ++lane) {
            if ((lane & 1) == 0) {
                CHECK(overflowScalar.t[lane] == 0.0f);
                CHECK(overflowScalar.u[lane] == 0.0f && overflowScalar.v[lane] == 0.0f);
            } else {
                CHECK(NearF(overflowScalar.t[lane], 2.0f, 1e-5f));
                CHECK(NearF(overflowScalar.u[lane], 0.25f, 1e-5f));
                CHECK(NearF(overflowScalar.v[lane], 0.25f, 1e-5f));
            }
        }
        if (Avx2DirectCallable()) {
            RayTriangleResultBatch overflowAvx2{};
            ftl::ma::avx2::RayTriangle8(overflowRayBatch, overflowTriBatch, cull != 0,
                                        overflowAvx2);
            CHECK(overflowAvx2.hitMask == overflowScalar.hitMask);
            for (int lane = 0; lane < 8; ++lane) {
                CHECK(overflowAvx2.t[lane] == overflowScalar.t[lane] ||
                      NearF(overflowAvx2.t[lane], overflowScalar.t[lane], 1e-5f));
                CHECK(overflowAvx2.u[lane] == overflowScalar.u[lane] ||
                      NearF(overflowAvx2.u[lane], overflowScalar.u[lane], 1e-5f));
                CHECK(overflowAvx2.v[lane] == overflowScalar.v[lane] ||
                      NearF(overflowAvx2.v[lane], overflowScalar.v[lane], 1e-5f));
            }
        }
        RayTriangleHit overflowRuntime[8];
        RayTriangleBatch(overflowRays, overflowTris, overflowRuntime, cull != 0, 8u);
        for (int lane = 0; lane < 8; ++lane) {
            CHECK(overflowRuntime[lane].hit == ((lane & 1) != 0));
        }
    }

    // 4. RayAabb tiny finite direction at box face and NaN slab bounds.
    const Aabb unitBox{{-1.0f, -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}};
    const RayInterval faceOut = RayAabb(Ray{{1.0f, 0.0f, 0.0f}, {1e-40f, 0.0f, 0.0f}},
                                        unitBox);
    CHECK(faceOut.hit);
    CHECK(faceOut.tNear == 0.0f && faceOut.tFar == 0.0f);
    const RayInterval faceIn = RayAabb(Ray{{1.0f, 0.0f, 0.0f}, {-1e-40f, 0.0f, 0.0f}},
                                       unitBox);
    CHECK(faceIn.hit && faceIn.tNear == 0.0f &&
          faceIn.tFar == core::PositiveInfinity());
    const float subnormalDir = FltFromBits(1u);
    const RayInterval subFace = RayAabb(Ray{{1.0f, 0.0f, 0.0f}, {subnormalDir, 0.0f, 0.0f}},
                                        unitBox);
    CHECK(subFace.hit && subFace.tNear == 0.0f && subFace.tFar == 0.0f);
    const RayInterval cornerFace =
        RayAabb(Ray{{1.0f, 1.0f, 1.0f}, {1e-40f, 1e-40f, 1e-40f}}, unitBox);
    CHECK(cornerFace.hit && cornerFace.tNear == 0.0f && cornerFace.tFar == 0.0f);
    const Aabb nanBox{{core::QuietNaN(), -1.0f, -1.0f}, {1.0f, 1.0f, 1.0f}};
    ResetDiag();
    const RayInterval nanMiss = RayAabb(Ray{{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}}, nanBox);
    CHECK(!nanMiss.hit);
    if constexpr (diag::IsCompiledIn()) {
        CHECK(DiagContains("FTL-MA-09"));
    }

    const Ray aabbRaysFixed[8] = {
        Ray{{1.0f, 0.0f, 0.0f}, {1e-40f, 0.0f, 0.0f}},
        Ray{{1.0f, 0.0f, 0.0f}, {-1e-40f, 0.0f, 0.0f}},
        Ray{{1.0f, 0.0f, 0.0f}, {subnormalDir, 0.0f, 0.0f}},
        Ray{{1.0f, 1.0f, 1.0f}, {1e-40f, 1e-40f, 1e-40f}},
        Ray{{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}},
        Ray{{-2.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}},
        Ray{{0.0f, 0.0f, 0.0f}, {1e-40f, 0.0f, 0.0f}},
        Ray{{2.0f, 0.0f, 0.0f}, {1e-40f, 0.0f, 0.0f}}};
    const Aabb aabbBoxes[8] = {unitBox, unitBox, unitBox, unitBox,
                                nanBox, unitBox, unitBox, unitBox};
    core::RayBatch aabbRayBatch{};
    AabbBatch aabbBoxBatch{};
    for (int lane = 0; lane < 8; ++lane) {
        aabbRayBatch.Set(static_cast<Size>(lane), aabbRaysFixed[lane].origin,
                         aabbRaysFixed[lane].direction);
        aabbBoxBatch.Set(static_cast<Size>(lane), aabbBoxes[lane]);
    }
    RayInterval aabbRuntime[8];
    RayAabbBatch(aabbRaysFixed, aabbBoxes, aabbRuntime, 8u);
    RayAabbResultBatch aabbScalar{};
    ftl::ma::scalar::RayAabb8(aabbRayBatch, aabbBoxBatch, aabbScalar);
    const Uint32 expectedAabbMask = 0x6fu;
    CHECK(aabbScalar.hitMask == expectedAabbMask);
    CHECK(aabbScalar.tNear[0] == 0.0f && aabbScalar.tFar[0] == 0.0f);
    CHECK(aabbScalar.tNear[1] == 0.0f &&
          aabbScalar.tFar[1] == core::PositiveInfinity());
    CHECK(aabbScalar.tNear[2] == 0.0f && aabbScalar.tFar[2] == 0.0f);
    CHECK(aabbScalar.tNear[3] == 0.0f && aabbScalar.tFar[3] == 0.0f);
    CHECK(aabbScalar.tNear[5] == 1.0f && aabbScalar.tFar[5] == 3.0f);
    CHECK(aabbScalar.tNear[6] == 0.0f &&
          aabbScalar.tFar[6] == core::PositiveInfinity());
    for (int lane = 0; lane < 8; ++lane) {
        const bool runtimeHit = aabbRuntime[lane].hit;
        const bool scalarHit = ((aabbScalar.hitMask >> static_cast<unsigned>(lane)) & 1u) != 0u;
        CHECK(runtimeHit == scalarHit);
        if (scalarHit) {
            CHECK(aabbRuntime[lane].tNear == aabbScalar.tNear[lane] ||
                  NearF(aabbRuntime[lane].tNear, aabbScalar.tNear[lane], 1e-5f));
            CHECK(aabbRuntime[lane].tFar == aabbScalar.tFar[lane] ||
                  NearF(aabbRuntime[lane].tFar, aabbScalar.tFar[lane], 1e-5f));
        }
    }
    if (Avx2DirectCallable()) {
        RayAabbResultBatch aabbAvx2{};
        ftl::ma::avx2::RayAabb8(aabbRayBatch, aabbBoxBatch, aabbAvx2);
        CHECK(aabbAvx2.hitMask == expectedAabbMask);
        CHECK(aabbAvx2.tNear[0] == 0.0f && aabbAvx2.tFar[0] == 0.0f);
        CHECK(aabbAvx2.tNear[2] == 0.0f && aabbAvx2.tFar[2] == 0.0f);
        CHECK(aabbAvx2.tNear[3] == 0.0f && aabbAvx2.tFar[3] == 0.0f);
        CHECK(aabbAvx2.tNear[5] == 1.0f && aabbAvx2.tFar[5] == 3.0f);
        CHECK(aabbAvx2.tNear[1] == 0.0f &&
              aabbAvx2.tFar[1] == core::PositiveInfinity());
        CHECK(aabbAvx2.tNear[6] == 0.0f &&
              aabbAvx2.tFar[6] == core::PositiveInfinity());
        for (int lane = 0; lane < 8; ++lane) {
            CHECK(aabbAvx2.tNear[lane] == aabbScalar.tNear[lane] ||
                  NearF(aabbAvx2.tNear[lane], aabbScalar.tNear[lane], 1e-5f));
            CHECK(aabbAvx2.tFar[lane] == aabbScalar.tFar[lane] ||
                  NearF(aabbAvx2.tFar[lane], aabbScalar.tFar[lane], 1e-5f));
        }
    }
    diag::ResetStats();
}

} // namespace

int main() {
    TestBasicsAndDiagnostics();
    TestMatrices();
    TestQuaternions();
    TestMathApproximations();
    TestSimdSelectors();
    TestCoreSimdBatches();
    TestGeometryIntersections();
    TestFrustumAndSat();
    TestBatchGeometry();
    TestAdversarialRegressions();
    TestReReviewRegressions();
    std::printf("ftl math core+geo tests passed (%d checks)\n", gChecks);
    return 0;
}

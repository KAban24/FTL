#include "math/math.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

// Reuse the completed core/geo test suite in the same translation unit.
#define main FtlMathCoreGeoTestMain
#include "MathCoreGeoTest.cpp"
#undef main

namespace math_extra {

using ftl::Size;
using ftl::Uint32;
using ftl::Uint64;
using namespace ftl::ma;

double DAbs(double value) noexcept { return value < 0.0 ? -value : value; }
bool DNear(double a, double b, double eps) noexcept { return DAbs(a - b) <= eps; }
bool FNear(float a, float b, float eps) noexcept { return Abs(a - b) <= eps; }
bool V3Near(const Vec3& a, const Vec3& b, float eps) noexcept {
    return FNear(a.x, b.x, eps) && FNear(a.y, b.y, eps) && FNear(a.z, b.z, eps);
}

double DLength(const Vec3& v) noexcept {
    const double x = static_cast<double>(v.x);
    const double y = static_cast<double>(v.y);
    const double z = static_cast<double>(v.z);
    return std::sqrt(x * x + y * y + z * z);
}

Vec3 DNormalize(const Vec3& v) noexcept {
    const double len = DLength(v);
    if (!(len > 1e-30)) {
        return Vec3{};
    }
    return Vec3{static_cast<float>(static_cast<double>(v.x) / len),
                static_cast<float>(static_cast<double>(v.y) / len),
                static_cast<float>(static_cast<double>(v.z) / len)};
}

double SrgbToLinearRef(double c) noexcept {
    if (c <= 0.04045) {
        return c / 12.92;
    }
    return std::pow((c + 0.055) / 1.055, 2.4);
}

double LinearToSrgbRef(double c) noexcept {
    if (c <= 0.0031308) {
        return c * 12.92;
    }
    return 1.055 * std::pow(c, 1.0 / 2.4) - 0.055;
}

// ---------------------------------------------------------------------------
// RNG
// ---------------------------------------------------------------------------

void TestRng() {
    rng::Pcg32 pcg(42u, 54u);
    const Uint32 expectedPcg[6] = {0xa15c02b7u, 0x7b47f409u, 0xba1d3330u,
                                   0x83d2f293u, 0xbfa4784bu, 0xcbed606eu};
    for (int i = 0; i < 6; ++i) {
        CHECK(pcg.NextU32() == expectedPcg[i]);
    }
    CHECK((pcg.Inc() & 1u) == 1u);

    rng::Pcg32 pcgDefault;
    rng::Pcg32 pcgSeeded;
    pcgSeeded.Seed();
    for (int i = 0; i < 32; ++i) {
        CHECK(pcgDefault.NextU32() == pcgSeeded.NextU32());
    }
    rng::Pcg32 pcgA(7u, 9u);
    rng::Pcg32 pcgB(7u, 9u);
    rng::Pcg32 pcgC(7u, 10u);
    bool differs = false;
    for (int i = 0; i < 16; ++i) {
        const Uint32 a = pcgA.NextU32();
        const Uint32 b = pcgB.NextU32();
        const Uint32 c = pcgC.NextU32();
        CHECK(a == b);
        if (a != c) {
            differs = true;
        }
    }
    CHECK(differs);

    rng::Pcg32 pcgRange;
    const Uint64 word64 = pcgRange.NextU64();
    CHECK(word64 != 0u);
    const float f01 = pcgRange.NextFloat();
    const double d01 = pcgRange.NextDouble();
    CHECK(f01 >= 0.0f && f01 < 1.0f);
    CHECK(d01 >= 0.0 && d01 < 1.0);

    // Bounded integer range and coarse uniformity.
    int buckets[4] = {0, 0, 0, 0};
    for (int i = 0; i < 40000; ++i) {
        const Uint32 value = pcgRange.BoundedU32(4u);
        CHECK(value < 4u);
        ++buckets[value];
    }
    for (int i = 0; i < 4; ++i) {
        CHECK(buckets[i] > 9200 && buckets[i] < 10800);
    }
    for (int i = 0; i < 1000; ++i) {
        const Uint64 bounded = pcgRange.Bounded(1000ull);
        CHECK(bounded < 1000ull);
    }
    CHECK(pcgRange.Bounded(0ull) == 0u);
    CHECK(pcgRange.BoundedU32(0u) == 0u);

    // xoshiro256** known answers (SplitMix64-seeded).
    rng::Xoshiro256ss xo(1u);
    const Uint64 expectedXo[8] = {
        0xb3f2af6d0fc710c5ull, 0x853b559647364ceaull, 0x92f89756082a4514ull,
        0x642e1c7bc266a3a7ull, 0xb27a48e29a233673ull, 0x24c123126ffda722ull,
        0x123004ef8df510e6ull, 0x61954dcc47b1e89dull};
    for (int i = 0; i < 8; ++i) {
        CHECK(xo.NextU64() == expectedXo[i]);
    }
    rng::Xoshiro256ss xoState;
    xoState.Seed4(0xdeadbeefull, 0x12345678ull, 0x9abcdef0ull, 0x0fedcba9ull);
    CHECK(xoState.NextU64() == 0x0000019999998c00ull);
    CHECK(xoState.NextU64() == 0x0000079245480d80ull);
    CHECK(xoState.NextU64() == 0x03332f0c024ea700ull);
    CHECK(xoState.NextU64() == 0xe5549071dbdbb089ull);
    rng::Xoshiro256ss xoJumped(1u);
    xoJumped.Jump();
    const Uint64 expectedJump[4] = {0x332802f81eaae9d0ull, 0x02d18d7749b84f96ull,
                                    0xc3729a527851f63dull, 0x4e6d496401657f6dull};
    for (int i = 0; i < 4; ++i) {
        CHECK(xoJumped.NextU64() == expectedJump[i]);
    }
    rng::Xoshiro256ss xoZero;
    xoZero.Seed4(0u, 0u, 0u, 0u);
    rng::Xoshiro256ss xoSeed1(1u);
    for (int i = 0; i < 4; ++i) {
        CHECK(xoZero.NextU64() == xoSeed1.NextU64());
    }

    rng::Uniform01<rng::Xoshiro256ss> unitXo(xoSeed1);
    double sumUnit = 0.0;
    for (int i = 0; i < 10000; ++i) {
        const float u = unitXo.Float();
        CHECK(u >= 0.0f && u < 1.0f);
        sumUnit += static_cast<double>(u);
    }
    CHECK(DNear(sumUnit / 10000.0, 0.5, 0.02));

    rng::UniformRange<rng::Pcg32> rangeGen(pcgRange, -2.0f, 3.0f);
    double sumRange = 0.0;
    for (int i = 0; i < 20000; ++i) {
        const float value = rangeGen();
        CHECK(value >= -2.0f && value <= 3.0f);
        sumRange += static_cast<double>(value);
    }
    CHECK(DNear(sumRange / 20000.0, 0.5, 0.03));
    const double dRange = rangeGen.Double();
    CHECK(dRange >= -2.0 && dRange <= 3.0);
    CHECK(!rangeGen.Reset(1.0f, -1.0f));
    CHECK(rangeGen.Low == 0.0f && rangeGen.High == 0.0f);
    CHECK(rangeGen() == 0.0f);
    CHECK(!rangeGen.Reset(std::numeric_limits<float>::quiet_NaN(), 1.0f));

    // Normal: Box-Muller determinism and cached spare pairing.
    rng::Xoshiro256ss genRef(1234u);
    float zRef0 = 0.0f;
    float zRef1 = 0.0f;
    rng::BoxMuller(genRef, zRef0, zRef1);
    rng::Xoshiro256ss genNormal(1234u);
    rng::Normal<rng::Xoshiro256ss> normal(genNormal);
    const float n0 = normal.Next();
    const float n1 = normal.Next();
    const float n2 = normal.Next();
    CHECK(n0 == zRef0);
    CHECK(n1 == zRef1);
    CHECK(n2 != n0 && IsFinite(n2));

    // Statistical sanity: mean ~0, variance ~1, 68/95 fractions.
    rng::Normal<rng::Xoshiro256ss> sampleGen(genNormal);
    const int count = 120000;
    double sum = 0.0;
    double sumSq = 0.0;
    int within1 = 0;
    int within2 = 0;
    float maxAbs = 0.0f;
    for (int i = 0; i < count; ++i) {
        const float z = sampleGen.Next();
        CHECK(IsFinite(z));
        const double zd = static_cast<double>(z);
        sum += zd;
        sumSq += zd * zd;
        const float az = Abs(z);
        if (az > maxAbs) {
            maxAbs = az;
        }
        if (az <= 1.0f) {
            ++within1;
        }
        if (az <= 2.0f) {
            ++within2;
        }
    }
    const double mean = sum / static_cast<double>(count);
    const double variance = sumSq / static_cast<double>(count) - mean * mean;
    CHECK(DNear(mean, 0.0, 0.02));
    CHECK(DNear(variance, 1.0, 0.04));
    CHECK(maxAbs < 6.5f);
    CHECK(DNear(static_cast<double>(within1) / static_cast<double>(count), 0.6827, 0.02));
    CHECK(DNear(static_cast<double>(within2) / static_cast<double>(count), 0.9545, 0.015));

    const float maxFloat = std::numeric_limits<float>::max();
    rng::UniformRange<rng::Pcg32> fullRange(pcgRange, -maxFloat, maxFloat);
    for (int i = 0; i < 20000; ++i) {
        const float value = fullRange.Float();
        CHECK(IsFinite(value));
        CHECK(value >= -maxFloat && value <= maxFloat);
        const double wide = fullRange.Double();
        CHECK(std::isfinite(wide));
        CHECK(wide >= -static_cast<double>(maxFloat) &&
              wide <= static_cast<double>(maxFloat));
    }
    const float halfMax = maxFloat * 0.5f;
    rng::UniformRange<rng::Pcg32> nearMaxRange(pcgRange, halfMax, maxFloat);
    for (int i = 0; i < 5000; ++i) {
        const float value = nearMaxRange.Float();
        CHECK(IsFinite(value));
        CHECK(value >= halfMax && value <= maxFloat);
        const double wide = nearMaxRange.Double();
        CHECK(std::isfinite(wide));
        CHECK(wide >= static_cast<double>(halfMax) &&
              wide <= static_cast<double>(maxFloat));
    }
    rng::UniformRange<rng::Pcg32> maxOnlyRange(pcgRange, maxFloat, maxFloat);
    CHECK(maxOnlyRange.Float() == maxFloat);
    CHECK(maxOnlyRange.Double() == static_cast<double>(maxFloat));

    rng::UniformRange<rng::Pcg32> badRange;
    badRange.Reset(0.0f, 1.0f);
    CHECK(badRange.Gen == nullptr);
    rng::Uniform01<rng::Pcg32> unboundUnit;
    CHECK(unboundUnit.Float() == 0.0f && unboundUnit.Double() == 0.0);
    rng::Normal<rng::Pcg32> unboundNormal;
    CHECK(unboundNormal.Next() == 0.0f);
    static_assert([]() {
        rng::Pcg32 generator(42u, 54u);
        return generator.NextU32();
    }() == 0xa15c02b7u, "Pcg32 known answer must be constexpr");
}

// ---------------------------------------------------------------------------
// Interpolation
// ---------------------------------------------------------------------------

void TestInterp() {
    CHECK(FNear(interp::Lerp(2.0f, 10.0f, 0.25f), 4.0f, 1e-6f));
    CHECK(FNear(interp::Lerp(-3.0f, 4.0f, 1.5f), 7.5f, 1e-6f));
    CHECK(V3Near(interp::Lerp(Vec3{1, 2, 3}, Vec3{-1, 4, 9}, 0.5f),
                 Vec3{0, 3, 6}, 1e-6f));
    CHECK(FNear(interp::InverseLerp(2.0f, 6.0f, 4.0f), 0.5f, 1e-6f));
    CHECK(FNear(interp::InverseLerp(2.0f, 6.0f, -1.0f), 0.0f, 0.0f));
    CHECK(FNear(interp::Remap(5.0f, 0.0f, 10.0f, 10.0f, 20.0f), 15.0f, 1e-6f));
    CHECK(FNear(interp::InverseLerp(4.0f, 4.0f, 4.0f), 1.0f, 0.0f));
    CHECK(FNear(interp::InverseLerp(4.0f, 4.0f, 3.0f), 0.0f, 0.0f));

    for (int i = 0; i <= 40; ++i) {
        const float t = static_cast<float>(i) / 40.0f;
        const double td = static_cast<double>(t);
        const double smooth = td * td * (3.0 - 2.0 * td);
        const double smoother = td * td * td * (td * (td * 6.0 - 15.0) + 10.0);
        CHECK(DNear(static_cast<double>(interp::Smoothstep(0.0f, 1.0f, t)), smooth, 1e-6));
        CHECK(DNear(static_cast<double>(interp::Smootherstep(0.0f, 1.0f, t)), smoother, 1e-6));
        CHECK(DNear(static_cast<double>(interp::Smoothstep(-2.0f, 3.0f, -2.0f + 5.0f * t)),
                    smooth, 1e-6));
    }
    CHECK(interp::Smoothstep(1.0f, 1.0f, 0.5f) == 0.0f);
    CHECK(interp::Smoothstep(1.0f, 1.0f, 1.0f) == 1.0f);
    CHECK(interp::Smootherstep(0.0f, 1.0f, 0.5f) == 0.5f);
    {
        const float h = 1e-4f;
        const float ds = (interp::Smoothstep(0.0f, 1.0f, h) -
                          interp::Smoothstep(0.0f, 1.0f, 0.0f)) / h;
        const float dss = (interp::Smootherstep(0.0f, 1.0f, h) -
                           interp::Smootherstep(0.0f, 1.0f, 0.0f)) / h;
        CHECK(Abs(ds) < 1e-3f);
        CHECK(Abs(dss) < 1e-6f);
    }

    // Cubic Hermite endpoints, tangents and reference values.
    const float hp0 = 1.0f;
    const float hm0 = 2.0f;
    const float hp1 = 4.0f;
    const float hm1 = -1.0f;
    CHECK(FNear(interp::CubicHermite(hp0, hm0, hp1, hm1, 0.0f), hp0, 1e-6f));
    CHECK(FNear(interp::CubicHermite(hp0, hm0, hp1, hm1, 1.0f), hp1, 1e-6f));
    {
        const float eps = 1e-3f;
        const float d0 = (interp::CubicHermite(hp0, hm0, hp1, hm1, eps) -
                          interp::CubicHermite(hp0, hm0, hp1, hm1, 0.0f)) / eps;
        const float d1 = (interp::CubicHermite(hp0, hm0, hp1, hm1, 1.0f) -
                          interp::CubicHermite(hp0, hm0, hp1, hm1, 1.0f - eps)) / eps;
        CHECK(FNear(d0, hm0, 1e-2f));
        CHECK(FNear(d1, hm1, 1e-2f));
    }
    for (int i = 0; i <= 20; ++i) {
        const float t = static_cast<float>(i) / 20.0f;
        const double td = static_cast<double>(t);
        const double t2 = td * td;
        const double t3 = t2 * td;
        const double ref = (2.0 * t3 - 3.0 * t2 + 1.0) * static_cast<double>(hp0) +
                           (t3 - 2.0 * t2 + td) * static_cast<double>(hm0) +
                           (-2.0 * t3 + 3.0 * t2) * static_cast<double>(hp1) +
                           (t3 - t2) * static_cast<double>(hm1);
        CHECK(DNear(static_cast<double>(interp::CubicHermite(hp0, hm0, hp1, hm1, t)),
                    ref, 1e-5));
    }
    const Vec3 hv = interp::CubicHermite(Vec3{0, 0, 0}, Vec3{1, 0, 0}, Vec3{2, 1, 0},
                                         Vec3{1, 1, 0}, 0.5f);
    CHECK(V3Near(hv, Vec3{1.0f, 0.375f, 0.0f}, 1e-5f));

    // Catmull-Rom: reference formula and endpoint duplication.
    const Vec3 c0{0, 0, 0};
    const Vec3 c1{1, 2, 0};
    const Vec3 c2{2, 0, 1};
    const Vec3 c3{3, 1, 2};
    for (int i = 0; i <= 20; ++i) {
        const float t = static_cast<float>(i) / 20.0f;
        const Vec3 got = interp::CatmullRom(c0, c1, c2, c3, t);
        const double td = static_cast<double>(t);
        const double t2 = td * td;
        const double t3 = t2 * td;
        const double wx0 = 0.5 * (-td + 2.0 * t2 - t3);
        const double wx1 = 0.5 * (2.0 - 5.0 * t2 + 3.0 * t3);
        const double wx2 = 0.5 * (td + 4.0 * t2 - 3.0 * t3);
        const double wx3 = 0.5 * (-t2 + t3);
        const Vec3 ref{static_cast<float>(wx0 * c0.x + wx1 * c1.x + wx2 * c2.x + wx3 * c3.x),
                       static_cast<float>(wx0 * c0.y + wx1 * c1.y + wx2 * c2.y + wx3 * c3.y),
                       static_cast<float>(wx0 * c0.z + wx1 * c1.z + wx2 * c2.z + wx3 * c3.z)};
        CHECK(V3Near(got, ref, 2e-5f));
    }
    CHECK(V3Near(interp::CatmullRom(c0, c1, c2, c3, 0.0f), c1, 1e-6f));
    CHECK(V3Near(interp::CatmullRom(c0, c1, c2, c3, 1.0f), c2, 1e-6f));
    {
        const Vec3 chain[3] = {c0, c1, c2};
        CHECK(V3Near(interp::CatmullRom(chain, 3u, 0.0f), c0, 1e-6f));
        CHECK(V3Near(interp::CatmullRom(chain, 3u, 1.0f), c1, 1e-6f));
        CHECK(V3Near(interp::CatmullRom(chain, 3u, 2.0f), c2, 1e-6f));
        const Vec3 dupStart = interp::CatmullRom(c0, c0, c1, c2, 0.5f);
        CHECK(V3Near(interp::CatmullRom(chain, 3u, 0.5f), dupStart, 1e-6f));
        const Vec3 dupEnd = interp::CatmullRom(c0, c1, c2, c2, 0.5f);
        CHECK(V3Near(interp::CatmullRom(chain, 3u, 1.5f), dupEnd, 1e-6f));
        CHECK(interp::CatmullRom(static_cast<const float*>(nullptr), 0u, 0.0f) == 0.0f);
        const float single[1] = {7.5f};
        CHECK(interp::CatmullRom(single, 1u, 0.7f) == 7.5f);
        const Vec3 singleV[1] = {c2};
        CHECK(V3Near(interp::CatmullRom(singleV, 1u, 0.3f), c2, 0.0f));
    }

    // Beziers: endpoints, reference, derivatives.
    const Vec3 bq0{0, 0, 0};
    const Vec3 bq1{1, 2, 0};
    const Vec3 bq2{3, 0, 1};
    const Vec3 bc3{4, 2, 2};
    for (int i = 0; i <= 20; ++i) {
        const float t = static_cast<float>(i) / 20.0f;
        const double td = static_cast<double>(t);
        const double u = 1.0 - td;
        const Vec3 q = interp::QuadraticBezier(bq0, bq1, bq2, t);
        const Vec3 qRef{static_cast<float>(u * u * bq0.x + 2.0 * u * td * bq1.x + td * td * bq2.x),
                        static_cast<float>(u * u * bq0.y + 2.0 * u * td * bq1.y + td * td * bq2.y),
                        static_cast<float>(u * u * bq0.z + 2.0 * u * td * bq1.z + td * td * bq2.z)};
        CHECK(V3Near(q, qRef, 2e-5f));
        const Vec3 c = interp::CubicBezier(bq0, bq1, bq2, bc3, t);
        const Vec3 cRef{
            static_cast<float>(u * u * u * bq0.x + 3.0 * u * u * td * bq1.x +
                               3.0 * u * td * td * bq2.x + td * td * td * bc3.x),
            static_cast<float>(u * u * u * bq0.y + 3.0 * u * u * td * bq1.y +
                               3.0 * u * td * td * bq2.y + td * td * td * bc3.y),
            static_cast<float>(u * u * u * bq0.z + 3.0 * u * u * td * bq1.z +
                               3.0 * u * td * td * bq2.z + td * td * td * bc3.z)};
        CHECK(V3Near(c, cRef, 3e-5f));
    }
    CHECK(V3Near(interp::QuadraticBezier(bq0, bq1, bq2, 0.0f), bq0, 0.0f));
    CHECK(V3Near(interp::QuadraticBezier(bq0, bq1, bq2, 1.0f), bq2, 0.0f));
    CHECK(V3Near(interp::CubicBezier(bq0, bq1, bq2, bc3, 0.0f), bq0, 0.0f));
    CHECK(V3Near(interp::CubicBezier(bq0, bq1, bq2, bc3, 1.0f), bc3, 0.0f));
    CHECK(FNear(interp::QuadraticBezierDerivative(0.0f, 2.0f, 5.0f, 0.0f), 4.0f, 1e-6f));
    CHECK(FNear(interp::QuadraticBezier(1.0f, 3.0f, 6.0f, 0.25f), 2.0625f, 1e-6f));
    CHECK(FNear(interp::QuadraticBezierDerivative(1.0f, 3.0f, 6.0f, 0.25f), 4.5f, 1e-6f));
    CHECK(FNear(interp::CubicBezier(0.0f, 1.0f, 2.0f, 4.0f, 0.5f), 1.625f, 1e-6f));
    CHECK(FNear(interp::CubicBezierDerivative(0.0f, 1.0f, 2.0f, 4.0f, 0.0f), 3.0f, 1e-6f));
    CHECK(FNear(interp::CubicBezierDerivative(0.0f, 1.0f, 2.0f, 4.0f, 1.0f), 6.0f, 1e-6f));
    {
        const float eps = 1e-3f;
        const float t = 0.37f;
        const Vec3 analyticQ = interp::QuadraticBezierDerivative(bq0, bq1, bq2, t);
        const Vec3 numericQ =
            (interp::QuadraticBezier(bq0, bq1, bq2, t + eps) -
             interp::QuadraticBezier(bq0, bq1, bq2, t - eps)) / (2.0f * eps);
        CHECK(V3Near(analyticQ, numericQ, 2e-2f));
        const Vec3 analyticC = interp::CubicBezierDerivative(bq0, bq1, bq2, bc3, t);
        const Vec3 numericC = (interp::CubicBezier(bq0, bq1, bq2, bc3, t + eps) -
                               interp::CubicBezier(bq0, bq1, bq2, bc3, t - eps)) /
                              (2.0f * eps);
        CHECK(V3Near(analyticC, numericC, 3e-2f));
    }

    // Critically damped spring: analytic single step and variable dt convergence.
    {
        const float current = 1.5f;
        const float target = -0.5f;
        const float smooth = 0.3f;
        const float dt = 0.07f;
        float velocity = 0.8f;
        const float got = interp::SpringDamp(current, target, velocity, smooth, dt);
        const double omega = 2.0 / static_cast<double>(smooth);
        const double dtd = static_cast<double>(dt);
        const double decay = std::exp(-omega * dtd);
        const double change = static_cast<double>(current) - static_cast<double>(target);
        const double temp = (0.8 + omega * change) * dtd;
        const double refPos = static_cast<double>(target) + (change + temp) * decay;
        const double refVel = (0.8 - omega * temp) * decay;
        CHECK(DNear(static_cast<double>(got), refPos, 1e-4));
        CHECK(DNear(static_cast<double>(velocity), refVel, 1e-4));
    }
    {
        float vel = 3.0f;
        CHECK(interp::SpringDamp(1.0f, 2.0f, vel, 0.2f, 0.0f) == 1.0f);
        CHECK(vel == 3.0f);
        vel = 3.0f;
        const float snapped = interp::SpringDamp(1.0f, 2.0f, vel, 0.0f, 0.016f);
        CHECK(snapped == 2.0f && vel == 0.0f);
        vel = 3.0f;
        CHECK(interp::SpringDamp(1.0f, 2.0f, vel, 0.2f, -0.01f) == 1.0f && vel == 3.0f);
        vel = 0.0f;
        const float huge = interp::SpringDamp(1.0f, 2.0f, vel, 0.2f, 1000.0f);
        CHECK(IsFinite(huge) && FNear(huge, 2.0f, 1e-4f) && IsFinite(vel));
    }
    {
        Vec3 current{0.0f, 5.0f, -2.0f};
        const Vec3 target{1.0f, 0.0f, 3.0f};
        Vec3 velocity{0.0f, 0.0f, 0.0f};
        const float steps[] = {0.016f, 0.033f, 0.008f, 0.001f, 0.05f, 0.016f,
                               0.025f, 0.012f, 0.007f, 0.04f};
        float totalTime = 0.0f;
        bool bounded = true;
        for (int step = 0; step < 1200; ++step) {
            const float dt = steps[step % 10];
            const Vec3 next = interp::SpringDamp(current, target, velocity, 0.2f, dt);
            totalTime += dt;
            if (!IsFinite(next) || !IsFinite(velocity)) {
                bounded = false;
                break;
            }
            if (next.x < -0.01f || next.x > 1.01f || next.y < -0.01f || next.y > 5.01f) {
                bounded = false;
            }
            current = next;
        }
        CHECK(bounded);
        CHECK(totalTime > 20.0f);
        CHECK(V3Near(current, target, 1e-3f));
        CHECK(Length(velocity) < 1e-2f);

        // Vector overload matches component-wise scalar.
        Vec3 velVec{0.2f, -0.3f, 0.4f};
        const Vec3 curVec{1.0f, -1.0f, 0.5f};
        const Vec3 tgtVec{0.0f, 1.0f, -0.5f};
        float vx = 0.2f;
        float vy = -0.3f;
        float vz = 0.4f;
        const Vec3 vecResult = interp::SpringDamp(curVec, tgtVec, velVec, 0.25f, 0.03f);
        const float sx = interp::SpringDamp(curVec.x, tgtVec.x, vx, 0.25f, 0.03f);
        const float sy = interp::SpringDamp(curVec.y, tgtVec.y, vy, 0.25f, 0.03f);
        const float sz = interp::SpringDamp(curVec.z, tgtVec.z, vz, 0.25f, 0.03f);
        CHECK(V3Near(vecResult, Vec3{sx, sy, sz}, 1e-6f));
        CHECK(V3Near(velVec, Vec3{vx, vy, vz}, 1e-6f));

        // Invalid input must stay finite.
        Vec3 nanVec{std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f};
        Vec3 nanVel{1.0f, 2.0f, 3.0f};
        const Vec3 nanResult = interp::SpringDamp(nanVec, tgtVec, nanVel, 0.2f, 0.016f);
        CHECK(IsFinite(nanResult) && IsFinite(nanVel));
    }
}

// ---------------------------------------------------------------------------
// Noise
// ---------------------------------------------------------------------------

void TestNoise() {
    // Determinism, seed sensitivity and range sanity.
    float pMin = 1e9f;
    float pMax = -1e9f;
    float sMin = 1e9f;
    float sMax = -1e9f;
    float vMin = 1e9f;
    float vMax = -1e9f;
    double meanP = 0.0;
    int samples = 0;
    for (int i = 0; i < 80; ++i) {
        for (int j = 0; j < 80; ++j) {
            const float x = static_cast<float>(i) * 0.173f - 6.0f;
            const float y = static_cast<float>(j) * 0.149f - 5.0f;
            const float p1 = noise::Perlin2D(x, y, 3u);
            const float p2 = noise::Perlin2D(x, y, 3u);
            CHECK(p1 == p2);
            CHECK(IsFinite(p1));
            if (p1 < pMin) pMin = p1;
            if (p1 > pMax) pMax = p1;
            meanP += static_cast<double>(p1);
            ++samples;
            const float sv = noise::Simplex2D(x, y, 3u);
            CHECK(IsFinite(sv) && sv == noise::Simplex2D(x, y, 3u));
            if (sv < sMin) sMin = sv;
            if (sv > sMax) sMax = sv;
            const float vv = noise::Value2D(x, y, 3u);
            CHECK(IsFinite(vv) && vv == noise::Value2D(x, y, 3u));
            if (vv < vMin) vMin = vv;
            if (vv > vMax) vMax = vv;
        }
    }
    CHECK(pMin >= -1.001f && pMax <= 1.001f);
    CHECK(sMin >= -1.05f && sMax <= 1.05f);
    CHECK(vMin >= -1.001f && vMax <= 1.001f);
    CHECK(pMax - pMin > 1.0f);
    CHECK(sMax - sMin > 1.0f);
    CHECK(DNear(meanP / static_cast<double>(samples), 0.0, 0.05));
    CHECK(noise::Perlin2D(0.37f, 0.81f, 1u) != noise::Perlin2D(0.37f, 0.81f, 2u));
    CHECK(noise::Simplex2D(0.37f, 0.81f, 1u) != noise::Simplex2D(0.37f, 0.81f, 2u));
    CHECK(noise::Perlin3D(0.37f, 0.81f, 0.11f, 1u) != noise::Perlin3D(0.37f, 0.81f, 0.11f, 2u));

    // Lattice zeros for gradient noise.
    CHECK(Abs(noise::Perlin2D(3.0f, -4.0f, 9u)) < 1e-6f);
    CHECK(Abs(noise::Perlin2D(-7.0f, 2.0f, 9u)) < 1e-6f);
    CHECK(Abs(noise::Perlin3D(2.0f, -3.0f, 5.0f, 4u)) < 1e-6f);

    // 3D ranges and statistics.
    float p3Min = 1e9f;
    float p3Max = -1e9f;
    float s3Min = 1e9f;
    float s3Max = -1e9f;
    double meanP3 = 0.0;
    int samples3 = 0;
    for (int i = 0; i < 24; ++i) {
        for (int j = 0; j < 24; ++j) {
            for (int k = 0; k < 24; ++k) {
                const float x = static_cast<float>(i) * 0.37f - 3.0f;
                const float y = static_cast<float>(j) * 0.31f - 2.0f;
                const float z = static_cast<float>(k) * 0.29f - 2.0f;
                const float p = noise::Perlin3D(x, y, z, 5u);
                const float s = noise::Simplex3D(x, y, z, 5u);
                const float v = noise::Value3D(x, y, z, 5u);
                CHECK(IsFinite(p) && IsFinite(s) && IsFinite(v));
                if (p < p3Min) p3Min = p;
                if (p > p3Max) p3Max = p;
                if (s < s3Min) s3Min = s;
                if (s > s3Max) s3Max = s;
                CHECK(v >= -1.001f && v <= 1.001f);
                meanP3 += static_cast<double>(p);
                ++samples3;
            }
        }
    }
    CHECK(p3Min >= -1.001f && p3Max <= 1.001f);
    CHECK(s3Min >= -1.05f && s3Max <= 1.05f);
    CHECK(p3Max - p3Min > 0.7f);
    CHECK(s3Max - s3Min > 1.0f);
    CHECK(DNear(meanP3 / static_cast<double>(samples3), 0.0, 0.05));

    // Continuity: small delta yields small output change.
    const float base = noise::Perlin2D(1.234f, 4.567f, 8u);
    const float nearVal = noise::Perlin2D(1.234f + 1e-3f, 4.567f, 8u);
    CHECK(Abs(nearVal - base) < 0.02f);
    const float sBase = noise::Simplex3D(1.234f, 4.567f, -0.5f, 8u);
    const float sNear = noise::Simplex3D(1.234f, 4.567f + 1e-3f, -0.5f, 8u);
    CHECK(Abs(sNear - sBase) < 0.03f);

    // fBm reference and parameter validation.
    for (int i = 0; i < 10; ++i) {
        const float x = 0.31f * static_cast<float>(i) - 1.0f;
        const float y = -0.23f * static_cast<float>(i) + 0.4f;
        const float octaves = noise::Fbm2D(x, y, 1, 2.0f, 0.5f, 6u);
        CHECK(FNear(octaves, noise::Perlin2D(x, y, 6u), 1e-6f));
        const float manual = noise::Perlin2D(x, y, 6u) +
                             0.5f * noise::Perlin2D(x * 2.0f, y * 2.0f, 6u + 0x9e3779b9u) +
                             0.25f * noise::Perlin2D(x * 4.0f, y * 4.0f, 6u + 2u * 0x9e3779b9u);
        CHECK(FNear(noise::Fbm2D(x, y, 3, 2.0f, 0.5f, 6u), manual, 2e-5f));
        const float norm = noise::Fbm2DNormalized(x, y, 3, 2.0f, 0.5f, 6u);
        CHECK(IsFinite(norm) && Abs(norm) <= 1.001f);
        const float manual3 = noise::Perlin3D(x, y, 0.2f, 6u) +
                              0.5f * noise::Perlin3D(x * 2.0f, y * 2.0f, 0.4f,
                                                     6u + 0x9e3779b9u);
        CHECK(FNear(noise::Fbm3D(x, y, 0.2f, 2, 2.0f, 0.5f, 6u), manual3, 2e-5f));
        CHECK(IsFinite(noise::Fbm3DNormalized(x, y, 0.2f, 4, 2.0f, 0.5f, 6u)));
    }
    CHECK(noise::Fbm2D(0.2f, 0.3f, 0, 2.0f, 0.5f, 1u) == 0.0f);
    CHECK(noise::Fbm2D(0.2f, 0.3f, -3, 2.0f, 0.5f, 1u) == 0.0f);
    CHECK(noise::Fbm2D(std::numeric_limits<float>::quiet_NaN(), 0.3f, 2, 2.0f, 0.5f, 1u) == 0.0f);
    CHECK(FNear(noise::Fbm2D(0.2f, 0.3f, 40, 2.0f, 0.5f, 1u),
                noise::Fbm2D(0.2f, 0.3f, 32, 2.0f, 0.5f, 1u), 1e-6f));
    CHECK(FNear(noise::Fbm2D(0.2f, 0.3f, 4, 2.0f, 0.0f, 1u),
                noise::Perlin2D(0.2f, 0.3f, 1u), 1e-6f));

    // Batch APIs match scalar calls and handle null/empty.
    {
        const int count = 64;
        float xs[count];
        float ys[count];
        float zs[count];
        for (int i = 0; i < count; ++i) {
            const float fi = static_cast<float>(i);
            xs[i] = fi * 0.11f - 3.0f;
            ys[i] = fi * 0.07f + 1.0f;
            zs[i] = fi * 0.05f - 1.5f;
        }
        float outP2[count];
        float outP3[count];
        float outFbm[count];
        float outFbm3[count];
        noise::Perlin2DBatch(xs, ys, outP2, static_cast<Size>(count), 17u);
        noise::Perlin3DBatch(xs, ys, zs, outP3, static_cast<Size>(count), 17u);
        noise::Fbm2DBatch(xs, ys, outFbm, static_cast<Size>(count), 4, 2.0f, 0.5f, 17u);
        noise::Fbm3DBatch(xs, ys, zs, outFbm3, static_cast<Size>(count), 3, 2.0f, 0.5f, 17u);
        for (int i = 0; i < count; ++i) {
            CHECK(outP2[i] == noise::Perlin2D(xs[i], ys[i], 17u));
            CHECK(outP3[i] == noise::Perlin3D(xs[i], ys[i], zs[i], 17u));
            CHECK(outFbm[i] == noise::Fbm2D(xs[i], ys[i], 4, 2.0f, 0.5f, 17u));
            CHECK(outFbm3[i] == noise::Fbm3D(xs[i], ys[i], zs[i], 3, 2.0f, 0.5f, 17u));
        }
        Vec2 curlOut[count];
        noise::Curl2DBatch(xs, ys, curlOut, static_cast<Size>(count), 1e-3f, 17u);
        for (int i = 0; i < count; ++i) {
            const Vec2 expected = noise::Curl2D(xs[i], ys[i], 1e-3f, 17u);
            CHECK(FNear(curlOut[i].x, expected.x, 1e-6f));
            CHECK(FNear(curlOut[i].y, expected.y, 1e-6f));
        }
        noise::Perlin2DBatch(nullptr, nullptr, nullptr, 0u, 0u);
        noise::Perlin2DBatch(nullptr, ys, outP2, 3u, 0u);
        noise::Fbm2DBatch(xs, ys, outFbm, 0u, 4);
    }

    // Curl noise is divergence-free to finite-difference accuracy.
    const float eps = 1e-3f;
    double maxDiv2 = 0.0;
    for (int i = 0; i < 36; ++i) {
        for (int j = 0; j < 36; ++j) {
            const float x = static_cast<float>(i) * 0.41f - 5.0f;
            const float y = static_cast<float>(j) * 0.37f - 4.0f;
            const Vec2 v = noise::Curl2D(x, y, eps, 11u);
            CHECK(IsFinite(v.x) && IsFinite(v.y));
            CHECK(Abs(v.x) + Abs(v.y) > 1e-4f);
            const Vec2 vxp = noise::Curl2D(x + eps, y, eps, 11u);
            const Vec2 vxm = noise::Curl2D(x - eps, y, eps, 11u);
            const Vec2 vyp = noise::Curl2D(x, y + eps, eps, 11u);
            const Vec2 vym = noise::Curl2D(x, y - eps, eps, 11u);
            const double div = (static_cast<double>(vxp.x) - static_cast<double>(vxm.x)) /
                                   (2.0 * static_cast<double>(eps)) +
                               (static_cast<double>(vyp.y) - static_cast<double>(vym.y)) /
                                   (2.0 * static_cast<double>(eps));
            if (DAbs(div) > maxDiv2) {
                maxDiv2 = DAbs(div);
            }
        }
    }
    CHECK(maxDiv2 < 2e-3);
    double maxDiv3 = 0.0;
    for (int i = 0; i < 10; ++i) {
        for (int j = 0; j < 10; ++j) {
            for (int k = 0; k < 10; ++k) {
                const float x = static_cast<float>(i) * 0.43f - 2.0f;
                const float y = static_cast<float>(j) * 0.39f - 2.0f;
                const float z = static_cast<float>(k) * 0.35f - 2.0f;
                const Vec3 v = noise::Curl3D(x, y, z, eps, 5u);
                CHECK(IsFinite(v.x) && IsFinite(v.y) && IsFinite(v.z));
                const Vec3 vx1 = noise::Curl3D(x + eps, y, z, eps, 5u);
                const Vec3 vx0 = noise::Curl3D(x - eps, y, z, eps, 5u);
                const Vec3 vy1 = noise::Curl3D(x, y + eps, z, eps, 5u);
                const Vec3 vy0 = noise::Curl3D(x, y - eps, z, eps, 5u);
                const Vec3 vz1 = noise::Curl3D(x, y, z + eps, eps, 5u);
                const Vec3 vz0 = noise::Curl3D(x, y, z - eps, eps, 5u);
                const double div =
                    (static_cast<double>(vx1.x) - static_cast<double>(vx0.x)) /
                        (2.0 * static_cast<double>(eps)) +
                    (static_cast<double>(vy1.y) - static_cast<double>(vy0.y)) /
                        (2.0 * static_cast<double>(eps)) +
                    (static_cast<double>(vz1.z) - static_cast<double>(vz0.z)) /
                        (2.0 * static_cast<double>(eps));
                if (DAbs(div) > maxDiv3) {
                    maxDiv3 = DAbs(div);
                }
            }
        }
    }
    CHECK(maxDiv3 < 2e-3);
    const Vec2 zeroCurl2 = noise::Curl2D(0.1f, 0.2f, 0.0f, 1u);
    CHECK(zeroCurl2.x == 0.0f && zeroCurl2.y == 0.0f);
    const Vec3 zeroCurl3 = noise::Curl3D(0.1f, 0.2f, 0.3f, -1.0f, 1u);
    CHECK(zeroCurl3.x == 0.0f && zeroCurl3.y == 0.0f && zeroCurl3.z == 0.0f);

    // Non-finite inputs return finite zero.
    CHECK(noise::Perlin2D(std::numeric_limits<float>::infinity(), 0.0f, 1u) == 0.0f);
    CHECK(noise::Perlin3D(0.0f, std::numeric_limits<float>::quiet_NaN(), 0.0f, 1u) == 0.0f);
    CHECK(noise::Simplex2D(0.0f, std::numeric_limits<float>::quiet_NaN(), 1u) == 0.0f);
    CHECK(noise::Simplex3D(std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f, 1u) == 0.0f);
    CHECK(noise::Value2D(0.0f, std::numeric_limits<float>::infinity(), 1u) == 0.0f);
    CHECK(noise::Value3D(0.0f, 0.0f, std::numeric_limits<float>::quiet_NaN(), 1u) == 0.0f);

    // Large finite coordinates are folded periodically and stay finite/deterministic.
    {
        const float maxFloat = std::numeric_limits<float>::max();
        const float hugeValues[] = {2147483648.0f, -2147483648.0f, 2.1e9f, -2.1e9f,
                                    -2147483904.0f, 1e10f, -1e10f, 1e20f, -1e20f,
                                    1e30f, -1e30f, maxFloat, -maxFloat};
        for (float h : hugeValues) {
            const float h2 = h * 0.5f;
            const float h3 = h * 0.25f;
            const float v2 = noise::Value2D(h, -h2, 11u);
            CHECK(IsFinite(v2) && v2 == noise::Value2D(h, -h2, 11u));
            CHECK(Abs(v2) <= 1.001f);
            const float p2 = noise::Perlin2D(h, -h2, 11u);
            CHECK(IsFinite(p2) && p2 == noise::Perlin2D(h, -h2, 11u));
            CHECK(Abs(p2) <= 1.001f);
            const float s2 = noise::Simplex2D(h, -h2, 11u);
            CHECK(IsFinite(s2) && s2 == noise::Simplex2D(h, -h2, 11u));
            CHECK(Abs(s2) <= 1.05f);
            const float v3 = noise::Value3D(h, -h2, h3, 11u);
            CHECK(IsFinite(v3) && v3 == noise::Value3D(h, -h2, h3, 11u));
            CHECK(Abs(v3) <= 1.001f);
            const float p3 = noise::Perlin3D(h, -h2, h3, 11u);
            CHECK(IsFinite(p3) && p3 == noise::Perlin3D(h, -h2, h3, 11u));
            CHECK(Abs(p3) <= 1.001f);
            const float s3 = noise::Simplex3D(h, -h2, h3, 11u);
            CHECK(IsFinite(s3) && s3 == noise::Simplex3D(h, -h2, h3, 11u));
            CHECK(Abs(s3) <= 1.05f);
            const Vec2 c2 = noise::Curl2D(h, -h2, 1e-3f, 11u);
            CHECK(IsFinite(c2.x) && IsFinite(c2.y));
            const Vec2 c2b = noise::Curl2D(h, -h2, 1e-3f, 11u);
            CHECK(c2.x == c2b.x && c2.y == c2b.y);
            const Vec3 c3 = noise::Curl3D(h, -h2, h3, 1e-3f, 11u);
            CHECK(IsFinite(c3.x) && IsFinite(c3.y) && IsFinite(c3.z));
            const Vec3 c3b = noise::Curl3D(h, -h2, h3, 1e-3f, 11u);
            CHECK(c3.x == c3b.x && c3.y == c3b.y && c3.z == c3b.z);
            const float f2 = noise::Fbm2D(h, -h2, 4, 2.0f, 0.5f, 11u);
            CHECK(IsFinite(f2) && f2 == noise::Fbm2D(h, -h2, 4, 2.0f, 0.5f, 11u));
            const float f3 = noise::Fbm3D(h, -h2, h3, 4, 2.0f, 0.5f, 11u);
            CHECK(IsFinite(f3) && f3 == noise::Fbm3D(h, -h2, h3, 4, 2.0f, 0.5f, 11u));
        }
    }
}

// ---------------------------------------------------------------------------
// Physics
// ---------------------------------------------------------------------------

void TestPhys() {
    // Semi-implicit Euler recurrence against double reference.
    {
        Vec3 pos{0.0f, 10.0f, -2.0f};
        Vec3 vel{1.0f, 2.0f, 3.0f};
        const Vec3 accel{0.0f, -9.81f, 0.5f};
        const float dt = 0.01f;
        const int steps = 500;
        double px = 0.0;
        double py = 10.0;
        double pz = -2.0;
        double vx = 1.0;
        double vy = 2.0;
        double vz = 3.0;
        const double dtd = static_cast<double>(dt);
        for (int i = 0; i < steps; ++i) {
            vx += 0.0 * dtd;
            vy += -9.81 * dtd;
            vz += 0.5 * dtd;
            px += vx * dtd;
            py += vy * dtd;
            pz += vz * dtd;
            phys::SemiImplicitEuler(pos, vel, accel, dt);
        }
        CHECK(DNear(static_cast<double>(pos.x), px, 1e-3));
        CHECK(DNear(static_cast<double>(pos.y), py, 1e-2));
        CHECK(DNear(static_cast<double>(pos.z), pz, 1e-3));
        CHECK(DNear(static_cast<double>(vel.y), vy, 1e-3));
        float sp = 0.0f;
        float sv = 1.0f;
        for (int i = 0; i < 100; ++i) {
            phys::SemiImplicitEuler(sp, sv, -2.0f, 0.01f);
        }
        CHECK(DNear(static_cast<double>(sp), -0.01, 1e-4));
        CHECK(DNear(static_cast<double>(sv), -1.0, 1e-4));
    }
    CHECK(phys::RigidBody{}.IsValid());

    // Velocity Verlet constant acceleration matches closed form.
    {
        Vec3 pos{1.0f, 2.0f, 3.0f};
        Vec3 vel{0.5f, -1.0f, 2.0f};
        const Vec3 accel{0.0f, -9.8f, 1.2f};
        const float dt = 0.01f;
        const int steps = 400;
        for (int i = 0; i < steps; ++i) {
            phys::VelocityVerlet(pos, vel, accel, dt);
        }
        const double t = static_cast<double>(steps) * static_cast<double>(dt);
        const double rx = 1.0 + 0.5 * t + 0.0 * t * t;
        const double ry = 2.0 - 1.0 * t - 0.5 * 9.8 * t * t;
        const double rz = 3.0 + 2.0 * t + 0.5 * 1.2 * t * t;
        CHECK(DNear(static_cast<double>(pos.x), rx, 1e-3));
        CHECK(DNear(static_cast<double>(pos.y), ry, 5e-2));
        CHECK(DNear(static_cast<double>(pos.z), rz, 2e-3));
        CHECK(DNear(static_cast<double>(vel.y), -1.0 - 9.8 * t, 1e-3));
    }

    // VelocityVerletCallable: harmonic oscillator bounded energy.
    {
        Vec3 pos{1.0f, 0.0f, 0.0f};
        Vec3 vel{0.0f, 1.0f, 0.0f};
        auto accel = [](const Vec3& p, const Vec3&) noexcept { return -p; };
        const auto energy = [](const Vec3& p, const Vec3& v) {
            return 0.5 * (static_cast<double>(LengthSq(p)) + static_cast<double>(LengthSq(v)));
        };
        const double initialEnergy = energy(pos, vel);
        double maxDrift = 0.0;
        for (int i = 0; i < 20000; ++i) {
            phys::VelocityVerletCallable(pos, vel, accel, 0.01f);
            const double drift = DAbs(energy(pos, vel) - initialEnergy);
            if (drift > maxDrift) maxDrift = drift;
        }
        CHECK(maxDrift < 2e-3);
        CHECK(DNear(static_cast<double>(pos.x), std::cos(200.0), 0.05));
        CHECK(DNear(static_cast<double>(vel.x), -std::sin(200.0), 0.05));
        CHECK(DNear(static_cast<double>(vel.y), std::cos(200.0), 0.05));
    }

    // RK4 on state array and pos/vel wrappers.
    {
        auto deriv = [](const float* in, float* out) noexcept {
            out[0] = in[1];
            out[1] = -in[0];
        };
        float state[2] = {1.0f, 0.0f};
        const float dt = 0.01f;
        const int steps = 628;
        for (int i = 0; i < steps; ++i) {
            phys::Rk4Step(state, dt, deriv);
        }
        const double t = static_cast<double>(steps) * static_cast<double>(dt);
        CHECK(DNear(static_cast<double>(state[0]), std::cos(t), 1e-4));
        CHECK(DNear(static_cast<double>(state[1]), -std::sin(t), 1e-4));

        Vec3 pos{1.0f, 0.0f, 0.0f};
        Vec3 vel{0.0f, 1.0f, 0.0f};
        auto accel = [](const Vec3& p, const Vec3&) noexcept { return -p; };
        for (int i = 0; i < steps; ++i) {
            phys::Rk4PosVel(pos, vel, accel, dt);
        }
        CHECK(DNear(static_cast<double>(pos.x), std::cos(t), 1e-4));
        CHECK(DNear(static_cast<double>(vel.x), -std::sin(t), 1e-4));
        CHECK(DNear(static_cast<double>(pos.y), std::sin(t), 1e-4));
        CHECK(DNear(static_cast<double>(vel.y), std::cos(t), 1e-4));
    }

    // Invalid steps are ignored with warnings.
    {
        Vec3 pos{1.0f, 2.0f, 3.0f};
        Vec3 vel{4.0f, 5.0f, 6.0f};
        phys::SemiImplicitEuler(pos, vel, Vec3{1, 1, 1}, -0.1f);
        CHECK(V3Near(pos, Vec3{1, 2, 3}, 0.0f) && V3Near(vel, Vec3{4, 5, 6}, 0.0f));
        phys::SemiImplicitEuler(pos, vel, Vec3{1, 1, 1},
                                std::numeric_limits<float>::quiet_NaN());
        CHECK(V3Near(pos, Vec3{1, 2, 3}, 0.0f));
        float st[2] = {1.0f, 0.0f};
        auto deriv = [](const float* in, float* out) noexcept {
            out[0] = in[1];
            out[1] = -in[0];
        };
        phys::Rk4Step(st, -1.0f, deriv);
        CHECK(st[0] == 1.0f && st[1] == 0.0f);
    }

    // Inertia tensors against double references.
    CHECK(V3Near(phys::InertiaSphere(2.0f, 0.5f), Vec3{0.2f, 0.2f, 0.2f}, 1e-6f));
    {
        const double m = 3.0;
        const double sx = 1.0;
        const double sy = 2.0;
        const double sz = 4.0;
        const Vec3 box = phys::InertiaBox(static_cast<float>(m), static_cast<float>(sx),
                                          static_cast<float>(sy), static_cast<float>(sz));
        CHECK(DNear(static_cast<double>(box.x), m / 12.0 * (sy * sy + sz * sz), 1e-5));
        CHECK(DNear(static_cast<double>(box.y), m / 12.0 * (sx * sx + sz * sz), 1e-5));
        CHECK(DNear(static_cast<double>(box.z), m / 12.0 * (sx * sx + sy * sy), 1e-5));
    }
    {
        const double m = 2.5;
        const double r = 0.4;
        const double h = 1.2;
        const Vec3 cyl = phys::InertiaCylinder(static_cast<float>(m), static_cast<float>(r),
                                               static_cast<float>(h));
        CHECK(DNear(static_cast<double>(cyl.y), 0.5 * m * r * r, 1e-5));
        CHECK(DNear(static_cast<double>(cyl.x), m * (3.0 * r * r + h * h) / 12.0, 1e-5));
        CHECK(DNear(static_cast<double>(cyl.x), static_cast<double>(cyl.z), 0.0));
    }
    {
        const float radius = 0.5f;
        const float height = 1.5f;
        const float mass = 2.0f;
        const Vec3 cap = phys::InertiaCapsule(mass, radius, height);
        const double pi = 3.14159265358979323846;
        const double rd = static_cast<double>(radius);
        const double hd = static_cast<double>(height);
        const double vc = pi * rd * rd * hd;
        const double vs = (4.0 / 3.0) * pi * rd * rd * rd;
        const double mc = static_cast<double>(mass) * vc / (vc + vs);
        const double ms = static_cast<double>(mass) * vs / (vc + vs);
        const double d = 0.5 * hd + 0.375 * rd;
        const double axial = 0.5 * mc * rd * rd + 0.4 * ms * rd * rd;
        const double radial = mc * (3.0 * rd * rd + hd * hd) / 12.0 +
                              (83.0 / 320.0) * ms * rd * rd + ms * d * d;
        CHECK(DNear(static_cast<double>(cap.y), axial, 1e-5));
        CHECK(DNear(static_cast<double>(cap.x), radial, 1e-5));
        CHECK(DNear(static_cast<double>(cap.x), static_cast<double>(cap.z), 0.0));
        const Vec3 sphereLike = phys::InertiaCapsule(mass, radius, 0.0f);
        const Vec3 sphere = phys::InertiaSphere(mass, radius);
        CHECK(V3Near(sphereLike, sphere, 1e-5f));
    }
    CHECK(V3Near(phys::InertiaSphere(-1.0f, 1.0f), Vec3{}, 0.0f));
    CHECK(V3Near(phys::InertiaBox(1.0f, 0.0f, 1.0f, 1.0f), Vec3{}, 0.0f));
    CHECK(V3Near(phys::InertiaCylinder(1.0f, 1.0f, -1.0f), Vec3{}, 0.0f));
    CHECK(V3Near(phys::InertiaCapsule(1.0f, 1.0f, -1.0f), Vec3{}, 0.0f));

    // Parallel axis theorem.
    {
        const Mat3 inertia{Vec3{2, 0, 0}, Vec3{0, 3, 0}, Vec3{0, 0, 4}};
        const Mat3 shifted = phys::ParallelAxis(inertia, 2.0f, Vec3{1.0f, 2.0f, -1.0f});
        const double m = 2.0;
        const double ox = 1.0;
        const double oy = 2.0;
        const double oz = -1.0;
        const double d2 = ox * ox + oy * oy + oz * oz;
        const double ex[3][3] = {{m * (d2 - ox * ox), -m * ox * oy, -m * ox * oz},
                                 {-m * oy * ox, m * (d2 - oy * oy), -m * oy * oz},
                                 {-m * oz * ox, -m * oz * oy, m * (d2 - oz * oz)}};
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                const double baseVal = row == col ? (row == 0 ? 2.0 : (row == 1 ? 3.0 : 4.0)) : 0.0;
                CHECK(DNear(static_cast<double>(shifted(row, col)), baseVal + ex[row][col], 1e-5));
            }
        }
        const Mat3 same = phys::ParallelAxis(inertia, 2.0f, Vec3{});
        CHECK(DNear(static_cast<double>(same(0, 0)), 2.0, 0.0));
        const Mat3 bad = phys::ParallelAxis(inertia, -1.0f, Vec3{});
        CHECK(bad(0, 0) == 0.0f && bad(1, 1) == 0.0f && bad(2, 2) == 0.0f);
    }

    // World inverse inertia and rotation.
    {
        const Vec3 principal{2.0f, 4.0f, 8.0f};
        const Quat identity{};
        const Mat3 invId = phys::WorldInverseInertia(principal, identity);
        CHECK(FNear(invId(0, 0), 0.5f, 1e-6f));
        CHECK(FNear(invId(1, 1), 0.25f, 1e-6f));
        CHECK(FNear(invId(2, 2), 0.125f, 1e-6f));
        CHECK(FNear(invId(0, 1), 0.0f, 1e-6f));
        const Quat rotZ = FromAxisAngle(Vec3{0, 0, 1}, kHalfPi);
        const Mat3 invRot = phys::WorldInverseInertia(principal, rotZ);
        CHECK(FNear(invRot(0, 0), 0.25f, 1e-5f));
        CHECK(FNear(invRot(1, 1), 0.5f, 1e-5f));
        CHECK(FNear(invRot(2, 2), 0.125f, 1e-5f));
        CHECK(FNear(invRot(0, 1), 0.0f, 1e-5f));
        const Quat tilt = FromAxisAngle(Vec3{0.3f, 0.7f, -0.2f}, 0.9f);
        const Mat3 localInertia{Vec3{2, 0, 0}, Vec3{0, 4, 0}, Vec3{0, 0, 8}};
        const Mat3 worldI = phys::RotateInertia(localInertia, tilt);
        const Mat3 worldInv = phys::WorldInverseInertia(principal, tilt);
        const Mat3 product = worldI * worldInv;
        for (int row = 0; row < 3; ++row) {
            for (int col = 0; col < 3; ++col) {
                CHECK(FNear(product(row, col), row == col ? 1.0f : 0.0f, 1e-4f));
            }
        }
        const Mat3 invLocal = phys::InverseInertiaMatrix(Vec3{0.0f, 2.0f, 4.0f});
        CHECK(invLocal(0, 0) == 0.0f);
        CHECK(FNear(invLocal(1, 1), 0.5f, 1e-6f));
        CHECK(FNear(invLocal(2, 2), 0.25f, 1e-6f));
        CHECK(phys::InverseInertiaMatrix(Vec3{-1.0f, 1.0f, 1.0f})(0, 0) == 0.0f);
    }

    // Quaternion derivative and integration.
    {
        const Quat q = FromAxisAngle(Vec3{0, 1, 0}, 0.7f);
        const Vec3 omega{0.2f, -0.4f, 0.6f};
        const Quat qd = phys::QuatDerivative(q, omega);
        const Quat omegaQ{omega.x, omega.y, omega.z, 0.0f};
        const Quat ref = Hamilton(omegaQ, q) * 0.5f;
        CHECK(FNear(qd.x, ref.x, 1e-6f) && FNear(qd.y, ref.y, 1e-6f) &&
              FNear(qd.z, ref.z, 1e-6f) && FNear(qd.w, ref.w, 1e-6f));

        Quat qi{};
        const Vec3 omegaZ{0.0f, 0.0f, 3.0f};
        const float dt = 0.001f;
        const int steps = 1000;
        for (int i = 0; i < steps; ++i) {
            CHECK(phys::IntegrateOrientation(qi, omegaZ, dt));
        }
        const float angle = Asin(Clamp(qi.z, -1.0f, 1.0f)) * 2.0f;
        CHECK(FNear(angle, 3.0f, 5e-3f));
        CHECK(FNear(LengthSq(qi), 1.0f, 1e-4f));
        CHECK(FNear(qi.x, 0.0f, 1e-4f) && FNear(qi.y, 0.0f, 1e-4f));
        const Quat before = qi;
        CHECK(phys::IntegrateOrientation(qi, omegaZ, 0.0f));
        CHECK(FNear(qi.z, before.z, 0.0f) && FNear(qi.w, before.w, 0.0f));
        Quat badQ{std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f, 1.0f};
        CHECK(!phys::IntegrateOrientation(badQ, Vec3{}, 0.1f));
        Quat zeroQ{0.0f, 0.0f, 0.0f, 0.0f};
        CHECK(!phys::IntegrateOrientation(zeroQ, omegaZ, 0.1f));
        CHECK(zeroQ.w == 1.0f);
    }

    // RigidBody free fall (semi-implicit Euler) and force clearing.
    {
        phys::RigidBody body;
        CHECK(body.SetMass(2.0f));
        CHECK(body.SetInertiaTensor(phys::InertiaSphere(2.0f, 0.5f)));
        const Vec3 gravity{0.0f, -9.81f, 0.0f};
        const float dt = 0.01f;
        const int steps = 200;
        for (int i = 0; i < steps; ++i) {
            CHECK(body.AddForce(gravity * 2.0f));
            body.Integrate(dt);
        }
        const double dtd = static_cast<double>(dt);
        const double vy = -9.81 * dtd * static_cast<double>(steps);
        const double py = -9.81 * dtd * dtd * static_cast<double>(steps) *
                          static_cast<double>(steps + 1) * 0.5;
        CHECK(DNear(static_cast<double>(body.Velocity.y), vy, 1e-3));
        CHECK(DNear(static_cast<double>(body.Position.y), py, 1e-3));
        CHECK(body.Force.x == 0.0f && body.Force.y == 0.0f && body.Torque.y == 0.0f);
        CHECK(FNear(LengthSq(body.Orientation), 1.0f, 1e-6f));

        phys::RigidBody staticBody;
        staticBody.SetStatic();
        staticBody.Position = Vec3{3.0f, 4.0f, 5.0f};
        CHECK(staticBody.AddForce(Vec3{100.0f, 0.0f, 0.0f}, Vec3{0, 1, 0}));
        CHECK(staticBody.Integrate(0.1f));
        CHECK(V3Near(staticBody.Position, Vec3{3, 4, 5}, 0.0f));
        CHECK(V3Near(staticBody.Velocity, Vec3{}, 0.0f));

        // Free rotation: angular velocity stays constant for a sphere.
        phys::RigidBody spinning;
        spinning.SetMass(1.0f);
        spinning.SetInertiaTensor(phys::InertiaSphere(1.0f, 0.5f));
        spinning.AngularVelocity = Vec3{0.0f, 2.0f, 1.0f};
        for (int i = 0; i < 500; ++i) {
            CHECK(spinning.Integrate(0.01f));
        }
        CHECK(V3Near(spinning.AngularVelocity, Vec3{0, 2, 1}, 1e-4f));
        CHECK(FNear(LengthSq(spinning.Orientation), 1.0f, 1e-4f));

        // ApplyImpulse offset produces expected linear/angular change.
        phys::RigidBody imp;
        imp.SetMass(2.0f);
        imp.SetInertiaTensor(Vec3{1.0f, 1.0f, 1.0f});
        CHECK(phys::ApplyImpulse(imp, Vec3{0.0f, 0.0f, 4.0f}, Vec3{1.0f, 0.0f, 0.0f}));
        CHECK(V3Near(imp.Velocity, Vec3{0.0f, 0.0f, 2.0f}, 1e-6f));
        CHECK(V3Near(imp.AngularVelocity, Vec3{0.0f, -4.0f, 0.0f}, 1e-6f));
        CHECK(!phys::ApplyImpulse(imp, Vec3{std::numeric_limits<float>::quiet_NaN(), 0, 0},
                                  Vec3{}));

        phys::RigidBody badBody;
        badBody.Position = Vec3{std::numeric_limits<float>::quiet_NaN(), 0, 0};
        CHECK(!badBody.IsValid());
        CHECK(!badBody.Integrate(0.01f));
    }

    // Contact impulse: elastic head-on collision, restitution, friction clamp.
    {
        phys::RigidBody a;
        phys::RigidBody b;
        a.SetMass(1.0f);
        b.SetMass(1.0f);
        a.SetInertiaTensor(phys::InertiaSphere(1.0f, 0.5f));
        b.SetInertiaTensor(phys::InertiaSphere(1.0f, 0.5f));
        a.Position = Vec3{-0.5f, 0.0f, 0.0f};
        b.Position = Vec3{0.5f, 0.0f, 0.0f};
        a.Velocity = Vec3{2.0f, 0.0f, 0.0f};
        phys::ContactInput contact;
        contact.Position = Vec3{0.0f, 0.0f, 0.0f};
        contact.Normal = Vec3{1.0f, 0.0f, 0.0f};
        contact.Penetration = 0.0f;
        contact.Restitution = 1.0f;
        contact.Friction = 0.0f;
        const phys::ContactImpulseResult res = phys::SolveContactImpulse(a, b, contact);
        CHECK(res.Valid);
        CHECK(FNear(res.NormalImpulse, 2.0f, 1e-5f));
        CHECK(V3Near(a.Velocity, Vec3{0.0f, 0.0f, 0.0f}, 1e-5f));
        CHECK(V3Near(b.Velocity, Vec3{2.0f, 0.0f, 0.0f}, 1e-5f));
        const float keBefore = 0.5f * 1.0f * 4.0f;
        const float keAfter = 0.5f * 1.0f * 4.0f;
        CHECK(FNear(keBefore, keAfter, 1e-5f));
        CHECK(FNear(a.Velocity.x + b.Velocity.x, 2.0f, 1e-5f));

        // Inelastic restitution 0.5: relative speed = 0.5 * approach.
        phys::RigidBody a2;
        phys::RigidBody b2;
        a2.SetMass(1.0f);
        b2.SetMass(1.0f);
        a2.Position = Vec3{-0.5f, 0.0f, 0.0f};
        b2.Position = Vec3{0.5f, 0.0f, 0.0f};
        a2.Velocity = Vec3{2.0f, 0.0f, 0.0f};
        contact.Restitution = 0.5f;
        const phys::ContactImpulseResult res2 = phys::SolveContactImpulse(a2, b2, contact);
        CHECK(res2.Valid && FNear(res2.NormalImpulse, 1.5f, 1e-5f));
        CHECK(FNear(a2.Velocity.x, 0.5f, 1e-5f));
        CHECK(FNear(b2.Velocity.x, 1.5f, 1e-5f));
        CHECK(FNear(b2.Velocity.x - a2.Velocity.x, 1.0f, 1e-5f));
        CHECK(FNear(a2.Velocity.x + b2.Velocity.x, 2.0f, 1e-5f));
    }
    {
        // Frictionless normal denominator with rotation, momentum and angular
        // momentum conservation for an off-axis contact.
        phys::RigidBody a;
        phys::RigidBody b;
        a.SetMass(2.0f);
        b.SetMass(1.5f);
        a.SetInertiaTensor(phys::InertiaSphere(2.0f, 0.6f));
        b.SetInertiaTensor(phys::InertiaSphere(1.5f, 0.4f));
        a.Position = Vec3{-0.7f, 0.1f, 0.0f};
        b.Position = Vec3{0.6f, -0.2f, 0.1f};
        a.Velocity = Vec3{1.5f, -0.5f, 0.2f};
        b.Velocity = Vec3{-0.2f, 0.1f, 0.0f};
        a.AngularVelocity = Vec3{0.3f, -0.2f, 0.1f};
        b.AngularVelocity = Vec3{-0.1f, 0.4f, 0.2f};
        const Vec3 normal = DNormalize(Vec3{1.3f, -0.3f, -0.1f});
        const Vec3 point = Vec3{0.0f, 0.0f, 0.0f};
        phys::ContactInput contact;
        contact.Position = point;
        contact.Normal = normal;
        contact.Restitution = 0.6f;
        contact.Friction = 0.4f;

        const double massA = 2.0;
        const double massB = 1.5;
        const double inertiaA = 0.4 * massA * 0.6 * 0.6;
        const double inertiaB = 0.4 * massB * 0.4 * 0.4;
        const auto momentum = [&](const phys::RigidBody& body, double mass) {
            return Vec3{static_cast<float>(mass * static_cast<double>(body.Velocity.x)),
                        static_cast<float>(mass * static_cast<double>(body.Velocity.y)),
                        static_cast<float>(mass * static_cast<double>(body.Velocity.z))};
        };
        const Vec3 pBefore = momentum(a, massA) + momentum(b, massB);
        const auto spin = [](const phys::RigidBody& body, double inertia) {
            return Vec3{static_cast<float>(inertia * static_cast<double>(body.AngularVelocity.x)),
                        static_cast<float>(inertia * static_cast<double>(body.AngularVelocity.y)),
                        static_cast<float>(inertia * static_cast<double>(body.AngularVelocity.z))};
        };
        const auto angularMomentum = [&](const phys::RigidBody& body, double mass,
                                         double inertia) {
            return Cross(body.Position, momentum(body, mass)) + spin(body, inertia);
        };
        const Vec3 lBefore = angularMomentum(a, massA, inertiaA) +
                             angularMomentum(b, massB, inertiaB);

        // Verify denominator against explicit double formula.
        const Vec3 ra = point - a.Position;
        const Vec3 rb = point - b.Position;
        const double ta = std::sqrt(static_cast<double>(LengthSq(Cross(ra, normal))));
        const double tb = std::sqrt(static_cast<double>(LengthSq(Cross(rb, normal))));
        const double expectedDenom = 1.0 / massA + 1.0 / massB + ta * ta / inertiaA +
                                     tb * tb / inertiaB;
        const float gotDenom = phys::ContactDenominator(a, b, ra, rb, normal);
        CHECK(DNear(static_cast<double>(gotDenom), expectedDenom, 1e-3));

        const phys::ContactImpulseResult res = phys::SolveContactImpulse(a, b, contact);
        CHECK(res.Valid);
        CHECK(IsFinite(res.NormalImpulse) && res.NormalImpulse > 0.0f);
        CHECK(Abs(res.TangentImpulse) <= contact.Friction * res.NormalImpulse + 1e-5f);
        const Vec3 pAfter = momentum(a, massA) + momentum(b, massB);
        CHECK(V3Near(pAfter, pBefore, 2e-4f));
        const Vec3 lAfter = angularMomentum(a, massA, inertiaA) +
                            angularMomentum(b, massB, inertiaB);
        CHECK(V3Near(lAfter, lBefore, 5e-3f));
    }
    {
        // Coulomb friction clamp: ground contact, sliding body.
        phys::RigidBody ground;
        ground.SetStatic();
        phys::RigidBody body;
        body.SetMass(1.0f);
        body.SetInertiaTensor(phys::InertiaSphere(1.0f, 0.5f));
        body.Position = Vec3{0.0f, 1.0f, 0.0f};
        body.Velocity = Vec3{2.0f, -1.0f, 0.0f};
        phys::ContactInput contact;
        contact.Position = Vec3{0.0f, 0.0f, 0.0f};
        contact.Normal = Vec3{0.0f, 1.0f, 0.0f};
        contact.Restitution = 0.0f;
        contact.Friction = 0.5f;
        const phys::ContactImpulseResult res = phys::SolveContactImpulse(ground, body, contact);
        CHECK(res.Valid);
        CHECK(FNear(res.NormalImpulse, 1.0f, 1e-5f));
        CHECK(FNear(res.TangentImpulse, -2.0f / 11.0f, 1e-4f));
        CHECK(body.Velocity.y == 0.0f);
        CHECK(FNear(body.Velocity.x, 20.0f / 11.0f, 1e-4f));
        CHECK(Abs(body.AngularVelocity.z + 2.0f / 11.0f * 10.0f) < 1e-3f);
        const Vec3 contactVelocity =
            body.Velocity + Cross(body.AngularVelocity, Vec3{0.0f, -1.0f, 0.0f});
        CHECK(V3Near(contactVelocity, Vec3{}, 1e-4f));

        phys::RigidBody ground2;
        ground2.SetStatic();
        phys::RigidBody body2;
        body2.SetMass(1.0f);
        body2.SetInertiaTensor(phys::InertiaSphere(1.0f, 0.5f));
        body2.Position = Vec3{0.0f, 1.0f, 0.0f};
        body2.Velocity = Vec3{2.0f, -1.0f, 0.0f};
        contact.Friction = 0.05f;
        const phys::ContactImpulseResult resClamp =
            phys::SolveContactImpulse(ground2, body2, contact);
        CHECK(resClamp.Valid);
        CHECK(FNear(resClamp.TangentImpulse, -0.05f, 1e-5f));
        CHECK(FNear(Abs(resClamp.TangentImpulse), contact.Friction * resClamp.NormalImpulse,
                    1e-5f));
        CHECK(Abs(body2.Velocity.x) > 1.0f);

        // Static-static contact: no impulse, finite result; degenerate cases.
        phys::RigidBody s1;
        phys::RigidBody s2;
        s1.SetStatic();
        s2.SetStatic();
        phys::ContactInput staticContact;
        staticContact.Normal = Vec3{0.0f, 1.0f, 0.0f};
        const phys::ContactImpulseResult staticRes =
            phys::SolveContactImpulse(s1, s2, staticContact);
        CHECK(staticRes.Valid && staticRes.NormalImpulse == 0.0f);
        phys::ContactInput zeroNormal;
        zeroNormal.Normal = Vec3{};
        CHECK(!phys::SolveContactImpulse(ground, body, zeroNormal).Valid);
        phys::ContactInput nanContact;
        nanContact.Position = Vec3{std::numeric_limits<float>::quiet_NaN(), 0, 0};
        CHECK(!phys::SolveContactImpulse(ground, body, nanContact).Valid);
        phys::ContactInput separating;
        separating.Normal = Vec3{0.0f, 1.0f, 0.0f};
        phys::RigidBody rising;
        rising.SetMass(1.0f);
        rising.Velocity = Vec3{0.0f, 2.0f, 0.0f};
        const phys::ContactImpulseResult sepRes =
            phys::SolveContactImpulse(ground, rising, separating);
        CHECK(sepRes.Valid && sepRes.NormalImpulse == 0.0f);
        CHECK(FNear(rising.Velocity.y, 2.0f, 0.0f));
    }

    // Baumgarte and XPBD corrections.
    {
        CHECK(FNear(phys::BaumgarteCorrection(0.1f, 0.2f, 0.01f), 0.018f, 1e-6f));
        CHECK(phys::BaumgarteCorrection(0.005f, 0.2f, 0.01f) == 0.0f);
        CHECK(phys::BaumgarteCorrection(1.0f, -0.2f, 0.0f) == 0.0f);
        phys::RigidBody a;
        phys::RigidBody b;
        a.SetMass(1.0f);
        b.SetMass(3.0f);
        const float corrected = phys::ApplyBaumgartePosition(a, b, Vec3{1, 0, 0}, 0.11f,
                                                             0.2f, 0.01f);
        CHECK(FNear(corrected, 0.02f, 1e-6f));
        CHECK(DNear(static_cast<double>(a.Position.x), -0.02 * 0.75, 1e-5));
        CHECK(DNear(static_cast<double>(b.Position.x), 0.02 * 0.25, 1e-5));
        phys::RigidBody sa;
        phys::RigidBody sb;
        sa.SetStatic();
        sb.SetStatic();
        CHECK(phys::ApplyBaumgartePosition(sa, sb, Vec3{1, 0, 0}, 0.2f) == 0.0f);
        CHECK(phys::ApplyBaumgartePosition(a, b, Vec3{}, 0.2f) == 0.0f);

        float lambda = 0.0f;
        const float delta0 = phys::XpbdLambdaUpdate(-0.5f, 0.0f, 0.01f, 2.0f, lambda);
        CHECK(FNear(delta0, 0.25f, 1e-6f));
        CHECK(FNear(lambda, 0.25f, 1e-6f));
        float lambda2 = 0.0f;
        const float compliance = 0.01f;
        const float dt = 0.01f;
        const float alphaTilde = compliance / (dt * dt);
        const float deltaCompliance =
            phys::XpbdLambdaUpdate(-0.5f, compliance, dt, 2.0f, lambda2);
        CHECK(FNear(deltaCompliance, 0.5f / (2.0f + alphaTilde), 1e-4f));
        float accLambda = 0.1f;
        const float deltaAcc = phys::XpbdLambdaUpdate(-0.3f, 0.02f, 0.01f, 1.0f, accLambda);
        const float expectedDelta = (0.3f - 0.02f / 0.0001f * 0.1f) / (1.0f + 0.02f / 0.0001f);
        CHECK(FNear(deltaAcc, expectedDelta, 1e-4f));
        CHECK(FNear(accLambda, 0.1f + expectedDelta, 1e-4f));
        CHECK(phys::XpbdLambdaUpdate(-0.5f, 0.0f, 0.0f, 2.0f, lambda) == 0.0f);
        CHECK(phys::XpbdLambdaUpdate(-0.5f, -1.0f, 0.01f, 2.0f, lambda) == 0.0f);

        // Two dynamic bodies, center contact offsets: translational projection.
        phys::RigidBody pa;
        phys::RigidBody pb;
        pa.SetMass(1.0f);
        pb.SetMass(1.0f);
        pa.SetInertiaTensor(Vec3{});
        pb.SetInertiaTensor(Vec3{});
        pa.Position = Vec3{-0.25f, 0.0f, 0.0f};
        pb.Position = Vec3{0.25f, 0.0f, 0.0f};
        float xpbdLambda = 0.0f;
        float outDelta = 0.0f;
        CHECK(phys::XpbdContact(pa, pb, Vec3{0.0f, 0.0f, 0.0f}, Vec3{1.0f, 0.0f, 0.0f},
                                0.5f, 0.0f, 0.01f, xpbdLambda, outDelta));
        CHECK(FNear(outDelta, 0.25f, 1e-5f));
        CHECK(FNear(xpbdLambda, 0.25f, 1e-5f));
        CHECK(DNear(static_cast<double>(pa.Position.x), -0.5, 1e-5));
        CHECK(DNear(static_cast<double>(pb.Position.x), 0.5, 1e-5));
        float noLambda = 0.0f;
        float noDelta = 0.0f;
        CHECK(phys::XpbdContact(pa, pb, Vec3{0.0f, 0.0f, 0.0f}, Vec3{1.0f, 0.0f, 0.0f},
                                -0.1f, 0.0f, 0.01f, noLambda, noDelta));
        CHECK(noLambda == 0.0f && noDelta == 0.0f);
        CHECK(!phys::XpbdContact(pa, pb, Vec3{}, Vec3{}, 0.1f, 0.0f, 0.01f, noLambda, noDelta));
        const float gradientMass = phys::XpbdGradientMass(pa, pb, Vec3{}, Vec3{},
                                                          Vec3{-1, 0, 0}, Vec3{1, 0, 0});
        CHECK(FNear(gradientMass, 2.0f, 1e-6f));

        // Extreme finite dt/compliance must stay finite or reject untouched.
        float tinyLambda1 = 0.0f;
        const float tinyDelta1 =
            phys::XpbdLambdaUpdate(-0.5f, 1e-30f, 1e-25f, 2.0f, tinyLambda1);
        CHECK(IsFinite(tinyDelta1) && IsFinite(tinyLambda1));
        CHECK(tinyDelta1 > 0.0f && tinyDelta1 <= 0.5f);
        float tinyLambda2 = 0.0f;
        const float tinyDelta2 =
            phys::XpbdLambdaUpdate(-0.5f, 1e-20f, 1e-25f, 2.0f, tinyLambda2);
        CHECK(IsFinite(tinyDelta2) && IsFinite(tinyLambda2));
        CHECK(tinyDelta2 > 0.0f && tinyDelta2 <= 0.5f);
        float subLambda = 0.0f;
        const float subDelta =
            phys::XpbdLambdaUpdate(-0.5f, 3.0e38f, 1.4e-45f, 2.0f, subLambda);
        CHECK(IsFinite(subDelta) && IsFinite(subLambda));
        float overflowLambda = 1e38f;
        const float overflowDelta =
            phys::XpbdLambdaUpdate(-3.0e38f, 0.0f, 1.0f, 1e-38f, overflowLambda);
        CHECK(overflowDelta == 0.0f);
        CHECK(overflowLambda == 1e38f);
        float zeroLambda = 1.25f;
        CHECK(phys::XpbdLambdaUpdate(-0.5f, 0.0f, 0.01f, 0.0f, zeroLambda) == 0.0f);
        CHECK(zeroLambda == 1.25f);

        phys::RigidBody ea;
        phys::RigidBody eb;
        ea.SetMass(1.0f);
        eb.SetMass(1.0f);
        ea.SetInertiaTensor(Vec3{});
        eb.SetInertiaTensor(Vec3{});
        ea.Position = Vec3{-0.25f, 0.0f, 0.0f};
        eb.Position = Vec3{0.25f, 0.0f, 0.0f};
        float tinyContactLambda = 0.0f;
        float tinyContactDelta = 0.0f;
        const bool tinyContactOk = phys::XpbdContact(
            ea, eb, Vec3{0.0f, 0.0f, 0.0f}, Vec3{1.0f, 0.0f, 0.0f}, 0.5f, 1e-30f, 1e-25f,
            tinyContactLambda, tinyContactDelta);
        CHECK(IsFinite(ea.Position.x) && IsFinite(eb.Position.x));
        CHECK(IsFinite(tinyContactLambda) && IsFinite(tinyContactDelta));
        if (!tinyContactOk) {
            CHECK(ea.Position.x == -0.25f && eb.Position.x == 0.25f);
            CHECK(tinyContactLambda == 0.0f && tinyContactDelta == 0.0f);
        } else {
            CHECK(tinyContactDelta > 0.0f);
            CHECK(FNear(tinyContactLambda, tinyContactDelta, 1e-30f));
        }

        // Extreme finite lambda/compliance: either finite success or untouched.
        ea.Position = Vec3{-0.25f, 0.0f, 0.0f};
        eb.Position = Vec3{0.25f, 0.0f, 0.0f};
        float bigLambda = 3.0e38f;
        float bigDelta = 0.0f;
        const bool bigOk = phys::XpbdContact(
            ea, eb, Vec3{0.0f, 0.0f, 0.0f}, Vec3{1.0f, 0.0f, 0.0f}, 0.5f, 3.0e38f, 1.0f,
            bigLambda, bigDelta);
        if (bigOk) {
            CHECK(IsFinite(ea.Position.x) && IsFinite(eb.Position.x));
            CHECK(IsFinite(bigLambda) && IsFinite(bigDelta));
        } else {
            CHECK(ea.Position.x == -0.25f && eb.Position.x == 0.25f);
            CHECK(bigLambda == 3.0e38f && bigDelta == 0.0f);
        }

        // Non-finite gradient mass (overflowing inverse-mass sum) must reject
        // without mutating bodies, orientation or accumulated lambda.
        phys::RigidBody ga;
        phys::RigidBody gb;
        ga.SetMass(1.0f);
        gb.SetMass(1.0f);
        ga.InverseMass = 3.0e38f;
        gb.InverseMass = 3.0e38f;
        ga.Position = Vec3{-0.25f, 0.0f, 0.0f};
        gb.Position = Vec3{0.25f, 0.0f, 0.0f};
        const Quat gaOri = ga.Orientation;
        const Quat gbOri = gb.Orientation;
        float rejectLambda = 7.0f;
        float rejectDelta = 9.0f;
        const bool rejected = phys::XpbdContact(
            ga, gb, Vec3{0.0f, 0.0f, 0.0f}, Vec3{1.0f, 0.0f, 0.0f}, 0.5f, 0.0f, 0.01f,
            rejectLambda, rejectDelta);
        CHECK(!rejected);
        CHECK(ga.Position.x == -0.25f && gb.Position.x == 0.25f);
        CHECK(rejectLambda == 7.0f && rejectDelta == 0.0f);
        CHECK(FNear(ga.Orientation.w, gaOri.w, 0.0f) &&
              FNear(gb.Orientation.w, gbOri.w, 0.0f));
    }

    // Forces: spring-damper, drag, buoyancy.
    {
        CHECK(FNear(phys::SpringDamperForce(2.0f, -3.0f, 10.0f, 4.0f), -20.0f + 12.0f, 1e-6f));
        const Vec3 sf = phys::SpringDamperForce(Vec3{0.5f, -1.0f, 0.0f},
                                                Vec3{1.0f, 2.0f, -1.0f}, 10.0f, 2.0f);
        CHECK(V3Near(sf, Vec3{-5.0f - 2.0f, 10.0f - 4.0f, 2.0f}, 1e-6f));
        CHECK(phys::SpringDamperForce(1.0f, 0.0f, -1.0f, 0.0f) == 0.0f);
        CHECK(phys::SpringDamperForce(1.0f, 0.0f, 1.0f, -1.0f) == 0.0f);

        const Vec3 vel{3.0f, -4.0f, 0.0f};
        const float rho = 1.225f;
        const float cd = 0.47f;
        const float area = 0.5f;
        const Vec3 drag = phys::AerodynamicDrag(vel, rho, cd, area);
        const double speed = 5.0;
        const double factor = -0.5 * static_cast<double>(rho) * static_cast<double>(cd) *
                              static_cast<double>(area) * speed;
        CHECK(DNear(static_cast<double>(drag.x), factor * 3.0, 1e-4));
        CHECK(DNear(static_cast<double>(drag.y), factor * -4.0, 1e-4));
        CHECK(DNear(static_cast<double>(drag.z), 0.0, 1e-5));
        CHECK(Dot(drag, vel) < 0.0f);
        const Vec3 drag2 = phys::AerodynamicDrag(vel * 2.0f, rho, cd, area);
        CHECK(DNear(static_cast<double>(Length(drag2)) / static_cast<double>(Length(drag)), 4.0,
                    1e-3));
        CHECK(V3Near(phys::AerodynamicDrag(Vec3{}, rho, cd, area), Vec3{}, 0.0f));
        CHECK(V3Near(phys::AerodynamicDrag(vel, -1.0f, cd, area), Vec3{}, 0.0f));

        const Vec3 gravity{0.0f, -9.81f, 0.0f};
        const Vec3 buoy = phys::BuoyancyForce(1000.0f, 0.002f, gravity);
        CHECK(DNear(static_cast<double>(buoy.y), 1000.0 * 0.002 * 9.81, 1e-2));
        CHECK(FNear(buoy.x, 0.0f, 0.0f) && FNear(buoy.z, 0.0f, 0.0f));
        CHECK(DNear(static_cast<double>(phys::BuoyancyForceMagnitude(1000.0f, 0.002f, 9.81f)),
                    19.62, 1e-3));
        CHECK(phys::BuoyancyForceMagnitude(-1.0f, 1.0f, 9.81f) == 0.0f);
        CHECK(V3Near(phys::BuoyancyForce(1.0f, -1.0f, gravity), Vec3{}, 0.0f));
    }
}

// ---------------------------------------------------------------------------
// Rendering
// ---------------------------------------------------------------------------

double BrdfHemisphereReflectance(const Vec3& normal, const Vec3& view, const Vec3& color,
                                 float metallic, float roughness) {
    // Build orthonormal basis around normal.
    Vec3 n = DNormalize(normal);
    const Vec3 helper = Abs(n.z) < 0.9f ? Vec3{0, 0, 1} : Vec3{1, 0, 0};
    Vec3 t = DNormalize(Cross(helper, n));
    Vec3 b = Cross(n, t);
    const int thetaSteps = 96;
    const int phiSteps = 192;
    const double pi = 3.14159265358979323846;
    double maxChannel = 0.0;
    double sumR = 0.0;
    double sumG = 0.0;
    double sumB = 0.0;
    for (int it = 0; it < thetaSteps; ++it) {
        const double theta = pi * 0.5 * (static_cast<double>(it) + 0.5) /
                             static_cast<double>(thetaSteps);
        const double sinTheta = std::sin(theta);
        const double cosTheta = std::cos(theta);
        const double dTheta = pi * 0.5 / static_cast<double>(thetaSteps);
        const double dPhi = 2.0 * pi / static_cast<double>(phiSteps);
        for (int ip = 0; ip < phiSteps; ++ip) {
            const double phi = 2.0 * pi * static_cast<double>(ip) /
                               static_cast<double>(phiSteps);
            const double cx = sinTheta * std::cos(phi);
            const double cy = sinTheta * std::sin(phi);
            const double cz = cosTheta;
            const Vec3 light{
                static_cast<float>(static_cast<double>(t.x) * cx +
                                   static_cast<double>(b.x) * cy +
                                   static_cast<double>(n.x) * cz),
                static_cast<float>(static_cast<double>(t.y) * cx +
                                   static_cast<double>(b.y) * cy +
                                   static_cast<double>(n.y) * cz),
                static_cast<float>(static_cast<double>(t.z) * cx +
                                   static_cast<double>(b.z) * cy +
                                   static_cast<double>(n.z) * cz)};
            const render::BrdfTerms terms =
                render::CookTorranceTerms(normal, view, light, color, metallic, roughness);
            const double weight = sinTheta * cosTheta * dTheta * dPhi;
            sumR += static_cast<double>(terms.Total.x) * weight;
            sumG += static_cast<double>(terms.Total.y) * weight;
            sumB += static_cast<double>(terms.Total.z) * weight;
        }
    }
    maxChannel = sumR > sumG ? sumR : sumG;
    maxChannel = maxChannel > sumB ? maxChannel : sumB;
    return maxChannel;
}

void TestRender() {
    // GGX NDF reference and special cases.
    for (int i = 0; i < 20; ++i) {
        const float nh = static_cast<float>(i) / 19.0f;
        for (int j = 1; j <= 10; ++j) {
            const float roughness = static_cast<float>(j) / 10.0f;
            const double alpha = static_cast<double>(roughness) * static_cast<double>(roughness);
            const double a2 = alpha * alpha;
            const double nhd = static_cast<double>(nh);
            const double denom = nhd * nhd * (a2 - 1.0) + 1.0;
            const double ref = a2 / (3.14159265358979323846 * denom * denom);
            const double got = static_cast<double>(render::GgxNdf(nh, roughness));
            CHECK(DAbs(got - ref) <= 1e-5 + 2e-4 * DAbs(ref));
        }
    }
    CHECK(FNear(render::GgxNdf(1.0f, 1.0f), kInvPi, 1e-6f));
    CHECK(FNear(render::GgxNdf(1.0f, 0.5f), 16.0f * kInvPi, 1e-4f));
    CHECK(FNear(render::GgxNdf(0.0f, 0.5f), 0.0625f * kInvPi, 1e-6f));
    CHECK(render::GgxNdf(0.5f, 0.0f) == 0.0f);
    CHECK(render::GgxNdf(1.0f, 0.0f) == 0.0f);
    CHECK(render::GgxNdf(std::numeric_limits<float>::quiet_NaN(), 0.5f) == 0.0f);
    CHECK(render::GgxNdf(0.5f, -1.0f) >= 0.0f && IsFinite(render::GgxNdf(0.5f, -1.0f)));

    // Smith Schlick-GGX geometry.
    for (int i = 1; i <= 10; ++i) {
        const float nv = static_cast<float>(i) / 10.0f;
        const float nl = static_cast<float>(11 - i) / 10.0f;
        for (int j = 0; j <= 10; ++j) {
            const float roughness = static_cast<float>(j) / 10.0f;
            const float gd = render::GeometrySchlickGgxDirect(nv, nl, roughness);
            const float gi = render::GeometrySchlickGgxIbl(nv, nl, roughness);
            CHECK(gd >= 0.0f && gd <= 1.0f);
            CHECK(gi >= 0.0f && gi <= 1.0f);
            const float swapped = render::GeometrySchlickGgxDirect(nl, nv, roughness);
            CHECK(FNear(gd, swapped, 1e-6f));
            const float kd = (roughness + 1.0f) * (roughness + 1.0f) / 8.0f;
            const float ki = roughness * roughness * 0.5f;
            const float refD = (nv / (nv * (1.0f - kd) + kd)) *
                               (nl / (nl * (1.0f - kd) + kd));
            const float refI = (nv / (nv * (1.0f - ki) + ki)) *
                               (nl / (nl * (1.0f - ki) + ki));
            CHECK(FNear(gd, refD, 1e-5f));
            CHECK(FNear(gi, refI, 1e-5f));
        }
    }
    CHECK(render::GeometrySmith(1.0f, 1.0f, 0.5f, true) == 1.0f);
    CHECK(render::GeometrySmith(1.0f, 1.0f, 0.5f, false) == 1.0f);
    CHECK(render::GeometrySmith(0.0f, 1.0f, 0.5f, false) == 0.0f);
    CHECK(render::GeometrySmith(0.0f, 1.0f, 0.5f, true) == 0.0f);
    CHECK(render::GeometrySchlickGgxDirect(std::numeric_limits<float>::quiet_NaN(), 1.0f, 0.5f) ==
          0.0f);
    CHECK(render::GeometrySchlickGgxIbl(1.0f, std::numeric_limits<float>::infinity(), 0.5f) ==
          0.0f);
    CHECK(render::GeometrySmith(1.0f, 1.0f, 0.5f, true) >=
          render::GeometrySmith(1.0f, 1.0f, 0.5f, false));

    // Fresnel-Schlick and roughness-aware variant.
    for (int i = 0; i <= 20; ++i) {
        const float c = static_cast<float>(i) / 20.0f;
        const float f = render::FresnelSchlick(c, 0.04f);
        const double ref = 0.04 + 0.96 * std::pow(1.0 - static_cast<double>(c), 5.0);
        CHECK(DNear(static_cast<double>(f), ref, 1e-5));
        const float fr = render::FresnelSchlickRoughness(c, 0.04f, 0.5f);
        const double maxF = std::fmax(0.5, 0.04);
        const double refR = 0.04 + (maxF - 0.04) * std::pow(1.0 - static_cast<double>(c), 5.0);
        CHECK(DNear(static_cast<double>(fr), refR, 1e-5));
    }
    CHECK(FNear(render::FresnelSchlick(1.0f, 0.04f), 0.04f, 0.0f));
    CHECK(FNear(render::FresnelSchlick(0.0f, 0.04f), 1.0f, 1e-5f));
    CHECK(FNear(render::FresnelSchlickRoughness(0.3f, 0.04f, 1.0f), 0.04f, 1e-5f));
    CHECK(render::FresnelSchlick(std::numeric_limits<float>::quiet_NaN(), 0.04f) == 0.0f);
    CHECK(render::FresnelSchlickRoughness(0.5f, 0.04f, -1.0f) >= 0.0f);
    const Vec3 fVec = render::FresnelSchlick(0.25f, Vec3{0.1f, 0.2f, 0.3f});
    CHECK(FNear(fVec.x, render::FresnelSchlick(0.25f, 0.1f), 1e-6f));
    CHECK(FNear(fVec.y, render::FresnelSchlick(0.25f, 0.2f), 1e-6f));
    CHECK(FNear(fVec.z, render::FresnelSchlick(0.25f, 0.3f), 1e-6f));

    // Cook-Torrance: reciprocity, sanity, energy bound.
    {
        const Vec3 n = DNormalize(Vec3{0.0f, 0.0f, 1.0f});
        const Vec3 v = DNormalize(Vec3{0.4f, 0.2f, 0.9f});
        const Vec3 l = DNormalize(Vec3{-0.5f, 0.4f, 0.75f});
        const Vec3 albedo{0.8f, 0.5f, 0.2f};
        const render::BrdfTerms forward = render::CookTorranceTerms(n, v, l, albedo, 0.3f, 0.45f);
        const render::BrdfTerms backward = render::CookTorranceTerms(n, l, v, albedo, 0.3f, 0.45f);
        CHECK(V3Near(forward.Total, backward.Total, 1e-5f));
        CHECK(V3Near(forward.Specular, backward.Specular, 1e-5f));
        CHECK(V3Near(forward.Diffuse, backward.Diffuse, 1e-5f));
        CHECK(FNear(forward.Ndf, backward.Ndf, 1e-5f));
        CHECK(FNear(forward.Geometry, backward.Geometry, 1e-5f));
        CHECK(forward.Ndf >= 0.0f && forward.Geometry >= 0.0f && forward.Geometry <= 1.0f);
        CHECK(forward.Total.x >= 0.0f && forward.Total.y >= 0.0f && forward.Total.z >= 0.0f);
        CHECK(IsFinite(forward.Total.x) && IsFinite(forward.Total.y) &&
              IsFinite(forward.Total.z));
        CHECK(forward.Fresnel.x >= 0.0f && forward.Fresnel.x <= 1.0f);

        const Vec3 metal = render::CookTorranceBrdf(n, n, n, albedo, 1.0f, 0.3f);
        CHECK(FNear(metal.x, render::CookTorranceTerms(n, n, n, albedo, 1.0f, 0.3f).Specular.x,
                    1e-6f));
        const render::BrdfTerms dielectric = render::CookTorranceTerms(n, n, n, Vec3{1, 1, 1}, 0.0f, 0.5f);
        CHECK(dielectric.Diffuse.x > 0.2f);
        const render::BrdfTerms metalTerms = render::CookTorranceTerms(n, n, n, albedo, 1.0f, 0.5f);
        CHECK(metalTerms.Diffuse.x == 0.0f && metalTerms.Diffuse.y == 0.0f &&
              metalTerms.Diffuse.z == 0.0f);

        // Backface and degenerate inputs produce zero.
        const render::BrdfTerms back = render::CookTorranceTerms(n, n, Vec3{0.0f, 0.0f, -1.0f}, albedo,
                                                          0.0f, 0.5f);
        CHECK(V3Near(back.Total, Vec3{}, 0.0f));
        const render::BrdfTerms zeroN = render::CookTorranceTerms(Vec3{}, n, n, albedo, 0.0f, 0.5f);
        CHECK(V3Near(zeroN.Total, Vec3{}, 0.0f));
        const render::BrdfTerms nanTerms = render::CookTorranceTerms(
            Vec3{std::numeric_limits<float>::quiet_NaN(), 0, 0}, n, n, albedo, 0.0f, 0.5f);
        CHECK(V3Near(nanTerms.Total, Vec3{}, 0.0f));
        const render::BrdfTerms clamped = render::CookTorranceTerms(n, n, n, Vec3{0.5f, 0.5f, 0.5f},
                                                            5.0f, 5.0f);
        CHECK(IsFinite(clamped.Total.x));

        // Directional-hemispherical reflectance must stay <= 1.
        const Vec3 casesAlbedo[3] = {{1.0f, 1.0f, 1.0f}, {0.8f, 0.5f, 0.2f}, {0.1f, 0.9f, 0.4f}};
        const float casesMetal[3] = {0.0f, 0.5f, 1.0f};
        const float casesRough[3] = {0.3f, 0.6f, 1.0f};
        for (int ia = 0; ia < 3; ++ia) {
            for (int im = 0; im < 3; ++im) {
                for (int ir = 0; ir < 3; ++ir) {
                    const Vec3 viewA = DNormalize(Vec3{0.0f, 0.0f, 1.0f});
                    const double refl = BrdfHemisphereReflectance(
                        n, viewA, casesAlbedo[ia], casesMetal[im], casesRough[ir]);
                    CHECK(refl > 0.0);
                    CHECK(refl <= 1.03);
                    const Vec3 viewB = DNormalize(Vec3{0.3f, 0.2f, 0.9f});
                    const double reflB = BrdfHemisphereReflectance(
                        n, viewB, casesAlbedo[ia], casesMetal[im], casesRough[ir]);
                    CHECK(reflB > 0.0 && reflB <= 1.03);
                }
            }
        }
    }

    // Tone mapping references.
    for (int i = 0; i <= 50; ++i) {
        const float x = static_cast<float>(i) * 0.2f;
        const double xd = static_cast<double>(x);
        const double nark = xd * (2.51 * xd + 0.03) / (xd * (2.43 * xd + 0.59) + 0.14);
        const double refNark = std::fmin(std::fmax(nark, 0.0), 1.0);
        CHECK(DNear(static_cast<double>(render::AcesFilmicNarkowicz(x)), refNark, 1e-5));
        CHECK(DNear(static_cast<double>(render::Reinhard(x)), xd / (1.0 + xd), 1e-5));
    }
    CHECK(render::AcesFilmicNarkowicz(std::numeric_limits<float>::quiet_NaN()) == 0.0f);
    CHECK(render::AcesFilmicNarkowicz(-1.0f) == 0.0f);
    CHECK(render::AcesFilmicNarkowicz(1000.0f) <= 1.0f);
    {
        const Vec3 hdr{1.0f, 2.0f, 4.0f};
        const Vec3 nk = render::AcesFilmicNarkowicz(hdr, 2.0f);
        CHECK(FNear(nk.x, render::AcesFilmicNarkowicz(2.0f), 1e-6f));
        CHECK(FNear(nk.y, render::AcesFilmicNarkowicz(4.0f), 1e-6f));
        CHECK(FNear(nk.z, render::AcesFilmicNarkowicz(8.0f), 1e-6f));
        const Vec3 hill = render::AcesFilmicHill(Vec3{1.0f, 0.5f, 4.0f}, 1.0f);
        const double sc = 1.0 / 0.6;
        const double r = 1.0 * sc;
        const double g = 0.5 * sc;
        const double b = 4.0 * sc;
        const double ir = 0.59719 * r + 0.35458 * g + 0.04823 * b;
        const double ig = 0.07600 * r + 0.90834 * g + 0.01566 * b;
        const double ib = 0.02840 * r + 0.13383 * g + 0.83777 * b;
        auto rrt = [](double v) {
            return (v * (v + 0.0245786) - 0.000090537) /
                   (v * (0.983729 * v + 0.4329510) + 0.238081);
        };
        const double fr = rrt(ir);
        const double fg = rrt(ig);
        const double fb = rrt(ib);
        const double orr = 1.60475 * fr - 0.53108 * fg - 0.07367 * fb;
        const double org = -0.10208 * fr + 1.10813 * fg - 0.00605 * fb;
        const double orb = -0.00327 * fr - 0.07276 * fg + 1.07602 * fb;
        CHECK(DNear(static_cast<double>(hill.x), std::fmin(std::fmax(orr, 0.0), 1.0), 2e-5));
        CHECK(DNear(static_cast<double>(hill.y), std::fmin(std::fmax(org, 0.0), 1.0), 2e-5));
        CHECK(DNear(static_cast<double>(hill.z), std::fmin(std::fmax(orb, 0.0), 1.0), 2e-5));
        CHECK(V3Near(render::AcesFilmicHill(Vec3{}, 1.0f), Vec3{}, 1e-6f));
        const Vec3 high = render::AcesFilmicHill(Vec3{1000.0f, 1000.0f, 1000.0f}, 1.0f);
        CHECK(high.x >= 0.0f && high.x <= 1.0f && IsFinite(high.x));
        CHECK(V3Near(render::AcesFilmicHill(Vec3{1, 1, 1},
                                            std::numeric_limits<float>::quiet_NaN()),
                     Vec3{}, 0.0f));

        const Vec3 red = render::Reinhard(Vec3{1.0f, 3.0f, 0.0f});
        CHECK(FNear(red.x, 0.5f, 1e-6f) && FNear(red.y, 0.75f, 1e-6f) && red.z == 0.0f);
        const Vec3 ext = render::ReinhardExtended(Vec3{4.0f, 4.0f, 4.0f}, 4.0f);
        CHECK(FNear(ext.x, 1.0f, 1e-6f));

        // HDR overflow/underflow regressions for tone mappers.
        const float maxFloat = std::numeric_limits<float>::max();
        CHECK(FNear(render::AcesFilmicNarkowicz(1e20f), 1.0f, 1e-6f));
        CHECK(FNear(render::AcesFilmicNarkowicz(maxFloat), 1.0f, 1e-6f));
        CHECK(IsFinite(render::AcesRrtOdtFit(maxFloat)) &&
              render::AcesRrtOdtFit(maxFloat) > 1.0f);
        const Vec3 nkMax =
            render::AcesFilmicNarkowicz(Vec3{maxFloat, 1e20f, 1.0f}, maxFloat);
        CHECK(IsFinite(nkMax.x) && IsFinite(nkMax.y) && IsFinite(nkMax.z));
        CHECK(FNear(nkMax.x, 1.0f, 1e-6f) && FNear(nkMax.y, 1.0f, 1e-6f));
        const Vec3 hill1e20 =
            render::AcesFilmicHill(Vec3{1e20f, 1e20f, 1e20f}, 1.0f);
        CHECK(IsFinite(hill1e20.x) && hill1e20.x >= 0.99f && hill1e20.x <= 1.0f);
        const Vec3 hillMax =
            render::AcesFilmicHill(Vec3{maxFloat, maxFloat, maxFloat}, maxFloat);
        CHECK(IsFinite(hillMax.x) && IsFinite(hillMax.y) && IsFinite(hillMax.z));
        CHECK(hillMax.x >= 0.99f && hillMax.x <= 1.0f);

        const float brightness[] = {0.0f, 0.1f, 1.0f,   10.0f,
                                    100.0f, 1e6f, 1e20f, maxFloat};
        float prevNark = 0.0f;
        float prevHill = 0.0f;
        for (float brightLevel : brightness) {
            const float n = render::AcesFilmicNarkowicz(brightLevel);
            const Vec3 hv =
                render::AcesFilmicHill(Vec3{brightLevel, brightLevel, brightLevel}, 1.0f);
            CHECK(IsFinite(n) && n >= 0.0f && n <= 1.0f);
            CHECK(IsFinite(hv.x) && IsFinite(hv.y) && IsFinite(hv.z));
            CHECK(hv.x >= 0.0f && hv.x <= 1.0f && hv.y >= 0.0f && hv.y <= 1.0f &&
                  hv.z >= 0.0f && hv.z <= 1.0f);
            CHECK(n >= prevNark - 1e-7f);
            CHECK(hv.x >= prevHill - 1e-6f);
            prevNark = n;
            prevHill = hv.x;
        }

        const float tinyWhite = std::numeric_limits<float>::denorm_min();
        const Vec3 extTiny =
            render::ReinhardExtended(Vec3{0.0f, 1e-30f, maxFloat}, tinyWhite);
        CHECK(IsFinite(extTiny.x) && IsFinite(extTiny.y) && IsFinite(extTiny.z));
        CHECK(extTiny.x == 0.0f);
        CHECK(extTiny.y >= 0.0f && extTiny.y <= 1.0f);
        CHECK(FNear(extTiny.z, 1.0f, 1e-6f));
        const float whites[] = {4.0f, 1e-30f, tinyWhite};
        for (float w : whites) {
            float prevExt = 0.0f;
            for (float brightLevel : brightness) {
                const Vec3 e = render::ReinhardExtended(
                    Vec3{brightLevel, brightLevel, brightLevel}, w);
                CHECK(IsFinite(e.x) && IsFinite(e.y) && IsFinite(e.z));
                CHECK(e.x >= 0.0f && e.x <= 1.0f);
                CHECK(e.x >= prevExt - 1e-6f);
                prevExt = e.x;
            }
        }
        const Vec3 exposure = render::ApplyExposure(Vec3{1, 2, 3}, 0.5f);
        CHECK(V3Near(exposure, Vec3{0.5f, 1.0f, 1.5f}, 1e-6f));
        CHECK(V3Near(render::ApplyExposure(Vec3{1, 2, 3}, -1.0f), Vec3{}, 0.0f));
        CHECK(FNear(render::ExposureFromEv(0.0f), 1.0f, 1e-6f));
        CHECK(FNear(render::ExposureFromEv(1.0f), 2.0f, 1e-5f));
        CHECK(FNear(render::ExposureFromEv(-1.0f), 0.5f, 1e-5f));
        CHECK(FNear(render::ExposureFromEv(std::numeric_limits<float>::quiet_NaN()), 1.0f, 0.0f));
    }

    // Exact piecewise sRGB transfer.
    {
        for (int i = 0; i <= 1000; ++i) {
            const double c = static_cast<double>(i) / 1000.0;
            const double l = SrgbToLinearRef(c);
            CHECK(DNear(static_cast<double>(render::SrgbToLinear(static_cast<float>(c))), l,
                        3e-5));
            const double s = LinearToSrgbRef(c);
            CHECK(DNear(static_cast<double>(render::LinearToSrgb(static_cast<float>(c))), s,
                        3e-5));
        }
        CHECK(FNear(render::SrgbToLinear(0.04045f), 0.04045f / 12.92f, 1e-6f));
        CHECK(FNear(render::LinearToSrgb(0.0031308f), 0.0031308f * 12.92f, 1e-6f));
        CHECK(FNear(render::SrgbToLinear(0.5f), 0.21404114f, 3e-5f));
        CHECK(FNear(render::LinearToSrgb(0.21404114f), 0.5f, 3e-5f));
        CHECK(render::SrgbToLinear(0.0f) == 0.0f);
        CHECK(FNear(render::LinearToSrgb(1.0f), 1.0f, 1e-5f));
        CHECK(FNear(render::SrgbToLinear(1.0f), 1.0f, 1e-5f));
        const float mid = render::SrgbToLinear(0.75f);
        CHECK(FNear(render::LinearToSrgb(mid), 0.75f, 3e-5f));
        for (int i = 0; i <= 255; i += 17) {
            const float c = static_cast<float>(i) / 255.0f;
            CHECK(FNear(render::LinearToSrgb(render::SrgbToLinear(c)), c, 3e-5f));
        }
        const Vec3 vec = render::SrgbToLinear(Vec3{0.25f, 0.5f, 0.75f});
        CHECK(FNear(vec.x, render::SrgbToLinear(0.25f), 1e-6f));
        CHECK(FNear(vec.y, render::SrgbToLinear(0.5f), 1e-6f));
        CHECK(FNear(vec.z, render::SrgbToLinear(0.75f), 1e-6f));
        CHECK(FNear(render::LinearToSrgb(vec).y, 0.5f, 3e-5f));
        CHECK(IsNan(render::SrgbToLinear(std::numeric_limits<float>::quiet_NaN())));
        CHECK(IsNan(render::LinearToSrgb(std::numeric_limits<float>::quiet_NaN())));
        CHECK(V3Near(render::SrgbToLinear(Vec3{std::numeric_limits<float>::quiet_NaN(), 0, 0}),
                     Vec3{}, 0.0f));
    }

    // TBN orthonormal basis and handedness.
    {
        const Vec3 n = DNormalize(Vec3{0.2f, 0.9f, -0.3f});
        const Vec3 t = DNormalize(Vec3{0.8f, 0.1f, 0.5f});
        const render::Tbn tbn = render::BuildTbn(n, t, 1.0f);
        CHECK(tbn.Valid);
        CHECK(FNear(Length(tbn.Tangent), 1.0f, 1e-5f));
        CHECK(FNear(Length(tbn.Bitangent), 1.0f, 1e-5f));
        CHECK(FNear(Length(tbn.Normal), 1.0f, 1e-5f));
        CHECK(Abs(Dot(tbn.Tangent, tbn.Normal)) < 1e-5f);
        CHECK(Abs(Dot(tbn.Bitangent, tbn.Normal)) < 1e-5f);
        CHECK(Abs(Dot(tbn.Tangent, tbn.Bitangent)) < 1e-5f);
        CHECK(V3Near(Cross(tbn.Tangent, tbn.Bitangent), tbn.Normal, 1e-5f));
        // Gram-Schmidt reference.
        const Vec3 tRef = DNormalize(t - n * Dot(n, t));
        CHECK(V3Near(tbn.Tangent, tRef, 1e-5f));
        CHECK(V3Near(tbn.Bitangent, Cross(n, tRef), 1e-5f));
        const render::Tbn left = render::BuildTbn(n, t, -1.0f);
        CHECK(left.Valid);
        CHECK(V3Near(Cross(left.Tangent, left.Bitangent), -left.Normal, 1e-5f));
        CHECK(V3Near(left.Tangent, tbn.Tangent, 1e-5f));
        CHECK(V3Near(left.Bitangent, -tbn.Bitangent, 1e-5f));
        const render::Tbn fallback = render::BuildTbn(n, n, 1.0f);
        CHECK(fallback.Valid);
        CHECK(Abs(Dot(fallback.Tangent, fallback.Normal)) < 1e-5f);
        CHECK(FNear(Length(fallback.Tangent), 1.0f, 1e-5f));
        CHECK(V3Near(Cross(fallback.Tangent, fallback.Bitangent), fallback.Normal, 1e-5f));
        CHECK(!render::BuildTbn(Vec3{}, t, 1.0f).Valid);
        CHECK(!render::BuildTbn(Vec3{std::numeric_limits<float>::quiet_NaN(), 0, 0}, t, 1.0f)
                   .Valid);
    }

    // Spherical harmonics L2 constants, projection, roundtrip and irradiance.
    {
        float basis[9] = {};
        CHECK(render::ShBasisL2(Vec3{0.0f, 0.0f, 1.0f}, basis));
        CHECK(DNear(static_cast<double>(basis[0]), 0.28209479177387814, 1e-5));
        CHECK(DNear(static_cast<double>(basis[2]), 0.4886025119029199, 1e-5));
        CHECK(DNear(static_cast<double>(basis[6]), 0.31539156525252005 * 2.0, 1e-5));
        CHECK(DNear(static_cast<double>(basis[1]), 0.0, 1e-6));
        CHECK(render::ShBasisL2(Vec3{1.0f, 0.0f, 0.0f}, basis));
        CHECK(DNear(static_cast<double>(basis[3]), 0.4886025119029199, 1e-5));
        CHECK(DNear(static_cast<double>(basis[6]), -0.31539156525252005, 1e-5));
        CHECK(DNear(static_cast<double>(basis[8]), 0.5462742152960396, 1e-5));
        CHECK(!render::ShBasisL2(Vec3{}, basis));
        CHECK(basis[0] == 0.0f && basis[8] == 0.0f);
        CHECK(!render::ShBasisL2(Vec3{std::numeric_limits<float>::quiet_NaN(), 0, 0}, basis));

        // Exact constant radiance: c00 = sqrt(4 pi), irradiance = pi.
        const double sqrt4Pi = std::sqrt(4.0 * 3.14159265358979323846);
        render::ShL2 constant;
        constant.c[0] = static_cast<float>(sqrt4Pi);
        CHECK(DNear(static_cast<double>(constant.Radiance(Vec3{0.3f, -0.4f, 0.866f})), 1.0, 1e-5));
        const double pi = 3.14159265358979323846;
        CHECK(DNear(static_cast<double>(constant.Irradiance(Vec3{0.0f, 0.0f, 1.0f})), pi, 1e-4));
        CHECK(DNear(static_cast<double>(constant.Irradiance(Vec3{0.6f, 0.0f, 0.8f})), pi, 1e-4));

        // Sample projection over the sphere with Fibonacci points.
        const int sampleCount = 4096;
        const double goldenAngle = 2.39996322972865332;
        render::ShL2 projected;
        render::ShL2Color projectedColor;
        const double weight = 4.0 * pi / static_cast<double>(sampleCount);
        for (int i = 0; i < sampleCount; ++i) {
            const double z = 1.0 - 2.0 * (static_cast<double>(i) + 0.5) /
                                       static_cast<double>(sampleCount);
            const double r = std::sqrt(std::fmax(0.0, 1.0 - z * z));
            const double phi = goldenAngle * static_cast<double>(i);
            const Vec3 dir{static_cast<float>(r * std::cos(phi)),
                           static_cast<float>(r * std::sin(phi)), static_cast<float>(z)};
            // Linear radiance L(d) = 0.5 + 0.5 d.z (degree <= 1, exact SH).
            const float radiance = 0.5f + 0.5f * dir.z;
            CHECK(projected.Accumulate(dir, radiance, static_cast<float>(weight)));
            CHECK(projectedColor.Accumulate(dir, Vec3{radiance, 0.5f, 0.25f},
                                            static_cast<float>(weight)));
        }
        CHECK(DNear(static_cast<double>(projected.c[0]), 0.5 * sqrt4Pi, 0.03));
        CHECK(DNear(static_cast<double>(projected.c[2]), 0.5 / 0.4886025119029199, 0.03));
        CHECK(DAbs(static_cast<double>(projected.c[1])) < 0.03);
        CHECK(DAbs(static_cast<double>(projected.c[3])) < 0.03);
        CHECK(DAbs(static_cast<double>(projected.c[6])) < 0.03);
        for (int i = 0; i < 10; ++i) {
            const float z = -0.9f + 0.2f * static_cast<float>(i);
            const float x = std::sqrt(std::fmax(0.0f, 1.0f - z * z));
            const Vec3 dir{x, 0.0f, z};
            const double expected = 0.5 + 0.5 * static_cast<double>(dir.z);
            CHECK(DNear(static_cast<double>(projected.Radiance(dir)), expected, 0.03));
            // Analytic irradiance: E(n) = pi * 0.5 + (2 pi / 3) * 0.5 * n.z.
            const double expectedIrr = pi * 0.5 + (2.0 * pi / 3.0) * 0.5 *
                                                          static_cast<double>(dir.z);
            CHECK(DNear(static_cast<double>(projected.Irradiance(dir)), expectedIrr, 0.12));
            const Vec3 colorIrr = projectedColor.Irradiance(dir);
            CHECK(DNear(static_cast<double>(colorIrr.x), expectedIrr, 0.12));
            CHECK(DNear(static_cast<double>(colorIrr.y), pi * 0.5, 0.12));
            CHECK(DNear(static_cast<double>(colorIrr.z), pi * 0.25, 0.12));
        }
        render::ShL2 zeroSh;
        CHECK(zeroSh.Irradiance(Vec3{0, 0, 1}) == 0.0f);
        CHECK(!zeroSh.Accumulate(Vec3{0, 0, 1},
                                 std::numeric_limits<float>::quiet_NaN(), 1.0f));
        CHECK(zeroSh.Radiance(Vec3{}) == 0.0f);
        render::ShL2Color zeroColor;
        CHECK(V3Near(zeroColor.Irradiance(Vec3{0, 0, 1}), Vec3{}, 0.0f));
        CHECK(!zeroColor.Accumulate(Vec3{0, 0, 1}, Vec3{1, 1, 1},
                                    std::numeric_limits<float>::infinity()));
    }

    // Sampling sequences and Bayer matrices.
    {
        CHECK(render::Halton(0u, 2u) == 0.0f);
        CHECK(FNear(render::Halton(1u, 2u), 0.5f, 1e-6f));
        CHECK(FNear(render::Halton(2u, 2u), 0.25f, 1e-6f));
        CHECK(FNear(render::Halton(3u, 2u), 0.75f, 1e-6f));
        CHECK(FNear(render::Halton(1u, 3u), 1.0f / 3.0f, 1e-6f));
        CHECK(FNear(render::Halton(2u, 3u), 2.0f / 3.0f, 1e-6f));
        CHECK(render::Halton(5u, 1u) == 0.0f);
        double sumHx = 0.0;
        double sumHy = 0.0;
        for (Size i = 1; i <= 4096; ++i) {
            const Vec2 h = render::Halton2D(i);
            CHECK(h.x >= 0.0f && h.x < 1.0f && h.y >= 0.0f && h.y < 1.0f);
            sumHx += static_cast<double>(h.x);
            sumHy += static_cast<double>(h.y);
        }
        CHECK(DNear(sumHx / 4096.0, 0.5, 0.01));
        CHECK(DNear(sumHy / 4096.0, 0.5, 0.01));

        // R2 sequence against double reference.
        const double plastic = 1.32471795724474602596;
        const double g1 = 1.0 / plastic;
        const double g2 = 1.0 / (plastic * plastic);
        double sumRx = 0.0;
        double sumRy = 0.0;
        for (Size i = 0; i < 2048; ++i) {
            const Vec2 p = render::R2(i);
            const double di = static_cast<double>(i);
            const double rx = (0.5 + g1 * di) - std::floor(0.5 + g1 * di);
            const double ry = (0.5 + g2 * di) - std::floor(0.5 + g2 * di);
            CHECK(DNear(static_cast<double>(p.x), rx, 2e-5));
            CHECK(DNear(static_cast<double>(p.y), ry, 2e-5));
            CHECK(p.x >= 0.0f && p.x < 1.0f && p.y >= 0.0f && p.y < 1.0f);
            sumRx += static_cast<double>(p.x);
            sumRy += static_cast<double>(p.y);
        }
        CHECK(DNear(sumRx / 2048.0, 0.5, 0.02));
        CHECK(DNear(sumRy / 2048.0, 0.5, 0.02));
        const Vec2 r0 = render::R2(0u);
        CHECK(FNear(r0.x, 0.5f, 1e-6f) && FNear(r0.y, 0.5f, 1e-6f));

        // Bayer 4x4 standard table and 8x8 permutation.
        const int bayer4[4][4] = {{0, 8, 2, 10}, {12, 4, 14, 6}, {3, 11, 1, 9},
                                  {15, 7, 13, 5}};
        for (int y = 0; y < 4; ++y) {
            for (int x = 0; x < 4; ++x) {
                CHECK(FNear(render::Bayer4x4(x, y),
                            static_cast<float>(bayer4[y][x]) / 16.0f, 0.0f));
            }
        }
        CHECK(render::Bayer4x4(-1, 0) == render::Bayer4x4(3, 0));
        CHECK(render::Bayer4x4(0, -1) == render::Bayer4x4(0, 3));
        bool seen4[16] = {};
        bool seen8[64] = {};
        for (int y = 0; y < 8; ++y) {
            for (int x = 0; x < 8; ++x) {
                const float b8 = render::Bayer8x8(x, y);
                CHECK(b8 >= 0.0f && b8 < 1.0f);
                const int idx8 = static_cast<int>(b8 * 64.0f + 0.5f);
                CHECK(idx8 >= 0 && idx8 < 64 && !seen8[idx8]);
                seen8[idx8] = true;
                if (x < 4 && y < 4) {
                    const int idx4 = static_cast<int>(render::Bayer4x4(x, y) * 16.0f + 0.5f);
                    CHECK(idx4 >= 0 && idx4 < 16 && !seen4[idx4]);
                    seen4[idx4] = true;
                }
            }
        }
    }

    // Diagnostic format check for new modules (debug builds only).
    if constexpr (diag::IsCompiledIn()) {
        static char diagCapture[512];
        static Size diagCaptureLen = 0;
        diagCapture[0] = '\0';
        diagCaptureLen = 0;
        diag::SetSink([](const char* text, Size length, void*) noexcept {
            const Size copy = length < sizeof(diagCapture) - 1 ? length : sizeof(diagCapture) - 1;
            std::memcpy(diagCapture, text, copy);
            diagCapture[copy] = '\0';
            diagCaptureLen = copy;
        }, nullptr);
        diag::SetEnabled(true);
        diag::ResetStats();
        rng::Pcg32 probe;
        (void)probe.BoundedU32(0u);
        CHECK(diagCaptureLen > 0u);
        CHECK(std::strstr(diagCapture, "rng.hpp:") != nullptr);
        CHECK(std::strstr(diagCapture, ": warning: [FTL-MA-11] EN: ") != nullptr);
        CHECK(std::strstr(diagCapture, " | RU: ") != nullptr);
        diag::SetSink(nullptr, nullptr);
        diag::ResetStats();
    }
}

} // namespace math_extra

int main() {
    TestBasicsAndDiagnostics();
    TestMatrices();
    TestQuaternions();
    TestMathApproximations();
    TestCoreSimdBatches();
    TestGeometryIntersections();
    TestFrustumAndSat();
    TestBatchGeometry();
    math_extra::TestRng();
    math_extra::TestInterp();
    math_extra::TestNoise();
    math_extra::TestPhys();
    math_extra::TestRender();
    std::printf("ftl math tests passed (%d checks)\n", gChecks);
    return 0;
}

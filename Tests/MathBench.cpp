#include "math/math.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <vector>

// Microbenchmarks for core/geo SIMD batch kernels and new math modules.
// Warmup phase precedes measurement; each row reports median and best-of
// ns per element, plus honest speedup = scalar_median / optimized_median.
// PBR batch row assumes pre-normalized N/V/L and skips validation; the
// public scalar entry point normalizes and validates every call.

namespace {

using ftl::Size;
using ftl::Uint32;
using Clock = std::chrono::steady_clock;
using namespace ftl::ma;

constexpr int kBlocks = 512;
constexpr int kRuns = 9;
constexpr int kWarmups = 2;

inline void Barrier() noexcept {
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" ::: "memory");
#endif
}

inline void KeepFloat(float value) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : : "x"(value) : "memory");
#else
    static volatile float sink = 0.0f;
    sink = value;
#endif
}

inline void KeepU64(ftl::Uint64 value) noexcept {
#if defined(__GNUC__) || defined(__clang__)
    asm volatile("" : : "r"(value) : "memory");
#else
    static volatile ftl::Uint64 sink = 0;
    sink = value;
#endif
}

struct Measurement {
    double medianNs = 0.0;
    double bestNs = 0.0;
};

template <typename Fn>
Measurement Measure(Fn&& fn, double elementsPerRun) {
    for (int i = 0; i < kWarmups; ++i) {
        const float result = fn();
        KeepFloat(result);
    }
    double samples[kRuns];
    for (int i = 0; i < kRuns; ++i) {
        const auto start = Clock::now();
        const float result = fn();
        const auto end = Clock::now();
        KeepFloat(result);
        const double ns = std::chrono::duration<double, std::nano>(end - start).count();
        samples[i] = ns / elementsPerRun;
    }
    std::sort(samples, samples + kRuns);
    return Measurement{samples[kRuns / 2], samples[0]};
}

void PrintRow(const char* name, const Measurement& scalar, const Measurement& optimized,
              bool hasOptimized, double elemsLabel) {
    if (hasOptimized) {
        const double speedup = scalar.medianNs / optimized.medianNs;
        std::printf("%-34s %9.0f %10.2f %10.2f %10.2f %10.2f %8.2fx\n", name, elemsLabel,
                    scalar.medianNs, scalar.bestNs, optimized.medianNs, optimized.bestNs,
                    speedup);
    } else {
        std::printf("%-34s %9.0f %10.2f %10.2f %10s %10s %8s\n", name, elemsLabel,
                    scalar.medianNs, scalar.bestNs, "n/a", "n/a", "n/a");
    }
}

void PrintRowNoOpt(const char* name, const Measurement& scalar, const Measurement& optimized,
                   double elemsLabel) {
    const double speedup = scalar.medianNs / optimized.medianNs;
    std::printf("%-34s %9.0f %10.2f %10.2f %10.2f %10.2f %8.2fx\n", name, elemsLabel,
                scalar.medianNs, scalar.bestNs, optimized.medianNs, optimized.bestNs, speedup);
}

// Deterministic LCG for benchmark input generation.
struct BenchRng {
    Uint32 state = 0x12345678u;
    Uint32 NextU32() noexcept {
        state = state * 1664525u + 1013904223u;
        return state;
    }
    float Signed() noexcept {
        return static_cast<float>(NextU32() >> 8u) * (1.0f / 8388608.0f) - 1.0f;
    }
    float Unit() noexcept {
        return static_cast<float>(NextU32() >> 8u) * (1.0f / 16777216.0f);
    }
};

bool NearF(float a, float b, float eps) { return Abs(a - b) <= eps; }

bool NearV3(const Vec3& a, const Vec3& b, float eps) {
    return NearF(a.x, b.x, eps) && NearF(a.y, b.y, eps) && NearF(a.z, b.z, eps);
}

// ---------------------------------------------------------------------------
// PBR batch shader (pre-normalized N/V/L, no per-element validation).
// ---------------------------------------------------------------------------

struct PbrInputs {
    std::vector<float> nx, ny, nz;
    std::vector<float> vx, vy, vz;
    std::vector<float> lx, ly, lz;
    std::vector<float> ar, ag, ab;
    std::vector<float> metallic, roughness;
    std::vector<float> outR, outG, outB;
    Size count = 0;
};

PbrInputs MakePbrInputs(Size count) {
    PbrInputs data;
    data.count = count;
    data.nx.resize(count);
    data.ny.resize(count);
    data.nz.resize(count);
    data.vx.resize(count);
    data.vy.resize(count);
    data.vz.resize(count);
    data.lx.resize(count);
    data.ly.resize(count);
    data.lz.resize(count);
    data.ar.resize(count);
    data.ag.resize(count);
    data.ab.resize(count);
    data.metallic.resize(count);
    data.roughness.resize(count);
    data.outR.resize(count);
    data.outG.resize(count);
    data.outB.resize(count);
    BenchRng rng;
    for (Size i = 0; i < count; ++i) {
        Vec3 n{rng.Signed(), rng.Signed() + 0.5f, rng.Signed()};
        if (!NormalizeSafe(n)) {
            n = Vec3{0, 1, 0};
        }
        Vec3 v{rng.Signed(), rng.Signed() + 0.7f, rng.Signed() + 0.3f};
        if (!NormalizeSafe(v)) {
            v = Vec3{0, 0, 1};
        }
        Vec3 l{rng.Signed(), rng.Signed() + 0.8f, rng.Signed() + 0.4f};
        if (!NormalizeSafe(l)) {
            l = Vec3{0, 0, 1};
        }
        data.nx[i] = n.x;
        data.ny[i] = n.y;
        data.nz[i] = n.z;
        data.vx[i] = v.x;
        data.vy[i] = v.y;
        data.vz[i] = v.z;
        data.lx[i] = l.x;
        data.ly[i] = l.y;
        data.lz[i] = l.z;
        data.ar[i] = rng.Unit();
        data.ag[i] = rng.Unit();
        data.ab[i] = rng.Unit();
        data.metallic[i] = rng.Unit();
        data.roughness[i] = 0.05f + 0.95f * rng.Unit();
    }
    return data;
}

void ShadePbrBatch(PbrInputs& data) {
    const Size count = data.count;
    const float* nx = data.nx.data();
    const float* ny = data.ny.data();
    const float* nz = data.nz.data();
    const float* vx = data.vx.data();
    const float* vy = data.vy.data();
    const float* vz = data.vz.data();
    const float* lx = data.lx.data();
    const float* ly = data.ly.data();
    const float* lz = data.lz.data();
    const float* ar = data.ar.data();
    const float* ag = data.ag.data();
    const float* ab = data.ab.data();
    const float* metal = data.metallic.data();
    const float* rough = data.roughness.data();
    float* outR = data.outR.data();
    float* outG = data.outG.data();
    float* outB = data.outB.data();
    for (Size i = 0; i < count; ++i) {
        const Vec3 n{nx[i], ny[i], nz[i]};
        const Vec3 v{vx[i], vy[i], vz[i]};
        const Vec3 l{lx[i], ly[i], lz[i]};
        const float ndotlRaw = Dot(n, l);
        const float ndotvRaw = Dot(n, v);
        if (!(ndotlRaw > 0.0f) || !(ndotvRaw > 0.0f)) {
            outR[i] = 0.0f;
            outG[i] = 0.0f;
            outB[i] = 0.0f;
            continue;
        }
        Vec3 h = v + l;
        if (!NormalizeSafe(h)) {
            outR[i] = 0.0f;
            outG[i] = 0.0f;
            outB[i] = 0.0f;
            continue;
        }
        const float ndotl = Max(ndotlRaw, 1e-6f);
        const float ndotv = Max(ndotvRaw, 1e-6f);
        const float ndoth = Clamp(Dot(n, h), 0.0f, 1.0f);
        const float vdoth = Clamp(Dot(v, h), 0.0f, 1.0f);
        const float m = Clamp(metal[i], 0.0f, 1.0f);
        const float r = Clamp(rough[i], 0.0f, 1.0f);
        const float d = render::GgxNdf(ndoth, r);
        const float g = render::GeometrySchlickGgxDirect(ndotv, ndotl, r);
        const float f0r = Lerp(0.04f, ar[i], m);
        const float f0g = Lerp(0.04f, ag[i], m);
        const float f0b = Lerp(0.04f, ab[i], m);
        const float fr = render::FresnelSchlick(vdoth, f0r);
        const float fg = render::FresnelSchlick(vdoth, f0g);
        const float fb = render::FresnelSchlick(vdoth, f0b);
        const float scale = d * g / (4.0f * ndotv * ndotl);
        const float kd = 1.0f - m;
        const float invPi = kInvPi;
        outR[i] = fr * scale + (1.0f - fr) * kd * ar[i] * invPi;
        outG[i] = fg * scale + (1.0f - fg) * kd * ag[i] * invPi;
        outB[i] = fb * scale + (1.0f - fb) * kd * ab[i] * invPi;
    }
}

float ShadePbrScalarAccum(const PbrInputs& data) {
    float sum = 0.0f;
    const Size count = data.count;
    for (Size i = 0; i < count; ++i) {
        const Vec3 n{data.nx[i], data.ny[i], data.nz[i]};
        const Vec3 v{data.vx[i], data.vy[i], data.vz[i]};
        const Vec3 l{data.lx[i], data.ly[i], data.lz[i]};
        const Vec3 albedo{data.ar[i], data.ag[i], data.ab[i]};
        const Vec3 color = render::CookTorranceBrdf(n, v, l, albedo, data.metallic[i],
                                                    data.roughness[i]);
        sum += color.x + color.y + color.z;
    }
    return sum;
}

float ShadePbrBatchAccum(PbrInputs& data) {
    ShadePbrBatch(data);
    float sum = 0.0f;
    const Size count = data.count;
    for (Size i = 0; i < count; ++i) {
        sum += data.outR[i] + data.outG[i] + data.outB[i];
    }
    return sum;
}

// ---------------------------------------------------------------------------
// Benchmark rows
// ---------------------------------------------------------------------------

struct BatchData {
    std::vector<core::Vec3Batch> a;
    std::vector<core::Vec3Batch> b;
    std::vector<core::Vec3Batch> outVec;
    std::vector<float> outDot;
    std::vector<core::Mat4Batch> matA;
    std::vector<core::Mat4Batch> matB;
    std::vector<core::Mat4Batch> matOut;
    std::vector<core::RayBatch> rays;
    std::vector<geo::AabbBatch> boxes;
    std::vector<geo::RayAabbResultBatch> aabbOut;
    std::vector<geo::TriangleBatch> tris;
    std::vector<geo::RayTriangleResultBatch> triOut;
    core::Mat4 broadcastMatrix;
};

BatchData MakeBatchData() {
    BatchData data;
    data.a.resize(kBlocks);
    data.b.resize(kBlocks);
    data.outVec.resize(kBlocks);
    data.outDot.resize(static_cast<Size>(kBlocks) * 8u);
    data.matA.resize(kBlocks);
    data.matB.resize(kBlocks);
    data.matOut.resize(kBlocks);
    data.rays.resize(kBlocks);
    data.boxes.resize(kBlocks);
    data.aabbOut.resize(kBlocks);
    data.tris.resize(kBlocks);
    data.triOut.resize(kBlocks);
    BenchRng rng;
    for (int block = 0; block < kBlocks; ++block) {
        const Size index = static_cast<Size>(block);
        for (int lane = 0; lane < 8; ++lane) {
            const Size l = static_cast<Size>(lane);
            Vec3 pa{rng.Signed() * 4.0f, rng.Signed() * 4.0f, rng.Signed() * 4.0f};
            Vec3 pb{rng.Signed() * 4.0f, rng.Signed() * 4.0f, rng.Signed() * 4.0f};
            if (LengthSq(pa) < 0.25f) {
                pa += Vec3{1.0f, 1.0f, 1.0f};
            }
            data.a[index].Set(l, pa);
            data.b[index].Set(l, pb);
            const Quat q = FromAxisAngle(Vec3{rng.Signed(), rng.Signed() + 0.2f, rng.Signed()},
                                         3.14159f * rng.Signed());
            const Mat4 ma = Mat4::Rotate(q) * Mat4::Translate(Vec3{
                rng.Signed() * 3.0f, rng.Signed() * 3.0f, rng.Signed() * 3.0f});
            const Mat4 mb = Mat4::Rotate(q) * Mat4::Translate(Vec3{
                rng.Signed() * 2.0f, rng.Signed() * 2.0f, rng.Signed() * 2.0f});
            data.matA[index].Set(l, ma);
            data.matB[index].Set(l, mb);
            const Vec3 rayOrigin{rng.Signed() * 6.0f, rng.Signed() * 6.0f, rng.Signed() * 6.0f};
            Vec3 rayDir{rng.Signed(), rng.Signed(), rng.Signed() - 0.5f};
            if (!NormalizeSafe(rayDir)) {
                rayDir = Vec3{0, 0, -1};
            }
            data.rays[index].Set(l, rayOrigin, rayDir);
            const Vec3 boxCenter{rng.Signed() * 2.0f, rng.Signed() * 2.0f,
                                 rng.Signed() * 2.0f};
            const Vec3 boxExtent{0.3f + rng.Unit(), 0.3f + rng.Unit(), 0.3f + rng.Unit()};
            data.boxes[index].Set(l, geo::Aabb::FromCenterExtents(boxCenter, boxExtent));
            const Vec3 ta{boxCenter + Vec3{-1.0f, -0.5f, 0.0f}};
            const Vec3 tb{boxCenter + Vec3{1.0f, -0.5f, 0.1f}};
            const Vec3 tc{boxCenter + Vec3{0.0f, 1.0f, -0.2f}};
            data.tris[index].Set(l, geo::Triangle{ta, tb, tc});
        }
    }
    data.broadcastMatrix = Mat4::Rotate(FromAxisAngle(Vec3{0.2f, 1.0f, 0.3f}, 0.7f)) *
                           Mat4::Translate(Vec3{1.0f, -2.0f, 3.0f});
    return data;
}

bool VerifyBatches(BatchData& data, bool hasAvx2) {
    if (!hasAvx2) {
        return true;
    }
    // One block cross-check between scalar and AVX2 kernels.
    const core::Vec3Batch& a = data.a[0];
    const core::Vec3Batch& b = data.b[0];
    float scalarDot[8];
    float avxDot[8];
    scalar::Dot8(a, b, scalarDot);
    avx2::Dot8(a, b, avxDot);
    for (int lane = 0; lane < 8; ++lane) {
        if (!NearF(scalarDot[lane], avxDot[lane], 1e-3f)) {
            return false;
        }
    }
    core::Vec3Batch scalarCross{};
    core::Vec3Batch avxCross{};
    scalar::Cross8(a, b, scalarCross);
    avx2::Cross8(a, b, avxCross);
    for (int lane = 0; lane < 8; ++lane) {
        if (!NearV3(scalarCross.Get(static_cast<Size>(lane)),
                    avxCross.Get(static_cast<Size>(lane)), 1e-3f)) {
            return false;
        }
    }
    core::Vec3Batch scalarNorm{};
    core::Vec3Batch avxNorm{};
    scalar::Normalize8(a, scalarNorm);
    avx2::Normalize8(a, avxNorm);
    for (int lane = 0; lane < 8; ++lane) {
        if (!NearV3(scalarNorm.Get(static_cast<Size>(lane)),
                    avxNorm.Get(static_cast<Size>(lane)), 1e-4f)) {
            return false;
        }
    }
    core::Vec3Batch scalarTr{};
    core::Vec3Batch avxTr{};
    scalar::TransformPointsBroadcast8(data.broadcastMatrix, a, scalarTr);
    avx2::TransformPointsBroadcast8(data.broadcastMatrix, a, avxTr);
    for (int lane = 0; lane < 8; ++lane) {
        if (!NearV3(scalarTr.Get(static_cast<Size>(lane)),
                    avxTr.Get(static_cast<Size>(lane)), 1e-3f)) {
            return false;
        }
    }
    core::Mat4Batch scalarMat{};
    core::Mat4Batch avxMat{};
    scalar::Mat4Multiply8(data.matA[0], data.matB[0], scalarMat);
    avx2::Mat4Multiply8(data.matA[0], data.matB[0], avxMat);
    for (int lane = 0; lane < 8; ++lane) {
        const core::Mat4 ms = scalarMat.Get(static_cast<Size>(lane));
        const core::Mat4 ma = avxMat.Get(static_cast<Size>(lane));
        for (int row = 0; row < 4; ++row) {
            for (int col = 0; col < 4; ++col) {
                if (!NearF(ms(row, col), ma(row, col), 1e-3f)) {
                    return false;
                }
            }
        }
    }
    geo::RayAabbResultBatch scalarAabb{};
    geo::RayAabbResultBatch avxAabb{};
    scalar::RayAabb8(data.rays[0], data.boxes[0], scalarAabb);
    avx2::RayAabb8(data.rays[0], data.boxes[0], avxAabb);
    if (scalarAabb.hitMask != avxAabb.hitMask) {
        return false;
    }
    for (int lane = 0; lane < 8; ++lane) {
        if (((scalarAabb.hitMask >> static_cast<unsigned>(lane)) & 1u) != 0u) {
            if (!NearF(scalarAabb.tNear[lane], avxAabb.tNear[lane], 1e-3f) ||
                !NearF(scalarAabb.tFar[lane], avxAabb.tFar[lane], 1e-3f)) {
                return false;
            }
        }
    }
    geo::RayTriangleResultBatch scalarTri{};
    geo::RayTriangleResultBatch avxTri{};
    scalar::RayTriangle8(data.rays[0], data.tris[0], false, scalarTri);
    avx2::RayTriangle8(data.rays[0], data.tris[0], false, avxTri);
    if (scalarTri.hitMask != avxTri.hitMask) {
        return false;
    }
    for (int lane = 0; lane < 8; ++lane) {
        if (((scalarTri.hitMask >> static_cast<unsigned>(lane)) & 1u) != 0u) {
            if (!NearF(scalarTri.t[lane], avxTri.t[lane], 1e-3f) ||
                !NearF(scalarTri.u[lane], avxTri.u[lane], 1e-3f) ||
                !NearF(scalarTri.v[lane], avxTri.v[lane], 1e-3f)) {
                return false;
            }
        }
    }
    return true;
}

float PerlinScalarAccum(const std::vector<float>& xs, const std::vector<float>& ys, int reps) {
    float sum = 0.0f;
    const Size count = xs.size();
    for (int rep = 0; rep < reps; ++rep) {
        for (Size i = 0; i < count; ++i) {
            sum += noise::Perlin2D(xs[i], ys[i], 3u);
        }
        Barrier();
    }
    return sum;
}

float PerlinBatchAccum(const std::vector<float>& xs, const std::vector<float>& ys,
                       std::vector<float>& out, int reps) {
    float sum = 0.0f;
    const Size count = xs.size();
    for (int rep = 0; rep < reps; ++rep) {
        noise::Perlin2DBatch(xs.data(), ys.data(), out.data(), count, 3u);
        for (Size i = 0; i < count; ++i) {
            sum += out[i];
        }
        Barrier();
    }
    return sum;
}

float FbmScalarAccum(const std::vector<float>& xs, const std::vector<float>& ys, int reps) {
    float sum = 0.0f;
    const Size count = xs.size();
    for (int rep = 0; rep < reps; ++rep) {
        for (Size i = 0; i < count; ++i) {
            sum += noise::Fbm2D(xs[i], ys[i], 4, 2.0f, 0.5f, 3u);
        }
        Barrier();
    }
    return sum;
}

float FbmBatchAccum(const std::vector<float>& xs, const std::vector<float>& ys,
                    std::vector<float>& out, int reps) {
    float sum = 0.0f;
    const Size count = xs.size();
    for (int rep = 0; rep < reps; ++rep) {
        noise::Fbm2DBatch(xs.data(), ys.data(), out.data(), count, 4, 2.0f, 0.5f, 3u);
        for (Size i = 0; i < count; ++i) {
            sum += out[i];
        }
        Barrier();
    }
    return sum;
}

} // namespace

int main() {
    std::printf("ftl math benchmarks (warmup %d, runs %d; median and best ns per element)\n",
                kWarmups, kRuns);
    const bool hasAvx2 = Simd::HasAvx2() && avx2::Available();
    std::printf("backend runtime: %s (Simd::BackendName=%s, avx2::Available=%s)\n",
                hasAvx2 ? "avx2" : "scalar", Simd::BackendName(),
                avx2::Available() ? "true" : "false");
#if defined(FTL_MA_DISABLE_AVX2)
    constexpr int disableFlag = 1;
#else
    constexpr int disableFlag = 0;
#endif
    std::printf("compile selectors: FTL_MA_DISABLE_AVX2=%d FTL_MA_FORCE_SCALAR=%d "
                "FTL_MA_FORCE_AVX2=%d\n", disableFlag,
#if defined(FTL_MA_FORCE_SCALAR)
                FTL_MA_FORCE_SCALAR,
#else
                0,
#endif
#if defined(FTL_MA_FORCE_AVX2)
                FTL_MA_FORCE_AVX2
#else
                0
#endif
    );
    std::printf("%-34s %9s %10s %10s %10s %10s %9s\n", "case", "elems", "scalar med",
                "scalar best", "opt med", "opt best", "speedup");
    std::printf("--------------------------------------------------------------------------------"
                "----------------------------\n");

    BatchData batch = MakeBatchData();
    bool ok = VerifyBatches(batch, hasAvx2);
    if (!ok) {
        std::fprintf(stderr, "bench self-check failed: AVX2 scalar mismatch\n");
        return 1;
    }

    // 1. Vec3 batch: dot, cross, normalize, broadcast transform.
    {
        const int reps = 128;
        const double elems = static_cast<double>(kBlocks) * 8.0 * static_cast<double>(reps);
        auto scalarDot = [&]() {
            float acc = 0.0f;
            float out[8];
            for (int rep = 0; rep < reps; ++rep) {
                for (int i = 0; i < kBlocks; ++i) {
                    scalar::Dot8(batch.a[static_cast<Size>(i)],
                                 batch.b[static_cast<Size>(i)], out);
                    acc += out[0];
                }
                Barrier();
            }
            return acc;
        };
        auto avxDot = [&]() {
            float acc = 0.0f;
            float out[8];
            for (int rep = 0; rep < reps; ++rep) {
                for (int i = 0; i < kBlocks; ++i) {
                    avx2::Dot8(batch.a[static_cast<Size>(i)],
                               batch.b[static_cast<Size>(i)], out);
                    acc += out[0];
                }
                Barrier();
            }
            return acc;
        };
        Measurement s = Measure(scalarDot, elems);
        Measurement o;
        if (hasAvx2) {
            o = Measure(avxDot, elems);
        }
        PrintRow("Vec3 dot (8-lane SoA)", s, o, hasAvx2, elems);

        auto scalarCross = [&]() {
            float acc = 0.0f;
            for (int rep = 0; rep < reps; ++rep) {
                for (int i = 0; i < kBlocks; ++i) {
                    scalar::Cross8(batch.a[static_cast<Size>(i)],
                                   batch.b[static_cast<Size>(i)],
                                   batch.outVec[static_cast<Size>(i)]);
                    acc += batch.outVec[static_cast<Size>(i)].Get(0u).x;
                }
                Barrier();
            }
            return acc;
        };
        auto avxCross = [&]() {
            float acc = 0.0f;
            for (int rep = 0; rep < reps; ++rep) {
                for (int i = 0; i < kBlocks; ++i) {
                    avx2::Cross8(batch.a[static_cast<Size>(i)],
                                 batch.b[static_cast<Size>(i)],
                                 batch.outVec[static_cast<Size>(i)]);
                    acc += batch.outVec[static_cast<Size>(i)].Get(0u).x;
                }
                Barrier();
            }
            return acc;
        };
        s = Measure(scalarCross, elems);
        if (hasAvx2) {
            o = Measure(avxCross, elems);
        }
        PrintRow("Vec3 cross (8-lane SoA)", s, o, hasAvx2, elems);

        auto scalarNorm = [&]() {
            float acc = 0.0f;
            for (int rep = 0; rep < reps; ++rep) {
                for (int i = 0; i < kBlocks; ++i) {
                    scalar::Normalize8(batch.a[static_cast<Size>(i)],
                                       batch.outVec[static_cast<Size>(i)]);
                    acc += batch.outVec[static_cast<Size>(i)].Get(0u).x;
                }
                Barrier();
            }
            return acc;
        };
        auto avxNorm = [&]() {
            float acc = 0.0f;
            for (int rep = 0; rep < reps; ++rep) {
                for (int i = 0; i < kBlocks; ++i) {
                    avx2::Normalize8(batch.a[static_cast<Size>(i)],
                                     batch.outVec[static_cast<Size>(i)]);
                    acc += batch.outVec[static_cast<Size>(i)].Get(0u).x;
                }
                Barrier();
            }
            return acc;
        };
        s = Measure(scalarNorm, elems);
        if (hasAvx2) {
            o = Measure(avxNorm, elems);
        }
        PrintRow("Vec3 normalize (8-lane SoA)", s, o, hasAvx2, elems);

        const int trReps = 64;
        const double trElems = static_cast<double>(kBlocks) * 8.0 * static_cast<double>(trReps);
        auto scalarTr = [&]() {
            float acc = 0.0f;
            for (int rep = 0; rep < trReps; ++rep) {
                for (int i = 0; i < kBlocks; ++i) {
                    scalar::TransformPointsBroadcast8(batch.broadcastMatrix,
                                                      batch.a[static_cast<Size>(i)],
                                                      batch.outVec[static_cast<Size>(i)]);
                    acc += batch.outVec[static_cast<Size>(i)].Get(0u).x;
                }
                Barrier();
            }
            return acc;
        };
        auto avxTr = [&]() {
            float acc = 0.0f;
            for (int rep = 0; rep < trReps; ++rep) {
                for (int i = 0; i < kBlocks; ++i) {
                    avx2::TransformPointsBroadcast8(batch.broadcastMatrix,
                                                    batch.a[static_cast<Size>(i)],
                                                    batch.outVec[static_cast<Size>(i)]);
                    acc += batch.outVec[static_cast<Size>(i)].Get(0u).x;
                }
                Barrier();
            }
            return acc;
        };
        s = Measure(scalarTr, trElems);
        if (hasAvx2) {
            o = Measure(avxTr, trElems);
        }
        PrintRow("Vec3 transform broadcast (8-lane)", s, o, hasAvx2, trElems);

        // 2. Mat4 multiply batch.
        auto scalarMatMul = [&]() {
            float acc = 0.0f;
            for (int rep = 0; rep < trReps; ++rep) {
                for (int i = 0; i < kBlocks; ++i) {
                    scalar::Mat4Multiply8(batch.matA[static_cast<Size>(i)],
                                          batch.matB[static_cast<Size>(i)],
                                          batch.matOut[static_cast<Size>(i)]);
                    acc += batch.matOut[static_cast<Size>(i)].Get(0u)(0, 3);
                }
                Barrier();
            }
            return acc;
        };
        auto avxMatMul = [&]() {
            float acc = 0.0f;
            for (int rep = 0; rep < trReps; ++rep) {
                for (int i = 0; i < kBlocks; ++i) {
                    avx2::Mat4Multiply8(batch.matA[static_cast<Size>(i)],
                                        batch.matB[static_cast<Size>(i)],
                                        batch.matOut[static_cast<Size>(i)]);
                    acc += batch.matOut[static_cast<Size>(i)].Get(0u)(0, 3);
                }
                Barrier();
            }
            return acc;
        };
        s = Measure(scalarMatMul, trElems);
        if (hasAvx2) {
            o = Measure(avxMatMul, trElems);
        }
        PrintRow("Mat4 multiply (8-lane SoA)", s, o, hasAvx2, trElems);

        // 3. Ray-AABB and Ray-Triangle batch kernels.
        auto scalarAabb = [&]() {
            float acc = 0.0f;
            for (int rep = 0; rep < trReps; ++rep) {
                for (int i = 0; i < kBlocks; ++i) {
                    scalar::RayAabb8(batch.rays[static_cast<Size>(i)],
                                     batch.boxes[static_cast<Size>(i)],
                                     batch.aabbOut[static_cast<Size>(i)]);
                    acc += static_cast<float>(batch.aabbOut[static_cast<Size>(i)].hitMask);
                }
                Barrier();
            }
            return acc;
        };
        auto avxAabb = [&]() {
            float acc = 0.0f;
            for (int rep = 0; rep < trReps; ++rep) {
                for (int i = 0; i < kBlocks; ++i) {
                    avx2::RayAabb8(batch.rays[static_cast<Size>(i)],
                                   batch.boxes[static_cast<Size>(i)],
                                   batch.aabbOut[static_cast<Size>(i)]);
                    acc += static_cast<float>(batch.aabbOut[static_cast<Size>(i)].hitMask);
                }
                Barrier();
            }
            return acc;
        };
        s = Measure(scalarAabb, trElems);
        if (hasAvx2) {
            o = Measure(avxAabb, trElems);
        }
        PrintRow("Ray-AABB (8-lane SoA)", s, o, hasAvx2, trElems);

        auto scalarTri = [&]() {
            float acc = 0.0f;
            for (int rep = 0; rep < trReps; ++rep) {
                for (int i = 0; i < kBlocks; ++i) {
                    scalar::RayTriangle8(batch.rays[static_cast<Size>(i)],
                                         batch.tris[static_cast<Size>(i)], false,
                                         batch.triOut[static_cast<Size>(i)]);
                    acc += static_cast<float>(batch.triOut[static_cast<Size>(i)].hitMask);
                }
                Barrier();
            }
            return acc;
        };
        auto avxTri = [&]() {
            float acc = 0.0f;
            for (int rep = 0; rep < trReps; ++rep) {
                for (int i = 0; i < kBlocks; ++i) {
                    avx2::RayTriangle8(batch.rays[static_cast<Size>(i)],
                                       batch.tris[static_cast<Size>(i)], false,
                                       batch.triOut[static_cast<Size>(i)]);
                    acc += static_cast<float>(batch.triOut[static_cast<Size>(i)].hitMask);
                }
                Barrier();
            }
            return acc;
        };
        s = Measure(scalarTri, trElems);
        if (hasAvx2) {
            o = Measure(avxTri, trElems);
        }
        PrintRow("Ray-Triangle (8-lane SoA)", s, o, hasAvx2, trElems);
    }

    // 4. Perlin and fBm scalar loop vs batch entry point.
    {
        const Size count = 4096;
        const int reps = 16;
        std::vector<float> xs(count);
        std::vector<float> ys(count);
        std::vector<float> out(count);
        BenchRng rng;
        for (Size i = 0; i < count; ++i) {
            xs[i] = rng.Signed() * 16.0f;
            ys[i] = rng.Signed() * 16.0f;
        }
        const double elems = static_cast<double>(count) * static_cast<double>(reps);
        const Measurement perlinScalar = Measure(
            [&]() { return PerlinScalarAccum(xs, ys, reps); }, elems);
        const Measurement perlinBatch = Measure(
            [&]() { return PerlinBatchAccum(xs, ys, out, reps); }, elems);
        PrintRowNoOpt("Perlin2D scalar vs batch", perlinScalar, perlinBatch, elems);

        const Measurement fbmScalar = Measure(
            [&]() { return FbmScalarAccum(xs, ys, reps); }, elems);
        const Measurement fbmBatch = Measure(
            [&]() { return FbmBatchAccum(xs, ys, out, reps); }, elems);
        PrintRowNoOpt("Fbm2D 4-oct scalar vs batch", fbmScalar, fbmBatch, elems);
    }

    // 5. Cook-Torrance PBR scalar vs pre-normalized batch.
    {
        const Size count = 4096;
        const int reps = 8;
        PbrInputs data = MakePbrInputs(count);
        // Correctness check on the first 64 samples.
        ShadePbrBatch(data);
        for (Size i = 0; i < 64; ++i) {
            const Vec3 n{data.nx[i], data.ny[i], data.nz[i]};
            const Vec3 v{data.vx[i], data.vy[i], data.vz[i]};
            const Vec3 l{data.lx[i], data.ly[i], data.lz[i]};
            const Vec3 albedo{data.ar[i], data.ag[i], data.ab[i]};
            const Vec3 ref = render::CookTorranceBrdf(n, v, l, albedo, data.metallic[i],
                                                      data.roughness[i]);
            const float scale = 1.0f + Abs(ref.x) + Abs(ref.y) + Abs(ref.z);
            if (!NearF(data.outR[i], ref.x, 1e-4f * scale) ||
                !NearF(data.outG[i], ref.y, 1e-4f * scale) ||
                !NearF(data.outB[i], ref.z, 1e-4f * scale)) {
                std::fprintf(stderr, "bench self-check failed: PBR batch mismatch\n");
                return 1;
            }
        }
        const double elems = static_cast<double>(count) * static_cast<double>(reps);
        auto scalarPbr = [&]() {
            float sum = 0.0f;
            for (int rep = 0; rep < reps; ++rep) {
                sum += ShadePbrScalarAccum(data);
                Barrier();
            }
            return sum;
        };
        auto batchPbr = [&]() {
            float sum = 0.0f;
            for (int rep = 0; rep < reps; ++rep) {
                sum += ShadePbrBatchAccum(data);
                Barrier();
            }
            return sum;
        };
        const Measurement pbrScalar = Measure(scalarPbr, elems);
        const Measurement pbrBatch = Measure(batchPbr, elems);
        PrintRowNoOpt("PBR Cook-Torrance scalar vs batch", pbrScalar, pbrBatch, elems);
    }

    if (!ok) {
        return 1;
    }
    KeepU64(static_cast<ftl::Uint64>(hasAvx2 ? 1u : 0u));
    return 0;
}

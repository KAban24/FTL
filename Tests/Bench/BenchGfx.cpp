#include "ftl.hpp"
#include "BenchHarness.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <utility>
#include <vector>

#if defined(__x86_64__) || defined(__i386__)
#  define GFX_HAS_X86_SIMD 1
#  include <immintrin.h>
#else
#  define GFX_HAS_X86_SIMD 0
#endif

namespace ftlbench {
namespace {

#if GFX_HAS_X86_SIMD
#  define GFX_TARGET_AVX2 __attribute__((target("avx2")))

inline bool HasAvx2() noexcept {
    static const bool supported = []() noexcept {
        __builtin_cpu_init();
        return __builtin_cpu_supports("avx2") != 0;
    }();
    return supported;
}
#else
#  define GFX_TARGET_AVX2
inline bool HasAvx2() noexcept {
    return false;
}
#endif

inline float RandUnit(Rng64& rng) noexcept {
    return static_cast<float>(rng.next() >> 40u) * (1.0f / 16777216.0f);
}

inline float RandRange(Rng64& rng, float low, float high) noexcept {
    return low + (high - low) * RandUnit(rng);
}

struct GfxAccum {
    std::uint64_t sum = 0;

    void Add(std::uint32_t tag, std::uint32_t bits) noexcept {
        const std::uint64_t value =
            (static_cast<std::uint64_t>(bits) << 32u) |
            static_cast<std::uint64_t>(tag);
        sum += (value * 0x9E3779B97F4A7C15ULL) ^ (value >> 29u);
    }

    void AddFloat(std::uint32_t tag, float value) noexcept {
        Add(tag, __builtin_bit_cast(std::uint32_t, value));
    }
};

inline void AddFloatField(GfxAccum& accum, const float* data, std::size_t count,
                          std::uint32_t tagBase) noexcept {
    for (std::size_t i = 0; i < count; ++i) {
        accum.AddFloat(tagBase + static_cast<std::uint32_t>(i), data[i]);
    }
}

inline std::uint64_t HashWords64(const std::uint64_t* data,
                                 std::size_t count) noexcept {
    std::uint64_t hash = kChecksumSeed;
    for (std::size_t i = 0; i < count; ++i) {
        hash = MixHash(hash, data[i]);
    }
    return hash;
}

inline std::uint32_t FloatBits(float value) noexcept {
    return __builtin_bit_cast(std::uint32_t, value);
}

inline void FillFtlFloats(ftl::vector<float>& dst,
                          const std::vector<float>& src) noexcept {
    const ftl::Size count = static_cast<ftl::Size>(src.size());
    (void)dst.resize(count);
    (void)ftl::mem::Copy(dst.data(), src.data(),
                         count * static_cast<ftl::Size>(sizeof(float)));
}

inline void ResizeFtlFloats(ftl::vector<float>& dst, std::size_t count) noexcept {
    (void)dst.resize(static_cast<ftl::Size>(count));
}

void MakeFrustumPlanes(float* planes, Rng64& rng) noexcept {
    for (int pair = 0; pair < 3; ++pair) {
        float nx = RandRange(rng, -1.0f, 1.0f);
        float ny = RandRange(rng, -1.0f, 1.0f);
        float nz = RandRange(rng, -1.0f, 1.0f);
        if (nx == 0.0f && ny == 0.0f && nz == 0.0f) {
            nx = 1.0f;
        }
        const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
        const float inv = 1.0f / length;
        nx *= inv;
        ny *= inv;
        nz *= inv;
        const float d = RandRange(rng, 35.0f, 55.0f);
        const int first = pair * 2;
        planes[first * 4 + 0] = nx;
        planes[first * 4 + 1] = ny;
        planes[first * 4 + 2] = nz;
        planes[first * 4 + 3] = d;
        planes[(first + 1) * 4 + 0] = -nx;
        planes[(first + 1) * 4 + 1] = -ny;
        planes[(first + 1) * 4 + 2] = -nz;
        planes[(first + 1) * 4 + 3] = d;
    }
}

// ---------------------------------------------------------------------------
// gfx_transform_soa_1m
// ---------------------------------------------------------------------------

constexpr std::size_t kTransformCount = 1000000;
constexpr int kTransformFrames = 20;

struct TransformInput {
    std::vector<float> px, py, pz;
    std::vector<float> vx, vy, vz;
    std::vector<float> rx, ry, rz;
    std::vector<float> wx, wy, wz;
    std::vector<float> rad;
    float planes[24]{};
    float dt = 0.0f;
    float gravityDt = 0.0f;
    std::size_t count = kTransformCount;
};

const TransformInput& GetTransformInput() {
    static const TransformInput input = []() {
        TransformInput in;
        in.px.resize(kTransformCount);
        in.py.resize(kTransformCount);
        in.pz.resize(kTransformCount);
        in.vx.resize(kTransformCount);
        in.vy.resize(kTransformCount);
        in.vz.resize(kTransformCount);
        in.rx.resize(kTransformCount);
        in.ry.resize(kTransformCount);
        in.rz.resize(kTransformCount);
        in.wx.resize(kTransformCount);
        in.wy.resize(kTransformCount);
        in.wz.resize(kTransformCount);
        in.rad.resize(kTransformCount);
        Rng64 rng(0x5452414E53464F52ULL);
        for (std::size_t i = 0; i < kTransformCount; ++i) {
            in.px[i] = RandRange(rng, -90.0f, 90.0f);
            in.py[i] = RandRange(rng, -90.0f, 90.0f);
            in.pz[i] = RandRange(rng, -90.0f, 90.0f);
            in.vx[i] = RandRange(rng, -12.0f, 12.0f);
            in.vy[i] = RandRange(rng, -12.0f, 12.0f);
            in.vz[i] = RandRange(rng, -12.0f, 12.0f);
            in.rx[i] = RandRange(rng, -3.0f, 3.0f);
            in.ry[i] = RandRange(rng, -3.0f, 3.0f);
            in.rz[i] = RandRange(rng, -3.0f, 3.0f);
            in.wx[i] = RandRange(rng, -4.0f, 4.0f);
            in.wy[i] = RandRange(rng, -4.0f, 4.0f);
            in.wz[i] = RandRange(rng, -4.0f, 4.0f);
            in.rad[i] = RandRange(rng, 0.5f, 2.5f);
        }
        in.dt = 1.0f / 60.0f;
        in.gravityDt = -9.80665f * in.dt;
        Rng64 planeRng(0x4652555354554D31ULL);
        MakeFrustumPlanes(in.planes, planeRng);
        return in;
    }();
    return input;
}

struct TransformFtlCache {
    ftl::vector<float> px, py, pz;
    ftl::vector<float> vx, vy, vz;
    ftl::vector<float> rx, ry, rz;
    ftl::vector<float> wx, wy, wz;
    ftl::vector<float> rad;
    ftl::array<float, 24> planes{};
    float dt = 0.0f;
    float gravityDt = 0.0f;
};

struct TransformFtlWork {
    ftl::vector<float> px, py, pz;
    ftl::vector<float> rx, ry, rz;
};

struct TransformAos {
    float px, py, pz;
    float vx, vy, vz;
    float rx, ry, rz;
    float wx, wy, wz;
    float rad;
};

struct TransformStlCache {
    std::vector<TransformAos> particles;
    float planes[24]{};
    float dt = 0.0f;
    float gravityDt = 0.0f;
};

struct TransformStlWork {
    std::vector<TransformAos> particles;
};

const TransformFtlCache& GetTransformFtlCache() {
    static const TransformFtlCache cache = []() {
        TransformFtlCache out;
        const TransformInput& in = GetTransformInput();
        FillFtlFloats(out.px, in.px);
        FillFtlFloats(out.py, in.py);
        FillFtlFloats(out.pz, in.pz);
        FillFtlFloats(out.vx, in.vx);
        FillFtlFloats(out.vy, in.vy);
        FillFtlFloats(out.vz, in.vz);
        FillFtlFloats(out.rx, in.rx);
        FillFtlFloats(out.ry, in.ry);
        FillFtlFloats(out.rz, in.rz);
        FillFtlFloats(out.wx, in.wx);
        FillFtlFloats(out.wy, in.wy);
        FillFtlFloats(out.wz, in.wz);
        FillFtlFloats(out.rad, in.rad);
        for (std::size_t i = 0; i < 24; ++i) {
            out.planes[i] = in.planes[i];
        }
        out.dt = in.dt;
        out.gravityDt = in.gravityDt;
        return out;
    }();
    return cache;
}

TransformFtlWork& GetTransformFtlWork() {
    static TransformFtlWork work = []() {
        TransformFtlWork out;
        ResizeFtlFloats(out.px, kTransformCount);
        ResizeFtlFloats(out.py, kTransformCount);
        ResizeFtlFloats(out.pz, kTransformCount);
        ResizeFtlFloats(out.rx, kTransformCount);
        ResizeFtlFloats(out.ry, kTransformCount);
        ResizeFtlFloats(out.rz, kTransformCount);
        return out;
    }();
    return work;
}

const TransformStlCache& GetTransformStlCache() {
    static const TransformStlCache cache = []() {
        TransformStlCache out;
        const TransformInput& in = GetTransformInput();
        out.particles.resize(kTransformCount);
        for (std::size_t i = 0; i < kTransformCount; ++i) {
            TransformAos& t = out.particles[i];
            t.px = in.px[i];
            t.py = in.py[i];
            t.pz = in.pz[i];
            t.vx = in.vx[i];
            t.vy = in.vy[i];
            t.vz = in.vz[i];
            t.rx = in.rx[i];
            t.ry = in.ry[i];
            t.rz = in.rz[i];
            t.wx = in.wx[i];
            t.wy = in.wy[i];
            t.wz = in.wz[i];
            t.rad = in.rad[i];
        }
        for (std::size_t i = 0; i < 24; ++i) {
            out.planes[i] = in.planes[i];
        }
        out.dt = in.dt;
        out.gravityDt = in.gravityDt;
        return out;
    }();
    return cache;
}

TransformStlWork& GetTransformStlWork() {
    static TransformStlWork work = []() {
        TransformStlWork out;
        out.particles.resize(kTransformCount);
        return out;
    }();
    return work;
}

#if GFX_HAS_X86_SIMD
GFX_TARGET_AVX2
void RunTransformFtlAvx2(const TransformFtlCache& src, TransformFtlWork& out,
                         std::uint64_t& visibleCount,
                         std::uint64_t& visibleSum) noexcept {
    const __m256 vdt = _mm256_set1_ps(src.dt);
    const __m256 vg = _mm256_set1_ps(src.gravityDt);
    const __m256 signMask = _mm256_set1_ps(-0.0f);
    const float* __restrict planes = src.planes.data();
    ftl::Size i = 0;
    for (; i + 8 <= static_cast<ftl::Size>(kTransformCount); i += 8) {
        __m256 posx = _mm256_loadu_ps(src.px.data() + i);
        __m256 posy = _mm256_loadu_ps(src.py.data() + i);
        __m256 posz = _mm256_loadu_ps(src.pz.data() + i);
        __m256 velx = _mm256_loadu_ps(src.vx.data() + i);
        __m256 vely = _mm256_loadu_ps(src.vy.data() + i);
        __m256 velz = _mm256_loadu_ps(src.vz.data() + i);
        __m256 rotx = _mm256_loadu_ps(src.rx.data() + i);
        __m256 roty = _mm256_loadu_ps(src.ry.data() + i);
        __m256 rotz = _mm256_loadu_ps(src.rz.data() + i);
        const __m256 angx = _mm256_loadu_ps(src.wx.data() + i);
        const __m256 angy = _mm256_loadu_ps(src.wy.data() + i);
        const __m256 angz = _mm256_loadu_ps(src.wz.data() + i);
        for (int frame = 0; frame < kTransformFrames; ++frame) {
            posx = _mm256_add_ps(posx, _mm256_mul_ps(velx, vdt));
            posy = _mm256_add_ps(posy, _mm256_mul_ps(vely, vdt));
            posz = _mm256_add_ps(posz, _mm256_mul_ps(velz, vdt));
            vely = _mm256_add_ps(vely, vg);
            rotx = _mm256_add_ps(rotx, _mm256_mul_ps(angx, vdt));
            roty = _mm256_add_ps(roty, _mm256_mul_ps(angy, vdt));
            rotz = _mm256_add_ps(rotz, _mm256_mul_ps(angz, vdt));
        }
        _mm256_storeu_ps(out.px.data() + i, posx);
        _mm256_storeu_ps(out.py.data() + i, posy);
        _mm256_storeu_ps(out.pz.data() + i, posz);
        _mm256_storeu_ps(out.rx.data() + i, rotx);
        _mm256_storeu_ps(out.ry.data() + i, roty);
        _mm256_storeu_ps(out.rz.data() + i, rotz);
        const __m256 rad = _mm256_loadu_ps(src.rad.data() + i);
        const __m256 negRad = _mm256_xor_ps(rad, signMask);
        __m256 outside = _mm256_setzero_ps();
        for (int p = 0; p < 6; ++p) {
            const float* plane = planes + p * 4;
            const __m256 nx = _mm256_broadcast_ss(plane + 0);
            const __m256 ny = _mm256_broadcast_ss(plane + 1);
            const __m256 nz = _mm256_broadcast_ss(plane + 2);
            const __m256 d = _mm256_broadcast_ss(plane + 3);
            __m256 t = _mm256_add_ps(_mm256_mul_ps(nx, posx),
                                     _mm256_mul_ps(ny, posy));
            t = _mm256_add_ps(t, _mm256_mul_ps(nz, posz));
            t = _mm256_add_ps(t, d);
            outside = _mm256_or_ps(
                outside, _mm256_cmp_ps(t, negRad, _CMP_LT_OQ));
        }
        const unsigned mask =
            static_cast<unsigned>(_mm256_movemask_ps(outside));
        const unsigned visibleBits = (~mask) & 0xFFu;
        if (visibleBits == 0xFFu) {
            visibleCount += 8u;
            const std::uint64_t base = static_cast<std::uint64_t>(i);
            visibleSum += base + 0u + base + 1u + base + 2u + base + 3u +
                          base + 4u + base + 5u + base + 6u + base + 7u;
        } else if (visibleBits != 0u) {
            for (unsigned lane = 0; lane < 8u; ++lane) {
                if (((visibleBits >> lane) & 1u) != 0u) {
                    ++visibleCount;
                    visibleSum += static_cast<std::uint64_t>(i) +
                                  static_cast<std::uint64_t>(lane);
                }
            }
        }
    }
    for (; i < static_cast<ftl::Size>(kTransformCount); ++i) {
        float posx = src.px[i];
        float posy = src.py[i];
        float posz = src.pz[i];
        float vely = src.vy[i];
        float rotx = src.rx[i];
        float roty = src.ry[i];
        float rotz = src.rz[i];
        const float velx = src.vx[i];
        const float velz = src.vz[i];
        const float angx = src.wx[i];
        const float angy = src.wy[i];
        const float angz = src.wz[i];
        for (int frame = 0; frame < kTransformFrames; ++frame) {
            posx += velx * src.dt;
            posy += vely * src.dt;
            posz += velz * src.dt;
            vely += src.gravityDt;
            rotx += angx * src.dt;
            roty += angy * src.dt;
            rotz += angz * src.dt;
        }
        out.px[i] = posx;
        out.py[i] = posy;
        out.pz[i] = posz;
        out.rx[i] = rotx;
        out.ry[i] = roty;
        out.rz[i] = rotz;
        bool outside = false;
        for (int p = 0; p < 6; ++p) {
            const float* plane = planes + p * 4;
            const float t =
                ((plane[0] * posx + plane[1] * posy) + plane[2] * posz) +
                plane[3];
            if (t < -src.rad[i]) {
                outside = true;
                break;
            }
        }
        if (!outside) {
            ++visibleCount;
            visibleSum += static_cast<std::uint64_t>(i);
        }
    }
    _mm256_zeroupper();
}
#endif

void RunTransformFtlScalar(const TransformFtlCache& src,
                           TransformFtlWork& out,
                           std::uint64_t& visibleCount,
                           std::uint64_t& visibleSum) noexcept {
    const float dt = src.dt;
    const float gravityDt = src.gravityDt;
    const float* planes = src.planes.data();
    for (ftl::Size i = 0; i < static_cast<ftl::Size>(kTransformCount); ++i) {
        float posx = src.px[i];
        float posy = src.py[i];
        float posz = src.pz[i];
        float vely = src.vy[i];
        float rotx = src.rx[i];
        float roty = src.ry[i];
        float rotz = src.rz[i];
        const float velx = src.vx[i];
        const float velz = src.vz[i];
        const float angx = src.wx[i];
        const float angy = src.wy[i];
        const float angz = src.wz[i];
        for (int frame = 0; frame < kTransformFrames; ++frame) {
            posx += velx * dt;
            posy += vely * dt;
            posz += velz * dt;
            vely += gravityDt;
            rotx += angx * dt;
            roty += angy * dt;
            rotz += angz * dt;
        }
        out.px[i] = posx;
        out.py[i] = posy;
        out.pz[i] = posz;
        out.rx[i] = rotx;
        out.ry[i] = roty;
        out.rz[i] = rotz;
        bool outside = false;
        for (int p = 0; p < 6; ++p) {
            const float* plane = planes + p * 4;
            const float t =
                ((plane[0] * posx + plane[1] * posy) + plane[2] * posz) +
                plane[3];
            if (t < -src.rad[i]) {
                outside = true;
                break;
            }
        }
        if (!outside) {
            ++visibleCount;
            visibleSum += static_cast<std::uint64_t>(i);
        }
    }
}

void RunGfxTransformFtl(RunResult& result) {
    const TransformFtlCache& src = GetTransformFtlCache();
    TransformFtlWork& work = GetTransformFtlWork();
    std::uint64_t visibleCount = 0;
    std::uint64_t visibleSum = 0;
#if GFX_HAS_X86_SIMD
    if (HasAvx2()) {
        RunTransformFtlAvx2(src, work, visibleCount, visibleSum);
    } else {
        RunTransformFtlScalar(src, work, visibleCount, visibleSum);
    }
#else
    RunTransformFtlScalar(src, work, visibleCount, visibleSum);
#endif
    GfxAccum accum;
    AddFloatField(accum, work.px.data(), kTransformCount, 0u);
    AddFloatField(accum, work.py.data(), kTransformCount,
                  static_cast<std::uint32_t>(kTransformCount));
    AddFloatField(accum, work.pz.data(), kTransformCount,
                  static_cast<std::uint32_t>(kTransformCount * 2));
    AddFloatField(accum, work.rx.data(), kTransformCount,
                  static_cast<std::uint32_t>(kTransformCount * 3));
    AddFloatField(accum, work.ry.data(), kTransformCount,
                  static_cast<std::uint32_t>(kTransformCount * 4));
    AddFloatField(accum, work.rz.data(), kTransformCount,
                  static_cast<std::uint32_t>(kTransformCount * 5));
    result.checksum = MixHash(MixHash(accum.sum, visibleCount), visibleSum);
    result.ops = static_cast<std::uint64_t>(kTransformCount) *
                 static_cast<std::uint64_t>(kTransformFrames + 1);
}

void RunGfxTransformStl(RunResult& result) {
    const TransformStlCache& src = GetTransformStlCache();
    TransformStlWork& work = GetTransformStlWork();
    const float dt = src.dt;
    const float gravityDt = src.gravityDt;
    const float* planes = src.planes;
    for (std::size_t i = 0; i < kTransformCount; ++i) {
        const TransformAos& source = src.particles[i];
        float posx = source.px;
        float posy = source.py;
        float posz = source.pz;
        float vely = source.vy;
        float rotx = source.rx;
        float roty = source.ry;
        float rotz = source.rz;
        const float velx = source.vx;
        const float velz = source.vz;
        const float angx = source.wx;
        const float angy = source.wy;
        const float angz = source.wz;
        for (int frame = 0; frame < kTransformFrames; ++frame) {
            posx += velx * dt;
            posy += vely * dt;
            posz += velz * dt;
            vely += gravityDt;
            rotx += angx * dt;
            roty += angy * dt;
            rotz += angz * dt;
        }
        TransformAos& t = work.particles[i];
        t.px = posx;
        t.py = posy;
        t.pz = posz;
        t.vx = velx;
        t.vy = vely;
        t.vz = velz;
        t.wx = angx;
        t.wy = angy;
        t.wz = angz;
        t.rx = rotx;
        t.ry = roty;
        t.rz = rotz;
        t.rad = source.rad;
    }
    std::uint64_t visibleCount = 0;
    std::uint64_t visibleSum = 0;
    for (std::size_t i = 0; i < kTransformCount; ++i) {
        const TransformAos& t = work.particles[i];
        bool outside = false;
        for (int p = 0; p < 6; ++p) {
            const float* plane = planes + p * 4;
            const float value =
                ((plane[0] * t.px + plane[1] * t.py) + plane[2] * t.pz) +
                plane[3];
            if (value < -t.rad) {
                outside = true;
                break;
            }
        }
        if (!outside) {
            ++visibleCount;
            visibleSum += static_cast<std::uint64_t>(i);
        }
    }
    GfxAccum accum;
    for (std::size_t i = 0; i < kTransformCount; ++i) {
        const TransformAos& t = work.particles[i];
        const std::uint32_t idx = static_cast<std::uint32_t>(i);
        accum.AddFloat(0u + idx, t.px);
        accum.AddFloat(static_cast<std::uint32_t>(kTransformCount) + idx, t.py);
        accum.AddFloat(static_cast<std::uint32_t>(kTransformCount * 2) + idx, t.pz);
        accum.AddFloat(static_cast<std::uint32_t>(kTransformCount * 3) + idx, t.rx);
        accum.AddFloat(static_cast<std::uint32_t>(kTransformCount * 4) + idx, t.ry);
        accum.AddFloat(static_cast<std::uint32_t>(kTransformCount * 5) + idx, t.rz);
    }
    result.checksum = MixHash(MixHash(accum.sum, visibleCount), visibleSum);
    result.ops = static_cast<std::uint64_t>(kTransformCount) *
                 static_cast<std::uint64_t>(kTransformFrames + 1);
}

// ---------------------------------------------------------------------------
// gfx_vertex_skinning
// ---------------------------------------------------------------------------

constexpr std::size_t kSkinVertexCount = 100000;
constexpr std::size_t kSkinBoneCount = 64;
constexpr int kSkinInfluences = 4;

struct SkinInput {
    std::vector<float> px, py, pz;
    std::vector<std::int32_t> bones[kSkinInfluences];
    std::vector<float> weights[kSkinInfluences];
    float matrices[kSkinBoneCount * 16]{};
};

const SkinInput& GetSkinInput() {
    static const SkinInput input = []() {
        SkinInput in;
        in.px.resize(kSkinVertexCount);
        in.py.resize(kSkinVertexCount);
        in.pz.resize(kSkinVertexCount);
        for (int s = 0; s < kSkinInfluences; ++s) {
            in.bones[s].resize(kSkinVertexCount);
            in.weights[s].resize(kSkinVertexCount);
        }
        Rng64 rng(0x534B494E4E494E47ULL);
        for (std::size_t b = 0; b < kSkinBoneCount; ++b) {
            float* m = in.matrices + b * 16;
            for (int col = 0; col < 3; ++col) {
                for (int row = 0; row < 3; ++row) {
                    const float base = (col == row) ? 1.0f : 0.0f;
                    m[col * 4 + row] =
                        base + RandRange(rng, -0.35f, 0.35f);
                }
                m[col * 4 + 3] = 0.0f;
            }
            m[12] = RandRange(rng, -8.0f, 8.0f);
            m[13] = RandRange(rng, -8.0f, 8.0f);
            m[14] = RandRange(rng, -8.0f, 8.0f);
            m[15] = 1.0f;
        }
        for (std::size_t i = 0; i < kSkinVertexCount; ++i) {
            in.px[i] = RandRange(rng, -20.0f, 20.0f);
            in.py[i] = RandRange(rng, -20.0f, 20.0f);
            in.pz[i] = RandRange(rng, -20.0f, 20.0f);
            float sum = 0.0f;
            float localWeights[kSkinInfluences]{};
            for (int s = 0; s < kSkinInfluences; ++s) {
                localWeights[s] = RandRange(rng, 0.01f, 1.0f);
                sum += localWeights[s];
            }
            const float invSum = 1.0f / sum;
            for (int s = 0; s < kSkinInfluences; ++s) {
                in.bones[s][i] =
                    static_cast<std::int32_t>(rng.next() % kSkinBoneCount);
                in.weights[s][i] = localWeights[s] * invSum;
            }
        }
        return in;
    }();
    return input;
}

struct SkinVertexAos {
    float x, y, z;
    std::int32_t bone[4];
    float weight[4];
};

struct SkinFtlCache {
    ftl::vector<float> px, py, pz;
    ftl::vector<std::int32_t> bones[kSkinInfluences];
    ftl::vector<float> weights[kSkinInfluences];
    ftl::vector<float> boneMats;
    ftl::array<ftl::ma::Mat4, kSkinBoneCount> ftlMats{};
    ftl::vector<SkinVertexAos> aos;
};

struct SkinFtlWork {
    ftl::vector<float> soaX, soaY, soaZ;
    ftl::vector<float> aosX, aosY, aosZ;
};

struct SkinStlCache {
    std::vector<float> px, py, pz;
    std::vector<std::int32_t> bones[kSkinInfluences];
    std::vector<float> weights[kSkinInfluences];
    std::vector<float> boneMats;
    std::vector<SkinVertexAos> aos;
};

struct SkinStlWork {
    std::vector<float> soaX, soaY, soaZ;
    std::vector<float> aosX, aosY, aosZ;
};

inline void FillFtlInts(ftl::vector<std::int32_t>& dst,
                        const std::vector<std::int32_t>& src) noexcept {
    const ftl::Size count = static_cast<ftl::Size>(src.size());
    (void)dst.resize(count);
    (void)ftl::mem::Copy(dst.data(), src.data(),
                         count * static_cast<ftl::Size>(sizeof(std::int32_t)));
}

const SkinFtlCache& GetSkinFtlCache() {
    static const SkinFtlCache cache = []() {
        SkinFtlCache out;
        const SkinInput& in = GetSkinInput();
        FillFtlFloats(out.px, in.px);
        FillFtlFloats(out.py, in.py);
        FillFtlFloats(out.pz, in.pz);
        for (int s = 0; s < kSkinInfluences; ++s) {
            FillFtlInts(out.bones[s], in.bones[s]);
            FillFtlFloats(out.weights[s], in.weights[s]);
        }
        const ftl::Size matrixCount = static_cast<ftl::Size>(kSkinBoneCount * 16);
        (void)out.boneMats.resize(matrixCount);
        (void)ftl::mem::Copy(out.boneMats.data(), in.matrices,
                             matrixCount * static_cast<ftl::Size>(sizeof(float)));
        for (std::size_t b = 0; b < kSkinBoneCount; ++b) {
            ftl::ma::Mat4 m;
            for (int col = 0; col < 4; ++col) {
                for (int row = 0; row < 4; ++row) {
                    m.c[col][row] =
                        in.matrices[b * 16 + static_cast<std::size_t>(col * 4 + row)];
                }
            }
            out.ftlMats[b] = m;
        }
        const ftl::Size count = static_cast<ftl::Size>(kSkinVertexCount);
        (void)out.aos.resize(count);
        for (std::size_t i = 0; i < kSkinVertexCount; ++i) {
            SkinVertexAos& v = out.aos[i];
            v.x = in.px[i];
            v.y = in.py[i];
            v.z = in.pz[i];
            for (int s = 0; s < kSkinInfluences; ++s) {
                v.bone[s] = in.bones[s][i];
                v.weight[s] = in.weights[s][i];
            }
        }
        return out;
    }();
    return cache;
}

SkinFtlWork& GetSkinFtlWork() {
    static SkinFtlWork work = []() {
        SkinFtlWork out;
        ResizeFtlFloats(out.soaX, kSkinVertexCount);
        ResizeFtlFloats(out.soaY, kSkinVertexCount);
        ResizeFtlFloats(out.soaZ, kSkinVertexCount);
        ResizeFtlFloats(out.aosX, kSkinVertexCount);
        ResizeFtlFloats(out.aosY, kSkinVertexCount);
        ResizeFtlFloats(out.aosZ, kSkinVertexCount);
        return out;
    }();
    return work;
}

const SkinStlCache& GetSkinStlCache() {
    static const SkinStlCache cache = []() {
        SkinStlCache out;
        const SkinInput& in = GetSkinInput();
        out.px = in.px;
        out.py = in.py;
        out.pz = in.pz;
        for (int s = 0; s < kSkinInfluences; ++s) {
            out.bones[s] = in.bones[s];
            out.weights[s] = in.weights[s];
        }
        out.boneMats.assign(in.matrices, in.matrices + kSkinBoneCount * 16);
        out.aos.resize(kSkinVertexCount);
        for (std::size_t i = 0; i < kSkinVertexCount; ++i) {
            SkinVertexAos& v = out.aos[i];
            v.x = in.px[i];
            v.y = in.py[i];
            v.z = in.pz[i];
            for (int s = 0; s < kSkinInfluences; ++s) {
                v.bone[s] = in.bones[s][i];
                v.weight[s] = in.weights[s][i];
            }
        }
        return out;
    }();
    return cache;
}

SkinStlWork& GetSkinStlWork() {
    static SkinStlWork work = []() {
        SkinStlWork out;
        out.soaX.resize(kSkinVertexCount);
        out.soaY.resize(kSkinVertexCount);
        out.soaZ.resize(kSkinVertexCount);
        out.aosX.resize(kSkinVertexCount);
        out.aosY.resize(kSkinVertexCount);
        out.aosZ.resize(kSkinVertexCount);
        return out;
    }();
    return work;
}

#if GFX_HAS_X86_SIMD && defined(__SSE2__)
inline __m128 SkinTransformSse(const float* matrix, float x, float y,
                               float z) noexcept {
    __m128 value = _mm_mul_ps(_mm_loadu_ps(matrix), _mm_set1_ps(x));
    value = _mm_add_ps(value,
                       _mm_mul_ps(_mm_loadu_ps(matrix + 4), _mm_set1_ps(y)));
    value = _mm_add_ps(value,
                       _mm_mul_ps(_mm_loadu_ps(matrix + 8), _mm_set1_ps(z)));
    return _mm_add_ps(value, _mm_loadu_ps(matrix + 12));
}

void RunSkinSoaFtlSimd(const SkinFtlCache& src, SkinFtlWork& out) noexcept {
    const float* mats = src.boneMats.data();
    for (std::size_t i = 0; i < kSkinVertexCount; ++i) {
        const float x = src.px[i];
        const float y = src.py[i];
        const float z = src.pz[i];
        __m128 accum = _mm_setzero_ps();
        for (int s = 0; s < kSkinInfluences; ++s) {
            const float* m =
                mats + static_cast<std::size_t>(src.bones[s][i]) * 16u;
            const __m128 transformed = SkinTransformSse(m, x, y, z);
            const __m128 weighted =
                _mm_mul_ps(transformed, _mm_set1_ps(src.weights[s][i]));
            accum = s == 0 ? weighted : _mm_add_ps(accum, weighted);
        }
        float result[4];
        _mm_storeu_ps(result, accum);
        out.soaX[i] = result[0];
        out.soaY[i] = result[1];
        out.soaZ[i] = result[2];
    }
}

void RunSkinAosFtlSimd(const SkinFtlCache& src, SkinFtlWork& out) noexcept {
    const float* mats = src.boneMats.data();
    for (std::size_t i = 0; i < kSkinVertexCount; ++i) {
        const SkinVertexAos& v = src.aos[i];
        __m128 accum = _mm_setzero_ps();
        for (int s = 0; s < kSkinInfluences; ++s) {
            const float* m =
                mats + static_cast<std::size_t>(v.bone[s]) * 16u;
            const __m128 transformed = SkinTransformSse(m, v.x, v.y, v.z);
            const __m128 weighted =
                _mm_mul_ps(transformed, _mm_set1_ps(v.weight[s]));
            accum = s == 0 ? weighted : _mm_add_ps(accum, weighted);
        }
        float result[4];
        _mm_storeu_ps(result, accum);
        out.aosX[i] = result[0];
        out.aosY[i] = result[1];
        out.aosZ[i] = result[2];
    }
}
#endif

#if GFX_HAS_X86_SIMD
GFX_TARGET_AVX2
inline __m256 SkinLoadPair(const float* first, const float* second,
                           int offset) noexcept {
    const __m128 low = _mm_loadu_ps(first + offset);
    const __m128 high = _mm_loadu_ps(second + offset);
    return _mm256_insertf128_ps(_mm256_castps128_ps256(low), high, 1);
}

GFX_TARGET_AVX2
inline __m256 SkinTransformPairAvx2(const float* first, const float* second,
                                    float x0, float y0, float z0,
                                    float x1, float y1, float z1) noexcept {
    const __m256 c0 = SkinLoadPair(first, second, 0);
    const __m256 c1 = SkinLoadPair(first, second, 4);
    const __m256 c2 = SkinLoadPair(first, second, 8);
    const __m256 c3 = SkinLoadPair(first, second, 12);
    const __m256 xs = _mm256_set_m128(_mm_set1_ps(x1), _mm_set1_ps(x0));
    const __m256 ys = _mm256_set_m128(_mm_set1_ps(y1), _mm_set1_ps(y0));
    const __m256 zs = _mm256_set_m128(_mm_set1_ps(z1), _mm_set1_ps(z0));
    __m256 value = _mm256_mul_ps(c0, xs);
    value = _mm256_add_ps(value, _mm256_mul_ps(c1, ys));
    value = _mm256_add_ps(value, _mm256_mul_ps(c2, zs));
    return _mm256_add_ps(value, c3);
}

GFX_TARGET_AVX2
void RunSkinSoaFtlAvx2Pair(const SkinFtlCache& src,
                           SkinFtlWork& out) noexcept {
    const float* mats = src.boneMats.data();
    std::size_t i = 0u;
    for (; i + 2u <= kSkinVertexCount; i += 2u) {
        __m256 accum = _mm256_setzero_ps();
        for (int s = 0; s < kSkinInfluences; ++s) {
            const float* m0 =
                mats + static_cast<std::size_t>(src.bones[s][i]) * 16u;
            const float* m1 =
                mats + static_cast<std::size_t>(src.bones[s][i + 1u]) * 16u;
            const __m256 transformed = SkinTransformPairAvx2(
                m0, m1, src.px[i], src.py[i], src.pz[i],
                src.px[i + 1u], src.py[i + 1u], src.pz[i + 1u]);
            const __m256 weights = _mm256_set_m128(
                _mm_set1_ps(src.weights[s][i + 1u]),
                _mm_set1_ps(src.weights[s][i]));
            const __m256 weighted = _mm256_mul_ps(transformed, weights);
            accum = s == 0 ? weighted : _mm256_add_ps(accum, weighted);
        }
        alignas(16) float low[4];
        alignas(16) float high[4];
        _mm_storeu_ps(low, _mm256_castps256_ps128(accum));
        _mm_storeu_ps(high, _mm256_extractf128_ps(accum, 1));
        out.soaX[i] = low[0];
        out.soaY[i] = low[1];
        out.soaZ[i] = low[2];
        out.soaX[i + 1u] = high[0];
        out.soaY[i + 1u] = high[1];
        out.soaZ[i + 1u] = high[2];
    }
    for (; i < kSkinVertexCount; ++i) {
        __m128 accum = _mm_setzero_ps();
        for (int s = 0; s < kSkinInfluences; ++s) {
            const float* m =
                mats + static_cast<std::size_t>(src.bones[s][i]) * 16u;
            const __m128 transformed =
                SkinTransformSse(m, src.px[i], src.py[i], src.pz[i]);
            const __m128 weighted =
                _mm_mul_ps(transformed, _mm_set1_ps(src.weights[s][i]));
            accum = s == 0 ? weighted : _mm_add_ps(accum, weighted);
        }
        float result[4];
        _mm_storeu_ps(result, accum);
        out.soaX[i] = result[0];
        out.soaY[i] = result[1];
        out.soaZ[i] = result[2];
    }
    _mm256_zeroupper();
}

GFX_TARGET_AVX2
void RunSkinAosFtlAvx2Pair(const SkinFtlCache& src,
                           SkinFtlWork& out) noexcept {
    const float* mats = src.boneMats.data();
    std::size_t i = 0u;
    for (; i + 2u <= kSkinVertexCount; i += 2u) {
        const SkinVertexAos& v0 = src.aos[i];
        const SkinVertexAos& v1 = src.aos[i + 1u];
        __m256 accum = _mm256_setzero_ps();
        for (int s = 0; s < kSkinInfluences; ++s) {
            const float* m0 =
                mats + static_cast<std::size_t>(v0.bone[s]) * 16u;
            const float* m1 =
                mats + static_cast<std::size_t>(v1.bone[s]) * 16u;
            const __m256 transformed = SkinTransformPairAvx2(
                m0, m1, v0.x, v0.y, v0.z, v1.x, v1.y, v1.z);
            const __m256 weights = _mm256_set_m128(
                _mm_set1_ps(v1.weight[s]), _mm_set1_ps(v0.weight[s]));
            const __m256 weighted = _mm256_mul_ps(transformed, weights);
            accum = s == 0 ? weighted : _mm256_add_ps(accum, weighted);
        }
        alignas(16) float low[4];
        alignas(16) float high[4];
        _mm_storeu_ps(low, _mm256_castps256_ps128(accum));
        _mm_storeu_ps(high, _mm256_extractf128_ps(accum, 1));
        out.aosX[i] = low[0];
        out.aosY[i] = low[1];
        out.aosZ[i] = low[2];
        out.aosX[i + 1u] = high[0];
        out.aosY[i + 1u] = high[1];
        out.aosZ[i + 1u] = high[2];
    }
    for (; i < kSkinVertexCount; ++i) {
        const SkinVertexAos& v = src.aos[i];
        __m128 accum = _mm_setzero_ps();
        for (int s = 0; s < kSkinInfluences; ++s) {
            const float* m =
                mats + static_cast<std::size_t>(v.bone[s]) * 16u;
            const __m128 transformed = SkinTransformSse(m, v.x, v.y, v.z);
            const __m128 weighted =
                _mm_mul_ps(transformed, _mm_set1_ps(v.weight[s]));
            accum = s == 0 ? weighted : _mm_add_ps(accum, weighted);
        }
        float result[4];
        _mm_storeu_ps(result, accum);
        out.aosX[i] = result[0];
        out.aosY[i] = result[1];
        out.aosZ[i] = result[2];
    }
    _mm256_zeroupper();
}
#endif

[[maybe_unused]] void RunSkinSoaFtlScalar(const SkinFtlCache& src, SkinFtlWork& out) noexcept {
    const float* mats = src.boneMats.data();
    for (ftl::Size i = 0; i < static_cast<ftl::Size>(kSkinVertexCount); ++i) {
        const float x = src.px[i];
        const float y = src.py[i];
        const float z = src.pz[i];
        float ox = 0.0f;
        float oy = 0.0f;
        float oz = 0.0f;
        for (int s = 0; s < kSkinInfluences; ++s) {
            const float* m = mats + static_cast<ftl::Size>(src.bones[s][i]) * 16;
            const float w = src.weights[s][i];
            const float tx = ((m[0] * x + m[4] * y) + m[8] * z) + m[12];
            const float ty = ((m[1] * x + m[5] * y) + m[9] * z) + m[13];
            const float tz = ((m[2] * x + m[6] * y) + m[10] * z) + m[14];
            if (s == 0) {
                ox = tx * w;
                oy = ty * w;
                oz = tz * w;
            } else {
                ox += tx * w;
                oy += ty * w;
                oz += tz * w;
            }
        }
        out.soaX[i] = ox;
        out.soaY[i] = oy;
        out.soaZ[i] = oz;
    }
}

[[maybe_unused]] void RunSkinAosFtl(const SkinFtlCache& src, SkinFtlWork& out) noexcept {
    const ftl::Size count = static_cast<ftl::Size>(kSkinVertexCount);
    for (ftl::Size i = 0; i < count; ++i) {
        const SkinVertexAos& v = src.aos[i];
        float ox = 0.0f;
        float oy = 0.0f;
        float oz = 0.0f;
        for (int s = 0; s < kSkinInfluences; ++s) {
            const ftl::ma::Mat4& m = src.ftlMats[static_cast<std::size_t>(v.bone[s])];
            const ftl::ma::Vec4 r =
                m.c[0] * v.x + m.c[1] * v.y + m.c[2] * v.z + m.c[3];
            const float w = v.weight[s];
            if (s == 0) {
                ox = r.x * w;
                oy = r.y * w;
                oz = r.z * w;
            } else {
                ox += r.x * w;
                oy += r.y * w;
                oz += r.z * w;
            }
        }
        out.aosX[i] = ox;
        out.aosY[i] = oy;
        out.aosZ[i] = oz;
    }
}

void RunGfxSkinningFtl(RunResult& result) {
    const SkinFtlCache& src = GetSkinFtlCache();
    SkinFtlWork& work = GetSkinFtlWork();
#if GFX_HAS_X86_SIMD && defined(__SSE2__)
    if (HasAvx2()) {
        RunSkinSoaFtlAvx2Pair(src, work);
        RunSkinAosFtlAvx2Pair(src, work);
    } else {
        RunSkinSoaFtlSimd(src, work);
        RunSkinAosFtlSimd(src, work);
    }
#else
    RunSkinSoaFtlScalar(src, work);
    RunSkinAosFtl(src, work);
#endif
    GfxAccum accum;
    const std::uint32_t stride = static_cast<std::uint32_t>(kSkinVertexCount);
    AddFloatField(accum, work.soaX.data(), kSkinVertexCount, 0u * stride);
    AddFloatField(accum, work.soaY.data(), kSkinVertexCount, 1u * stride);
    AddFloatField(accum, work.soaZ.data(), kSkinVertexCount, 2u * stride);
    AddFloatField(accum, work.aosX.data(), kSkinVertexCount, 3u * stride);
    AddFloatField(accum, work.aosY.data(), kSkinVertexCount, 4u * stride);
    AddFloatField(accum, work.aosZ.data(), kSkinVertexCount, 5u * stride);
    result.checksum = accum.sum;
    result.ops = static_cast<std::uint64_t>(kSkinVertexCount) * 2u;
}

void RunGfxSkinningStl(RunResult& result) {
    const SkinStlCache& src = GetSkinStlCache();
    SkinStlWork& work = GetSkinStlWork();
    const float* mats = src.boneMats.data();
    for (std::size_t i = 0; i < kSkinVertexCount; ++i) {
        const float x = src.px[i];
        const float y = src.py[i];
        const float z = src.pz[i];
        float ox = 0.0f;
        float oy = 0.0f;
        float oz = 0.0f;
        for (int s = 0; s < kSkinInfluences; ++s) {
            const float* m = mats + static_cast<std::size_t>(src.bones[s][i]) * 16;
            const float w = src.weights[s][i];
            const float tx = ((m[0] * x + m[4] * y) + m[8] * z) + m[12];
            const float ty = ((m[1] * x + m[5] * y) + m[9] * z) + m[13];
            const float tz = ((m[2] * x + m[6] * y) + m[10] * z) + m[14];
            if (s == 0) {
                ox = tx * w;
                oy = ty * w;
                oz = tz * w;
            } else {
                ox += tx * w;
                oy += ty * w;
                oz += tz * w;
            }
        }
        work.soaX[i] = ox;
        work.soaY[i] = oy;
        work.soaZ[i] = oz;
    }
    for (std::size_t i = 0; i < kSkinVertexCount; ++i) {
        const SkinVertexAos& v = src.aos[i];
        float ox = 0.0f;
        float oy = 0.0f;
        float oz = 0.0f;
        for (int s = 0; s < kSkinInfluences; ++s) {
            const float* m = mats + static_cast<std::size_t>(v.bone[s]) * 16;
            const float x = v.x;
            const float y = v.y;
            const float z = v.z;
            const float w = v.weight[s];
            const float tx = ((m[0] * x + m[4] * y) + m[8] * z) + m[12];
            const float ty = ((m[1] * x + m[5] * y) + m[9] * z) + m[13];
            const float tz = ((m[2] * x + m[6] * y) + m[10] * z) + m[14];
            if (s == 0) {
                ox = tx * w;
                oy = ty * w;
                oz = tz * w;
            } else {
                ox += tx * w;
                oy += ty * w;
                oz += tz * w;
            }
        }
        work.aosX[i] = ox;
        work.aosY[i] = oy;
        work.aosZ[i] = oz;
    }
    GfxAccum accum;
    const std::uint32_t stride = static_cast<std::uint32_t>(kSkinVertexCount);
    AddFloatField(accum, work.soaX.data(), kSkinVertexCount, 0u * stride);
    AddFloatField(accum, work.soaY.data(), kSkinVertexCount, 1u * stride);
    AddFloatField(accum, work.soaZ.data(), kSkinVertexCount, 2u * stride);
    AddFloatField(accum, work.aosX.data(), kSkinVertexCount, 3u * stride);
    AddFloatField(accum, work.aosY.data(), kSkinVertexCount, 4u * stride);
    AddFloatField(accum, work.aosZ.data(), kSkinVertexCount, 5u * stride);
    result.checksum = accum.sum;
    result.ops = static_cast<std::uint64_t>(kSkinVertexCount) * 2u;
}

// ---------------------------------------------------------------------------
// gfx_bvh_frustum_cull
// ---------------------------------------------------------------------------

constexpr std::size_t kBvhCount = 500000;
constexpr std::uint32_t kBvhLeafSize = 8;
constexpr std::uint32_t kBvhIndexMask = 0xFFFFFu;
constexpr std::uint32_t kBvhLeafFlag = 0x80000000u;

struct BvhBox {
    float minx, miny, minz;
    float maxx, maxy, maxz;
};

struct BvhNode {
    float minx, miny, minz;
    float maxx, maxy, maxz;
    std::uint32_t a;
    std::uint32_t b;
};

static_assert(sizeof(BvhNode) == 32, "BvhNode must stay compact");

struct BvhInput {
    std::vector<float> minx, miny, minz;
    std::vector<float> maxx, maxy, maxz;
    std::vector<std::uint64_t> baseKeys;
    float planes[24]{};
};

inline std::uint32_t ExpandMorton8(std::uint32_t value) noexcept {
    std::uint32_t result = 0;
    for (unsigned bit = 0; bit < 8u; ++bit) {
        result |= ((value >> bit) & 1u) << (bit * 3u);
    }
    return result;
}

inline std::uint32_t QuantizeMortonCoord(float value) noexcept {
    const float normalized = (value + 100.0f) * (1.0f / 200.0f);
    float scaled = normalized * 255.0f;
    if (scaled < 0.0f) {
        scaled = 0.0f;
    } else if (scaled > 255.0f) {
        scaled = 255.0f;
    }
    return static_cast<std::uint32_t>(scaled);
}

inline std::uint32_t MortonCode24(float x, float y, float z) noexcept {
    const std::uint32_t qx = ExpandMorton8(QuantizeMortonCoord(x));
    const std::uint32_t qy = ExpandMorton8(QuantizeMortonCoord(y)) << 1u;
    const std::uint32_t qz = ExpandMorton8(QuantizeMortonCoord(z)) << 2u;
    return qx | qy | qz;
}

const BvhInput& GetBvhInput() {
    static const BvhInput input = []() {
        BvhInput in;
        in.minx.resize(kBvhCount);
        in.miny.resize(kBvhCount);
        in.minz.resize(kBvhCount);
        in.maxx.resize(kBvhCount);
        in.maxy.resize(kBvhCount);
        in.maxz.resize(kBvhCount);
        in.baseKeys.resize(kBvhCount);
        Rng64 rng(0x4256484652555354ULL);
        for (std::size_t i = 0; i < kBvhCount; ++i) {
            const float cx = RandRange(rng, -80.0f, 80.0f);
            const float cy = RandRange(rng, -80.0f, 80.0f);
            const float cz = RandRange(rng, -80.0f, 80.0f);
            const float hx = RandRange(rng, 0.5f, 4.0f);
            const float hy = RandRange(rng, 0.5f, 4.0f);
            const float hz = RandRange(rng, 0.5f, 4.0f);
            in.minx[i] = cx - hx;
            in.miny[i] = cy - hy;
            in.minz[i] = cz - hz;
            in.maxx[i] = cx + hx;
            in.maxy[i] = cy + hy;
            in.maxz[i] = cz + hz;
            const std::uint32_t morton = MortonCode24(cx, cy, cz);
            in.baseKeys[i] =
                (static_cast<std::uint64_t>(morton) << 20u) |
                static_cast<std::uint64_t>(i);
        }
        Rng64 planeRng(0x4652554256484C31ULL);
        MakeFrustumPlanes(in.planes, planeRng);
        return in;
    }();
    return input;
}

struct BvhFtlCache {
    ftl::vector<BvhBox> boxes;
    ftl::vector<std::uint64_t> baseKeys;
    ftl::array<float, 24> planes{};
};

struct BvhFtlWork {
    ftl::vector<std::uint64_t> keys;
    ftl::vector<BvhNode> nodes;
};

struct BvhStlCache {
    std::vector<BvhBox> boxes;
    std::vector<std::uint64_t> baseKeys;
    float planes[24]{};
};

struct BvhStlWork {
    std::vector<std::uint64_t> keys;
    std::vector<BvhNode> nodes;
};

inline void ResizeFtlU64(ftl::vector<std::uint64_t>& dst,
                         std::size_t count) noexcept {
    (void)dst.resize(static_cast<ftl::Size>(count));
}

inline void ResizeFtlNodes(ftl::vector<BvhNode>& dst,
                           std::size_t count) noexcept {
    (void)dst.resize(static_cast<ftl::Size>(count));
}

const BvhFtlCache& GetBvhFtlCache() {
    static const BvhFtlCache cache = []() {
        BvhFtlCache out;
        const BvhInput& in = GetBvhInput();
        const ftl::Size count = static_cast<ftl::Size>(kBvhCount);
        (void)out.boxes.resize(count);
        (void)out.baseKeys.resize(count);
        for (std::size_t i = 0; i < kBvhCount; ++i) {
            BvhBox& box = out.boxes[i];
            box.minx = in.minx[i];
            box.miny = in.miny[i];
            box.minz = in.minz[i];
            box.maxx = in.maxx[i];
            box.maxy = in.maxy[i];
            box.maxz = in.maxz[i];
            out.baseKeys[i] = in.baseKeys[i];
        }
        for (std::size_t i = 0; i < 24; ++i) {
            out.planes[i] = in.planes[i];
        }
        return out;
    }();
    return cache;
}

const BvhStlCache& GetBvhStlCache() {
    static const BvhStlCache cache = []() {
        BvhStlCache out;
        const BvhInput& in = GetBvhInput();
        out.boxes.resize(kBvhCount);
        out.baseKeys = in.baseKeys;
        for (std::size_t i = 0; i < kBvhCount; ++i) {
            BvhBox& box = out.boxes[i];
            box.minx = in.minx[i];
            box.miny = in.miny[i];
            box.minz = in.minz[i];
            box.maxx = in.maxx[i];
            box.maxy = in.maxy[i];
            box.maxz = in.maxz[i];
        }
        for (std::size_t i = 0; i < 24; ++i) {
            out.planes[i] = in.planes[i];
        }
        return out;
    }();
    return cache;
}

BvhFtlWork& GetBvhFtlWork() {
    static BvhFtlWork work = []() {
        BvhFtlWork out;
        ResizeFtlU64(out.keys, kBvhCount);
        const std::size_t leaves =
            (kBvhCount + kBvhLeafSize - 1u) / kBvhLeafSize;
        std::size_t leafPow2 = 1u;
        while (leafPow2 < leaves) {
            leafPow2 <<= 1u;
        }
        const std::size_t maxNodes = 2u * leafPow2 + 2u;
        ResizeFtlNodes(out.nodes, maxNodes);
        return out;
    }();
    return work;
}

BvhStlWork& GetBvhStlWork() {
    static BvhStlWork work = []() {
        BvhStlWork out;
        out.keys.resize(kBvhCount);
        const std::size_t leaves =
            (kBvhCount + kBvhLeafSize - 1u) / kBvhLeafSize;
        std::size_t leafPow2 = 1u;
        while (leafPow2 < leaves) {
            leafPow2 <<= 1u;
        }
        const std::size_t maxNodes = 2u * leafPow2 + 2u;
        out.nodes.resize(maxNodes);
        return out;
    }();
    return work;
}

inline void BvhBuildRecursive(BvhNode* nodes, std::uint32_t& nodeCount,
                              const std::uint64_t* keys,
                              const BvhBox* boxes, std::uint32_t lo,
                              std::uint32_t hi) noexcept {
    const std::uint32_t nodeIndex = nodeCount++;
    const std::uint32_t span = hi - lo;
    if (span <= kBvhLeafSize) {
        const std::uint32_t firstPrim =
            static_cast<std::uint32_t>(keys[lo] & kBvhIndexMask);
        const BvhBox& firstBox = boxes[firstPrim];
        float minx = firstBox.minx;
        float miny = firstBox.miny;
        float minz = firstBox.minz;
        float maxx = firstBox.maxx;
        float maxy = firstBox.maxy;
        float maxz = firstBox.maxz;
        for (std::uint32_t k = lo + 1u; k < hi; ++k) {
            const std::uint32_t prim =
                static_cast<std::uint32_t>(keys[k] & kBvhIndexMask);
            const BvhBox& box = boxes[prim];
            if (box.minx < minx) minx = box.minx;
            if (box.miny < miny) miny = box.miny;
            if (box.minz < minz) minz = box.minz;
            if (box.maxx > maxx) maxx = box.maxx;
            if (box.maxy > maxy) maxy = box.maxy;
            if (box.maxz > maxz) maxz = box.maxz;
        }
        BvhNode& node = nodes[nodeIndex];
        node.minx = minx;
        node.miny = miny;
        node.minz = minz;
        node.maxx = maxx;
        node.maxy = maxy;
        node.maxz = maxz;
        node.a = kBvhLeafFlag | lo;
        node.b = span;
        return;
    }
    const std::uint32_t mid = lo + span / 2u;
    const std::uint32_t left = nodeCount;
    BvhBuildRecursive(nodes, nodeCount, keys, boxes, lo, mid);
    const std::uint32_t right = nodeCount;
    BvhBuildRecursive(nodes, nodeCount, keys, boxes, mid, hi);
    const BvhNode& leftNode = nodes[left];
    const BvhNode& rightNode = nodes[right];
    BvhNode& node = nodes[nodeIndex];
    node.minx = leftNode.minx < rightNode.minx ? leftNode.minx : rightNode.minx;
    node.miny = leftNode.miny < rightNode.miny ? leftNode.miny : rightNode.miny;
    node.minz = leftNode.minz < rightNode.minz ? leftNode.minz : rightNode.minz;
    node.maxx = leftNode.maxx > rightNode.maxx ? leftNode.maxx : rightNode.maxx;
    node.maxy = leftNode.maxy > rightNode.maxy ? leftNode.maxy : rightNode.maxy;
    node.maxz = leftNode.maxz > rightNode.maxz ? leftNode.maxz : rightNode.maxz;
    node.a = left;
    node.b = right;
}

template <typename BoxLike>
inline bool BoxIntersectsPlanes(const BoxLike& box,
                                const float* planes) noexcept {
    for (int p = 0; p < 6; ++p) {
        const float* plane = planes + p * 4;
        const float nx = plane[0];
        const float ny = plane[1];
        const float nz = plane[2];
        const float px = nx >= 0.0f ? box.maxx : box.minx;
        const float py = ny >= 0.0f ? box.maxy : box.miny;
        const float pz = nz >= 0.0f ? box.maxz : box.minz;
        const float dist = ((nx * px + ny * py) + nz * pz) + plane[3];
        if (dist < 0.0f) {
            return false;
        }
    }
    return true;
}

void RunGfxBvhFtl(RunResult& result) {
    const BvhFtlCache& src = GetBvhFtlCache();
    BvhFtlWork& work = GetBvhFtlWork();
    (void)ftl::mem::Copy(work.keys.data(), src.baseKeys.data(),
                         static_cast<ftl::Size>(kBvhCount * sizeof(std::uint64_t)));
    ftl::Sort(work.keys.data(), work.keys.size());
    std::uint32_t nodeCount = 0;
    BvhBuildRecursive(work.nodes.data(), nodeCount, work.keys.data(),
                      src.boxes.data(), 0u, static_cast<std::uint32_t>(kBvhCount));
    ftl::array<std::uint32_t, 64> stack{};
    std::uint32_t stackSize = 0;
    stack[stackSize++] = 0u;
    GfxAccum visible;
    std::uint64_t visibleCount = 0;
    std::uint64_t visibleSum = 0;
    const float* planes = src.planes.data();
    while (stackSize != 0u) {
        const std::uint32_t nodeIndex = stack[--stackSize];
        const BvhNode& node = work.nodes[nodeIndex];
        if (!BoxIntersectsPlanes(node, planes)) {
            continue;
        }
        if ((node.a & kBvhLeafFlag) != 0u) {
            const std::uint32_t first = node.a & ~kBvhLeafFlag;
            const std::uint32_t countLeaf = node.b;
            for (std::uint32_t k = 0; k < countLeaf; ++k) {
                const std::uint32_t prim = static_cast<std::uint32_t>(
                    work.keys[first + k] & kBvhIndexMask);
                if (BoxIntersectsPlanes(src.boxes[prim], planes)) {
                    ++visibleCount;
                    visibleSum += prim;
                    visible.Add(prim, prim);
                }
            }
        } else {
            stack[stackSize++] = node.b;
            stack[stackSize++] = node.a;
        }
    }
    result.checksum = MixHash(MixHash(visible.sum, visibleCount), visibleSum);
    result.ops = static_cast<std::uint64_t>(kBvhCount);
}

void RunGfxBvhStl(RunResult& result) {
    const BvhStlCache& src = GetBvhStlCache();
    BvhStlWork& work = GetBvhStlWork();
    std::memcpy(work.keys.data(), src.baseKeys.data(),
                kBvhCount * sizeof(std::uint64_t));
    std::sort(work.keys.begin(), work.keys.end());
    std::uint32_t nodeCount = 0;
    BvhBuildRecursive(work.nodes.data(), nodeCount, work.keys.data(),
                      src.boxes.data(), 0u, static_cast<std::uint32_t>(kBvhCount));
    std::array<std::uint32_t, 64> stack{};
    std::uint32_t stackSize = 0;
    stack[stackSize++] = 0u;
    GfxAccum visible;
    std::uint64_t visibleCount = 0;
    std::uint64_t visibleSum = 0;
    const float* planes = src.planes;
    while (stackSize != 0u) {
        const std::uint32_t nodeIndex = stack[--stackSize];
        const BvhNode& node = work.nodes[nodeIndex];
        if (!BoxIntersectsPlanes(node, planes)) {
            continue;
        }
        if ((node.a & kBvhLeafFlag) != 0u) {
            const std::uint32_t first = node.a & ~kBvhLeafFlag;
            const std::uint32_t countLeaf = node.b;
            for (std::uint32_t k = 0; k < countLeaf; ++k) {
                const std::uint32_t prim = static_cast<std::uint32_t>(
                    work.keys[first + k] & kBvhIndexMask);
                if (BoxIntersectsPlanes(src.boxes[prim], planes)) {
                    ++visibleCount;
                    visibleSum += prim;
                    visible.Add(prim, prim);
                }
            }
        } else {
            stack[stackSize++] = node.b;
            stack[stackSize++] = node.a;
        }
    }
    result.checksum = MixHash(MixHash(visible.sum, visibleCount), visibleSum);
    result.ops = static_cast<std::uint64_t>(kBvhCount);
}

// ---------------------------------------------------------------------------
// gfx_software_tile_raster
// ---------------------------------------------------------------------------

constexpr int kRasterWidth = 1280;
constexpr int kRasterHeight = 720;
constexpr int kRasterTileSize = 16;
constexpr int kRasterTilesX = kRasterWidth / kRasterTileSize;
constexpr int kRasterTilesY = kRasterHeight / kRasterTileSize;
constexpr std::size_t kRasterTileCount =
    static_cast<std::size_t>(kRasterTilesX * kRasterTilesY);
constexpr std::size_t kRasterTriangleCount = 50000;
constexpr std::size_t kRasterMaxEntries = kRasterTriangleCount * 16u;

struct RasterInput {
    std::vector<float> verts;
};

const RasterInput& GetRasterInput() {
    static const RasterInput input = []() {
        RasterInput in;
        in.verts.resize(kRasterTriangleCount * 6u);
        Rng64 rng(0x5241535445525452ULL);
        for (std::size_t tri = 0; tri < kRasterTriangleCount; ++tri) {
            const float cx = RandRange(rng, 24.0f, 1256.0f);
            const float cy = RandRange(rng, 24.0f, 696.0f);
            float* v = in.verts.data() + tri * 6u;
            v[0] = cx + RandRange(rng, -14.0f, 14.0f);
            v[1] = cy + RandRange(rng, -14.0f, 14.0f);
            v[2] = cx + RandRange(rng, -14.0f, 14.0f);
            v[3] = cy + RandRange(rng, -14.0f, 14.0f);
            v[4] = cx + RandRange(rng, -14.0f, 14.0f);
            v[5] = cy + RandRange(rng, -14.0f, 14.0f);
        }
        return in;
    }();
    return input;
}

struct RasterTri {
    float a0, b0, c0;
    float a1, b1, c1;
    float a2, b2, c2;
    float invArea;
    std::int32_t minX, maxX, minY, maxY;
    std::uint32_t tx0, tx1, ty0, ty1;
    std::uint32_t valid;
};

struct RasterFtlCache {
    ftl::vector<float> verts;
};

struct RasterFtlWork {
    ftl::vector<RasterTri> tris;
    ftl::vector<std::uint32_t> counts;
    ftl::vector<std::uint32_t> offsets;
    ftl::vector<std::uint32_t> cursor;
    ftl::vector<std::uint32_t> entries;
    ftl::vector<std::uint32_t> covered;
};

struct RasterStlCache {
    std::vector<float> verts;
};

struct RasterStlWork {
    std::vector<RasterTri> tris;
    std::vector<std::uint32_t> counts;
    std::vector<std::uint32_t> offsets;
    std::vector<std::uint32_t> cursor;
    std::vector<std::uint32_t> entries;
    std::vector<std::uint32_t> covered;
};

const RasterFtlCache& GetRasterFtlCache() {
    static const RasterFtlCache cache = []() {
        RasterFtlCache out;
        FillFtlFloats(out.verts, GetRasterInput().verts);
        return out;
    }();
    return cache;
}

const RasterStlCache& GetRasterStlCache() {
    static const RasterStlCache cache = []() {
        RasterStlCache out;
        out.verts = GetRasterInput().verts;
        return out;
    }();
    return cache;
}

RasterFtlWork& GetRasterFtlWork() {
    static RasterFtlWork work = []() {
        RasterFtlWork out;
        (void)out.tris.resize(static_cast<ftl::Size>(kRasterTriangleCount));
        (void)out.counts.resize(static_cast<ftl::Size>(kRasterTileCount));
        (void)out.offsets.resize(static_cast<ftl::Size>(kRasterTileCount + 1u));
        (void)out.cursor.resize(static_cast<ftl::Size>(kRasterTileCount));
        (void)out.entries.resize(static_cast<ftl::Size>(kRasterMaxEntries));
        (void)out.covered.resize(static_cast<ftl::Size>(kRasterTileCount));
        return out;
    }();
    return work;
}

RasterStlWork& GetRasterStlWork() {
    static RasterStlWork work = []() {
        RasterStlWork out;
        out.tris.resize(kRasterTriangleCount);
        out.counts.resize(kRasterTileCount);
        out.offsets.resize(kRasterTileCount + 1u);
        out.cursor.resize(kRasterTileCount);
        out.entries.resize(kRasterMaxEntries);
        out.covered.resize(kRasterTileCount);
        return out;
    }();
    return work;
}

inline int RasterFloorInt(float value) noexcept {
    const int truncated = static_cast<int>(value);
    return value < static_cast<float>(truncated) ? truncated - 1 : truncated;
}

inline void SetupRasterTriangles(const float* verts, std::size_t count,
                                 RasterTri* out) noexcept {
    for (std::size_t i = 0; i < count; ++i) {
        const float* v = verts + i * 6u;
        RasterTri& tri = out[i];
        tri = RasterTri{};
        float x0 = v[0];
        float y0 = v[1];
        float x1 = v[2];
        float y1 = v[3];
        float x2 = v[4];
        float y2 = v[5];
        float cross = (x1 - x0) * (y2 - y0) - (y1 - y0) * (x2 - x0);
        if (cross == 0.0f) {
            tri.valid = 0u;
            continue;
        }
        if (cross < 0.0f) {
            const float tempX = x1;
            const float tempY = y1;
            x1 = x2;
            y1 = y2;
            x2 = tempX;
            y2 = tempY;
            cross = -cross;
        }
        tri.invArea = 1.0f / cross;
        tri.a0 = y0 - y1;
        tri.b0 = x1 - x0;
        tri.c0 = (y1 - y0) * x0 - (x1 - x0) * y0;
        tri.a1 = y1 - y2;
        tri.b1 = x2 - x1;
        tri.c1 = (y2 - y1) * x1 - (x2 - x1) * y1;
        tri.a2 = y2 - y0;
        tri.b2 = x0 - x2;
        tri.c2 = (y0 - y2) * x2 - (x0 - x2) * y2;
        float minFx = x0;
        if (x1 < minFx) minFx = x1;
        if (x2 < minFx) minFx = x2;
        float maxFx = x0;
        if (x1 > maxFx) maxFx = x1;
        if (x2 > maxFx) maxFx = x2;
        float minFy = y0;
        if (y1 < minFy) minFy = y1;
        if (y2 < minFy) minFy = y2;
        float maxFy = y0;
        if (y1 > maxFy) maxFy = y1;
        if (y2 > maxFy) maxFy = y2;
        int minX = RasterFloorInt(minFx);
        int maxX = RasterFloorInt(maxFx);
        int minY = RasterFloorInt(minFy);
        int maxY = RasterFloorInt(maxFy);
        if (minX < 0) minX = 0;
        if (minY < 0) minY = 0;
        if (maxX >= kRasterWidth) maxX = kRasterWidth - 1;
        if (maxY >= kRasterHeight) maxY = kRasterHeight - 1;
        if (minX > maxX || minY > maxY) {
            tri.valid = 0u;
            continue;
        }
        tri.valid = 1u;
        tri.minX = minX;
        tri.maxX = maxX;
        tri.minY = minY;
        tri.maxY = maxY;
        tri.tx0 = static_cast<std::uint32_t>(minX / kRasterTileSize);
        tri.tx1 = static_cast<std::uint32_t>(maxX / kRasterTileSize);
        tri.ty0 = static_cast<std::uint32_t>(minY / kRasterTileSize);
        tri.ty1 = static_cast<std::uint32_t>(maxY / kRasterTileSize);
    }
}

inline std::size_t BinRasterTriangles(const RasterTri* tris, std::size_t count,
                                      std::uint32_t* counts,
                                      std::uint32_t* offsets,
                                      std::uint32_t* cursor,
                                      std::uint32_t* entries) noexcept {
    for (std::size_t t = 0; t < kRasterTileCount; ++t) {
        counts[t] = 0u;
    }
    const std::uint32_t tilesX = static_cast<std::uint32_t>(kRasterTilesX);
    for (std::size_t i = 0; i < count; ++i) {
        const RasterTri& tri = tris[i];
        if (tri.valid == 0u) {
            continue;
        }
        for (std::uint32_t ty = tri.ty0; ty <= tri.ty1; ++ty) {
            for (std::uint32_t tx = tri.tx0; tx <= tri.tx1; ++tx) {
                ++counts[static_cast<std::size_t>(ty * tilesX + tx)];
            }
        }
    }
    offsets[0] = 0u;
    for (std::size_t t = 0; t < kRasterTileCount; ++t) {
        offsets[t + 1u] = offsets[t] + counts[t];
    }
    const std::uint32_t total = offsets[kRasterTileCount];
    for (std::size_t t = 0; t < kRasterTileCount; ++t) {
        cursor[t] = offsets[t];
    }
    for (std::size_t i = 0; i < count; ++i) {
        const RasterTri& tri = tris[i];
        if (tri.valid == 0u) {
            continue;
        }
        for (std::uint32_t ty = tri.ty0; ty <= tri.ty1; ++ty) {
            for (std::uint32_t tx = tri.tx0; tx <= tri.tx1; ++tx) {
                const std::size_t tile =
                    static_cast<std::size_t>(ty * tilesX + tx);
                entries[cursor[tile]++] = static_cast<std::uint32_t>(i);
            }
        }
    }
    return static_cast<std::size_t>(total);
}

void RasterizeTilesScalar(const RasterTri* tris, const std::uint32_t* entries,
                          const std::uint32_t* offsets,
                          std::uint32_t* covered) noexcept {
    for (int ty = 0; ty < kRasterTilesY; ++ty) {
        for (int tx = 0; tx < kRasterTilesX; ++tx) {
            const std::size_t tile =
                static_cast<std::size_t>(ty * kRasterTilesX + tx);
            const std::uint32_t begin = offsets[tile];
            const std::uint32_t end = offsets[tile + 1u];
            std::uint32_t count = 0;
            const int tileMinX = tx * kRasterTileSize;
            const int tileMaxX = tileMinX + kRasterTileSize - 1;
            const int tileMinY = ty * kRasterTileSize;
            const int tileMaxY = tileMinY + kRasterTileSize - 1;
            for (std::uint32_t e = begin; e < end; ++e) {
                const RasterTri& tri = tris[entries[e]];
                const int x0 = tri.minX > tileMinX ? tri.minX : tileMinX;
                const int x1 = tri.maxX < tileMaxX ? tri.maxX : tileMaxX;
                const int y0 = tri.minY > tileMinY ? tri.minY : tileMinY;
                const int y1 = tri.maxY < tileMaxY ? tri.maxY : tileMaxY;
                for (int y = y0; y <= y1; ++y) {
                    const float py = static_cast<float>(y) + 0.5f;
                    for (int x = x0; x <= x1; ++x) {
                        const float px = static_cast<float>(x) + 0.5f;
                        const float e0 = (tri.a0 * px + tri.b0 * py) + tri.c0;
                        const float e1 = (tri.a1 * px + tri.b1 * py) + tri.c1;
                        const float e2 = (tri.a2 * px + tri.b2 * py) + tri.c2;
                        if (e0 >= 0.0f && e1 >= 0.0f && e2 >= 0.0f) {
                            ++count;
                        }
                    }
                }
            }
            covered[tile] = count;
        }
    }
}

#if GFX_HAS_X86_SIMD
GFX_TARGET_AVX2
void RasterizeTilesAvx2(const RasterTri* __restrict tris,
                        const std::uint32_t* __restrict entries,
                        const std::uint32_t* __restrict offsets,
                        std::uint32_t* __restrict covered) noexcept {
    const __m256 zero = _mm256_setzero_ps();
    const __m256 laneOffsets =
        _mm256_setr_ps(0.5f, 1.5f, 2.5f, 3.5f, 4.5f, 5.5f, 6.5f, 7.5f);
    for (int ty = 0; ty < kRasterTilesY; ++ty) {
        for (int tx = 0; tx < kRasterTilesX; ++tx) {
            const std::size_t tile =
                static_cast<std::size_t>(ty * kRasterTilesX + tx);
            const std::uint32_t begin = offsets[tile];
            const std::uint32_t end = offsets[tile + 1u];
            std::uint32_t count = 0;
            const int tileMinX = tx * kRasterTileSize;
            const int tileMaxX = tileMinX + kRasterTileSize - 1;
            const int tileMinY = ty * kRasterTileSize;
            const int tileMaxY = tileMinY + kRasterTileSize - 1;
            for (std::uint32_t e = begin; e < end; ++e) {
                const RasterTri& tri = tris[entries[e]];
                const int x0 = tri.minX > tileMinX ? tri.minX : tileMinX;
                const int x1 = tri.maxX < tileMaxX ? tri.maxX : tileMaxX;
                const int y0 = tri.minY > tileMinY ? tri.minY : tileMinY;
                const int y1 = tri.maxY < tileMaxY ? tri.maxY : tileMaxY;
                const __m256 va0 = _mm256_set1_ps(tri.a0);
                const __m256 vb0 = _mm256_set1_ps(tri.b0);
                const __m256 vc0 = _mm256_set1_ps(tri.c0);
                const __m256 va1 = _mm256_set1_ps(tri.a1);
                const __m256 vb1 = _mm256_set1_ps(tri.b1);
                const __m256 vc1 = _mm256_set1_ps(tri.c1);
                const __m256 va2 = _mm256_set1_ps(tri.a2);
                const __m256 vb2 = _mm256_set1_ps(tri.b2);
                const __m256 vc2 = _mm256_set1_ps(tri.c2);
                const __m256 xLimit =
                    _mm256_set1_ps(static_cast<float>(x1) + 0.5f);
                for (int y = y0; y <= y1; ++y) {
                    const float pyScalar = static_cast<float>(y) + 0.5f;
                    const __m256 py = _mm256_set1_ps(pyScalar);
                    for (int x = x0; x <= x1; x += 8) {
                        __m256 px = _mm256_add_ps(
                            _mm256_set1_ps(static_cast<float>(x)),
                            laneOffsets);
                        __m256 e0 = _mm256_add_ps(
                            _mm256_add_ps(_mm256_mul_ps(va0, px),
                                          _mm256_mul_ps(vb0, py)),
                            vc0);
                        __m256 e1 = _mm256_add_ps(
                            _mm256_add_ps(_mm256_mul_ps(va1, px),
                                          _mm256_mul_ps(vb1, py)),
                            vc1);
                        __m256 e2 = _mm256_add_ps(
                            _mm256_add_ps(_mm256_mul_ps(va2, px),
                                          _mm256_mul_ps(vb2, py)),
                            vc2);
                        __m256 mask = _mm256_and_ps(
                            _mm256_and_ps(_mm256_cmp_ps(e0, zero, _CMP_GE_OQ),
                                          _mm256_cmp_ps(e1, zero, _CMP_GE_OQ)),
                            _mm256_cmp_ps(e2, zero, _CMP_GE_OQ));
                        mask = _mm256_and_ps(
                            mask, _mm256_cmp_ps(px, xLimit, _CMP_LE_OQ));
                        const unsigned bits = static_cast<unsigned>(
                            _mm256_movemask_ps(mask));
                        count += static_cast<std::uint32_t>(
                            __builtin_popcount(bits));
                    }
                }
            }
            covered[tile] = count;
        }
    }
    _mm256_zeroupper();
}
#endif

inline std::uint64_t ChecksumRaster(const RasterTri* tris,
                                    const std::uint32_t* counts,
                                    const std::uint32_t* covered,
                                    std::size_t totalEntries) noexcept {
    GfxAccum triAcc;
    for (std::size_t i = 0; i < kRasterTriangleCount; ++i) {
        const RasterTri& t = tris[i];
        const std::uint32_t base = static_cast<std::uint32_t>(i * 16u);
        triAcc.Add(base + 0u, t.valid);
        triAcc.AddFloat(base + 1u, t.a0);
        triAcc.AddFloat(base + 2u, t.b0);
        triAcc.AddFloat(base + 3u, t.c0);
        triAcc.AddFloat(base + 4u, t.a1);
        triAcc.AddFloat(base + 5u, t.b1);
        triAcc.AddFloat(base + 6u, t.c1);
        triAcc.AddFloat(base + 7u, t.a2);
        triAcc.AddFloat(base + 8u, t.b2);
        triAcc.AddFloat(base + 9u, t.c2);
        triAcc.AddFloat(base + 10u, t.invArea);
        triAcc.Add(base + 11u, static_cast<std::uint32_t>(t.minX));
        triAcc.Add(base + 12u, static_cast<std::uint32_t>(t.maxX));
        triAcc.Add(base + 13u, static_cast<std::uint32_t>(t.minY));
        triAcc.Add(base + 14u, static_cast<std::uint32_t>(t.maxY));
        triAcc.Add(base + 15u, t.valid);
    }
    GfxAccum binAcc;
    GfxAccum coverAcc;
    for (std::size_t tile = 0; tile < kRasterTileCount; ++tile) {
        const std::uint32_t tag = static_cast<std::uint32_t>(tile);
        binAcc.Add(tag, counts[tile]);
        coverAcc.Add(tag, covered[tile]);
    }
    const std::uint64_t entries64 = static_cast<std::uint64_t>(totalEntries);
    return MixHash(MixHash(triAcc.sum, binAcc.sum),
                   MixHash(coverAcc.sum, entries64));
}

void RunGfxRasterFtl(RunResult& result) {
    const RasterFtlCache& src = GetRasterFtlCache();
    RasterFtlWork& work = GetRasterFtlWork();
    SetupRasterTriangles(src.verts.data(), kRasterTriangleCount,
                         work.tris.data());
    const std::size_t totalEntries = BinRasterTriangles(
        work.tris.data(), kRasterTriangleCount, work.counts.data(),
        work.offsets.data(), work.cursor.data(), work.entries.data());
#if GFX_HAS_X86_SIMD
    if (HasAvx2()) {
        RasterizeTilesAvx2(work.tris.data(), work.entries.data(),
                           work.offsets.data(), work.covered.data());
    } else {
        RasterizeTilesScalar(work.tris.data(), work.entries.data(),
                             work.offsets.data(), work.covered.data());
    }
#else
    RasterizeTilesScalar(work.tris.data(), work.entries.data(),
                         work.offsets.data(), work.covered.data());
#endif
    result.checksum = ChecksumRaster(work.tris.data(), work.counts.data(),
                                     work.covered.data(), totalEntries);
    result.ops = static_cast<std::uint64_t>(kRasterTriangleCount);
}

void RunGfxRasterStl(RunResult& result) {
    const RasterStlCache& src = GetRasterStlCache();
    RasterStlWork& work = GetRasterStlWork();
    SetupRasterTriangles(src.verts.data(), kRasterTriangleCount,
                         work.tris.data());
    const std::size_t totalEntries = BinRasterTriangles(
        work.tris.data(), kRasterTriangleCount, work.counts.data(),
        work.offsets.data(), work.cursor.data(), work.entries.data());
    RasterizeTilesScalar(work.tris.data(), work.entries.data(),
                         work.offsets.data(), work.covered.data());
    result.checksum = ChecksumRaster(work.tris.data(), work.counts.data(),
                                     work.covered.data(), totalEntries);
    result.ops = static_cast<std::uint64_t>(kRasterTriangleCount);
}

// ---------------------------------------------------------------------------
// gfx_particle_depth_sort
// ---------------------------------------------------------------------------

constexpr std::size_t kParticleCount = 300000;
constexpr int kParticleFrames = 8;

struct ParticleInput {
    std::vector<float> px, py, pz;
    std::vector<float> vx, vy, vz;
    float dt = 0.0f;
    float gravityDt = 0.0f;
    float minBound = 0.0f;
    float maxBound = 0.0f;
};

const ParticleInput& GetParticleInput() {
    static const ParticleInput input = []() {
        ParticleInput in;
        in.px.resize(kParticleCount);
        in.py.resize(kParticleCount);
        in.pz.resize(kParticleCount);
        in.vx.resize(kParticleCount);
        in.vy.resize(kParticleCount);
        in.vz.resize(kParticleCount);
        Rng64 rng(0x5041525449434C53ULL);
        for (std::size_t i = 0; i < kParticleCount; ++i) {
            in.px[i] = RandRange(rng, -8.0f, 8.0f);
            in.py[i] = RandRange(rng, -8.0f, 8.0f);
            in.pz[i] = RandRange(rng, -8.0f, 8.0f);
            in.vx[i] = RandRange(rng, -10.0f, 10.0f);
            in.vy[i] = RandRange(rng, -10.0f, 10.0f);
            in.vz[i] = RandRange(rng, -10.0f, 10.0f);
        }
        in.dt = 0.03f;
        in.gravityDt = -9.80665f * in.dt;
        in.minBound = -9.0f;
        in.maxBound = 9.0f;
        return in;
    }();
    return input;
}

struct ParticleAos {
    float px, py, pz;
    float vx, vy, vz;
};

struct ParticleFtlCache {
    ftl::vector<float> px, py, pz;
    ftl::vector<float> vx, vy, vz;
    float dt = 0.0f;
    float gravityDt = 0.0f;
    float minBound = 0.0f;
    float maxBound = 0.0f;
};

struct ParticleFtlWork {
    ftl::vector<float> px, py, pz;
    ftl::vector<float> vx, vy, vz;
    ftl::vector<std::uint64_t> keys;
};

struct ParticleStlCache {
    std::vector<ParticleAos> particles;
    float dt = 0.0f;
    float gravityDt = 0.0f;
    float minBound = 0.0f;
    float maxBound = 0.0f;
};

struct ParticleStlWork {
    std::vector<ParticleAos> particles;
    std::vector<std::uint64_t> keys;
};

const ParticleFtlCache& GetParticleFtlCache() {
    static const ParticleFtlCache cache = []() {
        ParticleFtlCache out;
        const ParticleInput& in = GetParticleInput();
        FillFtlFloats(out.px, in.px);
        FillFtlFloats(out.py, in.py);
        FillFtlFloats(out.pz, in.pz);
        FillFtlFloats(out.vx, in.vx);
        FillFtlFloats(out.vy, in.vy);
        FillFtlFloats(out.vz, in.vz);
        out.dt = in.dt;
        out.gravityDt = in.gravityDt;
        out.minBound = in.minBound;
        out.maxBound = in.maxBound;
        return out;
    }();
    return cache;
}

ParticleFtlWork& GetParticleFtlWork() {
    static ParticleFtlWork work = []() {
        ParticleFtlWork out;
        ResizeFtlFloats(out.px, kParticleCount);
        ResizeFtlFloats(out.py, kParticleCount);
        ResizeFtlFloats(out.pz, kParticleCount);
        ResizeFtlFloats(out.vx, kParticleCount);
        ResizeFtlFloats(out.vy, kParticleCount);
        ResizeFtlFloats(out.vz, kParticleCount);
        ResizeFtlU64(out.keys, kParticleCount);
        return out;
    }();
    return work;
}

const ParticleStlCache& GetParticleStlCache() {
    static const ParticleStlCache cache = []() {
        ParticleStlCache out;
        const ParticleInput& in = GetParticleInput();
        out.particles.resize(kParticleCount);
        for (std::size_t i = 0; i < kParticleCount; ++i) {
            ParticleAos& p = out.particles[i];
            p.px = in.px[i];
            p.py = in.py[i];
            p.pz = in.pz[i];
            p.vx = in.vx[i];
            p.vy = in.vy[i];
            p.vz = in.vz[i];
        }
        out.dt = in.dt;
        out.gravityDt = in.gravityDt;
        out.minBound = in.minBound;
        out.maxBound = in.maxBound;
        return out;
    }();
    return cache;
}

ParticleStlWork& GetParticleStlWork() {
    static ParticleStlWork work = []() {
        ParticleStlWork out;
        out.particles.resize(kParticleCount);
        out.keys.resize(kParticleCount);
        return out;
    }();
    return work;
}

inline std::uint32_t FloatSortKey(float value) noexcept {
    const std::uint32_t bits = FloatBits(value);
    const std::uint32_t mask =
        (bits & 0x80000000u) != 0u ? 0xFFFFFFFFu : 0x80000000u;
    return bits ^ mask;
}

#if GFX_HAS_X86_SIMD
GFX_TARGET_AVX2
void RunParticleFtlAvx2(const ParticleFtlCache& src,
                        ParticleFtlWork& out) noexcept {
    const __m256 vdt = _mm256_set1_ps(src.dt);
    const __m256 vg = _mm256_set1_ps(src.gravityDt);
    const __m256 vmin = _mm256_set1_ps(src.minBound);
    const __m256 vmax = _mm256_set1_ps(src.maxBound);
    const __m256 signMask = _mm256_set1_ps(-0.0f);
    ftl::Size i = 0;
    for (; i + 8 <= static_cast<ftl::Size>(kParticleCount); i += 8) {
        __m256 px = _mm256_loadu_ps(src.px.data() + i);
        __m256 py = _mm256_loadu_ps(src.py.data() + i);
        __m256 pz = _mm256_loadu_ps(src.pz.data() + i);
        __m256 vx = _mm256_loadu_ps(src.vx.data() + i);
        __m256 vy = _mm256_loadu_ps(src.vy.data() + i);
        __m256 vz = _mm256_loadu_ps(src.vz.data() + i);
        for (int frame = 0; frame < kParticleFrames; ++frame) {
            vy = _mm256_add_ps(vy, vg);
            px = _mm256_add_ps(px, _mm256_mul_ps(vx, vdt));
            py = _mm256_add_ps(py, _mm256_mul_ps(vy, vdt));
            pz = _mm256_add_ps(pz, _mm256_mul_ps(vz, vdt));
            __m256 low = _mm256_cmp_ps(px, vmin, _CMP_LT_OQ);
            px = _mm256_blendv_ps(px, vmin, low);
            vx = _mm256_blendv_ps(vx, _mm256_xor_ps(vx, signMask), low);
            __m256 high = _mm256_cmp_ps(px, vmax, _CMP_GT_OQ);
            px = _mm256_blendv_ps(px, vmax, high);
            vx = _mm256_blendv_ps(vx, _mm256_xor_ps(vx, signMask), high);
            low = _mm256_cmp_ps(py, vmin, _CMP_LT_OQ);
            py = _mm256_blendv_ps(py, vmin, low);
            vy = _mm256_blendv_ps(vy, _mm256_xor_ps(vy, signMask), low);
            high = _mm256_cmp_ps(py, vmax, _CMP_GT_OQ);
            py = _mm256_blendv_ps(py, vmax, high);
            vy = _mm256_blendv_ps(vy, _mm256_xor_ps(vy, signMask), high);
            low = _mm256_cmp_ps(pz, vmin, _CMP_LT_OQ);
            pz = _mm256_blendv_ps(pz, vmin, low);
            vz = _mm256_blendv_ps(vz, _mm256_xor_ps(vz, signMask), low);
            high = _mm256_cmp_ps(pz, vmax, _CMP_GT_OQ);
            pz = _mm256_blendv_ps(pz, vmax, high);
            vz = _mm256_blendv_ps(vz, _mm256_xor_ps(vz, signMask), high);
        }
        _mm256_storeu_ps(out.px.data() + i, px);
        _mm256_storeu_ps(out.py.data() + i, py);
        _mm256_storeu_ps(out.pz.data() + i, pz);
        _mm256_storeu_ps(out.vx.data() + i, vx);
        _mm256_storeu_ps(out.vy.data() + i, vy);
        _mm256_storeu_ps(out.vz.data() + i, vz);
    }
    for (; i < static_cast<ftl::Size>(kParticleCount); ++i) {
        float px = src.px[i];
        float py = src.py[i];
        float pz = src.pz[i];
        float vx = src.vx[i];
        float vy = src.vy[i];
        float vz = src.vz[i];
        for (int frame = 0; frame < kParticleFrames; ++frame) {
            vy += src.gravityDt;
            px += vx * src.dt;
            py += vy * src.dt;
            pz += vz * src.dt;
            if (px < src.minBound) {
                px = src.minBound;
                vx = -vx;
            } else if (px > src.maxBound) {
                px = src.maxBound;
                vx = -vx;
            }
            if (py < src.minBound) {
                py = src.minBound;
                vy = -vy;
            } else if (py > src.maxBound) {
                py = src.maxBound;
                vy = -vy;
            }
            if (pz < src.minBound) {
                pz = src.minBound;
                vz = -vz;
            } else if (pz > src.maxBound) {
                pz = src.maxBound;
                vz = -vz;
            }
        }
        out.px[i] = px;
        out.py[i] = py;
        out.pz[i] = pz;
        out.vx[i] = vx;
        out.vy[i] = vy;
        out.vz[i] = vz;
    }
    _mm256_zeroupper();
}
#endif

void RunParticleFtlScalar(const ParticleFtlCache& src,
                          ParticleFtlWork& out) noexcept {
    for (ftl::Size i = 0; i < static_cast<ftl::Size>(kParticleCount); ++i) {
        float px = src.px[i];
        float py = src.py[i];
        float pz = src.pz[i];
        float vx = src.vx[i];
        float vy = src.vy[i];
        float vz = src.vz[i];
        for (int frame = 0; frame < kParticleFrames; ++frame) {
            vy += src.gravityDt;
            px += vx * src.dt;
            py += vy * src.dt;
            pz += vz * src.dt;
            if (px < src.minBound) {
                px = src.minBound;
                vx = -vx;
            } else if (px > src.maxBound) {
                px = src.maxBound;
                vx = -vx;
            }
            if (py < src.minBound) {
                py = src.minBound;
                vy = -vy;
            } else if (py > src.maxBound) {
                py = src.maxBound;
                vy = -vy;
            }
            if (pz < src.minBound) {
                pz = src.minBound;
                vz = -vz;
            } else if (pz > src.maxBound) {
                pz = src.maxBound;
                vz = -vz;
            }
        }
        out.px[i] = px;
        out.py[i] = py;
        out.pz[i] = pz;
        out.vx[i] = vx;
        out.vy[i] = vy;
        out.vz[i] = vz;
    }
}

void BuildParticleKeys(const float* depths, std::uint64_t* keys,
                       std::size_t count) noexcept {
    for (std::size_t i = 0; i < count; ++i) {
        const std::uint32_t key = FloatSortKey(depths[i]);
        keys[i] = (static_cast<std::uint64_t>(key) << 32u) |
                  static_cast<std::uint64_t>(i);
    }
}

void RunGfxParticleFtl(RunResult& result) {
    const ParticleFtlCache& src = GetParticleFtlCache();
    ParticleFtlWork& work = GetParticleFtlWork();
#if GFX_HAS_X86_SIMD
    if (HasAvx2()) {
        RunParticleFtlAvx2(src, work);
    } else {
        RunParticleFtlScalar(src, work);
    }
#else
    RunParticleFtlScalar(src, work);
#endif
    BuildParticleKeys(work.pz.data(), work.keys.data(), kParticleCount);
    ftl::Sort(work.keys.data(), work.keys.size());
    GfxAccum accum;
    const std::uint32_t stride = static_cast<std::uint32_t>(kParticleCount);
    AddFloatField(accum, work.px.data(), kParticleCount, 0u * stride);
    AddFloatField(accum, work.py.data(), kParticleCount, 1u * stride);
    AddFloatField(accum, work.pz.data(), kParticleCount, 2u * stride);
    AddFloatField(accum, work.vx.data(), kParticleCount, 3u * stride);
    AddFloatField(accum, work.vy.data(), kParticleCount, 4u * stride);
    AddFloatField(accum, work.vz.data(), kParticleCount, 5u * stride);
    const std::uint64_t sortedHash = HashWords64(work.keys.data(), kParticleCount);
    result.checksum = MixHash(sortedHash, accum.sum);
    result.ops = static_cast<std::uint64_t>(kParticleCount) *
                 static_cast<std::uint64_t>(kParticleFrames + 1);
}

void RunGfxParticleStl(RunResult& result) {
    const ParticleStlCache& src = GetParticleStlCache();
    ParticleStlWork& work = GetParticleStlWork();
    for (std::size_t i = 0; i < kParticleCount; ++i) {
        const ParticleAos& source = src.particles[i];
        float px = source.px;
        float py = source.py;
        float pz = source.pz;
        float vx = source.vx;
        float vy = source.vy;
        float vz = source.vz;
        for (int frame = 0; frame < kParticleFrames; ++frame) {
            vy += src.gravityDt;
            px += vx * src.dt;
            py += vy * src.dt;
            pz += vz * src.dt;
            if (px < src.minBound) {
                px = src.minBound;
                vx = -vx;
            } else if (px > src.maxBound) {
                px = src.maxBound;
                vx = -vx;
            }
            if (py < src.minBound) {
                py = src.minBound;
                vy = -vy;
            } else if (py > src.maxBound) {
                py = src.maxBound;
                vy = -vy;
            }
            if (pz < src.minBound) {
                pz = src.minBound;
                vz = -vz;
            } else if (pz > src.maxBound) {
                pz = src.maxBound;
                vz = -vz;
            }
        }
        ParticleAos& p = work.particles[i];
        p.px = px;
        p.py = py;
        p.pz = pz;
        p.vx = vx;
        p.vy = vy;
        p.vz = vz;
    }
    for (std::size_t i = 0; i < kParticleCount; ++i) {
        const std::uint32_t key = FloatSortKey(work.particles[i].pz);
        work.keys[i] = (static_cast<std::uint64_t>(key) << 32u) |
                       static_cast<std::uint64_t>(i);
    }
    std::sort(work.keys.begin(), work.keys.end());
    GfxAccum accum;
    const std::uint32_t stride = static_cast<std::uint32_t>(kParticleCount);
    for (std::size_t i = 0; i < kParticleCount; ++i) {
        const ParticleAos& p = work.particles[i];
        const std::uint32_t idx = static_cast<std::uint32_t>(i);
        accum.AddFloat(0u * stride + idx, p.px);
        accum.AddFloat(1u * stride + idx, p.py);
        accum.AddFloat(2u * stride + idx, p.pz);
        accum.AddFloat(3u * stride + idx, p.vx);
        accum.AddFloat(4u * stride + idx, p.vy);
        accum.AddFloat(5u * stride + idx, p.vz);
    }
    const std::uint64_t sortedHash = HashWords64(work.keys.data(), kParticleCount);
    result.checksum = MixHash(sortedHash, accum.sum);
    result.ops = static_cast<std::uint64_t>(kParticleCount) *
                 static_cast<std::uint64_t>(kParticleFrames + 1);
}

// ---------------------------------------------------------------------------
// gfx_ecs_archetype_churn
// ---------------------------------------------------------------------------

constexpr std::uint32_t kEcsInitialCount = 200000u;
constexpr std::uint32_t kEcsStepsCount = 4u;
constexpr std::uint32_t kEcsSpawnCount = 5000u;
constexpr std::uint32_t kEcsMigratePerStep = 20000u;
constexpr std::uint32_t kEcsDespawnStart = 180000u;
constexpr std::uint32_t kEcsTotalCount =
    kEcsInitialCount + kEcsStepsCount * kEcsSpawnCount;
constexpr std::uint32_t kEcsMaskPVH = 0x7u;
constexpr std::uint32_t kEcsMaskPVR = 0xBu;
constexpr std::uint32_t kEcsMaskPVHR = 0xFu;
constexpr std::uint32_t kEcsMaskDead = 0xFFFFFFFFu;
constexpr std::uint32_t kEcsHealthBit = 0x4u;
constexpr std::uint32_t kEcsRenderBit = 0x8u;
constexpr std::uint32_t kEcsActiveMasks[3] = {
    kEcsMaskPVH, kEcsMaskPVR, kEcsMaskPVHR};

struct EcsSharedInput {
    std::vector<std::int32_t> px, py, vx, vy, hp;
    std::vector<std::uint32_t> color, mask, target;
};

const EcsSharedInput& GetEcsSharedInput() {
    static const EcsSharedInput input = []() {
        EcsSharedInput in;
        in.px.resize(kEcsTotalCount);
        in.py.resize(kEcsTotalCount);
        in.vx.resize(kEcsTotalCount);
        in.vy.resize(kEcsTotalCount);
        in.hp.resize(kEcsTotalCount);
        in.color.resize(kEcsTotalCount);
        in.mask.resize(kEcsTotalCount);
        in.target.resize(kEcsTotalCount);
        Rng64 rng(0x4543534152434849ULL);
        for (std::uint32_t i = 0; i < kEcsTotalCount; ++i) {
            in.px[i] = static_cast<std::int32_t>(rng.range(0u, 20000u)) - 10000;
            in.py[i] = static_cast<std::int32_t>(rng.range(0u, 20000u)) - 10000;
            in.vx[i] = static_cast<std::int32_t>(rng.range(0u, 200u)) - 100;
            in.vy[i] = static_cast<std::int32_t>(rng.range(0u, 200u)) - 100;
            in.hp[i] = static_cast<std::int32_t>(rng.range(500u, 2000u));
            in.color[i] = static_cast<std::uint32_t>(rng.next());
            const std::uint64_t roll = rng.range(0u, 99u);
            std::uint32_t mask = kEcsMaskPVHR;
            if (roll < 70u) {
                mask = kEcsMaskPVHR;
            } else if (roll < 88u) {
                mask = kEcsMaskPVH;
            } else {
                mask = kEcsMaskPVR;
            }
            in.mask[i] = mask;
            if (mask == kEcsMaskPVH) {
                in.target[i] = kEcsMaskPVR;
            } else if (mask == kEcsMaskPVR) {
                in.target[i] = kEcsMaskPVH;
            } else {
                in.target[i] = ((i & 1u) != 0u) ? kEcsMaskPVH : kEcsMaskPVR;
            }
        }
        return in;
    }();
    return input;
}

inline void FillFtlU32(ftl::vector<std::uint32_t>& dst,
                       const std::vector<std::uint32_t>& src) noexcept {
    const ftl::Size count = static_cast<ftl::Size>(src.size());
    (void)dst.resize(count);
    (void)ftl::mem::Copy(dst.data(), src.data(),
                         count * static_cast<ftl::Size>(sizeof(std::uint32_t)));
}

struct EcsFtlInput {
    ftl::vector<std::int32_t> px, py, vx, vy, hp;
    ftl::vector<std::uint32_t> color, mask, target;
};

struct EcsStlInput {
    std::vector<std::int32_t> px, py, vx, vy, hp;
    std::vector<std::uint32_t> color, mask, target;
};

const EcsFtlInput& GetEcsFtlInput() {
    static const EcsFtlInput input = []() {
        EcsFtlInput out;
        const EcsSharedInput& in = GetEcsSharedInput();
        FillFtlInts(out.px, in.px);
        FillFtlInts(out.py, in.py);
        FillFtlInts(out.vx, in.vx);
        FillFtlInts(out.vy, in.vy);
        FillFtlInts(out.hp, in.hp);
        FillFtlU32(out.color, in.color);
        FillFtlU32(out.mask, in.mask);
        FillFtlU32(out.target, in.target);
        return out;
    }();
    return input;
}

const EcsStlInput& GetEcsStlInput() {
    static const EcsStlInput input = []() {
        EcsStlInput out;
        const EcsSharedInput& in = GetEcsSharedInput();
        out.px = in.px;
        out.py = in.py;
        out.vx = in.vx;
        out.vy = in.vy;
        out.hp = in.hp;
        out.color = in.color;
        out.mask = in.mask;
        out.target = in.target;
        return out;
    }();
    return input;
}

struct EcsEntityRec {
    std::uint32_t mask;
    std::uint32_t row;
};

struct EcsArchetypeFtl {
    ftl::vector<std::int32_t> px, py, vx, vy, hp;
    ftl::vector<std::uint32_t> color, entities;
    std::uint32_t count = 0u;

    void Clear() noexcept { count = 0u; }

    void Prepare(std::size_t capacity) {
        const ftl::Size n = static_cast<ftl::Size>(capacity);
        (void)px.resize(n);
        (void)py.resize(n);
        (void)vx.resize(n);
        (void)vy.resize(n);
        (void)hp.resize(n);
        (void)color.resize(n);
        (void)entities.resize(n);
        count = 0u;
    }
};

struct EcsArchetypeStl {
    std::vector<std::int32_t> px, py, vx, vy, hp;
    std::vector<std::uint32_t> color, entities;

    void Clear() noexcept {
        px.clear();
        py.clear();
        vx.clear();
        vy.clear();
        hp.clear();
        color.clear();
        entities.clear();
    }

    void Reserve(std::size_t count) {
        px.reserve(count);
        py.reserve(count);
        vx.reserve(count);
        vy.reserve(count);
        hp.reserve(count);
        color.reserve(count);
        entities.reserve(count);
    }
};

struct EcsWorldFtl {
    ftl::array<EcsArchetypeFtl, 16> archetypes;
    ftl::vector<EcsEntityRec> entities;
};

struct EcsWorldStl {
    std::array<EcsArchetypeStl, 16> archetypes;
    std::vector<EcsEntityRec> entities;
};

EcsWorldFtl& GetEcsWorldFtl() {
    static EcsWorldFtl world = []() {
        EcsWorldFtl out;
        for (std::size_t i = 0; i < 3; ++i) {
            out.archetypes[kEcsActiveMasks[i]].Prepare(kEcsTotalCount);
        }
        (void)out.entities.resize(static_cast<ftl::Size>(kEcsTotalCount));
        return out;
    }();
    return world;
}

EcsWorldStl& GetEcsWorldStl() {
    static EcsWorldStl world = []() {
        EcsWorldStl out;
        for (std::size_t i = 0; i < 3; ++i) {
            out.archetypes[kEcsActiveMasks[i]].Reserve(kEcsTotalCount);
        }
        out.entities.resize(kEcsTotalCount);
        return out;
    }();
    return world;
}

inline void ResetEcsFtl(EcsWorldFtl& world) noexcept {
    for (std::size_t i = 0; i < 3; ++i) {
        world.archetypes[kEcsActiveMasks[i]].Clear();
    }
}

inline void ResetEcsStl(EcsWorldStl& world) noexcept {
    for (std::size_t i = 0; i < 3; ++i) {
        world.archetypes[kEcsActiveMasks[i]].Clear();
    }
}

inline EcsArchetypeStl& FindEcsStl(EcsWorldStl& world,
                                   std::uint32_t mask) noexcept {
    return world.archetypes[mask];
}

void EcsSpawnFtl(EcsWorldFtl& world, const EcsFtlInput& in,
                 std::uint32_t id) {
    const std::uint32_t mask = in.mask[id];
    EcsArchetypeFtl& arch = world.archetypes[mask];
    const std::uint32_t row = arch.count;
    arch.px[row] = in.px[id];
    arch.py[row] = in.py[id];
    arch.vx[row] = in.vx[id];
    arch.vy[row] = in.vy[id];
    arch.hp[row] = in.hp[id];
    arch.color[row] = in.color[id];
    arch.entities[row] = id;
    arch.count = row + 1u;
    world.entities[id].mask = mask;
    world.entities[id].row = row;
}

void EcsSpawnStl(EcsWorldStl& world, const EcsStlInput& in,
                 std::uint32_t id) {
    const std::uint32_t mask = in.mask[id];
    EcsArchetypeStl& arch = FindEcsStl(world, mask);
    const std::uint32_t row = static_cast<std::uint32_t>(arch.px.size());
    arch.px.push_back(in.px[id]);
    arch.py.push_back(in.py[id]);
    arch.vx.push_back(in.vx[id]);
    arch.vy.push_back(in.vy[id]);
    if ((mask & kEcsHealthBit) != 0u) {
        arch.hp.push_back(in.hp[id]);
    }
    if ((mask & kEcsRenderBit) != 0u) {
        arch.color.push_back(in.color[id]);
    }
    arch.entities.push_back(id);
    world.entities[id].mask = mask;
    world.entities[id].row = row;
}

void EcsIterateFtlScalar(EcsWorldFtl& world) noexcept {
    for (std::size_t m = 0; m < 3; ++m) {
        const std::uint32_t mask = kEcsActiveMasks[m];
        EcsArchetypeFtl& arch = world.archetypes[mask];
        const ftl::Size count = static_cast<ftl::Size>(arch.count);
        std::int32_t* px = arch.px.data();
        std::int32_t* py = arch.py.data();
        const std::int32_t* vx = arch.vx.data();
        const std::int32_t* vy = arch.vy.data();
        for (ftl::Size i = 0; i < count; ++i) {
            px[i] += vx[i];
            py[i] += vy[i];
        }
        if ((mask & kEcsHealthBit) != 0u) {
            std::int32_t* hp = arch.hp.data();
            for (ftl::Size i = 0; i < count; ++i) {
                hp[i] -= 1;
            }
        }
        if ((mask & kEcsRenderBit) != 0u) {
            std::uint32_t* color = arch.color.data();
            for (ftl::Size i = 0; i < count; ++i) {
                color[i] = color[i] * 1664525u + 1013904223u;
            }
        }
    }
}

#if GFX_HAS_X86_SIMD
GFX_TARGET_AVX2
void EcsIterateFtlAvx2(EcsWorldFtl& world) noexcept {
    const __m256i mult = _mm256_set1_epi32(1664525);
    const __m256i add = _mm256_set1_epi32(1013904223);
    const __m256i one = _mm256_set1_epi32(1);
    for (std::size_t m = 0; m < 3; ++m) {
        const std::uint32_t mask = kEcsActiveMasks[m];
        EcsArchetypeFtl& arch = world.archetypes[mask];
        const ftl::Size count = static_cast<ftl::Size>(arch.count);
        std::int32_t* px = arch.px.data();
        std::int32_t* py = arch.py.data();
        const std::int32_t* vx = arch.vx.data();
        const std::int32_t* vy = arch.vy.data();
        ftl::Size i = 0;
        for (; i + 8 <= count; i += 8) {
            __m256i p = _mm256_loadu_si256(
                reinterpret_cast<const __m256i*>(px + i));
            const __m256i v = _mm256_loadu_si256(
                reinterpret_cast<const __m256i*>(vx + i));
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(px + i),
                                _mm256_add_epi32(p, v));
            p = _mm256_loadu_si256(reinterpret_cast<const __m256i*>(py + i));
            const __m256i vyv = _mm256_loadu_si256(
                reinterpret_cast<const __m256i*>(vy + i));
            _mm256_storeu_si256(reinterpret_cast<__m256i*>(py + i),
                                _mm256_add_epi32(p, vyv));
        }
        for (; i < count; ++i) {
            px[i] += vx[i];
            py[i] += vy[i];
        }
        if ((mask & kEcsHealthBit) != 0u) {
            std::int32_t* hp = arch.hp.data();
            i = 0;
            for (; i + 8 <= count; i += 8) {
                __m256i h = _mm256_loadu_si256(
                    reinterpret_cast<const __m256i*>(hp + i));
                _mm256_storeu_si256(reinterpret_cast<__m256i*>(hp + i),
                                    _mm256_sub_epi32(h, one));
            }
            for (; i < count; ++i) {
                hp[i] -= 1;
            }
        }
        if ((mask & kEcsRenderBit) != 0u) {
            std::uint32_t* color = arch.color.data();
            i = 0;
            for (; i + 8 <= count; i += 8) {
                __m256i c = _mm256_loadu_si256(
                    reinterpret_cast<const __m256i*>(color + i));
                c = _mm256_add_epi32(_mm256_mullo_epi32(c, mult), add);
                _mm256_storeu_si256(reinterpret_cast<__m256i*>(color + i), c);
            }
            for (; i < count; ++i) {
                color[i] = color[i] * 1664525u + 1013904223u;
            }
        }
    }
    _mm256_zeroupper();
}
#endif

void EcsIterateFtl(EcsWorldFtl& world) noexcept {
#if GFX_HAS_X86_SIMD
    if (HasAvx2()) {
        EcsIterateFtlAvx2(world);
    } else {
        EcsIterateFtlScalar(world);
    }
#else
    EcsIterateFtlScalar(world);
#endif
}

void EcsIterateStl(EcsWorldStl& world) {
    for (std::size_t m = 0; m < 3; ++m) {
        const std::uint32_t mask = kEcsActiveMasks[m];
        EcsArchetypeStl& arch = world.archetypes[mask];
        const std::size_t count = arch.px.size();
        for (std::size_t i = 0; i < count; ++i) {
            arch.px[i] += arch.vx[i];
            arch.py[i] += arch.vy[i];
        }
        if ((mask & kEcsHealthBit) != 0u) {
            for (std::size_t i = 0; i < count; ++i) {
                arch.hp[i] -= 1;
            }
        }
        if ((mask & kEcsRenderBit) != 0u) {
            for (std::size_t i = 0; i < count; ++i) {
                arch.color[i] = arch.color[i] * 1664525u + 1013904223u;
            }
        }
    }
}

void EcsMigrateFtl(EcsWorldFtl& world, std::uint32_t id,
                   std::uint32_t targetMask) {
    EcsEntityRec& rec = world.entities[id];
    const std::uint32_t sourceMask = rec.mask;
    if (sourceMask == targetMask || sourceMask == kEcsMaskDead) {
        return;
    }
    const std::uint32_t row = rec.row;
    EcsArchetypeFtl& src = world.archetypes[sourceMask];
    const std::int32_t posx = src.px[row];
    const std::int32_t posy = src.py[row];
    const std::int32_t velx = src.vx[row];
    const std::int32_t vely = src.vy[row];
    const std::int32_t health =
        ((sourceMask & kEcsHealthBit) != 0u)
            ? src.hp[row]
            : static_cast<std::int32_t>(1000u + (id % 500u));
    const std::uint32_t render =
        ((sourceMask & kEcsRenderBit) != 0u)
            ? src.color[row]
            : (0x9E3779B9u * (id + 1u));
    EcsArchetypeFtl& dst = world.archetypes[targetMask];
    const std::uint32_t newRow = dst.count;
    dst.px[newRow] = posx;
    dst.py[newRow] = posy;
    dst.vx[newRow] = velx;
    dst.vy[newRow] = vely;
    dst.hp[newRow] = health;
    dst.color[newRow] = render;
    dst.entities[newRow] = id;
    dst.count = newRow + 1u;
    const std::uint32_t last = src.count - 1u;
    if (row != last) {
        src.px[row] = src.px[last];
        src.py[row] = src.py[last];
        src.vx[row] = src.vx[last];
        src.vy[row] = src.vy[last];
        src.hp[row] = src.hp[last];
        src.color[row] = src.color[last];
        const std::uint32_t moved = src.entities[last];
        src.entities[row] = moved;
        world.entities[moved].row = row;
    }
    src.count = last;
    rec.mask = targetMask;
    rec.row = newRow;
}

void EcsMigrateStl(EcsWorldStl& world, std::uint32_t id,
                   std::uint32_t targetMask) {
    EcsEntityRec& rec = world.entities[id];
    const std::uint32_t sourceMask = rec.mask;
    if (sourceMask == targetMask || sourceMask == kEcsMaskDead) {
        return;
    }
    const std::uint32_t row = rec.row;
    EcsArchetypeStl& src = FindEcsStl(world, sourceMask);
    const std::int32_t posx = src.px[row];
    const std::int32_t posy = src.py[row];
    const std::int32_t velx = src.vx[row];
    const std::int32_t vely = src.vy[row];
    const std::int32_t health =
        ((sourceMask & kEcsHealthBit) != 0u)
            ? src.hp[row]
            : static_cast<std::int32_t>(1000u + (id % 500u));
    const std::uint32_t render =
        ((sourceMask & kEcsRenderBit) != 0u)
            ? src.color[row]
            : (0x9E3779B9u * (id + 1u));
    EcsArchetypeStl& dst = FindEcsStl(world, targetMask);
    const std::uint32_t newRow = static_cast<std::uint32_t>(dst.px.size());
    dst.px.push_back(posx);
    dst.py.push_back(posy);
    dst.vx.push_back(velx);
    dst.vy.push_back(vely);
    if ((targetMask & kEcsHealthBit) != 0u) {
        dst.hp.push_back(health);
    }
    if ((targetMask & kEcsRenderBit) != 0u) {
        dst.color.push_back(render);
    }
    dst.entities.push_back(id);
    const std::size_t last = src.px.size() - 1u;
    if (static_cast<std::size_t>(row) != last) {
        src.px[row] = src.px[last];
        src.py[row] = src.py[last];
        src.vx[row] = src.vx[last];
        src.vy[row] = src.vy[last];
        if ((sourceMask & kEcsHealthBit) != 0u) {
            src.hp[row] = src.hp[last];
        }
        if ((sourceMask & kEcsRenderBit) != 0u) {
            src.color[row] = src.color[last];
        }
        const std::uint32_t moved = src.entities[last];
        src.entities[row] = moved;
        world.entities[moved].row = row;
    }
    src.px.pop_back();
    src.py.pop_back();
    src.vx.pop_back();
    src.vy.pop_back();
    if ((sourceMask & kEcsHealthBit) != 0u) {
        src.hp.pop_back();
    }
    if ((sourceMask & kEcsRenderBit) != 0u) {
        src.color.pop_back();
    }
    src.entities.pop_back();
    rec.mask = targetMask;
    rec.row = newRow;
}

void EcsDespawnFtl(EcsWorldFtl& world, std::uint32_t id) {
    EcsEntityRec& rec = world.entities[id];
    if (rec.mask == kEcsMaskDead) {
        return;
    }
    const std::uint32_t mask = rec.mask;
    const std::uint32_t row = rec.row;
    EcsArchetypeFtl& arch = world.archetypes[mask];
    const std::uint32_t last = arch.count - 1u;
    if (row != last) {
        arch.px[row] = arch.px[last];
        arch.py[row] = arch.py[last];
        arch.vx[row] = arch.vx[last];
        arch.vy[row] = arch.vy[last];
        arch.hp[row] = arch.hp[last];
        arch.color[row] = arch.color[last];
        const std::uint32_t moved = arch.entities[last];
        arch.entities[row] = moved;
        world.entities[moved].row = row;
    }
    arch.count = last;
    rec.mask = kEcsMaskDead;
    rec.row = 0u;
}

void EcsDespawnStl(EcsWorldStl& world, std::uint32_t id) {
    EcsEntityRec& rec = world.entities[id];
    if (rec.mask == kEcsMaskDead) {
        return;
    }
    const std::uint32_t mask = rec.mask;
    const std::uint32_t row = rec.row;
    EcsArchetypeStl& arch = FindEcsStl(world, mask);
    const std::size_t last = arch.px.size() - 1u;
    if (static_cast<std::size_t>(row) != last) {
        arch.px[row] = arch.px[last];
        arch.py[row] = arch.py[last];
        arch.vx[row] = arch.vx[last];
        arch.vy[row] = arch.vy[last];
        if ((mask & kEcsHealthBit) != 0u) {
            arch.hp[row] = arch.hp[last];
        }
        if ((mask & kEcsRenderBit) != 0u) {
            arch.color[row] = arch.color[last];
        }
        const std::uint32_t moved = arch.entities[last];
        arch.entities[row] = moved;
        world.entities[moved].row = row;
    }
    arch.px.pop_back();
    arch.py.pop_back();
    arch.vx.pop_back();
    arch.vy.pop_back();
    if ((mask & kEcsHealthBit) != 0u) {
        arch.hp.pop_back();
    }
    if ((mask & kEcsRenderBit) != 0u) {
        arch.color.pop_back();
    }
    arch.entities.pop_back();
    rec.mask = kEcsMaskDead;
    rec.row = 0u;
}

std::uint64_t ChecksumEcsFtl(const EcsWorldFtl& world) noexcept {
    GfxAccum accum;
    const std::uint32_t stride = kEcsTotalCount;
    std::uint64_t alive = 0;
    for (std::size_t m = 0; m < 3; ++m) {
        const std::uint32_t mask = kEcsActiveMasks[m];
        const EcsArchetypeFtl& arch = world.archetypes[mask];
        const ftl::Size count = static_cast<ftl::Size>(arch.count);
        for (ftl::Size i = 0; i < count; ++i) {
            const std::uint32_t eid = arch.entities[i];
            accum.Add(0u * stride + eid, static_cast<std::uint32_t>(arch.px[i]));
            accum.Add(1u * stride + eid, static_cast<std::uint32_t>(arch.py[i]));
            accum.Add(2u * stride + eid, static_cast<std::uint32_t>(arch.vx[i]));
            accum.Add(3u * stride + eid, static_cast<std::uint32_t>(arch.vy[i]));
            if ((mask & kEcsHealthBit) != 0u) {
                accum.Add(4u * stride + eid,
                          static_cast<std::uint32_t>(arch.hp[i]));
            }
            if ((mask & kEcsRenderBit) != 0u) {
                accum.Add(5u * stride + eid, arch.color[i]);
            }
            accum.Add(6u * stride + eid, mask);
            ++alive;
        }
    }
    return MixHash(accum.sum, alive);
}

std::uint64_t ChecksumEcsStl(const EcsWorldStl& world) {
    GfxAccum accum;
    const std::uint32_t stride = kEcsTotalCount;
    std::uint64_t alive = 0;
    for (std::size_t m = 0; m < 3; ++m) {
        const std::uint32_t mask = kEcsActiveMasks[m];
        const EcsArchetypeStl& arch = world.archetypes[mask];
        const std::size_t count = arch.px.size();
        for (std::size_t i = 0; i < count; ++i) {
            const std::uint32_t eid = arch.entities[i];
            accum.Add(0u * stride + eid, static_cast<std::uint32_t>(arch.px[i]));
            accum.Add(1u * stride + eid, static_cast<std::uint32_t>(arch.py[i]));
            accum.Add(2u * stride + eid, static_cast<std::uint32_t>(arch.vx[i]));
            accum.Add(3u * stride + eid, static_cast<std::uint32_t>(arch.vy[i]));
            if ((mask & kEcsHealthBit) != 0u) {
                accum.Add(4u * stride + eid,
                          static_cast<std::uint32_t>(arch.hp[i]));
            }
            if ((mask & kEcsRenderBit) != 0u) {
                accum.Add(5u * stride + eid, arch.color[i]);
            }
            accum.Add(6u * stride + eid, mask);
            ++alive;
        }
    }
    return MixHash(accum.sum, alive);
}

void RunGfxEcsFtl(RunResult& result) {
    const EcsFtlInput& in = GetEcsFtlInput();
    EcsWorldFtl& world = GetEcsWorldFtl();
    ResetEcsFtl(world);
    for (std::uint32_t id = 0; id < kEcsInitialCount; ++id) {
        EcsSpawnFtl(world, in, id);
    }
    for (std::uint32_t step = 0; step < kEcsStepsCount; ++step) {
        EcsIterateFtl(world);
        const std::uint32_t migrateStart = step * kEcsMigratePerStep;
        for (std::uint32_t j = 0; j < kEcsMigratePerStep; ++j) {
            const std::uint32_t id = migrateStart + j;
            EcsMigrateFtl(world, id, in.target[id]);
        }
        const std::uint32_t despawnStart = kEcsDespawnStart + step * kEcsSpawnCount;
        for (std::uint32_t j = 0; j < kEcsSpawnCount; ++j) {
            EcsDespawnFtl(world, despawnStart + j);
        }
        const std::uint32_t spawnStart = kEcsInitialCount + step * kEcsSpawnCount;
        for (std::uint32_t j = 0; j < kEcsSpawnCount; ++j) {
            EcsSpawnFtl(world, in, spawnStart + j);
        }
    }
    result.checksum = ChecksumEcsFtl(world);
    result.ops = static_cast<std::uint64_t>(kEcsInitialCount) +
                 static_cast<std::uint64_t>(kEcsStepsCount) *
                     (static_cast<std::uint64_t>(kEcsInitialCount) +
                      static_cast<std::uint64_t>(kEcsMigratePerStep) +
                      static_cast<std::uint64_t>(kEcsSpawnCount) * 2u);
}

void RunGfxEcsStl(RunResult& result) {
    const EcsStlInput& in = GetEcsStlInput();
    EcsWorldStl& world = GetEcsWorldStl();
    ResetEcsStl(world);
    for (std::uint32_t id = 0; id < kEcsInitialCount; ++id) {
        EcsSpawnStl(world, in, id);
    }
    for (std::uint32_t step = 0; step < kEcsStepsCount; ++step) {
        EcsIterateStl(world);
        const std::uint32_t migrateStart = step * kEcsMigratePerStep;
        for (std::uint32_t j = 0; j < kEcsMigratePerStep; ++j) {
            const std::uint32_t id = migrateStart + j;
            EcsMigrateStl(world, id, in.target[id]);
        }
        const std::uint32_t despawnStart = kEcsDespawnStart + step * kEcsSpawnCount;
        for (std::uint32_t j = 0; j < kEcsSpawnCount; ++j) {
            EcsDespawnStl(world, despawnStart + j);
        }
        const std::uint32_t spawnStart = kEcsInitialCount + step * kEcsSpawnCount;
        for (std::uint32_t j = 0; j < kEcsSpawnCount; ++j) {
            EcsSpawnStl(world, in, spawnStart + j);
        }
    }
    result.checksum = ChecksumEcsStl(world);
    result.ops = static_cast<std::uint64_t>(kEcsInitialCount) +
                 static_cast<std::uint64_t>(kEcsStepsCount) *
                     (static_cast<std::uint64_t>(kEcsInitialCount) +
                      static_cast<std::uint64_t>(kEcsMigratePerStep) +
                      static_cast<std::uint64_t>(kEcsSpawnCount) * 2u);
}

} // namespace

void RegisterGfxCases(std::vector<BenchCase>& cases) {
    cases.push_back(BenchCase{"gfx", "gfx_transform_soa_1m", "transform",
                              RunGfxTransformFtl, RunGfxTransformStl});
    cases.push_back(BenchCase{"gfx", "gfx_vertex_skinning", "vertex",
                              RunGfxSkinningFtl, RunGfxSkinningStl});
    cases.push_back(BenchCase{"gfx", "gfx_bvh_frustum_cull", "aabb",
                              RunGfxBvhFtl, RunGfxBvhStl});
    cases.push_back(BenchCase{"gfx", "gfx_software_tile_raster", "triangle",
                              RunGfxRasterFtl, RunGfxRasterStl});
    cases.push_back(BenchCase{"gfx", "gfx_particle_depth_sort", "particle",
                              RunGfxParticleFtl, RunGfxParticleStl});
    cases.push_back(BenchCase{"gfx", "gfx_ecs_archetype_churn", "entity-op",
                              RunGfxEcsFtl, RunGfxEcsStl});
}

} // namespace ftlbench

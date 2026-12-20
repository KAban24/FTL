#pragma once

// FTL math SIMD dispatch: explicit scalar/AVX2 namespaces and runtime dispatch.
// FTL math SIMD: явные пространства имён scalar/AVX2 и runtime-выбор.
//
// Architecture / архитектура:
//   - ftl::ma::scalar  - portable scalar/no-SIMD batch implementations.
//   - ftl::ma::avx2    - 256-bit AVX2 batch implementations (scalar fallback
//                        wrappers when AVX2 compilation is disabled/unavailable).
//   - ftl::ma::Simd::Scalar / Simd::Avx2 are aliases of scalar / avx2.
//   - ftl::ma::Simd::* runtime functions select AVX2 when compiled and the
//     CPU/OS supports it; partial blocks and tails always use scalar.
//   - No AVX-512 is used. / AVX-512 не используется.
//
// Selector macros / селекторы сборки (numeric 0/1, default 0):
//   FTL_MA_DISABLE_AVX2 - disable AVX2 compile path and use scalar fallback.
//   FTL_MA_FORCE_SCALAR - force scalar dispatch and disable AVX2 compile path.
//   FTL_MA_FORCE_AVX2   - force-enable the AVX2 compile path on supported
//                         hosted x86 GCC/Clang; runtime dispatch still checks
//                         CPU/OS support and safely falls back to scalar when
//                         AVX2 is unavailable. Direct ftl::ma::avx2::* calls
//                         execute AVX2 instructions and require an AVX2 CPU/OS.
//                         On non-x86/freestanding the compile path stays off and
//                         ftl::ma::avx2 is a scalar fallback.
//   FTL_MA_FORCE_SCALAR and FTL_MA_FORCE_AVX2 are mutually exclusive;
//   FTL_MA_FORCE_AVX2 conflicts with FTL_MA_DISABLE_AVX2 (compile error).

#include "../types.hpp"

#ifndef FTL_MA_FORCE_SCALAR
#  define FTL_MA_FORCE_SCALAR 0
#endif
#ifndef FTL_MA_FORCE_AVX2
#  define FTL_MA_FORCE_AVX2 0
#endif

#if FTL_MA_FORCE_SCALAR && FTL_MA_FORCE_AVX2
#  error "FTL_MA_FORCE_SCALAR and FTL_MA_FORCE_AVX2 are mutually exclusive"
#endif
#if FTL_MA_FORCE_AVX2 && defined(FTL_MA_DISABLE_AVX2)
#  error "FTL_MA_FORCE_AVX2 conflicts with FTL_MA_DISABLE_AVX2"
#endif

#if FTL_MA_FORCE_SCALAR
// Force scalar everywhere, including legacy headers that test the disable macro.
#  if !defined(FTL_MA_DISABLE_AVX2)
#    define FTL_MA_DISABLE_AVX2 1
#  endif
#  if defined(FTL_MA_GEO_HAS_AVX2)
#    undef FTL_MA_GEO_HAS_AVX2
#  endif
#endif

#if (FTL_MA_FORCE_SCALAR == 0) && !defined(FTL_MA_DISABLE_AVX2) && \
    !defined(FTL_MEM_DISABLE_AVX2) && !defined(FTL_ALLOC_FREESTANDING) && \
    (!defined(__STDC_HOSTED__) || __STDC_HOSTED__ != 0) && \
    (defined(__x86_64__) || defined(__i386__)) && \
    (defined(__GNUC__) || defined(__clang__))
#  include <cpuid.h>
#  include <immintrin.h>
#  define FTL_MA_AVX2_COMPILED 1
#  define FTL_MA_AVX2_TARGET __attribute__((target("avx2")))
#else
#  define FTL_MA_AVX2_COMPILED 0
#endif

#include "core.hpp"

// Forward declarations binding the explicit scalar/avx2 namespaces to the
// geometry batch kernels without coupling core to geometry definitions.
// Предварительные объявления batch-ядер геометрии для явных namespace.
namespace ftl::ma::geo {

struct alignas(32) AabbBatch;
struct alignas(32) RayAabbResultBatch;
struct alignas(32) TriangleBatch;
struct alignas(32) RayTriangleResultBatch;

namespace Simd {

namespace Scalar {
void RayAabb8(const core::RayBatch& rays, const geo::AabbBatch& boxes,
              geo::RayAabbResultBatch& out) noexcept;
void RayTriangle8(const core::RayBatch& rays, const geo::TriangleBatch& triangles,
                  bool cullBackface, geo::RayTriangleResultBatch& out) noexcept;
} // namespace Scalar

namespace Avx2 {
void RayAabb8(const core::RayBatch& rays, const geo::AabbBatch& boxes,
              geo::RayAabbResultBatch& out) noexcept;
void RayTriangle8(const core::RayBatch& rays, const geo::TriangleBatch& triangles,
                  bool cullBackface, geo::RayTriangleResultBatch& out) noexcept;
} // namespace Avx2

} // namespace Simd

} // namespace ftl::ma::geo

namespace ftl::ma {

namespace Simd {

namespace detail {

#if FTL_MA_AVX2_COMPILED

inline Uint64 ReadXcr0() noexcept {
    Uint32 low = 0;
    Uint32 high = 0;
    __asm__ __volatile__("xgetbv" : "=a"(low), "=d"(high) : "c"(0));
    return (static_cast<Uint64>(high) << 32u) | static_cast<Uint64>(low);
}

inline bool DetectAvx2() noexcept {
    if (__get_cpuid_max(0, nullptr) < 7u) {
        return false;
    }
    unsigned int eax = 0;
    unsigned int ebx = 0;
    unsigned int ecx = 0;
    unsigned int edx = 0;
    if (__get_cpuid(1, &eax, &ebx, &ecx, &edx) == 0) {
        return false;
    }
    const bool osxsave = (ecx & (1u << 27u)) != 0u;
    const bool avx = (ecx & (1u << 28u)) != 0u;
    if (!osxsave || !avx) {
        return false;
    }
    if ((ReadXcr0() & 0x6u) != 0x6u) {
        return false;
    }
    __cpuid_count(7, 0, eax, ebx, ecx, edx);
    return (ebx & (1u << 5u)) != 0u;
}

inline int gAvx2State = -1;

inline bool CpuHasAvx2() noexcept {
    int state = __atomic_load_n(&gAvx2State, __ATOMIC_RELAXED);
    if (state < 0) {
        state = DetectAvx2() ? 1 : 0;
        __atomic_store_n(&gAvx2State, state, __ATOMIC_RELAXED);
    }
    return state != 0;
}

#else

inline bool CpuHasAvx2() noexcept {
    return false;
}

#endif

} // namespace detail

} // namespace Simd

namespace scalar {

inline void Dot8(const core::Vec3Batch& a, const core::Vec3Batch& b, float* out) noexcept {
    for (int lane = 0; lane < 8; ++lane) {
        const core::Vec3 av{a.x[lane], a.y[lane], a.z[lane]};
        const core::Vec3 bv{b.x[lane], b.y[lane], b.z[lane]};
        out[lane] = core::Dot(av, bv);
    }
}

inline void Cross8(const core::Vec3Batch& a, const core::Vec3Batch& b,
                   core::Vec3Batch& out) noexcept {
    for (int lane = 0; lane < 8; ++lane) {
        const core::Vec3 av{a.x[lane], a.y[lane], a.z[lane]};
        const core::Vec3 bv{b.x[lane], b.y[lane], b.z[lane]};
        out.x[lane] = av.y * bv.z - av.z * bv.y;
        out.y[lane] = av.z * bv.x - av.x * bv.z;
        out.z[lane] = av.x * bv.y - av.y * bv.x;
    }
}

inline void Normalize8(const core::Vec3Batch& in, core::Vec3Batch& out) noexcept {
    for (int lane = 0; lane < 8; ++lane) {
        core::Vec3 value{in.x[lane], in.y[lane], in.z[lane]};
        core::NormalizeSafe(value);
        out.x[lane] = value.x;
        out.y[lane] = value.y;
        out.z[lane] = value.z;
    }
}

inline void TransformPoints8(const core::Mat4Batch& matrices, const core::Vec3Batch& points,
                             core::Vec3Batch& out) noexcept {
    for (int lane = 0; lane < 8; ++lane) {
        const core::Mat4 matrix = matrices.Get(static_cast<Size>(lane));
        const core::Vec3 point{points.x[lane], points.y[lane], points.z[lane]};
        const core::Vec3 transformed = core::TransformPoint(matrix, point);
        out.x[lane] = transformed.x;
        out.y[lane] = transformed.y;
        out.z[lane] = transformed.z;
    }
}

inline void TransformPointsBroadcast8(const core::Mat4& matrix, const core::Vec3Batch& points,
                                      core::Vec3Batch& out) noexcept {
    for (int lane = 0; lane < 8; ++lane) {
        const core::Vec3 point{points.x[lane], points.y[lane], points.z[lane]};
        const core::Vec3 transformed = core::TransformPoint(matrix, point);
        out.x[lane] = transformed.x;
        out.y[lane] = transformed.y;
        out.z[lane] = transformed.z;
    }
}

inline void Mat4Multiply8(const core::Mat4Batch& a, const core::Mat4Batch& b,
                          core::Mat4Batch& out) noexcept {
    for (int lane = 0; lane < 8; ++lane) {
        const core::Mat4 result = a.Get(static_cast<Size>(lane)) * b.Get(static_cast<Size>(lane));
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                out.m[col * 4 + row][lane] = result(row, col);
            }
        }
    }
}

inline bool Available() noexcept {
    return true;
}

inline void RayAabb8(const core::RayBatch& rays, const geo::AabbBatch& boxes,
                     geo::RayAabbResultBatch& out) noexcept {
    ::ftl::ma::geo::Simd::Scalar::RayAabb8(rays, boxes, out);
}

inline void RayTriangle8(const core::RayBatch& rays, const geo::TriangleBatch& triangles,
                         bool cullBackface, geo::RayTriangleResultBatch& out) noexcept {
    ::ftl::ma::geo::Simd::Scalar::RayTriangle8(rays, triangles, cullBackface, out);
}

} // namespace scalar

namespace avx2 {

#if FTL_MA_AVX2_COMPILED

inline bool Available() noexcept {
    return ::ftl::ma::Simd::detail::CpuHasAvx2();
}

FTL_MA_AVX2_TARGET
inline void Dot8(const core::Vec3Batch& a, const core::Vec3Batch& b, float* out) noexcept {
    const __m256 ax = _mm256_loadu_ps(a.x);
    const __m256 ay = _mm256_loadu_ps(a.y);
    const __m256 az = _mm256_loadu_ps(a.z);
    const __m256 bx = _mm256_loadu_ps(b.x);
    const __m256 by = _mm256_loadu_ps(b.y);
    const __m256 bz = _mm256_loadu_ps(b.z);
    __m256 p = _mm256_add_ps(_mm256_mul_ps(ax, bx), _mm256_mul_ps(ay, by));
    p = _mm256_add_ps(p, _mm256_mul_ps(az, bz));
    _mm256_storeu_ps(out, p);
    _mm256_zeroupper();
}

FTL_MA_AVX2_TARGET
inline void Cross8(const core::Vec3Batch& a, const core::Vec3Batch& b,
                   core::Vec3Batch& out) noexcept {
    const __m256 ax = _mm256_loadu_ps(a.x);
    const __m256 ay = _mm256_loadu_ps(a.y);
    const __m256 az = _mm256_loadu_ps(a.z);
    const __m256 bx = _mm256_loadu_ps(b.x);
    const __m256 by = _mm256_loadu_ps(b.y);
    const __m256 bz = _mm256_loadu_ps(b.z);
    const __m256 cx = _mm256_sub_ps(_mm256_mul_ps(ay, bz), _mm256_mul_ps(az, by));
    const __m256 cy = _mm256_sub_ps(_mm256_mul_ps(az, bx), _mm256_mul_ps(ax, bz));
    const __m256 cz = _mm256_sub_ps(_mm256_mul_ps(ax, by), _mm256_mul_ps(ay, bx));
    _mm256_storeu_ps(out.x, cx);
    _mm256_storeu_ps(out.y, cy);
    _mm256_storeu_ps(out.z, cz);
    _mm256_zeroupper();
}

FTL_MA_AVX2_TARGET
inline void Normalize8(const core::Vec3Batch& in, core::Vec3Batch& out) noexcept {
    const __m256 x = _mm256_loadu_ps(in.x);
    const __m256 y = _mm256_loadu_ps(in.y);
    const __m256 z = _mm256_loadu_ps(in.z);
    const __m256 zero = _mm256_setzero_ps();
    const __m256 one = _mm256_set1_ps(1.0f);
    const __m256 maxFinite = _mm256_set1_ps(3.402823466e38f);
    const __m256 signMask = _mm256_set1_ps(-0.0f);
    const __m256 absX = _mm256_andnot_ps(signMask, x);
    const __m256 absY = _mm256_andnot_ps(signMask, y);
    const __m256 absZ = _mm256_andnot_ps(signMask, z);
    __m256 rawLenSq = _mm256_add_ps(_mm256_mul_ps(x, x), _mm256_mul_ps(y, y));
    rawLenSq = _mm256_add_ps(rawLenSq, _mm256_mul_ps(z, z));
    __m256 valid = _mm256_cmp_ps(absX, maxFinite, _CMP_LE_OQ);
    valid = _mm256_and_ps(valid, _mm256_cmp_ps(absY, maxFinite, _CMP_LE_OQ));
    valid = _mm256_and_ps(valid, _mm256_cmp_ps(absZ, maxFinite, _CMP_LE_OQ));
    const __m256 lenPositive =
        _mm256_cmp_ps(rawLenSq, _mm256_set1_ps(core::kNormalizeEpsilon), _CMP_GT_OQ);
    valid = _mm256_and_ps(valid, lenPositive);
    const __m256 maxAbs = _mm256_max_ps(_mm256_max_ps(absX, absY), absZ);
    const __m256 maxUsable = _mm256_and_ps(_mm256_cmp_ps(maxAbs, zero, _CMP_GT_OQ),
                                           _mm256_cmp_ps(maxAbs, maxFinite, _CMP_LE_OQ));
    const __m256 safeMax = _mm256_blendv_ps(one, maxAbs, maxUsable);
    const __m256 sx = _mm256_div_ps(x, safeMax);
    const __m256 sy = _mm256_div_ps(y, safeMax);
    const __m256 sz = _mm256_div_ps(z, safeMax);
    __m256 scaledLenSq = _mm256_add_ps(_mm256_mul_ps(sx, sx), _mm256_mul_ps(sy, sy));
    scaledLenSq = _mm256_add_ps(scaledLenSq, _mm256_mul_ps(sz, sz));
    const __m256 safeScaledLenSq = _mm256_blendv_ps(one, scaledLenSq, valid);
    const __m256 scaledInvLen =
        _mm256_div_ps(one, _mm256_sqrt_ps(safeScaledLenSq));
    const __m256 scaledX = _mm256_mul_ps(sx, scaledInvLen);
    const __m256 scaledY = _mm256_mul_ps(sy, scaledInvLen);
    const __m256 scaledZ = _mm256_mul_ps(sz, scaledInvLen);
    const __m256 rawFinite = _mm256_cmp_ps(rawLenSq, maxFinite, _CMP_LE_OQ);
    const __m256 safeRawLenSq = _mm256_blendv_ps(one, rawLenSq, valid);
    const __m256 rawInvLen = _mm256_div_ps(one, _mm256_sqrt_ps(safeRawLenSq));
    const __m256 rawX = _mm256_mul_ps(x, rawInvLen);
    const __m256 rawY = _mm256_mul_ps(y, rawInvLen);
    const __m256 rawZ = _mm256_mul_ps(z, rawInvLen);
    const __m256 outX =
        _mm256_and_ps(_mm256_blendv_ps(scaledX, rawX, rawFinite), valid);
    const __m256 outY =
        _mm256_and_ps(_mm256_blendv_ps(scaledY, rawY, rawFinite), valid);
    const __m256 outZ =
        _mm256_and_ps(_mm256_blendv_ps(scaledZ, rawZ, rawFinite), valid);
    _mm256_storeu_ps(out.x, outX);
    _mm256_storeu_ps(out.y, outY);
    _mm256_storeu_ps(out.z, outZ);
    if constexpr (::ftl::ma::detail::kDiagEnabled) {
        if (_mm256_movemask_ps(valid) != 0xff) {
            FTL_MA_WARN_AT("FTL-MA-01",
                           "Simd::Avx2::Normalize8 zeroed a zero/tiny/non-finite lane",
                           "Simd::Avx2::Normalize8 обнулил нулевую/малую/не-конечную полосу");
        }
    }
    _mm256_zeroupper();
}

FTL_MA_AVX2_TARGET
inline void TransformPoints8(const core::Mat4Batch& matrices, const core::Vec3Batch& points,
                             core::Vec3Batch& out) noexcept {
    const __m256 px = _mm256_loadu_ps(points.x);
    const __m256 py = _mm256_loadu_ps(points.y);
    const __m256 pz = _mm256_loadu_ps(points.z);
    __m256 ox = _mm256_add_ps(_mm256_mul_ps(_mm256_loadu_ps(matrices.m[0]), px),
                              _mm256_mul_ps(_mm256_loadu_ps(matrices.m[4]), py));
    ox = _mm256_add_ps(ox, _mm256_mul_ps(_mm256_loadu_ps(matrices.m[8]), pz));
    ox = _mm256_add_ps(ox, _mm256_loadu_ps(matrices.m[12]));
    __m256 oy = _mm256_add_ps(_mm256_mul_ps(_mm256_loadu_ps(matrices.m[1]), px),
                              _mm256_mul_ps(_mm256_loadu_ps(matrices.m[5]), py));
    oy = _mm256_add_ps(oy, _mm256_mul_ps(_mm256_loadu_ps(matrices.m[9]), pz));
    oy = _mm256_add_ps(oy, _mm256_loadu_ps(matrices.m[13]));
    __m256 oz = _mm256_add_ps(_mm256_mul_ps(_mm256_loadu_ps(matrices.m[2]), px),
                              _mm256_mul_ps(_mm256_loadu_ps(matrices.m[6]), py));
    oz = _mm256_add_ps(oz, _mm256_mul_ps(_mm256_loadu_ps(matrices.m[10]), pz));
    oz = _mm256_add_ps(oz, _mm256_loadu_ps(matrices.m[14]));
    _mm256_storeu_ps(out.x, ox);
    _mm256_storeu_ps(out.y, oy);
    _mm256_storeu_ps(out.z, oz);
    _mm256_zeroupper();
}

FTL_MA_AVX2_TARGET
inline void TransformPointsBroadcast8(const core::Mat4& matrix, const core::Vec3Batch& points,
                                      core::Vec3Batch& out) noexcept {
    const __m256 px = _mm256_loadu_ps(points.x);
    const __m256 py = _mm256_loadu_ps(points.y);
    const __m256 pz = _mm256_loadu_ps(points.z);
    const __m256 m00 = _mm256_set1_ps(matrix(0, 0));
    const __m256 m01 = _mm256_set1_ps(matrix(0, 1));
    const __m256 m02 = _mm256_set1_ps(matrix(0, 2));
    const __m256 m03 = _mm256_set1_ps(matrix(0, 3));
    const __m256 m10 = _mm256_set1_ps(matrix(1, 0));
    const __m256 m11 = _mm256_set1_ps(matrix(1, 1));
    const __m256 m12 = _mm256_set1_ps(matrix(1, 2));
    const __m256 m13 = _mm256_set1_ps(matrix(1, 3));
    const __m256 m20 = _mm256_set1_ps(matrix(2, 0));
    const __m256 m21 = _mm256_set1_ps(matrix(2, 1));
    const __m256 m22 = _mm256_set1_ps(matrix(2, 2));
    const __m256 m23 = _mm256_set1_ps(matrix(2, 3));
    __m256 ox = _mm256_add_ps(_mm256_mul_ps(m00, px), _mm256_mul_ps(m01, py));
    ox = _mm256_add_ps(ox, _mm256_mul_ps(m02, pz));
    ox = _mm256_add_ps(ox, m03);
    __m256 oy = _mm256_add_ps(_mm256_mul_ps(m10, px), _mm256_mul_ps(m11, py));
    oy = _mm256_add_ps(oy, _mm256_mul_ps(m12, pz));
    oy = _mm256_add_ps(oy, m13);
    __m256 oz = _mm256_add_ps(_mm256_mul_ps(m20, px), _mm256_mul_ps(m21, py));
    oz = _mm256_add_ps(oz, _mm256_mul_ps(m22, pz));
    oz = _mm256_add_ps(oz, m23);
    _mm256_storeu_ps(out.x, ox);
    _mm256_storeu_ps(out.y, oy);
    _mm256_storeu_ps(out.z, oz);
    _mm256_zeroupper();
}

FTL_MA_AVX2_TARGET
inline void Mat4Multiply8(const core::Mat4Batch& a, const core::Mat4Batch& b,
                          core::Mat4Batch& out) noexcept {
    core::Mat4Batch result;
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            __m256 sum = _mm256_add_ps(
                _mm256_mul_ps(_mm256_loadu_ps(a.m[row]), _mm256_loadu_ps(b.m[col * 4 + 0])),
                _mm256_mul_ps(_mm256_loadu_ps(a.m[4 + row]), _mm256_loadu_ps(b.m[col * 4 + 1])));
            sum = _mm256_add_ps(
                sum,
                _mm256_mul_ps(_mm256_loadu_ps(a.m[8 + row]), _mm256_loadu_ps(b.m[col * 4 + 2])));
            sum = _mm256_add_ps(
                sum,
                _mm256_mul_ps(_mm256_loadu_ps(a.m[12 + row]), _mm256_loadu_ps(b.m[col * 4 + 3])));
            _mm256_storeu_ps(result.m[col * 4 + row], sum);
        }
    }
    for (int cell = 0; cell < 16; ++cell) {
        for (int lane = 0; lane < 8; ++lane) {
            out.m[cell][lane] = result.m[cell][lane];
        }
    }
    _mm256_zeroupper();
}

#else

inline bool Available() noexcept {
    return false;
}

inline void Dot8(const core::Vec3Batch& a, const core::Vec3Batch& b, float* out) noexcept {
    ::ftl::ma::scalar::Dot8(a, b, out);
}
inline void Cross8(const core::Vec3Batch& a, const core::Vec3Batch& b,
                   core::Vec3Batch& out) noexcept {
    ::ftl::ma::scalar::Cross8(a, b, out);
}
inline void Normalize8(const core::Vec3Batch& in, core::Vec3Batch& out) noexcept {
    ::ftl::ma::scalar::Normalize8(in, out);
}
inline void TransformPoints8(const core::Mat4Batch& matrices, const core::Vec3Batch& points,
                             core::Vec3Batch& out) noexcept {
    ::ftl::ma::scalar::TransformPoints8(matrices, points, out);
}
inline void TransformPointsBroadcast8(const core::Mat4& matrix, const core::Vec3Batch& points,
                                      core::Vec3Batch& out) noexcept {
    ::ftl::ma::scalar::TransformPointsBroadcast8(matrix, points, out);
}
inline void Mat4Multiply8(const core::Mat4Batch& a, const core::Mat4Batch& b,
                          core::Mat4Batch& out) noexcept {
    ::ftl::ma::scalar::Mat4Multiply8(a, b, out);
}

#endif

inline void RayAabb8(const core::RayBatch& rays, const geo::AabbBatch& boxes,
                     geo::RayAabbResultBatch& out) noexcept {
    ::ftl::ma::geo::Simd::Avx2::RayAabb8(rays, boxes, out);
}

inline void RayTriangle8(const core::RayBatch& rays, const geo::TriangleBatch& triangles,
                         bool cullBackface, geo::RayTriangleResultBatch& out) noexcept {
    ::ftl::ma::geo::Simd::Avx2::RayTriangle8(rays, triangles, cullBackface, out);
}

} // namespace avx2

namespace Simd {

namespace Scalar = ::ftl::ma::scalar;
namespace Avx2 = ::ftl::ma::avx2;

inline constexpr bool Avx2Compiled() noexcept {
    return FTL_MA_AVX2_COMPILED != 0;
}

inline bool CpuSupportsAvx2() noexcept {
#if FTL_MA_AVX2_COMPILED
    return detail::CpuHasAvx2();
#else
    return false;
#endif
}

inline bool HasAvx2() noexcept {
#if FTL_MA_FORCE_SCALAR
    return false;
#else
    return CpuSupportsAvx2();
#endif
}

inline const char* BackendName() noexcept {
    return HasAvx2() ? "avx2" : "scalar";
}

inline Size ClampLaneCount(Size count) noexcept {
    if (count > 8u) {
        FTL_MA_WARN_AT("FTL-MA-10",
                       "Simd batch lane count exceeds 8; clamped to 8",
                       "Число полос batch-вызова Simd больше 8; ограничено до 8");
        return 8u;
    }
    return count;
}

// Runtime-dispatched batch entry points. count is the number of valid lanes
// in [0, 8]; full blocks use AVX2 when available, partial blocks are scalar
// and lanes >= count are left untouched. / Полные блоки идут через AVX2,
// хвост и lanes >= count обрабатываются скалярно.
inline void Dot(const core::Vec3Batch& a, const core::Vec3Batch& b, float* out,
                Size count = 8u) noexcept {
    const Size lanes = ClampLaneCount(count);
    if (lanes == 8u) {
        if (HasAvx2()) {
            Avx2::Dot8(a, b, out);
        } else {
            Scalar::Dot8(a, b, out);
        }
        return;
    }
    for (Size lane = 0; lane < lanes; ++lane) {
        const core::Vec3 av{a.x[lane], a.y[lane], a.z[lane]};
        const core::Vec3 bv{b.x[lane], b.y[lane], b.z[lane]};
        out[lane] = core::Dot(av, bv);
    }
}

inline void Cross(const core::Vec3Batch& a, const core::Vec3Batch& b, core::Vec3Batch& out,
                  Size count = 8u) noexcept {
    const Size lanes = ClampLaneCount(count);
    if (lanes == 8u) {
        if (HasAvx2()) {
            Avx2::Cross8(a, b, out);
        } else {
            Scalar::Cross8(a, b, out);
        }
        return;
    }
    for (Size lane = 0; lane < lanes; ++lane) {
        const core::Vec3 av{a.x[lane], a.y[lane], a.z[lane]};
        const core::Vec3 bv{b.x[lane], b.y[lane], b.z[lane]};
        const core::Vec3 value = core::Cross(av, bv);
        out.x[lane] = value.x;
        out.y[lane] = value.y;
        out.z[lane] = value.z;
    }
}

inline void Normalize(const core::Vec3Batch& in, core::Vec3Batch& out,
                      Size count = 8u) noexcept {
    const Size lanes = ClampLaneCount(count);
    if (lanes == 8u) {
        if (HasAvx2()) {
            Avx2::Normalize8(in, out);
        } else {
            Scalar::Normalize8(in, out);
        }
        return;
    }
    for (Size lane = 0; lane < lanes; ++lane) {
        core::Vec3 value{in.x[lane], in.y[lane], in.z[lane]};
        core::NormalizeSafe(value);
        out.x[lane] = value.x;
        out.y[lane] = value.y;
        out.z[lane] = value.z;
    }
}

inline void TransformPoints(const core::Mat4Batch& matrices, const core::Vec3Batch& points,
                            core::Vec3Batch& out, Size count = 8u) noexcept {
    const Size lanes = ClampLaneCount(count);
    if (lanes == 8u) {
        if (HasAvx2()) {
            Avx2::TransformPoints8(matrices, points, out);
        } else {
            Scalar::TransformPoints8(matrices, points, out);
        }
        return;
    }
    for (Size lane = 0; lane < lanes; ++lane) {
        const core::Mat4 matrix = matrices.Get(lane);
        const core::Vec3 point{points.x[lane], points.y[lane], points.z[lane]};
        const core::Vec3 transformed = core::TransformPoint(matrix, point);
        out.x[lane] = transformed.x;
        out.y[lane] = transformed.y;
        out.z[lane] = transformed.z;
    }
}

inline void TransformPointsBroadcast(const core::Mat4& matrix, const core::Vec3Batch& points,
                                     core::Vec3Batch& out, Size count = 8u) noexcept {
    const Size lanes = ClampLaneCount(count);
    if (lanes == 8u) {
        if (HasAvx2()) {
            Avx2::TransformPointsBroadcast8(matrix, points, out);
        } else {
            Scalar::TransformPointsBroadcast8(matrix, points, out);
        }
        return;
    }
    for (Size lane = 0; lane < lanes; ++lane) {
        const core::Vec3 point{points.x[lane], points.y[lane], points.z[lane]};
        const core::Vec3 transformed = core::TransformPoint(matrix, point);
        out.x[lane] = transformed.x;
        out.y[lane] = transformed.y;
        out.z[lane] = transformed.z;
    }
}

inline void Mat4Multiply(const core::Mat4Batch& a, const core::Mat4Batch& b,
                         core::Mat4Batch& out, Size count = 8u) noexcept {
    const Size lanes = ClampLaneCount(count);
    if (lanes == 8u) {
        if (HasAvx2()) {
            Avx2::Mat4Multiply8(a, b, out);
        } else {
            Scalar::Mat4Multiply8(a, b, out);
        }
        return;
    }
    for (Size lane = 0; lane < lanes; ++lane) {
        const core::Mat4 result = a.Get(lane) * b.Get(lane);
        for (int col = 0; col < 4; ++col) {
            for (int row = 0; row < 4; ++row) {
                out.m[col * 4 + row][lane] = result(row, col);
            }
        }
    }
}

} // namespace ftl::ma::Simd

} // namespace ftl::ma

#if defined(FTL_MA_AVX2_TARGET)
#  undef FTL_MA_AVX2_TARGET
#endif

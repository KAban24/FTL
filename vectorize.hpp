#pragma once

#include "types.hpp"

// FTL portable forced-vectorization helpers for GCC and Clang.
// FTL переносимые макросы форсированной векторизации для GCC и Clang.
//
// All macros degrade to harmless no-ops on unsupported compilers/architectures.
// На неподдерживаемых компиляторах/архитектурах макросы становятся no-op.
//
// FTL_VECTORIZE_ZONE_BEGIN / FTL_VECTORIZE_ZONE_END:
//   File/namespace-scope region that raises optimization for following
//   functions. GCC accepts #pragma GCC optimize only outside functions, so
//   place the pair around function definitions, not inside a function body.
//   Область на уровне файла/неймспейса: GCC не разрешает #pragma GCC optimize
//   внутри функций, поэтому оборачивайте определения функций, а не тело.
//
// FTL_VECTORIZE_LOOP_BEGIN / FTL_VECTORIZE_LOOP_END, FTL_IVDEP:
//   Placed immediately before a loop inside a function. GCC uses ivdep;
//   Clang enables vectorization and interleaving for the next loop.
//   Ставятся прямо перед циклом внутри функции.
//
// FTL_ASSUME_ALIGNED(ptr, align): builtin_assume_aligned wrapper, returns ptr.
//   Alignment must be a power of two. / Выравнивание должно быть степенью 2.
//
// FTL_RESTRICT: restrict qualifier for pointer parameters.
// FTL_FORCE_INLINE: always_inline function specifier.
// FTL_LIKELY(expr) / FTL_UNLIKELY(expr): branch hints returning bool.
// FTL_TARGET_AVX2: function attribute for 256-bit AVX2 (never AVX-512).
// FTL_TARGET_SCALAR: function attribute disabling AVX/AVX2 codegen.
// FTL_FORCE_AVX2 / FTL_FORCE_SCALAR (compile-time toggles): select
//   FTL_TARGET_DEFAULT. Callers must ensure runtime CPU support for AVX2.
//   FTL_FORCE_AVX2 / FTL_FORCE_SCALAR выбирают FTL_TARGET_DEFAULT; для AVX2
//   вызывающий код отвечает за проверку поддержки CPU.

#if defined(__clang__)
#  define FTL_VEC_DETAIL_CLANG 1
#elif defined(__GNUC__)
#  define FTL_VEC_DETAIL_GCC 1
#endif

#if defined(__x86_64__) || defined(__i386__)
#  define FTL_VEC_DETAIL_X86 1
#endif

// --- Optimization zone / зона оптимизации ---
#if defined(FTL_VEC_DETAIL_GCC)
#  define FTL_VECTORIZE_ZONE_BEGIN                                             \
    _Pragma("GCC push_options")                                                \
    _Pragma("GCC optimize(\"O3\", \"tree-vectorize\", \"unroll-loops\")")
#  define FTL_VECTORIZE_ZONE_END _Pragma("GCC pop_options")
#elif defined(FTL_VEC_DETAIL_CLANG)
// Clang has no push/pop optimize state. The zone enables optimization; under
// -O0 it is turned back off after the zone, under optimized builds the end is
// a no-op because optimization is already the command-line default. Per-loop
// forcing is done by FTL_VECTORIZE_LOOP_BEGIN / FTL_IVDEP.
// У Clang нет стека состояния оптимизации: в -O0 зона включает оптимизацию и
// выключает её после, а в оптимизированной сборке конец зоны — no-op.
#  define FTL_VECTORIZE_ZONE_BEGIN _Pragma("clang optimize on")
#  if defined(__OPTIMIZE__)
#    define FTL_VECTORIZE_ZONE_END
#  else
#    define FTL_VECTORIZE_ZONE_END _Pragma("clang optimize off")
#  endif
#else
#  define FTL_VECTORIZE_ZONE_BEGIN
#  define FTL_VECTORIZE_ZONE_END
#endif

// --- Loop hints / подсказки для циклов ---
#if defined(FTL_VEC_DETAIL_GCC)
#  define FTL_IVDEP _Pragma("GCC ivdep")
#  define FTL_VECTORIZE_LOOP_BEGIN _Pragma("GCC ivdep")
#  define FTL_VECTORIZE_LOOP_END
#elif defined(FTL_VEC_DETAIL_CLANG)
#  define FTL_IVDEP _Pragma("clang loop vectorize(enable) interleave(enable)")
// LOOP_END restores diagnostics after suppressing -Wpass-failed for loops
// that the optimizer cannot vectorize (for example under sanitizers).
#  define FTL_VECTORIZE_LOOP_BEGIN                                             \
    _Pragma("clang diagnostic push")                                           \
    _Pragma("clang diagnostic ignored \"-Wpass-failed\"")                      \
    _Pragma("clang loop vectorize(enable) interleave(enable)")
#  define FTL_VECTORIZE_LOOP_END _Pragma("clang diagnostic pop")
#else
#  define FTL_IVDEP
#  define FTL_VECTORIZE_LOOP_BEGIN
#  define FTL_VECTORIZE_LOOP_END
#endif

// --- Alignment / выравнивание ---
// Alignment must be a compile-time power-of-two constant (Clang requirement).
#if defined(FTL_VEC_DETAIL_GCC) || defined(FTL_VEC_DETAIL_CLANG)
#  define FTL_ASSUME_ALIGNED(ptr, align)                                       \
      static_cast<decltype((ptr) + 0)>(                                        \
          __builtin_assume_aligned((ptr), (align)))
#else
#  define FTL_ASSUME_ALIGNED(ptr, align) ((ptr))
#endif

// --- Qualifiers and inline / квалификаторы и инлайн ---
#if defined(_MSC_VER)
#  define FTL_RESTRICT __restrict
#elif defined(FTL_VEC_DETAIL_GCC) || defined(FTL_VEC_DETAIL_CLANG)
#  define FTL_RESTRICT __restrict__
#else
#  define FTL_RESTRICT
#endif

#if defined(FTL_VEC_DETAIL_GCC) || defined(FTL_VEC_DETAIL_CLANG)
#  define FTL_FORCE_INLINE inline __attribute__((always_inline))
#elif defined(_MSC_VER)
#  define FTL_FORCE_INLINE __forceinline
#else
#  define FTL_FORCE_INLINE inline
#endif

// --- Branch prediction / предсказание ветвлений ---
#if defined(FTL_VEC_DETAIL_GCC) || defined(FTL_VEC_DETAIL_CLANG)
#  define FTL_LIKELY(expr) (__builtin_expect(!!(expr), 1) != 0)
#  define FTL_UNLIKELY(expr) (__builtin_expect(!!(expr), 0) != 0)
#else
#  define FTL_LIKELY(expr) (!!(expr))
#  define FTL_UNLIKELY(expr) (!!(expr))
#endif

// --- Function target attributes / атрибуты цели функции ---
#if defined(FTL_VEC_DETAIL_X86) &&                                               \
    (defined(FTL_VEC_DETAIL_GCC) || defined(FTL_VEC_DETAIL_CLANG))
#  define FTL_TARGET_AVX2 __attribute__((target("avx2")))
#  define FTL_TARGET_SCALAR __attribute__((target("no-avx,no-avx2")))
#else
#  define FTL_TARGET_AVX2
#  define FTL_TARGET_SCALAR
#endif

#if defined(FTL_FORCE_AVX2) && defined(FTL_FORCE_SCALAR)
#  error "FTL_FORCE_AVX2 and FTL_FORCE_SCALAR cannot be defined together"
#elif defined(FTL_FORCE_AVX2)
#  define FTL_TARGET_DEFAULT FTL_TARGET_AVX2
#elif defined(FTL_FORCE_SCALAR)
#  define FTL_TARGET_DEFAULT FTL_TARGET_SCALAR
#else
#  define FTL_TARGET_DEFAULT
#endif

// --- Forced per-function SIMD vectorization / multiversioning ---
// Place before a function definition, e.g.
//   FTL_SIMD_FUN_256 void kernel(float* out, const float* a, int n) { ... }
//   FTL_SIMD_FUN_ALL_512 void kernel512(...) { ... }
// Single-width: FTL_SIMD_FUN_128 / _256 / _512 (fixed target ISA).
// Multi-version: FTL_SIMD_FUN_ALL clones up to 256-bit (default, sse4.2, avx,
// avx2) and FTL_SIMD_FUN_ALL_512 clones up to 512-bit (plus avx512f), with
// runtime target_clones resolution on hosted Linux x86 GCC/Clang. GCC also
// forces vectorization with optimize("O3","tree-vectorize","tree-slp-vectorize");
// Clang uses the translation unit optimization level (-O2/-O3 vectorizes;
// combine hot loops with FTL_IVDEP / FTL_VECTORIZE_LOOP_BEGIN).
// FTL_SIMD_MAX_LEVEL caps emitted ISA: level 2 (default) allows 256-bit
// auto-vectorization for library code and explicit _512/ALL_512 function opt-in;
// level 1 clamps annotations to 128-bit; level 0 makes them no-ops. AVX-512 is
// never emitted unless a _512/ALL_512 annotation explicitly requests it.
// ThreadSanitizer builds degrade ALL/ALL_512 to plain functions (ifunc
// target_clones with TSan runtime segfaults on GCC); fixed targets still work.
// On non-x86 / unsupported compilers/targets these macros are harmless no-ops.
#if defined(FTL_VEC_DETAIL_X86) && defined(FTL_VEC_DETAIL_GCC)
#  define FTL_SIMD_DETAIL_FORCE optimize("O3", "tree-vectorize", "tree-slp-vectorize")
#  define FTL_SIMD_DETAIL_X86_128 __attribute__((target("sse2"), FTL_SIMD_DETAIL_FORCE))
#  define FTL_SIMD_DETAIL_X86_256 __attribute__((target("avx2"), FTL_SIMD_DETAIL_FORCE))
#  define FTL_SIMD_DETAIL_X86_512 \
    __attribute__((target("avx512f,avx512bw,avx512vl,avx512dq,avx2,prefer-vector-width=512"), \
                   FTL_SIMD_DETAIL_FORCE))
#  if defined(__linux__) && (!defined(__STDC_HOSTED__) || __STDC_HOSTED__ != 0) && \
      !defined(__SANITIZE_THREAD__)
#    define FTL_SIMD_DETAIL_X86_ALL \
    __attribute__((target_clones("default", "sse4.2", "avx", "avx2"), \
                   FTL_SIMD_DETAIL_FORCE))
#    define FTL_SIMD_DETAIL_X86_ALL_512 \
    __attribute__((target_clones("default", "sse4.2", "avx", "avx2", "avx512f"), \
                   FTL_SIMD_DETAIL_FORCE))
#  else
#    define FTL_SIMD_DETAIL_X86_ALL
#    define FTL_SIMD_DETAIL_X86_ALL_512
#  endif
#elif defined(FTL_VEC_DETAIL_X86) && defined(FTL_VEC_DETAIL_CLANG)
#  define FTL_SIMD_DETAIL_X86_128 __attribute__((target("sse2")))
#  define FTL_SIMD_DETAIL_X86_256 __attribute__((target("avx2")))
#  define FTL_SIMD_DETAIL_X86_512 \
    __attribute__((target("avx512f,avx512bw,avx512vl,avx512dq,avx2")))
#  if defined(__linux__) && (!defined(__STDC_HOSTED__) || __STDC_HOSTED__ != 0) && \
      !defined(__SANITIZE_THREAD__)
#    define FTL_SIMD_DETAIL_X86_ALL \
    __attribute__((target_clones("default", "sse4.2", "avx", "avx2")))
#    define FTL_SIMD_DETAIL_X86_ALL_512 \
    __attribute__((target_clones("default", "sse4.2", "avx", "avx2", "avx512f")))
#  else
#    define FTL_SIMD_DETAIL_X86_ALL
#    define FTL_SIMD_DETAIL_X86_ALL_512
#  endif
#else
#  define FTL_SIMD_DETAIL_X86_128
#  define FTL_SIMD_DETAIL_X86_256
#  define FTL_SIMD_DETAIL_X86_512
#  define FTL_SIMD_DETAIL_X86_ALL
#  define FTL_SIMD_DETAIL_X86_ALL_512
#endif

#if FTL_SIMD_MAX_LEVEL >= 2
#  define FTL_SIMD_FUN_128 FTL_SIMD_DETAIL_X86_128
#  define FTL_SIMD_FUN_256 FTL_SIMD_DETAIL_X86_256
#  define FTL_SIMD_FUN_512 FTL_SIMD_DETAIL_X86_512
#  define FTL_SIMD_FUN_ALL FTL_SIMD_DETAIL_X86_ALL
#  define FTL_SIMD_FUN_ALL_512 FTL_SIMD_DETAIL_X86_ALL_512
#elif FTL_SIMD_MAX_LEVEL == 1
#  define FTL_SIMD_FUN_128 FTL_SIMD_DETAIL_X86_128
#  define FTL_SIMD_FUN_256 FTL_SIMD_DETAIL_X86_128
#  define FTL_SIMD_FUN_512 FTL_SIMD_DETAIL_X86_128
#  define FTL_SIMD_FUN_ALL FTL_SIMD_DETAIL_X86_128
#  define FTL_SIMD_FUN_ALL_512 FTL_SIMD_DETAIL_X86_128
#else
#  define FTL_SIMD_FUN_128
#  define FTL_SIMD_FUN_256
#  define FTL_SIMD_FUN_512
#  define FTL_SIMD_FUN_ALL
#  define FTL_SIMD_FUN_ALL_512
#endif

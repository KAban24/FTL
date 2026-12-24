#pragma once

// Fundamental FTL types defined from compiler builtins or MSVC fallbacks without standard headers.
// Базовые типы FTL из встроенных типов компилятора или фолбэков MSVC без стандартных заголовков.

#if defined(_MSC_VER) && !defined(__INT8_TYPE__)
using int8_t = signed char;
using int16_t = short;
using int32_t = int;
using int64_t = long long;
using uint8_t = unsigned char;
using uint16_t = unsigned short;
using uint32_t = unsigned int;
using uint64_t = unsigned long long;
#  if defined(_WIN64)
using intptr_t = long long;
using uintptr_t = unsigned long long;
using size_t = unsigned long long;
using ptrdiff_t = long long;
#  else
using intptr_t = int;
using uintptr_t = unsigned int;
using size_t = unsigned int;
using ptrdiff_t = int;
#  endif
#else
using int8_t = __INT8_TYPE__;
using int16_t = __INT16_TYPE__;
using int32_t = __INT32_TYPE__;
using int64_t = __INT64_TYPE__;
using uint8_t = __UINT8_TYPE__;
using uint16_t = __UINT16_TYPE__;
using uint32_t = __UINT32_TYPE__;
using uint64_t = __UINT64_TYPE__;
using intptr_t = __INTPTR_TYPE__;
using uintptr_t = __UINTPTR_TYPE__;
using size_t = __SIZE_TYPE__;
using ptrdiff_t = __PTRDIFF_TYPE__;
#endif

// SIMD level configuration (0 = scalar/no explicit SIMD, 1 = SSE2/128-bit max,
// 2 = AVX2/256-bit runtime-dispatched library max; AVX-512 only via explicit
// FTL_SIMD_FUN_512/FTL_SIMD_FUN_ALL_512 function annotations).
// 0 = скаляр, 1 = SSE2/128 бит, 2 = AVX2/256 бит с runtime-диспетчеризацией.
#ifndef FTL_SIMD_MAX_LEVEL
# define FTL_SIMD_MAX_LEVEL 2
#endif
#if (FTL_SIMD_MAX_LEVEL < 0) || (FTL_SIMD_MAX_LEVEL > 2)
# error "FTL_SIMD_MAX_LEVEL must be 0 (scalar), 1 (SSE2) or 2 (AVX2 max)"
#endif
#if FTL_SIMD_MAX_LEVEL < 2
# if !defined(FTL_MEM_DISABLE_AVX2)
#  define FTL_MEM_DISABLE_AVX2 1
# endif
# if !defined(FTL_MA_DISABLE_AVX2)
#  define FTL_MA_DISABLE_AVX2 1
# endif
# if !defined(FTL_CRYPTO_DISABLE_AVX2)
#  define FTL_CRYPTO_DISABLE_AVX2 1
# endif
#endif
#if FTL_SIMD_MAX_LEVEL < 1
# if !defined(FTL_SIMD_DISABLE_SSE2)
#  define FTL_SIMD_DISABLE_SSE2 1
# endif
# if !defined(SF_CRYPTO_DISABLE_SIMD)
#  define SF_CRYPTO_DISABLE_SIMD 1
# endif
#endif

namespace ftl {

using uint8_t = ::uint8_t;
using uint16_t = ::uint16_t;
using uint32_t = ::uint32_t;
using uint64_t = ::uint64_t;
using int8_t = ::int8_t;
using int16_t = ::int16_t;
using int32_t = ::int32_t;
using int64_t = ::int64_t;
using intptr_t = ::intptr_t;
using uintptr_t = ::uintptr_t;
using size_t = ::size_t;
using ptrdiff_t = ::ptrdiff_t;

using Uint8 = ::uint8_t;
using Uint16 = ::uint16_t;
using Uint32 = ::uint32_t;
using Uint64 = ::uint64_t;

using Int8 = ::int8_t;
using Int16 = ::int16_t;
using Int32 = ::int32_t;
using Int64 = ::int64_t;

using Size = ::size_t;
using PtrDiff = ::ptrdiff_t;
using IntPtr = ::intptr_t;
using UintPtr = ::uintptr_t;
using NullptrType = decltype(nullptr);

using Byte = unsigned char;

template <typename Integer>
constexpr Byte ToByte(Integer value) noexcept {
    return static_cast<Byte>(value);
}

inline constexpr Size SizeMax = static_cast<Size>(~static_cast<Size>(0));

using u8 = Uint8;
using u16 = Uint16;
using u32 = Uint32;
using u64 = Uint64;
using i8 = Int8;
using i16 = Int16;
using i32 = Int32;
using i64 = Int64;
using usize = Size;
using isize = PtrDiff;
using f32 = float;
using f64 = double;

inline constexpr usize kInvalidIndex = static_cast<usize>(~static_cast<usize>(0));

} // namespace ftl

#pragma once

// Fundamental FTL types defined from compiler builtins without standard headers.
// Базовые типы FTL из встроенных типов компилятора без стандартных заголовков.

// CRT-style scalar aliases without including <cstdint>/<cstddef>.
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

using Uint8 = __UINT8_TYPE__;
using Uint16 = __UINT16_TYPE__;
using Uint32 = __UINT32_TYPE__;
using Uint64 = __UINT64_TYPE__;

using Int8 = __INT8_TYPE__;
using Int16 = __INT16_TYPE__;
using Int32 = __INT32_TYPE__;
using Int64 = __INT64_TYPE__;

using Size = __SIZE_TYPE__;
using PtrDiff = __PTRDIFF_TYPE__;
using IntPtr = __INTPTR_TYPE__;
using UintPtr = __UINTPTR_TYPE__;
using NullptrType = decltype(nullptr);

using Byte = unsigned char;

template <typename Integer>
constexpr Byte ToByte(Integer value) noexcept {
    return static_cast<Byte>(value);
}
template <typename Integer>
constexpr Integer ToInteger(Byte value) noexcept {
    return static_cast<Integer>(value);
}

inline constexpr Size SizeMax = static_cast<Size>(-1);

using uint8 = Uint8;
using uint16 = Uint16;
using uint32 = Uint32;
using uint64 = Uint64;

using int8 = Int8;
using int16 = Int16;
using int32 = Int32;
using int64 = Int64;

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
using uptr = UintPtr;
using iptr = IntPtr;
using f32 = float;
using f64 = double;

using size_t = Size;
using byte = Byte;

static_assert(sizeof(Uint8) == 1, "Uint8 must be 1 byte");
static_assert(sizeof(Uint16) == 2, "Uint16 must be 2 bytes");
static_assert(sizeof(Uint32) == 4, "Uint32 must be 4 bytes");
static_assert(sizeof(Uint64) == 8, "Uint64 must be 8 bytes");
static_assert(sizeof(Size) == sizeof(UintPtr), "Size must match pointer width");

} // namespace ftl

#define FTL_OFFSETOF(Type, Member) __builtin_offsetof(Type, Member)

namespace ftl::sf {
using u8 = ftl::Uint8;
using u16 = ftl::Uint16;
using u32 = ftl::Uint32;
using u64 = ftl::Uint64;
using i8 = ftl::Int8;
using i16 = ftl::Int16;
using i32 = ftl::Int32;
using i64 = ftl::Int64;
using usize = ftl::Size;
using isize = ftl::PtrDiff;
using uptr = ftl::UintPtr;
using iptr = ftl::IntPtr;
using f32 = float;
using f64 = double;
using Byte = ftl::Byte;
inline constexpr usize kInvalidIndex = static_cast<usize>(-1);
static_assert(sizeof(u16) == 2, "u16 must be 2 bytes");
static_assert(sizeof(u32) == 4, "u32 must be 4 bytes");
static_assert(sizeof(u64) == 8, "u64 must be 8 bytes");
static_assert(sizeof(usize) == sizeof(uptr), "usize must match pointer width");
} // namespace ftl::sf

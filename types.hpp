#pragma once

// Fundamental FTL types defined from compiler builtins without standard headers.
// Базовые типы FTL из встроенных типов компилятора без стандартных заголовков.

namespace ftl {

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

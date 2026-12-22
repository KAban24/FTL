#pragma once

// Compile-time policy checks, layer concepts and pseudo-Rust style diagnostics.
// Проверки политики времени компиляции, концепции слоёв и диагностика в стиле pseudo-Rust.
//
// The compiler shows these messages in the IDE/build log. Keep container
// thread-safety explicit: plain ftl::vector / ftl::sf::vector are unsynchronized
// and must not be shared without locks; use ftl::sf::mt::vector or
// ftl::sf::Locked for shared state. Every module family has an explicit
// layer/namespace trait and concept here.
// Компилятор показывает эти сообщения в IDE/логе сборки. Потокобезопасность
// контейнеров должна быть явной: обычные ftl::vector / ftl::sf::vector не
// синхронизированы; для общего доступа используй ftl::sf::mt::vector или
// ftl::sf::Locked. У каждого семейства модулей есть явный trait и концепт слоя.

#include "config.hpp"
#include "diagnostics.hpp"
#include "types.hpp"
#include "traits.hpp"

#include "core/container_detail.hpp"

// Forward declarations for compile-time layer classification. Definitions are
// provided by the regular headers; checking a layer never requires includes.
// Предварительные объявления для классификации слоёв; проверка слоя не тянет
// тяжёлые заголовки.
namespace ftl {
template <typename T> class vector;
template <typename T> class deque;
template <typename T> class list;
template <typename K, typename V> class hashMap;
template <typename T> class optional;
template <typename T> class span;
template <typename T> class ringBuffer;
template <typename T, Size N> class array;
class string;
class Heap;
namespace ma {
namespace core {
struct Vec3Batch;
struct Mat4Batch;
struct RayBatch;
}
namespace geo {
struct AabbBatch;
struct TriangleBatch;
}
}
namespace net {
struct ByteSpan;
struct MutableByteSpan;
class Buffer;
class BufferPool;
class BufferPoolCore;
class ByteReader;
class ByteWriter;
class FrameDecoder;
class Address;
class Socket;
class TcpListener;
class TcpStream;
class UdpSocket;
class Connection;
}
namespace fs {
class Path;
class File;
class FileSystem;
class MappedFile;
}
namespace console {
class PrintStream;
class InputProxy;
class ConsoleOutput;
class ConsoleInput;
}
namespace os {
class Process;
class Pipe;
class DynamicLibrary;
class MemoryRegion;
class RawModeGuard;
}
namespace nt {
class Mapping;
class NativeAllocator;
}
namespace nw {
struct PacketHeader;
class SequenceCounter;
class ReplayWindow;
class EncryptedCodec;
struct PlainCodec;
struct WirePipeline;
struct Connection;
}
namespace mt {
class Thread;
class Executor;
template <typename T> class ThreadLocal;
template <typename T> class Pipeline;
}
}

namespace ftl::sf {
namespace mt {
template <typename T> class Vector;
class String;
template <typename K, typename V> class HashMap;
template <typename T> class Locked;
}
template <typename T> class Vector;
class String;
template <typename T> class Deque;
template <typename T> class List;
template <typename K, typename V> class HashMap;
template <typename T> class Optional;
template <typename T> class Allocator;
class Scheduler;
class Sha256;
class HmacSha256;
class ChaCha20;
class ChaCha20Poly1305;
class Poly1305;
class Blake3;
class AesGcm;
class Aes128Gcm;
class Aes256Gcm;
class SecureRandom;
namespace net {
struct ByteSpan;
struct MutableByteSpan;
class Buffer;
class BufferPool;
class BufferPoolCore;
class ByteReader;
class ByteWriter;
class FrameDecoder;
class Address;
class Socket;
class TcpListener;
class TcpStream;
class UdpSocket;
class Connection;
}
} // namespace ftl::sf

namespace ftl::sf {

template <typename T>
struct IsMtSafeContainer : ftl::FalseType {};

template <typename T>
inline constexpr bool IsMtSafeContainerV = IsMtSafeContainer<T>::value;

template <typename T>
struct IsSfContainer : ftl::FalseType {};

template <typename T>
struct IsThreadSafeContainer : ftl::FalseType {};

template <typename T>
inline constexpr bool IsSfContainerV = IsSfContainer<T>::value;

template <typename T>
inline constexpr bool IsThreadSafeContainerV = IsThreadSafeContainer<T>::value;

template <typename T>
struct IsStdContainerLike : ftl::FalseType {};

// Heuristic detection for STL-like containers that carry allocator_type.
// Эвристика для STL-подобных контейнеров с allocator_type.
template <typename T, typename = void>
struct HasAllocatorType : ftl::FalseType {};
template <typename T>
struct HasAllocatorType<T, ftl::VoidT<typename T::allocator_type,
                                      typename T::value_type,
                                      typename T::size_type>> : ftl::TrueType {};

template <typename T>
inline constexpr bool IsStdContainerLikeV = IsStdContainerLike<T>::value;

template <typename T>
inline constexpr bool IsSharedContainerSafe = IsMtSafeContainerV<T>;

// ---------------------------------------------------------------------------
// Module family layer traits / Traits слоёв семейств модулей
// ---------------------------------------------------------------------------
template <typename T>
struct IsCoreContainer : ftl::FalseType {};
template <typename T>
struct IsCoreContainer<::ftl::vector<T>> : ftl::TrueType {};
template <typename T>
struct IsCoreContainer<::ftl::deque<T>> : ftl::TrueType {};
template <typename T>
struct IsCoreContainer<::ftl::list<T>> : ftl::TrueType {};
template <typename K, typename V>
struct IsCoreContainer<::ftl::hashMap<K, V>> : ftl::TrueType {};
template <typename T>
struct IsCoreContainer<::ftl::optional<T>> : ftl::TrueType {};
template <typename T>
struct IsCoreContainer<::ftl::span<T>> : ftl::TrueType {};
template <typename T>
struct IsCoreContainer<::ftl::ringBuffer<T>> : ftl::TrueType {};
template <typename T, ::ftl::Size N>
struct IsCoreContainer<::ftl::array<T, N>> : ftl::TrueType {};
template <>
struct IsCoreContainer<::ftl::string> : ftl::TrueType {};
template <typename T>
inline constexpr bool IsCoreContainerV = IsCoreContainer<T>::value;

template <typename T>
struct IsCheckedContainer
    : ftl::IntegralConstant<bool, IsSfContainerV<T> || IsMtSafeContainerV<T>> {};
template <typename T>
inline constexpr bool IsCheckedContainerV = IsCheckedContainer<T>::value;

template <typename T>
struct IsStringType
    : ftl::IntegralConstant<bool, ftl::IsSameV<T, ::ftl::string> ||
                                      ftl::IsSameV<T, ::ftl::sf::String> ||
                                      ftl::IsSameV<T, ::ftl::sf::mt::String>> {};
template <typename T>
inline constexpr bool IsStringTypeV = IsStringType<T>::value;

template <typename T>
struct IsCoreNetwork : ftl::FalseType {};
template <> struct IsCoreNetwork<::ftl::net::ByteSpan> : ftl::TrueType {};
template <> struct IsCoreNetwork<::ftl::net::MutableByteSpan> : ftl::TrueType {};
template <> struct IsCoreNetwork<::ftl::net::Buffer> : ftl::TrueType {};
template <> struct IsCoreNetwork<::ftl::net::BufferPool> : ftl::TrueType {};
template <> struct IsCoreNetwork<::ftl::net::BufferPoolCore> : ftl::TrueType {};
template <> struct IsCoreNetwork<::ftl::net::ByteReader> : ftl::TrueType {};
template <> struct IsCoreNetwork<::ftl::net::ByteWriter> : ftl::TrueType {};
template <> struct IsCoreNetwork<::ftl::net::FrameDecoder> : ftl::TrueType {};
template <> struct IsCoreNetwork<::ftl::net::Address> : ftl::TrueType {};
template <> struct IsCoreNetwork<::ftl::net::Socket> : ftl::TrueType {};
template <> struct IsCoreNetwork<::ftl::net::TcpListener> : ftl::TrueType {};
template <> struct IsCoreNetwork<::ftl::net::TcpStream> : ftl::TrueType {};
template <> struct IsCoreNetwork<::ftl::net::UdpSocket> : ftl::TrueType {};
template <> struct IsCoreNetwork<::ftl::net::Connection> : ftl::TrueType {};
template <typename T>
inline constexpr bool IsCoreNetworkV = IsCoreNetwork<T>::value;

template <typename T>
struct IsSfNetwork : ftl::FalseType {};
template <> struct IsSfNetwork<::ftl::sf::net::ByteSpan> : ftl::TrueType {};
template <> struct IsSfNetwork<::ftl::sf::net::MutableByteSpan> : ftl::TrueType {};
template <> struct IsSfNetwork<::ftl::sf::net::Buffer> : ftl::TrueType {};
template <> struct IsSfNetwork<::ftl::sf::net::BufferPool> : ftl::TrueType {};
template <> struct IsSfNetwork<::ftl::sf::net::BufferPoolCore> : ftl::TrueType {};
template <> struct IsSfNetwork<::ftl::sf::net::ByteReader> : ftl::TrueType {};
template <> struct IsSfNetwork<::ftl::sf::net::ByteWriter> : ftl::TrueType {};
template <> struct IsSfNetwork<::ftl::sf::net::FrameDecoder> : ftl::TrueType {};
template <> struct IsSfNetwork<::ftl::sf::net::Address> : ftl::TrueType {};
template <> struct IsSfNetwork<::ftl::sf::net::Socket> : ftl::TrueType {};
template <> struct IsSfNetwork<::ftl::sf::net::TcpListener> : ftl::TrueType {};
template <> struct IsSfNetwork<::ftl::sf::net::TcpStream> : ftl::TrueType {};
template <> struct IsSfNetwork<::ftl::sf::net::UdpSocket> : ftl::TrueType {};
template <> struct IsSfNetwork<::ftl::sf::net::Connection> : ftl::TrueType {};
template <typename T>
inline constexpr bool IsSfNetworkV = IsSfNetwork<T>::value;

template <typename T>
struct IsNetworkLayer
    : ftl::IntegralConstant<bool, IsCoreNetworkV<T> || IsSfNetworkV<T>> {};
template <typename T>
inline constexpr bool IsNetworkLayerV = IsNetworkLayer<T>::value;

template <typename T>
struct IsPacketCodec : ftl::FalseType {};
template <> struct IsPacketCodec<::ftl::nw::PacketHeader> : ftl::TrueType {};
template <> struct IsPacketCodec<::ftl::nw::SequenceCounter> : ftl::TrueType {};
template <> struct IsPacketCodec<::ftl::nw::ReplayWindow> : ftl::TrueType {};
template <> struct IsPacketCodec<::ftl::nw::EncryptedCodec> : ftl::TrueType {};
template <> struct IsPacketCodec<::ftl::nw::PlainCodec> : ftl::TrueType {};
template <> struct IsPacketCodec<::ftl::nw::WirePipeline> : ftl::TrueType {};
template <> struct IsPacketCodec<::ftl::nw::Connection> : ftl::TrueType {};
template <typename T>
inline constexpr bool IsPacketCodecV = IsPacketCodec<T>::value;
template <typename T>
inline constexpr bool IsNwLayerV = IsPacketCodecV<T>;

template <typename T>
struct IsCryptoType : ftl::FalseType {};
template <> struct IsCryptoType<::ftl::sf::Sha256> : ftl::TrueType {};
template <> struct IsCryptoType<::ftl::sf::HmacSha256> : ftl::TrueType {};
template <> struct IsCryptoType<::ftl::sf::ChaCha20> : ftl::TrueType {};
template <> struct IsCryptoType<::ftl::sf::ChaCha20Poly1305> : ftl::TrueType {};
template <> struct IsCryptoType<::ftl::sf::Poly1305> : ftl::TrueType {};
template <> struct IsCryptoType<::ftl::sf::Blake3> : ftl::TrueType {};
template <> struct IsCryptoType<::ftl::sf::AesGcm> : ftl::TrueType {};
template <> struct IsCryptoType<::ftl::sf::Aes128Gcm> : ftl::TrueType {};
template <> struct IsCryptoType<::ftl::sf::Aes256Gcm> : ftl::TrueType {};
template <> struct IsCryptoType<::ftl::sf::SecureRandom> : ftl::TrueType {};
template <typename T>
inline constexpr bool IsCryptoTypeV = IsCryptoType<T>::value;
template <typename T>
struct IsCoreCrypto : IsCryptoType<T> {};
template <typename T>
inline constexpr bool IsCoreCryptoV = IsCoreCrypto<T>::value;

template <typename T>
struct IsOsType : ftl::FalseType {};
template <> struct IsOsType<::ftl::os::Process> : ftl::TrueType {};
template <> struct IsOsType<::ftl::os::Pipe> : ftl::TrueType {};
template <> struct IsOsType<::ftl::os::DynamicLibrary> : ftl::TrueType {};
template <> struct IsOsType<::ftl::os::MemoryRegion> : ftl::TrueType {};
template <> struct IsOsType<::ftl::os::RawModeGuard> : ftl::TrueType {};
template <typename T>
inline constexpr bool IsOsTypeV = IsOsType<T>::value;

template <typename T>
struct IsNativeType : ftl::FalseType {};
template <> struct IsNativeType<::ftl::nt::Mapping> : ftl::TrueType {};
template <> struct IsNativeType<::ftl::nt::NativeAllocator> : ftl::TrueType {};
template <typename T>
inline constexpr bool IsNativeTypeV = IsNativeType<T>::value;

template <typename T>
struct IsNativeLayer
    : ftl::IntegralConstant<bool, IsOsTypeV<T> || IsNativeTypeV<T>> {};
template <typename T>
inline constexpr bool IsNativeLayerV = IsNativeLayer<T>::value;

template <typename T>
struct IsMathSimdType : ftl::FalseType {};
template <> struct IsMathSimdType<::ftl::ma::core::Vec3Batch> : ftl::TrueType {};
template <> struct IsMathSimdType<::ftl::ma::core::Mat4Batch> : ftl::TrueType {};
template <> struct IsMathSimdType<::ftl::ma::core::RayBatch> : ftl::TrueType {};
template <> struct IsMathSimdType<::ftl::ma::geo::AabbBatch> : ftl::TrueType {};
template <> struct IsMathSimdType<::ftl::ma::geo::TriangleBatch> : ftl::TrueType {};
template <typename T>
inline constexpr bool IsMathSimdTypeV = IsMathSimdType<T>::value;

template <typename T>
struct IsSfAllocator : ftl::FalseType {};
template <typename T>
struct IsSfAllocator<::ftl::sf::Allocator<T>> : ftl::TrueType {};
template <typename T>
inline constexpr bool IsSfAllocatorV = IsSfAllocator<T>::value;

template <typename T>
struct IsCoreAllocator : ftl::FalseType {};
template <>
struct IsCoreAllocator<::ftl::Heap> : ftl::TrueType {};
template <typename T>
inline constexpr bool IsCoreAllocatorV = IsCoreAllocator<T>::value;

template <typename T>
struct IsAllocatorType
    : ftl::IntegralConstant<bool, IsSfAllocatorV<T> || IsCoreAllocatorV<T>> {};
template <typename T>
inline constexpr bool IsAllocatorTypeV = IsAllocatorType<T>::value;

template <typename T>
struct IsFileSystemType : ftl::FalseType {};
template <> struct IsFileSystemType<::ftl::fs::Path> : ftl::TrueType {};
template <> struct IsFileSystemType<::ftl::fs::File> : ftl::TrueType {};
template <> struct IsFileSystemType<::ftl::fs::FileSystem> : ftl::TrueType {};
template <> struct IsFileSystemType<::ftl::fs::MappedFile> : ftl::TrueType {};
template <typename T>
inline constexpr bool IsFileSystemTypeV = IsFileSystemType<T>::value;

template <typename T>
struct IsConsoleType : ftl::FalseType {};
template <> struct IsConsoleType<::ftl::console::PrintStream> : ftl::TrueType {};
template <> struct IsConsoleType<::ftl::console::InputProxy> : ftl::TrueType {};
template <> struct IsConsoleType<::ftl::console::ConsoleOutput> : ftl::TrueType {};
template <> struct IsConsoleType<::ftl::console::ConsoleInput> : ftl::TrueType {};
template <typename T>
inline constexpr bool IsConsoleTypeV = IsConsoleType<T>::value;

template <typename T>
struct IsSchedulerType : ftl::FalseType {};
template <>
struct IsSchedulerType<::ftl::sf::Scheduler> : ftl::TrueType {};
template <typename T>
inline constexpr bool IsSchedulerTypeV = IsSchedulerType<T>::value;

template <typename T>
struct IsCoreParallelType : ftl::FalseType {};
template <> struct IsCoreParallelType<::ftl::mt::Thread> : ftl::TrueType {};
template <> struct IsCoreParallelType<::ftl::mt::Executor> : ftl::TrueType {};
template <typename T>
struct IsCoreParallelType<::ftl::mt::ThreadLocal<T>> : ftl::TrueType {};
template <typename T>
struct IsCoreParallelType<::ftl::mt::Pipeline<T>> : ftl::TrueType {};
template <typename T>
inline constexpr bool IsCoreParallelTypeV = IsCoreParallelType<T>::value;

template <typename T>
struct IsParallelType
    : ftl::IntegralConstant<bool, IsSchedulerTypeV<T> ||
                                      IsCoreParallelTypeV<T> ||
                                      IsMtSafeContainerV<T>> {};
template <typename T>
inline constexpr bool IsParallelTypeV = IsParallelType<T>::value;

// C++20 concepts for every module family.
// C++20 концепции для каждого семейства модулей.
template <typename T> concept CoreContainer = IsCoreContainerV<T>;
template <typename T> concept SfContainer = IsSfContainerV<T>;
template <typename T> concept MtSafeContainer = IsMtSafeContainerV<T>;
template <typename T> concept CheckedContainer = IsCheckedContainerV<T>;
template <typename T> concept ThreadSafeType = IsMtSafeContainerV<T>;
template <typename T> concept StringType = IsStringTypeV<T>;
template <typename T> concept CoreNetworkType = IsCoreNetworkV<T>;
template <typename T> concept SfNetworkType = IsSfNetworkV<T>;
template <typename T> concept NetworkLayerType = IsNetworkLayerV<T>;
template <typename T> concept PacketCodecType = IsPacketCodecV<T>;
template <typename T> concept CryptoType = IsCryptoTypeV<T>;
template <typename T> concept OsType = IsOsTypeV<T>;
template <typename T> concept NativeType = IsNativeTypeV<T>;
template <typename T> concept NativeLayerType = IsNativeLayerV<T>;
template <typename T> concept MathSimdType = IsMathSimdTypeV<T>;
template <typename T> concept AllocatorType = IsAllocatorTypeV<T>;
template <typename T> concept FileSystemType = IsFileSystemTypeV<T>;
template <typename T> concept ConsoleType = IsConsoleTypeV<T>;
template <typename T> concept SchedulerType = IsSchedulerTypeV<T>;
template <typename T> concept ParallelType = IsParallelTypeV<T>;

// Usable inside any API that accepts a container shared between threads:
//   template <typename C> void Publish(C& c) { RequireMtContainer<C>(); ... }
// Используй в API, принимающих общий между потоками контейнер.
template <typename Container>
constexpr void RequireMtContainer() noexcept {
    SF_STATIC_REQUIRE(
        IsMtSafeContainerV<Container>, "MT-001",
        "Shared container must be a synchronized ftl::sf::mt container: "
        "ftl::sf::mt::vector<T>, ftl::sf::mt::HashMap<K,V>, ftl::sf::mt::String "
        "or ftl::sf::Locked<T> (ftl::sf::mt::Locked<T>). Plain core ftl::vector<T> "
        "and checked ftl::sf::vector<T> are NOT synchronized and cause data races. "
        "Wrap access in ftl::sf::Locked<T> or switch to ftl::sf::mt wrappers.",
        "Общий между потоками контейнер должен быть синхронизированным "
        "ftl::sf::mt-контейнером: ftl::sf::mt::vector<T>, "
        "ftl::sf::mt::HashMap<K,V>, ftl::sf::mt::String или ftl::sf::Locked<T> "
        "(ftl::sf::mt::Locked<T>). Обычные core ftl::vector<T> и проверяемые "
        "ftl::sf::vector<T> НЕ синхронизированы и дают гонки данных. "
        "Оберни доступ в ftl::sf::Locked<T> или перейди на обёртки ftl::sf::mt.");
}

template <typename T>
struct RequireMtContainerCheck {
    static constexpr bool value = IsMtSafeContainerV<T>;
    SF_STATIC_REQUIRE(
        value, "MT-001",
        "Shared container must be a synchronized ftl::sf::mt container: "
        "ftl::sf::mt::vector<T>, ftl::sf::mt::HashMap<K,V> or ftl::sf::Locked<T>. "
        "Plain core ftl::vector<T> and checked ftl::sf::vector<T> are not "
        "thread-safe; use ftl::sf::Locked<T> or an ftl::sf::mt wrapper.",
        "Общий контейнер должен быть синхронизированным ftl::sf::mt-контейнером: "
        "ftl::sf::mt::vector<T>, ftl::sf::mt::HashMap<K,V> или ftl::sf::Locked<T>. "
        "Обычные core ftl::vector<T> и проверяемые ftl::sf::vector<T> не "
        "потокобезопасны; используй ftl::sf::Locked<T> или обёртку ftl::sf::mt.");
};

template <typename T>
using RequireThreadSafeContainerCheck = RequireMtContainerCheck<T>;

// Checked (bounds/diagnostics) SF container required instead of raw core.
// Требуется проверяемый SF-контейнер вместо сырого core.
template <typename Container>
constexpr void RequireThreadSafeContainer() noexcept {
    RequireMtContainer<Container>();
}

template <typename Container>
constexpr void RequireCheckedContainer() noexcept {
    SF_STATIC_REQUIRE(
        IsCheckedContainerV<Container>, "CT-002",
        "Debug/prototype code must use checked ftl::sf containers: "
        "ftl::sf::vector<T>, ftl::sf::String, ftl::sf::Deque<T>, ftl::sf::List<T>, "
        "ftl::sf::HashMap<K,V>, ftl::sf::Optional<T> (or ftl::sf::mt wrappers / "
        "ftl::sf::Locked<T> when shared). Plain core ftl::vector<T>/ftl::string "
        "skip bounds checks and diagnostics.",
        "Debug/прототипный код должен использовать проверяемые ftl::sf-контейнеры: "
        "ftl::sf::vector<T>, ftl::sf::String, ftl::sf::Deque<T>, ftl::sf::List<T>, "
        "ftl::sf::HashMap<K,V>, ftl::sf::Optional<T> (или ftl::sf::mt-обёртки / "
        "ftl::sf::Locked<T> для общего доступа). Обычные core ftl::vector<T>/"
        "ftl::string пропускают проверки границ и диагностику.");
}

template <typename T>
struct RequireCheckedContainerCheck {
    static constexpr bool value = IsCheckedContainerV<T>;
    SF_STATIC_REQUIRE(
        value, "CT-002",
        "Use checked ftl::sf::vector<T>/ftl::sf::String/... instead of plain "
        "core ftl::vector<T>; use ftl::sf::Locked<T> or ftl::sf::mt wrappers "
        "for shared containers.",
        "Используй проверяемые ftl::sf::vector<T>/ftl::sf::String/... вместо "
        "обычных core ftl::vector<T>; для общего доступа — ftl::sf::Locked<T> "
        "или ftl::sf::mt-обёртки.");
};

// Network packet codecs must use the ftl::nw layer, not raw byte structs.
// Пакетные кодеки сети должны использовать слой ftl::nw, а не сырые байты.
template <typename Codec>
constexpr void RequirePacketCodec() noexcept {
    SF_STATIC_REQUIRE(
        IsPacketCodecV<Codec>, "NW-001",
        "Packets must use the ftl::nw packet codec layer: ftl::nw::EncryptedCodec, "
        "ftl::nw::PlainCodec, ftl::nw::WirePipeline or ftl::nw::Connection. "
        "Raw network bytes, ftl::sf::net::ByteReader/ByteWriter and hand-rolled "
        "framing are unsafe and not a packet codec.",
        "Пакеты должны использовать слой кодека ftl::nw: ftl::nw::EncryptedCodec, "
        "ftl::nw::PlainCodec, ftl::nw::WirePipeline или ftl::nw::Connection. "
        "Сырые байты сети, ftl::sf::net::ByteReader/ByteWriter и ручной framing "
        "небезопасны и не являются пакетным кодеком.");
}

template <typename T>
struct RequirePacketCodecCheck {
    static constexpr bool value = IsPacketCodecV<T>;
    SF_STATIC_REQUIRE(
        value, "NW-001",
        "Use ftl::nw::EncryptedCodec / ftl::nw::PlainCodec / ftl::nw::WirePipeline "
        "(ftl::nw::Connection) instead of raw network bytes.",
        "Используй ftl::nw::EncryptedCodec / ftl::nw::PlainCodec / "
        "ftl::nw::WirePipeline (ftl::nw::Connection) вместо сырых байтов сети.");
};

// Portable OS code must use ftl::os; raw platform code must use ftl::nt.
// Переносимый код ОС использует ftl::os; сырой платформенный — ftl::nt.
template <typename Layer>
constexpr void RequireNativeLayer() noexcept {
    SF_STATIC_REQUIRE(
        IsNativeLayerV<Layer>, "OS-001",
        "OS/native code must go through ftl::os (portable: ftl::os::Process, "
        "ftl::os::Pipe, ftl::os::DynamicLibrary, ftl::os::MemoryRegion) or "
        "ftl::nt (explicit native backend: ftl::nt::Mapping, ftl::nt::Futex, "
        "ftl::nt::Mutex, ftl::nt::NativeAllocator), never raw CRT/POSIX calls.",
        "Код ОС/native должен идти через ftl::os (переносимо: ftl::os::Process, "
        "ftl::os::Pipe, ftl::os::DynamicLibrary, ftl::os::MemoryRegion) или "
        "ftl::nt (явный нативный бэкенд: ftl::nt::Mapping, ftl::nt::Futex, "
        "ftl::nt::Mutex, ftl::nt::NativeAllocator), а не напрямую CRT/POSIX.");
}

template <typename T>
struct RequireNativeLayerCheck {
    static constexpr bool value = IsNativeLayerV<T>;
    SF_STATIC_REQUIRE(
        value, "OS-001",
        "Use ftl::os for portable OS code and ftl::nt for explicit native code.",
        "Используй ftl::os для переносимого кода ОС и ftl::nt для явного native-кода.");
};

// Math SIMD batches use ftl::ma::Simd runtime dispatch with scalar/avx2 backends.
// SIMD-батчи математики используют ftl::ma::Simd, scalar и avx2.
template <typename Batch>
constexpr void RequireMathSimdLayer() noexcept {
    SF_STATIC_REQUIRE(
        IsMathSimdTypeV<Batch>, "MA-001",
        "Math SIMD work must use ftl::ma batch types with ftl::ma::Simd runtime "
        "dispatch; use ftl::ma::scalar for portable fallback and ftl::ma::avx2 "
        "only after Available()/HasAvx2(). AVX-512 is not supported.",
        "SIMD-математика должна использовать батчи ftl::ma с runtime-диспетчером "
        "ftl::ma::Simd; ftl::ma::scalar — переносимый фолбэк, ftl::ma::avx2 — "
        "только после Available()/HasAvx2(). AVX-512 не поддерживается.");
}

template <typename Allocator>
constexpr void RequireAllocatorLayer() noexcept {
    SF_STATIC_REQUIRE(
        IsAllocatorTypeV<Allocator>, "ALLOC-001",
        "Use ftl::mt::alloc/ftl::Heap (core) or ftl::sf::Allocator<T>/"
        "ftl::sf::AllocBytes (SF checked/Hard), never new/delete/malloc.",
        "Используй ftl::mt::alloc/ftl::Heap (core) или ftl::sf::Allocator<T>/"
        "ftl::sf::AllocBytes (SF проверяемый/Hard), а не new/delete/malloc.");
}

// A callable submitted to an executor must be invocable without exceptions.
// Передаваемый в executor callable должен вызываться без исключений.
template <typename Fn, typename... Args>
constexpr void RequireNoexceptCallable() noexcept {
    SF_STATIC_REQUIRE(
        (ftl::IsInvocableV<Fn, Args...>), "MT-002",
        "Callable is not invocable with the provided arguments; check the lambda signature.",
        "Callable нельзя вызвать с переданными аргументами; проверь сигнатуру лямбды.");
    SF_STATIC_REQUIRE(
        (ftl::IsNothrowInvocableV<Fn, Args...>), "MT-003",
        "Callable may throw but SF is built with -fno-exceptions; mark it noexcept and handle errors explicitly.",
        "Callable может бросить исключение, но SF собран с -fno-exceptions; пометь его noexcept и обрабатывай ошибки явно.");
}

// ---------------------------------------------------------------------------
// Debug-only cross-thread owner guard for SF checked containers
// ---------------------------------------------------------------------------
#ifndef NDEBUG
namespace detail {

enum class DebugContainerKind : u8 {
    Vector = 0,
    Deque = 1,
    List = 2,
    HashMap = 3,
    Optional = 4
};

using DebugCrossThreadHook = void (*)(const void* object,
                                      DebugContainerKind kind,
                                      const char* operation) noexcept;

inline DebugCrossThreadHook gDebugCrossThreadHook = nullptr;

struct DebugThreadOwner {
    uptr Owner = 0;

    DebugThreadOwner() noexcept : Owner(::ftl::core_detail::DebugThreadToken()) {}

    bool IsForeign() const noexcept {
        if (Owner == 0 || ::ftl::core_detail::DebugOwnerBypassDepth() != 0) {
            return false;
        }
        return Owner != ::ftl::core_detail::DebugThreadToken();
    }

    void Touch(const void* object, DebugContainerKind kind,
               const char* operation) const noexcept {
        if (!IsForeign()) {
            return;
        }
        DebugCrossThreadHook hook =
#if defined(__GNUC__) || defined(__clang__)
            __atomic_load_n(&gDebugCrossThreadHook, __ATOMIC_ACQUIRE);
#else
            gDebugCrossThreadHook;
#endif
        if (hook != nullptr) {
            hook(object, kind, operation);
        }
    }

    void Claim() noexcept { Owner = ::ftl::core_detail::DebugThreadToken(); }
    void Forget() noexcept { Owner = 0; }
    void Swap(DebugThreadOwner& other) noexcept {
        const uptr temporary = Owner;
        Owner = other.Owner;
        other.Owner = temporary;
    }
};

using DebugOwnerBypassScope = ::ftl::core_detail::DebugOwnerBypassScope;

template <typename T, typename = void>
struct HasDebugDetachOwner : ftl::FalseType {};
template <typename T>
struct HasDebugDetachOwner<
    T, ftl::VoidT<decltype(ftl::DeclVal<T&>().DebugDetachOwner())>>
    : ftl::TrueType {};

template <typename T>
inline void DebugDetachIfGuarded(T& value) noexcept {
    if constexpr (HasDebugDetachOwner<T>::value) {
        value.DebugDetachOwner();
    }
}

} // namespace detail
#endif

} // namespace ftl::sf

#ifndef NDEBUG
#define FTL_SF_DEBUG_OWNER_FIELD ::ftl::sf::detail::DebugThreadOwner debugOwner_{};
#define FTL_SF_DEBUG_TOUCH(kind, operation) \
    debugOwner_.Touch(this, ::ftl::sf::detail::DebugContainerKind::kind, \
                      (operation))
#define FTL_SF_DEBUG_TAKE(other) (other).debugOwner_.Claim()
#define FTL_SF_DEBUG_CLAIM() debugOwner_.Claim()
#define FTL_SF_DEBUG_FORGET() debugOwner_.Forget()
#define FTL_SF_DEBUG_SWAP(other) debugOwner_.Swap((other).debugOwner_)
#define FTL_SF_DEBUG_BYPASS() \
    ::ftl::sf::detail::DebugOwnerBypassScope debugBypassScope_
#else
#define FTL_SF_DEBUG_OWNER_FIELD
#define FTL_SF_DEBUG_TOUCH(kind, operation) ((void)(operation))
#define FTL_SF_DEBUG_TAKE(other) ((void)(other))
#define FTL_SF_DEBUG_CLAIM() ((void)0)
#define FTL_SF_DEBUG_FORGET() ((void)0)
#define FTL_SF_DEBUG_SWAP(other) ((void)(other))
#define FTL_SF_DEBUG_BYPASS() ((void)0)
#endif

// Explicit compile-time assertions usable in user code and in SF headers.
// Явные проверки времени компиляции для пользовательского кода и SF.
#define SF_IS_MT_SAFE_V(...) ::ftl::sf::IsMtSafeContainerV<__VA_ARGS__>
#define SF_IS_THREAD_SAFE_V(...) ::ftl::sf::IsMtSafeContainerV<__VA_ARGS__>
#define SF_IS_SF_CONTAINER_V(...) ::ftl::sf::IsSfContainerV<__VA_ARGS__>
#define SF_IS_CHECKED_CONTAINER_V(...) ::ftl::sf::IsCheckedContainerV<__VA_ARGS__>
#define SF_IS_PACKET_CODEC_V(...) ::ftl::sf::IsPacketCodecV<__VA_ARGS__>
#define SF_IS_NATIVE_LAYER_V(...) ::ftl::sf::IsNativeLayerV<__VA_ARGS__>

#define SF_REQUIRE_MT_CONTAINER(...) \
    static_assert(::ftl::sf::IsMtSafeContainerV<__VA_ARGS__>, \
        "SF-MT-001. EN: shared container must be a synchronized ftl::sf::mt container: " \
        "ftl::sf::mt::vector<T>, ftl::sf::mt::HashMap<K,V>, ftl::sf::mt::String or " \
        "ftl::sf::Locked<T> (ftl::sf::mt::Locked<T>). Plain core ftl::vector<T> and " \
        "checked ftl::sf::vector<T> are NOT thread-safe. " \
        "RU: общий контейнер должен быть синхронизированным ftl::sf::mt-контейнером: " \
        "ftl::sf::mt::vector<T>, ftl::sf::mt::HashMap<K,V>, ftl::sf::mt::String или " \
        "ftl::sf::Locked<T> (ftl::sf::mt::Locked<T>). Обычные core ftl::vector<T> и " \
        "проверяемые ftl::sf::vector<T> НЕ потокобезопасны.")

#define SF_REQUIRE_SF_CONTAINER(...) \
    static_assert(::ftl::sf::IsSfContainerV<__VA_ARGS__>, \
        "SF-CT-001. EN: use an allocator-backed ftl::sf checked container " \
        "(ftl::sf::vector<T>/ftl::sf::String/...) instead of a std container or " \
        "plain core ftl::vector<T> in hot debug paths. " \
        "RU: используй проверяемый ftl::sf-контейнер на аллокаторе " \
        "(ftl::sf::vector<T>/ftl::sf::String/...) вместо std-контейнера или " \
        "обычного core ftl::vector<T> на горячих debug-путях.")

#define SF_REQUIRE_CHECKED_CONTAINER(...) \
    static_assert(::ftl::sf::IsCheckedContainerV<__VA_ARGS__>, \
        "SF-CT-002. EN: use a checked ftl::sf container " \
        "(ftl::sf::vector<T>, ftl::sf::String, ftl::sf::HashMap<K,V>, ...) or an " \
        "ftl::sf::mt wrapper / ftl::sf::Locked<T>; plain core ftl::vector<T> skips " \
        "bounds checks and diagnostics. " \
        "RU: используй проверяемый ftl::sf-контейнер (ftl::sf::vector<T>, " \
        "ftl::sf::String, ftl::sf::HashMap<K,V>, ...) или обёртку ftl::sf::mt / " \
        "ftl::sf::Locked<T>; обычный core ftl::vector<T> пропускает проверки границ " \
        "и диагностику.")

#define SF_REQUIRE_PACKET_CODEC(...) \
    static_assert(::ftl::sf::IsPacketCodecV<__VA_ARGS__>, \
        "SF-NW-001. EN: packets must use the ftl::nw codec layer " \
        "(ftl::nw::EncryptedCodec, ftl::nw::PlainCodec, ftl::nw::WirePipeline, " \
        "ftl::nw::Connection), not raw network bytes or hand-rolled framing. " \
        "RU: пакеты должны использовать слой кодека ftl::nw " \
        "(ftl::nw::EncryptedCodec, ftl::nw::PlainCodec, ftl::nw::WirePipeline, " \
        "ftl::nw::Connection), а не сырые байты сети или ручной framing.")

#define SF_REQUIRE_NATIVE_LAYER(...) \
    static_assert(::ftl::sf::IsNativeLayerV<__VA_ARGS__>, \
        "SF-OS-001. EN: OS/native code must use ftl::os (portable) or ftl::nt " \
        "(explicit native backend), never raw CRT/POSIX/Win32 calls. " \
        "RU: код ОС/native должен использовать ftl::os (переносимо) или ftl::nt " \
        "(явный нативный бэкенд), а не прямые вызовы CRT/POSIX/Win32.")

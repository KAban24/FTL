#pragma once

// SF layer/namespace advisor: bilingual EN/RU guidance for choosing the right
// FTL module family and namespace (core vs SF vs mt vs nw/ma/os/nt).
// Советчик слоёв/пространств имён SF: двуязычные подсказки EN/RU о выборе
// правильного семейства модулей и namespace (core/SF/mt/nw/ma/os/nt).
//
// Debug builds install cross-thread container hooks and emit one warning per
// module category; Release builds compile the hooks and Hint() out completely.
// Debug-сборки ставят хуки межпоточного доступа и печатают одно предупреждение
// на категорию; Release полностью вырезает хуки и Hint().

#include "config.hpp"
#include "diagnostics.hpp"
#include "checks.hpp"
#include "forensics.hpp"
#include "types.hpp"

namespace ftl::sf {

// Convenience alias matching the documented ftl::sf::Locked<T> spelling.
// Псевдоним для документированного написания ftl::sf::Locked<T>.
template <typename T>
using Locked = mt::Locked<T>;

namespace advice {

enum class Module : u8 {
    Containers = 0,
    Strings = 1,
    Pointers = 2,
    Parallel = 3,
    Network = 4,
    PacketCodec = 5,
    Crypto = 6,
    OsNative = 7,
    MathSimd = 8,
    Allocator = 9,
    FileSystem = 10,
    CoreSafety = 11,
    Count = 12,
    Net = Network,
    Nw = PacketCodec,
    Os = OsNative,
    Math = MathSimd,
    Alloc = Allocator,
    Filesystem = FileSystem,
    Core = CoreSafety
};

using Category = Module;
using LayerCategory = Module;

enum class Layer : u8 {
    Unknown = 0,
    CoreContainer = 1,
    SfCheckedContainer = 2,
    SfMtContainer = 3,
    CoreNetwork = 4,
    SfNetwork = 5,
    PacketCodec = 6,
    Crypto = 7,
    Os = 8,
    Native = 9,
    MathScalar = 10,
    MathAvx2 = 11,
    MathSimd = 12,
    AllocatorMt = 13,
    AllocatorSf = 14,
    AllocatorHard = 15,
    FileSystem = 16,
    Console = 17,
    SchedulerSf = 18,
    ParallelCore = 19
};

struct ModuleAdvice {
    Module module;
    const char* key;
    const char* id;
    const char* summaryEn;
    const char* summaryRu;
    const char* adviceEn;
    const char* adviceRu;

    constexpr const char* En() const noexcept { return summaryEn; }
    constexpr const char* Ru() const noexcept { return summaryRu; }
    constexpr const char* WhyEn() const noexcept { return summaryEn; }
    constexpr const char* WhyRu() const noexcept { return summaryRu; }
    constexpr const char* RecommendedEn() const noexcept { return adviceEn; }
    constexpr const char* RecommendedRu() const noexcept { return adviceRu; }
};

inline constexpr ModuleAdvice kModuleAdvice[] = {
    {Module::Containers, "containers", "SF-LAYER-01",
     "Container layer mismatch: plain core ftl::vector/ftl::deque/ftl::list/"
     "ftl::hashMap/ftl::optional and checked ftl::sf::vector/ftl::sf::Deque/"
     "ftl::sf::List/ftl::sf::HashMap/ftl::sf::Optional are NOT synchronized; "
     "sharing them across threads causes data races. Cross-thread access to a "
     "plain container was detected in Debug.",
     "Неверный слой контейнера: обычные core ftl::vector/ftl::deque/ftl::list/"
     "ftl::hashMap/ftl::optional и проверяемые ftl::sf::vector/ftl::sf::Deque/"
     "ftl::sf::List/ftl::sf::HashMap/ftl::sf::Optional НЕ синхронизированы; "
     "общий доступ из потоков даёт гонку данных. В Debug обнаружен доступ к "
     "обычному контейнеру из другого потока.",
     "Use ftl::sf::mt::vector<T> (locked wrapper) or ftl::sf::Locked<T> (alias "
     "ftl::sf::mt::Locked<T>) for data shared between threads; use "
     "ftl::sf::mt::hashMap<K,V> for shared maps and ftl::sf::Locked<...> for "
     "deque/list/optional, or synchronize with ftl::mt::Mutex. Core ftl::vector<T> "
     "is release-only and unsynchronized; checked ftl::sf::vector<T> is "
     "bounds-checked but still NOT thread-safe; ftl::sf::mt::vector<T> wraps it "
     "with a lock. For single-threaded debug code use ftl::sf::vector<T> instead "
     "of plain ftl::vector<T>.",
     "Для общих между потоками данных используй ftl::sf::mt::vector<T> (обёртка "
     "с блокировкой) или ftl::sf::Locked<T> (псевдоним ftl::sf::mt::Locked<T>); "
     "для общих таблиц — ftl::sf::mt::hashMap<K,V>, для deque/list/optional — "
     "ftl::sf::Locked<...> или синхронизацию через ftl::mt::Mutex. Core "
     "ftl::vector<T> — только релизное ядро без синхронизации; проверяемый "
     "ftl::sf::vector<T> проверяет границы, но НЕ потокобезопасен; "
     "ftl::sf::mt::vector<T> оборачивает его блокировкой. В однопоточном "
     "debug-коде используй ftl::sf::vector<T> вместо ftl::vector<T>."},
    {Module::Strings, "strings", "SF-LAYER-02",
     "String layer mismatch: plain ftl::string (16-byte core SSO) and checked "
     "ftl::sf::String (16-byte SSO) are NOT synchronized; sharing them across "
     "threads causes data races.",
     "Неверный слой строки: обычная ftl::string (16-байтный core SSO) и "
     "проверяемая ftl::sf::String (16-байтный SSO) НЕ синхронизированы; общий "
     "доступ из потоков даёт гонку данных.",
     "Use ftl::sf::mt::String for shared strings (32-byte locked wrapper) or "
     "ftl::sf::Locked<ftl::sf::String> / ftl::sf::Locked<ftl::string>. Prefer "
     "checked ftl::sf::String over core ftl::string in debug/prototype code; "
     "use ftl::string only on the release core path with external synchronization.",
     "Для общих строк используй ftl::sf::mt::String (32-байтная обёртка с "
     "блокировкой) или ftl::sf::Locked<ftl::sf::String> / "
     "ftl::sf::Locked<ftl::string>. В debug/прототипе выбирай проверяемую "
     "ftl::sf::String вместо core ftl::string; ftl::string — только в релизном "
     "ядре с внешней синхронизацией."},
    {Module::Pointers, "pointers", "SF-LAYER-03",
     "Pointer layer mismatch: sharedPtr/weakPtr reference-count control blocks "
     "are atomic, but the pointee object is NOT synchronized; plain uniquePtr/"
     "sharedPtr and checked ftl::sf::SharedPtr/WeakPtr do not make shared data "
     "thread-safe.",
     "Неверный слой указателей: контрольный блок счётчика sharedPtr/weakPtr "
     "атомарен, но сам объект НЕ синхронизирован; обычные uniquePtr/sharedPtr и "
     "проверяемые ftl::sf::SharedPtr/WeakPtr не делают общие данные "
     "потокобезопасными.",
     "Use checked ftl::sf::SharedPtr<T>/ftl::sf::WeakPtr<T>/ftl::sf::UniquePtr<T> "
     "on the SF debug path (allocator-backed, null-checked) and ftl::sharedPtr<T>/"
     "ftl::weakPtr<T>/ftl::uniquePtr<T> only for release core ownership. Protect "
     "shared pointee access with ftl::sf::Locked<T> or ftl::sf::mt::vector<T>; "
     "check pointers for null before use.",
     "В debug/SF используй проверяемые ftl::sf::SharedPtr<T>/ftl::sf::WeakPtr<T>/"
     "ftl::sf::UniquePtr<T> (на аллокаторе, с проверкой null), а ftl::sharedPtr<T>/"
     "ftl::weakPtr<T>/ftl::uniquePtr<T> — только для владения в релизном ядре. "
     "Доступ к общему объекту защищай через ftl::sf::Locked<T> или "
     "ftl::sf::mt::vector<T>; проверяй указатели на null."},
    {Module::Parallel, "parallel", "SF-LAYER-04",
     "Parallel/threading layer mismatch: callbacks submitted to executors or "
     "schedulers run on worker threads; capturing plain/core containers or "
     "unsynchronized state causes data races.",
     "Неверный слой параллельности: задачи в executor/Scheduler выполняются в "
     "рабочих потоках; захват обычных/core-контейнеров или несинхронизированного "
     "состояния даёт гонки данных.",
     "Use ftl::sf::Scheduler (bounded SF worker pool) or core ftl::mt::Executor / "
     "ftl::mt::TaskGroup / ftl::mt::Pipeline / ftl::mt::Thread; keep callables "
     "noexcept; share state only through ftl::sf::mt::vector<T>, "
     "ftl::sf::mt::hashMap<K,V>, ftl::sf::mt::String or ftl::sf::Locked<T> and "
     "ftl::mt::Mutex/Atomic. Check with SF_REQUIRE_MT_CONTAINER and "
     "RequireNoexceptCallable.",
     "Используй ftl::sf::Scheduler (пул SF с ограниченной очередью) или core "
     "ftl::mt::Executor / ftl::mt::TaskGroup / ftl::mt::Pipeline / "
     "ftl::mt::Thread; callable должны быть noexcept; общее состояние — только "
     "через ftl::sf::mt::vector<T>, ftl::sf::mt::hashMap<K,V>, "
     "ftl::sf::mt::String или ftl::sf::Locked<T> и ftl::mt::Mutex/Atomic. "
     "Проверяй через SF_REQUIRE_MT_CONTAINER и RequireNoexceptCallable."},
    {Module::Network, "network", "SF-LAYER-05",
     "Network layer mismatch: ftl::net (core) and ftl::sf::net (SF) sockets and "
     "buffers operate on raw bytes and are not an application protocol; parsing "
     "raw network bytes or trusting peer lengths is unsafe.",
     "Неверный сетевой слой: сокеты и буферы ftl::net (core) и ftl::sf::net (SF) "
     "работают с сырыми байтами и не являются прикладным протоколом; разбор "
     "сырых байтов и доверие длинам от пира небезопасны.",
     "Use ftl::sf::net::Socket/TcpStream/TcpListener/UdpSocket/Connection/"
     "HighloadServer and ftl::sf::net::BufferPool/ByteReader/ByteWriter/"
     "FrameDecoder only as checked transport primitives; encode/decode packets "
     "with ftl::nw::EncryptedCodec or ftl::nw::PlainCodec via "
     "ftl::nw::WirePipeline / ftl::nw::Connection. Core ftl::net::Socket is "
     "release-only; never hand-roll framing or read raw bytes as packets.",
     "Используй ftl::sf::net::Socket/TcpStream/TcpListener/UdpSocket/Connection/"
     "HighloadServer и ftl::sf::net::BufferPool/ByteReader/ByteWriter/"
     "FrameDecoder только как проверяемые транспортные примитивы; пакеты "
     "кодируй/декодируй через ftl::nw::EncryptedCodec или ftl::nw::PlainCodec в "
     "ftl::nw::WirePipeline / ftl::nw::Connection. Core ftl::net::Socket — только "
     "релиз; не пиши framing вручную и не читай сырые байты как пакеты."},
    {Module::PacketCodec, "packetcodec", "SF-LAYER-06",
     "Packet codec layer mismatch: raw network bytes/ByteReader/ByteWriter are "
     "not a packet protocol; a length or type from the network must never be "
     "trusted, and hand-rolled framing breaks bounds, replay and authentication "
     "guarantees.",
     "Неверный слой пакетного кодека: сырые байты сети/ByteReader/ByteWriter — не "
     "протокол пакетов; длине или типу из сети нельзя доверять, а ручной "
     "framing ломает проверки границ, replay и аутентификацию.",
     "Use ftl::nw::EncryptedCodec (ChaCha20-Poly1305 AEAD, monotonic sequence, "
     "replay window) or ftl::nw::PlainCodec through ftl::nw::WirePipeline and "
     "ftl::nw::Connection; define packets with ftl::nw::PacketHeader/Encode/Decode "
     "contracts. Use ftl::sf::net::ByteSpan/ByteReader/ByteWriter only below the "
     "ftl::nw boundary.",
     "Используй ftl::nw::EncryptedCodec (AEAD ChaCha20-Poly1305, монотонная "
     "последовательность, replay-окно) или ftl::nw::PlainCodec через "
     "ftl::nw::WirePipeline и ftl::nw::Connection; описывай пакеты контрактами "
     "ftl::nw::PacketHeader/Encode/Decode. ftl::sf::net::ByteSpan/ByteReader/"
     "ByteWriter — только ниже границы ftl::nw."},
    {Module::Crypto, "crypto", "SF-LAYER-07",
     "Crypto layer mismatch: raw crypto primitives (ftl::sf::Sha256, "
     "ftl::sf::ChaCha20Poly1305, ftl::sf::AesGcm, ftl::sf::Blake3, "
     "ftl::sf::SecureRandom and ftl::crypto aliases) are low-level building "
     "blocks; reusing nonces/keys or hand-assembling packets is unsafe.",
     "Неверный крипто-слой: сырые примитивы (ftl::sf::Sha256, "
     "ftl::sf::ChaCha20Poly1305, ftl::sf::AesGcm, ftl::sf::Blake3, "
     "ftl::sf::SecureRandom и псевдонимы ftl::crypto) — низкоуровневые кирпичики; "
     "повторное использование nonce/ключей или ручная сборка пакетов небезопасны.",
     "Use the ftl::crypto facade (ftl::crypto::Sha256, ftl::crypto::ChaCha20Poly1305, "
     "ftl::crypto::AesGcm, ftl::crypto::Blake3, ftl::crypto::SecureRandom, "
     "ftl::crypto::ConstantTimeEqual) for application hashing/AEAD/random; for "
     "wire packets use ftl::nw::EncryptedCodec instead of ad-hoc crypto; use "
     "ftl::sf::Sha256/ftl::sf::ChaCha20Poly1305 primitives only as the underlying SF "
     "implementation.",
     "В прикладном коде используй фасад ftl::crypto (ftl::crypto::Sha256, "
     "ftl::crypto::ChaCha20Poly1305, ftl::crypto::AesGcm, ftl::crypto::Blake3, "
     "ftl::crypto::SecureRandom, ftl::crypto::ConstantTimeEqual) для хешей/AEAD/"
     "случайности; для сетевых пакетов — ftl::nw::EncryptedCodec вместо "
     "самодельной криптографии; ftl::sf::Sha256/ftl::sf::ChaCha20Poly1305 — только "
     "нижний слой SF."},
    {Module::OsNative, "osnative", "SF-LAYER-08",
     "OS/native layer mismatch: raw platform calls, CRT or direct syscalls "
     "bypass ftl::os error handling, resource cleanup and portability; ftl::os "
     "and ftl::nt must not be mixed without a platform boundary.",
     "Неверный слой ОС/native: сырые вызовы платформы, CRT или прямые syscall "
     "обходят обработку ошибок, освобождение ресурсов и переносимость ftl::os; "
     "ftl::os и ftl::nt нельзя смешивать без платформенной границы.",
     "Use ftl::os (ftl::os::Process, ftl::os::Pipe, ftl::os::DynamicLibrary, "
     "ftl::os::MemoryRegion, ftl::os::Error/Result) in portable code; use ftl::nt "
     "(ftl::nt::Mapping, ftl::nt::Futex, ftl::nt::Mutex, ftl::nt::NativeAllocator, "
     "raw Linux/POSIX/Win32 syscalls) only in an explicit native backend; do not "
     "call CRT/POSIX directly. For files use ftl::fs, for console ftl::console.",
     "В переносимом коде используй ftl::os (ftl::os::Process, ftl::os::Pipe, "
     "ftl::os::DynamicLibrary, ftl::os::MemoryRegion, ftl::os::Error/Result); "
     "ftl::nt (ftl::nt::Mapping, ftl::nt::Futex, ftl::nt::Mutex, "
     "ftl::nt::NativeAllocator, сырые Linux/POSIX/Win32 syscall) — только в явном "
     "нативном бэкенде; не вызывай CRT/POSIX напрямую. Файлы — ftl::fs, "
     "консоль — ftl::console."},
    {Module::MathSimd, "mathsimd", "SF-LAYER-09",
     "Math/SIMD layer mismatch: calling AVX2 kernels unconditionally or mixing "
     "scalar/AVX2 code without a runtime check can crash on CPUs without AVX2 or "
     "produce inconsistent results; AVX-512 is not supported.",
     "Неверный слой математики/SIMD: безусловный вызов AVX2-ядер или смешивание "
     "scalar/AVX2 без runtime-проверки падает на CPU без AVX2 или даёт разные "
     "результаты; AVX-512 не поддерживается.",
     "Use ftl::ma::Simd runtime dispatch (ftl::ma::Simd::Dot/Cross/Normalize/"
     "TransformPoints/Mat4Multiply), ftl::ma::scalar (or ftl::ma::Simd::Scalar) "
     "for portable fallbacks, and ftl::ma::avx2 (or ftl::ma::Simd::Avx2) only "
     "after ftl::ma::Simd::Avx2::Available()/HasAvx2(); tails stay scalar and "
     "SIMD width is at most 256-bit.",
     "Используй runtime-диспетчер ftl::ma::Simd (ftl::ma::Simd::Dot/Cross/"
     "Normalize/TransformPoints/Mat4Multiply), ftl::ma::scalar (или "
     "ftl::ma::Simd::Scalar) для переносимого фолбэка и ftl::ma::avx2 (или "
     "ftl::ma::Simd::Avx2) только после ftl::ma::Simd::Avx2::Available()/"
     "HasAvx2(); хвосты — scalar, ширина SIMD не более 256 бит."},
    {Module::Allocator, "allocator", "SF-LAYER-10",
     "Allocator layer mismatch: raw new/delete/malloc, mixing ftl::Heap with "
     "ftl::mt::alloc, or freeing SF Hard pointers through the wrong API breaks "
     "ownership, canaries, alignment and leak checks; ftl::Heap instances are "
     "not internally locked for shared use.",
     "Неверный слой аллокатора: сырые new/delete/malloc, смешивание ftl::Heap с "
     "ftl::mt::alloc или освобождение SF Hard-указателей через чужой API ломает "
     "владение, канарейки, выравнивание и проверки утечек; ftl::Heap не имеет "
     "внутренней блокировки для общего использования.",
     "Use ftl::mt::alloc/dealloc/realloc (thread-safe core allocator) for core "
     "code, ftl::sf::AllocBytes/AllocArray/FreeBytes/FreeArray/NewObject/"
     "DeleteObject (or ftl::sf::Allocator<T>) for checked SF allocations, and "
     "Hard tier headers/canaries/live registry in Debug; never mix FreeBytes with "
     "ftl::mt::dealloc or use new/delete/malloc.",
     "Используй ftl::mt::alloc/dealloc/realloc (потокобезопасный core-аллокатор) "
     "в ядре, ftl::sf::AllocBytes/AllocArray/FreeBytes/FreeArray/NewObject/"
     "DeleteObject (или ftl::sf::Allocator<T>) для проверяемых SF-выделений и "
     "Hard-заголовки/канарейки/реестр в Debug; не смешивай FreeBytes с "
     "ftl::mt::dealloc и не используй new/delete/malloc."},
    {Module::FileSystem, "filesystem", "SF-LAYER-11",
     "Filesystem/mmap/console layer mismatch: raw CRT/POSIX file calls, "
     "mmap/munmap or write/read bypass ftl::fs/ftl::console error handling, RAII "
     "close/unmap and checked paths.",
     "Неверный слой файлов/mmaps/консоли: сырые CRT/POSIX вызовы файлов, "
     "mmap/munmap или write/read обходят обработку ошибок ftl::fs/ftl::console, "
     "RAII-закрытие/unmap и проверяемые пути.",
     "Use ftl::fs::Path/File/FileSystem for files and ftl::fs::MappedFile for "
     "memory maps; use ftl::console::ConsoleOutput/ftl::console::ConsoleInput/"
     "ftl::console::PrintStream (or ftl::console::print) for console I/O; use "
     "ftl::os for OS process/environment/terminal operations and ftl::nt only for "
     "explicit native backends.",
     "Для файлов используй ftl::fs::Path/File/FileSystem, для отображений памяти — "
     "ftl::fs::MappedFile; для консольного ввода-вывода — ftl::console::"
     "ConsoleOutput/ftl::console::ConsoleInput/ftl::console::PrintStream (или "
     "ftl::console::print); для процессов/окружения/терминала — ftl::os, ftl::nt — "
     "только явный нативный бэкенд."},
    {Module::CoreSafety, "coresafety", "SF-LAYER-12",
     "Core vs SF layer mismatch: ftl.hpp / ftl_core is the release-only path with "
     "no SF checks or diagnostics; ftl_sf.hpp / ftl (SF) is the optional Debug "
     "checked/soft-containment layer. Plain core containers in Debug skip bounds/"
     "diagnostics; SF types in release hot paths add checking overhead.",
     "Несовпадение слоёв core и SF: ftl.hpp / ftl_core — релизный путь без "
     "SF-проверок и диагностики; ftl_sf.hpp / ftl (SF) — опциональный Debug-слой "
     "проверок и мягкого удержания. Обычные core-контейнеры в Debug пропускают "
     "проверки границ/диагностику, а SF-типы в горячем релизном пути добавляют "
     "накладные расходы.",
     "Include ftl_sf.hpp and link ftl for checked ftl::sf::vector<T>/"
     "ftl::sf::String/contracts/diagnostics; use ftl::sf::mt::vector<T> or "
     "ftl::sf::Locked<T> for shared state; keep ftl.hpp/ftl_core and "
     "ftl::vector<T> for a zero-check release core. Use SF_REQUIRE_MT_CONTAINER, "
     "SF_REQUIRE_CHECKED_CONTAINER, SF_REQUIRE_PACKET_CODEC, "
     "SF_REQUIRE_NATIVE_LAYER and SF_ADVISE_LAYER to enforce layering.",
     "Подключай ftl_sf.hpp и линкуй ftl для проверяемых ftl::sf::vector<T>/"
     "ftl::sf::String/контрактов/диагностики; для общего состояния — "
     "ftl::sf::mt::vector<T> или ftl::sf::Locked<T>; ftl.hpp/ftl_core и "
     "ftl::vector<T> оставляй для релизного ядра без проверок. Используй "
     "SF_REQUIRE_MT_CONTAINER, SF_REQUIRE_CHECKED_CONTAINER, "
     "SF_REQUIRE_PACKET_CODEC, SF_REQUIRE_NATIVE_LAYER и SF_ADVISE_LAYER для "
     "контроля слоёв."}
};

inline constexpr usize kModuleCount =
    sizeof(kModuleAdvice) / sizeof(kModuleAdvice[0]);

constexpr usize ModuleCount() noexcept { return kModuleCount; }

constexpr const ModuleAdvice& AdviceFor(Module module) noexcept {
    const usize index = static_cast<usize>(module);
    return kModuleAdvice[index < kModuleCount ? index : 0u];
}

constexpr const char* ModuleKey(Module module) noexcept {
    return AdviceFor(module).key;
}

constexpr const char* ModuleHintId(Module module) noexcept {
    return AdviceFor(module).id;
}

constexpr const char* RecommendedNamespace(Module module) noexcept {
    return AdviceFor(module).adviceEn;
}

constexpr const char* RecommendedNamespaceRu(Module module) noexcept {
    return AdviceFor(module).adviceRu;
}

constexpr const char* ModuleSummaryEn(Module module) noexcept {
    return AdviceFor(module).summaryEn;
}

constexpr const char* ModuleSummaryRu(Module module) noexcept {
    return AdviceFor(module).summaryRu;
}

// Exact namespace/type recommendations per layer.
// Точные рекомендации namespace/типов по слою.
constexpr const char* LayerNamespace(Layer layer) noexcept {
    switch (layer) {
        case Layer::CoreContainer: return "ftl::vector<T> (core; use ftl::sf::vector<T> / ftl::sf::mt::vector<T>)";
        case Layer::SfCheckedContainer: return "ftl::sf::vector<T>/ftl::sf::String";
        case Layer::SfMtContainer: return "ftl::sf::mt::vector<T>/ftl::Locked<T>";
        case Layer::CoreNetwork: return "ftl::net::Socket (core)";
        case Layer::SfNetwork: return "ftl::sf::net::Socket";
        case Layer::PacketCodec: return "ftl::nw::EncryptedCodec";
        case Layer::Crypto: return "ftl::crypto::Sha256/ftl::nw::EncryptedCodec";
        case Layer::Os: return "ftl::os";
        case Layer::Native: return "ftl::nt";
        case Layer::MathScalar: return "ftl::ma::scalar";
        case Layer::MathAvx2: return "ftl::ma::avx2";
        case Layer::MathSimd: return "ftl::ma::Simd";
        case Layer::AllocatorMt: return "ftl::mt::alloc";
        case Layer::AllocatorSf: return "ftl::sf::Allocator<T>/ftl::sf::AllocBytes";
        case Layer::AllocatorHard: return "ftl::sf::AllocBytes (Hard tier)";
        case Layer::FileSystem: return "ftl::fs::Path/ftl::fs::MappedFile";
        case Layer::Console: return "ftl::console::PrintStream";
        case Layer::SchedulerSf: return "ftl::sf::Scheduler";
        case Layer::ParallelCore: return "ftl::mt::Executor";
        case Layer::Unknown: return "unknown";
    }
    return "unknown";
}

constexpr const char* LayerDescriptionEn(Layer layer) noexcept {
    switch (layer) {
        case Layer::CoreContainer: return "core release container; no SF checks and not synchronized";
        case Layer::SfCheckedContainer: return "SF checked container; bounds/diagnostics, still not synchronized";
        case Layer::SfMtContainer: return "SF synchronized wrapper; safe for shared access";
        case Layer::CoreNetwork: return "core release network primitives on raw bytes";
        case Layer::SfNetwork: return "SF checked network transport primitives; use ftl::nw for packets";
        case Layer::PacketCodec: return "ftl::nw packet codec layer with framing and AEAD";
        case Layer::Crypto: return "crypto facade/primitives; use ftl::nw::EncryptedCodec for wire packets";
        case Layer::Os: return "portable ftl::os abstraction";
        case Layer::Native: return "explicit platform-native ftl::nt backend";
        case Layer::MathScalar: return "portable scalar math fallback";
        case Layer::MathAvx2: return "explicit 256-bit AVX2 kernels; guard with Available()/HasAvx2()";
        case Layer::MathSimd: return "runtime SIMD dispatcher choosing scalar/AVX2";
        case Layer::AllocatorMt: return "thread-safe core mt allocator";
        case Layer::AllocatorSf: return "checked SF allocator wrapper";
        case Layer::AllocatorHard: return "Hard tier SF allocator with headers/canaries/registry";
        case Layer::FileSystem: return "ftl::fs files and memory-mapped files";
        case Layer::Console: return "ftl::console output/input streams";
        case Layer::SchedulerSf: return "SF bounded worker pool Scheduler";
        case Layer::ParallelCore: return "core mt Executor/TaskGroup/Pipeline";
        case Layer::Unknown: return "unknown layer";
    }
    return "unknown layer";
}

constexpr const char* LayerDescriptionRu(Layer layer) noexcept {
    switch (layer) {
        case Layer::CoreContainer: return "core релизный контейнер; без проверок SF и без синхронизации";
        case Layer::SfCheckedContainer: return "проверяемый SF-контейнер; границы/диагностика, но без синхронизации";
        case Layer::SfMtContainer: return "синхронизированная SF-обёртка; безопасна для общего доступа";
        case Layer::CoreNetwork: return "core релизные сетевые примитивы над сырыми байтами";
        case Layer::SfNetwork: return "проверяемые транспортные примитивы SF; пакеты — через ftl::nw";
        case Layer::PacketCodec: return "слой пакетного кодека ftl::nw с framing и AEAD";
        case Layer::Crypto: return "фасад/примитивы криптографии; для пакетов сети — ftl::nw::EncryptedCodec";
        case Layer::Os: return "переносимая абстракция ftl::os";
        case Layer::Native: return "явный платформенный бэкенд ftl::nt";
        case Layer::MathScalar: return "переносимый scalar-фолбэк математики";
        case Layer::MathAvx2: return "явные 256-бит AVX2 ядра; проверяй Available()/HasAvx2()";
        case Layer::MathSimd: return "runtime-диспетчер SIMD scalar/AVX2";
        case Layer::AllocatorMt: return "потокобезопасный core аллокатор mt";
        case Layer::AllocatorSf: return "проверяемая обёртка аллокатора SF";
        case Layer::AllocatorHard: return "Hard-аллокатор SF с заголовками/канарейками/реестром";
        case Layer::FileSystem: return "файлы и mmap ftl::fs";
        case Layer::Console: return "потоки вывода/ввода ftl::console";
        case Layer::SchedulerSf: return "SF Scheduler с ограниченным пулом потоков";
        case Layer::ParallelCore: return "core mt Executor/TaskGroup/Pipeline";
        case Layer::Unknown: return "неизвестный слой";
    }
    return "неизвестный слой";
}

template <typename T>
constexpr Layer LayerOf() noexcept {
    if constexpr (IsMtSafeContainerV<T>) {
        return Layer::SfMtContainer;
    } else if constexpr (IsSfContainerV<T>) {
        return Layer::SfCheckedContainer;
    } else if constexpr (IsCoreContainerV<T>) {
        return Layer::CoreContainer;
    } else if constexpr (IsPacketCodecV<T>) {
        return Layer::PacketCodec;
    } else if constexpr (IsSfNetworkV<T>) {
        return Layer::SfNetwork;
    } else if constexpr (IsCoreNetworkV<T>) {
        return Layer::CoreNetwork;
    } else if constexpr (IsSchedulerTypeV<T>) {
        return Layer::SchedulerSf;
    } else if constexpr (IsCoreParallelTypeV<T>) {
        return Layer::ParallelCore;
    } else if constexpr (IsCryptoTypeV<T>) {
        return Layer::Crypto;
    } else if constexpr (IsOsTypeV<T>) {
        return Layer::Os;
    } else if constexpr (IsNativeTypeV<T>) {
        return Layer::Native;
    } else if constexpr (IsMathSimdTypeV<T>) {
        return Layer::MathSimd;
    } else if constexpr (IsSfAllocatorV<T>) {
        return Layer::AllocatorSf;
    } else if constexpr (IsCoreAllocatorV<T>) {
        return Layer::AllocatorMt;
    } else if constexpr (IsFileSystemTypeV<T>) {
        return Layer::FileSystem;
    } else if constexpr (IsConsoleTypeV<T>) {
        return Layer::Console;
    } else {
        return Layer::Unknown;
    }
}

// Runtime hint state: process-wide once-per-category emit mask and enable flag.
// Состояние подсказок: маска «один раз на категорию» и флаг включения.
inline ::ftl::mt::Atomic<u32>& EnabledState() noexcept {
    static ::ftl::mt::Atomic<u32> enabled{1u};
    return enabled;
}

inline ::ftl::mt::Atomic<u32>& EmittedMask() noexcept {
    static ::ftl::mt::Atomic<u32> mask{0u};
    return mask;
}

inline void SetEnabled(bool enabled) noexcept {
    EnabledState().Store(enabled ? 1u : 0u, ::ftl::mt::MemoryOrder::Release);
}

inline bool IsEnabled() noexcept {
    return EnabledState().Load(::ftl::mt::MemoryOrder::Acquire) != 0u;
}

inline void ResetEmitted() noexcept {
    EmittedMask().Store(0u, ::ftl::mt::MemoryOrder::Release);
}

// Test/reset helper: clears the once mask and re-enables advice.
// Помощник для тестов: сбрасывает маску и включает подсказки.
inline void Reset() noexcept {
    SetEnabled(true);
    ResetEmitted();
}

inline void ResetAll() noexcept { Reset(); }
inline void SetAdviceEnabled(bool enabled) noexcept { SetEnabled(enabled); }
inline bool AdviceEnabled() noexcept { return IsEnabled(); }
inline void SetHintEnabled(bool enabled) noexcept { SetEnabled(enabled); }
inline bool IsHintEnabled() noexcept { return IsEnabled(); }
inline void ResetHints() noexcept { ResetEmitted(); }

inline void Hint(Module module) noexcept {
#if FTL_BUILD_DEBUG_DIAG
    if (!IsEnabled()) {
        return;
    }
    const u32 index = static_cast<u32>(module);
    if (index >= static_cast<u32>(kModuleCount)) {
        return;
    }
    const u32 bit = static_cast<u32>(1u) << index;
    const u32 previous =
        EmittedMask().fetch_or(bit, ::ftl::mt::MemoryOrder::AcqRel);
    if ((previous & bit) != 0u) {
        return;
    }
    const ModuleAdvice& advice = kModuleAdvice[index];
    ::ftl::sf::diag::Report(::ftl::sf::diag::Severity::Warning, advice.id,
                            advice.summaryEn, advice.summaryRu, advice.adviceEn,
                            advice.adviceRu);
#else
    (void)module;
#endif
}

inline void Hint(Module module, const char* detail) noexcept {
    (void)detail;
    Hint(module);
}

// Emits the full bilingual advice table through diag::Info (also used by
// diag::Explain("layers"/"namespaces")).
// Печатает полную двуязычную таблицу советов через diag::Info.
inline void DescribeLayerHints() noexcept {
    for (usize i = 0; i < kModuleCount; ++i) {
        const ModuleAdvice& entry = kModuleAdvice[i];
        ::ftl::sf::diag::Report(::ftl::sf::diag::Severity::Info, entry.id,
                                entry.summaryEn, entry.summaryRu,
                                entry.adviceEn, entry.adviceRu);
    }
}

#ifndef NDEBUG
inline void OnCoreCrossThreadAccess(
    const void* object, ::ftl::core_detail::DebugContainerKind /*kind*/,
    const char* operation) noexcept {
    ::ftl::sf::forensics::RecordRace(object, operation, FTL_CONTRACT_FILE,
                                     FTL_CONTRACT_LINE);
    Hint(Module::Containers);
}

inline void OnSfCrossThreadAccess(
    const void* object, ::ftl::sf::detail::DebugContainerKind /*kind*/,
    const char* operation) noexcept {
    ::ftl::sf::forensics::RecordRace(object, operation, FTL_CONTRACT_FILE,
                                     FTL_CONTRACT_LINE);
    Hint(Module::Containers);
}

inline void InstallHooks() noexcept {
#if defined(__GNUC__) || defined(__clang__)
    __atomic_store_n(&::ftl::core_detail::gDebugCrossThreadHook,
                     &OnCoreCrossThreadAccess, __ATOMIC_RELEASE);
    __atomic_store_n(&::ftl::sf::detail::gDebugCrossThreadHook,
                     &OnSfCrossThreadAccess, __ATOMIC_RELEASE);
#else
    ::ftl::core_detail::gDebugCrossThreadHook = &OnCoreCrossThreadAccess;
    ::ftl::sf::detail::gDebugCrossThreadHook = &OnSfCrossThreadAccess;
#endif
}

inline void UninstallHooks() noexcept {
#if defined(__GNUC__) || defined(__clang__)
    __atomic_store_n(&::ftl::core_detail::gDebugCrossThreadHook,
                     static_cast<::ftl::core_detail::DebugCrossThreadHook>(nullptr),
                     __ATOMIC_RELEASE);
    __atomic_store_n(&::ftl::sf::detail::gDebugCrossThreadHook,
                     static_cast<::ftl::sf::detail::DebugCrossThreadHook>(nullptr),
                     __ATOMIC_RELEASE);
#else
    ::ftl::core_detail::gDebugCrossThreadHook = nullptr;
    ::ftl::sf::detail::gDebugCrossThreadHook = nullptr;
#endif
}

#ifndef FTL_SF_NO_AUTO_INSTALL
// Installs hooks before main() in every TU that includes ftl_sf.hpp/advice.hpp.
// Ставит хуки до main() в каждом TU, подключившем ftl_sf.hpp/advice.hpp.
[[maybe_unused]] inline const bool kAdviceHooksInstalled =
    (InstallHooks(), true);
#endif
#else
inline void InstallHooks() noexcept {}
inline void UninstallHooks() noexcept {}
#endif

} // namespace advice
} // namespace ftl::sf

// Layer advice macros.
// Макросы советчика слоёв.
#define SF_ADVISE_LAYER(module) ::ftl::sf::advice::Hint((module))
#define SF_THREAD_SAFE(Type) ::ftl::sf::Locked<Type>

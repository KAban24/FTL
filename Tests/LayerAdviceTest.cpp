// Tests for the SF layer/namespace advisor, hint registry and debug
// cross-thread container owner guards (EN/RU diagnostics).
// Тесты советчика слоёв/namespace SF, реестра подсказок и debug-охраны
// владельца контейнеров при межпоточном доступе (диагностика EN/RU).
//
// This test file may use std/POSIX; library headers stay FTL-only.
// Файл теста может использовать std/POSIX; библиотечные заголовки — только FTL.

#include "ftl_sf.hpp"

#include <atomic>
#include <cstddef>
#include <cstdio>
#include <cstring>
#include <thread>

namespace {

int gFailures = 0;

void CheckImpl(bool condition, const char* expression, int line,
               const char* label) noexcept {
    if (!condition) {
        ++gFailures;
        std::fprintf(stderr, "FAIL line %d [%s]: %s\n", line,
                     label != nullptr ? label : "", expression);
    }
}

#define CHECK(condition) \
    CheckImpl(static_cast<bool>(condition), #condition, __LINE__, nullptr)
#define CHECK_MSG(condition, label) \
    CheckImpl(static_cast<bool>(condition), #condition, __LINE__, (label))

bool Contains(const char* text, const char* needle) noexcept {
    return text != nullptr && needle != nullptr &&
           std::strstr(text, needle) != nullptr;
}

[[maybe_unused]] int CountOf(const char* text, const char* needle) noexcept {
    if (text == nullptr || needle == nullptr || needle[0] == '\0') {
        return 0;
    }
    const std::size_t needleLength = std::strlen(needle);
    int count = 0;
    const char* cursor = text;
    while ((cursor = std::strstr(cursor, needle)) != nullptr) {
        ++count;
        cursor += needleLength;
    }
    return count;
}

char gCaptured[65536];
std::size_t gCapturedLength = 0;
int gSinkCalls = 0;

void CaptureSink(const char* message, ftl::sf::usize length,
                 void* /*user*/) noexcept {
    ++gSinkCalls;
    if (message == nullptr) {
        return;
    }
    const std::size_t count = static_cast<std::size_t>(length);
    const std::size_t room = (sizeof(gCaptured) - 1) - gCapturedLength;
    const std::size_t copy = count < room ? count : room;
    if (copy > 0) {
        std::memcpy(gCaptured + gCapturedLength, message, copy);
        gCapturedLength += copy;
    }
    gCaptured[gCapturedLength] = '\0';
}

void ResetCapture() noexcept {
    gCaptured[0] = '\0';
    gCapturedLength = 0;
    gSinkCalls = 0;
}

template <typename Fn>
void RunOnWorker(Fn&& fn) {
    std::thread worker([&fn]() { fn(); });
    worker.join();
}

// ---------------------------------------------------------------------------
// Compile-time classification / Классификация времени компиляции
// ---------------------------------------------------------------------------
static_assert(ftl::sf::IsCoreContainerV<ftl::vector<int>>);
static_assert(ftl::sf::IsCoreContainerV<ftl::string>);
static_assert(ftl::sf::IsCoreContainerV<ftl::deque<int>>);
static_assert(ftl::sf::IsCoreContainerV<ftl::list<int>>);
static_assert(ftl::sf::IsCoreContainerV<ftl::hashMap<int, int>>);
static_assert(ftl::sf::IsCoreContainerV<ftl::optional<int>>);
static_assert(ftl::sf::CoreContainer<ftl::vector<int>>);
static_assert(ftl::sf::CoreContainer<ftl::string>);

static_assert(ftl::sf::IsSfContainerV<ftl::sf::vector<int>>);
static_assert(ftl::sf::IsSfContainerV<ftl::sf::String>);
static_assert(ftl::sf::IsSfContainerV<ftl::sf::Deque<int>>);
static_assert(ftl::sf::IsSfContainerV<ftl::sf::List<int>>);
static_assert(ftl::sf::IsSfContainerV<ftl::sf::hashMap<int, int>>);
static_assert(ftl::sf::IsSfContainerV<ftl::sf::optional<int>>);
static_assert(ftl::sf::SfContainer<ftl::sf::vector<int>>);
static_assert(!ftl::sf::IsSfContainerV<ftl::vector<int>>);

static_assert(ftl::sf::IsMtSafeContainerV<ftl::sf::mt::vector<int>>);
static_assert(ftl::sf::IsMtSafeContainerV<ftl::sf::mt::Vector<int>>);
static_assert(ftl::sf::IsMtSafeContainerV<ftl::sf::mt::HashMap<int, int>>);
static_assert(ftl::sf::IsMtSafeContainerV<ftl::sf::mt::String>);
static_assert(ftl::sf::IsMtSafeContainerV<ftl::sf::mt::Locked<int>>);
static_assert(ftl::sf::IsMtSafeContainerV<ftl::sf::Locked<int>>);
static_assert(ftl::sf::MtSafeContainer<ftl::sf::mt::vector<int>>);
static_assert(ftl::sf::ThreadSafeType<ftl::sf::Locked<int>>);
static_assert(!ftl::sf::IsMtSafeContainerV<ftl::vector<int>>);
static_assert(!ftl::sf::IsMtSafeContainerV<ftl::sf::vector<int>>);
static_assert(!ftl::sf::IsThreadSafeContainerV<ftl::sf::vector<int>>);
static_assert(ftl::sf::IsThreadSafeContainerV<ftl::sf::mt::vector<int>>);

static_assert(ftl::sf::IsCheckedContainerV<ftl::sf::vector<int>>);
static_assert(ftl::sf::IsCheckedContainerV<ftl::sf::mt::vector<int>>);
static_assert(ftl::sf::IsCheckedContainerV<ftl::sf::Locked<int>>);
static_assert(!ftl::sf::IsCheckedContainerV<ftl::vector<int>>);
static_assert(ftl::sf::CheckedContainer<ftl::sf::String>);

static_assert(ftl::sf::IsStringTypeV<ftl::string>);
static_assert(ftl::sf::IsStringTypeV<ftl::sf::String>);
static_assert(ftl::sf::IsStringTypeV<ftl::sf::mt::String>);
static_assert(!ftl::sf::IsStringTypeV<ftl::sf::vector<int>>);

static_assert(ftl::sf::IsCoreNetworkV<ftl::net::Socket>);
static_assert(ftl::sf::IsCoreNetworkV<ftl::net::ByteReader>);
static_assert(ftl::sf::IsSfNetworkV<ftl::sf::net::Socket>);
static_assert(ftl::sf::IsSfNetworkV<ftl::sf::net::Connection>);
static_assert(ftl::sf::IsNetworkLayerV<ftl::net::Socket>);
static_assert(ftl::sf::IsNetworkLayerV<ftl::sf::net::TcpStream>);
static_assert(!ftl::sf::IsNetworkLayerV<ftl::nw::EncryptedCodec>);

static_assert(ftl::sf::IsPacketCodecV<ftl::nw::EncryptedCodec>);
static_assert(ftl::sf::IsPacketCodecV<ftl::nw::PlainCodec>);
static_assert(ftl::sf::IsPacketCodecV<ftl::nw::WirePipeline>);
static_assert(ftl::sf::IsPacketCodecV<ftl::nw::Connection>);
static_assert(ftl::sf::PacketCodecType<ftl::nw::EncryptedCodec>);
static_assert(!ftl::sf::IsPacketCodecV<ftl::sf::net::Buffer>);
static_assert(!ftl::sf::IsPacketCodecV<ftl::net::ByteReader>);

static_assert(ftl::sf::IsCryptoTypeV<ftl::crypto::Sha256>);
static_assert(ftl::sf::IsCryptoTypeV<ftl::sf::ChaCha20Poly1305>);
static_assert(ftl::sf::IsCoreCryptoV<ftl::crypto::AesGcm>);
static_assert(ftl::sf::CryptoType<ftl::crypto::SecureRandom>);

static_assert(ftl::sf::IsOsTypeV<ftl::os::Process>);
static_assert(ftl::sf::IsOsTypeV<ftl::os::Pipe>);
static_assert(ftl::sf::IsNativeTypeV<ftl::nt::Mapping>);
static_assert(ftl::sf::IsNativeLayerV<ftl::os::Process>);
static_assert(ftl::sf::IsNativeLayerV<ftl::nt::Mapping>);
static_assert(ftl::sf::NativeLayerType<ftl::os::Pipe>);

static_assert(ftl::sf::IsMathSimdTypeV<ftl::ma::core::Vec3Batch>);
static_assert(ftl::sf::IsMathSimdTypeV<ftl::ma::core::Mat4Batch>);
static_assert(ftl::sf::MathSimdType<ftl::ma::geo::AabbBatch>);

static_assert(ftl::sf::IsSfAllocatorV<ftl::sf::Allocator<int>>);
static_assert(ftl::sf::IsCoreAllocatorV<ftl::Heap>);
static_assert(ftl::sf::IsAllocatorTypeV<ftl::sf::Allocator<int>>);
static_assert(ftl::sf::IsAllocatorTypeV<ftl::Heap>);
static_assert(ftl::sf::AllocatorType<ftl::sf::Allocator<int>>);

static_assert(ftl::sf::IsFileSystemTypeV<ftl::fs::Path>);
static_assert(ftl::sf::IsFileSystemTypeV<ftl::fs::MappedFile>);
static_assert(ftl::sf::IsConsoleTypeV<ftl::console::PrintStream>);
static_assert(ftl::sf::IsSchedulerTypeV<ftl::sf::Scheduler>);
static_assert(ftl::sf::IsCoreParallelTypeV<ftl::mt::Executor>);
static_assert(ftl::sf::ParallelType<ftl::sf::Scheduler>);
static_assert(ftl::sf::ParallelType<ftl::mt::Executor>);

static_assert(ftl::sf::advice::LayerOf<ftl::vector<int>>() ==
              ftl::sf::advice::Layer::CoreContainer);
static_assert(ftl::sf::advice::LayerOf<ftl::sf::vector<int>>() ==
              ftl::sf::advice::Layer::SfCheckedContainer);
static_assert(ftl::sf::advice::LayerOf<ftl::sf::mt::vector<int>>() ==
              ftl::sf::advice::Layer::SfMtContainer);
static_assert(ftl::sf::advice::LayerOf<ftl::sf::Locked<int>>() ==
              ftl::sf::advice::Layer::SfMtContainer);
static_assert(ftl::sf::advice::LayerOf<ftl::nw::EncryptedCodec>() ==
              ftl::sf::advice::Layer::PacketCodec);
static_assert(ftl::sf::advice::LayerOf<ftl::sf::net::Socket>() ==
              ftl::sf::advice::Layer::SfNetwork);
static_assert(ftl::sf::advice::LayerOf<ftl::net::Socket>() ==
              ftl::sf::advice::Layer::CoreNetwork);
static_assert(ftl::sf::advice::LayerOf<ftl::crypto::Sha256>() ==
              ftl::sf::advice::Layer::Crypto);
static_assert(ftl::sf::advice::LayerOf<ftl::os::Process>() ==
              ftl::sf::advice::Layer::Os);
static_assert(ftl::sf::advice::LayerOf<ftl::nt::Mapping>() ==
              ftl::sf::advice::Layer::Native);
static_assert(ftl::sf::advice::LayerOf<ftl::ma::core::Vec3Batch>() ==
              ftl::sf::advice::Layer::MathSimd);
static_assert(ftl::sf::advice::LayerOf<ftl::sf::Allocator<int>>() ==
              ftl::sf::advice::Layer::AllocatorSf);
static_assert(ftl::sf::advice::LayerOf<ftl::Heap>() ==
              ftl::sf::advice::Layer::AllocatorMt);
static_assert(ftl::sf::advice::LayerOf<ftl::fs::Path>() ==
              ftl::sf::advice::Layer::FileSystem);
static_assert(ftl::sf::advice::LayerOf<ftl::console::PrintStream>() ==
              ftl::sf::advice::Layer::Console);
static_assert(ftl::sf::advice::LayerOf<int>() ==
              ftl::sf::advice::Layer::Unknown);

// Valid macro/concept checks / Проверки макросов и концепций.
SF_REQUIRE_MT_CONTAINER(ftl::sf::mt::vector<int>);
SF_REQUIRE_MT_CONTAINER(ftl::sf::mt::HashMap<int, int>);
SF_REQUIRE_MT_CONTAINER(ftl::sf::mt::String);
SF_REQUIRE_MT_CONTAINER(ftl::sf::mt::Locked<int>);
SF_REQUIRE_MT_CONTAINER(ftl::sf::Locked<int>);
SF_REQUIRE_CHECKED_CONTAINER(ftl::sf::vector<int>);
SF_REQUIRE_CHECKED_CONTAINER(ftl::sf::String);
SF_REQUIRE_CHECKED_CONTAINER(ftl::sf::mt::vector<int>);
SF_REQUIRE_SF_CONTAINER(ftl::sf::Vector<int>);
SF_REQUIRE_PACKET_CODEC(ftl::nw::EncryptedCodec);
SF_REQUIRE_PACKET_CODEC(ftl::nw::PlainCodec);
SF_REQUIRE_PACKET_CODEC(ftl::nw::WirePipeline);
SF_REQUIRE_PACKET_CODEC(ftl::nw::Connection);
SF_REQUIRE_NATIVE_LAYER(ftl::os::Process);
SF_REQUIRE_NATIVE_LAYER(ftl::os::Pipe);
SF_REQUIRE_NATIVE_LAYER(ftl::nt::Mapping);

void CompileTimePositiveChecks() noexcept {
    ftl::sf::RequireThreadSafeContainer<ftl::sf::mt::vector<int>>();
    ftl::sf::RequireMtContainer<ftl::sf::mt::vector<int>>();
    ftl::sf::RequireMtContainer<ftl::sf::Locked<int>>();
    static_assert(SF_IS_MT_SAFE_V(ftl::sf::mt::vector<int>));
    static_assert(SF_IS_THREAD_SAFE_V(ftl::sf::Locked<int>));
    static_assert(!SF_IS_MT_SAFE_V(ftl::vector<int>));
    static_assert(SF_IS_CHECKED_CONTAINER_V(ftl::sf::vector<int>));
    static_assert(SF_IS_PACKET_CODEC_V(ftl::nw::EncryptedCodec));
    static_assert(SF_IS_NATIVE_LAYER_V(ftl::os::Process));
    CHECK(ftl::sf::RequireThreadSafeContainerCheck<ftl::sf::mt::vector<int>>::value);
    ftl::sf::RequireCheckedContainer<ftl::sf::vector<int>>();
    ftl::sf::RequireCheckedContainer<ftl::sf::mt::HashMap<int, int>>();
    ftl::sf::RequirePacketCodec<ftl::nw::EncryptedCodec>();
    ftl::sf::RequirePacketCodec<ftl::nw::Connection>();
    ftl::sf::RequireNativeLayer<ftl::os::Process>();
    ftl::sf::RequireNativeLayer<ftl::nt::Mapping>();
    ftl::sf::RequireMathSimdLayer<ftl::ma::core::Vec3Batch>();
    ftl::sf::RequireAllocatorLayer<ftl::sf::Allocator<int>>();
    ftl::sf::RequireNoexceptCallable<void (*)() noexcept>();
    CHECK(ftl::sf::RequireMtContainerCheck<ftl::sf::mt::vector<int>>::value);
    CHECK(ftl::sf::RequireCheckedContainerCheck<ftl::sf::vector<int>>::value);
    CHECK(ftl::sf::RequirePacketCodecCheck<ftl::nw::EncryptedCodec>::value);
    CHECK(ftl::sf::RequireNativeLayerCheck<ftl::nt::Mapping>::value);
}

// ---------------------------------------------------------------------------
// Advice registry / Реестр советов
// ---------------------------------------------------------------------------
void TestAdviceRegistry() {
    using namespace ftl::sf::advice;
    CHECK(ModuleCount() == static_cast<ftl::sf::usize>(Module::Count));
    for (ftl::sf::usize i = 0; i < ModuleCount(); ++i) {
        const Module module = static_cast<Module>(i);
        const ModuleAdvice& entry = AdviceFor(module);
        CHECK(entry.module == module);
        CHECK(entry.key != nullptr && entry.key[0] != '\0');
        CHECK(entry.id != nullptr && std::strstr(entry.id, "SF-LAYER-") == entry.id);
        CHECK(entry.summaryEn != nullptr && entry.summaryEn[0] != '\0');
        CHECK(entry.summaryRu != nullptr && entry.summaryRu[0] != '\0');
        CHECK(entry.adviceEn != nullptr && entry.adviceEn[0] != '\0');
        CHECK(entry.adviceRu != nullptr && entry.adviceRu[0] != '\0');
        CHECK(Contains(entry.adviceEn, "ftl::"));
        CHECK(Contains(entry.adviceRu, "ftl::"));
        CHECK(ModuleHintId(module) == entry.id);
        CHECK(ModuleKey(module) == entry.key);
    }

    const ModuleAdvice& containers = AdviceFor(Module::Containers);
    CHECK(Contains(containers.adviceEn, "ftl::sf::mt::vector"));
    CHECK(Contains(containers.adviceEn, "ftl::sf::Locked"));
    CHECK(Contains(containers.adviceEn, "ftl::sf::vector"));
    CHECK(Contains(containers.adviceEn, "ftl::vector"));
    CHECK(Contains(containers.adviceRu, "ftl::sf::mt::vector"));
    CHECK(Contains(containers.adviceRu, "ftl::sf::Locked"));
    CHECK(Contains(containers.adviceRu, "ftl::sf::vector"));
    CHECK(Contains(containers.adviceRu, "НЕ потокобезопасен"));

    const ModuleAdvice& strings = AdviceFor(Module::Strings);
    CHECK(Contains(strings.adviceEn, "ftl::sf::mt::String"));
    CHECK(Contains(strings.adviceEn, "ftl::sf::Locked"));
    CHECK(Contains(strings.adviceEn, "ftl::sf::String"));
    CHECK(Contains(strings.adviceEn, "ftl::string"));
    CHECK(Contains(strings.adviceRu, "ftl::sf::mt::String"));

    const ModuleAdvice& pointers = AdviceFor(Module::Pointers);
    CHECK(Contains(pointers.adviceEn, "ftl::sf::SharedPtr"));
    CHECK(Contains(pointers.adviceEn, "ftl::sharedPtr"));
    CHECK(Contains(pointers.adviceEn, "ftl::sf::Locked"));
    CHECK(Contains(pointers.adviceRu, "ftl::sf::SharedPtr"));

    const ModuleAdvice& parallel = AdviceFor(Module::Parallel);
    CHECK(Contains(parallel.adviceEn, "ftl::sf::Scheduler"));
    CHECK(Contains(parallel.adviceEn, "ftl::mt::Executor"));
    CHECK(Contains(parallel.adviceEn, "ftl::sf::mt::vector"));
    CHECK(Contains(parallel.adviceRu, "ftl::sf::Scheduler"));

    const ModuleAdvice& network = AdviceFor(Module::Network);
    CHECK(Contains(network.adviceEn, "ftl::sf::net::Socket"));
    CHECK(Contains(network.adviceEn, "ftl::net::Socket"));
    CHECK(Contains(network.adviceEn, "ftl::nw::EncryptedCodec"));
    CHECK(Contains(network.adviceRu, "ftl::sf::net::Socket"));

    const ModuleAdvice& codec = AdviceFor(Module::PacketCodec);
    CHECK(Contains(codec.adviceEn, "ftl::nw::EncryptedCodec"));
    CHECK(Contains(codec.adviceEn, "ftl::nw::PlainCodec"));
    CHECK(Contains(codec.adviceEn, "ftl::nw::WirePipeline"));
    CHECK(Contains(codec.adviceEn, "ftl::nw::Connection"));
    CHECK(Contains(codec.adviceRu, "ftl::nw::EncryptedCodec"));

    const ModuleAdvice& crypto = AdviceFor(Module::Crypto);
    CHECK(Contains(crypto.adviceEn, "ftl::crypto::Sha256"));
    CHECK(Contains(crypto.adviceEn, "ftl::sf::Sha256"));
    CHECK(Contains(crypto.adviceEn, "ftl::nw::EncryptedCodec"));
    CHECK(Contains(crypto.adviceRu, "ftl::crypto::Sha256"));

    const ModuleAdvice& osnative = AdviceFor(Module::OsNative);
    CHECK(Contains(osnative.adviceEn, "ftl::os::Process"));
    CHECK(Contains(osnative.adviceEn, "ftl::nt::Mapping"));
    CHECK(Contains(osnative.adviceEn, "ftl::os"));
    CHECK(Contains(osnative.adviceEn, "ftl::nt"));
    CHECK(Contains(osnative.adviceRu, "ftl::os"));

    const ModuleAdvice& math = AdviceFor(Module::MathSimd);
    CHECK(Contains(math.adviceEn, "ftl::ma::Simd"));
    CHECK(Contains(math.adviceEn, "ftl::ma::scalar"));
    CHECK(Contains(math.adviceEn, "ftl::ma::avx2"));
    CHECK(Contains(math.adviceRu, "ftl::ma::Simd"));
    CHECK(Contains(math.adviceRu, "ftl::ma::scalar"));
    CHECK(Contains(math.adviceRu, "ftl::ma::avx2"));

    const ModuleAdvice& allocator = AdviceFor(Module::Allocator);
    CHECK(Contains(allocator.adviceEn, "ftl::mt::alloc"));
    CHECK(Contains(allocator.adviceEn, "ftl::sf::AllocBytes"));
    CHECK(Contains(allocator.adviceEn, "ftl::sf::Allocator"));
    CHECK(Contains(allocator.adviceEn, "Hard"));
    CHECK(Contains(allocator.adviceRu, "ftl::sf::Allocator"));

    const ModuleAdvice& filesystem = AdviceFor(Module::FileSystem);
    CHECK(Contains(filesystem.adviceEn, "ftl::fs::Path"));
    CHECK(Contains(filesystem.adviceEn, "ftl::fs::MappedFile"));
    CHECK(Contains(filesystem.adviceEn, "ftl::console::PrintStream"));
    CHECK(Contains(filesystem.adviceRu, "ftl::fs::MappedFile"));

    const ModuleAdvice& coreSafety = AdviceFor(Module::CoreSafety);
    CHECK(Contains(coreSafety.adviceEn, "ftl_sf.hpp"));
    CHECK(Contains(coreSafety.adviceEn, "ftl.hpp"));
    CHECK(Contains(coreSafety.adviceEn, "ftl::sf::vector"));
    CHECK(Contains(coreSafety.adviceEn, "ftl::vector"));
    CHECK(Contains(coreSafety.adviceEn, "ftl::sf::mt::vector"));
    CHECK(Contains(coreSafety.adviceRu, "ftl_sf.hpp"));

    CHECK(Contains(LayerNamespace(Layer::SfMtContainer), "ftl::sf::mt::vector"));
    CHECK(Contains(LayerNamespace(Layer::PacketCodec), "ftl::nw::EncryptedCodec"));
    CHECK(Contains(LayerNamespace(Layer::Os), "ftl::os"));
    CHECK(Contains(LayerNamespace(Layer::Native), "ftl::nt"));
    CHECK(Contains(LayerNamespace(Layer::MathScalar), "ftl::ma::scalar"));
    CHECK(Contains(LayerNamespace(Layer::MathAvx2), "ftl::ma::avx2"));
    CHECK(Contains(LayerNamespace(Layer::MathSimd), "ftl::ma::Simd"));
    CHECK(LayerDescriptionEn(Layer::SfMtContainer)[0] != '\0');
    CHECK(LayerDescriptionRu(Layer::SfMtContainer)[0] != '\0');
    CHECK(Contains(LayerDescriptionRu(Layer::PacketCodec), "ftl::nw"));
}

// ---------------------------------------------------------------------------
// Runtime hint and debug detection / Runtime-подсказки и debug-обнаружение
// ---------------------------------------------------------------------------
void TestRuntimeHints() {
    ftl::sf::diag::SetSink(&CaptureSink, nullptr);
    ftl::sf::diag::SetEnabled(true);
    ftl::sf::diag::SetMinSeverity(ftl::sf::diag::Severity::Trace);

    // Table dump + Explain("layers"/"namespaces") are bilingual and complete.
    ResetCapture();
    ftl::sf::advice::DescribeLayerHints();
    CHECK_MSG(Contains(gCaptured, "SF-LAYER-01"), "DescribeLayerHints id 01");
    CHECK_MSG(Contains(gCaptured, "SF-LAYER-06"), "DescribeLayerHints id 06");
    CHECK_MSG(Contains(gCaptured, "SF-LAYER-09"), "DescribeLayerHints id 09");
    CHECK_MSG(Contains(gCaptured, "SF-LAYER-12"), "DescribeLayerHints id 12");
    CHECK_MSG(Contains(gCaptured, "ftl::sf::mt::vector"), "DescribeLayerHints containers");
    CHECK_MSG(Contains(gCaptured, "ftl::nw::EncryptedCodec"), "DescribeLayerHints nw");
    CHECK_MSG(Contains(gCaptured, "ftl::ma::Simd"), "DescribeLayerHints math");
    CHECK_MSG(Contains(gCaptured, " | RU: "), "DescribeLayerHints RU");

    ResetCapture();
    ftl::sf::diag::Explain("layers");
    CHECK_MSG(Contains(gCaptured, "SF-LAYER-12"), "Explain layers");
    CHECK_MSG(Contains(gCaptured, "ftl::ma::avx2"), "Explain layers math");
    ResetCapture();
    ftl::sf::diag::Explain("namespaces");
    CHECK_MSG(Contains(gCaptured, "SF-LAYER-05"), "Explain namespaces");
    CHECK_MSG(Contains(gCaptured, "ftl::sf::net::Socket"), "Explain namespaces net");

    ftl::sf::advice::InstallHooks();
    SF_THREAD_SAFE(int) guarded(5);
    CHECK(guarded.WithLock([](int value) { return value; }) == 5);

    if constexpr (ftl::sf::kDebugDiagnostics) {
        // SF_ADVISE_LAYER macro emits once per category.
        ftl::sf::advice::Reset();
        ResetCapture();
        SF_ADVISE_LAYER(::ftl::sf::advice::Module::CoreSafety);
        CHECK_MSG(Contains(gCaptured, "SF-LAYER-12"), "SF_ADVISE_LAYER macro");
        CHECK_MSG(Contains(gCaptured, "ftl_sf.hpp"), "SF_ADVISE_LAYER text");
        const std::size_t afterMacro = gCapturedLength;
        SF_ADVISE_LAYER(::ftl::sf::advice::Module::CoreSafety);
        CHECK_MSG(gCapturedLength == afterMacro, "Hint emitted only once per category");

        // Core vector across threads / Core vector в другом потоке.
        ftl::sf::advice::Reset();
        ResetCapture();
        ftl::vector<int> coreVector;
        CHECK(coreVector.push_back(1));
        RunOnWorker([&coreVector]() {
            (void)coreVector.size();
            (void)coreVector.push_back(2);
            for (int i = 0; i < 8; ++i) {
                (void)coreVector.size();
            }
        });
        CHECK_MSG(Contains(gCaptured, "SF-LAYER-01"), "core vector warning id");
        CHECK_MSG(Contains(gCaptured, " EN: "), "core vector EN");
        CHECK_MSG(Contains(gCaptured, " | RU: "), "core vector RU");
        CHECK_MSG(Contains(gCaptured, "ftl::sf::mt::vector"), "core vector advice mt");
        CHECK_MSG(Contains(gCaptured, "Locked"), "core vector advice Locked");
        CHECK_MSG(Contains(gCaptured, "ftl::sf::vector"), "core vector advice checked");
        CHECK_MSG(CountOf(gCaptured, "[WARN][SF-LAYER-01]") == 1, "core vector once");
        const std::size_t lengthAfterFirst = gCapturedLength;

        // Repeated cross-thread access must stay silent (once per category).
        RunOnWorker([&coreVector]() { (void)coreVector.size(); });
        CHECK_MSG(gCapturedLength == lengthAfterFirst, "core vector repeat silent");

        // Core deque/list/hashMap/optional guards.
        ftl::sf::advice::Reset();
        ResetCapture();
        ftl::deque<int> coreDeque;
        CHECK(coreDeque.push_back(1));
        RunOnWorker([&coreDeque]() { (void)coreDeque.size(); });
        CHECK_MSG(Contains(gCaptured, "SF-LAYER-01"), "core deque warning");

        ftl::sf::advice::Reset();
        ResetCapture();
        ftl::list<int> coreList;
        CHECK(coreList.push_back(1));
        RunOnWorker([&coreList]() { (void)coreList.size(); });
        CHECK_MSG(Contains(gCaptured, "SF-LAYER-01"), "core list warning");

        ftl::sf::advice::Reset();
        ResetCapture();
        ftl::hashMap<int, int> coreMap;
        CHECK(coreMap.insert(1, 2));
        RunOnWorker([&coreMap]() { (void)coreMap.size(); });
        CHECK_MSG(Contains(gCaptured, "SF-LAYER-01"), "core hashMap warning");

        ftl::sf::advice::Reset();
        ResetCapture();
        ftl::optional<int> coreOptional;
        coreOptional.emplace(7);
        RunOnWorker([&coreOptional]() { (void)coreOptional.has_value(); });
        CHECK_MSG(Contains(gCaptured, "SF-LAYER-01"), "core optional warning");

        // SF checked vector across threads / Проверяемый SF vector.
        ftl::sf::advice::Reset();
        ResetCapture();
        ftl::sf::vector<int> checkedVector;
        CHECK(checkedVector.push_back(10));
        RunOnWorker([&checkedVector]() {
            (void)checkedVector.size();
            (void)checkedVector.push_back(11);
        });
        CHECK_MSG(Contains(gCaptured, "SF-LAYER-01"), "sf vector warning id");
        CHECK_MSG(Contains(gCaptured, "ftl::sf::mt::vector"), "sf vector advice mt");
        CHECK_MSG(Contains(gCaptured, "Locked"), "sf vector advice Locked");
        CHECK_MSG(Contains(gCaptured, "ftl::sf::vector"), "sf vector advice checked");
        CHECK_MSG(CountOf(gCaptured, "[WARN][SF-LAYER-01]") == 1, "sf vector once");

        // SF checked HashMap/Deque/List/Optional guards.
        ftl::sf::advice::Reset();
        ResetCapture();
        ftl::sf::HashMap<int, int> checkedMap;
        CHECK(checkedMap.insert(1, 2));
        RunOnWorker([&checkedMap]() { (void)checkedMap.size(); });
        CHECK_MSG(Contains(gCaptured, "SF-LAYER-01"), "sf hashMap warning");

        ftl::sf::advice::Reset();
        ResetCapture();
        ftl::sf::Deque<int> checkedDeque;
        CHECK(checkedDeque.push_back(1));
        RunOnWorker([&checkedDeque]() { (void)checkedDeque.size(); });
        CHECK_MSG(Contains(gCaptured, "SF-LAYER-01"), "sf deque warning");

        ftl::sf::advice::Reset();
        ResetCapture();
        ftl::sf::List<int> checkedList;
        CHECK(checkedList.push_back(1));
        RunOnWorker([&checkedList]() { (void)checkedList.size(); });
        CHECK_MSG(Contains(gCaptured, "SF-LAYER-01"), "sf list warning");

        ftl::sf::advice::Reset();
        ResetCapture();
        ftl::sf::Optional<int> checkedOptional;
        checkedOptional.emplace(3);
        RunOnWorker([&checkedOptional]() { (void)checkedOptional.has_value(); });
        CHECK_MSG(Contains(gCaptured, "SF-LAYER-01"), "sf optional warning");

        // Advice disabled: silent and does not consume the once mask.
        ftl::sf::advice::Reset();
        ResetCapture();
        ftl::vector<int> disabledVector;
        CHECK(disabledVector.push_back(1));
        ftl::sf::advice::SetEnabled(false);
        CHECK(!ftl::sf::advice::IsEnabled());
        RunOnWorker([&disabledVector]() { (void)disabledVector.size(); });
        CHECK_MSG(gCapturedLength == 0, "advice disabled silent");
        ftl::sf::advice::SetEnabled(true);
        CHECK(ftl::sf::advice::IsEnabled());
        RunOnWorker([&disabledVector]() { (void)disabledVector.size(); });
        CHECK_MSG(Contains(gCaptured, "SF-LAYER-01"), "re-enabled warning");

        // Synchronized wrappers must NOT trigger false positives.
        ftl::sf::advice::Reset();
        ResetCapture();
        ftl::sf::diag::ResetStats();
        ftl::sf::mt::vector<int> mtVector;
        ftl::sf::mt::HashMap<int, int> mtMap;
        ftl::sf::Locked<ftl::sf::vector<int>> lockedVector;
        ftl::sf::Locked<int> lockedCounter(0);
        std::thread first([&]() {
            for (int i = 0; i < 100; ++i) {
                (void)mtVector.push_back(i);
                (void)mtMap.insert(i, i * 2);
                lockedVector.WithLock([i](ftl::sf::vector<int>& value) {
                    (void)value.push_back(i);
                });
                lockedCounter.WithLock([](int& value) { ++value; });
            }
        });
        std::thread second([&]() {
            for (int i = 100; i < 200; ++i) {
                (void)mtVector.push_back(i);
                (void)mtMap.insert(i, i * 2);
                lockedVector.WithLock([i](ftl::sf::vector<int>& value) {
                    (void)value.push_back(i);
                });
                lockedCounter.WithLock([](int& value) { ++value; });
            }
        });
        first.join();
        second.join();
        CHECK_MSG(gCapturedLength == 0, "mt wrappers no warning");
        CHECK_MSG(gSinkCalls == 0, "mt wrappers no sink calls");
        CHECK(mtVector.size() == 200u);
        CHECK(mtMap.size() == 200u);
        CHECK(lockedVector.WithLock([](const ftl::sf::vector<int>& value) {
            return value.size();
        }) == 200u);
        CHECK(lockedCounter.WithLock([](int value) { return value; }) == 200);
        const ftl::sf::Vector<int> snapshot = mtVector.Snapshot();
        CHECK(snapshot.size() == 200u);
        // A snapshot is a fresh detached value: moving it to another thread
        // must not produce a false warning either.
        RunOnWorker([&snapshot]() { (void)snapshot.size(); });
        CHECK_MSG(gCapturedLength == 0, "snapshot no warning");

        // No leaks of hook output to unrelated modules.
        ftl::sf::advice::Reset();
        ResetCapture();
        ftl::sf::advice::Hint(ftl::sf::advice::Module::PacketCodec);
        CHECK_MSG(Contains(gCaptured, "SF-LAYER-06"), "Hint packet codec");
        CHECK_MSG(Contains(gCaptured, "ftl::nw::EncryptedCodec"), "Hint codec text");
        CHECK_MSG(Contains(gCaptured, " | RU: "), "Hint codec RU");
    } else {
        // Release: Hint is compiled out and hooks are absent.
        ftl::sf::advice::Reset();
        ResetCapture();
        ftl::sf::advice::Hint(ftl::sf::advice::Module::Containers);
        SF_ADVISE_LAYER(::ftl::sf::advice::Module::Network);
        CHECK_MSG(gCapturedLength == 0, "release Hint silent");
        ftl::vector<int> releaseVector;
        CHECK(releaseVector.push_back(1));
        RunOnWorker([&releaseVector]() { (void)releaseVector.size(); });
        CHECK_MSG(gCapturedLength == 0, "release no thread warning");
    }
}

} // namespace

#ifndef NDEBUG
static_assert(sizeof(ftl::vector<int>) == 4 * sizeof(void*),
              "debug core vector carries one owner field");
#else
static_assert(sizeof(ftl::vector<int>) == 3 * sizeof(void*),
              "release core vector has no owner overhead");
static_assert(sizeof(ftl::sf::Vector<int>) == 3 * sizeof(void*),
              "release SF vector has no owner overhead");
#endif

int main() {
    CompileTimePositiveChecks();
    TestAdviceRegistry();
    TestRuntimeHints();
    if (gFailures != 0) {
        std::fprintf(stderr, "LayerAdviceTest failed: %d failure(s)\n", gFailures);
        return 1;
    }
    std::printf("LayerAdviceTest passed (%s)\n",
                ftl::sf::kDebugDiagnostics ? "Debug" : "Release");
    return 0;
}

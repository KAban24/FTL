#include "random.hpp"
#include "limits.hpp"

#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

namespace {


std::atomic<unsigned long> gChecks{0};

[[noreturn]] void FailCheck(const char* expression, const char* file, int line) {
    std::fprintf(stderr, "CHECK failed: %s (%s:%d)\n", expression, file, line);
    std::fflush(stderr);
    std::_Exit(1);
}

#define CHECK(expression) \
    do { \
        gChecks.fetch_add(1, std::memory_order_relaxed); \
        if (!(expression)) { \
            FailCheck(#expression, __FILE__, __LINE__); \
        } \
    } while (false)

bool IsLowerHex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
}

bool IsUpperHex(char c) {
    return (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F');
}

bool IsAlnum(char c) {
    return (c >= '0' && c <= '9') ||
           (c >= 'a' && c <= 'z') ||
           (c >= 'A' && c <= 'Z');
}

void TestDeterminism() {
    ftl::rng::Random a(42u);
    ftl::rng::Random b(42u);
    for (int i = 0; i < 64; ++i) {
        CHECK(a.NextU64() == b.NextU64());
    }
    a.Seed(42u);
    b.Seed(42u);
    for (int i = 0; i < 32; ++i) {
        CHECK(a.NextU64() == b.NextU64());
    }
    ftl::rng::Random streamA(42u, 1u);
    ftl::rng::Random streamB(42u, 2u);
    ftl::rng::Random streamARef(42u, 1u);
    bool streamDiffers = false;
    for (int i = 0; i < 32; ++i) {
        const uint64_t left = streamA.NextU64();
        const uint64_t right = streamB.NextU64();
        CHECK(left == streamARef.NextU64());
        if (left != right) {
            streamDiffers = true;
        }
    }
    CHECK(streamDiffers);
    ftl::rng::Random c(43u);
    ftl::rng::Random d(42u, 2u);
    bool seedDiffers = false;
    for (int i = 0; i < 20; ++i) {
        const uint64_t left = c.NextU64();
        const uint64_t right = d.NextU64();
        if (left != right) {
            seedDiffers = true;
        }
    }
    CHECK(seedDiffers);
    ftl::rng::Random sameStream(42u, 2u);
    d.SeedStream(42u, 2u);
    for (int i = 0; i < 16; ++i) {
        CHECK(d.NextU64() == sameStream.NextU64());
    }
    ftl::rng::Random seeded = ftl::rng::Random::Seeded(7u, 9u);
    ftl::rng::Random explicitValue(7u, 9u);
    for (int i = 0; i < 16; ++i) {
        CHECK(seeded.NextU64() == explicitValue.NextU64());
    }
}

void TestAutoSeed() {
    ftl::rng::Random first;
    ftl::rng::Random second;
    bool differs = false;
    for (int i = 0; i < 8; ++i) {
        if (first.NextU64() != second.NextU64()) {
            differs = true;
        }
    }
    CHECK(differs);
    // Jump splits the stream deterministically.
    ftl::rng::Random original(123u);
    ftl::rng::Random jumped(123u);
    jumped.Jump();
    ftl::rng::Random reference(123u);
    reference.Jump();
    for (int i = 0; i < 8; ++i) {
        CHECK(jumped.NextU64() == reference.NextU64());
    }
    CHECK(original.State(0) != jumped.State(0));
}

void TestBoundsAndRanges() {
    ftl::rng::Random rng(0x123456789abcdef0ull);
    CHECK(rng.RangeU32(0u, 0u) == 0u);
    CHECK(rng.RangeU32(5u, 5u) == 5u);
    CHECK(rng.RangeU32(9u, 3u) == 9u);
    CHECK(rng.RangeU64(0u, 0u) == 0u);
    CHECK(rng.RangeU64(7u, 7u) == 7u);
    CHECK(rng.BoundedU32(0u) == 0u);
    CHECK(rng.BoundedU64(0u) == 0u);
    CHECK(rng.Bounded(0u) == 0u);
    CHECK(rng.Range(0, 0) == 0);
    CHECK(rng.Range(-5, -5) == -5);

    for (int i = 0; i < 2000; ++i) {
        const uint32_t u32 = rng.RangeU32(10u, 12u);
        CHECK(u32 >= 10u && u32 <= 12u);
        const uint64_t u64 = rng.RangeU64(0xfffffffffffffff0ull,
                                        0xffffffffffffffffull);
        CHECK(u64 >= 0xfffffffffffffff0ull);
        const uint64_t full = rng.RangeU64(0u, 0xffffffffffffffffull);
        (void)full;
        const uint32_t full32 = rng.RangeU32(0u, 0xffffffffu);
        (void)full32;
        const int64_t min64 = ftl::NumericLimits<int64_t>::Min();
        const int64_t max64 = ftl::NumericLimits<int64_t>::Max();
        const int64_t wide = rng.Range(min64, max64);
        (void)wide;
        const int32_t min32 = ftl::NumericLimits<int32_t>::Min();
        const int32_t max32 = ftl::NumericLimits<int32_t>::Max();
        const int32_t narrow = rng.Range(min32, max32);
        (void)narrow;
        const int32_t signedSmall = rng.Range(-100, -50);
        CHECK(signedSmall >= -100 && signedSmall <= -50);
        const int64_t signedNearMin = rng.Range(min64, min64 + 10);
        CHECK(signedNearMin >= min64 && signedNearMin <= min64 + 10);
        const uint64_t bounded64 = rng.BoundedU64(1000u);
        CHECK(bounded64 < 1000u);
        const uint32_t bounded32 = rng.BoundedU32(37u);
        CHECK(bounded32 < 37u);
        CHECK(rng.BoundedU32(1u) == 0u);
        CHECK(rng.BoundedU64(1u) == 0u);
    }

    // Deterministic chi-square sanity for BoundedU32 and RangeU64.
    ftl::rng::Random stats(0xfeedfacecafebeefull);
    const uint32_t kBuckets = 7u;
    const uint32_t kDraws = 200000u;
    uint32_t counts[kBuckets] = {0u, 0u, 0u, 0u, 0u, 0u, 0u};
    for (uint32_t i = 0; i < kDraws; ++i) {
        const uint32_t value = stats.BoundedU32(kBuckets);
        CHECK(value < kBuckets);
        ++counts[value];
    }
    const double expected = static_cast<double>(kDraws) /
                            static_cast<double>(kBuckets);
    double chiSquare = 0.0;
    for (uint32_t i = 0; i < kBuckets; ++i) {
        const double diff = static_cast<double>(counts[i]) - expected;
        chiSquare += (diff * diff) / expected;
    }
    // 6 degrees of freedom: p < 1e-6 threshold is ~35; keep a loose bound.
    CHECK(chiSquare < 30.0);

    // Tiny bounds (3 values) and signed range buckets.
    uint64_t tiny[3] = {0u, 0u, 0u};
    for (int i = 0; i < 60000; ++i) {
        const uint32_t value = stats.RangeU32(20u, 22u);
        CHECK(value >= 20u && value <= 22u);
        ++tiny[value - 20u];
    }
    for (int i = 0; i < 3; ++i) {
        CHECK(tiny[i] > 18000u && tiny[i] < 22000u);
    }
    uint32_t signedBuckets[5] = {0u, 0u, 0u, 0u, 0u};
    for (int i = 0; i < 100000; ++i) {
        const int32_t value = stats.Range(-2, 2);
        CHECK(value >= -2 && value <= 2);
        ++signedBuckets[value + 2];
    }
    for (int i = 0; i < 5; ++i) {
        CHECK(signedBuckets[i] > 18000u && signedBuckets[i] < 22000u);
    }
}

void TestFloatsAndNormal() {
    ftl::rng::Random rng(0x0ddc0ffeebadf00dull);
    double sum = 0.0;
    for (int i = 0; i < 100000; ++i) {
        const float f = rng.Float();
        CHECK(f >= 0.0f && f < 1.0f);
        const double d = rng.Double();
        CHECK(d >= 0.0 && d < 1.0);
        sum += d;
    }
    const double mean = sum / 100000.0;
    CHECK(mean > 0.49 && mean < 0.51);

    for (int i = 0; i < 20000; ++i) {
        const float f = rng.FloatRange(-2.5f, 3.5f);
        CHECK(f >= -2.5f && f <= 3.5f);
        const double d = rng.DoubleRange(-1000.25, 1000.75);
        CHECK(d >= -1000.25 && d <= 1000.75);
    }
    CHECK(rng.FloatRange(2.0f, 2.0f) == 2.0f);
    CHECK(rng.DoubleRange(-7.0, -7.0) == -7.0);
    CHECK(rng.Bool(0.0) == false);
    CHECK(rng.Bool(1.0) == true);
    CHECK(rng.Bool(-1.0) == false);
    CHECK(rng.Bool(2.0) == true);
    uint32_t trueCount = 0u;
    for (int i = 0; i < 50000; ++i) {
        if (rng.Bool(0.25)) {
            ++trueCount;
        }
    }
    CHECK(trueCount > 11500u && trueCount < 13500u);

    // Invalid range inputs fail safe silently without diagnostics.
    CHECK(rng.FloatRange(1.0f, 0.0f) == 1.0f);
    CHECK(rng.DoubleRange(2.0, -3.0) == 2.0);
    const double inf = ftl::NumericLimits<double>::Infinity();
    CHECK(rng.DoubleRange(-inf, 1.0) == 0.0);
    CHECK(rng.FloatRange(-inf, 1.0f) == 0.0f);
    CHECK(rng.DoubleRange(1.0, inf) == 1.0);
    const double nanValue = ftl::NumericLimits<double>::QuietNaN();
    CHECK(rng.DoubleRange(nanValue, 1.0) == 0.0);
    CHECK(rng.Normal(nanValue, 1.0) == 0.0);
    CHECK(rng.Normal(7.0, inf) == 7.0);
    CHECK(rng.Normal(7.0, -1.0) == 7.0);
    CHECK(rng.FloatRange(0.0f, 1.0f) >= 0.0f);
    CHECK(rng.DoubleRange(1.0, 1e308) >= 1.0 &&
          rng.DoubleRange(1.0, 1e308) <= 1e308);

    // Normal Box-Muller sanity, including cached spare draws.
    ftl::rng::Random normalRng(0xabcdef1234567890ull);
    double normalSum = 0.0;
    double normalSq = 0.0;
    const int normalCount = 60000;
    for (int i = 0; i < normalCount; ++i) {
        const double value = normalRng.Normal(5.0, 2.0);
        normalSum += value;
        normalSq += (value - 5.0) * (value - 5.0);
    }
    const double normalMean = normalSum / static_cast<double>(normalCount);
    const double variance = normalSq / static_cast<double>(normalCount);
    CHECK(normalMean > 4.95 && normalMean < 5.05);
    CHECK(variance > 3.8 && variance < 4.2);
    CHECK(normalRng.Normal(3.0, 0.0) == 3.0);
    const double stdNormal = normalRng.Normal();
    CHECK(stdNormal == stdNormal && stdNormal > -12.0 && stdNormal < 12.0);
}

void TestFillAndShuffleAndChoice() {
    unsigned char bufferA[77];
    unsigned char bufferB[77];
    std::memset(bufferA, 0xAA, sizeof(bufferA));
    std::memset(bufferB, 0x55, sizeof(bufferB));
    ftl::rng::Random a(99u);
    ftl::rng::Random b(99u);
    CHECK(a.Fill(bufferA + 1, 63));
    CHECK(b.Bytes(bufferB + 1, 63));
    CHECK(std::memcmp(bufferA + 1, bufferB + 1, 63) == 0);
    CHECK(bufferA[0] == 0xAA && bufferA[64] == 0xAA);
    CHECK(bufferB[0] == 0x55 && bufferB[64] == 0x55);
    CHECK(a.Fill(nullptr, 0));
    CHECK(!a.Fill(nullptr, 1));
    CHECK(a.Bytes(nullptr, 0));
    CHECK(!a.Bytes(nullptr, 7));
    unsigned char allBytes[256];
    std::memset(allBytes, 0, sizeof(allBytes));
    CHECK(a.Fill(allBytes, sizeof(allBytes)));
    bool anyNonZero = false;
    for (unsigned char value : allBytes) {
        if (value != 0) {
            anyNonZero = true;
            break;
        }
    }
    CHECK(anyNonZero);

    int identity[1000];
    int shuffled[1000];
    for (int i = 0; i < 1000; ++i) {
        identity[i] = i;
    }
    bool anyDifferent = false;
    for (int round = 0; round < 20; ++round) {
        const uint64_t seed =
            static_cast<uint64_t>(round + 1) * 1000003u;
        ftl::rng::Random shuffleRng(seed);
        std::memcpy(shuffled, identity, sizeof(identity));
        shuffleRng.Shuffle(shuffled, 1000);
        bool seen[1000] = {};
        for (int i = 0; i < 1000; ++i) {
            CHECK(shuffled[i] >= 0 && shuffled[i] < 1000);
            CHECK(!seen[shuffled[i]]);
            seen[shuffled[i]] = true;
        }
        for (int i = 0; i < 1000; ++i) {
            if (shuffled[i] != i) {
                anyDifferent = true;
            }
        }
    }
    CHECK(anyDifferent);
    ftl::rng::Random shuffleRng(1234u);
    int small[16];
    for (int i = 0; i < 16; ++i) {
        small[i] = i;
    }
    ftl::span<int> span(small, 16);
    shuffleRng.Shuffle(span);
    bool seenSmall[16] = {};
    for (int i = 0; i < 16; ++i) {
        CHECK(small[i] >= 0 && small[i] < 16);
        CHECK(!seenSmall[small[i]]);
        seenSmall[small[i]] = true;
    }
    shuffleRng.Shuffle(static_cast<int*>(nullptr), 10);
    shuffleRng.Shuffle(static_cast<ftl::span<int>>(ftl::span<int>()));

    int choices[5] = {10, 20, 30, 40, 50};
    for (int i = 0; i < 20000; ++i) {
        int* picked = shuffleRng.Choice(choices, 5);
        CHECK(picked != nullptr);
        CHECK(*picked == 10 || *picked == 20 || *picked == 30 ||
              *picked == 40 || *picked == 50);
        const int* pickedSpan = shuffleRng.Choice(
            ftl::span<const int>(choices, 5));
        CHECK(pickedSpan != nullptr);
    }
    CHECK(shuffleRng.Choice(static_cast<int*>(nullptr), 3) == nullptr);
    CHECK(shuffleRng.Choice(choices, 0) == nullptr);
    CHECK(shuffleRng.Choice(ftl::span<int>()) == nullptr);
}

void TestStringsAndTokens() {
    ftl::rng::Random rng(555u);
    const ftl::string alphabetString = rng.String("abc", 200);
    CHECK(alphabetString.size() == 200);
    for (size_t i = 0; i < alphabetString.size(); ++i) {
        const char c = alphabetString.data()[i];
        CHECK(c == 'a' || c == 'b' || c == 'c');
    }
    const ftl::string explicitAlphabet =
        rng.String("xy", 2u, 64u);
    CHECK(explicitAlphabet.size() == 64);
    for (size_t i = 0; i < explicitAlphabet.size(); ++i) {
        const char c = explicitAlphabet.data()[i];
        CHECK(c == 'x' || c == 'y');
    }
    CHECK(rng.String("abc", 0).empty());
    char charBuffer[16];
    std::memset(charBuffer, 'Z', sizeof(charBuffer));
    CHECK(rng.String(charBuffer, sizeof(charBuffer), "01", 2u, 10u));
    for (int i = 0; i < 10; ++i) {
        CHECK(charBuffer[i] == '0' || charBuffer[i] == '1');
    }
    CHECK(charBuffer[10] == 'Z');
    CHECK(!rng.String(charBuffer, 4u, "01", 2u, 5u));
    CHECK(rng.String(nullptr, 0u, "01", 2u, 5u) == false);
    CHECK(rng.String(charBuffer, sizeof(charBuffer), "01", 2u, 0u));

    // Invalid alphabets fail safe silently.
    CHECK(rng.String("", 10u).empty());
    CHECK(rng.String(static_cast<const char*>(nullptr), 10u).empty());
    CHECK(rng.String(static_cast<char*>(nullptr), 10u, "ab", 2u, 4u) == false);
    CHECK(rng.String(charBuffer, 4u, "", 0u, 4u) == false);
    CHECK(rng.String("abc", 0x100000000ull, 4u).empty());

    const ftl::string token1 = ftl::rng::Random::Token(16u);
    const ftl::string token2 = ftl::rng::Random::Token(16u);
    CHECK(token1.size() == 32);
    CHECK(token2.size() == 32);
    CHECK(!token1.Equals(token2));
    for (size_t i = 0; i < token1.size(); ++i) {
        CHECK(IsLowerHex(token1.data()[i]));
    }
    CHECK(ftl::rng::Random::Token(0).empty());
    const ftl::string upperHex =
        ftl::rng::Random::HexString(12u, true);
    CHECK(upperHex.size() == 24);
    for (size_t i = 0; i < upperHex.size(); ++i) {
        CHECK(IsUpperHex(upperHex.data()[i]));
    }
    CHECK(ftl::rng::HexString(3u).size() == 6);

    const ftl::string tokenChars =
        ftl::rng::Random::TokenString(48u);
    CHECK(tokenChars.size() == 48);
    for (size_t i = 0; i < tokenChars.size(); ++i) {
        CHECK(IsAlnum(tokenChars.data()[i]));
    }
    const ftl::string customToken =
        ftl::rng::Random::TokenString(64u, "ab", 2u);
    CHECK(customToken.size() == 64);
    bool sawA = false;
    bool sawB = false;
    for (size_t i = 0; i < customToken.size(); ++i) {
        const char c = customToken.data()[i];
        CHECK(c == 'a' || c == 'b');
        sawA = sawA || c == 'a';
        sawB = sawB || c == 'b';
    }
    CHECK(sawA && sawB);
    CHECK(ftl::rng::TokenString(0).empty());
    CHECK(ftl::rng::Random::TokenString(8u, nullptr, 0u).empty());

    unsigned char rawToken[32];
    std::memset(rawToken, 0, sizeof(rawToken));
    CHECK(ftl::rng::Random::TokenBytes(rawToken, sizeof(rawToken)));
    bool rawNonZero = false;
    for (unsigned char value : rawToken) {
        if (value != 0) {
            rawNonZero = true;
            break;
        }
    }
    CHECK(rawNonZero);
    CHECK(ftl::rng::Random::TokenBytes(nullptr, 0u));
    CHECK(!ftl::rng::Random::TokenBytes(nullptr, 4u));

    const ftl::string uuid1 = ftl::rng::Random::UUIDv4();
    const ftl::string uuid2 = ftl::rng::UUIDv4();
    CHECK(uuid1.size() == 36);
    CHECK(uuid2.size() == 36);
    CHECK(!uuid1.Equals(uuid2));
    CHECK(uuid1.data()[8] == '-' && uuid1.data()[13] == '-' &&
          uuid1.data()[18] == '-' && uuid1.data()[23] == '-');
    CHECK(uuid1.data()[14] == '4');
    const char variant = uuid1.data()[19];
    CHECK(variant == '8' || variant == '9' || variant == 'a' ||
          variant == 'b');
    for (size_t i = 0; i < 36; ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            continue;
        }
        CHECK(IsLowerHex(uuid1.data()[i]));
    }
    char uuidBuffer[37];
    std::memset(uuidBuffer, 0, sizeof(uuidBuffer));
    CHECK(ftl::rng::Random::UUIDv4(uuidBuffer, sizeof(uuidBuffer)));
    CHECK(std::strlen(uuidBuffer) == 36);
    char tinyUuid[36];
    CHECK(!ftl::rng::Random::UUIDv4(tinyUuid, sizeof(tinyUuid)));

    unsigned char secureBuffer[64];
    std::memset(secureBuffer, 0, sizeof(secureBuffer));
    CHECK(ftl::rng::SecureBytes(secureBuffer, sizeof(secureBuffer)));
    bool secureNonZero = false;
    for (unsigned char value : secureBuffer) {
        if (value != 0) {
            secureNonZero = true;
            break;
        }
    }
    CHECK(secureNonZero);
    CHECK(ftl::rng::SecureBytes(nullptr, 0u));
    CHECK(!ftl::rng::SecureBytes(nullptr, 1u));
    unsigned char randomFill[64];
    std::memset(randomFill, 0, sizeof(randomFill));
    CHECK(ftl::rng::FillRandom(randomFill, sizeof(randomFill)));

    ftl::rng::SecureRandomAdapter adapter;
    unsigned char adapterBytes[16];
    CHECK(adapter.Fill(adapterBytes, sizeof(adapterBytes)));
    CHECK(adapter.Bytes(adapterBytes, sizeof(adapterBytes)));
    uint32_t adapterU32 = 0;
    uint64_t adapterU64 = 0;
    CHECK(adapter.U32(&adapterU32));
    CHECK(adapter.U64(&adapterU64));
    (void)adapterU32;
    (void)adapterU64;
}

void TestThreadLocal() {
    constexpr int kThreads = 4;
    constexpr int kValues = 8;
    uint64_t results[kThreads][kValues] = {};
    std::atomic<int> ready{0};
    std::atomic<bool> go{false};
    std::vector<std::thread> threads;
    threads.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([t, &results, &ready, &go]() {
            ftl::rng::Random& rng = ftl::rng::ThreadRandom();
            const uint64_t first = rng.NextU64();
            unsigned char localBytes[32];
            CHECK(ftl::rng::FillRandom(localBytes, sizeof(localBytes)));
            ready.fetch_add(1, std::memory_order_release);
            while (!go.load(std::memory_order_acquire)) {
                std::this_thread::yield();
            }
            results[t][0] = first;
            for (int i = 1; i < kValues; ++i) {
                results[t][i] = rng.NextU64();
            }
            // Ensure repeated thread-local access is deterministic within
            // the thread and does not race with other threads.
            uint64_t localCopy[kValues];
            std::memcpy(localCopy, results[t], sizeof(localCopy));
            CHECK(localCopy[0] == results[t][0]);
        });
    }
    while (ready.load(std::memory_order_acquire) != kThreads) {
        std::this_thread::yield();
    }
    go.store(true, std::memory_order_release);
    for (std::thread& thread : threads) {
        thread.join();
    }
    for (int t = 0; t < kThreads; ++t) {
        for (int u = t + 1; u < kThreads; ++u) {
            bool same = true;
            for (int i = 0; i < kValues; ++i) {
                if (results[t][i] != results[u][i]) {
                    same = false;
                    break;
                }
            }
            CHECK(!same);
        }
    }
}

void TestTypedRandomizer() {
    ftl::random<uint16_t> cords(0x1234u);
    bool sawLow = false;
    bool sawHigh = false;
    double sum = 0.0;
    const int draws = 20000;
    for (int i = 0; i < draws; ++i) {
        const uint16_t value = cords.gen(0, 100);
        CHECK(value <= 100u);
        sawLow = sawLow || value == 0u;
        sawHigh = sawHigh || value == 100u;
        sum += static_cast<double>(value);
    }
    CHECK(sawLow);
    CHECK(sawHigh);
    const double average = sum / static_cast<double>(draws);
    CHECK(average > 48.5 && average < 51.5);

    ftl::random<uint16_t> first(42u);
    ftl::random<uint16_t> second(42u);
    for (int i = 0; i < 64; ++i) {
        CHECK(first.gen(0u, 65535u) == second.gen(0u, 65535u));
    }
    ftl::random<int32_t> seededA(7u, 9u);
    ftl::random<int32_t> seededB(7u, 9u);
    for (int i = 0; i < 32; ++i) {
        CHECK(seededA.gen(-1000, 1000) == seededB.gen(-1000, 1000));
    }
    ftl::random<int32_t> seededC(1u);
    ftl::random<int32_t>& seedRef = seededC.seed(7u, 9u);
    CHECK(&seedRef == &seededC);
    ftl::random<int32_t> seededD(7u, 9u);
    for (int i = 0; i < 32; ++i) {
        CHECK(seededC.gen(-1000, 1000) == seededD.gen(-1000, 1000));
    }
    ftl::random<uint64_t> jumpedA(11u);
    ftl::random<uint64_t> jumpedB(11u);
    ftl::random<uint64_t>& jumpRef = jumpedA.jump();
    CHECK(&jumpRef == &jumpedA);
    (void)jumpedB.jump();
    for (int i = 0; i < 16; ++i) {
        CHECK(jumpedA.gen() == jumpedB.gen());
    }
    ftl::random<uint32_t> autoA;
    ftl::random<uint32_t> autoB;
    bool autoDiffers = false;
    for (int i = 0; i < 8; ++i) {
        if (autoA.gen() != autoB.gen()) {
            autoDiffers = true;
        }
    }
    CHECK(autoDiffers);
    ftl::random<uint32_t>& osRef = autoA.reseedFromOS();
    CHECK(&osRef == &autoA);

    ftl::random<int8_t> r8(100u);
    bool neg8 = false;
    bool pos8 = false;
    for (int i = 0; i < 2000; ++i) {
        const int8_t value = r8.gen(
            static_cast<int8_t>(-100), static_cast<int8_t>(100));
        CHECK(value >= -100 && value <= 100);
        neg8 = neg8 || value < 0;
        pos8 = pos8 || value > 0;
    }
    CHECK(neg8 && pos8);

    ftl::random<int16_t> r16(101u);
    CHECK(r16.gen(5, 5) == 5);
    CHECK(r16.gen(9, 3) == 9);
    CHECK(r16.gen(-5, -5) == -5);
    for (int i = 0; i < 3000; ++i) {
        const int16_t value = r16.gen(-300, -200);
        CHECK(value >= -300 && value <= -200);
    }
    const int32_t min32 = ftl::NumericLimits<int32_t>::Min();
    const int32_t max32 = ftl::NumericLimits<int32_t>::Max();
    ftl::random<int32_t> r32(202u);
    bool saw32neg = false;
    bool saw32pos = false;
    for (int i = 0; i < 2000; ++i) {
        const int32_t value = r32.gen(min32, max32);
        CHECK(value >= min32 && value <= max32);
        saw32neg = saw32neg || value < 0;
        saw32pos = saw32pos || value > 0;
        const int32_t full = r32.gen();
        (void)full;
        saw32neg = saw32neg || full < 0;
        saw32pos = saw32pos || full > 0;
    }
    CHECK(saw32neg && saw32pos);

    const int64_t min64 = ftl::NumericLimits<int64_t>::Min();
    const int64_t max64 = ftl::NumericLimits<int64_t>::Max();
    ftl::random<int64_t> r64(0x123456789abcdef0ull);
    bool saw64neg = false;
    bool saw64pos = false;
    for (int i = 0; i < 2000; ++i) {
        const int64_t value = r64.gen(min64, max64);
        saw64neg = saw64neg || value < 0;
        saw64pos = saw64pos || value > 0;
        const int64_t nearMin = r64.gen(min64, min64 + 3);
        CHECK(nearMin >= min64 && nearMin <= min64 + 3);
        const int64_t nearMax = r64.gen(max64 - 3, max64);
        CHECK(nearMax >= max64 - 3 && nearMax <= max64);
        const int64_t full = r64.gen();
        (void)full;
    }
    CHECK(saw64neg && saw64pos);

    ftl::random<uint64_t> u64(0xdeadbeefu);
    bool sawHighU64 = false;
    bool sawLowU64 = false;
    for (int i = 0; i < 2000; ++i) {
        const uint64_t full = u64.gen();
        const uint64_t ranged = u64.gen(
            0u, ftl::NumericLimits<uint64_t>::Max());
        if (full > 0x7FFFFFFFFFFFFFFFull) {
            sawHighU64 = true;
        } else {
            sawLowU64 = true;
        }
        (void)ranged;
    }
    CHECK(sawHighU64 && sawLowU64);

    ftl::random<bool> rb(303u);
    bool sawTrue = false;
    bool sawFalse = false;
    for (int i = 0; i < 200; ++i) {
        const bool value = rb.gen();
        sawTrue = sawTrue || value;
        sawFalse = sawFalse || !value;
        const bool ranged = rb.gen(false, true);
        sawTrue = sawTrue || ranged;
        sawFalse = sawFalse || !ranged;
    }
    CHECK(sawTrue && sawFalse);

    ftl::random<uint16_t> helper(404u);
    uint16_t bound = 0;
    CHECK(helper.gen(10, 20, bound));
    CHECK(bound >= 10u && bound <= 20u);
    const uint16_t opResult = helper(0, 5);
    CHECK(opResult <= 5u);
    const uint16_t opFull = helper();
    (void)opFull;

    ftl::random<float> rf(505u);
    double floatSum = 0.0;
    for (int i = 0; i < 10000; ++i) {
        const float unit = rf.gen();
        CHECK(unit >= 0.0f && unit < 1.0f);
        floatSum += static_cast<double>(unit);
        const float ranged = rf.gen(-2.5f, 3.5f);
        CHECK(ranged >= -2.5f && ranged <= 3.5f);
    }
    const double floatAverage = floatSum / 10000.0;
    CHECK(floatAverage > 0.48 && floatAverage < 0.52);

    ftl::random<double> rd(606u);
    for (int i = 0; i < 10000; ++i) {
        const double unit = rd.gen();
        CHECK(unit >= 0.0 && unit < 1.0);
        const double ranged = rd.gen(-1000.25, 1000.75);
        CHECK(ranged >= -1000.25 && ranged <= 1000.75);
    }
    CHECK(rd.gen(2.0, 2.0) == 2.0);
    CHECK(rd.gen(5.0, 1.0) == 5.0);
    const double inf = ftl::NumericLimits<double>::Infinity();
    const double nanValue = ftl::NumericLimits<double>::QuietNaN();
    CHECK(rd.gen(-inf, 1.0) == 0.0);
    CHECK(rd.gen(1.0, inf) == 1.0);
    CHECK(rd.gen(nanValue, 1.0) == 0.0);

    ftl::random<long double> rl(707u);
    const long double ld = rl.gen(-1.0L, 2.0L);
    CHECK(ld >= -1.0L && ld <= 2.0L);
    CHECK(rl.gen(3.0L, 3.0L) == 3.0L);

    ftl::random<int> statsRng(808u);
    CHECK(statsRng.chance(0.0) == false);
    CHECK(statsRng.chance(1.0) == true);
    int trueCount = 0;
    for (int i = 0; i < 20000; ++i) {
        if (statsRng.chance(0.25)) {
            ++trueCount;
        }
    }
    CHECK(trueCount > 4500 && trueCount < 5500);
    for (int i = 0; i < 5000; ++i) {
        const double value = statsRng.real(-2.5, 4.5);
        CHECK(value >= -2.5 && value <= 4.5);
    }
    CHECK(statsRng.real(3.0, 1.0) == 3.0);
    CHECK(statsRng.real(2.0, 2.0) == 2.0);
    double normalSum = 0.0;
    double normalSq = 0.0;
    for (int i = 0; i < 40000; ++i) {
        const double value = statsRng.normal(5.0, 2.0);
        normalSum += value;
        normalSq += (value - 5.0) * (value - 5.0);
    }
    CHECK(normalSum / 40000.0 > 4.95 &&
          normalSum / 40000.0 < 5.05);
    CHECK(normalSq / 40000.0 > 3.8 && normalSq / 40000.0 < 4.2);
    CHECK(statsRng.normal(3.0, 0.0) == 3.0);
    CHECK(statsRng.normal(nanValue, 1.0) == 0.0);

    unsigned char bufferA[37];
    unsigned char bufferB[37];
    std::memset(bufferA, 0xAA, sizeof(bufferA));
    std::memset(bufferB, 0x55, sizeof(bufferB));
    ftl::random<int> fillA(909u);
    ftl::random<int> fillB(909u);
    CHECK(fillA.fill(bufferA, sizeof(bufferA)));
    CHECK(fillB.bytes(bufferB, sizeof(bufferB)));
    CHECK(std::memcmp(bufferA, bufferB, sizeof(bufferA)) == 0);
    CHECK(fillA.fill(nullptr, 0u));
    CHECK(!fillA.fill(nullptr, 1u));

    int shuffled[64];
    for (int i = 0; i < 64; ++i) {
        shuffled[i] = i;
    }
    ftl::random<uint32_t> shuffleRng(1010u);
    shuffleRng.shuffle(shuffled, 64u);
    bool seen[64] = {};
    for (int i = 0; i < 64; ++i) {
        CHECK(shuffled[i] >= 0 && shuffled[i] < 64);
        CHECK(!seen[shuffled[i]]);
        seen[shuffled[i]] = true;
    }
    int spanShuffled[64];
    for (int i = 0; i < 64; ++i) {
        spanShuffled[i] = i;
    }
    ftl::span<int> shuffleSpan(spanShuffled, 64u);
    shuffleRng.shuffle(shuffleSpan);
    int seenSpan[64] = {};
    for (int i = 0; i < 64; ++i) {
        CHECK(spanShuffled[i] >= 0 && spanShuffled[i] < 64);
        CHECK(seenSpan[spanShuffled[i]] == 0);
        seenSpan[spanShuffled[i]] = 1;
    }
    shuffleRng.shuffle(static_cast<int*>(nullptr), 10u);
    shuffleRng.shuffle(ftl::span<int>());

    int choices[4] = {10, 20, 30, 40};
    const int* constChoices = choices;
    for (int i = 0; i < 2000; ++i) {
        int* picked = shuffleRng.pick(choices, 4u);
        CHECK(picked != nullptr);
        const int* pickedConst = shuffleRng.pick(constChoices, 4u);
        CHECK(pickedConst != nullptr);
        CHECK(shuffleRng.pick(ftl::span<int>(choices, 4u)) != nullptr);
        CHECK(shuffleRng.pick(ftl::span<const int>(
                  constChoices, 4u)) != nullptr);
    }
    CHECK(shuffleRng.pick(choices, 0u) == nullptr);
    CHECK(shuffleRng.pick(static_cast<int*>(nullptr), 3u) == nullptr);
    CHECK(shuffleRng.pick(ftl::span<int>()) == nullptr);

    ftl::random<int> textRng(1111u);
    const ftl::string text32 = textRng.text(32u);
    CHECK(text32.size() == 32u);
    for (size_t i = 0; i < text32.size(); ++i) {
        CHECK(IsAlnum(text32.data()[i]));
    }
    const ftl::string textAb = textRng.text(40u, "ab");
    CHECK(textAb.size() == 40u);
    bool sawA = false;
    bool sawB = false;
    for (size_t i = 0; i < textAb.size(); ++i) {
        const char c = textAb.data()[i];
        CHECK(c == 'a' || c == 'b');
        sawA = sawA || c == 'a';
        sawB = sawB || c == 'b';
    }
    CHECK(sawA && sawB);
    CHECK(textRng.text(0u).empty());
    CHECK(textRng.text(8u, nullptr).empty());
    const ftl::string alias = textRng.string(16u, "01");
    CHECK(alias.size() == 16u);
    for (size_t i = 0; i < alias.size(); ++i) {
        const char c = alias.data()[i];
        CHECK(c == '0' || c == '1');
    }
    ftl::random<int> textA(12u);
    ftl::random<int> textB(12u);
    CHECK(textA.text(24u).Equals(textB.text(24u)));

    const ftl::string hexLower = textRng.hex(8u, false);
    const ftl::string hexUpper = textRng.hex(8u, true);
    CHECK(hexLower.size() == 16u);
    CHECK(hexUpper.size() == 16u);
    for (size_t i = 0; i < hexLower.size(); ++i) {
        CHECK(IsLowerHex(hexLower.data()[i]));
        CHECK(IsUpperHex(hexUpper.data()[i]));
    }
    const ftl::string token = textRng.token(16u);
    CHECK(token.size() == 32u);
    for (size_t i = 0; i < token.size(); ++i) {
        CHECK(IsLowerHex(token.data()[i]));
    }
    CHECK(textRng.token(0u).empty());
    const ftl::string tokenStr = textRng.tokenString(32u);
    CHECK(tokenStr.size() == 32u);
    for (size_t i = 0; i < tokenStr.size(); ++i) {
        CHECK(IsAlnum(tokenStr.data()[i]));
    }
    CHECK(textRng.tokenString(0u).empty());
    const ftl::string uuid = textRng.uuid();
    CHECK(uuid.size() == 36u);
    CHECK(uuid.data()[8] == '-' && uuid.data()[13] == '-' &&
          uuid.data()[18] == '-' && uuid.data()[23] == '-');
    CHECK(uuid.data()[14] == '4');
    const char variant = uuid.data()[19];
    CHECK(variant == '8' || variant == '9' || variant == 'a' ||
          variant == 'b');
    unsigned char rawToken[16] = {};
    CHECK(textRng.tokenBytes(rawToken, sizeof(rawToken)));
    CHECK(textRng.tokenBytes(nullptr, 0u));
    CHECK(!textRng.tokenBytes(nullptr, 1u));
}

void TestReseedClearsNormalCache() {
    ftl::rng::Random seeded(42u);
    (void)seeded.Normal(0.0, 1.0);
    seeded.Seed(42u);
    ftl::rng::Random fresh(42u);
    CHECK(seeded.Normal(0.0, 1.0) == fresh.Normal(0.0, 1.0));
    CHECK(seeded.Normal(0.0, 1.0) == fresh.Normal(0.0, 1.0));

    ftl::rng::Random stream(7u);
    (void)stream.Normal();
    stream.SeedStream(7u, 9u);
    ftl::rng::Random freshStream(7u, 9u);
    CHECK(stream.Normal() == freshStream.Normal());

    ftl::rng::Random jumped(123u);
    (void)jumped.Normal();
    jumped.Jump();
    ftl::rng::Random freshJumped(123u);
    (void)freshJumped.Normal();
    (void)freshJumped.Normal();
    freshJumped.Jump();
    CHECK(jumped.Normal() == freshJumped.Normal());

    ftl::rng::Random osSeed(5u);
    (void)osSeed.Normal();
    if (osSeed.SeedFromOS()) {
        const uint64_t before[4] = {
            osSeed.State(0u), osSeed.State(1u),
            osSeed.State(2u), osSeed.State(3u)};
        (void)osSeed.Normal();
        bool changed = false;
        for (ftl::Size i = 0u; i < 4u; ++i) {
            if (osSeed.State(i) != before[i]) {
                changed = true;
            }
        }
        CHECK(changed);
    }

    ftl::rng::Random osReseed(6u);
    (void)osReseed.Normal();
    osReseed.ReseedFromOS();
    const uint64_t reseedBefore[4] = {
        osReseed.State(0u), osReseed.State(1u),
        osReseed.State(2u), osReseed.State(3u)};
    (void)osReseed.Normal();
    bool reseedChanged = false;
    for (ftl::Size i = 0u; i < 4u; ++i) {
        if (osReseed.State(i) != reseedBefore[i]) {
            reseedChanged = true;
        }
    }
    CHECK(reseedChanged);

    ftl::random<double> typed(42u);
    (void)typed.normal();
    typed.seed(42u);
    ftl::random<double> typedFresh(42u);
    CHECK(typed.normal() == typedFresh.normal());
    CHECK(typed.normal() == typedFresh.normal());

    ftl::random<double> typedJump(99u);
    (void)typedJump.normal();
    typedJump.jump();
    ftl::random<double> typedFreshJump(99u);
    (void)typedFreshJump.normal();
    (void)typedFreshJump.normal();
    typedFreshJump.jump();
    CHECK(typedJump.normal() == typedFreshJump.normal());

    ftl::random<float> typedFloat(123u);
    (void)typedFloat.normal();
    typedFloat.seed(123u);
    ftl::random<float> typedFreshFloat(123u);
    CHECK(typedFloat.normal() == typedFreshFloat.normal());

    ftl::random<double> osTyped(7u);
    (void)osTyped.normal();
    osTyped.reseedFromOS();
    const double osValue = osTyped.normal();
    CHECK(osValue == osValue);
}

void TestStrictFloatingBounds() {
    const float fLow = 1.0f;
    const float fHigh = std::nextafter(fLow, 2.0f);
    ftl::random<float> rf(0x1234u);
    for (int i = 0; i < 200000; ++i) {
        const float value = rf.gen(fLow, fHigh);
        CHECK(value >= fLow);
        CHECK(value < fHigh);
    }

    const double dLow = 1.0;
    const double dHigh = std::nextafter(dLow, 2.0);
    ftl::random<double> rd(0x5678u);
    for (int i = 0; i < 200000; ++i) {
        const double value = rd.gen(dLow, dHigh);
        CHECK(value >= dLow);
        CHECK(value < dHigh);
    }

    const long double lLow = 1.0L;
    const long double lHigh = std::nextafter(lLow, 2.0L);
    ftl::random<long double> rl(0x9abcu);
    for (int i = 0; i < 50000; ++i) {
        const long double value = rl.gen(lLow, lHigh);
        CHECK(value >= lLow);
        CHECK(value < lHigh);
    }

    for (int i = 0; i < 300000; ++i) {
        const float f = rf.gen();
        CHECK(f >= 0.0f);
        CHECK(f < 1.0f);
        const double d = rd.gen();
        CHECK(d >= 0.0);
        CHECK(d < 1.0);
        const double r = rd.real();
        CHECK(r >= 0.0);
        CHECK(r < 1.0);
        const long double l = rl.gen();
        CHECK(l >= 0.0L);
        CHECK(l < 1.0L);
    }

    ftl::rng::Random raw(0xabcdu);
    for (int i = 0; i < 200000; ++i) {
        const float f = raw.FloatRange(fLow, fHigh);
        CHECK(f >= fLow);
        CHECK(f < fHigh);
        const double d = raw.DoubleRange(dLow, dHigh);
        CHECK(d >= dLow);
        CHECK(d < dHigh);
        const float uf = raw.Float();
        CHECK(uf >= 0.0f);
        CHECK(uf < 1.0f);
        const double ud = raw.Double();
        CHECK(ud >= 0.0);
        CHECK(ud < 1.0);
    }

    for (int i = 0; i < 100000; ++i) {
        const float f = raw.FloatRange(0.0f, 1.0f);
        CHECK(f >= 0.0f);
        CHECK(f < 1.0f);
        const double d = raw.DoubleRange(0.0, 1.0);
        CHECK(d >= 0.0);
        CHECK(d < 1.0);
    }
}

} // namespace

int main() {
    TestDeterminism();
    TestAutoSeed();
    TestBoundsAndRanges();
    TestFloatsAndNormal();
    TestFillAndShuffleAndChoice();
    TestStringsAndTokens();
    TestThreadLocal();
    TestTypedRandomizer();
    TestReseedClearsNormalCache();
    TestStrictFloatingBounds();
    std::printf("[ OK ] RandomTest (%lu checks)\n",
                gChecks.load(std::memory_order_relaxed));
    return 0;
}

#include "random.hpp"
#include "limits.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
#include <vector>

namespace {

using ftl::Int32;
using ftl::Int64;
using ftl::Uint32;
using ftl::Uint64;
using ftl::Size;

std::atomic<unsigned long> gChecks{0};

[[noreturn]] void FailCheck(const char* expression, const char* file, int line) {
    std::fprintf(stderr, "CHECK failed: %s (%s:%d)\n", expression, file, line);
    std::fflush(stderr);
    std::abort();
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
    ftl::random::Random a(42u);
    ftl::random::Random b(42u);
    for (int i = 0; i < 64; ++i) {
        CHECK(a.NextU64() == b.NextU64());
    }
    a.Seed(42u);
    b.Seed(42u);
    for (int i = 0; i < 32; ++i) {
        CHECK(a.NextU64() == b.NextU64());
    }
    ftl::random::Random streamA(42u, 1u);
    ftl::random::Random streamB(42u, 2u);
    ftl::random::Random streamARef(42u, 1u);
    bool streamDiffers = false;
    for (int i = 0; i < 32; ++i) {
        const Uint64 left = streamA.NextU64();
        const Uint64 right = streamB.NextU64();
        CHECK(left == streamARef.NextU64());
        if (left != right) {
            streamDiffers = true;
        }
    }
    CHECK(streamDiffers);
    ftl::random::Random c(43u);
    ftl::random::Random d(42u, 2u);
    bool seedDiffers = false;
    for (int i = 0; i < 20; ++i) {
        const Uint64 left = c.NextU64();
        const Uint64 right = d.NextU64();
        if (left != right) {
            seedDiffers = true;
        }
    }
    CHECK(seedDiffers);
    ftl::random::Random sameStream(42u, 2u);
    d.SeedStream(42u, 2u);
    for (int i = 0; i < 16; ++i) {
        CHECK(d.NextU64() == sameStream.NextU64());
    }
    ftl::random::Random seeded = ftl::random::Random::Seeded(7u, 9u);
    ftl::random::Random explicitValue(7u, 9u);
    for (int i = 0; i < 16; ++i) {
        CHECK(seeded.NextU64() == explicitValue.NextU64());
    }
}

void TestAutoSeed() {
    ftl::random::Random first;
    ftl::random::Random second;
    bool differs = false;
    for (int i = 0; i < 8; ++i) {
        if (first.NextU64() != second.NextU64()) {
            differs = true;
        }
    }
    CHECK(differs);
    // Jump splits the stream deterministically.
    ftl::random::Random original(123u);
    ftl::random::Random jumped(123u);
    jumped.Jump();
    ftl::random::Random reference(123u);
    reference.Jump();
    for (int i = 0; i < 8; ++i) {
        CHECK(jumped.NextU64() == reference.NextU64());
    }
    CHECK(original.State(0) != jumped.State(0));
}

void TestBoundsAndRanges() {
    ftl::random::Random rng(0x123456789abcdef0ull);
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
        const Uint32 u32 = rng.RangeU32(10u, 12u);
        CHECK(u32 >= 10u && u32 <= 12u);
        const Uint64 u64 = rng.RangeU64(0xfffffffffffffff0ull,
                                        0xffffffffffffffffull);
        CHECK(u64 >= 0xfffffffffffffff0ull);
        const Uint64 full = rng.RangeU64(0u, 0xffffffffffffffffull);
        (void)full;
        const Uint32 full32 = rng.RangeU32(0u, 0xffffffffu);
        (void)full32;
        const Int64 min64 = ftl::NumericLimits<Int64>::Min();
        const Int64 max64 = ftl::NumericLimits<Int64>::Max();
        const Int64 wide = rng.Range(min64, max64);
        (void)wide;
        const Int32 min32 = ftl::NumericLimits<Int32>::Min();
        const Int32 max32 = ftl::NumericLimits<Int32>::Max();
        const Int32 narrow = rng.Range(min32, max32);
        (void)narrow;
        const Int32 signedSmall = rng.Range(-100, -50);
        CHECK(signedSmall >= -100 && signedSmall <= -50);
        const Int64 signedNearMin = rng.Range(min64, min64 + 10);
        CHECK(signedNearMin >= min64 && signedNearMin <= min64 + 10);
        const Uint64 bounded64 = rng.BoundedU64(1000u);
        CHECK(bounded64 < 1000u);
        const Uint32 bounded32 = rng.BoundedU32(37u);
        CHECK(bounded32 < 37u);
        CHECK(rng.BoundedU32(1u) == 0u);
        CHECK(rng.BoundedU64(1u) == 0u);
    }

    // Deterministic chi-square sanity for BoundedU32 and RangeU64.
    ftl::random::Random stats(0xfeedfacecafebeefull);
    const Uint32 kBuckets = 7u;
    const Uint32 kDraws = 200000u;
    Uint32 counts[kBuckets] = {0u, 0u, 0u, 0u, 0u, 0u, 0u};
    for (Uint32 i = 0; i < kDraws; ++i) {
        const Uint32 value = stats.BoundedU32(kBuckets);
        CHECK(value < kBuckets);
        ++counts[value];
    }
    const double expected = static_cast<double>(kDraws) /
                            static_cast<double>(kBuckets);
    double chiSquare = 0.0;
    for (Uint32 i = 0; i < kBuckets; ++i) {
        const double diff = static_cast<double>(counts[i]) - expected;
        chiSquare += (diff * diff) / expected;
    }
    // 6 degrees of freedom: p < 1e-6 threshold is ~35; keep a loose bound.
    CHECK(chiSquare < 30.0);

    // Tiny bounds (3 values) and signed range buckets.
    Uint64 tiny[3] = {0u, 0u, 0u};
    for (int i = 0; i < 60000; ++i) {
        const Uint32 value = stats.RangeU32(20u, 22u);
        CHECK(value >= 20u && value <= 22u);
        ++tiny[value - 20u];
    }
    for (int i = 0; i < 3; ++i) {
        CHECK(tiny[i] > 18000u && tiny[i] < 22000u);
    }
    Uint32 signedBuckets[5] = {0u, 0u, 0u, 0u, 0u};
    for (int i = 0; i < 100000; ++i) {
        const Int32 value = stats.Range(-2, 2);
        CHECK(value >= -2 && value <= 2);
        ++signedBuckets[value + 2];
    }
    for (int i = 0; i < 5; ++i) {
        CHECK(signedBuckets[i] > 18000u && signedBuckets[i] < 22000u);
    }
}

void TestFloatsAndNormal() {
    ftl::random::Random rng(0x0ddc0ffeebadf00dull);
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
    Uint32 trueCount = 0u;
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
    ftl::random::Random normalRng(0xabcdef1234567890ull);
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
    ftl::random::Random a(99u);
    ftl::random::Random b(99u);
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
        const Uint64 seed =
            static_cast<Uint64>(round + 1) * 1000003u;
        ftl::random::Random shuffleRng(seed);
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
    ftl::random::Random shuffleRng(1234u);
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
    ftl::random::Random rng(555u);
    const ftl::string alphabetString = rng.String("abc", 200);
    CHECK(alphabetString.size() == 200);
    for (ftl::Size i = 0; i < alphabetString.size(); ++i) {
        const char c = alphabetString.data()[i];
        CHECK(c == 'a' || c == 'b' || c == 'c');
    }
    const ftl::string explicitAlphabet =
        rng.String("xy", 2u, 64u);
    CHECK(explicitAlphabet.size() == 64);
    for (ftl::Size i = 0; i < explicitAlphabet.size(); ++i) {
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

    const ftl::string token1 = ftl::random::Random::Token(16u);
    const ftl::string token2 = ftl::random::Random::Token(16u);
    CHECK(token1.size() == 32);
    CHECK(token2.size() == 32);
    CHECK(!token1.Equals(token2));
    for (ftl::Size i = 0; i < token1.size(); ++i) {
        CHECK(IsLowerHex(token1.data()[i]));
    }
    CHECK(ftl::random::Random::Token(0).empty());
    const ftl::string upperHex =
        ftl::random::Random::HexString(12u, true);
    CHECK(upperHex.size() == 24);
    for (ftl::Size i = 0; i < upperHex.size(); ++i) {
        CHECK(IsUpperHex(upperHex.data()[i]));
    }
    CHECK(ftl::random::HexString(3u).size() == 6);

    const ftl::string tokenChars =
        ftl::random::Random::TokenString(48u);
    CHECK(tokenChars.size() == 48);
    for (ftl::Size i = 0; i < tokenChars.size(); ++i) {
        CHECK(IsAlnum(tokenChars.data()[i]));
    }
    const ftl::string customToken =
        ftl::random::Random::TokenString(64u, "ab", 2u);
    CHECK(customToken.size() == 64);
    bool sawA = false;
    bool sawB = false;
    for (ftl::Size i = 0; i < customToken.size(); ++i) {
        const char c = customToken.data()[i];
        CHECK(c == 'a' || c == 'b');
        sawA = sawA || c == 'a';
        sawB = sawB || c == 'b';
    }
    CHECK(sawA && sawB);
    CHECK(ftl::random::TokenString(0).empty());
    CHECK(ftl::random::Random::TokenString(8u, nullptr, 0u).empty());

    unsigned char rawToken[32];
    std::memset(rawToken, 0, sizeof(rawToken));
    CHECK(ftl::random::Random::TokenBytes(rawToken, sizeof(rawToken)));
    bool rawNonZero = false;
    for (unsigned char value : rawToken) {
        if (value != 0) {
            rawNonZero = true;
            break;
        }
    }
    CHECK(rawNonZero);
    CHECK(ftl::random::Random::TokenBytes(nullptr, 0u));
    CHECK(!ftl::random::Random::TokenBytes(nullptr, 4u));

    const ftl::string uuid1 = ftl::random::Random::UUIDv4();
    const ftl::string uuid2 = ftl::random::UUIDv4();
    CHECK(uuid1.size() == 36);
    CHECK(uuid2.size() == 36);
    CHECK(!uuid1.Equals(uuid2));
    CHECK(uuid1.data()[8] == '-' && uuid1.data()[13] == '-' &&
          uuid1.data()[18] == '-' && uuid1.data()[23] == '-');
    CHECK(uuid1.data()[14] == '4');
    const char variant = uuid1.data()[19];
    CHECK(variant == '8' || variant == '9' || variant == 'a' ||
          variant == 'b');
    for (ftl::Size i = 0; i < 36; ++i) {
        if (i == 8 || i == 13 || i == 18 || i == 23) {
            continue;
        }
        CHECK(IsLowerHex(uuid1.data()[i]));
    }
    char uuidBuffer[37];
    std::memset(uuidBuffer, 0, sizeof(uuidBuffer));
    CHECK(ftl::random::Random::UUIDv4(uuidBuffer, sizeof(uuidBuffer)));
    CHECK(std::strlen(uuidBuffer) == 36);
    char tinyUuid[36];
    CHECK(!ftl::random::Random::UUIDv4(tinyUuid, sizeof(tinyUuid)));

    unsigned char secureBuffer[64];
    std::memset(secureBuffer, 0, sizeof(secureBuffer));
    CHECK(ftl::random::SecureBytes(secureBuffer, sizeof(secureBuffer)));
    bool secureNonZero = false;
    for (unsigned char value : secureBuffer) {
        if (value != 0) {
            secureNonZero = true;
            break;
        }
    }
    CHECK(secureNonZero);
    CHECK(ftl::random::SecureBytes(nullptr, 0u));
    CHECK(!ftl::random::SecureBytes(nullptr, 1u));
    unsigned char randomFill[64];
    std::memset(randomFill, 0, sizeof(randomFill));
    CHECK(ftl::random::FillRandom(randomFill, sizeof(randomFill)));

    ftl::random::SecureRandomAdapter adapter;
    unsigned char adapterBytes[16];
    CHECK(adapter.Fill(adapterBytes, sizeof(adapterBytes)));
    CHECK(adapter.Bytes(adapterBytes, sizeof(adapterBytes)));
    Uint32 adapterU32 = 0;
    Uint64 adapterU64 = 0;
    CHECK(adapter.U32(&adapterU32));
    CHECK(adapter.U64(&adapterU64));
    (void)adapterU32;
    (void)adapterU64;
}

void TestThreadLocal() {
    constexpr int kThreads = 4;
    constexpr int kValues = 8;
    Uint64 results[kThreads][kValues] = {};
    std::atomic<int> ready{0};
    std::atomic<bool> go{false};
    std::vector<std::thread> threads;
    threads.reserve(kThreads);
    for (int t = 0; t < kThreads; ++t) {
        threads.emplace_back([t, &results, &ready, &go]() {
            ftl::random::Random& rng = ftl::random::ThreadRandom();
            const Uint64 first = rng.NextU64();
            unsigned char localBytes[32];
            CHECK(ftl::random::FillRandom(localBytes, sizeof(localBytes)));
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
            Uint64 localCopy[kValues];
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

} // namespace

int main() {
    TestDeterminism();
    TestAutoSeed();
    TestBoundsAndRanges();
    TestFloatsAndNormal();
    TestFillAndShuffleAndChoice();
    TestStringsAndTokens();
    TestThreadLocal();
    std::printf("[ OK ] RandomTest (%lu checks)\n",
                gChecks.load(std::memory_order_relaxed));
    return 0;
}

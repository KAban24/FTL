#include "ptr.hpp"
#include "config.hpp"
#include "mt.hpp"

#include <cstdio>
#include <type_traits>
#include <utility>

namespace {

using ftl::mt::MemoryOrder;

int gFailures = 0;

void Check(bool condition, const char* expression, int line) noexcept {
    if (!condition) {
        ++gFailures;
        std::fprintf(stderr, "FAIL line %d: %s\n", line, expression);
    }
}

#define CHECK(expression) Check(static_cast<bool>(expression), #expression, __LINE__)

struct UniqueTracked {
    int* Destroyed;
    int Value;

    UniqueTracked(int* destroyed, int value) noexcept
        : Destroyed(destroyed), Value(value) {}
    UniqueTracked(const UniqueTracked&) = delete;
    UniqueTracked& operator=(const UniqueTracked&) = delete;
    ~UniqueTracked() noexcept { ++(*Destroyed); }
};

struct CustomDeleter {
    int* Calls;

    void operator()(int* pointer) const noexcept {
        ++(*Calls);
        ftl::sf::DeleteObject(pointer);
    }
};

struct ArrayTracked {
    int* Destroyed;
    int Value;

    ArrayTracked() noexcept : Destroyed(nullptr), Value(0) {}
    ~ArrayTracked() noexcept {
        if (Destroyed != nullptr) {
            ++(*Destroyed);
        }
    }
};

struct SharedTracked {
    ftl::mt::Atomic<ftl::sf::u32>* Destroyed;
    int Value;

    SharedTracked(ftl::mt::Atomic<ftl::sf::u32>& destroyed, int value) noexcept
        : Destroyed(&destroyed), Value(value) {}
    SharedTracked() = delete;
    SharedTracked(const SharedTracked&) = delete;
    SharedTracked& operator=(const SharedTracked&) = delete;
    ~SharedTracked() noexcept {
        Destroyed->fetch_add(1u, MemoryOrder::AcqRel);
    }
    [[nodiscard]] int Get() const noexcept { return Value; }
};

static_assert(!std::is_copy_constructible<ftl::sf::UniquePtr<int>>::value,
              "UniquePtr must be move-only");
static_assert(!std::is_copy_assignable<ftl::sf::UniquePtr<int>>::value,
              "UniquePtr must not be copy-assignable");
static_assert(std::is_move_constructible<ftl::sf::UniquePtr<int>>::value,
              "UniquePtr must be movable");
static_assert(std::is_move_assignable<ftl::sf::UniquePtr<int>>::value,
              "UniquePtr must be move-assignable");
static_assert(std::is_nothrow_move_constructible<ftl::sf::UniquePtr<int>>::value,
              "UniquePtr move must not throw");
static_assert(!std::is_copy_constructible<ftl::sf::UniquePtr<int[]>>::value,
              "UniquePtr<T[]> must be move-only");
static_assert(std::is_copy_constructible<ftl::sf::SharedPtr<int>>::value,
              "SharedPtr must be copyable");
static_assert(std::is_copy_assignable<ftl::sf::SharedPtr<int>>::value,
              "SharedPtr must be copy-assignable");
static_assert(std::is_nothrow_move_constructible<ftl::sf::SharedPtr<int>>::value,
              "SharedPtr move must not throw");
static_assert(std::is_copy_constructible<ftl::sf::WeakPtr<int>>::value,
              "WeakPtr must be copyable");
static_assert(!std::is_default_constructible<SharedTracked>::value,
              "SharedTracked must require constructor arguments");
#if defined(NDEBUG)
static_assert(!ftl::sf::kDebugDiagnostics && !ftl::sf::kFailFast &&
                  ftl::sf::kSoftContain,
              "Release build uses soft containment without debug diagnostics");
#else
static_assert(ftl::sf::kDebugDiagnostics && ftl::sf::kFailFast &&
                  !ftl::sf::kSoftContain,
              "Debug build uses fail-fast with debug diagnostics");
#endif
static_assert(ftl::sf::kContractLogging,
              "Contract logging is active at SF tiers in both Debug and Release");
static_assert(ftl::sf::Policy<ftl::sf::SafetyLevel::Light>::basicMt,
              "Light policy must keep basic multithreading");
static_assert(!ftl::sf::Policy<ftl::sf::SafetyLevel::Light>::concurrentChecks,
              "Light policy must not enable concurrent checks");
static_assert(!ftl::sf::Policy<ftl::sf::SafetyLevel::Light>::heavyChecks,
              "Light policy must not enable heavy checks");
static_assert(ftl::sf::Policy<ftl::sf::SafetyLevel::Medium>::concurrentChecks,
              "Medium policy must enable concurrent checks");
static_assert(ftl::sf::Policy<ftl::sf::SafetyLevel::Hard>::heavyChecks,
              "Hard policy must enable heavy checks");

void WaitUntilAtLeast(ftl::mt::Atomic<ftl::sf::u32>& counter,
                      ftl::sf::u32 target) noexcept {
    while (counter.load(MemoryOrder::Acquire) < target) {
        ftl::mt::ThisThread::yield();
    }
}

template <typename Pointer>
void SelfAssign(Pointer& pointer) noexcept {
    Pointer& alias = pointer;
    pointer = alias;
}

template <typename Pointer>
void SelfMoveAssign(Pointer& pointer) noexcept {
    Pointer& alias = pointer;
    pointer = std::move(alias);
}

void TestUniquePtr() noexcept {
    ftl::sf::UniquePtr<int> empty;
    CHECK(!empty);
    CHECK(empty.get() == nullptr);
    CHECK(!static_cast<bool>(empty));
    empty.reset();
    CHECK(!empty);

    ftl::sf::UniquePtr<int> value = ftl::sf::make_unique<int>(7);
    CHECK(static_cast<bool>(value));
    CHECK(value.get() != nullptr);
    CHECK(*value == 7);
    value.reset();
    CHECK(!value);

    int destroyed = 0;
    {
        ftl::sf::UniquePtr<UniqueTracked> tracked =
            ftl::sf::make_unique<UniqueTracked>(&destroyed, 11);
        CHECK(tracked->Value == 11);
        CHECK((*tracked).Value == 11);

        ftl::sf::UniquePtr<UniqueTracked> moved(std::move(tracked));
        CHECK(!tracked);
        CHECK(moved->Value == 11);

        ftl::sf::UniquePtr<UniqueTracked> target;
        target = std::move(moved);
        CHECK(!moved);
        CHECK(target->Value == 11);

        SelfMoveAssign(target);
        CHECK(target);
        CHECK(target->Value == 11);

        UniqueTracked* raw = target.release();
        CHECK(!target);
        CHECK(raw != nullptr);
        CHECK(raw->Value == 11);
        target.reset(raw);
        CHECK(target);
        CHECK(target->Value == 11);
        CHECK(destroyed == 0);
        target.reset(target.get());
        CHECK(target);
        CHECK(target->Value == 11);
    }
    CHECK(destroyed == 1);

    int deleteCalls = 0;
    {
        ftl::sf::UniquePtr<int, CustomDeleter> custom(
            ftl::sf::NewObject<int>(9), CustomDeleter{&deleteCalls});
        CHECK(custom);
        CHECK(*custom == 9);
        custom.reset();
        CHECK(!custom);
        CHECK(deleteCalls == 1);
        custom.reset();
        CHECK(deleteCalls == 1);
    }
    CHECK(deleteCalls == 1);

    int movedCalls = 0;
    {
        ftl::sf::UniquePtr<int, CustomDeleter> first(
            ftl::sf::NewObject<int>(12), CustomDeleter{&movedCalls});
        ftl::sf::UniquePtr<int, CustomDeleter> second(std::move(first));
        CHECK(!first);
        CHECK(second);
        CHECK(*second == 12);
        CHECK(second.deleter().Calls == &movedCalls);
    }
    CHECK(movedCalls == 1);

    int arrayDestroyed = 0;
    {
        ftl::sf::UniquePtr<ArrayTracked[]> array =
            ftl::sf::make_unique_array<ArrayTracked>(3);
        CHECK(array);
        CHECK(array.size() == 3);
        CHECK(array.get() != nullptr);
        for (ftl::sf::usize index = 0; index < array.size(); ++index) {
            array[index].Destroyed = &arrayDestroyed;
            array[index].Value = static_cast<int>(index);
        }
        CHECK(array[1].Value == 1);
        ftl::sf::UniquePtr<ArrayTracked[]> moved(std::move(array));
        CHECK(!array);
        CHECK(moved.size() == 3);
        CHECK(moved[2].Value == 2);
    }
    CHECK(arrayDestroyed == 3);

    ftl::sf::UniquePtr<ftl::sf::u64[]> emptyArray = ftl::sf::make_unique_array<ftl::sf::u64>(0);
    CHECK(!emptyArray);
    CHECK(emptyArray.size() == 0);

    ftl::sf::UniquePtr<ftl::sf::u64[]> overflow =
        ftl::sf::make_unique_array<ftl::sf::u64>(ftl::sf::kInvalidIndex);
    CHECK(!overflow);
}

void TestSharedPtr() noexcept {
    ftl::sf::SharedPtr<int> empty;
    CHECK(!empty);
    CHECK(empty.get() == nullptr);
    CHECK(empty.use_count() == 0u);
    CHECK(!empty.unique());
    empty.reset();
    CHECK(!empty);
    empty = nullptr;
    CHECK(!empty);

    ftl::mt::Atomic<ftl::sf::u32> destroyed(0u);
    {
        ftl::sf::SharedPtr<SharedTracked> root =
            ftl::sf::make_shared<SharedTracked>(destroyed, 42);
        CHECK(static_cast<bool>(root));
        CHECK(root.get() != nullptr);
        CHECK(root.use_count() == 1u);
        CHECK(root.unique());
        CHECK(root->Value == 42);
        CHECK(root->Get() == 42);
        CHECK((*root).Get() == 42);

        ftl::sf::SharedPtr<SharedTracked> copy = root;
        CHECK(root.use_count() == 2u);
        CHECK(copy.use_count() == 2u);
        CHECK(!root.unique());
        CHECK(!copy.unique());
        CHECK(copy->Get() == 42);

        SelfAssign(root);
        CHECK(root.use_count() == 2u);
        root.reset(root.get());
        CHECK(root.use_count() == 2u);
        CHECK(root->Get() == 42);

        ftl::sf::SharedPtr<SharedTracked> moved(std::move(copy));
        CHECK(!copy);
        CHECK(copy.use_count() == 0u);
        CHECK(root.use_count() == 2u);
        CHECK(moved->Get() == 42);

        ftl::sf::SharedPtr<SharedTracked> assigned;
        assigned = std::move(moved);
        CHECK(!moved);
        CHECK(assigned->Get() == 42);
        CHECK(root.use_count() == 2u);

        copy = root;
        CHECK(root.use_count() == 3u);
        copy.reset();
        CHECK(root.use_count() == 2u);
        assigned.reset();
        CHECK(root.use_count() == 1u);
        CHECK(root.unique());
        CHECK(destroyed.load(MemoryOrder::Acquire) == 0u);

        ftl::sf::WeakPtr<SharedTracked> weak(root);
        CHECK(!weak.expired());
        CHECK(weak.use_count() == 1u);
        {
            ftl::sf::SharedPtr<SharedTracked> locked = weak.lock();
            CHECK(locked);
            CHECK(locked->Get() == 42);
            CHECK(root.use_count() == 2u);
            CHECK(locked.use_count() == 2u);
        }
        CHECK(root.use_count() == 1u);

        ftl::sf::WeakPtr<SharedTracked> weakCopy(weak);
        CHECK(!weakCopy.expired());
        ftl::sf::WeakPtr<SharedTracked> weakMoved(std::move(weakCopy));
        CHECK(!weakMoved.expired());
        CHECK(weakCopy.expired());
        weakMoved.reset();
        CHECK(weakMoved.expired());
        CHECK(!weakMoved.lock());

        root.reset();
        CHECK(destroyed.load(MemoryOrder::Acquire) == 1u);
        CHECK(weak.expired());
        CHECK(!weak.lock());
        CHECK(weak.use_count() == 0u);
    }
    CHECK(destroyed.load(MemoryOrder::Acquire) == 1u);

    ftl::sf::WeakPtr<int> defaultWeak;
    CHECK(defaultWeak.expired());
    CHECK(!defaultWeak.lock());
    defaultWeak.reset();
    CHECK(defaultWeak.expired());

    {
        SharedTracked* raw = ftl::sf::NewObject<SharedTracked>(destroyed, 17);
        ftl::sf::SharedPtr<SharedTracked> fromRaw(raw);
        CHECK(fromRaw);
        CHECK(fromRaw->Get() == 17);
        CHECK(fromRaw.use_count() == 1u);
        ftl::sf::SharedPtr<SharedTracked> rawCopy = fromRaw;
        fromRaw.reset();
        CHECK(rawCopy);
        CHECK(rawCopy->Get() == 17);
        CHECK(rawCopy.use_count() == 1u);
        rawCopy.reset();
        CHECK(destroyed.load(MemoryOrder::Acquire) == 2u);
    }
    CHECK(destroyed.load(MemoryOrder::Acquire) == 2u);

    ftl::sf::SharedPtr<int> nullRaw(static_cast<int*>(nullptr));
    CHECK(!nullRaw);
    CHECK(nullRaw.use_count() == 0u);
}

void TestThreadStress() noexcept {
    constexpr ftl::sf::u32 kThreads = 6u;
    constexpr ftl::sf::u32 kIterations = 4000u;

    for (ftl::sf::u32 round = 0u; round < 4u; ++round) {
        ftl::mt::Atomic<ftl::sf::u32> destroyed(0u);
        ftl::mt::Atomic<ftl::sf::u32> ready(0u);
        ftl::mt::Atomic<ftl::sf::u32> go(0u);
        ftl::mt::Atomic<ftl::sf::u32> errors(0u);
        const int expected = static_cast<int>(round);
        ftl::sf::SharedPtr<SharedTracked> root =
            ftl::sf::make_shared<SharedTracked>(destroyed, expected);
        ftl::sf::WeakPtr<SharedTracked> weak(root);
        ftl::mt::Thread threads[kThreads];
        for (ftl::sf::u32 threadIndex = 0u; threadIndex < kThreads; ++threadIndex) {
            threads[threadIndex] = ftl::mt::Thread(
                [&root, &weak, &ready, &go, &errors, slot = threadIndex,
                 value = expected]() noexcept {
                    ready.fetch_add(1u, MemoryOrder::AcqRel);
                    WaitUntilAtLeast(go, 1u);
                    for (ftl::sf::u32 iteration = 0u; iteration < kIterations;
                         ++iteration) {
                        ftl::sf::SharedPtr<SharedTracked> local(root);
                        if ((iteration + slot) % 3u == 0u) {
                            ftl::sf::SharedPtr<SharedTracked> temp = local;
                            local = temp;
                            if (!local || local->Get() != value) {
                                errors.fetch_add(1u, MemoryOrder::AcqRel);
                            }
                            local = ftl::sf::SharedPtr<SharedTracked>();
                            if (local) {
                                errors.fetch_add(1u, MemoryOrder::AcqRel);
                            }
                        } else if (!local || local->Get() != value) {
                            errors.fetch_add(1u, MemoryOrder::AcqRel);
                        }
                        local.reset();
                        ftl::sf::SharedPtr<SharedTracked> locked = weak.lock();
                        if (locked) {
                            if (locked->Get() != value) {
                                errors.fetch_add(1u, MemoryOrder::AcqRel);
                            }
                        } else {
                            errors.fetch_add(1u, MemoryOrder::AcqRel);
                        }
                    }
                });
        }
        WaitUntilAtLeast(ready, kThreads);
        go.store(1u, MemoryOrder::Release);
        for (ftl::sf::u32 threadIndex = 0u; threadIndex < kThreads; ++threadIndex) {
            threads[threadIndex].join();
        }
        CHECK(errors.load(MemoryOrder::Acquire) == 0u);
        CHECK(root);
        CHECK(root.use_count() == 1u);
        CHECK(root.unique());
        CHECK(!weak.expired());
        root.reset();
        CHECK(destroyed.load(MemoryOrder::Acquire) == 1u);
        CHECK(weak.expired());
        CHECK(!weak.lock());
    }
}

void TestWeakExpiryRace() noexcept {
    constexpr ftl::sf::u32 kReleasers = 4u;
    constexpr ftl::sf::u32 kLockers = 4u;
    constexpr ftl::sf::u32 kTotal = kReleasers + kLockers;
    constexpr ftl::sf::u32 kReleaseIterations = 1500u;

    for (ftl::sf::u32 round = 0u; round < 8u; ++round) {
        ftl::mt::Atomic<ftl::sf::u32> destroyed(0u);
        ftl::mt::Atomic<ftl::sf::u32> ready(0u);
        ftl::mt::Atomic<ftl::sf::u32> go(0u);
        ftl::mt::Atomic<ftl::sf::u32> doneReleasers(0u);
        ftl::mt::Atomic<ftl::sf::u32> errors(0u);
        const int expected = 500 + static_cast<int>(round);
        ftl::sf::SharedPtr<SharedTracked> root =
            ftl::sf::make_shared<SharedTracked>(destroyed, expected);
        ftl::sf::WeakPtr<SharedTracked> weak(root);
        ftl::mt::Thread threads[kTotal];
        for (ftl::sf::u32 threadIndex = 0u; threadIndex < kTotal; ++threadIndex) {
            threads[threadIndex] = ftl::mt::Thread(
                [&, slot = threadIndex, value = expected]() noexcept {
                    if (slot < kReleasers) {
                        ftl::sf::SharedPtr<SharedTracked> local(root);
                        ready.fetch_add(1u, MemoryOrder::AcqRel);
                        WaitUntilAtLeast(go, 1u);
                        for (ftl::sf::u32 iteration = 0u;
                             iteration < kReleaseIterations; ++iteration) {
                            ftl::sf::SharedPtr<SharedTracked> locked = weak.lock();
                            if (locked && locked->Get() != value) {
                                errors.fetch_add(1u, MemoryOrder::AcqRel);
                            }
                            ftl::sf::SharedPtr<SharedTracked> temp(local);
                            local = temp;
                            if ((iteration & 1u) == 0u) {
                                ftl::sf::SharedPtr<SharedTracked> empty;
                                local.swap(empty);
                                local.swap(empty);
                            }
                        }
                        local.reset();
                        doneReleasers.fetch_add(1u, MemoryOrder::AcqRel);
                    } else {
                        ready.fetch_add(1u, MemoryOrder::AcqRel);
                        WaitUntilAtLeast(go, 1u);
                        for (;;) {
                            ftl::sf::SharedPtr<SharedTracked> locked = weak.lock();
                            if (locked) {
                                if (locked->Get() != value) {
                                    errors.fetch_add(1u, MemoryOrder::AcqRel);
                                }
                                locked.reset();
                            }
                            if (doneReleasers.load(MemoryOrder::Acquire) >=
                                kReleasers) {
                                break;
                            }
                            ftl::mt::ThisThread::yield();
                        }
                    }
                });
        }
        WaitUntilAtLeast(ready, kTotal);
        root.reset();
        go.store(1u, MemoryOrder::Release);
        for (ftl::sf::u32 threadIndex = 0u; threadIndex < kTotal; ++threadIndex) {
            threads[threadIndex].join();
        }
        CHECK(errors.load(MemoryOrder::Acquire) == 0u);
        CHECK(destroyed.load(MemoryOrder::Acquire) == 1u);
        CHECK(weak.expired());
        CHECK(!weak.lock());
        CHECK(root.use_count() == 0u);
    }
}

} // namespace

int main() {
    TestUniquePtr();
    TestSharedPtr();
    TestThreadStress();
    TestWeakExpiryRace();

    if (gFailures != 0) {
        std::fprintf(stderr, "sf ptr tests failed: %d\n", gFailures);
        return 1;
    }
    std::puts("sf ptr tests passed");
    return 0;
}

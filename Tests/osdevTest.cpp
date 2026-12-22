#include <cstdio>
#include <cstring>

#include "osdev/osdev.hpp"

namespace {

int gFailures = 0;

void check(bool cond, const char* msg, int line) {
    if (!cond) {
        std::fprintf(stderr, "FAIL line %d: %s\n", line, msg);
        ++gFailures;
    }
}

#define CHECK(expr) check((expr), #expr, __LINE__)

struct taskCounter {
    int count = 0;
};

void bumpTask(void* ctx) noexcept {
    static_cast<taskCounter*>(ctx)->count += 1;
}

void testAllocators() {
    alignas(64) ftl::Byte arena[256]{};
    ftl::osdev::bumpAllocator bump(arena, sizeof(arena));
    void* p1 = bump.alloc(13, 16);
    void* p2 = bump.alloc(32, 32);
    CHECK(p1 != nullptr && (reinterpret_cast<ftl::UintPtr>(p1) % 16) == 0);
    CHECK(p2 != nullptr && (reinterpret_cast<ftl::UintPtr>(p2) % 32) == 0);
    CHECK(bump.alloc(512, 16) == nullptr);
    bump.reset();
    CHECK(bump.used() == 0 && bump.remaining() == sizeof(arena));

    ftl::osdev::poolAllocator<24, 4> pool;
    void* a = pool.alloc();
    void* b = pool.alloc();
    void* c = pool.alloc();
    void* d = pool.alloc();
    CHECK(a && b && c && d);
    CHECK(pool.alloc() == nullptr);
    CHECK(pool.available() == 0);
    CHECK(pool.free(b));
    CHECK(pool.available() == 1);
    void* e = pool.alloc();
    CHECK(e == b);
    CHECK(!pool.free(nullptr));
    CHECK(!pool.free(arena));
}

void testSyncAndMmio() {
    ftl::osdev::spinlock lk;
    CHECK(!lk.isLocked());
    CHECK(lk.tryLock());
    CHECK(lk.isLocked());
    CHECK(!lk.tryLock());
    lk.unlock();
    {
        ftl::osdev::lockGuard guard(lk);
        CHECK(lk.isLocked());
    }
    CHECK(!lk.isLocked());

    ftl::Uint32 reg = 0;
    const ftl::UintPtr addr = reinterpret_cast<ftl::UintPtr>(&reg);
    ftl::osdev::mmio::write32(addr, 0x12345678u);
    CHECK(ftl::osdev::mmio::read32(addr) == 0x12345678u);
}

void testTimerAndRng() {
    ftl::osdev::tickTimer timer;
    timer.reset(10);
    const ftl::Uint64 dl = timer.deadline(5);
    CHECK(!timer.expired(dl));
    timer.advance(5);
    CHECK(timer.expired(dl));
    CHECK(timer.elapsed(10) == 5);

    ftl::osdev::rng gen(42ULL);
    const ftl::Uint64 v1 = gen.nextU64();
    const ftl::Uint64 v2 = gen.nextU64();
    CHECK(v1 != v2);
    const ftl::Uint64 r = gen.range(10, 20);
    CHECK(r >= 10 && r <= 20);
    ftl::Byte buf[19]{};
    gen.fill(buf, sizeof(buf));
    bool anyNonZero = false;
    for (ftl::Byte b : buf) {
        if (b != 0) {
            anyNonZero = true;
            break;
        }
    }
    CHECK(anyNonZero);
}

void testScheduler() {
    ftl::osdev::scheduler<4> sched;
    taskCounter c1;
    taskCounter c2;
    const ftl::Size id1 = sched.add(&bumpTask, &c1, 5, 0);
    const ftl::Size id2 = sched.add(&bumpTask, &c2, 10, 10);
    CHECK(id1 != sched.kInvalidTask && id2 != sched.kInvalidTask);
    CHECK(sched.activeCount() == 2);
    CHECK(sched.runReady(0) == 1);
    CHECK(c1.count == 1 && c2.count == 0);
    CHECK(sched.runReady(5) == 1);
    CHECK(c1.count == 2 && c2.count == 0);
    CHECK(sched.runReady(10) == 2);
    CHECK(c1.count == 3 && c2.count == 1);
    CHECK(sched.remove(id1));
    CHECK(sched.activeCount() == 1);
    CHECK(!sched.remove(id1));
}

void testRamFs() {
    ftl::osdev::ramFs<4, 64, 16> fs;
    CHECK(fs.count() == 0);
    const char msg[] = "hello";
    CHECK(fs.write("boot.cfg", msg, 5));
    CHECK(fs.exists("boot.cfg"));
    CHECK(fs.sizeOf("boot.cfg") == 5);
    CHECK(fs.append("boot.cfg", "_os", 3));
    CHECK(fs.sizeOf("boot.cfg") == 8);
    char out[16]{};
    CHECK(fs.read("boot.cfg", out, sizeof(out)) == 8);
    CHECK(std::strcmp(out, "hello_os") == 0);
    CHECK(fs.nameAt(0) != nullptr && std::strcmp(fs.nameAt(0), "boot.cfg") == 0);
    CHECK(!fs.create("boot.cfg"));
    CHECK(fs.remove("boot.cfg"));
    CHECK(!fs.exists("boot.cfg"));
    CHECK(fs.count() == 0);
}

} // namespace

int main() {
    static_assert(ftl::osdev::kExperimental);
    testAllocators();
    testSyncAndMmio();
    testTimerAndRng();
    testScheduler();
    testRamFs();
    if (gFailures != 0) {
        std::fprintf(stderr, "osdevTest FAILED (%d errors)\n", gFailures);
        return 1;
    }
    std::printf("osdevTest PASS\n");
    return 0;
}

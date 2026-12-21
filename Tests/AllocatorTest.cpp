#include "allocator.hpp"

#include <cassert>
#include <cstdio>
#include <cstring>
#include <initializer_list>
#include <vector>

using namespace ftl;

namespace {

struct GlobalLifetime {
    void* Pointer;
    GlobalLifetime() noexcept : Pointer(ftl::alloc(64)) {}
    ~GlobalLifetime() {
        ftl::dealloc(Pointer);
    }
};

GlobalLifetime gGlobalLifetime;


struct Item {
    void* Pointer;
    Size Bytes;
    unsigned char Seed;
};

void FillPattern(unsigned char* pointer, Size size, unsigned char seed) {
    for (Size i = 0; i < size; ++i) {
        pointer[i] = static_cast<unsigned char>(seed + static_cast<unsigned char>(i));
    }
}

void CheckPattern(const unsigned char* pointer, Size size, unsigned char seed) {
    for (Size i = 0; i < size; ++i) {
        assert(pointer[i] ==
               static_cast<unsigned char>(seed + static_cast<unsigned char>(i)));
    }
}

void TestBasics() {
    HeapConfig config;
    config.ArenaBytes = 256 * 1024;
    Heap heap(config);
    for (Size size = 0; size <= 9000; ++size) {
        void* pointer = heap.alloc(size);
        assert(pointer != nullptr);
        assert(heap.owns(pointer));
        assert(heap.usable_size(pointer) >= size);
        std::memset(pointer, 0xAB, size);
        heap.dealloc(pointer);
    }
    void* zeroed = heap.alloc(16);
    assert(zeroed != nullptr);
    assert(heap.realloc(zeroed, 0) == nullptr);
    void* zeroNull = heap.realloc(nullptr, 0);
    assert(zeroNull != nullptr);
    heap.dealloc(zeroNull);
    assert(heap.realloc_in_place(nullptr, 0) == nullptr);
    assert(heap.validate());
}

void TestAligned() {
    Heap heap;
    const Size alignments[] = {1, 2, 4, 8, 16, 32, 64, 128, 256, 512, 1024, 4096,
                               8192, 65536};
    for (Size alignment : alignments) {
        for (Size size = 0; size <= 9000; size += 97) {
            void* pointer = heap.alloc(size, alignment);
            assert(pointer != nullptr);
            assert((reinterpret_cast<UintPtr>(pointer) & (alignment - 1)) == 0);
            std::memset(pointer, 0x5A, size);
            void* grown = heap.realloc(pointer, size, size + 17);
            assert(grown != nullptr);
            assert((reinterpret_cast<UintPtr>(grown) & (alignment - 1)) == 0);
            void* inPlace = heap.realloc_in_place(grown, size + 31);
            if (inPlace != nullptr) {
                grown = inPlace;
                assert((reinterpret_cast<UintPtr>(grown) & (alignment - 1)) == 0);
            }
            heap.dealloc(grown);
        }
    }
    assert(heap.validate());
}

void TestRealloc() {
    Heap heap;
    const Size sizes[] = {1, 16, 64, 100, 1000, 8192, 9000, 1u << 20};
    for (Size size : sizes) {
        unsigned char* pointer = static_cast<unsigned char*>(heap.alloc(size));
        assert(pointer != nullptr);
        FillPattern(pointer, size, 0x31);
        const Size grownSize = size * 2 + 13;
        unsigned char* grown =
            static_cast<unsigned char*>(heap.realloc(pointer, size, grownSize));
        assert(grown != nullptr);
        CheckPattern(grown, size, 0x31);
        unsigned char* shrunk =
            static_cast<unsigned char*>(heap.realloc(grown, grownSize, 3));
        assert(shrunk != nullptr);
        const Size preserved = size < 3 ? size : 3;
        CheckPattern(shrunk, preserved, 0x31);
        heap.dealloc(shrunk);
    }
    assert(heap.validate());
}

void TestRandom(Heap& heap, unsigned seed, int iterations) {
    std::vector<Item> items;
    unsigned state = seed;
    auto next = [&state]() {
        state = state * 1664525u + 1013904223u;
        return state;
    };
    for (int i = 0; i < iterations; ++i) {
        const unsigned operation = next() % 100;
        if (operation < 55 || items.empty()) {
            const Size size = next() % 20000;
            void* pointer = heap.alloc(size);
            assert(pointer != nullptr);
            Item item{pointer, size, static_cast<unsigned char>(next())};
            if (size != 0) {
                FillPattern(static_cast<unsigned char*>(pointer), size, item.Seed);
            }
            items.push_back(item);
        } else if (operation < 80) {
            const Size index = next() % items.size();
            Item& item = items[index];
            if (item.Bytes != 0) {
                CheckPattern(static_cast<unsigned char*>(item.Pointer), item.Bytes,
                             item.Seed);
            }
            const Size newSize = 1 + (next() % 24000);
            void* pointer = heap.realloc(item.Pointer, item.Bytes, newSize);
            assert(pointer != nullptr);
            const Size copied = item.Bytes < newSize ? item.Bytes : newSize;
            if (copied != 0) {
                CheckPattern(static_cast<unsigned char*>(pointer), copied, item.Seed);
            }
            item.Pointer = pointer;
            item.Bytes = newSize;
            item.Seed = static_cast<unsigned char>(next());
            FillPattern(static_cast<unsigned char*>(pointer), newSize, item.Seed);
        } else {
            const Size index = next() % items.size();
            const Item item = items[index];
            if (item.Bytes != 0) {
                CheckPattern(static_cast<unsigned char*>(item.Pointer), item.Bytes,
                             item.Seed);
            }
            heap.dealloc(item.Pointer);
            items[index] = items.back();
            items.pop_back();
        }
        if ((i % 1000) == 0) {
            assert(heap.validate());
        }
    }
    for (const Item& item : items) {
        if (item.Bytes != 0) {
            CheckPattern(static_cast<unsigned char*>(item.Pointer), item.Bytes,
                         item.Seed);
        }
        heap.dealloc(item.Pointer);
    }
    assert(heap.validate());
}

void TestLarge() {
    Heap heap;
    unsigned char* pointer = static_cast<unsigned char*>(heap.alloc(1u << 20));
    assert(pointer != nullptr);
    FillPattern(pointer, 1u << 20, 0x71);
    unsigned char* grown =
        static_cast<unsigned char*>(heap.realloc(pointer, 1u << 20, 64u << 20));
    assert(grown != nullptr);
    CheckPattern(grown, 1u << 20, 0x71);
    assert(heap.usable_size(grown) >= (64u << 20));
    unsigned char* shrunk =
        static_cast<unsigned char*>(heap.realloc(grown, 64u << 20, 1024));
    assert(shrunk != nullptr);
    CheckPattern(shrunk, 1024, 0x71);
    heap.dealloc(shrunk);
    assert(heap.validate());
}

void TestZeroed() {
    Heap heap;
    const Size sizes[] = {1, 16, 100, 9000, 1u << 20};
    for (Size size : sizes) {
        unsigned char* pointer =
            static_cast<unsigned char*>(heap.alloc_zeroed(size));
        assert(pointer != nullptr);
        for (Size i = 0; i < size; ++i) {
            assert(pointer[i] == 0);
        }
        heap.dealloc(pointer);
    }
    unsigned char* aligned =
        static_cast<unsigned char*>(heap.alloc_zeroed(65, 64));
    assert(aligned != nullptr);
    assert((reinterpret_cast<UintPtr>(aligned) & 63) == 0);
    for (Size i = 0; i < 65; ++i) {
        assert(aligned[i] == 0);
    }
    heap.dealloc(aligned);
    assert(heap.validate());
}

#if FTL_ALLOC_DEBUG
int gErrorCode = 0;
int gErrorCount = 0;

void ErrorHook(const AllocErrorInfo& info) {
    gErrorCode = static_cast<int>(info.Code);
    ++gErrorCount;
}
#endif

void TestErrors() {
#if FTL_ALLOC_DEBUG
    set_alloc_error_hook(&ErrorHook);
    Heap heap;
    gErrorCode = 0;
    gErrorCount = 0;
    assert(heap.alloc(32, 3) == nullptr);
    assert(gErrorCode == static_cast<int>(AllocErrorCode::BadArgument));

    void* pointer = heap.alloc(32);
    assert(pointer != nullptr);
    heap.dealloc(pointer);
    gErrorCode = 0;
    gErrorCount = 0;
    heap.dealloc(pointer);
    assert(gErrorCode == static_cast<int>(AllocErrorCode::DoubleFree));

    void* large = heap.alloc(1u << 20);
    assert(large != nullptr);
    heap.dealloc(large);
    gErrorCode = 0;
    gErrorCount = 0;
    heap.dealloc(large);
    assert(gErrorCode == static_cast<int>(AllocErrorCode::DoubleFree));

    void* many[40];
    for (void*& block : many) {
        block = heap.alloc(1u << 20);
        assert(block != nullptr);
    }
    for (void* block : many) {
        heap.dealloc(block);
    }
    gErrorCode = 0;
    heap.dealloc(many[0]);
    assert(gErrorCode == static_cast<int>(AllocErrorCode::DoubleFree));

    unsigned char* overflow = static_cast<unsigned char*>(heap.alloc(32));
    assert(overflow != nullptr);
    std::memset(overflow, 0x11, 32);
    overflow[32] = 0x77;
    gErrorCode = 0;
    assert(!heap.validate());
    assert(gErrorCode == static_cast<int>(AllocErrorCode::BufferOverflow));
    heap.dealloc(overflow);

    void* leaked = heap.alloc(64);
    assert(leaked != nullptr);
    gErrorCode = 0;
    gErrorCount = 0;
    heap.report_leaks();
    assert(gErrorCode == static_cast<int>(AllocErrorCode::Leak));
    assert(gErrorCount == 1);
    heap.dealloc(leaked);
    assert(heap.validate());
    set_alloc_error_hook(nullptr);
#endif
}

void TestCache() {
    HeapConfig config;
    config.LargeCache = true;
    Heap heap(config);
    unsigned char* first = static_cast<unsigned char*>(heap.alloc(1u << 20));
    assert(first != nullptr);
    FillPattern(first, 1u << 20, 0x22);
    heap.dealloc(first);
    unsigned char* second = static_cast<unsigned char*>(heap.alloc(1u << 20));
    assert(second != nullptr);
    FillPattern(second, 1u << 20, 0x33);
    CheckPattern(second, 1u << 20, 0x33);
    heap.dealloc(second);
    assert(heap.validate());

    HeapConfig noCacheConfig;
    noCacheConfig.LargeCache = false;
    Heap noCache(noCacheConfig);
    void* pointer = noCache.alloc(1u << 20);
    assert(pointer != nullptr);
    noCache.dealloc(pointer);
    assert(noCache.validate());
}

void TestGlobalApi() {
    void* pointer = alloc(64);
    assert(pointer != nullptr);
    std::memset(pointer, 0x44, 64);
    pointer = realloc(pointer, 64, 4096);
    assert(pointer != nullptr);
    pointer = realloc(pointer, 4096, 8192);
    assert(pointer != nullptr);
    assert(usable_size(pointer) >= 8192);
    assert(owns(pointer));
    dealloc(pointer);
    assert(alloc_validate());
}

} // namespace

int main() {
    assert(gGlobalLifetime.Pointer != nullptr);
    assert(ftl::owns(gGlobalLifetime.Pointer));
    assert(ftl::usable_size(gGlobalLifetime.Pointer) >= 64);
    TestBasics();
    TestAligned();
    TestRealloc();
    {
        HeapConfig config;
        config.ArenaBytes = 256 * 1024;
        Heap heap(config);
        TestRandom(heap, 12345, 12000);
    }
    {
        Heap heap;
        TestRandom(heap, 777, 5000);
    }
    TestLarge();
    TestZeroed();
    TestErrors();
    TestCache();
    TestGlobalApi();
    std::printf("allocator tests passed (debug=%d)\n", FTL_ALLOC_DEBUG);
    return 0;
}

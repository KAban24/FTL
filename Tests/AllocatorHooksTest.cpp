#include "allocator.hpp"

#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>

using namespace ftl;

namespace {

Size gDecommitBytes = 0;
Size gCommitBytes = 0;

void* Reserve(Size bytes) {
    const Size rounded = (bytes + 4095) & ~Size(4095);
    return std::aligned_alloc(4096, rounded);
}

bool Commit(void*, Size bytes) {
    gCommitBytes += bytes;
    return true;
}

void Decommit(void*, Size bytes) {
    gDecommitBytes += bytes;
}

void Release(void* pointer, Size) {
    std::free(pointer);
}

Size PageSize() {
    return 4096;
}

void WriteError(const char*, Size) {
}

} // namespace

int main() {
    PlatformHooks hooks{Reserve, Commit, Decommit, Release, PageSize, WriteError};
    set_platform_hooks(&hooks);
    HeapConfig config;
    config.ArenaBytes = 512 * 1024;
    Heap heap(config);
    for (Size size = 0; size <= 9000; size += 37) {
        void* pointer = heap.alloc(size);
        assert(pointer != nullptr);
        if (size != 0) {
            std::memset(pointer, 0x42, size);
        }
        void* grown = heap.realloc(pointer, size, size + 100);
        assert(grown != nullptr);
        heap.dealloc(grown);
    }
    unsigned char* large = static_cast<unsigned char*>(heap.alloc(1u << 20));
    assert(large != nullptr);
    std::memset(large, 0x5C, 1u << 20);
    unsigned char* grown =
        static_cast<unsigned char*>(heap.realloc(large, 1u << 20, 32u << 20));
    assert(grown != nullptr);
    for (Size i = 0; i < (1u << 20); ++i) {
        assert(grown[i] == 0x5C);
    }
    gCommitBytes = 0;
    void* aligned = heap.alloc(16, 1u << 20);
    assert(aligned != nullptr);
    assert(gCommitBytes > 0);
    assert(gCommitBytes <= 3 * 4096);
    heap.dealloc(aligned);

    gDecommitBytes = 0;
    unsigned char* shrunk =
        static_cast<unsigned char*>(heap.realloc(grown, 32u << 20, 4096));
    assert(shrunk != nullptr);
    assert(gDecommitBytes != 0);
    for (Size i = 0; i < 4096; ++i) {
        assert(shrunk[i] == 0x5C || shrunk[i] == 0);
    }
    heap.dealloc(shrunk);
    assert(heap.validate());
    std::printf("allocator hooks tests passed (debug=%d, decommit=%zu)\n",
                FTL_ALLOC_DEBUG, gDecommitBytes);
    return 0;
}

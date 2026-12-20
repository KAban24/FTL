// Minimal freestanding C++ kernel module demo using FTL entry and algorithms.
// Минимальный freestanding C++ модуль ядра с entry-макросами и алгоритмами FTL.
//
// Kernel headers on this tree are C-only and are not parseable as C++, so the
// module declares the exported _printk symbol and module metadata directly;
// entry.hpp emits init_module/cleanup_module wrappers (standalone C++ path).
// Заголовки ядра здесь C-only; модуль объявляет экспортируемый _printk и
// метаданные напрямую, а entry.hpp создаёт init_module/cleanup_module.

#define FTL_ENTRY_KERNEL_MODULE
#include "algorithms.hpp"
#include "entry.hpp"

extern "C" int _printk(const char* format, ...);

#define FTL_KERNEL_DEMO_MODULE_INFO(tag, value)                                \
    __attribute__((section(".modinfo"), used, aligned(1)))                     \
    static const char ftl_kernel_demo_modinfo_##tag[] = #tag "=" value

FTL_KERNEL_DEMO_MODULE_INFO(license, "GPL");
FTL_KERNEL_DEMO_MODULE_INFO(description, "FTL freestanding C++ kernel demo");
FTL_KERNEL_DEMO_MODULE_INFO(author, "FTL");

namespace {

int RunSelfTest() {
    constexpr ftl::AlgoSize kCount = 8;
    int data[kCount] = {7, -3, 42, 0, 7, 11, -9, 5};
    const int expected[kCount] = {-9, -3, 0, 5, 7, 7, 11, 42};
    ftl::Sort(data, kCount);
    for (ftl::AlgoSize i = 0; i < kCount; ++i) {
        if (data[i] != expected[i]) {
            return 1;
        }
    }
    if (!ftl::BinarySearch(data, kCount, 11)) {
        return 2;
    }
    if (ftl::LowerBound(data, kCount, 7) != data + 4) {
        return 3;
    }
    constexpr ftl::AlgoSize kPartialCount = 6;
    int partial[kPartialCount] = {9, 1, 8, 2, 7, 3};
    ftl::PartialSort(partial, kPartialCount, 3);
    if (partial[0] != 1 || partial[1] != 2 || partial[2] != 3) {
        return 4;
    }
    int values[kCount] = {1, 2, 3, 4, 5, 6, 7, 8};
    int* rotated = ftl::Rotate(values, kCount, 3);
    if (rotated != values + 3 || values[0] != 4 || values[kCount - 1] != 3) {
        return 5;
    }
    if (ftl::Accumulate(values, kCount, 0) != 36) {
        return 6;
    }
    return 0;
}

int FtlKernelDemoInit(int argc, char** argv) {
    if (argc != 0 || argv != nullptr) {
        return -22;
    }
    const int result = RunSelfTest();
    if (result != 0) {
        _printk("\001" "3" "ftl_kernel_demo: self-test failed: %d\n", result);
        return -22;
    }
    _printk("\001" "6" "ftl_kernel_demo: init self-test passed\n");
    return 0;
}

void FtlKernelDemoExit(int argc, char** argv) {
    (void)argc;
    (void)argv;
    _printk("\001" "6" "ftl_kernel_demo: exit\n");
}

} // namespace

FTL_DEFINE_KERNEL_MODULE_MAIN(FtlKernelDemoInit, FtlKernelDemoExit)

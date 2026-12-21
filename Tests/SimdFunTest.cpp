// Tests forced per-function SIMD vectorization macros (128/256/512, ALL).
// Uses test-only CRT facilities; library headers remain FTL-only.

#include "vectorize.hpp"

#include <cstdio>

namespace {

FTL_SIMD_FUN_128 void Axpy128(float* out, const float* in, int n) noexcept {
    for (int i = 0; i < n; ++i) {
        out[i] = in[i] * 2.0f + 1.0f;
    }
}

FTL_SIMD_FUN_256 void Axpy256(float* out, const float* in, int n) noexcept {
    for (int i = 0; i < n; ++i) {
        out[i] = in[i] * 3.0f + 2.0f;
    }
}

FTL_SIMD_FUN_512 void Axpy512(float* out, const float* in, int n) noexcept {
    for (int i = 0; i < n; ++i) {
        out[i] = in[i] * 4.0f + 3.0f;
    }
}

FTL_SIMD_FUN_ALL void AxpyAll(float* out, const float* in, int n) noexcept {
    for (int i = 0; i < n; ++i) {
        out[i] = in[i] * 5.0f + 4.0f;
    }
}

FTL_SIMD_FUN_ALL_512 void AxpyAll512(float* out, const float* in, int n) noexcept {
    for (int i = 0; i < n; ++i) {
        out[i] = in[i] * 6.0f + 5.0f;
    }
}

bool Check(const float* values, int n, float mul, float add) noexcept {
    for (int i = 0; i < n; ++i) {
        const float expected =
            static_cast<float>(i) * mul + add;
        if (values[i] != expected) {
            return false;
        }
    }
    return true;
}

} // namespace

int main() {
    constexpr int kCount = 128;
    float input[kCount];
    float output[kCount];
    for (int i = 0; i < kCount; ++i) {
        input[i] = static_cast<float>(i);
    }
    bool ok = true;
#if defined(__x86_64__) || defined(__i386__)
    if (__builtin_cpu_supports("sse2")) {
        Axpy128(output, input, kCount);
        ok = Check(output, kCount, 2.0f, 1.0f) && ok;
    }
    if (__builtin_cpu_supports("avx2")) {
        Axpy256(output, input, kCount);
        ok = Check(output, kCount, 3.0f, 2.0f) && ok;
    }
    if (__builtin_cpu_supports("avx512f")) {
        Axpy512(output, input, kCount);
        ok = Check(output, kCount, 4.0f, 3.0f) && ok;
    }
#else
    Axpy128(output, input, kCount);
    ok = Check(output, kCount, 2.0f, 1.0f) && ok;
    Axpy256(output, input, kCount);
    ok = Check(output, kCount, 3.0f, 2.0f) && ok;
    Axpy512(output, input, kCount);
    ok = Check(output, kCount, 4.0f, 3.0f) && ok;
#endif
    AxpyAll(output, input, kCount);
    ok = Check(output, kCount, 5.0f, 4.0f) && ok;
    AxpyAll512(output, input, kCount);
    ok = Check(output, kCount, 6.0f, 5.0f) && ok;
    if (!ok) {
        std::printf("SimdFunTest: FAIL\n");
        return 1;
    }
    std::printf("SimdFunTest: PASS\n");
    return 0;
}

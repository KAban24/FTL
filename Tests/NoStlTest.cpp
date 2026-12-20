#include "types.hpp"
#include "traits.hpp"
#include "utility.hpp"
#include "placement.hpp"
#include "limits.hpp"
#include "atomic.hpp"
#include "concepts.hpp"
#include "source_location.hpp"
#include "memory.hpp"
#include "cstr.hpp"
#include "sys.hpp"
#include "fmt.hpp"

using namespace ftl;

static_assert(IsIntegralV<int>);
static_assert(IsSignedV<Int64>);
static_assert(IsUnsignedV<Uint32>);
static_assert(IsPointerV<int*>);
static_assert(IsReferenceV<int&>);
static_assert(IsSameV<DecayT<const int&>, int>);
static_assert(IsConstructibleV<int, int>);
static_assert(IsConvertibleV<int, long>);
static_assert(IsInvocableV<int (*)(int), int>);
static_assert(NumericLimits<int>::Max() > 0);
static_assert(NumericLimits<double>::Max() > 1.0);

struct TestItem {
    int Value;
    explicit TestItem(int value) noexcept : Value(value) {}
};

int main() {
    alignas(TestItem) unsigned char storage[sizeof(TestItem)];
    TestItem* item = ::new (Place, static_cast<void*>(storage)) TestItem(7);
    Atomic<Uint32> counter{1};
    (void)counter.fetch_add(2, MemoryOrder::Relaxed);
    if (item->Value != 7 || counter.Load(MemoryOrder::Acquire) != 3) {
        return 1;
    }
    char buffer[64];
    fmt::TextBuilder builder(buffer, sizeof(buffer));
    builder.AppendDouble(1.5);
    builder.AppendChar(' ');
    builder.AppendDouble(1.0e20);
    builder.AppendChar(' ');
    builder.AppendInt(-42);
    if (cstr::Cmp(buffer, "1.5 1e+20 -42") != 0) {
        return 2;
    }
    const fmt::FloatParseResult parsed = fmt::ParseFloat("2.5");
    if (parsed.Value != 2.5L || *parsed.End != '\0') {
        return 3;
    }
    char small[16];
    mem::Copy(small, "ftl", 4);
    if (cstr::Len(small) != 3 || cstr::Cmp(small, "ftl") != 0) {
        return 4;
    }
    const SourceLocation location = SourceLocation::current();
    if (location.line() == 0 || location.file_name() == nullptr) {
        return 5;
    }
    return 0;
}

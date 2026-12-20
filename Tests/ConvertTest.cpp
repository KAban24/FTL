#include "convert.hpp"
#include "limits.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace {

using ftl::Int16;
using ftl::Int32;
using ftl::Int64;
using ftl::Int8;
using ftl::Size;
using ftl::Uint16;
using ftl::Uint32;
using ftl::Uint64;
using ftl::Uint8;
namespace conv = ftl::conv;

unsigned long gChecks = 0;

[[noreturn]] void FailCheck(const char* expression, const char* file, int line) {
    std::fprintf(stderr, "CHECK failed: %s (%s:%d)\n", expression, file, line);
    std::fflush(stderr);
    std::abort();
}

#define CHECK(expression) \
    do { \
        ++gChecks; \
        if (!(expression)) { \
            FailCheck(#expression, __FILE__, __LINE__); \
        } \
    } while (false)

bool StrEq(const char* left, const char* right) {
    return std::strcmp(left, right) == 0;
}

bool StringEq(const ftl::string& left, const char* right) {
    return left.EqualsCString(right);
}

bool Near(double left, double right, double epsilon) {
    const double diff = left - right;
    return diff <= epsilon && diff >= -epsilon;
}

bool NearLd(long double left, long double right, long double epsilon) {
    const long double diff = left - right;
    return diff <= epsilon && diff >= -epsilon;
}

void TestFormatIntegers() {
    CHECK(StringEq(conv::ToString<int>(42), "42"));
    CHECK(StringEq(conv::ToString<int>(-42), "-42"));
    CHECK(StringEq(conv::ToString<unsigned int>(42u), "42"));
    CHECK(StringEq(conv::ToString<Int64>(ftl::NumericLimits<Int64>::Min()),
                   "-9223372036854775808"));
    CHECK(StringEq(conv::ToString<Int64>(ftl::NumericLimits<Int64>::Max()),
                   "9223372036854775807"));
    CHECK(StringEq(conv::ToString<Uint64>(ftl::NumericLimits<Uint64>::Max()),
                   "18446744073709551615"));
    CHECK(StringEq(conv::ToString<Int8>(ftl::NumericLimits<Int8>::Min()),
                   "-128"));
    CHECK(StringEq(conv::ToString<Int8>(ftl::NumericLimits<Int8>::Max()),
                   "127"));
    CHECK(StringEq(conv::ToString<Int16>(ftl::NumericLimits<Int16>::Min()),
                   "-32768"));
    CHECK(StringEq(conv::ToString<Int32>(ftl::NumericLimits<Int32>::Min()),
                   "-2147483648"));
    CHECK(StringEq(conv::ToString<Uint8>(ftl::NumericLimits<Uint8>::Max()),
                   "255"));
    CHECK(StringEq(conv::ToString<Uint16>(ftl::NumericLimits<Uint16>::Max()),
                   "65535"));
    CHECK(StringEq(conv::ToString<Uint32>(ftl::NumericLimits<Uint32>::Max()),
                   "4294967295"));
    CHECK(StringEq(conv::ToString<int>(255, 16), "ff"));
    CHECK(StringEq(conv::ToString<int>(255, conv::IntFormat{16, true, false}),
                   "FF"));
    CHECK(StringEq(conv::ToString<int>(255, conv::IntFormat{16, true, true}),
                   "0XFF"));
    CHECK(StringEq(conv::ToString<int>(255, conv::IntFormat{16, false, true}),
                   "0xff"));
    CHECK(StringEq(conv::ToString<int>(-255, conv::IntFormat{16, false, true}),
                   "-0xff"));
    CHECK(StringEq(conv::ToString<int>(10, conv::IntFormat{2, false, true}),
                   "0b1010"));
    CHECK(StringEq(conv::ToString<int>(10, conv::IntFormat{2, true, true}),
                   "0B1010"));
    CHECK(StringEq(conv::ToString<int>(15, conv::IntFormat{8, false, true}),
                   "0o17"));
    CHECK(StringEq(conv::ToString<int>(0, conv::IntFormat{16, false, true}),
                   "0x0"));
    CHECK(StringEq(conv::ToString<int>(35, 36), "z"));
    CHECK(StringEq(conv::ToString<int>(36, conv::IntFormat{36, true, false}),
                   "10"));
    CHECK(StringEq(conv::ToString<int>(12345, 10), "12345"));
    CHECK(StringEq(conv::ToString<int>(12345, conv::IntFormat{16, true, true}),
                   "0X3039"));
    CHECK(conv::ToString<int>(1, 1).empty());
    CHECK(conv::ToString<int>(1, 37).empty());
    CHECK(conv::ToString<int>(1, -2).empty());

    char buffer[128];
    Size length = 999u;
    CHECK(conv::ToChars(buffer, sizeof(buffer), -12345, &length));
    CHECK(length == 6u && StrEq(buffer, "-12345"));
    CHECK(!conv::ToChars(buffer, 6u, -12345, &length));
    CHECK(length == 6u);
    CHECK(conv::ToChars(buffer, 7u, -12345, &length));
    CHECK(length == 6u && StrEq(buffer, "-12345"));
    CHECK(!conv::ToChars(nullptr, 0u, 123, &length));
    CHECK(length == 3u);
    CHECK(conv::ToChars(buffer, sizeof(buffer), 123, &length));
    CHECK(length == 3u && StrEq(buffer, "123"));
    CHECK(conv::ToChars(buffer, sizeof(buffer), 123, conv::IntFormat{16, false, true}, &length));
    CHECK(length == 4u && StrEq(buffer, "0x7b"));
    CHECK(conv::ToString<short>(static_cast<short>(-32768)) == ftl::string("-32768"));
    CHECK(conv::ToString(static_cast<unsigned char>(200)) == ftl::string("200"));
    CHECK(conv::ToString(static_cast<signed char>(-5)) == ftl::string("-5"));
}

void TestFormatMisc() {
    CHECK(StringEq(conv::ToString<bool>(true), "true"));
    CHECK(StringEq(conv::ToString<bool>(false), "false"));
    CHECK(StringEq(conv::ToString<char>('A'), "A"));
    char charBuffer[8];
    Size length = 0;
    CHECK(conv::ToChars(charBuffer, sizeof(charBuffer), '\0', &length));
    CHECK(length == 1u && charBuffer[0] == '\0' && charBuffer[1] == '\0');
    const ftl::string charString = conv::ToString<char>('\0');
    CHECK(charString.size() == 1u && charString.data()[0] == '\0');

    CHECK(StringEq(conv::ToString(1.5), "1.5"));
    CHECK(StringEq(conv::ToString(1.5f), "1.5"));
    CHECK(StringEq(conv::ToString(static_cast<long double>(2.25L)), "2.25"));
    CHECK(StringEq(conv::ToString(3.141592653589793, conv::FloatFormat{6, false}),
                   "3.14159"));
    CHECK(StringEq(conv::ToString(3.141592653589793, 4, false),
                   "3.142"));
    CHECK(StringEq(conv::ToString(3.14159, conv::FloatFormat{2, true}),
                   "3.14"));
    CHECK(StringEq(conv::ToString(-0.5, conv::FloatFormat{3, true}),
                   "-0.500"));
    CHECK(StringEq(conv::ToString(2.0, conv::FloatFormat{0, true}), "2"));
    CHECK(StringEq(conv::ToString(1.25, conv::FloatFormat{1, true}), "1.3"));
    CHECK(StringEq(conv::ToString(0.004, conv::FloatFormat{4, true}),
                   "0.0040"));
    CHECK(StringEq(conv::ToString(1234.5, 2, false), "1.2e+03"));
    CHECK(StringEq(conv::ToString(1.0e20, 6, false), "1e+20"));
    const double inf = ftl::NumericLimits<double>::Infinity();
    CHECK(StringEq(conv::ToString(inf, conv::FloatFormat{2, true}), "inf"));
    CHECK(StringEq(conv::ToString(-inf, conv::FloatFormat{2, true}), "-inf"));
    CHECK(StringEq(conv::ToString(ftl::NumericLimits<double>::QuietNaN(),
                                  conv::FloatFormat{2, true}),
                   "nan"));
    CHECK(StringEq(conv::ToString(1.0e-5, 6, true), "0.000010"));
    char fixedBuffer[8];
    CHECK(!conv::ToChars(fixedBuffer, 5u, 12.345, conv::FloatFormat{2, true}, &length));
    CHECK(length == 5u); // "12.35" needs 5 chars + NUL
    CHECK(conv::ToChars(fixedBuffer, 6u, 12.345, conv::FloatFormat{2, true}, &length));
    CHECK(length == 5u && StrEq(fixedBuffer, "12.35"));
    CHECK(!conv::ToChars(nullptr, 0u, 12.345, &length));
    CHECK(length > 0u);
    CHECK(conv::ToChars(fixedBuffer, sizeof(fixedBuffer), 1.5, &length));
    CHECK(StrEq(fixedBuffer, "1.5"));

    const ftl::string heapText("0123456789abcdef");
    CHECK(conv::ToString<ftl::string>(heapText) == heapText);
    const ftl::string copied = conv::ToString(heapText);
    CHECK(copied == heapText);
    CHECK(conv::ToString("hello") == ftl::string("hello"));
    CHECK(conv::ToString(static_cast<const char*>(nullptr)).empty());
    CHECK(conv::ToString<int>(42).capacity() == ftl::string::kInlineCapacity);

    ftl::string binary;
    CHECK(binary.append("a\0b", 3u));
    CHECK(binary.size() == 3u);
    char binaryBuffer[8];
    std::memset(binaryBuffer, 'Z', sizeof(binaryBuffer));
    CHECK(conv::ToChars(binaryBuffer, sizeof(binaryBuffer), binary, &length));
    CHECK(length == 3u && binaryBuffer[0] == 'a' &&
          binaryBuffer[1] == '\0' && binaryBuffer[2] == 'b' &&
          binaryBuffer[3] == '\0');
    CHECK(!conv::ToChars(binaryBuffer, 3u, binary, &length));
    CHECK(length == 3u);
    CHECK(conv::ToString(binary).size() == 3u);
    CHECK(conv::ToString(binary).data()[1] == '\0');

    ftl::string appended("v=");
    CHECK(conv::Append(appended, 42));
    CHECK(conv::Append(appended, ','));
    CHECK(conv::Append(appended, 255, conv::IntFormat{16, false, false}));
    CHECK(conv::Append(appended, 2.5, conv::FloatFormat{1, true}));
    CHECK(conv::Append(appended, "!"));
    CHECK(conv::Append(appended, ftl::string("?")));
    CHECK(StringEq(appended, "v=42,ff2.5!?"));
    CHECK(!conv::Append(appended, static_cast<const char*>(nullptr)));
    ftl::string emptyAppend;
    CHECK(conv::Append(emptyAppend, ftl::string()));
}

void TestParseIntegers() {
    Int8 i8 = 0;
    CHECK(conv::TryParseSigned("-128", &i8));
    CHECK(i8 == ftl::NumericLimits<Int8>::Min());
    CHECK(!conv::TryParseSigned("-129", &i8));
    CHECK(i8 == ftl::NumericLimits<Int8>::Min());
    CHECK(conv::TryParseSigned("127", &i8));
    CHECK(i8 == ftl::NumericLimits<Int8>::Max());
    CHECK(!conv::TryParseSigned("128", &i8));

    Int16 i16 = 0;
    CHECK(conv::TryParseSigned("-32768", &i16));
    CHECK(i16 == ftl::NumericLimits<Int16>::Min());
    CHECK(!conv::TryParseSigned("-32769", &i16));
    CHECK(conv::TryParseSigned("32767", &i16));
    CHECK(i16 == ftl::NumericLimits<Int16>::Max());
    CHECK(!conv::TryParseSigned("32768", &i16));

    Int32 i32 = 0;
    CHECK(conv::TryParseSigned("-2147483648", &i32));
    CHECK(i32 == ftl::NumericLimits<Int32>::Min());
    CHECK(!conv::TryParseSigned("-2147483649", &i32));
    CHECK(conv::TryParseSigned("2147483647", &i32));
    CHECK(i32 == ftl::NumericLimits<Int32>::Max());
    CHECK(!conv::TryParseSigned("2147483648", &i32));

    Int64 i64 = 0;
    CHECK(conv::TryParseSigned("-9223372036854775808", &i64));
    CHECK(i64 == ftl::NumericLimits<Int64>::Min());
    CHECK(!conv::TryParseSigned("-9223372036854775809", &i64));
    CHECK(conv::TryParseSigned("9223372036854775807", &i64));
    CHECK(i64 == ftl::NumericLimits<Int64>::Max());
    CHECK(!conv::TryParseSigned("9223372036854775808", &i64));

    Uint8 u8 = 0;
    CHECK(conv::TryParseUnsigned("255", &u8));
    CHECK(u8 == 255u);
    CHECK(!conv::TryParseUnsigned("256", &u8));
    CHECK(!conv::TryParseUnsigned("-1", &u8));
    CHECK(!conv::TryParseUnsigned("-0", &u8));
    Uint16 u16 = 0;
    CHECK(conv::TryParseUnsigned("65535", &u16));
    CHECK(u16 == 65535u);
    CHECK(!conv::TryParseUnsigned("65536", &u16));
    Uint32 u32 = 0;
    CHECK(conv::TryParseUnsigned("4294967295", &u32));
    CHECK(u32 == 4294967295u);
    CHECK(!conv::TryParseUnsigned("4294967296", &u32));
    Uint64 u64 = 0;
    CHECK(conv::TryParseUnsigned("18446744073709551615", &u64));
    CHECK(u64 == ftl::NumericLimits<Uint64>::Max());
    CHECK(!conv::TryParseUnsigned("18446744073709551616", &u64));
    CHECK(!conv::TryParseUnsigned("-5", &u64));
    CHECK(u64 == ftl::NumericLimits<Uint64>::Max());
    CHECK(conv::TryParseUnsigned("ffffffffffffffff", &u64, 16));
    CHECK(u64 == ftl::NumericLimits<Uint64>::Max());
    CHECK(conv::TryParseUnsigned("+42", &u32));
    CHECK(u32 == 42u);

    // Base handling and prefixes.
    CHECK(conv::TryParseUnsigned("1010", &u32, 2) && u32 == 10u);
    CHECK(conv::TryParseUnsigned("0b1010", &u32, 2) && u32 == 10u);
    CHECK(conv::TryParseUnsigned("0B11", &u32, 2) && u32 == 3u);
    CHECK(conv::TryParseUnsigned("0o17", &u32, 8) && u32 == 15u);
    CHECK(conv::TryParseUnsigned("17", &u32, 8) && u32 == 15u);
    CHECK(conv::TryParseUnsigned("ff", &u32, 16) && u32 == 255u);
    CHECK(conv::TryParseUnsigned("FF", &u32, 16) && u32 == 255u);
    CHECK(conv::TryParseUnsigned("0xFF", &u32, 16) && u32 == 255u);
    CHECK(conv::TryParseUnsigned("z", &u32, 36) && u32 == 35u);
    CHECK(conv::TryParseUnsigned("Z", &u32, 36) && u32 == 35u);
    CHECK(conv::TryParseUnsigned("10", &u32, 36) && u32 == 36u);
    CHECK(!conv::TryParseUnsigned("2", &u32, 2));
    CHECK(!conv::TryParseUnsigned("8", &u32, 8));
    CHECK(!conv::TryParseUnsigned("g", &u32, 16));
    CHECK(!conv::TryParseUnsigned("10", &u32, 1));
    CHECK(!conv::TryParseUnsigned("10", &u32, 37));
    CHECK(!conv::TryParseUnsigned("10", &u32, -1));
    CHECK(!conv::TryParseUnsigned("0x", &u32, 16));
    CHECK(!conv::TryParseUnsigned("0b", &u32, 2));

    // Auto base (0).
    CHECK(conv::TryParseUnsigned("0x10", &u32, 0) && u32 == 16u);
    CHECK(conv::TryParseUnsigned("0X1f", &u32, 0) && u32 == 31u);
    CHECK(conv::TryParseUnsigned("0b101", &u32, 0) && u32 == 5u);
    CHECK(conv::TryParseUnsigned("0B11", &u32, 0) && u32 == 3u);
    CHECK(conv::TryParseUnsigned("0o17", &u32, 0) && u32 == 15u);
    CHECK(conv::TryParseUnsigned("010", &u32, 0) && u32 == 8u);
    CHECK(conv::TryParseUnsigned("077", &u32, 0) && u32 == 63u);
    CHECK(conv::TryParseUnsigned("123", &u32, 0) && u32 == 123u);
    CHECK(conv::TryParseUnsigned("0", &u32, 0) && u32 == 0u);
    CHECK(!conv::TryParseUnsigned("09", &u32, 0));
    CHECK(!conv::TryParseUnsigned("0x", &u32, 0));
    CHECK(!conv::TryParseUnsigned("0b", &u32, 0));
    CHECK(conv::TryParseSigned("-0x10", &i64, 0) && i64 == -16);
    CHECK(conv::TryParseSigned("-0b101", &i64, 0) && i64 == -5);
    CHECK(conv::TryParseSigned("-010", &i64, 0) && i64 == -8);
    CHECK(!conv::TryParseUnsigned("-0x10", &u32, 0));
    CHECK(conv::TryParseSigned("+0x10", &i64, 0) && i64 == 16);
    CHECK(!conv::TryParseSigned("+", &i64));
    CHECK(!conv::TryParseSigned("", &i64));
    CHECK(!conv::TryParseSigned("   ", &i64));
    CHECK(!conv::TryParseUnsigned("", &u32));
    CHECK(!conv::TryParseSigned(static_cast<const char*>(nullptr), &i64));
    CHECK(!conv::TryParseUnsigned(static_cast<const char*>(nullptr), &u32));
    CHECK(!conv::TryParseSigned("12", static_cast<Int32*>(nullptr)));
    CHECK(!conv::TryParseUnsigned("12", static_cast<Uint32*>(nullptr)));
    CHECK(!conv::TryParseSigned("12x", &i64));

    // All bases 2..36 round-trip signed/unsigned values with and without
    // prefixes/uppercase formatting.
    for (int base = 2; base <= 36; ++base) {
        const Int64 signedValue = 123456789ll;
        ftl::string text = conv::ToString<Int64>(signedValue, base);
        Int64 parsed = 0;
        CHECK(!text.empty());
        CHECK(conv::TryParseSigned(text.data(), &parsed, base));
        CHECK(parsed == signedValue);
        const Int64 negativeValue = -987654321ll;
        text = conv::ToString<Int64>(negativeValue,
                                     conv::IntFormat{base, true, true});
        CHECK(conv::TryParseSigned(text.data(), &parsed, base));
        CHECK(parsed == negativeValue);
        const Uint64 unsignedValue = 4294967295ull;
        text = conv::ToString<Uint64>(unsignedValue,
                                      conv::IntFormat{base, true, true});
        Uint64 parsedUnsigned = 0;
        CHECK(conv::TryParseUnsigned(text.data(), &parsedUnsigned, base));
        CHECK(parsedUnsigned == unsignedValue);
    }

    // Whitespace and consumed pointer reporting.
    const char* end = nullptr;
    CHECK(!conv::TryParseSigned(" 42", &i64, 10, false, &end));
    CHECK(end != nullptr && *end == ' ');
    CHECK(conv::TryParseSigned(" 42", &i64, 10, true, &end) && i64 == 42);
    CHECK(end != nullptr && *end == '\0');
    CHECK(conv::TryParseSigned(" \t-42\r\n", &i64, 10, true, &end));
    CHECK(i64 == -42 && *end == '\0');
    CHECK(!conv::TryParseSigned("42 ", &i64, 10, false, &end));
    CHECK(end != nullptr && *end == ' ');
    CHECK(conv::TryParseSigned("42 ", &i64, 10, true, &end));
    CHECK(i64 == 42 && *end == '\0');
    CHECK(!conv::TryParseSigned("12x", &i64, 10, false, &end));
    CHECK(end != nullptr && *end == 'x');
    CHECK(conv::TryParseSigned(" 0x10 ", &i64, 0, true, &end));
    CHECK(i64 == 16 && *end == '\0');
    const char* overflowEnd = nullptr;
    Int8 small = 0;
    CHECK(!conv::TryParseSigned("999", &small, 10, false, &overflowEnd));
    CHECK(overflowEnd != nullptr && *overflowEnd == '9');
}

void TestParseBoolCharFloat() {
    struct BoolCase {
        const char* Text;
        bool Value;
    };
    const BoolCase cases[] = {
        {"true", true}, {"TRUE", true}, {"True", true},
        {"false", false}, {"FALSE", false}, {"False", false},
        {"1", true}, {"0", false}, {"yes", true}, {"YES", true},
        {"no", false}, {"No", false}, {"on", true}, {"ON", true},
        {"off", false}, {"OFF", false}, {"oFf", false},
    };
    for (const BoolCase& item : cases) {
        bool value = !item.Value;
        CHECK(conv::TryParseBool(item.Text, &value));
        CHECK(value == item.Value);
    }
    bool boolValue = false;
    const char* end = nullptr;
    CHECK(!conv::TryParseBool("truex", &boolValue, false, &end));
    CHECK(end != nullptr && *end == 'x');
    CHECK(!conv::TryParseBool("", &boolValue));
    CHECK(!conv::TryParseBool("maybe", &boolValue));
    CHECK(!conv::TryParseBool(" true", &boolValue));
    CHECK(conv::TryParseBool(" true ", &boolValue, true, &end));
    CHECK(boolValue && *end == '\0');
    CHECK(!conv::TryParseBool("false ", &boolValue, false, &end));
    CHECK(end != nullptr && *end == ' ');
    CHECK(!conv::TryParseBool(static_cast<const char*>(nullptr), &boolValue));
    CHECK(!conv::TryParseBool("true", nullptr));

    char ch = 0;
    CHECK(conv::TryParse<char>("x", &ch) && ch == 'x');
    CHECK(conv::TryParse<char>(" ", &ch) && ch == ' ');
    CHECK(!conv::TryParse<char>("xy", &ch));
    CHECK(!conv::TryParse<char>("", &ch));
    CHECK(!conv::TryParse<char>(static_cast<const char*>(nullptr), &ch));

    double d = 0.0;
    CHECK(conv::TryParseDouble("3.141592653589793", &d));
    CHECK(Near(d, 3.141592653589793, 1e-15));
    CHECK(conv::TryParseDouble("-2.5e-2", &d));
    CHECK(Near(d, -0.025, 1e-18));
    CHECK(conv::TryParseDouble("1.5E3", &d) && Near(d, 1500.0, 0.0));
    CHECK(conv::TryParseDouble(".5", &d) && Near(d, 0.5, 0.0));
    CHECK(conv::TryParseDouble("1.", &d) && Near(d, 1.0, 0.0));
    CHECK(conv::TryParseDouble("0", &d) && d == 0.0);
    CHECK(conv::TryParseDouble("-0.0", &d) && d == 0.0 && std::signbit(d));
    CHECK(conv::TryParseDouble(" 1.5", &d) == false);
    CHECK(conv::TryParseDouble("1.5 ", &d) == false);
    CHECK(conv::TryParseDouble(" 1.5 ", &d, true, &end));
    CHECK(Near(d, 1.5, 0.0) && *end == '\0');
    CHECK(!conv::TryParseDouble("1.5x", &d, false, &end));
    CHECK(end != nullptr && *end == 'x');
    CHECK(!conv::TryParseDouble("1e", &d));
    CHECK(!conv::TryParseDouble("+", &d));
    CHECK(!conv::TryParseDouble("-", &d));
    CHECK(!conv::TryParseDouble(".", &d));
    CHECK(!conv::TryParseDouble("", &d));
    CHECK(!conv::TryParseDouble(static_cast<const char*>(nullptr), &d));

    CHECK(conv::TryParseDouble("inf", &d) && std::isinf(d) && d > 0.0);
    CHECK(conv::TryParseDouble("-INFINITY", &d) && std::isinf(d) && d < 0.0);
    CHECK(conv::TryParseDouble("Inf", &d) && std::isinf(d) && d > 0.0);
    CHECK(conv::TryParseDouble("nan", &d) && std::isnan(d));
    CHECK(conv::TryParseDouble("-NaN", &d) && std::isnan(d));
    CHECK(!conv::TryParseDouble("infx", &d));
    CHECK(!conv::TryParseDouble("nan(1)", &d));

    // Overflow / underflow / subnormal boundaries.
    CHECK(conv::TryParseDouble("1.7976931348623157e308", &d));
    CHECK(std::isfinite(d) && d > 1e308);
    CHECK(!conv::TryParseDouble("1.8e308", &d));
    CHECK(!conv::TryParseDouble("1e309", &d));
    CHECK(!conv::TryParseDouble("1e5000", &d));
    CHECK(!conv::TryParseDouble("1e-400", &d));
    CHECK(!conv::TryParseDouble("1e-5000", &d));
    CHECK(conv::TryParseDouble("5e-324", &d));
    CHECK(d > 0.0 && d < 1e-300);
    CHECK(conv::TryParseDouble("1e-320", &d));
    CHECK(d > 0.0);

    float f = 0.0f;
    CHECK(conv::TryParseFloat("3.5", &f) && f == 3.5f);
    CHECK(conv::TryParseFloat("3.4028235e38", &f));
    CHECK(std::isfinite(f) && f > 3.0e38f);
    CHECK(!conv::TryParseFloat("3.5e38", &f));
    CHECK(!conv::TryParseFloat("1e39", &f));
    CHECK(conv::TryParseFloat("1e-45", &f) && f > 0.0f);
    CHECK(!conv::TryParseFloat("1e-46", &f));
    CHECK(!conv::TryParseFloat("1e-400", &f));
    CHECK(conv::TryParseFloat("inf", &f) && std::isinf(f));
    CHECK(conv::TryParseFloat("nan", &f) && std::isnan(f));
    CHECK(!conv::TryParseFloat("1.5x", &f));

    long double ld = 0.0L;
    CHECK(conv::TryParseLongDouble("3.14159265358979323846", &ld));
    CHECK(NearLd(ld, 3.14159265358979323846L, 1e-18L));
    CHECK(conv::TryParseLongDouble("1e400", &ld) ==
          (sizeof(long double) > sizeof(double)));
    if (sizeof(long double) > sizeof(double)) {
        CHECK(ld > static_cast<long double>(1e300L));
        CHECK(conv::TryParseLongDouble("1e-400", &ld));
        CHECK(ld > 0.0L && ld < 1e-300L);
    }
    CHECK(!conv::TryParseLongDouble("1e5000", &ld));
    CHECK(!conv::TryParseLongDouble("1e-5000", &ld));
    CHECK(conv::TryParseLongDouble("inf", &ld) && std::isinf(ld));
    CHECK(conv::TryParseLongDouble("nan", &ld) && std::isnan(ld));

    // Generic dispatch and Parse/FromString/Result helpers.
    int parsedInt = 0;
    CHECK(conv::TryParse<int>("123", &parsedInt) && parsedInt == 123);
    CHECK(!conv::TryParse<int>("12x", &parsedInt));
    bool parsedBool = false;
    CHECK(conv::TryParse<bool>("YES", &parsedBool) && parsedBool);
    float parsedFloat = 0.0f;
    CHECK(conv::TryParse<float>("2.5", &parsedFloat) && parsedFloat == 2.5f);
    double parsedDouble = 0.0;
    CHECK(conv::TryParse<double>("2.5", &parsedDouble) && parsedDouble == 2.5);
    long double parsedLd = 0.0L;
    CHECK(conv::TryParse<long double>("2.5", &parsedLd) && parsedLd == 2.5L);
    const char* pointerValue = nullptr;
    CHECK(conv::TryParse<const char*>("abc", &pointerValue));
    CHECK(pointerValue != nullptr && StrEq(pointerValue, "abc"));
    CHECK(!conv::TryParse<const char*>(static_cast<const char*>(nullptr), &pointerValue));
    ftl::string parsedString("old");
    CHECK(conv::TryParse<ftl::string>("hello", &parsedString));
    CHECK(StringEq(parsedString, "hello"));
    CHECK(conv::TryParse<ftl::string>("", &parsedString) && parsedString.empty());
    CHECK(!conv::TryParse<ftl::string>(static_cast<const char*>(nullptr), &parsedString));

    bool ok = true;
    CHECK(conv::Parse<int>("456", 0, &ok) == 456 && ok);
    CHECK(conv::Parse<int>("bad", -7, &ok) == -7 && !ok);
    CHECK(conv::Parse<double>("1.25", 9.0) == 1.25);
    CHECK(conv::FromString<unsigned int>("99", 0u) == 99u);
    CHECK(conv::FromString<unsigned int>("nope", 7u) == 7u);
    const conv::Result<int> resultOk = conv::TryParseResult<int>("321");
    CHECK(resultOk.Ok && resultOk.Value == 321);
    const conv::Result<int> resultBad = conv::TryParseResult<int>("oops");
    CHECK(!resultBad.Ok && resultBad.Value == 0);

    // Generic ToString / ToChars dispatch.
    CHECK(StringEq(conv::ToString(static_cast<long>(123)), "123"));
    CHECK(StringEq(conv::ToString(2.5f), "2.5"));
    CHECK(StringEq(conv::ToString(static_cast<short>(-12)), "-12"));
    CHECK(StringEq(conv::ToString(true), "true"));
    CHECK(StringEq(conv::ToString('Z'), "Z"));
    CHECK(StringEq(conv::ToString("text"), "text"));
    CHECK(StringEq(conv::ToString(ftl::string("str")), "str"));
    char genericBuffer[32];
    Size genericLen = 0;
    CHECK(conv::ToChars(genericBuffer, sizeof(genericBuffer), 321, &genericLen));
    CHECK(genericLen == 3u && StrEq(genericBuffer, "321"));
    CHECK(conv::ToChars(genericBuffer, sizeof(genericBuffer), true, &genericLen));
    CHECK(genericLen == 4u && StrEq(genericBuffer, "true"));
    CHECK(conv::ToChars(genericBuffer, sizeof(genericBuffer), 'Q', &genericLen));
    CHECK(genericLen == 1u && StrEq(genericBuffer, "Q"));
    CHECK(conv::ToChars(genericBuffer, sizeof(genericBuffer), "abc", &genericLen));
    CHECK(genericLen == 3u && StrEq(genericBuffer, "abc"));
    CHECK(!conv::ToChars(genericBuffer, sizeof(genericBuffer),
                         static_cast<const char*>(nullptr), &genericLen));
    CHECK(genericLen == 0u);
}

void TestHex() {
    const Uint8 bytes[5] = {0x00u, 0x0fu, 0xa5u, 0xffu, 0x10u};
    char hexBuffer[32];
    Size length = 999u;
    CHECK(!conv::ToHex(bytes, sizeof(bytes), nullptr, 0u, &length));
    CHECK(length == 10u);
    CHECK(!conv::ToHex(bytes, sizeof(bytes), hexBuffer, 10u, &length));
    CHECK(length == 10u);
    CHECK(conv::ToHex(bytes, sizeof(bytes), hexBuffer, sizeof(hexBuffer),
                      &length));
    CHECK(length == 10u && StrEq(hexBuffer, "000fa5ff10"));
    char upperBuffer[32];
    CHECK(conv::ToHex(bytes, sizeof(bytes), upperBuffer, sizeof(upperBuffer),
                      &length, true));
    CHECK(length == 10u && StrEq(upperBuffer, "000FA5FF10"));
    CHECK(StringEq(conv::ToHexString(bytes, sizeof(bytes)), "000fa5ff10"));
    CHECK(StringEq(conv::ToHexString(bytes, sizeof(bytes), true),
                   "000FA5FF10"));
    CHECK(conv::ToHexString(nullptr, 0u).empty());
    CHECK(conv::ToHexString(nullptr, 1u).empty());
    CHECK(!conv::ToHex(nullptr, 1u, hexBuffer, sizeof(hexBuffer), &length));
    char zeroHex[2] = {'Z', 'Z'};
    CHECK(conv::ToHex(nullptr, 0u, zeroHex, sizeof(zeroHex), &length));
    CHECK(length == 0u && zeroHex[0] == '\0');

    Uint8 decoded[32];
    std::memset(decoded, 0xCC, sizeof(decoded));
    CHECK(!conv::FromHex("000fa5ff1", decoded, sizeof(decoded), &length));
    CHECK(length == 0u);
    CHECK(conv::FromHex("000fa5ff10", decoded, sizeof(decoded), &length));
    CHECK(length == 5u && std::memcmp(decoded, bytes, 5u) == 0);
    CHECK(decoded[5] == 0xCCu);
    CHECK(conv::FromHex("000FA5FF10", decoded, sizeof(decoded), &length));
    CHECK(length == 5u && std::memcmp(decoded, bytes, 5u) == 0);
    CHECK(!conv::FromHex("000fa5ff1g", decoded, sizeof(decoded), &length));
    CHECK(length == 0u);
    CHECK(!conv::FromHex("00 0f", decoded, sizeof(decoded), &length));
    CHECK(!conv::FromHex("0", decoded, sizeof(decoded), &length));
    CHECK(!conv::FromHex("000fa5ff10", decoded, 4u, &length));
    CHECK(length == 5u);
    CHECK(conv::FromHex("", decoded, 0u, &length) && length == 0u);
    CHECK(conv::FromHex("", nullptr, 0u, &length));
    CHECK(!conv::FromHex(static_cast<const char*>(nullptr), decoded,
                         sizeof(decoded), &length));
    CHECK(conv::FromHex("", nullptr, 0u, nullptr));
    CHECK(conv::FromHexBuffer("a5", 2u, decoded, sizeof(decoded), &length));
    CHECK(length == 1u && decoded[0] == 0xa5u);
    CHECK(!conv::FromHexBuffer("a5b", 3u, decoded, sizeof(decoded), &length));
    CHECK(!conv::FromHexBuffer(static_cast<const char*>(nullptr), 0u,
                               decoded, sizeof(decoded), &length));
    CHECK(conv::FromHexBuffer("", 0u, decoded, sizeof(decoded), &length));

    // Unaligned input/output roundtrip.
    char paddedHex[96];
    paddedHex[0] = '!';
    Uint8 alignedSource[40];
    for (int i = 0; i < 40; ++i) {
        alignedSource[i] = static_cast<Uint8>(i * 37 + 11);
    }
    Size written = 0;
    CHECK(conv::ToHex(alignedSource, sizeof(alignedSource), paddedHex + 1,
                      sizeof(paddedHex) - 1u, &written));
    CHECK(written == 80u);
    CHECK(paddedHex[0] == '!');
    CHECK(conv::ToHexString(alignedSource, sizeof(alignedSource)) ==
          conv::ToHexString(alignedSource, sizeof(alignedSource)));
    Uint8 paddedOut[48];
    std::memset(paddedOut, 0xEE, sizeof(paddedOut));
    CHECK(conv::FromHex(paddedHex + 1, sizeof(alignedSource) * 2u,
                        paddedOut + 1, sizeof(paddedOut) - 1u, &length));
    CHECK(length == sizeof(alignedSource));
    CHECK(paddedOut[0] == 0xEEu);
    CHECK(std::memcmp(paddedOut + 1, alignedSource, sizeof(alignedSource)) == 0);

    // Large roundtrip.
    Uint8 large[300];
    for (int i = 0; i < 300; ++i) {
        large[i] = static_cast<Uint8>((i * 131 + 7) & 0xFF);
    }
    const ftl::string largeHex =
        conv::ToHexString(large, sizeof(large), true);
    CHECK(largeHex.size() == 600u);
    Uint8 largeDecoded[300];
    CHECK(conv::FromHex(largeHex.data(), largeHex.size(), largeDecoded,
                        sizeof(largeDecoded), &length));
    CHECK(length == sizeof(large) &&
          std::memcmp(largeDecoded, large, sizeof(large)) == 0);

    ftl::string appended("0x");
    CHECK(conv::AppendHex(appended, bytes, 2u));
    CHECK(StringEq(appended, "0x000f"));
    CHECK(conv::AppendHex(appended, nullptr, 0u));
    CHECK(!conv::AppendHex(appended, nullptr, 1u));
}

} // namespace

int main() {
    TestFormatIntegers();
    TestFormatMisc();
    TestParseIntegers();
    TestParseBoolCharFloat();
    TestHex();
    std::printf("[ OK ] ConvertTest (%lu checks)\n", gChecks);
    return 0;
}

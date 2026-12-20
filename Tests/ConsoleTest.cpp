#include "console.hpp"

#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>

namespace {

int gChecks = 0;

#define CHECK(condition)                                                        \
    do {                                                                        \
        ++gChecks;                                                              \
        if (!(condition)) {                                                     \
            std::fprintf(stderr, "CHECK failed %s:%d: %s\n", __FILE__, __LINE__, \
                         #condition);                                           \
            std::abort();                                                       \
        }                                                                       \
    } while (false)

struct Capture {
    char Data[1 << 20];
    std::size_t Length;
    std::size_t Calls;
    bool Fail;
};

Capture gCapture = {{0}, 0, 0, false};

bool CaptureSink(const char* data, std::size_t size, void* user) noexcept {
    Capture* capture = static_cast<Capture*>(user);
    if (capture == nullptr) {
        return false;
    }
    ++capture->Calls;
    if (capture->Fail) {
        return false;
    }
    if (data == nullptr || size == 0) {
        return true;
    }
    const std::size_t room = sizeof(capture->Data) - 1 - capture->Length;
    const std::size_t copy = size < room ? size : room;
    if (copy > 0) {
        std::memcpy(capture->Data + capture->Length, data, copy);
        capture->Length += copy;
        capture->Data[capture->Length] = '\0';
    }
    return true;
}

void ResetCapture() noexcept {
    std::memset(&gCapture, 0, sizeof(gCapture));
}

bool Contains(const char* text, const char* needle) noexcept {
    return text != nullptr && needle != nullptr &&
           std::strstr(text, needle) != nullptr;
}

void ResetAll() noexcept {
    ftl::console::Reset();
    ResetCapture();
    ftl::console::SetOutputSink(&CaptureSink, &gCapture, false);
}

void TestStreamAndManipulators() {
    ResetAll();

    ftl::print << "Hello World";
    ftl::console::Stats stats = ftl::console::GetStats();
    CHECK(stats.Buffered == 11);
    CHECK(stats.BytesWritten == 0);
    CHECK(gCapture.Calls == 0);
    CHECK(gCapture.Length == 0);

    static_cast<void>(ftl::console::Flush());
    stats = ftl::console::GetStats();
    CHECK(stats.Buffered == 0);
    CHECK(stats.BytesWritten == 11);
    CHECK(stats.WriteCalls == 1);
    CHECK(stats.Flushes == 1);
    CHECK(gCapture.Calls == 1);
    CHECK(std::strcmp(gCapture.Data, "Hello World") == 0);

    ftl::print << "abc" << ftl::endl;
    stats = ftl::console::GetStats();
    CHECK(std::strcmp(gCapture.Data, "Hello Worldabc\n") == 0);
    CHECK(gCapture.Calls == 2);
    CHECK(stats.Buffered == 0);
    CHECK(stats.WriteCalls == 2);
    CHECK(stats.Flushes == 2);

    ResetCapture();
    ftl::print << ftl::hex << 255 << ' ' << -16 << ' ' << 0u << ftl::dec
               << ' ' << 31 << ftl::bin << ' ' << 10 << ftl::dec
               << ftl::boolalpha << ' ' << true << ' ' << false
               << ftl::noboolalpha << ' ' << true << ' ' << false << '\n';
    CHECK(std::strcmp(gCapture.Data, "ff -10 0 31 1010 true false 1 0\n") == 0);
    CHECK(ftl::console::GetStats().Buffered == 0);

    ResetCapture();
    ftl::print << "one" << '\n' << "two" << ftl::flush << "three";
    CHECK(std::strcmp(gCapture.Data, "one\ntwo") == 0);
    CHECK(ftl::console::GetStats().Buffered == 5);
    ftl::print << ftl::clear;
    CHECK(std::strcmp(gCapture.Data, "one\ntwothree") == 0);
    CHECK(ftl::console::GetStats().Clears == 1);
    CHECK(ftl::console::GetStats().Buffered == 0);

    // Non-TTY clear is flush-only and does not append ANSI escapes.
    CHECK(!Contains(gCapture.Data, "\x1b["));
    ResetCapture();
    CHECK(ftl::console::Clear());
    CHECK(gCapture.Length == 0);
    CHECK(ftl::console::GetStats().Clears == 2);
}

void TestPrintConvenience() {
    ResetAll();

    ftl::print("Hello", 42, 3.14);
    CHECK(std::strcmp(gCapture.Data, "Hello 42 3.14\n") == 0);
    CHECK(gCapture.Calls == 1);
    CHECK(ftl::console::GetStats().Buffered == 0);

    ResetCapture();
    ftl::print();
    CHECK(std::strcmp(gCapture.Data, "\n") == 0);

    ResetCapture();
    ftl::print("", nullptr, static_cast<const char*>(nullptr));
    CHECK(std::strcmp(gCapture.Data, " (null) (null)\n") == 0);

    ResetCapture();
    ftl::print("v", true, false, ftl::boolalpha, true, 65, 'A');
    CHECK(std::strcmp(gCapture.Data, "v 1 0 true 65 A\n") == 0);

    ResetCapture();
    ftl::print("x", ftl::hex, 255, ftl::dec, 255);
    CHECK(std::strcmp(gCapture.Data, "x ff 255\n") == 0);

    ResetCapture();
    ftl::print(1.5f, 0.25, 1.0e20);
    CHECK(std::strcmp(gCapture.Data, "1.5 0.25 1e+20\n") == 0);

    ResetCapture();
    ftl::println << "line";
    CHECK(std::strcmp(gCapture.Data, "line\n") == 0);

    ResetCapture();
    ftl::println("a", 1);
    CHECK(std::strcmp(gCapture.Data, "a 1\n") == 0);

    struct CStrLike {
        const char* Text;
        const char* c_str() const noexcept { return Text; }
    };
    ResetCapture();
    ftl::print << CStrLike{"via-cstr"} << ftl::endl;
    CHECK(std::strcmp(gCapture.Data, "via-cstr\n") == 0);

    ResetCapture();
    ftl::print(ftl::hex, -255, 255, ftl::dec, 10);
    CHECK(std::strcmp(gCapture.Data, "-ff ff 10\n") == 0);

    // String with embedded newline flushes as one atomic buffer write.
    ResetCapture();
    ftl::print << "partial\nrest";
    CHECK(std::strcmp(gCapture.Data, "partial\nrest") == 0);
    CHECK(ftl::console::GetStats().Buffered == 0);
    CHECK(gCapture.Calls == 1);
    static_cast<void>(ftl::console::Flush());
    CHECK(gCapture.Calls == 1);
}

void TestBufferReuseAndLargeOutput() {
    ResetAll();
    char big[10001];
    std::memset(big, 'x', sizeof(big) - 1);
    big[sizeof(big) - 1] = '\0';

    ftl::print << big << ftl::flush;
    ftl::console::Stats stats = ftl::console::GetStats();
    CHECK(gCapture.Length == 10000);
    CHECK(stats.Buffered == 0);
    CHECK(stats.WriteCalls == 1);
    CHECK(stats.BytesWritten == 10000);
    CHECK(gCapture.Data[0] == 'x' && gCapture.Data[9999] == 'x');

    ResetCapture();
    const char* words[] = {"alpha", "beta", "gamma", "delta"};
    for (int i = 0; i < 300; ++i) {
        ftl::print(words[static_cast<std::size_t>(i) % 4], i * 3);
    }
    ftl::console::Flush();
    stats = ftl::console::GetStats();
    CHECK(gCapture.Length > 0);
    CHECK(std::strstr(gCapture.Data, "alpha 0\n") == gCapture.Data);
    CHECK(std::strstr(gCapture.Data, "delta 897\n") != nullptr);
    CHECK(stats.Buffered == 0);
    CHECK(gCapture.Data[gCapture.Length - 1] == '\n');
    std::size_t newlineCount = 0;
    for (std::size_t i = 0; i < gCapture.Length; ++i) {
        if (gCapture.Data[i] == '\n') {
            ++newlineCount;
        }
    }
    CHECK(newlineCount == 300);

    // The internal buffer remains usable after overflow and flushes.
    ResetCapture();
    ftl::print("small", 1);
    CHECK(std::strcmp(gCapture.Data, "small 1\n") == 0);
    CHECK(ftl::console::GetStats().Buffered == 0);
}

void TestTerminalClear() {
    ftl::console::Reset();
    ResetCapture();
    ftl::console::SetOutputSink(&CaptureSink, &gCapture, true);

    ftl::print << "term";
    CHECK(gCapture.Length == 0);
    ftl::print << ftl::clear;
    CHECK(std::strcmp(gCapture.Data, "term\x1b[2J\x1b[H") == 0);
    CHECK(ftl::console::GetStats().Clears == 1);
    CHECK(ftl::console::GetStats().Buffered == 0);
    CHECK(gCapture.Calls == 2);

    ResetCapture();
    CHECK(ftl::console::Clear());
    CHECK(std::strcmp(gCapture.Data, "\x1b[2J\x1b[H") == 0);
    CHECK(ftl::console::GetStats().Clears == 2);
    CHECK(gCapture.Calls == 1);

    ftl::console::Reset();
}

void TestInputAndPrompts() {
    ResetAll();

    bool answer = false;
    ftl::console::SetInputText("Y\n");
    ftl::output >> "Hi! I creator FTL, you are okay? (Y/N)" >> answer;
    CHECK(answer);
    CHECK(ftl::input.good());
    CHECK(std::strcmp(gCapture.Data, "Hi! I creator FTL, you are okay? (Y/N)") == 0);
    CHECK(gCapture.Calls == 1);

    ResetCapture();
    answer = true;
    ftl::console::SetInputText("n\n");
    ftl::output >> "again? (Y/N)" >> answer;
    CHECK(!answer);
    CHECK(std::strcmp(gCapture.Data, "again? (Y/N)") == 0);

    ResetCapture();
    ftl::console::SetInputText("YES\ntrue\nno\n0\n");
    bool b1 = false;
    bool b2 = false;
    bool b3 = true;
    bool b4 = true;
    ftl::input >> b1 >> b2 >> b3 >> b4;
    CHECK(b1 && b2 && !b3 && !b4);

    ResetCapture();
    ftl::console::SetInputText("y\n42\n-7\n3.5\nhello world\nZ\n");
    bool ok = false;
    int count = 0;
    int negative = 0;
    double ratio = 0.0;
    char name[32] = {};
    char letter = '?';
    ftl::output >> "ok? (Y/N)" >> ok >> "count?" >> count;
    ftl::input >> negative >> ratio >> name >> letter;
    CHECK(ok);
    CHECK(count == 42);
    CHECK(negative == -7);
    CHECK(ratio > 3.49 && ratio < 3.51);
    CHECK(std::strcmp(name, "hello world") == 0);
    CHECK(letter == 'Z');
    CHECK(std::strcmp(gCapture.Data, "ok? (Y/N)count?") == 0);

    // Invalid value preserves the destination and keeps the stream usable.
    ftl::console::SetInputText("maybe\n2147483647\n-2147483648\n2147483648\n0x10\n");
    bool flag = false;
    ftl::output >> "flag?" >> flag;
    CHECK(!flag);
    CHECK(ftl::input.fail());
    CHECK(ftl::console::LastInputError() == ftl::console::InputError::InvalidValue);
    ftl::input.clear();
    int maxInt = 0;
    int minInt = 0;
    int overflowValue = 123;
    int hexValue = 0;
    ftl::input >> maxInt >> minInt >> overflowValue;
    CHECK(maxInt == 2147483647);
    CHECK(minInt == -2147483647 - 1);
    CHECK(overflowValue == 123);
    CHECK(ftl::input.fail());
    CHECK(ftl::console::LastInputError() == ftl::console::InputError::InvalidValue);
    ftl::input.clear();
    CHECK(ftl::input.good());
    ftl::console::SetInputText("0x10\n");
    ftl::input >> hexValue;
    CHECK(hexValue == 16);

    // Unsigned parsing and floats.
    ftl::console::SetInputText("18446744073709551615\n-1\n2.5\n");
    ftl::Uint64 big = 0;
    ftl::Uint64 badUnsigned = 9;
    float smallFloat = 0.0f;
    ftl::input >> big;
    CHECK(big == 18446744073709551615ull);
    ftl::input >> badUnsigned;
    CHECK(badUnsigned == 9);
    CHECK(ftl::console::LastInputError() == ftl::console::InputError::InvalidValue);
    ftl::console::SetInputText("2.5\n");
    ftl::input >> smallFloat;
    CHECK(smallFloat > 2.49f && smallFloat < 2.51f);

    // EOF handling.
    ftl::console::SetInputText("");
    int missing = 5;
    ftl::input >> missing;
    CHECK(missing == 5);
    CHECK(ftl::input.fail());
    CHECK(ftl::console::LastInputError() == ftl::console::InputError::EndOfFile);
    ftl::input.clear();
    CHECK(ftl::input.good());
}

void TestReadLineAndCustomSource() {
    ftl::console::Reset();
    ftl::console::SetInputText("one\r\ntwo\r\nlast");
    char buffer[5] = {};
    std::size_t length = 0;
    CHECK(ftl::console::ReadLine(buffer, sizeof(buffer), &length));
    CHECK(std::strcmp(buffer, "one") == 0);
    CHECK(length == 3);
    CHECK(ftl::console::ReadLine(buffer, sizeof(buffer), &length));
    CHECK(std::strcmp(buffer, "two") == 0);
    CHECK(ftl::console::ReadLine(buffer, sizeof(buffer), &length));
    CHECK(std::strcmp(buffer, "last") == 0);
    CHECK(!ftl::console::ReadLine(buffer, sizeof(buffer), &length));

    ftl::console::SetInputText("abcdefghij\nnext\n");
    char tiny[5] = {};
    CHECK(ftl::console::ReadLine(tiny, sizeof(tiny), &length));
    CHECK(std::strcmp(tiny, "abcd") == 0);
    CHECK(length == 4);
    CHECK(ftl::console::ReadLine(buffer, sizeof(buffer), &length));
    CHECK(std::strcmp(buffer, "next") == 0);

    CHECK(!ftl::console::ReadLine(nullptr, 4, &length));
    CHECK(ftl::console::LastInputError() ==
          ftl::console::InputError::InvalidArgument);

    struct Drip {
        const char* Text;
        std::size_t Length;
        std::size_t Position;
        std::size_t Step;
    };
    const char* sourceText = "314\nhello\n";
    Drip drip = {sourceText, std::strlen(sourceText), 0, 1};
    const auto dripRead = [](char* out, std::size_t capacity,
                             void* user) noexcept -> std::size_t {
        Drip* state = static_cast<Drip*>(user);
        if (state == nullptr || state->Position >= state->Length) {
            return 0;
        }
        std::size_t count = state->Length - state->Position;
        if (count > state->Step) {
            count = state->Step;
        }
        if (count > capacity) {
            count = capacity;
        }
        std::memcpy(out, state->Text + state->Position, count);
        state->Position += count;
        return count;
    };
    ftl::console::InputReadFn dripFunction = dripRead;
    ftl::console::SetInputSource(dripFunction, &drip);
    int number = 0;
    char word[16] = {};
    ftl::input >> number >> word;
    CHECK(number == 314);
    CHECK(std::strcmp(word, "hello") == 0);

    ftl::console::ResetInput();
    ftl::console::Reset();
}

void TestOutputFdHook() {
    std::FILE* temp = std::tmpfile();
    CHECK(temp != nullptr);
    if (temp == nullptr) {
        return;
    }
#if defined(_WIN32)
    const int fd = ::_fileno(temp);
#else
    const int fd = ::fileno(temp);
#endif
    CHECK(fd >= 0);
    ftl::console::Reset();
    ftl::console::SetOutputFd(fd);
    ftl::print << "fd-out" << ftl::endl;
    CHECK(ftl::console::Clear());
    CHECK(ftl::console::Flush());
    ftl::console::ResetOutput();
    std::fflush(temp);
    CHECK(std::fseek(temp, 0, SEEK_SET) == 0);
    char data[64] = {};
    const std::size_t got = std::fread(data, 1, sizeof(data) - 1, temp);
    CHECK(got == 7);
    CHECK(std::memcmp(data, "fd-out\n", 7) == 0);
    std::fclose(temp);
    ftl::console::Reset();
}

void TestOutputFailureAndThreadSafety() {
    ResetAll();

    gCapture.Fail = true;
    ftl::print << "will-fail";
    CHECK(!ftl::console::Flush());
    CHECK(ftl::console::GetStats().BytesWritten == 0);
    CHECK(ftl::console::GetStats().Buffered == 0);

    gCapture.Fail = false;
    ResetCapture();
    ftl::print << "after-fail" << ftl::endl;
    CHECK(std::strcmp(gCapture.Data, "after-fail\n") == 0);

    ResetAll();
    constexpr int kThreads = 4;
    constexpr int kLines = 100;
    std::atomic<int> ready{0};
    std::atomic<bool> go{false};
    std::thread workers[kThreads];
    for (int t = 0; t < kThreads; ++t) {
        workers[t] = std::thread([t, &ready, &go]() {
            ready.fetch_add(1);
            while (!go.load()) {
                std::this_thread::yield();
            }
            for (int i = 0; i < kLines; ++i) {
                ftl::print("t", t, i);
            }
        });
    }
    while (ready.load() != kThreads) {
        std::this_thread::yield();
    }
    go.store(true);
    for (int t = 0; t < kThreads; ++t) {
        workers[t].join();
    }
    CHECK(ftl::console::Flush());
    CHECK(ftl::console::GetStats().Buffered == 0);

    bool seen[kThreads][kLines] = {};
    int lines = 0;
    std::size_t pos = 0;
    while (pos < gCapture.Length) {
        std::size_t end = pos;
        while (end < gCapture.Length && gCapture.Data[end] != '\n') {
            ++end;
        }
        CHECK(end < gCapture.Length);
        char line[64];
        const std::size_t length = end - pos;
        CHECK(length < sizeof(line));
        std::memcpy(line, gCapture.Data + pos, length);
        line[length] = '\0';
        int threadId = -1;
        int index = -1;
        char extra = '\0';
        const int parsed = std::sscanf(line, "t %d %d %c", &threadId, &index,
                                      &extra);
        CHECK(parsed == 2);
        CHECK(threadId >= 0 && threadId < kThreads);
        CHECK(index >= 0 && index < kLines);
        CHECK(!seen[threadId][index]);
        seen[threadId][index] = true;
        ++lines;
        pos = end + 1;
    }
    CHECK(lines == kThreads * kLines);
    for (int t = 0; t < kThreads; ++t) {
        for (int i = 0; i < kLines; ++i) {
            CHECK(seen[t][i]);
        }
    }

    ftl::console::Reset();
    std::printf("ConsoleTest: %d checks passed\n", gChecks);
}

} // namespace

int main() {
    TestStreamAndManipulators();
    TestPrintConvenience();
    TestBufferReuseAndLargeOutput();
    TestTerminalClear();
    TestInputAndPrompts();
    TestReadLineAndCustomSource();
    TestOutputFdHook();
    TestOutputFailureAndThreadSafety();
    return 0;
}

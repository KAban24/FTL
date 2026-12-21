(function () {
  const B = (en, ru) => ({ en: en, ru: ru });
  const W = (kind) => ({ t: "widget", kind: kind });

  const COMMON_BUILD_CMAKE = `cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/quickstart
ctest --test-dir build --output-on-failure`;

  const HELLO_CODE = `#include "ftl.hpp"

int main() {
    ftl::print("hello from FTL");
    ftl::string name = "core";
    ftl::print("path =", name.c_str(), "len =", name.size());
    ftl::time::sleep::milli(1);
    return 0;
}`;

  const FIRST_PROGRAM_CODE = `#include "ftl.hpp"

int main() {
    ftl::vector<int> squares;
    for (int i = 1; i <= 6; ++i) {
        squares.push_back(i * i);
    }
    ftl::print("count =", squares.size(), "last =", squares[squares.size() - 1]);

    ftl::string text = ftl::conv::ToString(squares[5]);
    int parsed = 0;
    const bool ok = ftl::conv::TryParse<int>(text.c_str(), &parsed);
    if (ok) {
        ftl::print("parsed =", parsed);
    }

    ftl::hashMap<ftl::string, int> scores;
    scores.insert(ftl::string("alpha"), 10);
    int* found = scores.find(ftl::string("alpha"));
    if (found != nullptr) {
        ftl::print("alpha =", *found);
    }
    return 0;
}`;

  const OOP_CODE = `#include "ftl.hpp"

int main() {
    ftl::random<int> dice(42u);
    const int roll = dice.gen(1, 6);
    ftl::print("roll =", roll);

    ftl::mt::ThreadPool pool;
    pool.set.workers(4).queue(1024);
    pool.parallelFor(64, [](size_t i) {
        ftl::time::sleep::nano(100u + static_cast<uint64_t>(i));
    });
    pool.waitIdle();
    pool.stop();
    return 0;
}`;

  const RANDOM_BEGINNER_CODE = `#include "ftl.hpp"

int main() {
    ftl::random<uint16_t> cords;
    const uint16_t cord_a = cords.gen(0, 100);
    const uint16_t cord_b = cords.gen(0, 100);
    ftl::print("cords:", cord_a, cord_b);

    ftl::random<int> dice(42u);
    const int die = dice.gen(1, 6);
    const double unit = dice.real(0.0, 1.0);
    const bool lucky = dice.chance(0.25);
    const ftl::string token = dice.token(16);
    ftl::print("die =", die, "unit =", unit, "lucky =", lucky);
    ftl::print("token =", token.c_str());
    return 0;
}`;

  const ECHO_SERVER_CODE = `#include "ftl.hpp"
#include "core/packet.hpp"

struct EchoHandler {
    void OnOpen(ftl::net::WorkerContext&, ftl::net::Connection&) noexcept {}

    void OnData(ftl::net::WorkerContext&, ftl::net::Connection& conn,
                ftl::net::ByteSpan data) noexcept {
        ftl::net::PacketBuilder reply;
        reply.type(2).flags(1).u32(static_cast<uint32_t>(data.Length))
             .bytes(data.Data, data.Length);
        if (reply.ok()) {
            (void)reply.send(conn);
        }
    }

    void OnClose(ftl::net::WorkerContext&, ftl::net::Connection&,
                 ftl::net::CloseReason) noexcept {}
};

int main() {
    ftl::net::Server<EchoHandler> server;
    server.set.address(ftl::net::Address::LoopbackIpv4(0))
              .port(8080).workers(4).backlog(1024)
              .maxConnections(1024).idleTimeoutMs(30000)
              .frameCodec(true, 4096).tcpNoDelay(true).reusePort(true);

    if (server.start() != ftl::net::ReactorError::None) {
        return 1;
    }
    const uint16_t port = server.port();
    ftl::print("listening on port", port);
    const ftl::net::ServerStats stats = server.stats();
    ftl::print("workers =", stats.Workers, "active =", stats.Active);
    server.stop();
    return 0;
}`;

  const CONCURRENCY_BEGINNER_CODE = `#include "ftl.hpp"

int main() {
    ftl::mt::ThreadPool pool;
    pool.set.workers(4).queue(256);

    ftl::mt::Counter hits;
    ftl::mt::Flag ready;

    pool.parallelFor(100, [&](size_t i) {
        hits.inc();
        if (i == 0) {
            ready.set();
        }
    });
    pool.waitIdle();

    const int64_t total = pool.parallelReduce(
        1000, 0,
        [](size_t i) { return static_cast<int>(i); },
        [](int a, int b) { return a + b; });
    ftl::print("hits =", hits.get(), "total =", total, "ready =", ready.test());

    ftl::mt::Channel<int> jobs;
    jobs.set.capacity(8);
    (void)jobs.send(42);
    int value = 0;
    if (jobs.receive(value)) {
        ftl::print("job =", value);
    }
    jobs.close();

    pool.submit([&]() { hits.add(5); });
    pool.waitIdle();
    pool.stop();
    return 0;
}`;

  const LIFECYCLE_CODE = `#include "ftl.hpp"
#include "core/packet.hpp"

struct EchoHandler {
    void OnOpen(ftl::net::WorkerContext& worker, ftl::net::Connection& conn) noexcept {
        ftl::print("open id =", conn.id(), "worker =", worker.Id());
    }

    void OnData(ftl::net::WorkerContext& worker, ftl::net::Connection& conn,
                ftl::net::ByteSpan data) noexcept {
        (void)worker;
        ftl::net::PacketBuilder packet;
        packet.type(7).flags(1).u32(static_cast<uint32_t>(data.Length));
        (void)packet.send(conn);
    }

    void OnFrame(ftl::net::WorkerContext&, ftl::net::Connection& conn,
                 ftl::net::FrameView frame) noexcept {
        ftl::net::PacketBuilder reply;
        reply.type(frame.Type).flags(frame.Flags).payload(frame.Payload);
        if (reply.ok()) {
            (void)reply.send(conn);
        }
    }

    void OnClose(ftl::net::WorkerContext&, ftl::net::Connection& conn,
                 ftl::net::CloseReason reason) noexcept {
        ftl::print("close id =", conn.id(), "reason =", static_cast<int>(reason));
    }
};`;

  const SERVER_START_CODE = `#include "ftl.hpp"

int main() {
    ftl::net::Server<EchoHandler> server;
    server.set.address(ftl::net::Address::LoopbackIpv4(0))
              .port(0)
              .workers(4)
              .backlog(1024)
              .frameCodec(true, 4096);

    if (!server.set.valid()) {
        return 2;
    }
    const ftl::net::ReactorError err = server.start();
    if (err != ftl::net::ReactorError::None) {
        ftl::print("start failed:", static_cast<int>(err));
        return 1;
    }

    const uint16_t port = server.port();
    const bool alive = server.running();
    ftl::net::ServerStats stats = server.stats();
    ftl::print("port =", port, "alive =", alive, "workers =", stats.Workers);

    server.stop();

    server.set.port(9090).workers(8);
    if (server.start() == ftl::net::ReactorError::None) {
        ftl::print("restarted on", server.port());
        server.stop();
    }
    return 0;
}`;

  const BACKPRESSURE_CODE = `#include "ftl.hpp"
#include "core/packet.hpp"

struct MetricsHandler {
    void OnData(ftl::net::WorkerContext& worker, ftl::net::Connection& conn,
                ftl::net::ByteSpan data) noexcept {
        if (data.Length > 4096) {
            conn.closeNow(ftl::net::CloseReason::InputOverflow);
            return;
        }
        ftl::net::PacketBuilder packet;
        packet.type(9).flags(0).payload(data);
        if (!packet.send(conn)) {
            conn.closeAfterWrite(ftl::net::CloseReason::OutputBackpressure);
            return;
        }
        const ftl::net::WorkerStats ws = worker.Stats();
        if (ws.BackpressureHits > 1000) {
            (void)worker.Wake();
        }
    }
};

void PrintServerStats(const ftl::net::ServerStats& stats) {
    ftl::print("accepted =", stats.Accepted, "closed =", stats.Closed);
    ftl::print("requests =", stats.Requests, "active =", stats.Active);
    ftl::print("dropped =", stats.Dropped, "timeouts =", stats.Timeouts);
    ftl::print("backpressure =", stats.BackpressureHits,
               "pool_empty =", stats.PoolExhausted);
}`;

  const PACKET_CODE = `#include "ftl.hpp"
#include "core/packet.hpp"

size_t BuildLogin(ftl::net::PacketBuilder& p, uint32_t userId,
                      const char* name) {
    p.clear();
    p.type(7).flags(1).maxPayload(4096).endian(ftl::net::Endian::Big);
    p.u32(userId).u16(3).text(name);
    if (!p.ok()) {
        return 0;
    }
    return p.encodedSize();
}

bool SendEncoded(ftl::net::Connection& conn,
                 const ftl::net::PacketBuilder& p) {
    if (!p.ok() || p.encodedSize() == 0) {
        return false;
    }
    ftl::Byte buffer[256];
    size_t written = 0;
    const ftl::net::NetError err = p.encode(
        ftl::net::MutableByteSpan(buffer, sizeof(buffer)), &written);
    if (err != ftl::net::NetError::None) {
        return false;
    }
    return conn.send(ftl::net::ByteSpan(buffer, written));
}

void SendTyped(ftl::net::Connection& conn) {
    ftl::net::PacketBuilder packet;
    packet.type(7).flags(1).u32(42).text("hello");
    if (packet.ok() && packet.send(conn)) {
        ftl::print("sent bytes =", packet.size(), "frame =", packet.encodedSize());
    }
    ftl::net::PacketBuilder raw;
    raw.type(1).u8(1).i32(-5).varU64(300u).lengthPrefixed(
        ftl::net::ByteSpan("abc", 3), 16);
    if (raw.ok()) {
        (void)raw.sendRaw(conn);
    }
}`;

  const RANDOM_INTERMEDIATE_CODE = `#include "ftl.hpp"

int main() {
    ftl::random<int> a(42u);
    ftl::random<int> b(42u);
    const int x = a.gen(1, 6);
    const int y = b.gen(1, 6);
    ftl::print("same seed:", x == y);

    ftl::random<int> local;
    const int r0 = local.gen(-10, 10);
    const int r1 = local.gen(-10, 10);
    const double u = local.real(0.0, 1.0);
    const bool hit = local.chance(0.5);
    const ftl::string session = local.token(24);
    ftl::print(r0, r1, u, hit, session.c_str());
    return 0;
}`;

  const POOL_INTERMEDIATE_CODE = `#include "ftl.hpp"

int main() {
    ftl::mt::ThreadPool pool;
    pool.set.workers(8).queueCapacity(4096).autoStart(true);

    ftl::vector<int> items;
    items.resize(10000);
    pool.parallelFor(items.size(), [&](size_t i) {
        items[i] = static_cast<int>((i * 37u) % 101u);
    }, 256);

    const int64_t sum = pool.parallelReduce(
        items.size(), int64_t(0),
        [&](size_t i) { return static_cast<int64_t>(items[i]); },
        [](int64_t left, int64_t right) { return left + right; },
        512);

    pool.waitIdle();
    ftl::print("sum =", sum, "queued =", pool.queued());

    ftl::mt::Channel<int> jobs;
    jobs.set.capacity(256);
    const bool sent = jobs.send(42);
    int value = 0;
    const bool got = jobs.receive(value);
    ftl::print("sent =", sent, "got =", got, "value =", value,
               "size =", jobs.size());
    jobs.close();
    ftl::print("closed =", jobs.closed());

    pool.submit([]() { ftl::time::sleep::milli(1); });
    pool.waitIdleFor(1000000000ull);
    pool.stop();
    return 0;
}`;

  const VERIFY_CODE = `cmake -S . -B build-release -DCMAKE_BUILD_TYPE=Release -DFTL_BUILD_TESTS=ON -DFTL_BUILD_BENCHMARKS=ON
cmake --build build-release -j
ctest --test-dir build-release --output-on-failure
sh Tests/audit_no_stl.sh
sh Tests/audit_core_no_sf.sh
python3 Tests/crypto_reference_check.py`;

  const REACTOR_CODE = `#include "ftl.hpp"

int main() {
    ftl::net::Server<MyHandler> server;
    server.set.port(8080).workers(8).reusePort(true).frameCodec(true, 65536);
    if (server.start() != ftl::net::ReactorError::None) {
        return 1;
    }
    ftl::print("backend =", server.backendName(),
               "fallback =", server.BackendUsingFallback());
    const ftl::net::ReactorError wake = server.wakeWorker(0);
    (void)wake;
    server.stop();
    return 0;
}`;

  const WIRE_CODE = `ftl::net::PacketBuilder packet;
packet.type(7).flags(1).u32(42).text("hello");
const size_t frameSize = packet.encodedSize();

ftl::Byte storage[128];
size_t written = 0;
const ftl::net::NetError encodeErr = packet.encode(
    ftl::net::MutableByteSpan(storage, sizeof(storage)), &written);

ftl::net::FrameView view{};
size_t consumed = 0;
const ftl::net::NetError decodeErr = ftl::net::TryDecodeFrame(
    ftl::net::ByteSpan(storage, written), &view, &consumed, 1u << 20, true);`;

  const POOL_INTERNALS_CODE = `ftl::mt::ThreadPool pool;
pool.set.workers(4).queue(1024);
pool.parallelFor(count, [&](size_t i) {
    out[i] = Transform(in[i]);
});

ftl::mt::Counter done;
ftl::mt::Flag stop;
ftl::mt::Channel<int> queue;
queue.set.capacity(64);
if (!queue.send(7)) {
    ftl::time::sleep::nano(100);
}
int item = 0;
if (queue.receive(item)) {
    done.add(static_cast<int64_t>(item));
}`;

  const RANDOM_INTERNALS_CODE = `ftl::random<uint32_t> cords;
const uint32_t full = cords.gen(0u, 0xFFFFFFFFu);
const uint32_t small = cords.gen(10u, 20u);

ftl::random<int> dice(42u);
const double unit = dice.real(0.0, 1.0);
const ftl::string token = dice.token(32);
ftl::print(full, small, unit, token.c_str());`;

  const CRYPTO_CODE = `#include "ftl.hpp"

int main() {
    ftl::crypto::u8 digest[32];
    if (!ftl::crypto::Sha256Digest("abc", 3, digest)) {
        return 1;
    }
    ftl::Byte buffer[64];
    ftl::mem::Fill(buffer, 0x5A, sizeof(buffer));
    ftl::Byte copy[64];
    ftl::mem::Copy(copy, buffer, sizeof(buffer));
    ftl::print("equal =", ftl::mem::Equal(buffer, copy, sizeof(buffer)));
    return 0;
}`;

  const SORT_BENCH_NOTE = `int values[] = {5, 1, 4, 2, 3};
ftl::Sort(values, 5);
ftl::print("min =", values[0], "max =", values[4]);`;

  window.FTL_LEARN = {
    levels: [
      {
        id: "beginner",
        num: "01",
        label: B("Beginner", "Чайник"),
        title: B("From zero to a running server", "С нуля до работающего сервера"),
        lead: B("No prior FTL knowledge required. By the end of this level you can build the library, use the core objects, draw random numbers, start a small echo server and run work on a thread pool.",
                "Предварительные знания FTL не нужны. К концу этого уровня вы соберёте библиотеку, освоите основные объекты, научитесь генерировать случайные числа, запустите простой эхо-сервер и выполните работу в пуле потоков."),
        meta: [
          B("Core path: ftl.hpp + ftl_core", "Core-путь: ftl.hpp + ftl_core"),
          B("7 chapters · ~25 min", "7 глав · ~25 мин"),
          B("No internals", "Без внутренностей")
        ],
        chapters: [
          {
            id: "setup",
            title: B("What FTL is and how to build it", "Что такое FTL и как его собрать"),
            kicker: B("Chapter 01", "Глава 01"),
            blocks: [
              { t: "p", text: B("FTL (Freestanding Template Library) is a C++20 runtime that ships its own containers, networking, random numbers, concurrency and math without the C++ standard library. The library builds with exceptions and RTTI disabled and keeps all hot code in headers.",
                                         "FTL (Freestanding Template Library) — это рантайм C++20 со своими контейнерами, сетью, случайными числами, многопоточностью и математикой без стандартной библиотеки C++. Библиотека собирается без исключений и RTTI, а весь горячий код держит в заголовках.") },
              { t: "p", text: B("There are two release paths. The **core** path (`ftl.hpp` + CMake target `ftl_core`) is the fast release runtime with zero SF checks. The optional **SF** layer (`ftl_sf.hpp` + target `ftl`) adds checked containers and diagnostics for debugging and prototypes. This Learn tab and all examples here use the core path only.",
                                         "Есть два релизных пути. **Core**-путь (`ftl.hpp` + цель CMake `ftl_core`) — быстрый релизный рантайм без проверок SF. Опциональный слой **SF** (`ftl_sf.hpp` + цель `ftl`) добавляет проверяемые контейнеры и диагностику для отладки и прототипов. Этот учебник и все примеры здесь используют только core-путь.") },
              { t: "steps", items: [
                B("Install a C++20 compiler (GCC or Clang) and CMake on Linux x86-64.", "Установите компилятор C++20 (GCC или Clang) и CMake на Linux x86-64."),
                B("Configure and build the repository in Release mode.", "Настройте и соберите репозиторий в режиме Release."),
                B("Run the quickstart binary and the test suite.", "Запустите бинарник quickstart и набор тестов."),
                B("Create your own file that includes `ftl.hpp` and links `ftl_core`.", "Создайте свой файл, который подключает `ftl.hpp` и линкуется с `ftl_core`.")
              ] },
              { t: "code", file: "shell", lang: "shell", code: COMMON_BUILD_CMAKE },
              { t: "code", file: "hello.cpp", lang: "cpp", code: HELLO_CODE },
              { t: "note", kind: "tip", title: B("Compile your own file", "Компиляция своего файла"),
                text: B("The repository CMakeLists builds target `ftl_core`. Link your executable against it: `target_link_libraries(hello PRIVATE ftl_core)`. A direct compiler command line is listed on the Community page and in README.md; it needs the core `.cpp` runtime files plus `-pthread -ldl`.",
                        "CMakeLists репозитория собирает цель `ftl_core`. Слинкуйте свой исполняемый файл с ней: `target_link_libraries(hello PRIVATE ftl_core)`. Прямая команда компилятора приведена на странице «Сообщество» и в README.md; ей нужны core-исходники `.cpp` рантайма и флаги `-pthread -ldl`.") },
              { t: "note", kind: "warn", title: B("Beta status", "Статус беты"),
                text: B("FTL is beta v0.4.0-beta. The API may still change without compatibility shims. Verified target is Linux x86-64 usermode. The core path performs no bounds checks on containers, so validate inputs yourself.",
                        "FTL — бета v0.4.0-beta. API ещё может меняться без слоёв совместимости. Проверенная цель — Linux x86-64 usermode. Core-путь не проверяет границы контейнеров, поэтому проверяйте входы сами.") }
            ]
          },
          {
            id: "first-program",
            title: B("First program: print, strings, containers", "Первая программа: print, строки, контейнеры"),
            kicker: B("Chapter 02", "Глава 02"),
            blocks: [
              { t: "p", text: B("One include gives you the whole core umbrella: `ftl::vector`, `ftl::string`, `ftl::hashMap`, `ftl::print` and helpers for text conversion. Names start lowercase (`ftl::vector`, `ftl::string`), and containers report failure with `bool` or `nullptr` instead of throwing exceptions.",
                                         "Один include даёт весь core-зонтик: `ftl::vector`, `ftl::string`, `ftl::hashMap`, `ftl::print` и помощники преобразования текста. Имена начинаются с нижнего регистра (`ftl::vector`, `ftl::string`), а контейнеры сообщают об ошибке через `bool` или `nullptr`, не бросая исключений.") },
              { t: "code", file: "first.cpp", lang: "cpp", code: FIRST_PROGRAM_CODE },
              { t: "table", head: [B("Type", "Тип"), B("What it is", "Что это"), B("When to use", "Когда использовать")], rows: [
                [B("`ftl::vector<T>`", "`ftl::vector<T>`"), B("Contiguous dynamic array", "Непрерывный динамический массив"), B("Default sequence: push_back, size, operator[]", "Обычная последовательность: push_back, size, operator[]")],
                [B("`ftl::string`", "`ftl::string`"), B("16-byte string with 15-char SSO", "16-байтная строка с SSO на 15 символов"), B("Text values; `.c_str()` for C APIs", "Текстовые значения; `.c_str()` для C API")],
                [B("`ftl::deque<T>`", "`ftl::deque<T>`"), B("Double-ended queue", "Двусторонняя очередь"), B("Push and pop on both ends", "Добавление и удаление с обоих концов")],
                [B("`ftl::list<T>`", "`ftl::list<T>`"), B("Linked list", "Связный список"), B("Stable iterators and splicing", "Стабильные итераторы и вставка")],
                [B("`ftl::hashMap<K, V>`", "`ftl::hashMap<K, V>`"), B("Open-addressed hash map", "Хеш-таблица с открытой адресацией"), B("Key to value lookups; check Find for nullptr", "Поиск по ключу; проверяйте nullptr у Find")],
                [B("`ftl::print(...)`", "`ftl::print(...)`"), B("Atomic line printing", "Атомарный вывод строки"), B("Logging and examples; values separated by space", "Логи и примеры; значения через пробел")]
              ] },
              { t: "note", kind: "why", title: B("Why no std:: containers", "Почему не std:: контейнеры"),
                text: B("The library compiles with `-fno-exceptions -fno-rtti` and never pulls standard library headers on the core path. `ftl::string` stores short text inline in 16 bytes, and every container returns `bool` or `nullptr` on failure, which keeps control flow explicit.",
                        "Библиотека собирается с `-fno-exceptions -fno-rtti` и не тянет заголовки стандартной библиотеки на core-пути. `ftl::string` хранит короткий текст прямо в 16 байтах, а контейнеры возвращают `bool` или `nullptr` при ошибке, что делает поток управления явным.") },
              { t: "note", kind: "warn", title: B("Check return values", "Проверяйте возвраты"),
                text: B("`ftl::hashMap::Find` returns a pointer or `nullptr`. `TryParse` returns `bool`. In core there is no hidden safety net, so always branch on the result before dereferencing.",
                        "`ftl::hashMap::Find` возвращает указатель или `nullptr`. `TryParse` возвращает `bool`. В core нет скрытой страховки, поэтому всегда проверяйте результат перед разыменованием.") }
            ]
          },
          {
            id: "oop-primitives",
            title: B("OOP primitives that read like English", "ООП-примитивы, читаемые как английский текст"),
            kicker: B("Chapter 03", "Глава 03"),
            blocks: [
              { t: "p", text: B("New FTL primitives are small objects with lowercase, chainable operations. You create an object, configure it through `.set` or fluent methods, then call a verb such as `.gen()`, `.send()` or `.stop()`. State lives inside the object, not in global configuration.",
                                         "Новые примитивы FTL — небольшие объекты с методами в нижнем регистре и цепочками вызовов. Создайте объект, настройте его через `.set` или fluent-методы, затем вызовите действие: `.gen()`, `.send()` или `.stop()`. Состояние живёт внутри объекта, а не в глобальной конфигурации.") },
              { t: "code", file: "oop.cpp", lang: "cpp", code: OOP_CODE },
              { t: "table", head: [B("Object", "Объект"), B("Configure", "Настройка"), B("Do work", "Работа")], rows: [
                [B("`ftl::random<T>`", "`ftl::random<T>`"), B("Constructor seed or default; type `T` picks result width", "Конструктор с seed или по умолчанию; тип `T` задаёт ширину результата"), B("`gen(low, high)`, `real(low, high)`, `chance(p)`, `token(n)`", "`gen(low, high)`, `real(low, high)`, `chance(p)`, `token(n)`")],
                [B("`ftl::net::Server<H>`", "`ftl::net::Server<H>`"), B("`server.set.port(...).workers(...)...`", "`server.set.port(...).workers(...)...`"), B("`start()`, `port()`, `running()`, `stats()`, `stop()`", "`start()`, `port()`, `running()`, `stats()`, `stop()`")],
                [B("`ftl::net::PacketBuilder`", "`ftl::net::PacketBuilder`"), B("`type`, `flags`, `maxPayload`, `endian`", "`type`, `flags`, `maxPayload`, `endian`"), B("`u32(...)`, `text(...)`, `encode(...)`, `send(conn)`", "`u32(...)`, `text(...)`, `encode(...)`, `send(conn)`")],
                [B("`ftl::mt::ThreadPool`", "`ftl::mt::ThreadPool`"), B("`pool.set.workers(n).queue(capacity)`", "`pool.set.workers(n).queue(capacity)`"), B("`submit`, `parallelFor`, `parallelReduce`, `waitIdle`, `stop`", "`submit`, `parallelFor`, `parallelReduce`, `waitIdle`, `stop`")],
                [B("`ftl::mt::Channel<T>`", "`ftl::mt::Channel<T>`"), B("`jobs.set.capacity(n)`", "`jobs.set.capacity(n)`"), B("`send`, `receive`, `close`, `closed`", "`send`, `receive`, `close`, `closed`")]
              ] },
              { t: "note", kind: "why", title: B("Why objects instead of free functions", "Почему объекты, а не свободные функции"),
                text: B("Typed construction makes the intent visible (`ftl::random<uint16_t>` produces 16-bit values; `uint16_t` works too with `<cstdint>`). Configuration stays with the instance, so two servers or two random streams in one process never fight over shared state, and moving the same code to several threads only requires separate objects.",
                        "Типизированное создание делает намерение явным (`ftl::random<uint16_t>` даёт 16-битные значения; `uint16_t` тоже работает с `<cstdint>`). Настройка остаётся у экземпляра, поэтому два сервера или два потока случайных чисел в одном процессе не делят глобальное состояние, а перенос кода в несколько потоков требует лишь отдельных объектов.") }
            ]
          },
          {
            id: "random",
            title: B("Random numbers without ceremony", "Случайные числа без церемоний"),
            kicker: B("Chapter 04", "Глава 04"),
            blocks: [
              { t: "p", text: B("`ftl::random<T>` is a class template: the template argument chooses the integer width you work with. `gen(low, high)` returns an integer in the inclusive range `[low, high]`. `real(low, high)` returns a floating-point value in the half-open range `[low, high)`. `chance(p)` gives a weighted coin flip and `token(n)` returns a secure lowercase hex `ftl::string` from `n` random bytes (2n characters).",
                                         "`ftl::random<T>` — класс-шаблон: аргумент шаблона задаёт ширину целых чисел. `gen(low, high)` возвращает целое во включающем диапазоне `[low, high]`. `real(low, high)` возвращает число с плавающей точкой в полуоткрытом диапазоне `[low, high)`. `chance(p)` даёт взвешенный бросок монеты, а `token(n)` возвращает безопасную hex-строку `ftl::string` из `n` случайных байт (2n символов).") },
              { t: "code", file: "random.cpp", lang: "cpp", code: RANDOM_BEGINNER_CODE },
              { t: "table", head: [B("Call", "Вызов"), B("Result", "Результат")], rows: [
                [B("`ftl::random<uint16_t> cords;`", "`ftl::random<uint16_t> cords;`"), B("Default-constructed generator with an independent stream for this thread", "Генератор по умолчанию с независимым потоком для этого потока")],
                [B("`ftl::random<int> dice(42u);`", "`ftl::random<int> dice(42u);`"), B("Deterministic generator: the same seed reproduces the same sequence", "Детерминированный генератор: тот же seed повторяет ту же последовательность")],
                [B("`cords.gen(0, 100)`", "`cords.gen(0, 100)`"), B("Integer in `[0, 100]`, both ends included, unbiased", "Целое в `[0, 100]`, обе границы включены, без смещения")],
                [B("`dice.real(0.0, 1.0)`", "`dice.real(0.0, 1.0)`"), B("Floating-point value in `[0.0, 1.0)`, upper bound excluded", "Число с плавающей точкой в `[0.0, 1.0)`, верхняя граница исключена")],
                [B("`dice.chance(0.25)`", "`dice.chance(0.25)`"), B("`true` with probability 0.25", "`true` с вероятностью 0.25")],
                [B("`dice.token(16)`", "`dice.token(16)`"), B("32-char lowercase hex token from 16 OS CSPRNG bytes, independent of the seed", "32-символьный hex-токен нижнего регистра из 16 байт CSPRNG ОС, не зависит от seed")],
                [B("`dice.gen(1, 6)` seeded with 42", "`dice.gen(1, 6)` с seed 42"), B("One of 1..6; repeatable for tests", "Одно из 1..6; воспроизводимо для тестов")]
              ] },
              W("random"),
              { t: "note", kind: "tip", title: B("Thread-local generators", "Потоковые генераторы"),
                text: B("A default-constructed `ftl::random<T>` owns its own thread-local state, so two threads creating their own objects do not share a sequence. Pass an explicit seed in tests when you need reproducible numbers. Use `token()` for passwords, session IDs and nonces: it returns hex produced from the OS CSPRNG regardless of how the object was seeded.",
                        "`ftl::random<T>`, созданный по умолчанию, владеет своим потоковым состоянием, поэтому два потока со своими объектами не делят последовательность. Передавайте явный seed в тестах, когда нужны воспроизводимые числа. Для паролей, ID сессий и nonce используйте `token()`: он возвращает hex из CSPRNG ОС независимо от seed объекта.") },
              { t: "note", kind: "why", title: B("Low-level API still exists", "Низкоуровневый API тоже остался"),
                text: B("Advanced code can still use the lower-level `ftl::rng::Random`, `ThreadRandom` and token helpers (the old `ftl::random` namespace moved to `ftl::rng` so the class template could take the short name). For everyday code the `ftl::random<T>` object is enough.",
                        "Продвинутый код по-прежнему может использовать низкоуровневые `ftl::rng::Random`, `ThreadRandom` и помощники токенов (старое пространство имён `ftl::random` переехало в `ftl::rng`, чтобы короткое имя занял класс-шаблон). Для повседневного кода достаточно объекта `ftl::random<T>`.") }
            ]
          },
          {
            id: "first-server",
            title: B("Your first echo server", "Ваш первый эхо-сервер"),
            kicker: B("Chapter 05", "Глава 05"),
            blocks: [
              { t: "p", text: B("A server is one object with a handler type: `ftl::net::Server<Handler>`. You configure it through `server.set`, call `start()` and check the returned `ftl::net::ReactorError`. The handler receives events on worker threads. To answer a client, fill a `PacketBuilder` with typed fields and call `send(conn)`.",
                                         "Сервер — один объект с типом обработчика: `ftl::net::Server<Handler>`. Настройте его через `server.set`, вызовите `start()` и проверьте возвращённый `ftl::net::ReactorError`. Обработчик получает события в рабочих потоках. Чтобы ответить клиенту, заполните `PacketBuilder` типизированными полями и вызовите `send(conn)`.") },
              { t: "code", file: "echo_server.cpp", lang: "cpp", code: ECHO_SERVER_CODE },
              { t: "p", text: B("The handler only needs the callbacks it cares about: `OnOpen`, `OnData`, `OnFrame`, `OnClose`. All callbacks return `void` and are marked `noexcept`. When frame mode is enabled with `frameCodec(true, maxPayload)`, complete frames arrive in `frame.Payload`; with frame mode off, `OnData` receives raw byte chunks.",
                                         "Обработчику нужны только те колбэки, которые ему важны: `OnOpen`, `OnData`, `OnFrame`, `OnClose`. Все колбэки возвращают `void` и помечены `noexcept`. Когда включён режим кадров через `frameCodec(true, maxPayload)`, целые кадры приходят в `frame.Payload`; без него `OnData` получает сырые куски байтов.") },
              { t: "table", head: [B("Setting", "Настройка"), B("Meaning", "Смысл")], rows: [
                [B("`address(...)`", "`address(...)`"), B("Bind address; `Address::LoopbackIpv4(0)` listens on 127.0.0.1", "Адрес привязки; `Address::LoopbackIpv4(0)` слушает 127.0.0.1")],
                [B("`port(8080)`", "`port(8080)`"), B("TCP port; `0` lets the OS pick a free port, read it with `server.port()`", "TCP-порт; `0` позволяет ОС выбрать свободный порт, узнайте его через `server.port()`")],
                [B("`workers(N)`", "`workers(N)`"), B("Number of worker threads (0 means resolve automatically)", "Число рабочих потоков (0 — подобрать автоматически)")],
                [B("`backlog(N)`", "`backlog(N)`"), B("Listen backlog queue length", "Длина очереди ожидающих подключений")],
                [B("`maxConnections(N)`", "`maxConnections(N)`"), B("Connection cap per worker", "Лимит соединений на воркер")],
                [B("`idleTimeoutMs(ms)`", "`idleTimeoutMs(ms)`"), B("Close idle connections after the given milliseconds (0 disables)", "Закрыть простаивающие соединения через указанные миллисекунды (0 отключает)")],
                [B("`frameCodec(true, max)`", "`frameCodec(true, max)`"), B("Enable the 16-byte framed protocol with CRC32 and payload cap", "Включить кадровый протокол с 16-байтным заголовком, CRC32 и лимитом payload")],
                [B("`tcpNoDelay(true)`", "`tcpNoDelay(true)`"), B("Disable Nagle algorithm for low latency", "Отключить алгоритм Нейгла ради низкой задержки")],
                [B("`reusePort(true)`", "`reusePort(true)`"), B("Allow each worker to bind its own listening socket (SO_REUSEPORT)", "Разрешить каждому воркеру свой слушающий сокет (SO_REUSEPORT)")]
              ] },
              W("server"),
              { t: "note", kind: "warn", title: B("Settings apply on the next start", "Настройки применяются при следующем старте"),
                text: B("`server.set` is bound to the server configuration. Changing it while the server is running does not reconfigure live workers; stop the server first, change settings, then start again. `server.start()` returns `ReactorError::Busy` if the server is already running.",
                        "`server.set` привязан к конфигурации сервера. Изменение настроек у работающего сервера не перенастраивает живые воркеры; сначала остановите сервер, измените настройки и запустите снова. `server.start()` вернёт `ReactorError::Busy`, если сервер уже запущен.") }
            ]
          },
          {
            id: "concurrency",
            title: B("Threads made boring: pool, counter, flag, channel", "Потоки без драмы: пул, счётчик, флаг, канал"),
            kicker: B("Chapter 06", "Глава 06"),
            blocks: [
              { t: "p", text: B("`ftl::mt::ThreadPool` runs tasks on a fixed set of workers. Configure workers and queue capacity with `pool.set`, then call `submit` for one task or `parallelFor` / `parallelReduce` for data-parallel loops. `waitIdle()` waits until all queued work is finished; `stop()` joins the threads.",
                                         "`ftl::mt::ThreadPool` выполняет задачи на фиксированном наборе воркеров. Настройте число воркеров и ёмкость очереди через `pool.set`, затем вызывайте `submit` для одной задачи или `parallelFor` / `parallelReduce` для параллельных циклов. `waitIdle()` ждёт завершения всей очереди; `stop()` дожидается завершения потоков.") },
              { t: "code", file: "threads.cpp", lang: "cpp", code: CONCURRENCY_BEGINNER_CODE },
              { t: "table", head: [B("Primitive", "Примитив"), B("Use it for", "Для чего")], rows: [
                [B("`ftl::mt::ThreadPool`", "`ftl::mt::ThreadPool`"), B("Running tasks and parallel loops on reusable workers", "Задачи и параллельные циклы на переиспользуемых воркерах")],
                [B("`ftl::mt::Counter`", "`ftl::mt::Counter`"), B("Atomic counter: `inc`, `add(n)`, `get`, `sub`, `reset`", "Атомарный счётчик: `inc`, `add(n)`, `get`, `sub`, `reset`")],
                [B("`ftl::mt::Flag`", "`ftl::mt::Flag`"), B("One-bit signal: `set`, `clear`, `test`, `toggle`, `wait`", "Однобитный сигнал: `set`, `clear`, `test`, `toggle`, `wait`")],
                [B("`ftl::mt::Channel<T>`", "`ftl::mt::Channel<T>`"), B("Bounded producer-consumer queue: `send`, `receive`, `close`", "Ограниченная очередь производитель-потребитель: `send`, `receive`, `close`")],
                [B("`ftl::mt::Atomic<T>`", "`ftl::mt::Atomic<T>`"), B("Single atomic value with explicit memory order", "Одно атомарное значение с явным порядком памяти")],
                [B("`ftl::mt::Mutex`", "`ftl::mt::Mutex`"), B("Mutual exclusion for larger critical sections", "Взаимное исключение для крупных критических секций")]
              ] },
              W("pool"),
              { t: "note", kind: "tip", title: B("Backpressure is a feature", "Backpressure — это возможность"),
                text: B("`Channel::send` returns `false` when the bounded buffer is full; `ThreadPool::submit` also respects queue capacity. That `false` is your signal to slow down or retry instead of growing memory forever. Close the channel when producers are finished so waiting receivers wake up.",
                        "`Channel::send` возвращает `false`, когда ограниченный буфер заполнен; `ThreadPool::submit` тоже уважает ёмкость очереди. Этот `false` — сигнал притормозить или повторить попытку вместо бесконечного роста памяти. Закрывайте канал по завершении производителей, чтобы ожидающие получатели проснулись.") }
            ]
          },
          {
            id: "mistakes",
            title: B("Common mistakes and where to go next", "Частые ошибки и куда двигаться дальше"),
            kicker: B("Chapter 07", "Глава 07"),
            blocks: [
              { t: "list", items: [
                B("Forgetting to link `ftl_core` (or the core `.cpp` files) gives undefined symbols; the library is header-first, not header-only for OS/allocator/network code.",
                  "Забыли слинковать `ftl_core` (или core-файлы `.cpp`) — получите неопределённые символы; библиотека header-first, но не header-only для кода ОС, аллокатора и сети."),
                B("Ignoring return values: `start()` returns `ReactorError`, `send()` and `TryParse()` return `bool`, `Find()` can return `nullptr`.",
                  "Игнорирование возвратов: `start()` возвращает `ReactorError`, `send()` и `TryParse()` возвращают `bool`, `Find()` может вернуть `nullptr`."),
                B("Creating `ftl::random<T>` with the same explicit seed in a loop repeats the same sequence every iteration; keep the generator object alive.",
                  "Создание `ftl::random<T>` с одним и тем же явным seed в цикле повторяет последовательность на каждой итерации; храните объект генератора живым."),
                B("Using `token()` expectations on seeded generators: tokens come from the OS CSPRNG and are independent of the seed.",
                  "Ожидание детерминизма от `token()` у генератора с seed: токены берутся из CSPRNG ОС и не зависят от seed."),
                B("Enabling `frameCodec(true)` on the server while the client sends raw bytes (or the reverse) produces protocol errors; both sides must agree on framing.",
                  "Включение `frameCodec(true)` на сервере при сырых байтах от клиента (или наоборот) даёт ошибки протокола; обе стороны должны согласовать кадрирование."),
                B("Calling `waitIdle()` from inside a pool task can deadlock because the worker waits on work queued behind itself. Wait from the owning thread.",
                  "Вызов `waitIdle()` из задачи пула может привести к взаимоблокировке: воркер ждёт работу, стоящую за ним. Ждите из владеющего потока."),
                B("Launching `parallelFor` for tiny loops (a few dozen elements) is slower than a plain loop because scheduling costs more than the work.",
                  "Запуск `parallelFor` для крошечных циклов (несколько десятков элементов) медленнее обычного цикла: планирование дороже самой работы.")
              ] },
              { t: "note", kind: "why", title: B("You now know the core loop", "Вы освоили базовый цикл"),
                text: B("Build -> configure objects -> do work -> check results -> stop cleanly. Everything else in FTL follows the same shape. Continue with the Intermediate level for full settings tables, handler lifecycle and tuning, or jump to Advanced internals when you need to know how the reactor, frames and SIMD dispatch work inside.",
                        "Сборка -> настройка объектов -> работа -> проверка результатов -> аккуратная остановка. Всё остальное в FTL устроено так же. Переходите на уровень Intermediate за полными таблицами настроек, жизненным циклом обработчика и тюнингом, или сразу в Advanced internals, когда понадобится понять реактор, кадры и SIMD-диспетчер изнутри.") },
              { t: "links", items: [
                { href: "#intermediate", text: B("Continue: Intermediate", "Дальше: Intermediate") },
                { href: "docs.html", text: B("Open the full API reference", "Открыть полный справочник API") },
                { href: "community.html", text: B("Build, test and report guide", "Сборка, тесты и отчёты") }
              ] }
            ]
          }
        ]
      },
      {
        id: "intermediate",
        num: "02",
        label: B("Intermediate", "Средний"),
        title: B("Settings, lifecycle, tuning and verification", "Настройки, жизненный цикл, тюнинг и проверка"),
        lead: B("Daily engineering with FTL: every server setting and handler callback, packet payload rules, backpressure and timeout tuning, random reproducibility, thread-pool flow control and a realistic verification loop.",
                "Ежедневная инженерная работа с FTL: все настройки сервера и колбэки обработчика, правила typed-payload в пакетах, backpressure и таймауты, воспроизводимость случайных чисел, управление потоком в пуле и реалистичный цикл проверки."),
        meta: [
          B("Settings tables + flows", "Таблицы настроек и сценарии"),
          B("7 chapters · ~45 min", "7 глав · ~45 мин"),
          B("Core vs SF guidance", "Ориентир core vs SF")
        ],
        chapters: [
          {
            id: "lifecycle",
            title: B("Handler lifecycle and WorkerContext", "Жизненный цикл обработчика и WorkerContext"),
            kicker: B("Chapter 01", "Глава 01"),
            blocks: [
              { t: "p", text: B("FTL detects handler callbacks at compile time: a handler can define any subset of `OnOpen`, `OnData`, `OnFrame` and `OnClose`, and the server never requires inheritance or virtual functions. Callbacks run on the worker thread that owns the connection, so they must be fast and non-blocking.",
                                         "FTL определяет колбэки обработчика на этапе компиляции: обработчик может определить любое подмножество `OnOpen`, `OnData`, `OnFrame` и `OnClose`, а сервер не требует наследования и виртуальных функций. Колбэки выполняются в рабочем потоке, владеющем соединением, поэтому они должны быть быстрыми и неблокирующими.") },
              { t: "code", file: "handler_lifecycle.cpp", lang: "cpp", code: LIFECYCLE_CODE },
              { t: "table", head: [B("Callback", "Колбэк"), B("Signature", "Сигнатура"), B("When it runs", "Когда вызывается")], rows: [
                [B("`OnOpen`", "`OnOpen`"), B("`(WorkerContext&, Connection&)`", "`(WorkerContext&, Connection&)`"), B("Connection accepted and registered on a worker", "Соединение принято и зарегистрировано на воркере")],
                [B("`OnData`", "`OnData`"), B("`(WorkerContext&, Connection&, ByteSpan)`", "`(WorkerContext&, Connection&, ByteSpan)`"), B("Incoming bytes without frame codec (or fallback from OnFrame)", "Входящие байты без кадрового кодека (или фолбэк из OnFrame)")],
                [B("`OnFrame`", "`OnFrame`"), B("`(WorkerContext&, Connection&, FrameView)`", "`(WorkerContext&, Connection&, FrameView)`"), B("Complete validated frame when `frameCodec(true)` is enabled", "Целый проверенный кадр при `frameCodec(true)`")],
                [B("`OnClose`", "`OnClose`"), B("`(WorkerContext&, Connection&, CloseReason)`", "`(WorkerContext&, Connection&, CloseReason)`"), B("Connection closed locally, by peer, timeout, overflow or stop", "Соединение закрыто локально, пиром, по таймауту, переполнению или остановке")]
              ] },
              { t: "table", head: [B("WorkerContext method", "Метод WorkerContext"), B("Returns", "Возвращает")], rows: [
                [B("`Id()` / `WorkerId()`", "`Id()` / `WorkerId()`"), B("Zero-based worker index", "Индекс воркера, начиная с нуля")],
                [B("`Config()`", "`Config()`"), B("Effective `const ServerConfig&` for this run", "Действующая `const ServerConfig&` этого запуска")],
                [B("`MaxConnections()`", "`MaxConnections()`"), B("Per-worker connection limit", "Лимит соединений на воркер")],
                [B("`Stats()`", "`Stats()`"), B("Snapshot of `WorkerStats` for this worker", "Снимок `WorkerStats` этого воркера")],
                [B("`NowMs()`", "`NowMs()`"), B("Monotonic milliseconds used by timers", "Монотонные миллисекунды таймеров")],
                [B("`Wake()`", "`Wake()`"), B("Wakes the worker event loop from another thread", "Будит цикл событий воркера из другого потока")]
              ] },
              { t: "note", kind: "warn", title: B("Do not block a worker", "Не блокируйте воркер"),
                text: B("Every worker serves many connections in one event loop. Long sleeps, file I/O or lock waits inside `OnData` stall all connections on that worker. Hand expensive work to a `ThreadPool` and reply from the worker later, or keep the callback short enough to finish immediately.",
                        "Каждый воркер обслуживает много соединений в одном цикле событий. Долгие сны, файловый ввод-вывод или ожидания блокировок внутри `OnData` тормозят все соединения этого воркера. Отдавайте тяжёлую работу в `ThreadPool`, а ответ отправляйте из воркера позже, либо держите колбэк достаточно коротким.") }
            ]
          },
          {
            id: "server-settings",
            title: B("Server settings and methods reference", "Справочник настроек и методов сервера"),
            kicker: B("Chapter 02", "Глава 02"),
            blocks: [
              { t: "p", text: B("`server.set` is a `ServerSettings` proxy bound to the server's base configuration. Each method returns the proxy for chaining. Changes take effect on the next `start()`; while the server runs, the active `config()` snapshot stays fixed. Defaults below come from `ServerConfig`.",
                                         "`server.set` — прокси `ServerSettings`, привязанный к базовой конфигурации сервера. Каждый метод возвращает прокси для цепочки. Изменения вступают в силу при следующем `start()`; пока сервер работает, активный снимок `config()` не меняется. Значения по умолчанию взяты из `ServerConfig`.") },
              { t: "table", head: [B("Method", "Метод"), B("Meaning", "Смысл"), B("Default", "По умолчанию")], rows: [
                [B("`address(const Address&)`", "`address(const Address&)`"), B("Bind address", "Адрес привязки"), "Default Address"],
                [B("`port(u16)`", "`port(u16)`"), B("TCP port; 0 picks an ephemeral port", "TCP-порт; 0 — эфемерный порт"), "0"],
                [B("`workers(u32)`", "`workers(u32)`"), B("Worker threads; 0 resolves automatically", "Рабочие потоки; 0 — автоматически"), "0"],
                [B("`backlog(int)`", "`backlog(int)`"), B("Listen backlog", "Очередь listen"), "4096"],
                [B("`maxConnections(usize)`", "`maxConnections(usize)`"), B("Connection limit per worker", "Лимит соединений на воркер"), "1024"],
                [B("`bufferBlockSize(usize)`", "`bufferBlockSize(usize)`"), B("Buffer pool block size in bytes", "Размер блока пула буферов в байтах"), "4096"],
                [B("`bufferBlocks(usize)`", "`bufferBlocks(usize)`"), B("Pool block count; 0 lets the server size it", "Число блоков пула; 0 — размер подбирает сервер"), "0"],
                [B("`buffer(blockSize, blocks)`", "`buffer(blockSize, blocks)`"), B("Shorthand for both pool knobs", "Краткая установка обоих параметров пула"), "4096, 0"],
                [B("`maxInput(usize)`", "`maxInput(usize)`"), B("Input cap per connection; 0 uses the server limit", "Лимит входа на соединение; 0 — лимит сервера"), "0"],
                [B("`maxOutput(usize)`", "`maxOutput(usize)`"), B("Output queue cap per connection; 0 uses the server limit", "Лимит очереди вывода на соединение; 0 — лимит сервера"), "0"],
                [B("`headerTimeoutMs(u64)`", "`headerTimeoutMs(u64)`"), B("Time allowed to finish reading a frame header", "Время на дочитывание заголовка кадра"), "0 off"],
                [B("`bodyTimeoutMs(u64)`", "`bodyTimeoutMs(u64)`"), B("Time allowed to finish reading a frame body", "Время на дочитывание тела кадра"), "0 off"],
                [B("`readTimeoutMs(u64)`", "`readTimeoutMs(u64)`"), B("Read inactivity timeout", "Таймаут неактивности чтения"), "0 off"],
                [B("`writeTimeoutMs(u64)`", "`writeTimeoutMs(u64)`"), B("Output drain timeout", "Таймаут выгрузки вывода"), "0 off"],
                [B("`processingTimeoutMs(u64)`", "`processingTimeoutMs(u64)`"), B("Processing phase timeout", "Таймаут фазы обработки"), "0 off"],
                [B("`idleTimeoutMs(u64)`", "`idleTimeoutMs(u64)`"), B("Keep-alive idle timeout", "Таймаут простоя keep-alive"), "0 off"],
                [B("`slowlorisTimeoutMs(u64)`", "`slowlorisTimeoutMs(u64)`"), B("Slow-drip request timeout", "Таймаут медленного запроса (slowloris)"), "0 off"],
                [B("`keepAlive(u32)`", "`keepAlive(u32)`"), B("Max requests per connection; 0 disables the cap", "Максимум запросов на соединение; 0 снимает лимит"), "0"],
                [B("`reusePort(bool)`", "`reusePort(bool)`"), B("SO_REUSEPORT per worker", "SO_REUSEPORT на воркер"), "true"],
                [B("`tcpNoDelay(bool)`", "`tcpNoDelay(bool)`"), B("TCP_NODELAY", "TCP_NODELAY"), "true"],
                [B("`frameCodec(bool, maxPayload = 0)`", "`frameCodec(bool, maxPayload = 0)`"), B("Enable framed protocol; optional payload cap", "Включить кадровый протокол; необязательный лимит payload"), "false, 1 MiB"],
                [B("`maxFramePayload(u32)`", "`maxFramePayload(u32)`"), B("Frame payload limit when codec is on", "Лимит payload кадра при включённом кодеке"), "1 MiB"],
                [B("`context(void*)`", "`context(void*)`"), B("User pointer carried in config", "Пользовательский указатель в конфиге"), "nullptr"],
                [B("`listenIpv4(ip, port)`", "`listenIpv4(ip, port)`"), B("Parse IPv4 literal and bind it", "Разобрать IPv4-литерал и привязать"), "—"],
                [B("`listenIpv6(ip, port)`", "`listenIpv6(ip, port)`"), B("Parse IPv6 literal and bind it", "Разобрать IPv6-литерал и привязать"), "—"],
                [B("`apply(const ServerConfig&)`", "`apply(const ServerConfig&)`"), B("Copy settings from another config", "Скопировать настройки из другого конфига"), "—"],
                [B("`reset()`", "`reset()`"), B("Restore `ServerConfig` defaults", "Вернуть значения `ServerConfig` по умолчанию"), "—"],
                [B("`valid()`", "`valid()`"), B("Validate current settings before starting", "Проверить настройки перед запуском"), "—"]
              ] },
              { t: "code", file: "server_lifecycle.cpp", lang: "cpp", code: SERVER_START_CODE },
              { t: "table", head: [B("Server method", "Метод сервера"), B("Lowercase alias / notes", "Алиас в нижнем регистре / заметки")], rows: [
                [B("`Start()` / `Stop()` / `Shutdown()`", "`Start()` / `Stop()` / `Shutdown()`"), B("`start()`, `stop()`, `shutdown()` return `ReactorError`; `shutdown` equals stop", "`start()`, `stop()`, `shutdown()` возвращают `ReactorError`; `shutdown` равен stop")],
                [B("`IsRunning()` / `Port()` / `WorkerCount()`", "`IsRunning()` / `Port()` / `WorkerCount()`"), B("`running()`, `port()`, `workerCount()`, `workers()`", "`running()`, `port()`, `workerCount()`, `workers()`")],
                [B("`Config()` / `Stats()`", "`Config()` / `Stats()`"), B("`config()` active snapshot, `stats()` aggregate `ServerStats`", "`config()` активный снимок, `stats()` суммарный `ServerStats`")],
                [B("`ActiveBackendName()` / `BackendUsingFallback()`", "`ActiveBackendName()` / `BackendUsingFallback()`"), B("`backendName()` (lowercase) and `BackendUsingFallback()` describe the chosen reactor backend", "`backendName()` (нижний регистр) и `BackendUsingFallback()` описывают выбранный бэкенд реактора")],
                [B("`WakeWorker(u32)` / `WakeAll()`", "`WakeWorker(u32)` / `WakeAll()`"), B("`wakeWorker(id)`, `wakeAll()` wake worker loops", "`wakeWorker(id)`, `wakeAll()` будят циклы воркеров")],
                [B("`makeServer<H>()` / `Server<H>`", "`makeServer<H>()` / `Server<H>`"), B("Factory helper and alias for `HighloadServer<H, BestReactorBackend>`", "Фабрика и псевдоним для `HighloadServer<H, BestReactorBackend>`")]
              ] }
            ]
          },
          {
            id: "backpressure",
            title: B("Backpressure, buffers, timeouts and stats", "Backpressure, буферы, таймауты и статистика"),
            kicker: B("Chapter 03", "Глава 03"),
            blocks: [
              { t: "p", text: B("Each worker owns a fixed-size buffer pool and each connection tracks bounded input and output queues. When output cannot grow, sends fail with `false` and the server records a backpressure hit instead of allocating without limit. Timeouts close stuck connections per phase and expose a `CloseReason`.",
                                         "Каждый воркер владеет пулом буферов фиксированного размера, а каждое соединение хранит ограниченные очереди входа и вывода. Когда вывод не может расти, отправка возвращает `false`, а сервер фиксирует попадание backpressure вместо безлимитного выделения памяти. Таймауты закрывают зависшие соединения по фазам и сообщают `CloseReason`.") },
              { t: "code", file: "metrics_handler.cpp", lang: "cpp", code: BACKPRESSURE_CODE },
              { t: "table", head: [B("Stat field", "Поле статистики"), B("Meaning", "Смысл")], rows: [
                [B("`Accepted` / `Closed`", "`Accepted` / `Closed`"), B("Connections accepted and closed", "Принятые и закрытые соединения")],
                [B("`Requests`", "`Requests`"), B("Completed requests on keep-alive connections", "Завершённые запросы на keep-alive соединениях")],
                [B("`BytesRead` / `BytesWritten`", "`BytesRead` / `BytesWritten`"), B("Total I/O bytes across workers", "Всего байт ввода-вывода по воркерам")],
                [B("`Dropped`", "`Dropped`"), B("Messages or connections dropped under pressure", "Сообщения или соединения, отброшенные под давлением")],
                [B("`Timeouts`", "`Timeouts`"), B("Connections closed by a phase timeout", "Соединения, закрытые по фазовому таймауту")],
                [B("`BackpressureHits`", "`BackpressureHits`"), B("Output queue refused a send", "Очередь вывода отклонила отправку")],
                [B("`PoolExhausted`", "`PoolExhausted`"), B("Buffer pool had no free blocks", "В пуле буферов не осталось свободных блоков")],
                [B("`Active` / `Workers`", "`Active` / `Workers`"), B("Current live connections and worker count", "Текущие живые соединения и число воркеров")]
              ] },
              { t: "note", kind: "tip", title: B("Sizing the pool", "Подбор размера пула"),
                text: B("Raise `bufferBlockSize` if your typical frames are larger than one block to avoid chaining; raise `bufferBlocks` when `PoolExhausted` climbs. Keep `maxOutput` finite: for slow clients it is better to close with `OutputBackpressure` than to let one connection consume all worker memory.",
                        "Увеличьте `bufferBlockSize`, если типичные кадры больше одного блока, чтобы избегать цепочек; увеличьте `bufferBlocks`, когда растёт `PoolExhausted`. Держите `maxOutput` конечным: для медленных клиентов лучше закрыть соединение с `OutputBackpressure`, чем позволить одному соединению съесть всю память воркера.") },
              { t: "note", kind: "info", title: B("Measured context", "Измеренный контекст"),
                text: B("Recorded highload runs on one noisy host reached 734521 RPS for C10K with 8 workers on epoll and 726902 RPS on io_uring (previous run 755243 and 747718 RPS). The benchmark is same-process loopback with client traffic in the same process, so treat numbers as indicative, not a hardware limit.",
                        "Записанные прогоны highload на одном шумном хосте достигали 734521 RPS для C10K с 8 воркерами на epoll и 726902 RPS на io_uring (прошлый прогон 755243 и 747718 RPS). Бенчмарк использует same-process loopback с клиентским трафиком в том же процессе, поэтому числа — ориентир, а не предел железа.") }
            ]
          },
          {
            id: "packets",
            title: B("PacketBuilder and the frame codec", "PacketBuilder и кадровый кодек"),
            kicker: B("Chapter 04", "Глава 04"),
            blocks: [
              { t: "p", text: B("`PacketBuilder` (header `core/packet.hpp`) builds an outgoing payload and wraps it into a frame. It is move-only and uses sticky errors: after an overflow or invalid argument every further write is ignored and `ok()` stays `false` with `error()` naming the cause. `send(conn)` encodes one frame through `conn.sendFrame(type, flags, payload)`.",
                                         "`PacketBuilder` (заголовок `core/packet.hpp`) собирает исходящий payload и упаковывает его в кадр. Объект move-only и использует «липкие» ошибки: после переполнения или неверного аргумента дальнейшие записи игнорируются, `ok()` остаётся `false`, а `error()` называет причину. `send(conn)` кодирует один кадр через `conn.sendFrame(type, flags, payload)`.") },
              { t: "code", file: "packet_builder.cpp", lang: "cpp", code: PACKET_CODE },
              { t: "table", head: [B("Group", "Группа"), B("Methods", "Методы"), B("Notes", "Заметки")], rows: [
                [B("Frame header", "Заголовок кадра"), B("`type(u16)`, `flags(u8)`, `maxPayload(u32)`, `endian(Endian)`", "`type(u16)`, `flags(u8)`, `maxPayload(u32)`, `endian(Endian)`"), B("Default endian is big; default max payload is 1 MiB", "По умолчанию big-endian и лимит payload 1 MiB")],
                [B("State", "Состояние"), B("`clear()`, `reset(type, flags)`, `reserve(n)`", "`clear()`, `reset(type, flags)`, `reserve(n)`"), B("`clear` keeps header and endian; `reset` restores defaults", "`clear` сохраняет заголовок и порядок байт; `reset` возвращает значения по умолчанию")],
                [B("Raw payload", "Сырой payload"), B("`payload(ByteSpan)`, `bytes(ptr, len)`, `cstr(str)`, `text(str)`", "`payload(ByteSpan)`, `bytes(ptr, len)`, `cstr(str)`, `text(str)`"), B("`text` appends bytes without terminator", "`text` дописывает байты без нулевого терминатора")],
                [B("Typed values", "Типизированные значения"), B("`u8`, `u16`, `u32`, `u64`, `i16`, `i32`, `i64`, `varU64`, `lengthPrefixed(span, maxLen)`, `add<T>(value)`", "`u8`, `u16`, `u32`, `u64`, `i16`, `i32`, `i64`, `varU64`, `lengthPrefixed(span, maxLen)`, `add<T>(value)`"), B("`add<T>` accepts integral types and dispatches by width", "`add<T>` принимает целые типы и выбирает метод по ширине")],
                [B("Inspection", "Просмотр"), B("`data()`, `size()`, `empty()`, `encodedSize()`, `ok()`, `error()`", "`data()`, `size()`, `empty()`, `encodedSize()`, `ok()`, `error()`"), B("`encodedSize` is 0 when `ok()` is false", "`encodedSize` равен 0, когда `ok()` ложно")],
                [B("Output", "Вывод"), B("`encode(MutableByteSpan, usize*)`, `send(Connection&)`, `sendRaw(Connection&)`", "`encode(MutableByteSpan, usize*)`, `send(Connection&)`, `sendRaw(Connection&)`"), B("`send` adds framing; `sendRaw` writes payload bytes as-is", "`send` добавляет кадрирование; `sendRaw` пишет payload как есть")]
              ] },
              { t: "note", kind: "warn", title: B("Sticky overflow errors", "Липкие ошибки переполнения"),
                text: B("Exceeding `maxPayload` sets `error()` to `NetError::MessageTooLarge` and `ok()` to `false`; a null pointer yields `InvalidArgument`. Always test `p.ok()` (and `encodedSize() != 0`) before sending or encoding. `PacketBuilder` rejects copy; return it by move or build it in place.",
                        "Превышение `maxPayload` ставит `error()` в `NetError::MessageTooLarge`, а `ok()` в `false`; нулевой указатель даёт `InvalidArgument`. Всегда проверяйте `p.ok()` (и `encodedSize() != 0`) перед отправкой или кодированием. `PacketBuilder` запрещает копирование; возвращайте его перемещением или собирайте на месте.") },
              { t: "note", kind: "tip", title: B("Connection helpers", "Помощники Connection"),
                text: B("`Connection` exposes `send`, `sendFrame`, `close`, `closeAfterWrite`, `closeNow`, `id`, `open`/`isOpen` and `workerId`; uppercase variants remain for compatibility. `closeAfterWrite` lets queued output drain before closing the socket, while `closeNow` drops pending output.",
                        "`Connection` предоставляет `send`, `sendFrame`, `close`, `closeAfterWrite`, `closeNow`, `id`, `open`/`isOpen` и `workerId`; варианты с заглавной буквы сохранены для совместимости. `closeAfterWrite` даёт очереди вывода дозаписаться перед закрытием сокета, а `closeNow` сбрасывает ожидающий вывод.") }
            ]
          },
          {
            id: "random-advanced",
            title: B("Random: determinism and thread independence", "Random: детерминизм и независимость потоков"),
            kicker: B("Chapter 05", "Глава 05"),
            blocks: [
              { t: "p", text: B("Two generators created with the same explicit seed produce identical sequences. Two default-constructed generators on different threads own separate thread-local state, so they advance independently without locking. `gen` uses unbiased rejection sampling so inclusive bounds have no modulo skew; `real` maps to half-open bounds.",
                                         "Два генератора с одинаковым явным seed дают одинаковые последовательности. Два генератора по умолчанию в разных потоках владеют раздельным потоковым состоянием и не требуют блокировок. `gen` использует несмещённый rejection sampling, поэтому включающие границы не дают перекоса от модуля; `real` отображает полуоткрытый интервал.") },
              { t: "code", file: "random_determinism.cpp", lang: "cpp", code: RANDOM_INTERMEDIATE_CODE },
              { t: "table", head: [B("Task", "Задача"), B("Recommended call", "Рекомендуемый вызов")], rows: [
                [B("Game dice, simulations", "Кубики, симуляции"), B("`ftl::random<int>`, optional fixed seed for reproducibility", "`ftl::random<int>`, при необходимости фиксированный seed для воспроизводимости")],
                [B("Per-thread stream, no locking", "Потоковый генератор без блокировок"), B("Default-constructed `ftl::random<T>` inside each thread", "`ftl::random<T>` по умолчанию внутри каждого потока")],
                [B("Session tokens, nonces, passwords", "Токены сессий, nonce, пароли"), B("`token(n)` hex from OS CSPRNG, `tokenString(n)` alphanumeric CSPRNG", "`token(n)` hex из CSPRNG ОС, `tokenString(n)` буквенно-цифровой CSPRNG")],
                [B("Advanced explicit control", "Продвинутый явный контроль"), B("`ftl::rng::Random`, `ftl::rng::ThreadRandom`, token helpers", "`ftl::rng::Random`, `ftl::rng::ThreadRandom`, помощники токенов")]
              ] },
              { t: "note", kind: "warn", title: B("Crypto caveat", "Криптографическая оговорка"),
                text: B("Seeded `ftl::random` is for simulations and tests, not for keys or secrets. `token()` draws from the OS CSPRNG, but FTL crypto as a whole is experimental and unaudited; do not build production TLS on it.",
                        "`ftl::random` с seed — для симуляций и тестов, не для ключей и секретов. `token()` берёт данные из CSPRNG ОС, но криптография FTL в целом экспериментальна и без аудита; не стройте на ней продуктивный TLS.") }
            ]
          },
          {
            id: "concurrency-advanced",
            title: B("ThreadPool flow control, parallelFor and Channel", "Управление потоком ThreadPool, parallelFor и Channel"),
            kicker: B("Chapter 06", "Глава 06"),
            blocks: [
              { t: "p", text: B("`ThreadPool` owns its workers and a bounded task queue, so submitting work is explicit about backpressure. `parallelFor` splits the index range into chunks and calls your function for every index; `parallelReduce` maps each index to a partial value and combines chunks in deterministic order. Free functions `ftl::mt::parallelFor` and `ftl::mt::parallelReduce` run on the shared default pool.",
                                         "`ThreadPool` владеет воркерами и ограниченной очередью задач, поэтому отправка работы явно учитывает backpressure. `parallelFor` делит диапазон индексов на чанки и вызывает вашу функцию для каждого индекса; `parallelReduce` отображает индекс в частичное значение и объединяет чанки в детерминированном порядке. Свободные функции `ftl::mt::parallelFor` и `ftl::mt::parallelReduce` работают на общем пуле по умолчанию.") },
              { t: "code", file: "pool_channel.cpp", lang: "cpp", code: POOL_INTERMEDIATE_CODE },
              { t: "table", head: [B("ThreadPool settings", "Настройки ThreadPool"), B("Meaning", "Смысл")], rows: [
                [B("`set.workers(u32)` / `threads(u32)`", "`set.workers(u32)` / `threads(u32)`"), B("Worker count", "Число воркеров")],
                [B("`set.queueCapacity(u32)` / `queue(u32)`", "`set.queueCapacity(u32)` / `queue(u32)`"), B("Bounded pending-task capacity", "Ёмкость очереди ожидающих задач")],
                [B("`set.autoStart(bool)`", "`set.autoStart(bool)`"), B("Start workers when work arrives or on first submit", "Запускать воркеры при поступлении работы или первом submit")]
              ] },
              { t: "table", head: [B("ThreadPool method", "Метод ThreadPool"), B("Meaning", "Смысл")], rows: [
                [B("`start()`, `stop()`, `running()`", "`start()`, `stop()`, `running()`"), B("Lifecycle control; `stop` joins workers", "Управление жизненным циклом; `stop` дожидается воркеров")],
                [B("`submit(fn)`, `post(fn)`", "`submit(fn)`, `post(fn)`"), B("Queue one callable; returns false if the queue is full", "Поставить callable в очередь; false при полной очереди")],
                [B("`waitIdle()`, `waitIdleFor(timeoutNs)`", "`waitIdle()`, `waitIdleFor(timeoutNs)`"), B("Wait until queue and running tasks finish; timeout is in nanoseconds", "Ждать завершения очереди и активных задач; таймаут в наносекундах")],
                [B("`parallelFor(count, fn, chunkSize = 0)`", "`parallelFor(count, fn, chunkSize = 0)`"), B("Parallel index loop with optional fixed chunk size", "Параллельный цикл по индексам с необязательным размером чанка")],
                [B("`parallelReduce(count, initial, mapFn, combineFn, chunkSize = 0)`", "`parallelReduce(count, initial, mapFn, combineFn, chunkSize = 0)`"), B("Deterministic reduction; combineFn must be associative", "Детерминированная редукция; combineFn должна быть ассоциативной")],
                [B("`stats()`, `workers()`, `queued()`", "`stats()`, `workers()`, `queued()`"), B("Pool snapshot counters", "Счётчики состояния пула")]
              ] },
              { t: "table", head: [B("Primitive", "Примитив"), B("Methods", "Методы")], rows: [
                [B("`ftl::mt::Counter`", "`ftl::mt::Counter`"), B("`add`, `sub`, `inc`, `dec`, `get`, `set`, `reset`", "`add`, `sub`, `inc`, `dec`, `get`, `set`, `reset`")],
                [B("`ftl::mt::Flag`", "`ftl::mt::Flag`"), B("`set`, `clear`, `test`, `toggle`, `wait`", "`set`, `clear`, `test`, `toggle`, `wait`")],
                [B("`ftl::mt::Channel<T>`", "`ftl::mt::Channel<T>`"), B("`send`, `trySend`, `receive`, `tryReceive`, `open`, `close`, `closed`, `size`, `capacity`, `empty`, `full`", "`send`, `trySend`, `receive`, `tryReceive`, `open`, `close`, `closed`, `size`, `capacity`, `empty`, `full`")],
                [B("`ftl::mt::Atomic<T>`", "`ftl::mt::Atomic<T>`"), B("`load`, `store`, `exchange`, `compareExchange` with explicit memory orders", "`load`, `store`, `exchange`, `compareExchange` с явными порядками памяти")],
                [B("Existing sync tools", "Существующие примитивы"), B("`Thread`, `Mutex`, `ConditionVariable`, `Latch`, `Barrier`, `Semaphore`", "`Thread`, `Mutex`, `ConditionVariable`, `Latch`, `Barrier`, `Semaphore`")]
              ] },
              { t: "note", kind: "warn", title: B("Deadlocks and memory orders", "Взаимоблокировки и порядки памяти"),
                text: B("Never waitIdle or block on a channel from inside a pool task: the worker you need may be the one blocked. Use acquire/release for published data (`store(Release)` paired with `load(Acquire)`), and reserve `SeqCst` for cases where a single total order is required. Share data only through atomics, channels or locks.",
                        "Никогда не вызывайте waitIdle и не блокируйтесь на канале из задачи пула: нужный воркер может оказаться заблокированным. Используйте acquire/release для опубликованных данных (`store(Release)` в паре с `load(Acquire)`), а `SeqCst` оставляйте для случаев, где нужен единый общий порядок. Делитесь данными только через атомики, каналы или блокировки.") }
            ]
          },
          {
            id: "verify",
            title: B("Core vs SF, benchmarks and verification", "Core vs SF, бенчмарки и проверка"),
            kicker: B("Chapter 07", "Глава 07"),
            blocks: [
              { t: "p", text: B("Choose core (`ftl.hpp` + `ftl_core`) for release builds: no SF checks, contracts or logs. Choose SF (`ftl_sf.hpp` + `ftl`) for prototypes and debugging: Debug fails fast with `ftl::Trap()` and the layer advisor, Release soft-contains errors and keeps the process alive. Strict profile `-DFTL_SAFETY_COMPILE=ON` forces HARD and runs nested ASan+UBSan+LSan and TSan passes.",
                                         "Выбирайте core (`ftl.hpp` + `ftl_core`) для релиза: без проверок SF, контрактов и логов. Выбирайте SF (`ftl_sf.hpp` + `ftl`) для прототипов и отладки: Debug падает сразу через `ftl::Trap()` и советчик слоёв, Release мягко удерживает ошибки и сохраняет процесс живым. Строгий профиль `-DFTL_SAFETY_COMPILE=ON` включает HARD и запускает вложенные проходы ASan+UBSan+LSan и TSan.") },
              { t: "code", file: "shell", lang: "shell", code: VERIFY_CODE },
              { t: "table", head: [B("Measured item", "Измеренная величина"), B("Result", "Результат"), B("Caveat", "Оговорка")], rows: [
                [B("AES-NI/PCLMUL AES-CTR", "AES-NI/PCLMUL AES-CTR"), B("~14 GB/s", "~14 ГБ/с"), B("One noisy host, best-of-N", "Один шумный хост, best-of-N")],
                [B("AES-GCM", "AES-GCM"), B("~4.5 GB/s", "~4.5 ГБ/с"), B("Experimental crypto, software GHASH in older recorded runs", "Экспериментальная криптография, в старых записях программный GHASH")],
                [B("SHA-256 with SHA-NI", "SHA-256 с SHA-NI"), B("~2.3 GB/s", "~2.3 ГБ/с"), B("Indicative, re-measure locally", "Ориентир, перемеряйте локально")],
                [B("ChaCha20", "ChaCha20"), B("~3.6 GB/s", "~3.6 ГБ/с"), B("Indicative, re-measure locally", "Ориентир, перемеряйте локально")],
                [B("Poly1305", "Poly1305"), B("~7.6 GB/s", "~7.6 ГБ/с"), B("Indicative, re-measure locally", "Ориентир, перемеряйте локально")],
                [B("BLAKE3 AVX2", "BLAKE3 AVX2"), B("~3.5 GB/s", "~3.5 ГБ/с"), B("Indicative, re-measure locally", "Ориентир, перемеряйте локально")],
                [B("Argon2 AVX2", "Argon2 AVX2"), B("~2.3x vs scalar", "~2.3× против скаляра"), B("Indicative, one noisy host", "Ориентир, один шумный хост")],
                [B("Sort radix fast path (1k / 10k / 100k)", "Radix-путь сортировки (1k / 10k / 100k)"), B("1.35x / 3.6x / 3.6x vs std::sort", "1.35× / 3.6× / 3.6× против std::sort"), B("Measured on a noisy host", "Измерено на шумном хосте")]
              ] },
              { t: "note", kind: "warn", title: B("Crypto and platform limits", "Ограничения криптографии и платформы"),
                text: B("Crypto is experimental and unaudited (172304 vector checks, no independent audit). Linux x86-64 usermode is the only fully verified target. Always reproduce benchmarks on your own hardware before relying on any number.",
                        "Криптография экспериментальна и без аудита (172304 векторные проверки, независимого аудита нет). Полностью проверенная цель — только Linux x86-64 usermode. Всегда воспроизводите бенчмарки на своём железе, прежде чем опираться на числа.") },
              { t: "links", items: [
                { href: "#advanced", text: B("Continue: Advanced internals", "Дальше: Advanced internals") },
                { href: "docs.html#net.core_highload", text: B("Highload server reference", "Справочник highload-сервера") },
                { href: "benchmarks.html", text: B("All benchmark tables", "Все таблицы бенчмарков") }
              ] }
            ]
          }
        ]
      },
      {
        id: "advanced",
        num: "03",
        label: B("Advanced", "Продвинутый"),
        title: B("How FTL works inside", "Как FTL устроен внутри"),
        lead: B("Internals of the reactor, frame wire format, buffer and queue machinery, thread-pool synchronization, xoshiro256** sampling, SIMD dispatch tables and memory/radix fast paths, with links to the API reference and source files.",
                "Внутренности реактора, проводной формат кадра, буферы и очереди, синхронизация пула потоков, сэмплирование xoshiro256**, таблицы SIMD-диспетчера и быстрые пути памяти и radix-сортировки, со ссылками на справочник API и исходники."),
        meta: [
          B("Internals + source map", "Внутренности и карта исходников"),
          B("6 chapters · ~40 min", "6 глав · ~40 мин"),
          B("Linux x86-64 x86 SIMD", "Linux x86-64 и x86 SIMD")
        ],
        chapters: [
          {
            id: "reactor",
            title: B("Reactor backends and per-worker model", "Бэкенды реактора и модель воркеров"),
            kicker: B("Chapter 01", "Глава 01"),
            blocks: [
              { t: "p", text: B("`ftl::net::Reactor<Backend>` uses zero-cost static dispatch: the backend type is a template parameter, so event loops compile to direct calls without vtables or per-event heap allocation. Event buffers belong to the caller. `DetectBestBackend()` probes native io_uring and falls back when unavailable; `BestReactorBackend` selects the compile-time default for the platform.",
                                         "`ftl::net::Reactor<Backend>` использует zero-cost статическую диспетчеризацию: тип бэкенда — параметр шаблона, поэтому цикл событий компилируется в прямые вызовы без vtable и выделений памяти на событие. Буферы событий принадлежат вызывающему. `DetectBestBackend()` пробует нативный io_uring и откатывается при недоступности; `BestReactorBackend` выбирает умолчание платформы на этапе компиляции.") },
              { t: "table", head: [B("Backend", "Бэкенд"), B("Platform", "Платформа"), B("Notes", "Заметки")], rows: [
                [B("`IoUringBackend`", "`IoUringBackend`"), B("Linux x86-64 raw syscalls", "Linux x86-64, сырые syscall"), B("Native io_uring; falls back to epoll when setup fails", "Нативный io_uring; откатывается на epoll при сбое инициализации")],
                [B("`EpollBackend`", "`EpollBackend`"), B("Linux", "Linux"), B("Level/edge readiness set with eventfd wake; fallback path wraps poll", "Набор готовности с пробуждением через eventfd; фолбэк-путь оборачивает poll")],
                [B("`KqueueBackend`", "`KqueueBackend`"), B("BSD/macOS (guarded)", "BSD/macOS (guarded)"), B("Written but not verified by host CI", "Написан, но не проверен CI хоста")],
                [B("`PollBackend<Cap>`", "`PollBackend<Cap>`"), B("Portable", "Переносимый"), B("Fallback bounded by table capacity; practical cap 1024 fds", "Фолбэк ограничен ёмкостью таблицы; практический предел 1024 fd")],
                [B("`SelectBackend`", "`SelectBackend`"), B("Portable", "Переносимый"), B("Bounded by FD_SETSIZE (1024)", "Ограничен FD_SETSIZE (1024)")]
              ] },
              { t: "p", text: B("`HighloadServer<Handler, Backend>` starts one worker thread per worker slot. Each worker creates its own reactor and, with `reusePort(true)`, its own listening socket bound with `SO_REUSEPORT`, so the kernel distributes incoming connections across workers. An `eventfd` wake handle lets other threads nudge a worker loop (`server.wakeWorker(id)`, `worker.Wake()`). Timers live in a per-worker heap keyed by monotonic milliseconds; connection slots and buffer pools are preallocated inside the worker storage.",
                                         "`HighloadServer<Handler, Backend>` запускает по одному потоку на слот воркера. Каждый воркер создаёт свой реактор и при `reusePort(true)` свой слушающий сокет с `SO_REUSEPORT`, поэтому ядро распределяет входящие соединения между воркерами. Дескриптор пробуждения `eventfd` позволяет другим потокам будить цикл воркера (`server.wakeWorker(id)`, `worker.Wake()`). Таймеры живут в куче воркера с ключом по монотонным миллисекундам; слоты соединений и пулы буферов выделены заранее в хранилище воркера.") },
              { t: "code", file: "reactor_info.cpp", lang: "cpp", code: REACTOR_CODE },
              { t: "note", kind: "warn", title: B("Verified scope", "Проверенная область"),
                text: B("Linux epoll, native io_uring, poll and select paths are exercised on the verification host. kqueue and Windows backends are unverified; the io_uring to epoll fallback branch was not exercised in the recorded benchmark run. Numbers such as C10K 8 workers epoll 734521 RPS and io_uring 726902 RPS come from same-process loopback on one noisy host.",
                        "Пути Linux epoll, нативного io_uring, poll и select проверяются на хосте верификации. Бэкенды kqueue и Windows не проверены; ветка фолбэка io_uring на epoll не исполнялась в записанном прогоне бенчмарка. Числа вроде C10K 8 воркеров epoll 734521 RPS и io_uring 726902 RPS получены на same-process loopback на одном шумном хосте.") }
            ]
          },
          {
            id: "wire",
            title: B("Frame wire layout and CRC32", "Проводной формат кадра и CRC32"),
            kicker: B("Chapter 02", "Глава 02"),
            blocks: [
              { t: "p", text: B("With frame codec enabled, every message is a 16-byte big-endian header followed by the payload. Magic is `0x53465241` (`SFRA`), version is 1. The CRC32 checksum covers the first 12 header bytes (magic, version, flags, type, length) and then the payload, and is stored in bytes 12..15. `EncodeFrame` and `TryDecodeFrame` implement the format without allocating.",
                                         "При включённом кадровом кодеке каждое сообщение — 16-байтный заголовок big-endian и payload. Magic равен `0x53465241` (`SFRA`), версия — 1. Контрольная сумма CRC32 покрывает первые 12 байт заголовка (magic, версия, flags, type, длина), а затем payload, и хранится в байтах 12..15. `EncodeFrame` и `TryDecodeFrame` реализуют формат без выделений памяти.") },
              { t: "table", head: [B("Offset", "Смещение"), B("Size", "Размер"), B("Field", "Поле"), B("Encoding", "Кодирование")], rows: [
                [B("0", "0"), B("4", "4"), B("Magic", "Magic"), B("u32 big-endian `0x53465241`", "u32 big-endian `0x53465241`")],
                [B("4", "4"), B("1", "1"), B("Version", "Версия"), B("u8, currently 1", "u8, сейчас 1")],
                [B("5", "5"), B("1", "1"), B("Flags", "Флаги"), B("u8 application flags", "u8 флаги приложения")],
                [B("6", "6"), B("2", "2"), B("Type", "Тип"), B("u16 big-endian message type", "u16 big-endian тип сообщения")],
                [B("8", "8"), B("4", "4"), B("Length", "Длина"), B("u32 big-endian payload length", "u32 big-endian длина payload")],
                [B("12", "12"), B("4", "4"), B("Checksum", "Контрольная сумма"), B("CRC32 of header bytes 0..11 followed by payload", "CRC32 первых 12 байт заголовка, затем payload")],
                [B("16", "16"), B("Length", "Длина"), B("Payload", "Payload"), B("Raw payload bytes", "Сырые байты payload")]
              ] },
              { t: "code", file: "wire.cpp", lang: "cpp", code: WIRE_CODE },
              { t: "p", text: B("Decoding reports precise errors: `NeedMoreData` when fewer than 16 header bytes or the full payload is not buffered yet, `BadMagic`, `BadVersion`, `MessageTooLarge` when the declared length exceeds the configured cap, and `ChecksumMismatch` when CRC32 validation fails. `FrameDecoder` keeps per-connection state so partial headers and bodies can span multiple reads without blocking.",
                                         "Декодирование сообщает точные ошибки: `NeedMoreData`, когда буферизовано меньше 16 байт заголовка или не весь payload, `BadMagic`, `BadVersion`, `MessageTooLarge` при превышении объявленной длины лимита и `ChecksumMismatch` при сбое CRC32. `FrameDecoder` хранит состояние соединения, поэтому частичные заголовки и тела переносятся через несколько чтений без блокировки.") },
              { t: "note", kind: "tip", title: B("Using the codec offline", "Использование кодека отдельно"),
                text: B("`EncodeFrame` and `TryDecodeFrame` are usable without a server, for files or tests. The checksum is an integrity check against corruption, not authentication; for encrypted transport the experimental `ftl::nw` layer adds ChaCha20-Poly1305 with HKDF subkeys and a 64-bit replay window. It is not TLS.",
                        "`EncodeFrame` и `TryDecodeFrame` можно использовать без сервера, для файлов или тестов. Контрольная сумма проверяет целостность от порчи, а не аутентифицирует; для шифрованного транспорта экспериментальный слой `ftl::nw` добавляет ChaCha20-Poly1305 с подключами HKDF и 64-битным окном replay. Это не TLS.") }
            ]
          },
          {
            id: "queues",
            title: B("Backpressure and queue mechanics", "Механика backpressure и очередей"),
            kicker: B("Chapter 03", "Глава 03"),
            blocks: [
              { t: "p", text: B("The worker buffer pool is an intrusive free list of fixed-size blocks (`BufferBlock` with data, capacity, offset, length and next pointer). Input and output queues are singly-linked lists of these blocks, so a connection that fills a block simply links another until its cap is reached. When the cap is hit, the send path refuses the write, increments `BackpressureHits`, and lets the handler decide whether to drop data or close the connection.",
                                         "Пул буферов воркера — интрузивный список свободных блоков фиксированного размера (`BufferBlock` с данными, ёмкостью, смещением, длиной и указателем на следующий). Очереди входа и вывода — связные списки этих блоков, поэтому соединение, заполнившее блок, просто добавляет следующий до достижения лимита. При достижении лимита путь отправки отклоняет запись, увеличивает `BackpressureHits` и позволяет обработчику решить, отбросить данные или закрыть соединение.") },
              { t: "list", items: [
                B("Per-connection phase state: Header, Body, Processing, Idle, Read. Phase timestamps feed header, body, read, processing, idle and slowloris timeouts.",
                  "Фазовое состояние соединения: Header, Body, Processing, Idle, Read. Метки времени фаз питают таймауты header, body, read, processing, idle и slowloris."),
                B("`AcquireOutput(n)` reserves a contiguous writable span and `CommitOutput(used)` publishes it without an intermediate copy; `Send` and `SendFrame` are the convenient shared-buffer paths.",
                  "`AcquireOutput(n)` резервирует непрерывный записываемый диапазон, а `CommitOutput(used)` публикует его без промежуточного копирования; `Send` и `SendFrame` — удобные пути через общий буфер."),
                B("Zero-copy input: `OnData` and `OnFrame` receive spans over the worker's input blocks for the duration of the callback; copy only what must outlive the callback.",
                  "Нулевое копирование входа: `OnData` и `OnFrame` получают span поверх входных блоков воркера на время колбэка; копируйте только то, что должно пережить колбэк."),
                B("When `PoolExhausted` rises, blocks are all in use by active input/output queues; tune `bufferBlockSize` and `bufferBlocks` or lower per-connection caps.",
                  "Когда растёт `PoolExhausted`, все блоки заняты активными очередями входа/вывода; настройте `bufferBlockSize` и `bufferBlocks` или снизьте лимиты на соединение."),
                B("Timers are per-worker entries keyed by deadline in milliseconds from a monotonic clock; timeout closes carry a specific `CloseReason` such as HeaderTimeout or IdleTimeout to `OnClose`.",
                  "Таймеры — записи воркера с дедлайном в миллисекундах монотонных часов; закрытие по таймауту передаёт в `OnClose` конкретный `CloseReason`, например HeaderTimeout или IdleTimeout.")
              ] },
              { t: "note", kind: "why", title: B("Why fixed blocks", "Почему фиксированные блоки"),
                text: B("Fixed-size blocks cap fragmentation, make pool exhaustion observable and keep hot paths allocation-free during steady state. The cost is tail waste per block and occasional chaining for large frames; block sizing is the tuning knob.",
                        "Блоки фиксированного размера ограничивают фрагментацию, делают исчерпание пула наблюдаемым и убирают выделения на горячем пути в установившемся режиме. Цена — хвостовые потери в блоке и редкие цепочки для крупных кадров; размер блока — основной рычаг настройки.") }
            ]
          },
          {
            id: "pool-internals",
            title: B("ThreadPool internals: queues, workers, memory orders", "Внутренности ThreadPool: очереди, воркеры, порядки памяти"),
            kicker: B("Chapter 04", "Глава 04"),
            blocks: [
              { t: "p", text: B("`ThreadPool` keeps a bounded ring of task slots protected by a mutex and three condition variables (`NotEmpty`, `NotFull`, `Idle`): workers wait for work or shutdown, submitters wait when the queue is full, and waiters block until queued and active counts drain. Each worker pops one task, marks it active, executes it and updates counters under the lock before signalling. Parallel loops submit chunk tasks instead of one task per element, which keeps contention on the shared queue low; completion of a parallel loop uses an atomic counter with a futex wait.",
                                         "`ThreadPool` хранит ограниченное кольцо слотов задач под мьютексом и тремя условными переменными (`NotEmpty`, `NotFull`, `Idle`): воркеры ждут работу или остановку, отправители ждут при полной очереди, а ожидающие блокируются до опустошения очереди и активных задач. Каждый воркер забирает задачу, помечает её активной, исполняет и обновляет счётчики под локом, затем сигналит. Параллельные циклы ставят задачи-чанки вместо задачи на элемент, что снижает конкуренцию за общую очередь; завершение параллельного цикла ждёт атомарный счётчик через futex.") },
              { t: "p", text: B("`parallelFor` computes chunk boundaries from `count`, `chunkSize` and worker count, enqueues chunks, and lets workers steal remaining indexes or take chunks from the queue. `parallelReduce` maps each chunk into a partial result and merges them in deterministic index order, so a fixed associative `combineFn` produces the same result regardless of worker scheduling. `Counter`, `Flag` and `Channel` sit on `Atomic<T>`: state transitions use release/acquire pairs, and `wait()` on a flag or channel pairs its condition-variable wait with the atomic predicate in a loop.",
                                         "`parallelFor` вычисляет границы чанков по `count`, `chunkSize` и числу воркеров, ставит чанки в очередь и позволяет воркерам разбирать оставшиеся индексы. `parallelReduce` отображает каждый чанк в частичный результат и сливает их в детерминированном порядке индексов, поэтому фиксированная ассоциативная `combineFn` даёт одинаковый результат независимо от планирования. `Counter`, `Flag` и `Channel` опираются на `Atomic<T>`: переходы состояния используют пары release/acquire, а `wait()` у флага или канала сочетает ожидание на условной переменной с атомарным предикатом в цикле.") },
              { t: "code", file: "pool_internal_api.cpp", lang: "cpp", code: POOL_INTERNALS_CODE },
              { t: "table", head: [B("Primitive", "Примитив"), B("Synchronization model", "Модель синхронизации")], rows: [
                [B("`ThreadPool` queue", "`ThreadPool` очередь"), B("Mutex + NotEmpty/NotFull/Idle condition variables; bounded capacity checked before enqueue; atomic completion with futex wait", "Мьютекс + условные переменные NotEmpty/NotFull/Idle; ёмкость проверяется до постановки; атомарное завершение с futex-ожиданием")],
                [B("`Counter`", "`Counter`"), B("Atomic fetch-add/fetch-sub with AcqRel; `get()` loads with Acquire; `set()` stores with Release", "Атомарные fetch-add/fetch-sub с AcqRel; `get()` читает с Acquire; `set()` пишет с Release")],
                [B("`Flag`", "`Flag`"), B("Atomic exchange/CAS with AcqRel plus futex wake; `test` loads Acquire; `wait` spins briefly then waits on the futex address", "Атомарный exchange/CAS с AcqRel и futex-пробуждением; `test` читает с Acquire; `wait` коротко крутится, затем ждёт на адресе futex")],
                [B("`Channel<T>`", "`Channel<T>`"), B("Ring buffer with mutex and not-empty/not-full condition variables; `trySend`/`tryReceive` never block", "Кольцевой буфер с мьютексом и условными переменными not-empty/not-full; `trySend`/`tryReceive` не блокируются")],
                [B("`Latch`, `Barrier`, `Semaphore`", "`Latch`, `Barrier`, `Semaphore`"), B("Atomic counters with condition-variable waiters for reusable thread coordination", "Атомарные счётчики с ожиданием на условной переменной для многоразовой координации потоков")]
              ] },
              { t: "note", kind: "warn", title: B("Lifetime and stop order", "Время жизни и порядок остановки"),
                text: B("Destroying a pool stops it, but capture only data that outlives the tasks you submitted. Call `waitIdle()` or `stop()` before local variables captured by reference go out of scope. `waitIdle()` from a worker deadlocks; `stop()` joins all worker threads after draining queued work.",
                        "Уничтожение пула останавливает его, но захватывайте только данные, переживающие отправленные задачи. Вызывайте `waitIdle()` или `stop()` до выхода из области локальных переменных, захваченных по ссылке. `waitIdle()` из воркера даёт взаимоблокировку; `stop()` дожидается всех рабочих потоков после слива очереди.") }
            ]
          },
          {
            id: "random-internals",
            title: B("Random internals: xoshiro256**, SplitMix64, rejection", "Внутренности random: xoshiro256**, SplitMix64, rejection"),
            kicker: B("Chapter 05", "Глава 05"),
            blocks: [
              { t: "p", text: B("The engine is xoshiro256** with a 256-bit state. Construction expands the seed and stream through SplitMix64 into four non-zero state words, so seeds that differ by one produce unrelated streams. Output words pass through the starstar scrambler for good bit mixing; the standard jump constants are provided for stream splitting in the low-level `ftl::rng::Random`.",
                                         "Движок — xoshiro256** с 256-битным состоянием. Конструктор разворачивает seed и stream через SplitMix64 в четыре ненулевых слова состояния, поэтому соседние seed дают несвязанные потоки. Выходные слова проходят через перемешивание scrambler starstar; стандартные константы jump доступны в низкоуровневом `ftl::rng::Random` для разделения потоков.") },
              { t: "p", text: B("Integer ranges use unbiased rejection sampling: for a range of `count` values, the threshold is `(-count) % count` in unsigned arithmetic; values below the threshold are rejected, and the rest are mapped with `low + value % count`. The low-level `RangeU32`/`RangeU64` short-circuit the full-width span to a raw output word instead of dividing, and `low >= high` returns `low`. `ftl::random<T>::gen` widens the span into the 64-bit range path. Floating ranges build a uniform double in `[0, 1)` from 53 high bits of a 64-bit word and scale it into `[low, high)` with clamping near rounding edges.",
                                         "Целочисленные диапазоны используют несмещённый rejection sampling: для диапазона из `count` значений порог равен `(-count) % count` в беззнаковой арифметике; значения ниже порога отбрасываются, остальные отображаются как `low + value % count`. Низкоуровневые `RangeU32`/`RangeU64` при полной ширине диапазона возвращают сырое слово вместо деления, а `low >= high` возвращает `low`. `ftl::random<T>::gen` расширяет диапазон в 64-битный путь. Вещественные диапазоны строят равномерный double в `[0, 1)` из 53 старших бит 64-битного слова и масштабируют в `[low, high)` с ограничением у краёв округления.") },
              { t: "code", file: "random_internals.cpp", lang: "cpp", code: RANDOM_INTERNALS_CODE },
              { t: "list", items: [
                B("Seeded generators are deterministic and fast; default-constructed generators derive independent thread-local streams so parallel threads do not contend.",
                  "Генераторы с seed детерминированы и быстры; генераторы по умолчанию получают независимые потоковые потоки, чтобы параллельные потоки не конкурировали."),
                B("Tokens do not use xoshiro output: `token(n)` returns 2n lowercase hex characters built from n OS CSPRNG (`SecureRandom`) bytes; `tokenString(n)` picks n characters from a 62-character alphabet with rejection sampling to avoid modulo bias.",
                  "Токены не используют выход xoshiro: `token(n)` возвращает 2n hex-символов нижнего регистра из n байт CSPRNG ОС (`SecureRandom`); `tokenString(n)` выбирает n символов из алфавита на 62 символа через rejection sampling, чтобы избежать перекоса от модуля."),
                B("Low-level types `ftl::rng::Random` and `ftl::rng::ThreadRandom` expose the raw operations and token helpers for advanced users; the old `ftl::random` namespace name was migrated to `ftl::rng`.",
                  "Низкоуровневые типы `ftl::rng::Random` и `ftl::rng::ThreadRandom` дают сырые операции и помощники токенов; старое имя пространства имён `ftl::random` переехало в `ftl::rng`."),
                B("Random math helpers also exist in `math/rng.hpp` for deterministic simulation kernels; they are separate from the `ftl::random<T>` convenience object.",
                  "Помощники случайности также есть в `math/rng.hpp` для детерминированных ядер симуляций; они отдельны от удобного объекта `ftl::random<T>`.")
              ] }
            ]
          },
          {
            id: "crypto-memory",
            title: B("Crypto SIMD dispatch, memory AVX2 and radix sort", "SIMD-диспетчер криптографии, AVX2-память и radix-сортировка"),
            kicker: B("Chapter 06", "Глава 06"),
            blocks: [
              { t: "p", text: B("Crypto primitives keep a scalar reference and select hardware paths at runtime. `crypto/crypto_simd.hpp` detects CPU features (SSE2, SSSE3, SSE4.1, PCLMUL, AES, AVX2, SHA) with CPUID and XCR0 and caches the result; `SF_CRYPTO_DISABLE_SIMD` removes SIMD compilation and `SF_CRYPTO_FORCE_SOFTWARE_AES` forces software AES for verification. Dispatch happens once per operation, never per block. Every accelerated path must match the scalar vectors.",
                                         "Криптографические примитивы держат скалярный эталон и выбирают аппаратные пути в рантайме. `crypto/crypto_simd.hpp` определяет возможности CPU (SSE2, SSSE3, SSE4.1, PCLMUL, AES, AVX2, SHA) через CPUID и XCR0 и кэширует результат; `SF_CRYPTO_DISABLE_SIMD` убирает компиляцию SIMD, а `SF_CRYPTO_FORCE_SOFTWARE_AES` принудительно включает программный AES для проверки. Диспетчеризация выполняется один раз на операцию, не на блок. Каждый ускоренный путь обязан совпадать со скалярными векторами.") },
              { t: "code", file: "crypto_probe.cpp", lang: "cpp", code: CRYPTO_CODE },
              { t: "table", head: [B("Path", "Путь"), B("Throughput / ratio", "Пропускная способность / отношение"), B("Notes", "Заметки")], rows: [
                [B("AES-CTR AES-NI + PCLMUL", "AES-CTR AES-NI + PCLMUL"), B("~14 GB/s", "~14 ГБ/с"), B("256-bit AVX2 helpers, no AVX-512/VAES", "256-битные AVX2-помощники, без AVX-512/VAES")],
                [B("AES-GCM", "AES-GCM"), B("~4.5 GB/s", "~4.5 ГБ/с"), B("Experimental; older recorded runs used software GHASH", "Экспериментально; старые записи использовали программный GHASH")],
                [B("SHA-256 SHA-NI", "SHA-256 SHA-NI"), B("~2.3 GB/s", "~2.3 ГБ/с"), B("Scalar fallback always compiled", "Скалярный фолбэк компилируется всегда")],
                [B("ChaCha20", "ChaCha20"), B("~3.6 GB/s", "~3.6 ГБ/с"), B("Scalar + AVX2 paths match vectors", "Скалярный и AVX2-пути совпадают с векторами")],
                [B("Poly1305", "Poly1305"), B("~7.6 GB/s", "~7.6 ГБ/с"), B("Constant-time tag comparison", "Сравнение тега за постоянное время")],
                [B("BLAKE3 AVX2", "BLAKE3 AVX2"), B("~3.5 GB/s", "~3.5 ГБ/с"), B("Runtime AVX2 check", "Проверка AVX2 в рантайме")],
                [B("Argon2 AVX2", "Argon2 AVX2"), B("~2.3x vs scalar", "~2.3× против скаляра"), B("One noisy host", "Один шумный хост")]
              ] },
              { t: "p", text: B("`memory.hpp` uses the same runtime-dispatch pattern: AVX2 copy/fill/compare/scan paths are selected at runtime on hosted x86-64 GCC/Clang builds and scalar keeps working everywhere (`FTL_MEM_DISABLE_AVX2` removes the AVX2 code). AVX2 helpers handle large blocks above thresholds (256 bytes for bulk copy, 64 bytes for scans), and scalar loops finish tails. `algorithms.hpp` adds an in-place MSD radix fast path for default integral `Sort`, measured at 1.35x / 3.6x / 3.6x vs `std::sort` at 1k / 10k / 100k elements on one noisy host.",
                                         "`memory.hpp` использует ту же схему рантайм-диспетчеризации: AVX2-пути копирования, заполнения, сравнения и сканирования выбираются в рантайме в hosted-сборках x86-64 GCC/Clang, а скалярный код работает везде (`FTL_MEM_DISABLE_AVX2` убирает AVX2-код). AVX2-помощники обрабатывают крупные блоки выше порогов (256 байт для массового копирования, 64 байта для сканирования), скалярные циклы добивают хвосты. `algorithms.hpp` добавляет in-place MSD radix-путь для целочисленного `Sort` по умолчанию: 1.35× / 3.6× / 3.6× против `std::sort` на 1k / 10k / 100k элементов на одном шумном хосте.") },
              { t: "code", file: "sort_usage.cpp", lang: "cpp", code: SORT_BENCH_NOTE },
              { t: "note", kind: "warn", title: B("Security boundaries", "Границы безопасности"),
                text: B("SIMD max width is 256-bit AVX2 with scalar fallbacks; there is no AVX-512, VAES or VPCLMUL. Tag comparison is constant-time and `CryptoSecureZero` wipes with `cld; rep stosb` on x86 (volatile byte loop elsewhere). Local AES-NI register contents are not claimed wiped. Crypto has 172304 vector checks documented in CRYPTO_AUDIT.md, but no independent audit; Linux x86-64 is the only executed target.",
                        "Максимальная ширина SIMD — 256-битный AVX2 со скалярными фолбэками; AVX-512, VAES и VPCLMUL отсутствуют. Сравнение тегов constant-time, `CryptoSecureZero` затирает через `cld; rep stosb` на x86 (volatile-цикл по байтам в остальных случаях). Содержимое локальных регистров AES-NI не заявляется затёртым. У криптографии 172304 векторные проверки в CRYPTO_AUDIT.md, но независимого аудита нет; исполняется только Linux x86-64.") }
            ]
          },
          {
            id: "source-map",
            title: B("Source map, caveats and verification", "Карта исходников, оговорки и проверка"),
            kicker: B("Chapter 07", "Глава 07"),
            blocks: [
              { t: "p", text: B("Use this map to jump from an internal behavior to the file that implements it and to the API reference page for signatures. The reference keeps 92 pages; the Learn tab is a guided path into them.",
                                         "Эта карта ведёт от внутреннего поведения к файлу с реализацией и к странице справочника API с сигнатурами. В справочнике по-прежнему 92 страницы; вкладка «Учебник» — направляющий путь по ним.") },
              { t: "table", head: [B("File", "Файл"), B("Responsibility", "Ответственность"), B("Reference", "Справочник")], rows: [
                [B("`ftl.hpp`", "`ftl.hpp`"), B("Core umbrella; no SF headers", "Core-зонтик; без SF-заголовков"), { href: "docs.html#base.ftl", text: B("base.ftl", "base.ftl") }],
                [B("`memory.hpp`", "`memory.hpp`"), B("Raw copy/fill/compare, runtime AVX2 dispatch and scalar reference", "Копирование/заполнение/сравнение, рантайм-диспетчер AVX2 и скалярный эталон"), { href: "docs.html#base.memory", text: B("base.memory", "base.memory") }],
                [B("`random.hpp`", "`random.hpp`"), B("`ftl::random<T>`, `ftl::rng` xoshiro256**, SplitMix64, tokens", "`ftl::random<T>`, `ftl::rng` xoshiro256**, SplitMix64, токены"), { href: "docs.html#base.random", text: B("base.random", "base.random") }],
                [B("`core/concurrency.hpp`", "`core/concurrency.hpp`"), B("`ftl::mt::ThreadPool`, `Counter`, `Flag`, `Channel`", "`ftl::mt::ThreadPool`, `Counter`, `Flag`, `Channel`"), { href: "docs.html#base.mt_sync", text: B("base.mt_sync", "base.mt_sync") }],
                [B("`core/reactor.hpp`", "`core/reactor.hpp`"), B("Static-dispatch `Reactor` backends and feature probes", "Бэкенды `Reactor` со статической диспетчеризацией и пробы возможностей"), { href: "docs.html#net.reactor", text: B("net.reactor", "net.reactor") }],
                [B("`core/network.hpp`", "`core/network.hpp`"), B("Buffers, frames, CRC32, sockets, `HighloadServer`, worker model", "Буферы, кадры, CRC32, сокеты, `HighloadServer`, модель воркеров"), { href: "docs.html#net.core_highload", text: B("net.core_highload", "net.core_highload") }],
                [B("`core/packet.hpp`", "`core/packet.hpp`"), B("`PacketBuilder` fluent payload and frame sending", "`PacketBuilder`: fluent payload и отправка кадров"), { href: "docs.html#net.buffers", text: B("net.buffers", "net.buffers") }],
                [B("`crypto/crypto_simd.hpp`", "`crypto/crypto_simd.hpp`"), B("CPU feature detection and runtime SIMD dispatch for crypto", "Определение возможностей CPU и рантайм-диспетчер SIMD для криптографии"), { href: "docs.html#crypto.vectors", text: B("crypto.vectors", "crypto.vectors") }],
                [B("`core/crypto.hpp`", "`core/crypto.hpp`"), B("Public `ftl::crypto` facade aliases", "Публичные псевдонимы фасада `ftl::crypto`"), { href: "docs.html#crypto.core", text: B("crypto.core", "crypto.core") }],
                [B("`algorithms.hpp`", "`algorithms.hpp`"), B("Sort radix fast path, search and sequence algorithms", "Radix-путь сортировки, поиск и алгоритмы последовательностей"), { href: "docs.html#algo.sort", text: B("algo.sort", "algo.sort") }]
              ] },
              { t: "links", items: [
                { href: "docs.html", text: B("Full 92-page API reference", "Полный справочник API на 92 страницы") },
                { href: "benchmarks.html", text: B("Benchmark tables and charts", "Таблицы и графики бенчмарков") },
                { href: "community.html", text: B("Reproduce tests and report bugs", "Воспроизвести тесты и сообщить о багах") },
                { href: "roadmap.html", text: B("Roadmap and plans", "Планы и дорожная карта") }
              ] },
              { t: "note", kind: "warn", title: B("Caveats to keep visible", "Оговорки, которые стоит помнить"),
                text: B("All measurements come from one noisy host and are best-of-N or recorded ranges, not guarantees. Recorded crypto and network numbers overlap with earlier ranges but vary between runs. Only Linux x86-64 usermode is verified; other OS and architecture branches are guarded but unverified. Crypto is experimental, unaudited and not for production TLS.",
                        "Все замеры сняты на одном шумном хосте и являются best-of-N или записанными диапазонами, а не гарантиями. Записанные числа криптографии и сети пересекаются с прежними диапазонами, но плавают между прогонами. Проверен только Linux x86-64 usermode; ветки других ОС и архитектур закрыты guards, но не проверены. Криптография экспериментальна, без аудита и не для продуктивного TLS.") }
            ]
          }
        ]
      }
    ]
  };
})();

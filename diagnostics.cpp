#include "diagnostics.hpp"

#include "mt.hpp"

#include "fmt.hpp"
#include "cstr.hpp"

// Table-only include: do not auto-install debug owner hooks from the library
// TU; user code including ftl_sf.hpp/advice.hpp installs them.
// Только таблица: не ставим debug-хуки из TU библиотеки; их ставит код,
// подключивший ftl_sf.hpp/advice.hpp.
#define FTL_SF_NO_AUTO_INSTALL 1
#include "advice.hpp"
#undef FTL_SF_NO_AUTO_INSTALL

namespace ftl::sf {
namespace diag {
namespace {

struct State {
    ftl::mt::Mutex Lock;
    bool Enabled;
    Language Lang;
    Severity Min;
    Sink SinkFn;
    void* SinkUser;
    Stats Counters;
    bool BannerShown;
    ftl::mt::ConditionVariable SinkCv;
    u32 ActiveEmits;

    State() noexcept
        : Enabled(true),
          Lang(Language::Both),
          Min(Severity::Info),
          SinkFn(nullptr),
          SinkUser(nullptr),
          Counters{},
          BannerShown(false),
          SinkCv(),
          ActiveEmits(0) {}
};

// Number of active sink invocations on this thread (including nested reports).
// Число активных вызовов sink в этом потоке (включая вложенные отчёты).
thread_local u32 gThreadActiveEmits = 0;

State& GetState() noexcept {
    static State state;
    return state;
}

[[maybe_unused]] void DefaultSink(const char* text, usize length, void* user) noexcept {
    (void)user;
    if (text != nullptr && length != 0) {
        (void)fmt::WriteStderr(text, length);
        (void)fmt::WriteStderr("\n", 1);
    }
}

[[maybe_unused]] void Emit(Sink sink, void* user, const char* text, usize length) noexcept {
    if (text == nullptr || length == 0) {
        return;
    }
    if (sink != nullptr) {
        sink(text, length, user);
    } else {
        DefaultSink(text, length, nullptr);
    }
}

// Captures the current sink/user, invokes it without holding State::Lock, then
// updates ActiveEmits and notifies on every decrement. Report calls this once
// per emitted line so a reentrant SetSink cannot leave a stale sink/user for
// the next line.
// Захватывает текущие sink/user, вызывает без State::Lock, затем обновляет
// ActiveEmits и уведомляет на каждом уменьшении; Report зовёт это на каждую
// строку, поэтому reentrant SetSink не оставляет старый sink/user.
[[maybe_unused]] void EmitCurrent(State& state, const char* text,
                                  usize length) noexcept {
    if (text == nullptr || length == 0) {
        return;
    }
    Sink sink = nullptr;
    void* user = nullptr;
    {
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(state.Lock);
        sink = state.SinkFn;
        user = state.SinkUser;
        ++state.ActiveEmits;
    }
    ++gThreadActiveEmits;
    Emit(sink, user, text, length);
    --gThreadActiveEmits;
    {
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(state.Lock);
        if (state.ActiveEmits > 0) {
            --state.ActiveEmits;
        }
        state.SinkCv.notify_all();
    }
}

const char* SeverityName(Severity severity) noexcept {
    switch (severity) {
        case Severity::Trace: return "TRACE";
        case Severity::Info: return "INFO";
        case Severity::Tip: return "TIP";
        case Severity::Warning: return "WARN";
        case Severity::Error: return "ERROR";
    }
    return "INFO";
}

struct LineBuilder {
    char* buffer;
    usize capacity;
    usize used;
    bool ok;

    LineBuilder(char* out, usize size) noexcept
        : buffer(out), capacity(size), used(0), ok(out != nullptr && size != 0) {
        if (buffer != nullptr && capacity != 0) {
            buffer[0] = '\0';
        }
    }

    void Append(const char* text) noexcept {
        if (!ok || text == nullptr) {
            return;
        }
        const usize length = ftl::cstr::Len(text);
        if (used >= capacity || length >= capacity - used) {
            ok = false;
            return;
        }
        ftl::mem::Copy(buffer + used, text, length);
        used += length;
        buffer[used] = '\0';
    }
};

[[maybe_unused]] usize FormatBanner(const State& state, char* out, usize capacity) noexcept {
    (void)state;
    LineBuilder line(out, capacity);
    line.Append("[sf] build: mode=");
    line.Append(::ftl::sf::kDebugDiagnostics ? "Debug" : "Release");
    line.Append(", tier=");
    line.Append(SafetyLevelName(kSafetyLevel));
    line.Append(" (");
    line.Append(SafetyLevelNameRu(kSafetyLevel));
    line.Append("), fail-mode=");
    line.Append(kFailFast ? "fail-fast"
                          : (kSoftContain ? "soft-containment" : "off"));
    line.Append(" | EN: SF diagnostics are active and bilingual (EN/RU); "
                "use ftl::sf::diag::Explain(\"all\") for guidance. ");
    line.Append("RU: Диагностика SF активна и двуязычна (EN/RU); вызови "
                "ftl::sf::diag::Explain(\"all\") для подсказок.");
    return line.ok ? line.used : 0;
}

[[maybe_unused]] usize FormatMessage(Language lang, Severity severity, const char* id,
                    const char* en, const char* ru, const char* adviceEn,
                    const char* adviceRu, char* out, usize capacity) noexcept {
    (void)lang; // diagnostics are always bilingual EN/RU / всегда EN/RU
    LineBuilder line(out, capacity);
    line.Append("[sf][");
    line.Append(SeverityName(severity));
    line.Append("][");
    line.Append(id != nullptr ? id : "SF-RULE");
    line.Append("]");

    const bool sameText = en != nullptr && ru != nullptr &&
                          ftl::cstr::Cmp(en, ru) == 0;
    if (sameText) {
        line.Append(" ");
        line.Append(en);
    } else {
        line.Append(" EN: ");
        line.Append(en != nullptr ? en : "(no English text)");
        line.Append(" | RU: ");
        line.Append(ru != nullptr ? ru : "(нет русского текста)");
    }

    if (adviceEn != nullptr || adviceRu != nullptr) {
        line.Append("\n[sf][HINT][");
        line.Append(id != nullptr ? id : "SF-RULE");
        line.Append("]");
        line.Append(" EN: ");
        line.Append(adviceEn != nullptr ? adviceEn : adviceRu);
        line.Append(" | RU: ");
        line.Append(adviceRu != nullptr ? adviceRu : adviceEn);
    }
    if (!line.ok) {
        static const char kTruncated[] =
            "[sf][WARN][SF-DIAG] message truncated / сообщение обрезано";
        const usize length = sizeof(kTruncated) - 1;
        if (length < capacity) {
            ftl::mem::Copy(out, kTruncated, length + 1);
            return length;
        }
        return 0;
    }
    return line.used;
}

struct Topic {
    const char* key;
    const char* text;
};

const Topic kTopics[] = {
    {"safety-level",
     "SF safety policy. EN: Build failure mode is automatic from NDEBUG. "
     "Debug selects fail-fast: active Light/Medium/Hard checks report a "
     "bilingual EN/RU fatal diagnostic and call ftl::Trap(). Release selects "
     "soft containment: same active checks, bilingual EN/RU log (never "
     "compiled out), no crash (bool false, FTL_CHECKED_INDEX sentinel, "
     "operator[] thread_local sink, double-free ignored, numeric "
     "clamp/false/ignore). Tiers: Light 1 = bounds, null, overflow, failed "
     "allocation; Medium 2 (default) = Light + double-free, alignment, "
     "poisoning, invariants, numeric guards (NaN/Inf/domain/range/overlap); "
     "Hard 3 = Medium + threading/races/lock-order/concurrency, canaries, "
     "liveness/registry. SF_SAFETY_LEVEL selects the tier with named constants "
     "SF_SAFETY_LEVEL_LIGHT/MEDIUM/HARD; Policy<Level> makes failure mode "
     "follow the build configuration for static assertions. ftl:: core without "
     "ftl::sf has zero SF checks/code/strings. All diagnostics are always "
     "bilingual EN/RU. RU: Политика SF: режим ошибки автоматически из NDEBUG. "
     "Debug — fail-fast: активные проверки Light/Medium/Hard печатают "
     "двуязычный фатальный отчёт EN/RU и вызывают ftl::Trap(). Release — "
     "мягкая обработка: те же проверки, двуязычный лог EN/RU (не вырезается), "
     "без падения (false, сентинел FTL_CHECKED_INDEX, thread_local sink в "
     "operator[], игнор double-free, clamp/false/ignore для чисел). Уровни: "
     "Light 1 — границы, null, переполнение, сбой выделения; Medium 2 (по "
     "умолчанию) — Light + double-free, выравнивание, poisoning, инварианты, "
     "числовые проверки (NaN/Inf/домен/диапазон/пересечение); Hard 3 — Medium + "
     "потоки/гонки/порядок блокировок/конкурентность, канарейки, "
     "liveness/реестр. SF_SAFETY_LEVEL выбирает уровень именованными "
     "константами SF_SAFETY_LEVEL_LIGHT/MEDIUM/HARD; Policy<Level> следует "
     "режиму сборки для static_assert. Ядро ftl:: без ftl::sf не содержит "
     "проверок/кода/строк SF. Диагностика всегда двуязычна EN/RU."},
    {"allocator",
     "SF allocator. EN: ftl::sf::Allocator and all SF containers use the thread-safe "
     "ftl::mt allocator; prefer SF containers over std containers in MT code. "
     "RU: Аллокатор SF: ftl::sf::Allocator и все контейнеры SF используют "
     "потокобезопасный аллокатор ftl::mt; в многопоточном коде предпочитай "
     "контейнеры SF стандартным."},
    {"containers",
     "SF containers. EN: ftl::sf::Vector/String/Deque/List/HashMap/Set live in the "
     "sf namespace and are not synchronized; ftl::sf::mt::Vector and ftl::sf::mt wrappers "
     "add locking for shared access. Use SF_REQUIRE_MT_CONTAINER checks or "
     "switch to ftl::sf::mt containers when sharing data across threads. "
     "RU: Контейнеры SF: ftl::sf::Vector/String/Deque/List/HashMap/Set не "
     "синхронизированы; ftl::sf::mt::Vector и обёртки ftl::sf::mt добавляют блокировку "
     "для общего доступа. При обмене данными между потоками используй "
     "ftl::sf::mt:: контейнеры."},
    {"ptr",
     "SF smart pointers. EN: ftl::sf::UniquePtr, ftl::sf::SharedPtr and ftl::sf::WeakPtr are "
     "allocator-backed and have no exceptions; check for null before use. "
     "RU: Умные указатели SF: ftl::sf::UniquePtr, ftl::sf::SharedPtr и ftl::sf::WeakPtr "
     "работают через аллокатор и не используют исключения; проверяй на null."},
    {"scheduler",
     "SF scheduler. EN: ftl::sf::Scheduler owns a bounded worker pool; Submit "
     "returns false on backpressure/shutdown, Shutdown(drain) stops cleanly. "
     "RU: Планировщик SF: ftl::sf::Scheduler владеет пулом потоков с ограниченной "
     "очередью; Submit возвращает false при переполнении/остановке, "
     "Shutdown(drain) завершает работу аккуратно."},
    {"net",
     "SF network foundation. EN: ftl::sf::net buffers are allocator-backed, views "
     "are non-owning, codecs are bounds-checked and endian-fixed, pools bound "
     "memory and queues provide backpressure. Keep framing before parsing and "
     "never trust a length from the network. RU: Сетевой фундамент SF: буферы "
     "ftl::sf::net на аллокаторе, view не владеют памятью, кодеки проверяют границы "
     "и фиксируют endian, пулы ограничивают память, очереди дают backpressure. "
     "Сначала проверяй framing, затем парсинг, не доверяй длине из сети."},
    {"clock",
     "SF hardware clock. EN: ftl::sf::HwClock calibrates the hardware cycle counter "
     "against steady_clock once, then provides fast NowTicks/NowNs; "
     "Stopwatch measures intervals. RU: Аппаратные часы SF: ftl::sf::HwClock один "
     "раз калибрует счётчик циклов по steady_clock и даёт быстрые "
     "NowTicks/NowNs; Stopwatch измеряет интервалы."},
    {"all",
     "SF quick guide. EN: Failure mode is automatic from NDEBUG: Debug = "
     "fail-fast with bilingual fatal diagnostics and ftl::Trap(); Release = "
     "soft containment with bilingual logs that are never compiled out (bool "
     "false, sentinel, thread_local sink, double-free ignored). Tier 1 Light "
     "checks bounds/null/overflow/failed allocation; tier 2 Medium adds "
     "double-free/alignment/poisoning/invariants/numeric guards; tier 3 Hard "
     "adds threading/races/lock-order/concurrency, canaries and liveness. "
     "Policy<Level> exists for explicit static_assert reasoning; ftl:: core "
     "without ftl::sf has zero SF checks/code/strings. All diagnostics are "
     "always bilingual EN/RU. RU: Краткий гид SF: режим ошибки автоматически "
     "из NDEBUG: Debug = fail-fast, двуязычная фатальная диагностика и "
     "ftl::Trap(); Release = мягкая обработка, двуязычные логи никогда не "
     "вырезаются (false, сентинел, thread_local sink, игнор double-free). "
     "Уровень 1 Light — границы/null/переполнение/сбой выделения; 2 Medium — "
     "+ double-free/выравнивание/poisoning/инварианты/числовые проверки; "
     "3 Hard — + потоки/гонки/порядок блокировок/конкурентность, канарейки и "
     "liveness. Policy<Level> доступен для static_assert; ядро ftl:: без "
     "ftl::sf не содержит проверок/кода/строк SF. Диагностика всегда EN/RU."},
    {nullptr, nullptr}
};

} // namespace

void SetEnabled(bool enabled) noexcept {
    State& state = GetState();
    ftl::mt::LockGuard<ftl::mt::Mutex> guard(state.Lock);
    state.Enabled = enabled;
}

bool IsEnabled() noexcept {
    State& state = GetState();
    ftl::mt::LockGuard<ftl::mt::Mutex> guard(state.Lock);
    return state.Enabled;
}

void SetLanguage(Language language) noexcept {
    State& state = GetState();
    ftl::mt::LockGuard<ftl::mt::Mutex> guard(state.Lock);
    state.Lang = language;
}

Language GetLanguage() noexcept {
    State& state = GetState();
    ftl::mt::LockGuard<ftl::mt::Mutex> guard(state.Lock);
    return state.Lang;
}

void SetMinSeverity(Severity severity) noexcept {
    State& state = GetState();
    ftl::mt::LockGuard<ftl::mt::Mutex> guard(state.Lock);
    state.Min = severity;
}

Severity GetMinSeverity() noexcept {
    State& state = GetState();
    ftl::mt::LockGuard<ftl::mt::Mutex> guard(state.Lock);
    return state.Min;
}

void SetSink(Sink sink, void* user) noexcept {
    State& state = GetState();
    ftl::mt::UniqueLock<ftl::mt::Mutex> lock(state.Lock);
    state.SinkFn = sink;
    state.SinkUser = user;
    // Reentrant calls from a sink callback must not wait for other callbacks:
    // two callbacks replacing the sink would wait on each other forever.
    // Report re-reads the sink before the next Emit, so no stale sink is used.
    // Повторный вызов из callback не ждёт другие callback'и (иначе взаимная
    // блокировка); Report перечитывает sink перед следующим Emit.
    if (gThreadActiveEmits != 0) {
        return;
    }
    // External callers wait until every callback that captured the previous
    // sink/user has returned, so old user context can be released safely.
    // Внешний вызов ждёт завершения callbacks со старым sink/user.
    state.SinkCv.wait(lock, [&state]() noexcept {
        return state.ActiveEmits == 0;
    });
}

Stats GetStats() noexcept {
    State& state = GetState();
    ftl::mt::LockGuard<ftl::mt::Mutex> guard(state.Lock);
    return state.Counters;
}

void ResetStats() noexcept {
    State& state = GetState();
    ftl::mt::LockGuard<ftl::mt::Mutex> guard(state.Lock);
    state.Counters = Stats{};
}

void Report(Severity severity, const char* id, const char* en, const char* ru,
            const char* adviceEn, const char* adviceRu) noexcept {
    State& state = GetState();
    char banner[512];
    char message[4096];
    usize bannerLength = 0;
    usize messageLength = 0;
    {
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(state.Lock);
        if (!state.Enabled ||
            static_cast<int>(severity) < static_cast<int>(state.Min)) {
            ++state.Counters.Suppressed;
            return;
        }
        if (!state.BannerShown) {
            state.BannerShown = true;
            bannerLength = FormatBanner(state, banner, sizeof(banner));
        }
        ++state.Counters.Messages;
        switch (severity) {
            case Severity::Info: ++state.Counters.Info; break;
            case Severity::Tip: ++state.Counters.Tips; break;
            case Severity::Warning: ++state.Counters.Warnings; break;
            case Severity::Error: ++state.Counters.Errors; break;
            case Severity::Trace: break;
        }
        messageLength = FormatMessage(state.Lang, severity, id, en, ru,
                                      adviceEn, adviceRu, message,
                                      sizeof(message));
    }
    // Each line re-captures the current sink outside the state lock.
    // Каждая строка заново захватывает текущий sink вне блокировки состояния.
    EmitCurrent(state, banner, bannerLength);
    EmitCurrent(state, message, messageLength);
}

void Explain(const char* topic) noexcept {
    if (topic == nullptr) {
        topic = "all";
    }
    bool matched = false;
    if (ftl::cstr::Cmp(topic, "layers") == 0 ||
        ftl::cstr::Cmp(topic, "namespaces") == 0) {
        advice::DescribeLayerHints();
        return;
    }
    for (const Topic* entry = kTopics; entry->key != nullptr; ++entry) {
        const bool isAll = ftl::cstr::Cmp(topic, "all") == 0;
        if (isAll || ftl::cstr::Cmp(topic, entry->key) == 0) {
            Report(Severity::Info, "SF-GUIDE", entry->text, entry->text);
            matched = true;
            if (!isAll) {
                break;
            }
        }
    }
    if (!matched) {
        Report(Severity::Tip, "SF-GUIDE",
               "Unknown topic; use ftl::sf::diag::Explain(\"all\").",
               "Неизвестная тема; используй ftl::sf::diag::Explain(\"all\").");
    }
}

void PrintBanner() noexcept {
    State& state = GetState();
    char banner[512];
    usize bannerLength = 0;
    {
        ftl::mt::LockGuard<ftl::mt::Mutex> guard(state.Lock);
        if (!state.Enabled || state.BannerShown) {
            return;
        }
        state.BannerShown = true;
        bannerLength = FormatBanner(state, banner, sizeof(banner));
    }
    EmitCurrent(state, banner, bannerLength);
}

void ResetBanner() noexcept {
    State& state = GetState();
    ftl::mt::LockGuard<ftl::mt::Mutex> guard(state.Lock);
    state.BannerShown = false;
}

} // namespace diag
} // namespace ftl::sf

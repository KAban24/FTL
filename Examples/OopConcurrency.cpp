#include "ftl.hpp"
#include "core/concurrency.hpp"

int main() {
    ftl::mt::Counter<uint64_t> counter(0);
    ftl::mt::Flag flag;
    flag.set(true);

    ftl::vector<int> values;
    for (int i = 0; i < 8; ++i) {
        (void)values.push_back((i * 5 + 3) % 8);
    }
    ftl::mt::slice(values).chunks(4).for_each([](int& value) noexcept {
        value = value * 2;
    });
    ftl::mt::slice(values).chunks(4).sort();
    const int total = ftl::mt::slice(values).chunks(4).reduce(
        0, [](int acc, const int& value) noexcept {
            return acc + value;
        });

    ftl::mt::pool task([&counter](int amount) noexcept {
        (void)counter.add(static_cast<uint64_t>(amount));
    }, 5);
    task.parallel(4).sync();

    ftl::mt::Channel<int> channel(4);
    (void)channel.send(total);
    int received = 0;
    (void)channel.recv(received);

    ftl::mt::vector<int> locked;
    (void)locked.push_back(received);
    const int stored = locked.view([](const auto& raw) noexcept {
        return raw.empty() ? -1 : raw[0];
    });

    ftl::print("OOP concurrency demo: total =", total,
               "counter =", counter.get(), "flag =", flag.get(),
               "stored =", stored);
    return 0;
}

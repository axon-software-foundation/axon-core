#include "duckdb/common/types/validity_mask.hpp"
#include "duckdb/parallel/pipeline.hpp"
#include <array>
#include <cstdint>
#include <iostream>
#include <limits>
#include <thread>
#include <vector>
#include <type_traits>
#include <stdexcept>

namespace {
class ForwardItem;
struct ForwardHolder { std::vector<duckdb::reference<ForwardItem>> values; };
class ForwardItem { public: int value = 7; };
struct DerivedItem : ForwardItem {};
struct Callable { int operator()(int value) const { return value + 1; } };

void check_references() {
    static_assert(!std::is_constructible<duckdb::reference<ForwardItem>, ForwardItem &&>::value,
                  "references must reject temporaries");
    ForwardItem item;
    ForwardHolder holder;
    holder.values.push_back(item);
    auto copy = holder.values.front();
    copy.get().value = 9;
    duckdb::const_reference<ForwardItem> immutable(copy);
    DerivedItem derived;
    duckdb::reference<ForwardItem> base(std::ref(derived));
    Callable callable;
    duckdb::reference<Callable> function(callable);
    if (&immutable.get() != &item || item.value != 9 || &base.get() != &derived || function(4) != 5)
        throw std::runtime_error("reference identity/conversion/callable behavior changed");
    std::vector<std::thread> workers;
    for (int i = 0; i < 4; ++i) workers.emplace_back([copy] {
        for (int j = 0; j < 10000; ++j) {
            if (copy.get().value != 9) std::terminate();
        }
    });
    for (auto &worker : workers) worker.join();
}
} // namespace

template <class V> void check_mask() {
    constexpr duckdb::idx_t bits = sizeof(V) * 8;
    constexpr duckdb::idx_t capacity = 512;
    for (duckdb::idx_t count = 0; count <= capacity; ++count) {
        std::array<V, capacity / bits + 1> storage{};
        storage.back() = static_cast<V>(0x5a);
        duckdb::TemplatedValidityMask<V> mask(storage.data(), capacity);
        mask.SetAllValid(count);
        for (duckdb::idx_t bit = 0; bit < capacity; ++bit) {
            const bool actual = (storage[bit / bits] & (V(1) << (bit % bits))) != 0;
            if (actual != (bit < count)) throw std::runtime_error("SetAllValid changed an unexpected bit");
        }
        if (storage.back() != static_cast<V>(0x5a)) throw std::runtime_error("mask overrun");
        // Existing valid bits outside the requested range must survive.
        storage.fill(static_cast<V>(~V(0)));
        mask.SetAllValid(count);
        for (const auto value : storage) {
            if (value != static_cast<V>(~V(0))) throw std::runtime_error("valid tail bits lost");
        }
    }
    const auto maximum = std::numeric_limits<duckdb::idx_t>::max();
    for (duckdb::idx_t delta = 0; delta < bits * 2; ++delta) {
        const auto count = maximum - delta;
        const auto expected = count / bits + static_cast<duckdb::idx_t>(count % bits != 0);
        if (duckdb::TemplatedValidityData<V>::EntryCount(count) != expected)
            throw std::runtime_error("EntryCount overflow");
    }
}
int main() {
    try {
        check_references();
        check_mask<std::uint8_t>();
        check_mask<std::uint64_t>();
        std::cout << "PASS incomplete references, conversions, concurrent reads, validity mask boundaries, tail preservation and overflow-safe entry counts\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}

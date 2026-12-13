#pragma once
#include <array>
#include <atomic>
#include <cstddef>

// Wait-free single-producer/single-consumer ring buffer. The audio thread pushes, the
// message thread pops. When full it drops new samples: a display may skip, audio may not wait.
template <std::size_t Capacity>
class SampleFifo {
    static_assert(Capacity > 0 && (Capacity & (Capacity - 1)) == 0, "Capacity must be a power of two");
public:
    bool push(float sample) noexcept {
        const auto w = writeCount.load(std::memory_order_relaxed);
        if (w - readCount.load(std::memory_order_acquire) == Capacity) return false;
        data[w & (Capacity - 1)] = sample;
        writeCount.store(w + 1, std::memory_order_release);
        return true;
    }
    bool pop(float& sample) noexcept {
        const auto r = readCount.load(std::memory_order_relaxed);
        if (r == writeCount.load(std::memory_order_acquire)) return false;
        sample = data[r & (Capacity - 1)];
        readCount.store(r + 1, std::memory_order_release);
        return true;
    }

private:
    std::array<float, Capacity> data {};
    alignas(64) std::atomic<std::size_t> writeCount {0};
    alignas(64) std::atomic<std::size_t> readCount {0};
};

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace orange_sorter::cloud {

// Lock-free Single-Producer Single-Consumer bounded ring buffer.
// Ownership contract:
// - tryPush() MUST be called exclusively by the producer core/thread.
// - tryPop() MUST be called exclusively by the consumer core/thread.
// - resetQuiescent() MUST be called only when neither producer nor consumer is executing.
// Uses unsigned 32-bit modular arithmetic so (tail - head) remains exact across UINT32_MAX rollover.
template <typename T, std::size_t Capacity>
class SpscRingBuffer {
    static_assert(std::is_trivially_copyable_v<T>, "SpscRingBuffer payload must be trivially copyable POD");
    static_assert(Capacity >= 2u && ((Capacity & (Capacity - 1u)) == 0u),
                  "SpscRingBuffer capacity must be a power of two >= 2");
    // On Xtensa ESP32 (GCC 14.2), aligned 32-bit std::atomic<uint32_t> load(acquire)/store(release)
    // compile inline to hardware `l32i`/`s32i` + `memw` (verified via xtensa-esp32-elf-g++ -S;
    // zero RMW / __atomic_* helper calls because SPSC head_ & tail_ each have a single writer).
    static_assert(sizeof(std::atomic<uint32_t>) == 4u && alignof(std::atomic<uint32_t>) == 4u,
                  "uint32_t atomics must be 4-byte naturally aligned for inline Xtensa l32i/s32i+memw");

public:
    static constexpr std::size_t kCapacity = Capacity;
    static constexpr uint32_t kMask = static_cast<uint32_t>(Capacity - 1u);

    bool tryPush(const T& item) {
        const uint32_t tail = tail_.load(std::memory_order_relaxed);
        const uint32_t head = head_.load(std::memory_order_acquire);
        if (static_cast<uint32_t>(tail - head) >= static_cast<uint32_t>(Capacity)) {
            return false;
        }
        storage_[tail & kMask] = item;
        tail_.store(tail + 1u, std::memory_order_release);
        return true;
    }

    bool tryPop(T& outItem) {
        const uint32_t head = head_.load(std::memory_order_relaxed);
        const uint32_t tail = tail_.load(std::memory_order_acquire);
        if (head == tail) {
            return false;
        }
        outItem = storage_[head & kMask];
        head_.store(head + 1u, std::memory_order_release);
        return true;
    }

    std::size_t size() const {
        const uint32_t tail = tail_.load(std::memory_order_acquire);
        const uint32_t head = head_.load(std::memory_order_acquire);
        return static_cast<std::size_t>(static_cast<uint32_t>(tail - head));
    }

    bool empty() const {
        return head_.load(std::memory_order_acquire) == tail_.load(std::memory_order_acquire);
    }

    bool full() const {
        return size() >= Capacity;
    }

    void resetQuiescent() {
        head_.store(0u, std::memory_order_relaxed);
        tail_.store(0u, std::memory_order_relaxed);
    }

#if !defined(ARDUINO) && !defined(ESP_PLATFORM)
    void setIndicesForTest(uint32_t head, uint32_t tail) {
        head_.store(head, std::memory_order_relaxed);
        tail_.store(tail, std::memory_order_relaxed);
    }
#endif

private:
    T storage_[Capacity]{};
    std::atomic<uint32_t> head_{0u};
    std::atomic<uint32_t> tail_{0u};
};

}  // namespace orange_sorter::cloud

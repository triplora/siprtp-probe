#pragma once
#include <atomic>
#include <cstdlib>
#include <cstddef>
#include <memory>
#include <new>

namespace siprtp {

// Lamport single-producer/single-consumer lock-free queue.
// Exactly ONE producer thread and ONE consumer thread may call
// try_push / try_pop respectively. head_/tail_ live on separate
// cache lines to avoid false sharing between the two cores.
template <typename T, std::size_t Capacity>
class SPSCRing {
    static_assert((Capacity & (Capacity - 1)) == 0, "capacity must be power of two");
    static_assert(Capacity > 1, "capacity must be greater than 1");
public:
    static constexpr std::size_t kUsable = Capacity - 1;
    static constexpr std::size_t kMask = Capacity - 1;

    SPSCRing() {
        // Aligned allocation: ensure slots_ starts on 64-byte boundary
        void* ptr = nullptr;
        if (posix_memalign(&ptr, 64, Capacity * sizeof(T)) != 0)
            throw std::bad_alloc();
        slots_ = std::unique_ptr<T[], AlignedDeleter>(static_cast<T*>(ptr));
        for (std::size_t i = 0; i < Capacity; ++i)
            new (&slots_[i]) T{};  // placement new, value-initialize
    }

    bool try_push(const T& item) {                    // producer thread only
        const std::size_t h = head_.load(std::memory_order_relaxed);
        const std::size_t next = (h + 1) & kMask;
        if (next == tail_.load(std::memory_order_acquire)) return false;  // full
        slots_[h] = item;                             // publish-after-copy
        head_.store(next, std::memory_order_release);
        return true;
    }

    bool try_pop(T& out) {                            // consumer thread only
        const std::size_t t = tail_.load(std::memory_order_relaxed);
        if (t == head_.load(std::memory_order_acquire)) return false;     // empty
        out = slots_[t];                              // read-after-acquire
        tail_.store((t + 1) & kMask, std::memory_order_release);
        return true;
    }

    std::size_t size_approx() const {
        const std::size_t h = head_.load(std::memory_order_acquire);
        const std::size_t t = tail_.load(std::memory_order_acquire);
        return (h - t) & kMask;
    }

private:
    struct AlignedDeleter {
        void operator()(T* ptr) const noexcept {
            if (ptr) {
                for (std::size_t i = 0; i < Capacity; ++i)
                    ptr[i].~T();
                std::free(ptr);
            }
        }
    };

    std::unique_ptr<T[], AlignedDeleter> slots_;
    alignas(64) std::atomic<std::size_t> head_{0};    // producer's cache line
    alignas(64) std::atomic<std::size_t> tail_{0};    // consumer's cache line
};

} // namespace siprtp

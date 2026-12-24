// A service published for other modules and threads (restructure-client-composition D4). get() returns a shared_ptr,
// so a caller on any thread keeps the service alive for its call even if the owning module clears the slot meanwhile.
// A service with threads of its own must not take itself from its slot on them: at release that copy could be the last
// one, and the service would then join its own thread.
// Replaces the host's std::atomic<T*> "live" pointers and plain unique_ptr reads from pool and pipe threads.
#pragma once

#include <atomic>
#include <functional>
#include <memory>
#include <utility>

namespace wb {

template <class T>
class ServiceSlot {
public:
    ServiceSlot() = default;
    ServiceSlot(const ServiceSlot&) = delete;
    ServiceSlot& operator=(const ServiceSlot&) = delete;

    [[nodiscard]] std::shared_ptr<T> get() const { return ptr_.load(std::memory_order_acquire); }
    void set(std::shared_ptr<T> service) { ptr_.store(std::move(service), std::memory_order_release); }
    // Withdraws the service and returns it, so the owner decides when it is destroyed.
    std::shared_ptr<T> clear() { return ptr_.exchange(nullptr, std::memory_order_acq_rel); }
    // For the host methods' registration helpers, which take a pointer getter. The pointer stays valid for the call: the
    // owner destroys the service only after the threads that run host methods have ended.
    [[nodiscard]] std::function<T*()> getter() const {
        return [this] { return get().get(); };
    }
    [[nodiscard]] explicit operator bool() const { return static_cast<bool>(get()); }

private:
    std::atomic<std::shared_ptr<T>> ptr_;
};

}  // namespace wb

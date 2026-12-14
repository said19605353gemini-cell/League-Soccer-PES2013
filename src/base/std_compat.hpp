#ifndef _HPP_BASE_STD_COMPAT
#define _HPP_BASE_STD_COMPAT

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <type_traits>
#include <utility>
#include <vector>

namespace gf {

template <class T>
class IntrusivePtr {
public:
  using element_type = T;

  IntrusivePtr() noexcept : px(nullptr) {}
  IntrusivePtr(std::nullptr_t) noexcept : px(nullptr) {}

  IntrusivePtr(T* p, bool add_ref = true) : px(p) {
    if (px && add_ref) {
      intrusive_ptr_add_ref(px);
    }
  }

  IntrusivePtr(const IntrusivePtr& rhs) : px(rhs.px) {
    if (px) {
      intrusive_ptr_add_ref(px);
    }
  }

  IntrusivePtr(IntrusivePtr&& rhs) noexcept : px(rhs.px) { rhs.px = nullptr; }

  template <class U, typename = std::enable_if_t<std::is_convertible_v<U*, T*>>>
  IntrusivePtr(const IntrusivePtr<U>& rhs) : px(rhs.get()) {
    if (px) {
      intrusive_ptr_add_ref(px);
    }
  }

  template <class U, typename = std::enable_if_t<std::is_convertible_v<U*, T*>>>
  IntrusivePtr(IntrusivePtr<U>&& rhs) noexcept : px(rhs.detach()) {}

  ~IntrusivePtr() {
    if (px) {
      intrusive_ptr_release(px);
    }
  }

  IntrusivePtr& operator=(const IntrusivePtr& rhs) {
    IntrusivePtr(rhs).swap(*this);
    return *this;
  }

  IntrusivePtr& operator=(IntrusivePtr&& rhs) noexcept {
    IntrusivePtr(std::move(rhs)).swap(*this);
    return *this;
  }

  template <class U>
  IntrusivePtr& operator=(const IntrusivePtr<U>& rhs) {
    IntrusivePtr(rhs).swap(*this);
    return *this;
  }

  IntrusivePtr& operator=(T* rhs) {
    IntrusivePtr(rhs).swap(*this);
    return *this;
  }

  void reset() noexcept { IntrusivePtr().swap(*this); }

  void reset(T* rhs, bool add_ref = true) { IntrusivePtr(rhs, add_ref).swap(*this); }

  T* get() const noexcept { return px; }

  T* detach() noexcept {
    T* ret = px;
    px = nullptr;
    return ret;
  }

  T& operator*() const noexcept { return *px; }
  T* operator->() const noexcept { return px; }

  explicit operator bool() const noexcept { return px != nullptr; }
  bool operator!() const noexcept { return px == nullptr; }

  void swap(IntrusivePtr& rhs) noexcept {
    T* tmp = px;
    px = rhs.px;
    rhs.px = tmp;
  }

private:
  T* px;
};

template <class T, class U>
bool operator==(const IntrusivePtr<T>& a, const IntrusivePtr<U>& b) noexcept {
  return a.get() == b.get();
}

template <class T, class U>
bool operator!=(const IntrusivePtr<T>& a, const IntrusivePtr<U>& b) noexcept {
  return a.get() != b.get();
}

template <class T>
bool operator==(const IntrusivePtr<T>& a, std::nullptr_t) noexcept {
  return a.get() == nullptr;
}

template <class T>
bool operator!=(const IntrusivePtr<T>& a, std::nullptr_t) noexcept {
  return a.get() != nullptr;
}

template <class T>
bool operator==(std::nullptr_t, const IntrusivePtr<T>& b) noexcept {
  return nullptr == b.get();
}

template <class T>
bool operator!=(std::nullptr_t, const IntrusivePtr<T>& b) noexcept {
  return nullptr != b.get();
}

template <class T, class U>
bool operator<(const IntrusivePtr<T>& a, const IntrusivePtr<U>& b) noexcept {
  return a.get() < b.get();
}

template <class T, class U>
IntrusivePtr<T> static_pointer_cast(const IntrusivePtr<U>& p) {
  return IntrusivePtr<T>(static_cast<T*>(p.get()));
}

template <class T, class U>
IntrusivePtr<T> dynamic_pointer_cast(const IntrusivePtr<U>& p) {
  return IntrusivePtr<T>(dynamic_cast<T*>(p.get()));
}

class Connection {
public:
  Connection() = default;
  explicit Connection(std::shared_ptr<std::atomic<bool>> aliveFlag)
      : alive(std::move(aliveFlag)) {}

  void disconnect() {
    if (auto s = alive.lock()) {
      s->store(false, std::memory_order_release);
    }
    alive.reset();
  }

  bool connected() const {
    auto s = alive.lock();
    return s && s->load(std::memory_order_acquire);
  }

private:
  std::weak_ptr<std::atomic<bool>> alive;
};

struct Trackable {
  Trackable() = default;
  virtual ~Trackable() = default;
};

template <typename Signature>
class Signal;

template <typename R, typename... Args>
class Signal<R(Args...)> {
public:
  using slot_type = std::function<R(Args...)>;

  Signal() = default;
  ~Signal() { disconnect_all_slots(); }

  Signal(const Signal&) = delete;
  Signal& operator=(const Signal&) = delete;

  template <typename Fn>
  Connection connect(Fn&& fn) {
    slot_type wrapped;
    if constexpr (std::is_invocable_v<std::decay_t<Fn>, Args...>) {
      wrapped = std::forward<Fn>(fn);
    } else if constexpr (std::is_invocable_v<std::decay_t<Fn>> && std::is_void_v<R>) {
      wrapped = [f = std::forward<Fn>(fn)](Args...) mutable { f(); };
    }
    auto alive = std::make_shared<std::atomic<bool>>(true);
    std::lock_guard<std::mutex> lock(mtx);
    slots.erase(
        std::remove_if(slots.begin(), slots.end(),
                       [](const SlotEntry& e) { return !e.alive->load(std::memory_order_acquire); }),
        slots.end());
    slots.push_back(SlotEntry{alive, std::move(wrapped)});
    return Connection(alive);
  }

  void disconnect_all_slots() {
    std::lock_guard<std::mutex> lock(mtx);
    for (auto& entry : slots) {
      entry.alive->store(false, std::memory_order_release);
    }
    slots.clear();
  }

  bool empty() const {
    std::lock_guard<std::mutex> lock(mtx);
    for (const auto& entry : slots) {
      if (entry.alive->load(std::memory_order_acquire)) {
        return false;
      }
    }
    return true;
  }

  void operator()(Args... args) const {
    std::vector<SlotEntry> snapshot;
    {
      std::lock_guard<std::mutex> lock(mtx);
      snapshot.reserve(slots.size());
      for (const auto& entry : slots) {
        if (entry.alive->load(std::memory_order_acquire)) {
          snapshot.push_back(entry);
        }
      }
    }
    for (const auto& entry : snapshot) {
      if (entry.alive->load(std::memory_order_acquire) && entry.fn) {
        entry.fn(args...);
      }
    }
  }

private:
  struct SlotEntry {
    std::shared_ptr<std::atomic<bool>> alive;
    slot_type fn;
  };
  mutable std::mutex mtx;
  std::vector<SlotEntry> slots;
};

}  // namespace gf

// Drop-in standard C++20 aliases replacing boost::intrusive_ptr / boost::signals2
namespace boost {

template <class T>
using intrusive_ptr = gf::IntrusivePtr<T>;

template <class T, class U>
inline intrusive_ptr<T> static_pointer_cast(const intrusive_ptr<U>& p) {
  return gf::static_pointer_cast<T, U>(p);
}

template <class T>
using shared_ptr = std::shared_ptr<T>;

namespace signals2 {
template <typename Signature>
using signal = gf::Signal<Signature>;
using connection = gf::Connection;
using trackable = gf::Trackable;
}  // namespace signals2

}  // namespace boost

#endif

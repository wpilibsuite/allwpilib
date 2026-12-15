// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <memory>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include <uv.h>

#include "wpi/net/uv/Handle.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/util/Signal.h"
#include "wpi/util/mutex.hpp"

namespace wpi::net::uv {

/**
 * Async handle.
 * Async handles allow the user to "wakeup" the event loop and have a signal
 * generated from another thread.
 *
 * Data may be passed into the callback called on the event loop by using
 * template parameters.  If data parameters are used, the async callback will
 * be called once for every call to Send().  If no data parameters are used,
 * the async callback may or may not be called for every call to Send() (e.g.
 * the calls may be coalesced).
 */
template <typename... T>
class Async final : public HandleImpl<Async<T...>, uv_async_t> {
  struct private_init {};

 public:
  Async(const std::shared_ptr<Loop>& loop, const private_init&)
      : m_loop{loop} {}
  ~Async() noexcept override {
    if (auto loop = m_loop.lock()) {
      this->Close();
    } else {
      this->ForceClosed();
    }
  }

  /**
   * Create an async handle.
   *
   * @param loop Loop object where this handle runs.
   */
  static std::shared_ptr<Async> Create(Loop& loop) {
    return Create(loop.shared_from_this());
  }

  /**
   * Create an async handle.
   *
   * @param loop Loop object where this handle runs.
   */
  static std::shared_ptr<Async> Create(const std::shared_ptr<Loop>& loop) {
    if (loop->IsClosing()) {
      return nullptr;
    }
    auto h = std::make_shared<Async>(loop, private_init{});
    int err =
        uv_async_init(loop->GetRaw(), h->GetRaw(), [](uv_async_t* handle) {
          auto& h = *static_cast<Async*>(handle->data);
          {
            std::scoped_lock lock(h.m_mutex);
            h.m_batch.swap(h.m_data);
          }
          for (auto&& v : h.m_batch) {
            std::apply(h.wakeup, v);
          }
          h.m_batch.clear();
        });
    if (err < 0) {
      loop->ReportError(err);
      return nullptr;
    }
    h->closed.connect([async = h.get()] {
      // A queued callback can own the handle itself. Drop undelivered
      // arguments after releasing the mutex so destructors can reenter Send.
      decltype(m_data) pending;
      std::scoped_lock lock(async->m_mutex);
      async->m_accepting = false;
      pending.swap(async->m_data);
    });
    h->Keep();
    return h;
  }

  /**
   * Wakeup the event loop and emit the event.
   *
   * It’s safe to call this function from any thread including the loop thread.
   * An async event will be emitted on the loop thread.
   */
  template <typename... U>
  void Send(U&&... u) {
    auto loop = m_loop.lock();
    if (!loop || loop->IsClosing()) {
      return;
    }
    if (loop->GetThreadId() == std::this_thread::get_id()) {
      // called from within the loop, just call the function directly
      if (!this->IsClosing()) {
        wakeup(std::forward<U>(u)...);
      }
      return;
    }

    {
      std::scoped_lock lock(m_mutex);
      if (!m_accepting) {
        return;
      }
      m_data.emplace_back(std::forward_as_tuple(std::forward<U>(u)...));
    }
    this->Invoke(&uv_async_send, this->GetRaw());
  }

  /**
   * Wakeup the event loop and emit the event.
   * This function assumes the loop still exists, which makes it a bit faster.
   *
   * It’s safe to call this function from any thread.
   * An async event will be emitted on the loop thread.
   */
  void UnsafeSend() { Invoke(&uv_async_send, this->GetRaw()); }

  /**
   * Signal generated (on event loop thread) when the async event occurs.
   */
  wpi::util::sig::Signal<T...> wakeup;

 private:
  wpi::util::mutex m_mutex;
  bool m_accepting = true;
  std::vector<std::tuple<T...>> m_data;
  // Reuse the loop thread's dispatch buffer between wakeups.
  std::vector<std::tuple<T...>> m_batch;
  std::weak_ptr<Loop> m_loop;
};

/**
 * Async specialization for no data parameters.  The async callback may or may
 * not be called for every call to Send() (e.g. the calls may be coalesced).
 */
template <>
class Async<> final : public HandleImpl<Async<>, uv_async_t> {
  struct private_init {};

 public:
  Async(const std::shared_ptr<Loop>& loop, const private_init&)
      : m_loop(loop) {}
  ~Async() noexcept override;

  /**
   * Create an async handle.
   *
   * @param loop Loop object where this handle runs.
   */
  static std::shared_ptr<Async> Create(Loop& loop) {
    return Create(loop.shared_from_this());
  }

  /**
   * Create an async handle.
   *
   * @param loop Loop object where this handle runs.
   */
  static std::shared_ptr<Async> Create(const std::shared_ptr<Loop>& loop);

  /**
   * Wakeup the event loop and emit the event.
   *
   * It’s safe to call this function from any thread.
   * An async event will be emitted on the loop thread.
   */
  void Send() {
    if (auto loop = m_loop.lock()) {
      if (loop->IsClosing()) {
        return;
      }
      if (loop->GetThreadId() == std::this_thread::get_id()) {
        // called from within the loop, just call the function directly
        wakeup();
      } else {
        Invoke(&uv_async_send, GetRaw());
      }
    }
  }

  /**
   * Wakeup the event loop and emit the event.
   * This function assumes the loop still exists, which makes it a bit faster.
   *
   * It’s safe to call this function from any thread.
   * An async event will be emitted on the loop thread.
   */
  void UnsafeSend() { Invoke(&uv_async_send, GetRaw()); }

  /**
   * Signal generated (on event loop thread) when the async event occurs.
   */
  wpi::util::sig::Signal<> wakeup;

 private:
  std::weak_ptr<Loop> m_loop;
};

}  // namespace wpi::net::uv

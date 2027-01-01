// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include <functional>
#include <memory>
#include <mutex>
#include <thread>
#include <tuple>
#include <utility>
#include <vector>

#include <uv.h>

#include "wpi/net/uv/Handle.hpp"
#include "wpi/net/uv/Loop.hpp"
#include "wpi/util/future.hpp"
#include "wpi/util/mutex.hpp"

namespace wpi::net::uv {

template <typename T>
class AsyncFunction;

/**
 * Function async handle.
 * Async handles allow the user to "wakeup" the event loop and have a function
 * called from another thread that returns a result to the calling thread.
 */
template <typename R, typename... T>
class AsyncFunction<R(T...)> final
    : public HandleImpl<AsyncFunction<R(T...)>, uv_async_t> {
  struct private_init {};

 public:
  AsyncFunction(const std::shared_ptr<Loop>& loop,
                std::function<void(wpi::util::promise<R>, T...)> func,
                const private_init&)
      : wakeup{std::move(func)}, m_loop{loop} {}
  ~AsyncFunction() noexcept override {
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
   * @param func wakeup function to be called (sets wakeup value); the function
   *             needs to return void, and its first parameter is the promise
   *             for the result.  If no value is set on the promise by the
   *             wakeup function, a default-constructed value is "returned".
   */
  static std::shared_ptr<AsyncFunction> Create(
      Loop& loop,
      std::function<void(wpi::util::promise<R>, T...)> func = nullptr) {
    return Create(loop.shared_from_this(), std::move(func));
  }

  /**
   * Create an async handle.
   *
   * @param loop Loop object where this handle runs.
   * @param func wakeup function to be called (sets wakeup value); the function
   *             needs to return void, and its first parameter is the promise
   *             for the result.  If no value is set on the promise by the
   *             wakeup function, a default-constructed value is "returned".
   */
  static std::shared_ptr<AsyncFunction> Create(
      const std::shared_ptr<Loop>& loop,
      std::function<void(wpi::util::promise<R>, T...)> func = nullptr) {
    if (loop->IsClosing()) {
      return nullptr;
    }
    auto h =
        std::make_shared<AsyncFunction>(loop, std::move(func), private_init{});
    int err =
        uv_async_init(loop->GetRaw(), h->GetRaw(), [](uv_async_t* handle) {
          auto& h = *static_cast<AsyncFunction*>(handle->data);
          {
            std::scoped_lock lock{h.m_mutex};
            if (h.m_params.empty()) {
              return;
            }
            h.m_batch.swap(h.m_params);
          }
          for (auto& request : h.m_batch) {
            if (h.wakeup) {
              std::apply(h.wakeup, std::move(request));
            }
          }
          h.m_batch.clear();
        });
    if (err < 0) {
      loop->ReportError(err);
      return nullptr;
    }
    h->Keep();
    return h;
  }

  /**
   * Close the handle and complete queued calls with default results.
   * The batch currently being dispatched continues to run.
   */
  void Close() noexcept override {
    // Destroy pending promises and arguments outside the lock. Their
    // continuations and destructors may call back into this handle.
    std::vector<Request> pending;
    {
      std::scoped_lock lock{m_mutex};
      m_accepting = false;
      pending.swap(m_params);
    }
    Handle::Close();
  }

  /**
   * Wakeup the event loop, call the async function, and return a future for
   * the result.
   *
   * It’s safe to call this function from any thread including the loop thread.
   * The async function will be called on the loop thread.
   *
   * Calls rejected during shutdown or still queued when the handle closes
   * return a default-constructed result. Keep the handle alive until the
   * returned future is destroyed.
   */
  template <typename... U>
  wpi::util::future<R> Call(U&&... u) {
    // An undelivered promise supplies the default result on destruction.
    auto p = m_promises.CreatePromise(m_promises.CreateRequest());
    auto result = p.get_future();

    auto loop = m_loop.lock();
    if (!loop || loop->IsClosing()) {
      return result;
    }
    if (loop->GetThreadId() == std::this_thread::get_id()) {
      // called from within the loop, just call the function directly
      if (!this->IsClosing()) {
        wakeup(std::move(p), std::forward<U>(u)...);
      }
      return result;
    }

    // Close() must wait for any in-flight send before closing the uv handle.
    std::scoped_lock lock{m_mutex};
    if (m_accepting) {
      m_params.emplace_back(std::move(p), std::forward<U>(u)...);
      this->Invoke(&uv_async_send, this->GetRaw());
    }
    return result;
  }

  template <typename... U>
  wpi::util::future<R> operator()(U&&... u) {
    return Call(std::forward<U>(u)...);
  }

  /**
   * Function called (on event loop thread) when the async is called.
   */
  std::function<void(wpi::util::promise<R>, T...)> wakeup;

 private:
  wpi::util::mutex m_mutex;
  bool m_accepting = true;
  wpi::util::PromiseFactory<R> m_promises;
  using Request = std::tuple<wpi::util::promise<R>, T...>;
  std::vector<Request> m_params;
  // Only the loop thread accesses this batch, including during callbacks.
  std::vector<Request> m_batch;
  std::weak_ptr<Loop> m_loop;
};

}  // namespace wpi::net::uv

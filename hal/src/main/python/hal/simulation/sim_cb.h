
#pragma once

#include <cstdint>
#include <functional>

class SimCB {
 public:
  SimCB(std::function<void(void)> fn, std::function<void(int32_t)> cancel)
      : m_fn(fn), m_cancel(cancel) {}

  void SetUID(int32_t uid) { m_uid = uid; }

  ~SimCB() { Cancel(); }

  // Concurrent callers must each drain active calls. The registry never
  // reuses UIDs, so repeated cancellation is safe.
  void Cancel() { m_cancel(m_uid); }

  std::function<void(void)> m_fn;

 private:
  int32_t m_uid = 0;
  std::function<void(int32_t)> m_cancel;
};

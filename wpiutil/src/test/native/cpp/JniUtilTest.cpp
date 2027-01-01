// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <jni.h>

#include <array>
#include <future>
#include <mutex>

#include <catch2/catch_test_macros.hpp>

#include "wpi/util/jni_util.hpp"
#include "wpi/util/mutex.hpp"

namespace {

template <typename T>
concept HasDynamicDirectBufferCreate = requires(JNIEnv* env, jobject bb) {
  wpi::util::java::JSpan<T>::Create(env, bb, 0, 0);
};

template <typename T>
concept HasFixedDirectBufferCreate = requires(JNIEnv* env, jobject bb) {
  wpi::util::java::JSpan<T, 3>::Create(env, bb, 0);
};

static_assert(HasDynamicDirectBufferCreate<const jbyte>);
static_assert(HasFixedDirectBufferCreate<const jbyte>);
static_assert(!HasDynamicDirectBufferCreate<const jdouble>);
static_assert(!HasFixedDirectBufferCreate<const jdouble>);

jlong gCapacity;
void* gAddress;

jlong JNICALL GetDirectBufferCapacity(JNIEnv*, jobject) {
  return gCapacity;
}

void* JNICALL GetDirectBufferAddress(JNIEnv*, jobject) {
  return gAddress;
}

class JNIEnvFixture {
 public:
  JNIEnvFixture() {
    m_functions.GetDirectBufferCapacity = GetDirectBufferCapacity;
    m_functions.GetDirectBufferAddress = GetDirectBufferAddress;
    m_env.functions = &m_functions;
  }

  JNIEnv* GetEnv() { return &m_env; }

 private:
  JNINativeInterface_ m_functions{};
  JNIEnv m_env{};
};

struct CallbackMessage {
  static inline JavaVM vm{};
  static inline JNIEnv env{};
  static inline _jobject global;
  static inline _jobject local;
  static inline int localRefs;

  static JavaVM* GetJVM() { return &vm; }
  static const char* GetName() { return "CallbackTest"; }

  void CallJava(JNIEnv*, jobject func, jmethodID) {
    CHECK(func == &local);
    CHECK(localRefs == 1);
    called = true;
    thread.Stop();
  }

  wpi::util::java::JCallbackThread<CallbackMessage>& thread;
  bool& called;
};

TEST_CASE("JCallbackThread acquires a local reference before unlocking",
          "[JCallbackThread]") {
  using Message = CallbackMessage;
  static JNIInvokeInterface_ vmFunctions{};
  vmFunctions.AttachCurrentThreadAsDaemon = [](JavaVM*, void** env, void*) {
    *env = &Message::env;
    return JNI_OK;
  };
  vmFunctions.DetachCurrentThread = [](JavaVM*) { return JNI_OK; };
  Message::vm.functions = &vmFunctions;

  static wpi::util::mutex* callbackMutex;
  static JNINativeInterface_ functions{};
  functions.NewLocalRef = [](JNIEnv*, jobject obj) -> jobject {
    CHECK(obj == &Message::global);
    // Only another thread can safely try to lock a mutex we already own.
    auto acquired = std::async(std::launch::async, [] {
      std::unique_lock lock{*callbackMutex, std::try_to_lock};
      return lock.owns_lock();
    });
    CHECK_FALSE(acquired.get());
    ++Message::localRefs;
    return &Message::local;
  };
  functions.DeleteLocalRef = [](JNIEnv*, jobject obj) {
    CHECK(obj == &Message::local);
    --Message::localRefs;
  };
  functions.ExceptionCheck = [](JNIEnv*) -> jboolean { return JNI_FALSE; };
  Message::env.functions = &functions;

  wpi::util::java::JCallbackThread<Message> thread;
  bool called = false;
  callbackMutex = &thread.m_mutex;
  thread.m_func = &Message::global;
  thread.m_queue.push({thread, called});
  thread.Main();
  callbackMutex = nullptr;
  CHECK(called);
  CHECK(Message::localRefs == 0);
}

TEST_CASE("JSpan creates a fixed extent direct buffer range", "[JSpan]") {
  JNIEnvFixture env;
  std::array<jbyte, 8> data{0, 1, 2, 3, 4, 5, 6, 7};
  gCapacity = data.size();
  gAddress = data.data();

  auto result = wpi::util::java::JSpan<const jbyte, 3>::Create(
      env.GetEnv(), reinterpret_cast<jobject>(data.data()), 2);

  REQUIRE(result);
  CHECK(result->data() == data.data() + 2);
  CHECK(result->size() == 3);
  CHECK((*result)[0] == 2);
  CHECK((*result)[2] == 4);
}

TEST_CASE("JSpan rejects an out of bounds fixed extent direct buffer range",
          "[JSpan]") {
  JNIEnvFixture env;
  std::array<jbyte, 8> data{};
  gCapacity = data.size();
  gAddress = data.data();

  auto result = wpi::util::java::JSpan<const jbyte, 3>::Create(
      env.GetEnv(), reinterpret_cast<jobject>(data.data()), 6);

  REQUIRE_FALSE(result);
  CHECK(
      result.error() ==
      wpi::util::java::JSpan<const jbyte, 3>::DirectBufferError::OUT_OF_BOUNDS);
}

}  // namespace

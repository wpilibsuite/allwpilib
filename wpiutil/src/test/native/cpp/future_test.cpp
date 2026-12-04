// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/future.hpp"

#include <memory>
#include <type_traits>
#include <utility>

#include <catch2/catch_template_test_macros.hpp>
#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <catch2/matchers/catch_matchers_range_equals.hpp>
#include <catch2/matchers/catch_matchers_vector.hpp>

namespace wpi::util {

TEMPLATE_TEST_CASE("FutureTest DiscardCompleted", "[wpiutil]", void,
                   std::shared_ptr<int>) {
  PromiseFactory<TestType> factory;
  for (int i = 0; i < 1000; ++i) {
    auto request = factory.CreateRequest();
    std::weak_ptr<int> value;
    {
      auto result = factory.CreateFuture(request);
      if constexpr (std::is_void_v<TestType>) {
        factory.SetValue(request);
      } else {
        auto owned = std::make_shared<int>(i);
        value = owned;
        factory.SetValue(request, std::move(owned));
      }
      result.wait();
      REQUIRE(factory.IsReady(request));
    }
    CHECK_FALSE(factory.IsReady(request));
    CHECK(value.expired());
  }
}

TEMPLATE_TEST_CASE("FutureTest DiscardPending", "[wpiutil]", void, int) {
  PromiseFactory<TestType> factory;
  auto request = factory.CreateRequest();
  {
    auto result = factory.CreateFuture(request);
  }
  if constexpr (std::is_void_v<TestType>) {
    factory.SetValue(request);
  } else {
    factory.SetValue(request, 42);
  }
  CHECK_FALSE(factory.IsReady(request));
}

TEST_CASE("FutureTest DiscardReadyValue", "[wpiutil]") {
  PromiseFactory<std::shared_ptr<int>> factory;
  auto owned = std::make_shared<int>(42);
  std::weak_ptr<int> value = owned;
  {
    auto result = factory.MakeReadyFuture(std::move(owned));
    REQUIRE_FALSE(value.expired());
  }
  CHECK(value.expired());
}

TEST_CASE("FutureTest DiscardValueOutsideLock", "[wpiutil]") {
  PromiseFactory<std::shared_ptr<int>> factory;
  auto request = factory.CreateRequest();
  bool deleted = false;
  {
    auto result = factory.CreateFuture(request);
    factory.SetValue(request,
                     std::shared_ptr<int>{new int{42}, [&](int* value) {
                                            deleted = !factory.IsReady(request);
                                            delete value;
                                          }});
    result.wait();
  }
  CHECK(deleted);
}

TEMPLATE_TEST_CASE("FutureTest MoveAssignmentDiscards", "[wpiutil]", void,
                   int) {
  PromiseFactory<TestType> factory;
  auto first = factory.CreateRequest();
  auto second = factory.CreateRequest();
  auto result = factory.CreateFuture(first);
  auto replacement = factory.CreateFuture(second);
  auto complete = [&](uint64_t request) {
    if constexpr (std::is_void_v<TestType>) {
      factory.SetValue(request);
    } else {
      factory.SetValue(request, 42);
    }
  };
  SECTION("pending") {
    result = std::move(replacement);
    complete(first);
  }
  SECTION("completed") {
    complete(first);
    result = std::move(replacement);
  }
  CHECK_FALSE(factory.IsReady(first));
  CHECK_FALSE(replacement.valid());
  complete(second);
  REQUIRE(result.is_ready());
  result.get();
  CHECK_FALSE(factory.IsReady(second));
}

TEST_CASE("FutureTest Then", "[wpiutil]") {
  promise<bool> inPromise;
  future<int> outFuture =
      inPromise.get_future().then([](bool v) { return v ? 5 : 6; });

  inPromise.set_value(true);
  REQUIRE(outFuture.get() == 5);
}

TEST_CASE("FutureTest ThenSame", "[wpiutil]") {
  promise<bool> inPromise;
  future<bool> outFuture =
      inPromise.get_future().then([](bool v) { return !v; });

  inPromise.set_value(true);
  REQUIRE(outFuture.get() == false);
}

TEST_CASE("FutureTest ThenFromVoid", "[wpiutil]") {
  promise<void> inPromise;
  future<int> outFuture = inPromise.get_future().then([] { return 5; });

  inPromise.set_value();
  REQUIRE(outFuture.get() == 5);
}

TEST_CASE("FutureTest ThenToVoid", "[wpiutil]") {
  promise<bool> inPromise;
  future<void> outFuture = inPromise.get_future().then([](bool v) {});

  inPromise.set_value(true);
  REQUIRE(outFuture.is_ready());
}

TEST_CASE("FutureTest ThenVoidVoid", "[wpiutil]") {
  promise<void> inPromise;
  future<void> outFuture = inPromise.get_future().then([] {});

  inPromise.set_value();
  REQUIRE(outFuture.is_ready());
}

TEST_CASE("FutureTest Implicit", "[wpiutil]") {
  promise<bool> inPromise;
  future<int> outFuture = inPromise.get_future();

  inPromise.set_value(true);
  REQUIRE(outFuture.get() == 1);
}

TEST_CASE("FutureTest MoveSame", "[wpiutil]") {
  promise<bool> inPromise;
  future<bool> outFuture1 = inPromise.get_future();
  future<bool> outFuture(std::move(outFuture1));

  inPromise.set_value(true);
  REQUIRE(outFuture.get() == true);
}

TEST_CASE("FutureTest MoveVoid", "[wpiutil]") {
  promise<void> inPromise;
  future<void> outFuture1 = inPromise.get_future();
  future<void> outFuture(std::move(outFuture1));

  inPromise.set_value();
  REQUIRE(outFuture.is_ready());
}

}  // namespace wpi::util

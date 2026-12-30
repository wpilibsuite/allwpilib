// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/nt/NetworkTable.hpp"

#include <chrono>
#include <future>
#include <memory>
#include <semaphore>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "InstanceImpl.hpp"
#undef INFO
#undef WARN

#include <catch2/catch_test_macros.hpp>

#include "TestPrinters.hpp"
#include "wpi/nt/NetworkTableInstance.hpp"

TEST_CASE("NetworkTableTest BasenameKey", "[ntcore][network-table]") {
  CHECK("simple" == wpi::nt::NetworkTable::BasenameKey("simple"));
  CHECK("simple" == wpi::nt::NetworkTable::BasenameKey("one/two/many/simple"));
  CHECK("simple" ==
        wpi::nt::NetworkTable::BasenameKey("//////an/////awful/key////simple"));
}

TEST_CASE("NetworkTableTest NormalizeKeySlash", "[ntcore][network-table]") {
  CHECK("/" == wpi::nt::NetworkTable::NormalizeKey("///"));
  CHECK("/no/normal/req" ==
        wpi::nt::NetworkTable::NormalizeKey("/no/normal/req"));
  CHECK("/no/leading/slash" ==
        wpi::nt::NetworkTable::NormalizeKey("no/leading/slash"));
  CHECK("/what/an/awful/key/" == wpi::nt::NetworkTable::NormalizeKey(
                                     "//////what////an/awful/////key///"));
}

TEST_CASE("NetworkTableTest NormalizeKeyNoSlash", "[ntcore][network-table]") {
  CHECK("a" == wpi::nt::NetworkTable::NormalizeKey("a", false));
  CHECK("a" == wpi::nt::NetworkTable::NormalizeKey("///a", false));
  CHECK("leading/slash" ==
        wpi::nt::NetworkTable::NormalizeKey("/leading/slash", false));
  CHECK("no/leading/slash" ==
        wpi::nt::NetworkTable::NormalizeKey("no/leading/slash", false));
  CHECK("what/an/awful/key/" ==
        wpi::nt::NetworkTable::NormalizeKey("//////what////an/awful/////key///",
                                            false));
}

TEST_CASE("NetworkTableTest GetHierarchyEmpty", "[ntcore][network-table]") {
  std::vector<std::string> expected{"/"};
  REQUIRE(expected == wpi::nt::NetworkTable::GetHierarchy(""));
}

TEST_CASE("NetworkTableTest GetHierarchyRoot", "[ntcore][network-table]") {
  std::vector<std::string> expected{"/"};
  REQUIRE(expected == wpi::nt::NetworkTable::GetHierarchy("/"));
}

TEST_CASE("NetworkTableTest GetHierarchyNormal", "[ntcore][network-table]") {
  std::vector<std::string> expected{"/", "/foo", "/foo/bar", "/foo/bar/baz"};
  REQUIRE(expected == wpi::nt::NetworkTable::GetHierarchy("/foo/bar/baz"));
}

TEST_CASE("NetworkTableTest GetHierarchyTrailingSlash",
          "[ntcore][network-table]") {
  std::vector<std::string> expected{"/", "/foo", "/foo/bar", "/foo/bar/"};
  REQUIRE(expected == wpi::nt::NetworkTable::GetHierarchy("/foo/bar/"));
}

TEST_CASE("NetworkTableTest ContainsKey", "[ntcore][network-table]") {
  auto inst = wpi::nt::NetworkTableInstance::Create();
  auto nt = inst.GetTable("containskey");
  REQUIRE_FALSE(nt->ContainsKey("testkey"));
  nt->PutNumber("testkey", 5);
  REQUIRE(nt->ContainsKey("testkey"));
  REQUIRE(inst.GetEntry("/containskey/testkey").Exists());
  REQUIRE_FALSE(inst.GetEntry("containskey/testkey").Exists());
  wpi::nt::NetworkTableInstance::Destroy(inst);
}

TEST_CASE("NetworkTableTest LeadingSlash", "[ntcore][network-table]") {
  auto inst = wpi::nt::NetworkTableInstance::Create();
  auto nt = inst.GetTable("leadingslash");
  auto nt2 = inst.GetTable("/leadingslash");
  REQUIRE_FALSE(nt->ContainsKey("testkey"));
  nt2->PutNumber("testkey", 5);
  REQUIRE(nt->ContainsKey("testkey"));
  REQUIRE(inst.GetEntry("/leadingslash/testkey").Exists());
  wpi::nt::NetworkTableInstance::Destroy(inst);
}

TEST_CASE("NetworkTableTest EmptyOrNoSlash", "[ntcore][network-table]") {
  auto inst = wpi::nt::NetworkTableInstance::Create();
  auto nt = inst.GetTable("/");
  auto nt2 = inst.GetTable("");
  REQUIRE_FALSE(nt->ContainsKey("testkey"));
  nt2->PutNumber("testkey", 5);
  REQUIRE(nt->ContainsKey("testkey"));
  REQUIRE(inst.GetEntry("/testkey").Exists());
  wpi::nt::NetworkTableInstance::Destroy(inst);
}

TEST_CASE("NetworkTableTest ResetInstance", "[ntcore][network-table]") {
  auto inst = wpi::nt::NetworkTableInstance::Create();
  auto nt = inst.GetTable("containskey");
  REQUIRE_FALSE(nt->ContainsKey("testkey"));
  nt->PutNumber("testkey", 5);
  REQUIRE(nt->ContainsKey("testkey"));
  REQUIRE(inst.GetEntry("/containskey/testkey").Exists());
  wpi::nt::ResetInstance(inst.GetHandle());
  REQUIRE_FALSE(nt->ContainsKey("testkey"));
  wpi::nt::NetworkTableInstance::Destroy(inst);
}

namespace wpi::nt {

class InstanceResetTest {
 protected:
  ~InstanceResetTest() { NetworkTableInstance::Destroy(inst); }

  static bool WaitUntil(auto ready) {
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{2};
    while (!ready()) {
      if (std::chrono::steady_clock::now() >= deadline) {
        return false;
      }
      std::this_thread::yield();
    }
    return true;
  }

  // Queue work ahead of loop shutdown. Don't keep the network alive while
  // waiting for reset to drop its last reference and enter the destructor.
  void ResetWithPendingCallback(auto network, auto callback,
                                auto duringShutdown) {
    using namespace std::chrono_literals;
    REQUIRE(network);
    std::weak_ptr<void> lifetime = network;
    network->m_loopRunner.ExecAsync([this, callback](auto&) {
      if (resume.try_acquire_for(5s)) {
        callback();
        completed = true;
      }
    });
    network.reset();

    auto resetter =
        std::async(std::launch::async, ResetInstance, inst.GetHandle());
    bool stopping = WaitUntil([&] { return lifetime.expired(); });
    if (stopping) {
      // Probe the callback's lock before releasing it. If reset holds the
      // lock, the loop times out instead of deadlocking the test.
      inst.GetServerTimeOffset();
      duringShutdown();
    }
    resume.release();
    resetter.get();

    REQUIRE(stopping);
    REQUIRE(completed);
    CHECK(inst.GetNetworkMode() == NT_NET_MODE_NONE);
    CHECK_FALSE(inst.GetServerTimeOffset());
    CHECK_FALSE(impl->GetClient());
    CHECK_FALSE(impl->GetServer());
  }

  void ResetDuringTimeSync(auto duringShutdown) {
    inst.StartClient("reset");
    auto client = std::static_pointer_cast<NetworkClient>(impl->GetClient());
    REQUIRE(client);
    auto update = client->m_timeSyncUpdated;
    ResetWithPendingCallback(
        std::move(client), [=] { update(42, 1, true); }, duringShutdown);
  }

  NetworkTableInstance inst = NetworkTableInstance::Create();
  InstanceImpl* impl = InstanceImpl::GetHandle(inst.GetHandle());
  std::binary_semaphore resume{0};
  bool completed = false;
};

TEST_CASE_METHOD(InstanceResetTest, "ResetInstance allows pending callbacks",
                 "[ntcore][network-table]") {
  SECTION("server") {
    inst.StartServer({.persistFilename = "", .port = 0});
    // Let initialization finish, then take the same lock from a callback
    // whose timing and timeout we control.
    REQUIRE(WaitUntil(
        [&] { return (inst.GetNetworkMode() & NT_NET_MODE_STARTING) == 0; }));
    ResetWithPendingCallback(
        impl->GetServer(), [&] { inst.GetServerTimeOffset(); }, [] {});
  }
  SECTION("client") {
    ResetDuringTimeSync([] {});
  }
  inst.StartLocal();
  CHECK(inst.GetNetworkMode() == NT_NET_MODE_LOCAL);
}

TEST_CASE_METHOD(InstanceResetTest, "ResetInstance rejects concurrent starts",
                 "[ntcore][network-table]") {
  ResetDuringTimeSync([&] {
    SECTION("client") {
      inst.StartClient("restart");
    }
    SECTION("server") {
      inst.StartServer({.persistFilename = "", .port = 0});
    }
    SECTION("local") {
      inst.StartLocal();
    }
    CHECK(inst.GetNetworkMode() == NT_NET_MODE_NONE);
  });
  inst.StartClient("after-reset");
  CHECK(inst.GetNetworkMode() == NT_NET_MODE_CLIENT);
  inst.StopClient();
  CHECK_FALSE(impl->GetClient());
}

TEST_CASE_METHOD(InstanceResetTest,
                 "ResetInstance waits for a concurrent reset",
                 "[ntcore][network-table]") {
  using namespace std::chrono_literals;
  auto entry = inst.GetEntry("/before");
  REQUIRE(entry.SetDouble(42));

  std::binary_semaphore started{0};
  std::future<bool> second;
  ResetDuringTimeSync([&] {
    // The first reset is waiting for the client loop and still owns the entry.
    CHECK(entry.Exists());
    second = std::async(std::launch::async, [&] {
      started.release();
      ResetInstance(inst.GetHandle());
      return entry.Exists();
    });
    CHECK(started.try_acquire_for(2s));
    CHECK(second.wait_for(100ms) == std::future_status::timeout);
  });

  CHECK_FALSE(second.get());
  inst.StartLocal();
  CHECK(inst.GetNetworkMode() == NT_NET_MODE_LOCAL);
}

}  // namespace wpi::nt

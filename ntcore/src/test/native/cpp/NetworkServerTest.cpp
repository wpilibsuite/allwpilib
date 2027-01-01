// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include <chrono>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>

#include <catch2/catch_message.hpp>
#include <catch2/catch_test_macros.hpp>

#include "wpi/nt/IntegerTopic.hpp"
#include "wpi/nt/NetworkTableInstance.hpp"

// Valid persistent JSON containing a single persistent integer topic.
static constexpr const char* PERSISTENT_JSON = R"([
  {
    "name": "/test/persistent_value",
    "type": "int",
    "value": 42,
    "properties": {"persistent": true}
  }
])";

static constexpr unsigned int RESTORE_BACKUP_PORT = 10040;
static constexpr unsigned int NORMAL_LOAD_PORT = 10041;
static constexpr unsigned int ORIGINAL_OVER_BACKUP_PORT = 10042;
static constexpr unsigned int NO_FILE_PORT = 10043;

class NetworkServerPersistentTest {
 public:
  NetworkServerPersistentTest() {
    // Create a unique temp directory for each test
    m_tempDir =
        std::filesystem::temp_directory_path() /
        ("ntcore_test_" +
         std::to_string(
             std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(m_tempDir);
    m_persistFile = (m_tempDir / "test_persistent.json").string();
  }

  ~NetworkServerPersistentTest() {
    std::error_code ec;
    std::filesystem::remove_all(m_tempDir, ec);
  }

 protected:
  // Write content to a file.
  static void WriteFile(const std::string& path, const std::string& content) {
    std::ofstream os{path};
    UNSCOPED_INFO("Failed to create file: " << path);
    REQUIRE(os.is_open());
    os << content;
  }

  // Wait for the server to finish initializing.  Returns true if a topic with
  // the given name was seen before the timeout expired.
  bool WaitForTopic(wpi::nt::NetworkTableInstance& inst, std::string_view name,
                    std::chrono::milliseconds timeout = std::chrono::seconds{
                        30}) {
    auto deadline = std::chrono::steady_clock::now() + timeout;
    while (std::chrono::steady_clock::now() < deadline) {
      auto infos = inst.GetTopicInfo(name);
      if (!infos.empty()) {
        return true;
      }
      std::this_thread::sleep_for(std::chrono::milliseconds{50});
    }
    return false;
  }

  std::filesystem::path m_tempDir;
  std::string m_persistFile;
};

// Verify that LoadPersistent restores from the .bck backup file when the
// original persistent file is missing.  This simulates SavePersistent being
// interrupted after renaming the original file to .bck but before the
// temporary file has been renamed to the original filename.
TEST_CASE_METHOD(NetworkServerPersistentTest,
                 "NetworkServerPersistentTest "
                 "LoadPersistentRestoresFromBackupWhenOriginalMissing",
                 "[ntcore][network-server]") {
  // Set up "interrupted" state: only .bck file exists, no original.
  std::string backupFile = m_persistFile + ".bck";
  WriteFile(backupFile, PERSISTENT_JSON);
  REQUIRE(std::filesystem::exists(backupFile));
  REQUIRE_FALSE(std::filesystem::exists(m_persistFile));

  // Start a server that references the (missing) persistent file.
  // Subscribe BEFORE starting the server so the server's local client has a
  // matching subscriber when persistent topics are announced.
  auto inst = wpi::nt::NetworkTableInstance::Create();
  wpi::nt::IntegerSubscriber sub =
      inst.GetIntegerTopic("/test/persistent_value").Subscribe(0);
  inst.StartServer({.persistFilename = m_persistFile,
                    .listenAddress = "127.0.0.1",
                    .port = RESTORE_BACKUP_PORT});

  // Wait for the persistent topic to appear.
  UNSCOPED_INFO("LoadPersistent did not restore from the .bck backup file");
  CHECK(WaitForTopic(inst, "/test/persistent_value"));

  // Also verify the value is correct.
  CHECK(sub.Get() == 42);

  // The .bck should have been renamed to the original filename.
  CHECK(std::filesystem::exists(m_persistFile));

  inst.StopServer();
  wpi::nt::NetworkTableInstance::Destroy(inst);
}

// Verify that LoadPersistent works normally when the original persistent file
// is present (no interruption scenario).
TEST_CASE_METHOD(NetworkServerPersistentTest,
                 "NetworkServerPersistentTest LoadPersistentNormalLoad",
                 "[ntcore][network-server]") {
  // Write the persistent file directly (no backup).
  WriteFile(m_persistFile, PERSISTENT_JSON);
  REQUIRE(std::filesystem::exists(m_persistFile));

  auto inst = wpi::nt::NetworkTableInstance::Create();
  wpi::nt::IntegerSubscriber sub =
      inst.GetIntegerTopic("/test/persistent_value").Subscribe(0);
  inst.StartServer({.persistFilename = m_persistFile,
                    .listenAddress = "127.0.0.1",
                    .port = NORMAL_LOAD_PORT});

  UNSCOPED_INFO("LoadPersistent did not load the persistent file");
  CHECK(WaitForTopic(inst, "/test/persistent_value"));

  CHECK(sub.Get() == 42);

  inst.StopServer();
  wpi::nt::NetworkTableInstance::Destroy(inst);
}

// Verify that when both the original file and .bck exist, the original file
// takes precedence (the backup is not used).
TEST_CASE_METHOD(
    NetworkServerPersistentTest,
    "NetworkServerPersistentTest LoadPersistentPrefersOriginalOverBackup",
    "[ntcore][network-server]") {
  // Original file with value 100.
  static constexpr const char* ORIGINAL_JSON = R"([
  {
    "name": "/test/persistent_value",
    "type": "int",
    "value": 100,
    "properties": {"persistent": true}
  }
])";

  // Backup file with a different value (42).
  WriteFile(m_persistFile, ORIGINAL_JSON);
  WriteFile(m_persistFile + ".bck", PERSISTENT_JSON);
  REQUIRE(std::filesystem::exists(m_persistFile));
  REQUIRE(std::filesystem::exists(m_persistFile + ".bck"));

  auto inst = wpi::nt::NetworkTableInstance::Create();
  wpi::nt::IntegerSubscriber sub =
      inst.GetIntegerTopic("/test/persistent_value").Subscribe(0);
  inst.StartServer({.persistFilename = m_persistFile,
                    .listenAddress = "127.0.0.1",
                    .port = ORIGINAL_OVER_BACKUP_PORT});

  UNSCOPED_INFO("LoadPersistent did not load any persistent file");
  CHECK(WaitForTopic(inst, "/test/persistent_value"));

  // The value should come from the original (100), not the backup (42).
  CHECK(sub.Get() == 100);

  inst.StopServer();
  wpi::nt::NetworkTableInstance::Destroy(inst);
}

// Verify that LoadPersistent handles a missing persistent file and no backup
// gracefully (no crash, no topics loaded).
TEST_CASE_METHOD(NetworkServerPersistentTest,
                 "NetworkServerPersistentTest LoadPersistentNoFile",
                 "[ntcore][network-server]") {
  REQUIRE_FALSE(std::filesystem::exists(m_persistFile));
  REQUIRE_FALSE(std::filesystem::exists(m_persistFile + ".bck"));

  auto inst = wpi::nt::NetworkTableInstance::Create();
  inst.StartServer({.persistFilename = m_persistFile,
                    .listenAddress = "127.0.0.1",
                    .port = NO_FILE_PORT});

  // Absence is meaningful only after the server has finished loading.
  auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds{30};
  while (inst.GetNetworkMode() & NT_NET_MODE_STARTING) {
    REQUIRE(std::chrono::steady_clock::now() < deadline);
    std::this_thread::sleep_for(std::chrono::milliseconds{10});
  }
  REQUIRE((inst.GetNetworkMode() & NT_NET_MODE_SERVER) != 0);

  // No persistent topics should exist.
  auto infos = inst.GetTopicInfo("/test/persistent_value");
  CHECK(infos.empty());

  inst.StopServer();
  wpi::nt::NetworkTableInstance::Destroy(inst);
}

// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "wpi/util/protobuf/ProtobufMessageDatabase.hpp"

#include <barrier>
#include <future>

#include <catch2/catch_test_macros.hpp>

#include "wpiutil_test.npb.h"

TEST_CASE("ProtobufMessageDatabaseTest ConcurrentFirstUse",
          "[wpiutil][proto]") {
  auto descriptor = wpi_proto_TestProtoInner::file_descriptor();
  std::barrier syncPoint{2};
  auto load = [&] {
    // Exercise both pool creation and the first descriptor parse in parallel.
    syncPoint.arrive_and_wait();
    wpi::util::ProtobufMessageDatabase db;
    syncPoint.arrive_and_wait();
    return db.Add(descriptor.file_descriptor) &&
           db.Find("wpi.proto.TestProtoInner");
  };

  auto other = std::async(std::launch::async, load);
  CHECK(load());
  CHECK(other.get());
}

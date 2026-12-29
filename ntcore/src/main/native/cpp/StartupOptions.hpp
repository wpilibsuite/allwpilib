// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#pragma once

#include "wpi/nt/ntcore_c.h"
#include "wpi/nt/ntcore_cpp.hpp"
#include "wpi/util/string.hpp"

namespace wpi::nt::detail {

static ServerOptions ReadServerOptions(const NT_ServerOptions* in) {
  ServerOptions out;
  if (!in || in->structVersion == 0 ||
      in->structVersion > NT_SERVER_OPTIONS_VERSION) {
    return out;
  }
  if (in->persistFilename) {
    out.persistFilename = wpi::util::to_string_view(in->persistFilename);
  }
  if (in->listenAddress) {
    out.listenAddress = wpi::util::to_string_view(in->listenAddress);
  }
  if (in->mdnsService) {
    out.mdnsService = wpi::util::to_string_view(in->mdnsService);
  }
  out.port = in->port;
  return out;
}

}  // namespace wpi::nt::detail

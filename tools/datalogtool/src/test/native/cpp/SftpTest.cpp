// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

#include "Sftp.hpp"

#include <catch2/catch_test_macros.hpp>

TEST_CASE("SFTP identifies directories by their permission bits",
          "[datalogtool]") {
  sftp::DirectoryEntry entry;
  entry.attrs.permissions = LIBSSH2_SFTP_S_IFDIR | 0755;
  CHECK_FALSE(entry.IsDirectory());

  entry.attrs.flags = LIBSSH2_SFTP_ATTR_PERMISSIONS | LIBSSH2_SFTP_ATTR_SIZE;
  CHECK(entry.IsDirectory());
  CHECK_FALSE(entry.IsRegularFileWithSize());
}

TEST_CASE("SFTP requires a regular file and a reported size for downloads",
          "[datalogtool]") {
  sftp::DirectoryEntry entry;
  entry.attrs.permissions = LIBSSH2_SFTP_S_IFREG | 0644;
  entry.attrs.flags = LIBSSH2_SFTP_ATTR_SIZE;
  CHECK_FALSE(entry.IsRegularFileWithSize());
  entry.attrs.flags = LIBSSH2_SFTP_ATTR_PERMISSIONS;
  CHECK_FALSE(entry.IsRegularFileWithSize());

  entry.attrs.flags |= LIBSSH2_SFTP_ATTR_SIZE;
  entry.attrs.filesize = 0;
  CHECK(entry.IsRegularFileWithSize());
  CHECK_FALSE(entry.IsDirectory());

  entry.attrs.permissions = LIBSSH2_SFTP_S_IFLNK | 0777;
  CHECK_FALSE(entry.IsRegularFileWithSize());
}

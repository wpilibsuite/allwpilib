// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Objects;

/** Shared {@code .fmap} field map for {@link Limelight#setSharedMap(FieldMap)}. */
public final class FieldMap {
  final String contents;
  private final int byteLength;

  private FieldMap(String contents, int byteLength) {
    this.contents = contents;
    this.byteLength = byteLength;
  }

  /**
   * Wraps {@code .fmap} contents, validating against {@link Limelight#MAX_SHARED_MAP_BYTES}.
   *
   * @param contents The {@code .fmap} field map file contents.
   * @return The wrapped field map.
   * @throws NullPointerException if {@code contents} is null.
   * @throws IllegalArgumentException if {@code contents} is empty or larger than {@link
   *     Limelight#MAX_SHARED_MAP_BYTES} bytes.
   */
  public static FieldMap fromString(String contents) {
    Objects.requireNonNull(contents, "contents");
    if (contents.isEmpty()) {
      throw new IllegalArgumentException("Field map contents must not be empty");
    }
    int length = contents.getBytes(StandardCharsets.UTF_8).length;
    if (length > Limelight.MAX_SHARED_MAP_BYTES) {
      throw new IllegalArgumentException(
          "Field map exceeds " + Limelight.MAX_SHARED_MAP_BYTES + " bytes");
    }
    return new FieldMap(contents, length);
  }

  /**
   * Loads an {@code .fmap} file relative to the robot deploy directory (adds {@code .fmap} if
   * omitted).
   *
   * @param deployRelativePath Relative path in the deploy directory.
   * @return Loaded field map.
   * @throws NullPointerException if {@code deployRelativePath} is null.
   * @throws IllegalArgumentException if the path is empty or absolute, or the file is empty or
   *     larger than {@link Limelight#MAX_SHARED_MAP_BYTES} bytes.
   * @throws IOException if the file cannot be read.
   */
  public static FieldMap fromDeployDirectory(String deployRelativePath) throws IOException {
    return fromString(
        Limelight.readDeployFile(
            deployRelativePath, ".fmap", Limelight.MAX_SHARED_MAP_BYTES, "field map"));
  }

  /**
   * Returns the field map file contents.
   *
   * @return The file contents that will be published.
   */
  public String getContents() {
    return contents;
  }

  /**
   * Returns the field map's size in UTF-8 bytes.
   *
   * @return The field map's size in bytes.
   */
  public int getSizeBytes() {
    return byteLength;
  }
}

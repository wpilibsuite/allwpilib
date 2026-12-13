// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import java.nio.charset.StandardCharsets;
import java.nio.file.Path;

/** Shared {@code .fmap} field map for {@link Limelight#setSharedMap(FieldMap)}. */
public final class FieldMap {
  final String contents;
  private final int byteLength;
  private final LoadStatus status;

  private FieldMap(String contents, int byteLength, LoadStatus status) {
    this.contents = contents;
    this.byteLength = byteLength;
    this.status = status;
  }

  /**
   * Wraps .fmap contents. Checks the {@link Limelight#MAX_SHARED_MAP_BYTES} size cap one time.
   *
   * @param contents The .fmap field map file contents
   * @return The wrapped field map. Not valid when null, empty, or too large
   */
  public static FieldMap fromString(String contents) {
    if (contents == null || contents.isEmpty()) {
      Limelight.reportWarning("Limelight - field map rejected: no contents");
      return new FieldMap(null, 0, LoadStatus.NO_CONTENTS);
    }
    int length = contents.getBytes(StandardCharsets.UTF_8).length;
    if (length > Limelight.MAX_SHARED_MAP_BYTES) {
      Limelight.reportWarning(
          "Limelight - field map rejected: larger than "
              + Limelight.MAX_SHARED_MAP_BYTES
              + " bytes");
      return new FieldMap(null, 0, LoadStatus.TOO_LARGE);
    }
    return new FieldMap(contents, length, LoadStatus.OK);
  }

  /**
   * Loads an {@code .fmap} file relative to the robot deploy directory (adds {@code .fmap} if
   * omitted).
   *
   * @param deployRelativePath Relative path in the deploy directory.
   * @return Loaded field map.
   */
  public static FieldMap fromDeployDirectory(String deployRelativePath) {
    if (deployRelativePath == null || deployRelativePath.isEmpty()) {
      Limelight.reportWarning("Limelight - no field map file name given");
      return new FieldMap(null, 0, LoadStatus.NO_CONTENTS);
    }
    Path path = Limelight.deployPath(deployRelativePath, ".fmap", "field map");
    if (Limelight.isFileTooLarge(path, Limelight.MAX_SHARED_MAP_BYTES)) {
      Limelight.reportWarning(
          "Limelight - field map rejected: larger than "
              + Limelight.MAX_SHARED_MAP_BYTES
              + " bytes");
      return new FieldMap(null, 0, LoadStatus.TOO_LARGE);
    }
    String contents = Limelight.readFileForNT(path, "field map");
    if (contents == null) {
      return new FieldMap(null, 0, LoadStatus.READ_FAILED);
    }
    return fromString(contents);
  }

  /**
   * Returns true if this holds a usable field map.
   *
   * @return True if this holds a usable field map
   */
  public boolean isValid() {
    return status == LoadStatus.OK;
  }

  /**
   * Returns why this field map is or is not usable.
   *
   * @return Why this field map is or is not usable
   */
  public LoadStatus getLoadStatus() {
    return status;
  }

  /**
   * Returns the field map file contents, or an empty string when this instance is not valid.
   *
   * @return The file contents that will be published
   */
  public String getContents() {
    return contents == null ? "" : contents;
  }

  /**
   * Returns the field map's size in bytes, or 0 when invalid.
   *
   * @return The field map's size in bytes, or 0 when invalid
   */
  public int getSizeBytes() {
    return byteLength;
  }
}

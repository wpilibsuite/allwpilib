// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import java.nio.charset.StandardCharsets;
import java.nio.file.Path;

/**
 * {@code .vpr} pipeline override for {@link
 * Limelight#setPipelineConfigurationOverride(PipelineConfiguration)}.
 */
public final class PipelineConfiguration {
  final String contents;
  private final int byteLength;
  private final LoadStatus status;

  private PipelineConfiguration(String contents, int byteLength, LoadStatus status) {
    this.contents = contents;
    this.byteLength = byteLength;
    this.status = status;
  }

  /**
   * Wraps .vpr contents. Checks the {@link Limelight#MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES}
   * size cap one time.
   *
   * @param contents The .vpr pipeline file contents
   * @return The wrapped configuration. Not valid when null, empty, or too large
   */
  public static PipelineConfiguration fromString(String contents) {
    if (contents == null || contents.isEmpty()) {
      Limelight.reportWarning("Limelight - pipeline configuration rejected: no contents");
      return new PipelineConfiguration(null, 0, LoadStatus.NO_CONTENTS);
    }
    int length = contents.getBytes(StandardCharsets.UTF_8).length;
    if (length > Limelight.MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES) {
      Limelight.reportWarning(
          "Limelight - pipeline configuration rejected: larger than "
              + Limelight.MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES
              + " bytes");
      return new PipelineConfiguration(null, 0, LoadStatus.TOO_LARGE);
    }
    return new PipelineConfiguration(contents, length, LoadStatus.OK);
  }

  /**
   * Loads a {@code .vpr} file relative to the robot deploy directory (adds {@code .vpr} if
   * omitted).
   *
   * @param deployRelativePath Relative path in the deploy directory.
   * @return Loaded pipeline configuration.
   */
  public static PipelineConfiguration fromDeployDirectory(String deployRelativePath) {
    if (deployRelativePath == null || deployRelativePath.isEmpty()) {
      Limelight.reportWarning("Limelight - no pipeline configuration file name given");
      return new PipelineConfiguration(null, 0, LoadStatus.NO_CONTENTS);
    }
    Path path = Limelight.deployPath(deployRelativePath, ".vpr", "pipeline configuration");
    if (Limelight.isFileTooLarge(path, Limelight.MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES)) {
      Limelight.reportWarning(
          "Limelight - pipeline configuration rejected: larger than "
              + Limelight.MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES
              + " bytes");
      return new PipelineConfiguration(null, 0, LoadStatus.TOO_LARGE);
    }
    String contents = Limelight.readFileForNT(path, "pipeline configuration");
    if (contents == null) {
      return new PipelineConfiguration(null, 0, LoadStatus.READ_FAILED);
    }
    return fromString(contents);
  }

  /**
   * Returns true if this holds a usable configuration.
   *
   * @return True if this holds a usable configuration
   */
  public boolean isValid() {
    return status == LoadStatus.OK;
  }

  /**
   * Returns why this configuration is or is not usable.
   *
   * @return Why this configuration is or is not usable
   */
  public LoadStatus getLoadStatus() {
    return status;
  }

  /**
   * Returns the pipeline configuration file contents, or an empty string when this instance is not
   * valid.
   *
   * @return The file contents that will be published
   */
  public String getContents() {
    return contents == null ? "" : contents;
  }

  /**
   * Returns the configuration's size in bytes, or 0 when invalid.
   *
   * @return The configuration's size in bytes, or 0 when invalid
   */
  public int getSizeBytes() {
    return byteLength;
  }
}

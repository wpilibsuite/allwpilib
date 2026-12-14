// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.Objects;

/**
 * {@code .vpr} pipeline override for {@link
 * Limelight#setPipelineConfigurationOverride(PipelineConfiguration)}.
 */
public final class PipelineConfiguration {
  final String contents;
  private final int byteLength;

  private PipelineConfiguration(String contents, int byteLength) {
    this.contents = contents;
    this.byteLength = byteLength;
  }

  /**
   * Wraps {@code .vpr} contents, validating against {@link
   * Limelight#MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES}.
   *
   * @param contents The {@code .vpr} pipeline file contents.
   * @return The wrapped configuration.
   * @throws NullPointerException if {@code contents} is null.
   * @throws IllegalArgumentException if {@code contents} is empty or larger than {@link
   *     Limelight#MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES} bytes.
   */
  public static PipelineConfiguration fromString(String contents) {
    Objects.requireNonNull(contents, "contents");
    if (contents.isEmpty()) {
      throw new IllegalArgumentException("Pipeline configuration contents must not be empty");
    }
    int length = contents.getBytes(StandardCharsets.UTF_8).length;
    if (length > Limelight.MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES) {
      throw new IllegalArgumentException(
          "Pipeline configuration exceeds "
              + Limelight.MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES
              + " bytes");
    }
    return new PipelineConfiguration(contents, length);
  }

  /**
   * Loads a {@code .vpr} file relative to the robot deploy directory (adds {@code .vpr} if
   * omitted).
   *
   * @param deployRelativePath Relative path in the deploy directory.
   * @return Loaded pipeline configuration.
   * @throws NullPointerException if {@code deployRelativePath} is null.
   * @throws IllegalArgumentException if the path is empty or absolute, or the file is empty or
   *     larger than {@link Limelight#MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES} bytes.
   * @throws IOException if the file cannot be read.
   */
  public static PipelineConfiguration fromDeployDirectory(String deployRelativePath)
      throws IOException {
    return fromString(
        Limelight.readDeployFile(
            deployRelativePath,
            ".vpr",
            Limelight.MAX_PIPELINE_CONFIGURATION_OVERRIDE_BYTES,
            "pipeline configuration"));
  }

  /**
   * Returns the pipeline configuration file contents.
   *
   * @return The file contents that will be published.
   */
  public String getContents() {
    return contents;
  }

  /**
   * Returns the configuration's size in UTF-8 bytes.
   *
   * @return The configuration's size in bytes.
   */
  public int getSizeBytes() {
    return byteLength;
  }
}

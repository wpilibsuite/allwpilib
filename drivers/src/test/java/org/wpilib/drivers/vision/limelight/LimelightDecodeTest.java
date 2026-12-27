// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import static org.junit.jupiter.api.Assertions.assertAll;
import static org.junit.jupiter.api.Assertions.assertArrayEquals;
import static org.junit.jupiter.api.Assertions.assertDoesNotThrow;
import static org.junit.jupiter.api.Assertions.assertEquals;
import static org.junit.jupiter.api.Assertions.assertFalse;
import static org.junit.jupiter.api.Assertions.assertTrue;
import static org.wpilib.drivers.vision.limelight.MsgPackFixture.encode;
import static org.wpilib.drivers.vision.limelight.MsgPackFixture.list;
import static org.wpilib.drivers.vision.limelight.MsgPackFixture.map;

import java.util.Map;
import org.junit.jupiter.api.Test;
import org.wpilib.math.geometry.Pose3d;
import org.wpilib.math.geometry.Quaternion;
import org.wpilib.math.geometry.Rotation3d;
import org.wpilib.math.geometry.Translation3d;

class LimelightDecodeTest {
  private static final double EPSILON = 1e-9;

  @Test
  void decodesACompleteResultsEnvelope() {
    Map<String, Object> envelope =
        map(
            "v",
            true,
            "ts",
            123.5,
            "ts_us",
            123_500_000L,
            "ts_sys",
            1_700_000_000_000_000L,
            "ts_nt",
            5_000_000L,
            "fidx",
            42L,
            "tl",
            11.5,
            "cl",
            6.25,
            "pID",
            3L,
            "pTYPE",
            "pipe_fiducial",
            "focus_metric",
            88.0,
            "stdev_mt1",
            new double[] {1, 2, 3, 4, 5, 6},
            "stdev_mt2",
            new double[] {6, 5, 4, 3, 2, 1},
            "botpose_wpiblue",
            new double[] {1, 2, 0.3, 4, 5, 30},
            "botpose_wpired",
            new double[] {16, 6, 0.3, 4, 5, -150},
            "botpose_orb_wpiblue",
            new double[] {1.1, 2.1, 0.4, 0, 0, 31},
            "botpose_orb_wpired",
            new double[] {15.9, 5.9, 0.4, 0, 0, -149},
            "botpose_tagcount",
            2L,
            "botpose_span",
            3.5,
            "botpose_avgdist",
            2.75,
            "botpose_avgarea",
            0.8,
            "t6c_rs",
            new double[] {0.25, -0.1, 0.5, 0, 15, 180},
            "PythonOut",
            new double[] {7, 8, 9},
            "tx",
            -4.25,
            "ty",
            2.5,
            "txnc",
            -4.0,
            "tync",
            2.25,
            "ta",
            1.75,
            "tdist",
            3.2,
            "Retro",
            list(retroTarget()),
            "Fiducial",
            list(fiducial(7, true, 0.12), fiducial(8, false, 0.22)),
            "Detector",
            list(detectorTarget()),
            "Classifier",
            list(map("classID", 4L, "class", "cone", "conf", 0.81)),
            "ClassifierRejected",
            list(map("classID", 5L, "class", "cube", "conf", 0.35)),
            "Barcode",
            list(barcodeTarget()),
            "Counter",
            list(
                map(
                    "classID", 2L,
                    "class", "part",
                    "count", 14L)),
            "OCR",
            list(ocrTarget()),
            "imu",
            map(
                "quat", new double[] {0.5, 0.5, 0.5, 0.5},
                "yaw_offset", 9.0,
                "data", new double[] {40, 1, 2, 3, 4, 5, 6, 7, 8, 9}),
            "hw",
            hardware(),
            "rewind",
            rewind(),
            "botorient",
            map(
                "imumode", 4L,
                "alpha", 0.004,
                "interpbotyaw", 39.5),
            "intrinsics",
            intrinsics(),
            "imgsrc",
            2L,
            "hwtype",
            6L,
            "uirefresh",
            99L,
            "ignorent",
            false,
            "ntconnected",
            true,
            "future_data",
            map("nested", list(1L, map("deeper", "ignored"))));

    LimelightResults results = Limelight.decode(encode(envelope));

    assertAll(
        () -> assertTrue(results.error.isEmpty(), results.error),
        () -> assertTrue(results.valid),
        () -> assertEquals(42, results.frameIndex),
        () -> assertEquals(3, results.pipelineIndex),
        () -> assertEquals("pipe_fiducial", results.pipelineType),
        () -> assertEquals(-4.25, results.txDegrees, EPSILON),
        () -> assertEquals(2.5, results.tyDegrees, EPSILON),
        () -> assertEquals(6, results.getTargetCount()),
        () -> assertEquals(7, results.getPrimaryTagId()),
        () -> assertEquals(-1, new LimelightResults().getPrimaryTagId()),
        () ->
            assertEquals(
                new Pose3d(
                    new Translation3d(1.1, 2.1, 0.4), new Rotation3d(0, 0, Math.toRadians(31))),
                results.robotPoseMT2WpiBlue),
        () -> assertArrayEquals(new double[] {7, 8, 9}, results.pythonOutput));

    assertAll(
        () -> assertEquals(2, results.fiducialTargets.length),
        () -> assertEquals(7, results.fiducialTargets[0].fiducialId),
        () -> assertTrue(results.fiducialTargets[0].fielded),
        () -> assertFalse(results.fiducialTargets[1].fielded),
        () -> assertEquals(0.12, results.fiducialTargets[0].ambiguity, EPSILON),
        () -> assertEquals(0.08, results.fiducialTargets[0].cornerNoisePixels, EPSILON),
        () -> assertEquals(45, results.fiducialTargets[0].cornerNoiseFrameCount),
        () -> assertEquals(1.5, results.fiducialTargets[0].tiltSigmaDegrees, EPSILON),
        () -> assertEquals(-1, new FiducialTarget().cornerNoisePixels, EPSILON),
        () -> assertEquals(-1, new FiducialTarget().tiltSigmaDegrees, EPSILON),
        () -> assertEquals(89.5, results.hardware.fps, EPSILON),
        () -> assertArrayEquals(new double[] {320, 240}, results.fiducialTargets[0].corners[0]),
        () -> assertEquals(5.0, results.fiducialTargets[0].getDistanceToCamera(), EPSILON));

    assertAll(
        () -> assertEquals("robot", results.detectorTargets[0].className),
        () -> assertEquals(17, results.detectorTargets[0].trackId),
        () -> assertEquals("cone", results.classifierTargets[0].className),
        () -> assertEquals("cube", results.classifierTargetsRejected[0].className),
        () -> assertEquals("QRCODE", results.barcodeTargets[0].family),
        () -> assertEquals("LL2", results.barcodeTargets[0].data),
        () -> assertEquals(14, results.counterTargets[0].count),
        () -> assertEquals("123.4 psi", results.ocrTargets[0].text));

    assertAll(
        () -> assertEquals(new Quaternion(0.5, 0.5, 0.5, 0.5), results.imu.quaternion),
        () -> assertEquals(40, results.imu.robotYawDegrees, EPSILON),
        () -> assertEquals(9, results.imu.yawOffsetDegrees, EPSILON),
        () -> assertEquals(1, results.imu.rollDegrees, EPSILON),
        () -> assertEquals(6, results.imu.gyroZDegreesPerSecond, EPSILON),
        () -> assertEquals(9, results.imu.accelZMetersPerSecondSquared, EPSILON),
        () -> assertEquals(54.5, results.hardware.cpuTempCelsius, EPSILON),
        () -> assertTrue(results.hardware.accelPresent),
        () -> assertEquals("HAILO8", results.hardware.accelType),
        () -> assertTrue(results.rewind.enabled),
        () -> assertEquals(120, results.rewind.frameCount),
        () -> assertEquals(4.5, results.rewind.storedSeconds, EPSILON),
        () -> assertEquals(IMUMode.INTERNAL_EXTERNAL_ASSIST, results.robotOrientation.imuMode),
        () -> assertTrue(results.intrinsics.customCalibration),
        () ->
            assertArrayEquals(
                new double[] {700, 0, 640, 0, 700, 400, 0, 0, 1}, results.intrinsics.cameraMatrix));
  }

  @Test
  void decodesOverrideAndSharedMapState() {
    LimelightResults results =
        Limelight.decode(
            encode(
                map(
                    "codepipeline",
                    1L,
                    "codepipelinestate",
                    "active",
                    "codemap",
                    1L,
                    "codemapstate",
                    "parseError")));

    assertAll(
        () -> assertTrue(results.pipelineConfigurationOverrideActive),
        () ->
            assertEquals(
                PipelineConfigurationOverrideState.ACTIVE,
                results.pipelineConfigurationOverrideState),
        () -> assertTrue(results.sharedMapActive),
        () -> assertEquals(SharedMapState.PARSE_ERROR, results.sharedMapState));

    LimelightResults defaults = Limelight.decode(encode(map("v", 1L)));
    assertAll(
        () -> assertFalse(defaults.pipelineConfigurationOverrideActive),
        () ->
            assertEquals(
                PipelineConfigurationOverrideState.OFF,
                defaults.pipelineConfigurationOverrideState),
        () -> assertFalse(defaults.sharedMapActive),
        () -> assertEquals(SharedMapState.OFF, defaults.sharedMapState));
  }

  @Test
  void timestampedDecodeUsesTheNetworkTablesTimebase() {
    LimelightResults results = Limelight.decode(encode(map("fidx", 9L)), 12_345_678_000L);

    assertAll(
        () -> assertEquals(9, results.frameIndex),
        () ->
            assertEquals(
                12_345_678_000L / Limelight.NT_TICKS_PER_SECOND,
                results.receiveTimestampSeconds,
                EPSILON),
        () -> assertTrue(results.error.isEmpty(), results.error));
  }

  @Test
  void skipsUnknownNestedValuesWithoutLosingFollowingFields() {
    byte[] envelope =
        encode(
            map(
                "unknown",
                list(map("a", list(1L, 2L, 3L)), map("b", new byte[] {1, 2, 3})),
                "tx",
                6.75,
                "pTYPE",
                "after_unknown"));

    LimelightResults results = Limelight.decode(envelope);

    assertAll(
        () -> assertTrue(results.error.isEmpty(), results.error),
        () -> assertEquals(6.75, results.txDegrees, EPSILON),
        () -> assertEquals("after_unknown", results.pipelineType));
  }

  @Test
  void knownKeyWithUnexpectedTypeIsSkippedNotFatal() {
    byte[] envelope =
        encode(
            map("tx", "not-a-number", "botpose", 7L, "pTYPE", 12L, "imu", "not-a-map", "ty", 2.5));

    LimelightResults results = Limelight.decode(envelope);

    assertAll(
        () -> assertTrue(results.error.isEmpty(), results.error),
        () -> assertEquals(0.0, results.txDegrees, EPSILON),
        () -> assertEquals(Pose3d.ZERO, results.robotPoseMT1),
        () -> assertEquals("", results.pipelineType),
        () -> assertEquals(2.5, results.tyDegrees, EPSILON));
  }

  @Test
  void shortPoseArraysReadAsNoPoseAndLongOnesAreKept() {
    byte[] envelope =
        encode(
            map(
                "botpose_wpiblue",
                new double[] {1, 2, 3},
                "botpose_orb_wpiblue",
                new double[] {1, 2, 3, 4, 5, 6, 7},
                "stdev_mt1",
                new double[0]));

    LimelightResults results = Limelight.decode(envelope);

    assertAll(
        () -> assertTrue(results.error.isEmpty(), results.error),
        () -> assertEquals(Pose3d.ZERO, results.robotPoseMT1WpiBlue),
        () ->
            assertEquals(
                new Pose3d(
                    new Translation3d(1, 2, 3),
                    new Rotation3d(Math.toRadians(4), Math.toRadians(5), Math.toRadians(6))),
                results.robotPoseMT2WpiBlue),
        () -> assertArrayEquals(new double[6], results.stdDevsMT1),
        () -> assertEquals(Pose3d.ZERO, results.robotPoseMT2WpiRed));
  }

  @Test
  void nonNumericPoseElementsReadAsNoPose() {
    byte[] envelope =
        encode(
            map(
                "botpose_wpiblue",
                list(null, 2.0, 0.0, 0.0, 0.0, 15.0),
                "botpose_orb_wpiblue",
                list(4.2, "bad", 0.0, 0.0, 0.0, 90.0),
                "botpose_orb_wpired",
                list(list(1.0), 2.0, 0.0, 0.0, 0.0, 15.0),
                "tx",
                3.5));

    LimelightResults results = Limelight.decode(envelope);

    assertAll(
        () -> assertTrue(results.error.isEmpty(), results.error),
        () -> assertEquals(Pose3d.ZERO, results.robotPoseMT1WpiBlue),
        () -> assertEquals(Pose3d.ZERO, results.robotPoseMT2WpiBlue),
        () -> assertEquals(Pose3d.ZERO, results.robotPoseMT2WpiRed),
        () -> assertEquals(3.5, results.txDegrees, EPSILON));
  }

  @Test
  void nonMapTargetElementsAreSkipped() {
    byte[] envelope = encode(map("Fiducial", list(1L, fiducial(3, true, 0.1), "x"), "tx", 1.0));

    LimelightResults results = Limelight.decode(envelope);

    assertAll(
        () -> assertTrue(results.error.isEmpty(), results.error),
        () -> assertEquals(1, results.fiducialTargets.length),
        () -> assertEquals(3, results.fiducialTargets[0].fiducialId),
        () -> assertEquals(1.0, results.txDegrees, EPSILON));
  }

  @Test
  void envelopeRootMustBeAMap() {
    LimelightResults results = Limelight.decode(encode(list(1L, 2L)));

    assertFalse(results.error.isEmpty());
  }

  @Test
  void malformedEnvelopeIsReportedInsteadOfThrown() {
    byte[] truncatedMap = {(byte) 0x81, (byte) 0xa1, 'v'};

    LimelightResults results = assertDoesNotThrow(() -> Limelight.decode(truncatedMap));

    assertFalse(results.error.isEmpty());
    assertTrue(results.error.startsWith("llmsgpack decode error:"));
  }

  @Test
  void midFrameDecodeErrorClearsPartialFieldsAndDefaultAgeIsInfinite() {
    byte[] partialMap = {(byte) 0x82, (byte) 0xA1, 'v', (byte) 0xC3, (byte) 0xA2, 't', 'x'};
    LimelightResults failed = Limelight.decode(partialMap);

    LimelightResults shortQuat =
        Limelight.decode(encode(map("imu", map("quat", new double[] {0.5, 0.5}))));

    assertAll(
        () -> assertFalse(failed.error.isEmpty()),
        () -> assertFalse(failed.valid),
        () -> assertEquals(Double.POSITIVE_INFINITY, new LimelightResults().getAgeSeconds()),
        () -> assertEquals(new Quaternion(1, 0, 0, 0), shortQuat.imu.quaternion));
  }

  private static Map<String, Object> retroTarget() {
    return map(
        "tx", 1.0,
        "ty", 2.0,
        "tx_nocross", 1.1,
        "ty_nocross", 2.1,
        "txp", 100.0,
        "typ", 200.0,
        "ta", 0.4,
        "pts", list(list(10.0, 20.0), list(30.0, 40.0)),
        "t6c_ts", new double[] {1, 2, 3, 4, 5, 6});
  }

  private static Map<String, Object> fiducial(int id, boolean fielded, double ambiguity) {
    return map(
        "fID",
        (long) id,
        "fam",
        "36h11",
        "fielded",
        fielded,
        "ambig",
        ambiguity,
        "cnoise",
        0.08,
        "cnoise_n",
        45L,
        "tiltsig",
        1.5,
        "tx",
        -2.0,
        "pts",
        list(list(320.0, 240.0), list(340.0, 240.0)),
        "skew",
        new double[] {-1, 1},
        "t6t_cs",
        new double[] {3, 4, 0, 0, 0, 0},
        "t6t_rs",
        new double[] {6, 8, 0, 0, 0, 0},
        "t6r_fs",
        new double[] {1, 2, 0, 0, 0, 30},
        "t6r_fs_orb",
        new double[] {1.1, 2.1, 0, 0, 0, 31});
  }

  private static Map<String, Object> detectorTarget() {
    return map(
        "classID",
        3L,
        "class",
        "robot",
        "conf",
        0.92,
        "tID",
        17L,
        "tx",
        4.0,
        "ty",
        -1.0,
        "pts",
        list(list(100.0, 100.0), list(200.0, 200.0)));
  }

  private static Map<String, Object> barcodeTarget() {
    return map(
        "fam", "QRCODE", "data", "LL2", "tx", 0.5, "pts", list(list(1.0, 2.0), list(3.0, 4.0)));
  }

  private static Map<String, Object> ocrTarget() {
    return map(
        "valid",
        true,
        "regionId",
        2L,
        "text",
        "123.4 psi",
        "confidence",
        0.98,
        "numericValue",
        123.4,
        "hasNumericValue",
        true,
        "digitCount",
        4L,
        "unit",
        "psi",
        "isCounter",
        false,
        "ratePerMin",
        0.0,
        "alarmState",
        1L,
        "alarmString",
        "high",
        "bbox",
        new double[] {10, 20, 30, 40},
        "processingTimeMs",
        2.2);
  }

  private static Map<String, Object> hardware() {
    return map(
        "temp",
        54.5,
        "cpu",
        24.0,
        "ram",
        31.0,
        "fps",
        89.5,
        "dfree",
        1024L,
        "dtot",
        4096L,
        "cid",
        "imx",
        "hailo",
        map("present", true, "type", "HAILO8", "temp", 61.0, "power", 3.5, "throttle", false));
  }

  private static Map<String, Object> rewind() {
    return map(
        "enabled",
        true,
        "storedSeconds",
        4.5,
        "frameCount",
        120L,
        "bufferUsage",
        0.6,
        "flushing",
        false,
        "latpen",
        350L);
  }

  private static Map<String, Object> intrinsics() {
    return map(
        "customcal", true,
        "hfov", 82.0,
        "vfov", 52.0,
        "resw", 1280.0,
        "resh", 800.0,
        "cameramatrix", new double[] {700, 0, 640, 0, 700, 400, 0, 0, 1},
        "distcoeffs", new double[] {0.1, -0.2, 0, 0, 0});
  }
}

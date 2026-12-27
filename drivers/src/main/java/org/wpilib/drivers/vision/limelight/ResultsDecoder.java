// Copyright (c) FIRST and other WPILib contributors.
// Open Source Software; you can modify and/or share it under the terms of
// the WPILib BSD license file in the root directory of this project.

package org.wpilib.drivers.vision.limelight;

import java.util.Arrays;
import org.wpilib.math.geometry.Quaternion;

/** Decodes MessagePack results envelopes into {@link LimelightResults}. */
final class ResultsDecoder {
  private ResultsDecoder() {}

  static void decodeResults(MsgPackReader r, LimelightResults out) {
    int n = r.expectMapHeader();
    for (int i = 0; i < n; i++) {
      switch (r.readString()) {
        case "v" -> out.valid = r.readLong() != 0;
        case "ts" -> out.timestampMillis = r.readDouble();
        case "ts_us" -> out.timestampMicros = r.readLong();
        case "ts_sys" -> out.systemTimestampMicros = r.readLong();
        case "ts_nt" -> out.ntTimestampMicros = r.readLong();
        case "fidx" -> out.frameIndex = r.readLong();
        case "tl" -> out.targetingLatencyMillis = r.readDouble();
        case "cl" -> out.captureLatencyMillis = r.readDouble();
        case "pID" -> out.pipelineIndex = (int) r.readLong();
        case "pTYPE" -> out.pipelineType = r.readString();
        case "focus_metric" -> out.focusMetric = r.readDouble();
        case "stdev_mt1" -> out.stdDevsMT1 = r.readStdDevArray();
        case "stdev_mt2" -> out.stdDevsMT2 = r.readStdDevArray();
        case "botpose" -> out.robotPoseMT1 = r.readPose3d();
        case "botpose_wpired" -> out.robotPoseMT1WpiRed = r.readPose3d();
        case "botpose_wpiblue" -> out.robotPoseMT1WpiBlue = r.readPose3d();
        case "botpose_orb" -> out.robotPoseMT2 = r.readPose3d();
        case "botpose_orb_wpired" -> out.robotPoseMT2WpiRed = r.readPose3d();
        case "botpose_orb_wpiblue" -> out.robotPoseMT2WpiBlue = r.readPose3d();
        case "botpose_tagcount" -> out.reportedTagCount = (int) r.readLong();
        case "botpose_span" -> out.tagSpanMeters = r.readDouble();
        case "botpose_avgdist" -> out.avgTagDistanceMeters = r.readDouble();
        case "botpose_avgarea" -> out.avgTagAreaPercent = r.readDouble();
        case "t6c_rs" -> out.cameraPoseRobotSpace = r.readPose3d();
        case "PythonOut" -> out.pythonOutput = r.readDoubleArray();
        case "tx" -> out.txDegrees = r.readDouble();
        case "ty" -> out.tyDegrees = r.readDouble();
        case "txnc" -> out.txDegreesNoCrosshair = r.readDouble();
        case "tync" -> out.tyDegreesNoCrosshair = r.readDouble();
        case "ta" -> out.targetAreaPercent = r.readDouble();
        case "tdist" -> out.targetDistanceMeters = r.readDouble();
        case "Retro" -> out.retroTargets = decodeRetroTargets(r);
        case "Fiducial" -> out.fiducialTargets = decodeFiducialTargets(r);
        case "Detector" -> out.detectorTargets = decodeDetectorTargets(r);
        case "Classifier" -> out.classifierTargets = decodeClassifierTargets(r);
        case "ClassifierRejected" -> out.classifierTargetsRejected = decodeClassifierTargets(r);
        case "Barcode" -> out.barcodeTargets = decodeBarcodeTargets(r);
        case "Counter" -> out.counterTargets = decodeCounterTargets(r);
        case "OCR" -> out.ocrTargets = decodeOCRTargets(r);
        case "imu" -> decodeIMU(r, out.imu);
        case "hw" -> decodeHardware(r, out.hardware);
        case "rewind" -> decodeRewind(r, out.rewind);
        case "botorient" -> decodeBotOrientation(r, out.robotOrientation);
        case "intrinsics" -> decodeIntrinsics(r, out.intrinsics);
        case "imgsrc" -> out.imageSource = (int) r.readLong();
        case "hwtype" -> out.hardwareType = (int) r.readLong();
        case "uirefresh" -> out.uiRefresh = (int) r.readLong();
        case "ignorent" -> out.ignoreNT = r.readLong() != 0;
        case "ntconnected" -> out.ntConnected = r.readLong() != 0;
        case "codepipeline" -> out.pipelineConfigurationOverrideActive = r.readLong() != 0;
        case "codepipelinestate" ->
            out.pipelineConfigurationOverrideState = parseOverrideState(r.readString());
        case "codemap" -> out.sharedMapActive = r.readLong() != 0;
        case "codemapstate" -> out.sharedMapState = parseSharedMapState(r.readString());
        default -> r.skipValue();
      }
    }
  }

  private static PipelineConfigurationOverrideState parseOverrideState(String s) {
    return switch (s) {
      case "off" -> PipelineConfigurationOverrideState.OFF;
      case "active" -> PipelineConfigurationOverrideState.ACTIVE;
      case "forcedOff" -> PipelineConfigurationOverrideState.FORCED_OFF;
      case "noString" -> PipelineConfigurationOverrideState.NO_STRING;
      case "parseError" -> PipelineConfigurationOverrideState.PARSE_ERROR;
      default -> PipelineConfigurationOverrideState.UNKNOWN;
    };
  }

  private static SharedMapState parseSharedMapState(String s) {
    return switch (s) {
      case "off" -> SharedMapState.OFF;
      case "active" -> SharedMapState.ACTIVE;
      case "parseError" -> SharedMapState.PARSE_ERROR;
      default -> SharedMapState.UNKNOWN;
    };
  }

  private static RetroTarget[] decodeRetroTargets(MsgPackReader r) {
    int n = r.readArrayHeader();
    RetroTarget[] out = new RetroTarget[n];
    int count = 0;
    for (int i = 0; i < n; i++) {
      if (!r.nextIsMap()) {
        r.skipValue();
        continue;
      }
      RetroTarget t = new RetroTarget();
      int fields = r.readMapHeader();
      for (int f = 0; f < fields; f++) {
        String key = r.readString();
        if (decodeCommonTargetKey(t, key, r)) {
          continue;
        }
        switch (key) {
          case "t6c_ts" -> t.cameraPoseTargetSpace = r.readPose3d();
          case "t6t_cs" -> t.targetPoseCameraSpace = r.readPose3d();
          case "t6t_rs" -> t.targetPoseRobotSpace = r.readPose3d();
          case "t6r_ts" -> t.robotPoseTargetSpace = r.readPose3d();
          case "t6r_fs" -> t.robotPoseFieldSpace = r.readPose3d();
          default -> r.skipValue();
        }
      }
      out[count++] = t;
    }
    return count == n ? out : Arrays.copyOf(out, count);
  }

  private static FiducialTarget[] decodeFiducialTargets(MsgPackReader r) {
    int n = r.readArrayHeader();
    FiducialTarget[] out = new FiducialTarget[n];
    int count = 0;
    for (int i = 0; i < n; i++) {
      if (!r.nextIsMap()) {
        r.skipValue();
        continue;
      }
      FiducialTarget t = new FiducialTarget();
      int fields = r.readMapHeader();
      for (int f = 0; f < fields; f++) {
        String key = r.readString();
        if (decodeCommonTargetKey(t, key, r)) {
          continue;
        }
        switch (key) {
          case "fID" -> t.fiducialId = (int) r.readLong();
          case "fam" -> t.family = r.readString();
          case "skew" -> t.skew = r.readDoubleArray();
          case "ambig" -> t.ambiguity = r.readDouble();
          case "fielded" -> t.fielded = r.readLong() != 0;
          case "cnoise" -> t.cornerNoisePixels = r.readDouble();
          case "cnoise_n" -> t.cornerNoiseFrameCount = (int) r.readLong();
          case "tiltsig" -> t.tiltSigmaDegrees = r.readDouble();
          case "t6c_ts" -> t.cameraPoseTargetSpace = r.readPose3d();
          case "t6t_cs" -> t.targetPoseCameraSpace = r.readPose3d();
          case "t6t_rs" -> t.targetPoseRobotSpace = r.readPose3d();
          case "t6r_ts" -> t.robotPoseTargetSpace = r.readPose3d();
          case "t6r_fs" -> t.robotPoseFieldSpace = r.readPose3d();
          case "t6r_fs_orb" -> t.robotPoseFieldSpaceMT2 = r.readPose3d();
          default -> r.skipValue();
        }
      }
      out[count++] = t;
    }
    return count == n ? out : Arrays.copyOf(out, count);
  }

  private static DetectorTarget[] decodeDetectorTargets(MsgPackReader r) {
    int n = r.readArrayHeader();
    DetectorTarget[] out = new DetectorTarget[n];
    int count = 0;
    for (int i = 0; i < n; i++) {
      if (!r.nextIsMap()) {
        r.skipValue();
        continue;
      }
      DetectorTarget t = new DetectorTarget();
      int fields = r.readMapHeader();
      for (int f = 0; f < fields; f++) {
        String key = r.readString();
        if (decodeCommonTargetKey(t, key, r)) {
          continue;
        }
        switch (key) {
          case "classID" -> t.classId = (int) r.readLong();
          case "class" -> t.className = r.readString();
          case "conf" -> t.confidence = r.readDouble();
          case "tID" -> t.trackId = (int) r.readLong();
          default -> r.skipValue();
        }
      }
      out[count++] = t;
    }
    return count == n ? out : Arrays.copyOf(out, count);
  }

  private static ClassifierTarget[] decodeClassifierTargets(MsgPackReader r) {
    int n = r.readArrayHeader();
    ClassifierTarget[] out = new ClassifierTarget[n];
    int count = 0;
    for (int i = 0; i < n; i++) {
      if (!r.nextIsMap()) {
        r.skipValue();
        continue;
      }
      ClassifierTarget t = new ClassifierTarget();
      int fields = r.readMapHeader();
      for (int f = 0; f < fields; f++) {
        switch (r.readString()) {
          case "classID" -> t.classId = (int) r.readLong();
          case "class" -> t.className = r.readString();
          case "conf" -> t.confidence = r.readDouble();
          default -> r.skipValue();
        }
      }
      out[count++] = t;
    }
    return count == n ? out : Arrays.copyOf(out, count);
  }

  private static BarcodeTarget[] decodeBarcodeTargets(MsgPackReader r) {
    int n = r.readArrayHeader();
    BarcodeTarget[] out = new BarcodeTarget[n];
    int count = 0;
    for (int i = 0; i < n; i++) {
      if (!r.nextIsMap()) {
        r.skipValue();
        continue;
      }
      BarcodeTarget t = new BarcodeTarget();
      int fields = r.readMapHeader();
      for (int f = 0; f < fields; f++) {
        String key = r.readString();
        if (decodeCommonTargetKey(t, key, r)) {
          continue;
        }
        switch (key) {
          case "fam" -> t.family = r.readString();
          case "data" -> t.data = r.readString();
          default -> r.skipValue();
        }
      }
      out[count++] = t;
    }
    return count == n ? out : Arrays.copyOf(out, count);
  }

  private static CounterTarget[] decodeCounterTargets(MsgPackReader r) {
    int n = r.readArrayHeader();
    CounterTarget[] out = new CounterTarget[n];
    int count = 0;
    for (int i = 0; i < n; i++) {
      if (!r.nextIsMap()) {
        r.skipValue();
        continue;
      }
      CounterTarget t = new CounterTarget();
      int fields = r.readMapHeader();
      for (int f = 0; f < fields; f++) {
        switch (r.readString()) {
          case "classID" -> t.classId = (int) r.readLong();
          case "class" -> t.className = r.readString();
          case "count" -> t.count = (int) r.readLong();
          default -> r.skipValue();
        }
      }
      out[count++] = t;
    }
    return count == n ? out : Arrays.copyOf(out, count);
  }

  private static OCRTarget[] decodeOCRTargets(MsgPackReader r) {
    int n = r.readArrayHeader();
    OCRTarget[] out = new OCRTarget[n];
    int count = 0;
    for (int i = 0; i < n; i++) {
      if (!r.nextIsMap()) {
        r.skipValue();
        continue;
      }
      OCRTarget t = new OCRTarget();
      int fields = r.readMapHeader();
      for (int f = 0; f < fields; f++) {
        switch (r.readString()) {
          case "valid" -> t.valid = r.readLong() != 0;
          case "regionId" -> t.regionId = (int) r.readLong();
          case "text" -> t.text = r.readString();
          case "confidence" -> t.confidence = r.readDouble();
          case "numericValue" -> t.numericValue = r.readDouble();
          case "hasNumericValue" -> t.hasNumericValue = r.readLong() != 0;
          case "digitCount" -> t.digitCount = (int) r.readLong();
          case "unit" -> t.unit = r.readString();
          case "isCounter" -> t.isCounter = r.readLong() != 0;
          case "ratePerMin" -> t.ratePerMin = r.readDouble();
          case "alarmState" -> t.alarmState = (int) r.readLong();
          case "alarmString" -> t.alarmString = r.readString();
          case "bbox" -> t.boundingBox = r.readDoubleArray();
          case "processingTimeMs" -> t.processingTimeMillis = r.readDouble();
          default -> r.skipValue();
        }
      }
      out[count++] = t;
    }
    return count == n ? out : Arrays.copyOf(out, count);
  }

  private static void decodeIMU(MsgPackReader r, IMUData imu) {
    int n = r.readMapHeader();
    for (int i = 0; i < n; i++) {
      switch (r.readString()) {
        case "quat" -> {
          double[] q = r.readDoubleArray();
          if (q.length >= 4) {
            imu.quaternion = new Quaternion(q[0], q[1], q[2], q[3]);
          }
        }
        case "yaw_offset" -> imu.yawOffsetDegrees = r.readDouble();
        case "data" -> {
          double[] d = r.readDoubleArray();
          if (d.length >= 10) {
            imu.robotYawDegrees = d[0];
            imu.rollDegrees = d[1];
            imu.pitchDegrees = d[2];
            imu.yawDegrees = d[3];
            imu.gyroXDegreesPerSecond = d[4];
            imu.gyroYDegreesPerSecond = d[5];
            imu.gyroZDegreesPerSecond = d[6];
            imu.accelXMetersPerSecondSquared = d[7];
            imu.accelYMetersPerSecondSquared = d[8];
            imu.accelZMetersPerSecondSquared = d[9];
          }
        }
        default -> r.skipValue();
      }
    }
  }

  private static void decodeHardware(MsgPackReader r, HardwareData hw) {
    int n = r.readMapHeader();
    for (int i = 0; i < n; i++) {
      switch (r.readString()) {
        case "temp" -> hw.cpuTempCelsius = r.readDouble();
        case "cpu" -> hw.cpuUsagePercent = r.readDouble();
        case "ram" -> hw.ramUsagePercent = r.readDouble();
        case "fps" -> hw.fps = r.readDouble();
        case "dfree" -> hw.diskFreeMB = r.readLong();
        case "dtot" -> hw.diskTotalMB = r.readLong();
        case "cid" -> hw.cameraId = r.readString();
        case "hailo" -> {
          int m = r.readMapHeader();
          for (int j = 0; j < m; j++) {
            switch (r.readString()) {
              case "present" -> hw.accelPresent = r.readLong() != 0;
              case "type" -> hw.accelType = r.readString();
              case "temp" -> hw.accelTempCelsius = r.readDouble();
              case "power" -> hw.accelPowerWatts = r.readDouble();
              case "throttle" -> hw.accelThrottling = r.readLong() != 0;
              default -> r.skipValue();
            }
          }
        }
        default -> r.skipValue();
      }
    }
  }

  private static void decodeRewind(MsgPackReader r, RewindData rw) {
    int n = r.readMapHeader();
    for (int i = 0; i < n; i++) {
      switch (r.readString()) {
        case "enabled" -> rw.enabled = r.readLong() != 0;
        case "storedSeconds" -> rw.storedSeconds = r.readDouble();
        case "frameCount" -> rw.frameCount = r.readLong();
        case "bufferUsage" -> rw.bufferUsage = r.readDouble();
        case "flushing" -> rw.flushing = r.readLong() != 0;
        case "latpen" -> rw.latencyPenaltyMicros = (int) r.readLong();
        default -> r.skipValue();
      }
    }
  }

  private static void decodeIntrinsics(MsgPackReader r, CameraIntrinsics intrinsics) {
    int n = r.readMapHeader();
    for (int i = 0; i < n; i++) {
      switch (r.readString()) {
        case "customcal" -> intrinsics.customCalibration = r.readLong() != 0;
        case "hfov" -> intrinsics.hfovDegrees = r.readDouble();
        case "vfov" -> intrinsics.vfovDegrees = r.readDouble();
        case "resw" -> intrinsics.resolutionWidthPixels = r.readDouble();
        case "resh" -> intrinsics.resolutionHeightPixels = r.readDouble();
        case "cameramatrix" -> intrinsics.cameraMatrix = r.readDoubleArray();
        case "distcoeffs" -> intrinsics.distortionCoefficients = r.readDoubleArray();
        default -> r.skipValue();
      }
    }
  }

  private static void decodeBotOrientation(MsgPackReader r, RobotOrientationData bo) {
    int n = r.readMapHeader();
    for (int i = 0; i < n; i++) {
      switch (r.readString()) {
        case "imumode" -> bo.imuMode = IMUMode.fromNtValue((int) r.readLong());
        case "alpha" -> bo.alpha = r.readDouble();
        case "interpbotyaw" -> bo.interpolatedYawDegrees = r.readDouble();
        default -> r.skipValue();
      }
    }
  }

  private static boolean decodeCommonTargetKey(
      LimelightTarget target, String key, MsgPackReader r) {
    switch (key) {
      case "tx" -> target.txDegrees = r.readDouble();
      case "ty" -> target.tyDegrees = r.readDouble();
      case "tx_nocross" -> target.txDegreesNoCrosshair = r.readDouble();
      case "ty_nocross" -> target.tyDegreesNoCrosshair = r.readDouble();
      case "txp" -> target.txPixels = r.readDouble();
      case "typ" -> target.tyPixels = r.readDouble();
      case "ta" -> target.targetAreaPercent = r.readDouble();
      case "pts" -> target.corners = r.readPointArray();
      default -> {
        return false;
      }
    }
    return true;
  }
}

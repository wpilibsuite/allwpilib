# THIS FILE IS AUTO GENERATED

load("//shared/bazel/rules/gen:gen-version-file.bzl", "generate_version_file")
load("//shared/bazel/rules/robotpy:robotpy_rules.bzl", "create_pybind_library", "robotpy_library")
load("//shared/bazel/rules/robotpy:semiwrap_helpers.bzl", "gen_libinit", "gen_modinit_hpp", "gen_pkgconf", "make_pyi", "resolve_casters", "run_header_gen")
load("//shared/bazel/rules/robotpy:semiwrap_tool_helpers.bzl", "scan_headers", "update_yaml_files")

def drivers_extension(srcs = [], header_to_dat_deps = [], extra_hdrs = [], includes = []):
    NAME_TRANSFORMS = [
        "--name-transform-default",
        "snake_case",
        "--name-transform-enum-value",
        "CAPS_CASE",
        "--name-transform-known-word",
        "2D",
        "--name-transform-known-word",
        "3D",
        "--name-transform-known-word",
        "3V3",
        "--name-transform-known-word",
        "5V",
        "--name-transform-known-word",
        "A301",
        "--name-transform-known-word",
        "CAN",
        "--name-transform-known-word",
        "CPU",
        "--name-transform-known-word",
        "DS",
        "--name-transform-known-word",
        "FMS",
        "--name-transform-known-word",
        "FPGA",
        "--name-transform-known-word",
        "FPS",
        "--name-transform-known-word",
        "HAL",
        "--name-transform-known-word",
        "HTTP",
        "--name-transform-known-word",
        "I2C",
        "--name-transform-known-word",
        "ID",
        "--name-transform-known-word",
        "IMU",
        "--name-transform-known-word",
        "JNI",
        "--name-transform-known-word",
        "JSON",
        "--name-transform-known-word",
        "LED",
        "--name-transform-known-word",
        "MB",
        "--name-transform-known-word",
        "mDNS",
        "--name-transform-known-word",
        "MT1",
        "--name-transform-known-word",
        "MT2",
        "--name-transform-known-word",
        "NT",
        "--name-transform-known-word",
        "OCR",
        "--name-transform-known-word",
        "OpMode",
        "--name-transform-known-word",
        "PCM",
        "--name-transform-known-word",
        "PDH",
        "--name-transform-known-word",
        "PDP",
        "--name-transform-known-word",
        "PID",
        "--name-transform-known-word",
        "POVs",
        "--name-transform-known-word",
        "PWM",
        "--name-transform-known-word",
        "RIO",
        "--name-transform-known-word",
        "RPM",
        "--name-transform-known-word",
        "SPI",
        "--name-transform-known-word",
        "TX",
        "--name-transform-known-word",
        "TY",
        "--name-transform-known-word",
        "URI",
        "--name-transform-known-word",
        "URL",
        "--name-transform-known-word",
        "USB",
        "--name-transform-known-word",
        "VIn",
        "--name-transform-known-word",
        "XY",
    ]

    DRIVERS_HEADER_GEN = [
        struct(
            class_name = "A301Error",
            yml_file = "semiwrap/A301Error.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/motor/A301Error.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "A301StatusSignal",
            yml_file = "semiwrap/A301StatusSignal.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/motor/A301StatusSignal.hpp",
            tmpl_class_names = [
                ("A301StatusSignal_tmpl1", "A301BooleanStatusSignal"),
                ("A301StatusSignal_tmpl2", "A301DoubleStatusSignal"),
                ("A301StatusSignal_tmpl3", "A301FaultsStatusSignal"),
                ("A301StatusSignal_tmpl4", "A301WarningsStatusSignal"),
                ("A301StatusSignal_tmpl5", "A301GearboxRPMStatusSignal"),
            ],
            trampolines = [
                ("wpi::A301StatusSignal", "wpi__A301StatusSignal.hpp"),
            ],
        ),
        struct(
            class_name = "A301",
            yml_file = "semiwrap/A301.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/motor/A301.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::A301", "wpi__A301.hpp"),
                ("wpi::A301::FirmwareVersion", "wpi__A301__FirmwareVersion.hpp"),
                ("wpi::A301::Faults", "wpi__A301__Faults.hpp"),
                ("wpi::A301::Warnings", "wpi__A301__Warnings.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightBarcodeTarget",
            yml_file = "semiwrap/LimelightBarcodeTarget.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/BarcodeTarget.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::BarcodeTarget", "wpi__limelight__BarcodeTarget.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightCameraIntrinsics",
            yml_file = "semiwrap/LimelightCameraIntrinsics.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/CameraIntrinsics.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::CameraIntrinsics", "wpi__limelight__CameraIntrinsics.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightClassifierTarget",
            yml_file = "semiwrap/LimelightClassifierTarget.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/ClassifierTarget.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::ClassifierTarget", "wpi__limelight__ClassifierTarget.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightCounterTarget",
            yml_file = "semiwrap/LimelightCounterTarget.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/CounterTarget.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::CounterTarget", "wpi__limelight__CounterTarget.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightDetectorTarget",
            yml_file = "semiwrap/LimelightDetectorTarget.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/DetectorTarget.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::DetectorTarget", "wpi__limelight__DetectorTarget.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightDownscaleOverride",
            yml_file = "semiwrap/LimelightDownscaleOverride.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/DownscaleOverride.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "LimelightFiducialTarget",
            yml_file = "semiwrap/LimelightFiducialTarget.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/FiducialTarget.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::FiducialTarget", "wpi__limelight__FiducialTarget.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightFieldMap",
            yml_file = "semiwrap/LimelightFieldMap.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/FieldMap.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::FieldMap", "wpi__limelight__FieldMap.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightHardwareData",
            yml_file = "semiwrap/LimelightHardwareData.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/HardwareData.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::HardwareData", "wpi__limelight__HardwareData.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightIMUData",
            yml_file = "semiwrap/LimelightIMUData.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/IMUData.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::IMUData", "wpi__limelight__IMUData.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightIMUMode",
            yml_file = "semiwrap/LimelightIMUMode.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/IMUMode.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "LimelightLEDMode",
            yml_file = "semiwrap/LimelightLEDMode.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/LEDMode.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "Limelight",
            yml_file = "semiwrap/Limelight.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/Limelight.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::Limelight", "wpi__limelight__Limelight.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightResults",
            yml_file = "semiwrap/LimelightResults.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/LimelightResults.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::LimelightResults", "wpi__limelight__LimelightResults.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightTarget",
            yml_file = "semiwrap/LimelightTarget.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/LimelightTarget.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::LimelightTarget", "wpi__limelight__LimelightTarget.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightOCRTarget",
            yml_file = "semiwrap/LimelightOCRTarget.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/OCRTarget.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::OCRTarget", "wpi__limelight__OCRTarget.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightPipelineConfiguration",
            yml_file = "semiwrap/LimelightPipelineConfiguration.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/PipelineConfiguration.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::PipelineConfiguration", "wpi__limelight__PipelineConfiguration.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightPipelineConfigurationOverrideState",
            yml_file = "semiwrap/LimelightPipelineConfigurationOverrideState.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/PipelineConfigurationOverrideState.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "LimelightPoseEstimate",
            yml_file = "semiwrap/LimelightPoseEstimate.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/PoseEstimate.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::PoseEstimate", "wpi__limelight__PoseEstimate.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightPoseEstimateConfig",
            yml_file = "semiwrap/LimelightPoseEstimateConfig.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/PoseEstimateConfig.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::PoseEstimateConfig", "wpi__limelight__PoseEstimateConfig.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightPoseEstimateType",
            yml_file = "semiwrap/LimelightPoseEstimateType.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/PoseEstimateType.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "LimelightRetroTarget",
            yml_file = "semiwrap/LimelightRetroTarget.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/RetroTarget.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::RetroTarget", "wpi__limelight__RetroTarget.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightRewindData",
            yml_file = "semiwrap/LimelightRewindData.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/RewindData.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::RewindData", "wpi__limelight__RewindData.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightRobotOrientationData",
            yml_file = "semiwrap/LimelightRobotOrientationData.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/RobotOrientationData.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::RobotOrientationData", "wpi__limelight__RobotOrientationData.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightSharedMapState",
            yml_file = "semiwrap/LimelightSharedMapState.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/SharedMapState.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "LimelightStatus",
            yml_file = "semiwrap/LimelightStatus.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/Status.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "LimelightHardware",
            yml_file = "semiwrap/LimelightHardware.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/sim/LimelightHardware.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::sim::LimelightHardware", "wpi__limelight__sim__LimelightHardware.hpp"),
            ],
        ),
        struct(
            class_name = "LimelightSim",
            yml_file = "semiwrap/LimelightSim.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/vision/limelight/sim/LimelightSim.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::limelight::sim::LimelightSim", "wpi__limelight__sim__LimelightSim.hpp"),
            ],
        ),
        struct(
            class_name = "GoBildaPinpoint",
            yml_file = "semiwrap/GoBildaPinpoint.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/odometry/GoBildaPinpoint.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::GoBildaPinpoint", "wpi__GoBildaPinpoint.hpp"),
            ],
        ),
        struct(
            class_name = "Koors40",
            yml_file = "semiwrap/Koors40.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/motor/Koors40.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::Koors40", "wpi__Koors40.hpp"),
            ],
        ),
        struct(
            class_name = "PWMSparkFlex",
            yml_file = "semiwrap/PWMSparkFlex.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/motor/PWMSparkFlex.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::PWMSparkFlex", "wpi__PWMSparkFlex.hpp"),
            ],
        ),
        struct(
            class_name = "PWMSparkMax",
            yml_file = "semiwrap/PWMSparkMax.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/motor/PWMSparkMax.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::PWMSparkMax", "wpi__PWMSparkMax.hpp"),
            ],
        ),
        struct(
            class_name = "PWMTalonFX",
            yml_file = "semiwrap/PWMTalonFX.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/motor/PWMTalonFX.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::PWMTalonFX", "wpi__PWMTalonFX.hpp"),
            ],
        ),
        struct(
            class_name = "PWMTalonSRX",
            yml_file = "semiwrap/PWMTalonSRX.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/motor/PWMTalonSRX.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::PWMTalonSRX", "wpi__PWMTalonSRX.hpp"),
            ],
        ),
        struct(
            class_name = "PWMVenom",
            yml_file = "semiwrap/PWMVenom.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/motor/PWMVenom.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::PWMVenom", "wpi__PWMVenom.hpp"),
            ],
        ),
        struct(
            class_name = "PWMVictorSPX",
            yml_file = "semiwrap/PWMVictorSPX.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/motor/PWMVictorSPX.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::PWMVictorSPX", "wpi__PWMVictorSPX.hpp"),
            ],
        ),
        struct(
            class_name = "RevColorSensorV2",
            yml_file = "semiwrap/RevColorSensorV2.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/range/RevColorSensorV2.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::RevColorSensorV2", "wpi__RevColorSensorV2.hpp"),
            ],
        ),
        struct(
            class_name = "Spark",
            yml_file = "semiwrap/Spark.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/motor/Spark.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::Spark", "wpi__Spark.hpp"),
            ],
        ),
        struct(
            class_name = "SparkMini",
            yml_file = "semiwrap/SparkMini.yml",
            header_root = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)",
            header_file = "$(execpath //drivers:robotpy-native-wpilib-drivers.copy_headers)/wpi/drivers/motor/SparkMini.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::SparkMini", "wpi__SparkMini.hpp"),
            ],
        ),
    ]

    resolve_casters(
        name = "drivers.resolve_casters",
        caster_deps = ["//wpimath/src/main/python:wpimath/wpimath-casters.pybind11.json", "//wpiutil/src/main/python:wpiutil/wpiutil-casters.pybind11.json"],
        casters_pkl_file = "drivers.casters.pkl",
        dep_file = "drivers.casters.d",
    )

    gen_libinit(
        name = "drivers.gen_lib_init",
        output_file = "wpilib_drivers/_init__drivers.py",
        modules = ["native.wpilib_drivers._init_robotpy_native_wpilib_drivers", "wpilib._init__wpilib"],
    )

    gen_pkgconf(
        name = "drivers.gen_pkgconf",
        libinit_py = "wpilib_drivers._init__drivers",
        module_pkg_name = "wpilib_drivers._drivers",
        output_file = "drivers.pc",
        pkg_name = "drivers",
        install_path = "wpilib_drivers",
        project_file = "pyproject.toml",
        package_root = "wpilib_drivers/__init__.py",
    )

    gen_modinit_hpp(
        name = "drivers.gen_modinit_hpp",
        input_dats = [x.class_name for x in DRIVERS_HEADER_GEN],
        libname = "_drivers",
        output_file = "semiwrap_init.wpilib_drivers._drivers.hpp",
    )

    run_header_gen(
        name = "drivers",
        casters_pickle = "drivers.casters.pkl",
        header_gen_config = DRIVERS_HEADER_GEN,
        trampoline_subpath = "wpilib_drivers",
        deps = header_to_dat_deps,
        local_native_libraries = [
            "//datalog:robotpy-native-datalog.copy_headers",
            "//drivers:robotpy-native-wpilib-drivers.copy_headers",
            "//hal:robotpy-native-wpihal.copy_headers",
            "//ntcore:robotpy-native-ntcore.copy_headers",
            "//telemetry:robotpy-native-telemetry.copy_headers",
            "//tunables:robotpy-native-tunables.copy_headers",
            "//wpilibc:robotpy-native-wpilib.copy_headers",
            "//wpimath:robotpy-native-wpimath.copy_headers",
            "//wpinet:robotpy-native-wpinet.copy_headers",
            "//wpiutil:robotpy-native-wpiutil.copy_headers",
        ],
        name_transforms = NAME_TRANSFORMS,
    )

    create_pybind_library(
        name = "drivers",
        install_path = "wpilib_drivers/",
        extension_name = "_drivers",
        generated_srcs = [":drivers.generated_srcs"],
        semiwrap_header = [":drivers.gen_modinit_hpp"],
        deps = [
            ":drivers.tmpl_hdrs",
            ":drivers.trampoline_hdrs",
            "//drivers:drivers",
            "//wpilibc/src/main/python:wpilib_pybind_library",
            "//wpilibc:wpilibc",
        ],
        dynamic_deps = [
            "//drivers:shared/drivers",
            "//wpilibc:shared/wpilibc",
        ],
        extra_hdrs = extra_hdrs,
        extra_srcs = srcs,
        includes = includes,
    )

    native.filegroup(
        name = "drivers.generated_files",
        srcs = [
            "drivers.gen_modinit_hpp.gen",
            "drivers.header_gen_files",
            "drivers.gen_pkgconf",
            "drivers.gen_lib_init",
        ],
        tags = ["manual", "robotpy"],
    )

def define_pybind_library(name, pkgcfgs = [], extra_pybind_hdrs = [], extra_pyi_deps = [], extra_pyi_srcs = []):
    # Helper used to generate all files with one target.
    native.filegroup(
        name = "{}.generated_files".format(name),
        srcs = [
            "drivers.generated_files",
        ],
        tags = ["manual", "robotpy"],
        visibility = ["//visibility:public"],
    )

    # Files that will be included in the wheel as data deps
    native.filegroup(
        name = "{}.generated_pkgcfg_files".format(name),
        srcs = [
            "wpilib_drivers/drivers.pc",
        ],
        tags = ["manual", "robotpy"],
        visibility = ["//visibility:public"],
    )

    # Contains all of the non-python files that need to be included in the wheel
    native.filegroup(
        name = "{}.extra_files".format(name),
        srcs = native.glob(["wpilib_drivers/**"], exclude = ["wpilib_drivers/**/*.py"]),
        tags = ["manual", "robotpy"],
    )

    generate_version_file(
        name = "{}.generate_version".format(name),
        output_file = "wpilib_drivers/version.py",
        template = "//shared/bazel/rules/robotpy:version_template.in",
        version_variable = "ROBOTPY_VERSION",
    )

    make_pyi(
        name = "wpilib_drivers._drivers.make_pyi",
        package_name = "wpilib_drivers._drivers",
        output_files = [["wpilib_drivers/_drivers/__init__.pyi", "wpilib_drivers/_drivers/__init__.pyi"], ["wpilib_drivers/_drivers/limelight.pyi", "wpilib_drivers/_drivers/limelight.pyi"], ["wpilib_drivers/_drivers/limelight_sim.pyi", "wpilib_drivers/_drivers/limelight_sim.pyi"]],
        module_files = [["wpilib_drivers", "wpilib_drivers/__init__.py"], ["wpilib_drivers._init__drivers", "wpilib_drivers/_init__drivers.py"], ["wpilib_drivers._drivers", "wpilib_drivers/_drivers"]],
        package_srcs = extra_pyi_srcs,
        runner = ":{}.make_pyi_runner".format(name),
    )

    robotpy_library(
        name = name,
        distribution = "wpilib-drivers",
        srcs = native.glob(["wpilib_drivers/**/*.py"]) + [
            "wpilib_drivers/_init__drivers.py",
            "{}.generate_version".format(name),
        ],
        data = [
            "{}.generated_pkgcfg_files".format(name),
            "{}.extra_files".format(name),
            ":wpilib_drivers/_drivers",
            ":drivers.trampoline_hdr_files",
        ],
        pyi_srcs = [
            ":wpilib_drivers._drivers.make_pyi",
        ],
        pyi_deps = extra_pyi_deps,
        imports = ["."],
        deps = [
            "//drivers:robotpy-native-wpilib-drivers",
            "//wpilibc/src/main/python",
        ],
        strip_path_prefixes = ["drivers/src/main/python/"],
        summary = "RobotPy bindings for WPILib third-party drivers",
        project_urls = {"Source code": "https://github.com/robotpy/mostrobotpy"},
        author_email = "RobotPy Development Team <robotpy@googlegroups.com>",
        requires = ["robotpy-native-wpilib-drivers==0.0.0", "wpilib==0.0.0"],
        python_requires = ">=3.12",
        entry_points = {
            "pkg_config": ["drivers = wpilib_drivers"],
        },
        visibility = ["//visibility:public"],
    )

    update_yaml_files(
        name = "{}-update-yaml".format(name),
        yaml_output_directory = "semiwrap",
        extra_hdrs = extra_pybind_hdrs + [
            "//datalog:robotpy-native-datalog.copy_headers",
            "//drivers:robotpy-native-wpilib-drivers.copy_headers",
            "//hal:robotpy-native-wpihal.copy_headers",
            "//ntcore:robotpy-native-ntcore.copy_headers",
            "//telemetry:robotpy-native-telemetry.copy_headers",
            "//tunables:robotpy-native-tunables.copy_headers",
            "//wpilibc:robotpy-native-wpilib.copy_headers",
            "//wpimath:robotpy-native-wpimath.copy_headers",
            "//wpinet:robotpy-native-wpinet.copy_headers",
            "//wpiutil:robotpy-native-wpiutil.copy_headers",
        ],
        package_root_file = "wpilib_drivers/__init__.py",
        pkgcfgs = pkgcfgs,
        pyproject_toml = "pyproject.toml",
        yaml_files = native.glob(["semiwrap/**"]),
    )

    scan_headers(
        name = "{}-scan-headers".format(name),
        extra_hdrs = extra_pybind_hdrs + [
            "//drivers:robotpy-native-wpilib-drivers.copy_headers",
        ],
        package_root_file = "wpilib_drivers/__init__.py",
        pkgcfgs = pkgcfgs,
        pyproject_toml = "pyproject.toml",
    )

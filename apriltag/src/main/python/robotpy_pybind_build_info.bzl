# THIS FILE IS AUTO GENERATED

load("//shared/bazel/rules/gen:gen-version-file.bzl", "generate_version_file")
load("//shared/bazel/rules/robotpy:robotpy_rules.bzl", "create_pybind_library", "robotpy_library")
load("//shared/bazel/rules/robotpy:semiwrap_helpers.bzl", "gen_libinit", "gen_modinit_hpp", "gen_pkgconf", "make_pyi", "resolve_casters", "run_header_gen")
load("//shared/bazel/rules/robotpy:semiwrap_tool_helpers.bzl", "scan_headers", "update_yaml_files")

def apriltag_extension(srcs = [], header_to_dat_deps = [], extra_hdrs = [], includes = []):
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

    APRILTAG_HEADER_GEN = [
        struct(
            class_name = "AprilTagClusterPoseEstimator",
            yml_file = "semiwrap/AprilTagClusterPoseEstimator.yml",
            header_root = "$(execpath //apriltag:robotpy-native-apriltag.copy_headers)",
            header_file = "$(execpath //apriltag:robotpy-native-apriltag.copy_headers)/wpi/apriltag/AprilTagClusterPoseEstimator.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::apriltag::AprilTagClusterPoseEstimator", "wpi__apriltag__AprilTagClusterPoseEstimator.hpp"),
            ],
        ),
        struct(
            class_name = "AprilTagDetection",
            yml_file = "semiwrap/AprilTagDetection.yml",
            header_root = "$(execpath //apriltag:robotpy-native-apriltag.copy_headers)",
            header_file = "$(execpath //apriltag:robotpy-native-apriltag.copy_headers)/wpi/apriltag/AprilTagDetection.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::apriltag::AprilTagDetection", "wpi__apriltag__AprilTagDetection.hpp"),
                ("wpi::apriltag::AprilTagDetection::Point", "wpi__apriltag__AprilTagDetection__Point.hpp"),
            ],
        ),
        struct(
            class_name = "AprilTagDetector",
            yml_file = "semiwrap/AprilTagDetector.yml",
            header_root = "$(execpath //apriltag:robotpy-native-apriltag.copy_headers)",
            header_file = "$(execpath //apriltag:robotpy-native-apriltag.copy_headers)/wpi/apriltag/AprilTagDetector.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::apriltag::AprilTagDetector", "wpi__apriltag__AprilTagDetector.hpp"),
                ("wpi::apriltag::AprilTagDetector::Config", "wpi__apriltag__AprilTagDetector__Config.hpp"),
                ("wpi::apriltag::AprilTagDetector::QuadThresholdParameters", "wpi__apriltag__AprilTagDetector__QuadThresholdParameters.hpp"),
                ("wpi::apriltag::AprilTagDetector::Results", "wpi__apriltag__AprilTagDetector__Results.hpp"),
            ],
        ),
        struct(
            class_name = "AprilTagPoseEstimate",
            yml_file = "semiwrap/AprilTagPoseEstimate.yml",
            header_root = "$(execpath //apriltag:robotpy-native-apriltag.copy_headers)",
            header_file = "$(execpath //apriltag:robotpy-native-apriltag.copy_headers)/wpi/apriltag/AprilTagPoseEstimate.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::apriltag::AprilTagPoseEstimate", "wpi__apriltag__AprilTagPoseEstimate.hpp"),
            ],
        ),
        struct(
            class_name = "AprilTagPoseEstimator",
            yml_file = "semiwrap/AprilTagPoseEstimator.yml",
            header_root = "$(execpath //apriltag:robotpy-native-apriltag.copy_headers)",
            header_file = "$(execpath //apriltag:robotpy-native-apriltag.copy_headers)/wpi/apriltag/AprilTagPoseEstimator.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::apriltag::AprilTagPoseEstimator", "wpi__apriltag__AprilTagPoseEstimator.hpp"),
                ("wpi::apriltag::AprilTagPoseEstimator::Config", "wpi__apriltag__AprilTagPoseEstimator__Config.hpp"),
            ],
        ),
    ]

    resolve_casters(
        name = "apriltag.resolve_casters",
        caster_deps = ["//wpimath/src/main/python:wpimath/wpimath-casters.pybind11.json", "//wpiutil/src/main/python:wpiutil/wpiutil-casters.pybind11.json"],
        casters_pkl_file = "apriltag.casters.pkl",
        dep_file = "apriltag.casters.d",
    )

    gen_libinit(
        name = "apriltag.gen_lib_init",
        output_file = "robotpy_apriltag/_init__apriltag.py",
        modules = ["native.apriltag._init_robotpy_native_apriltag", "wpiutil._init__wpiutil", "wpimath._init__wpimath"],
    )

    gen_pkgconf(
        name = "apriltag.gen_pkgconf",
        libinit_py = "robotpy_apriltag._init__apriltag",
        module_pkg_name = "robotpy_apriltag._apriltag",
        output_file = "apriltag.pc",
        pkg_name = "apriltag",
        install_path = "robotpy_apriltag",
        project_file = "pyproject.toml",
        package_root = "robotpy_apriltag/__init__.py",
    )

    gen_modinit_hpp(
        name = "apriltag.gen_modinit_hpp",
        input_dats = [x.class_name for x in APRILTAG_HEADER_GEN],
        libname = "_apriltag",
        output_file = "semiwrap_init.robotpy_apriltag._apriltag.hpp",
    )

    run_header_gen(
        name = "apriltag",
        casters_pickle = "apriltag.casters.pkl",
        header_gen_config = APRILTAG_HEADER_GEN,
        trampoline_subpath = "robotpy_apriltag",
        deps = header_to_dat_deps,
        local_native_libraries = [
            "//apriltag:robotpy-native-apriltag.copy_headers",
            "//telemetry:robotpy-native-telemetry.copy_headers",
            "//tunables:robotpy-native-tunables.copy_headers",
            "//wpimath:robotpy-native-wpimath.copy_headers",
            "//wpiutil:robotpy-native-wpiutil.copy_headers",
        ],
        name_transforms = NAME_TRANSFORMS,
    )

    create_pybind_library(
        name = "apriltag",
        install_path = "robotpy_apriltag/",
        extension_name = "_apriltag",
        generated_srcs = [":apriltag.generated_srcs"],
        semiwrap_header = [":apriltag.gen_modinit_hpp"],
        deps = [
            ":apriltag.tmpl_hdrs",
            ":apriltag.trampoline_hdrs",
            "//apriltag:apriltag",
            "//wpimath/src/main/python:wpimath_pybind_library",
            "//wpimath:wpimath",
            "//wpiutil/src/main/python:wpiutil_pybind_library",
            "//wpiutil:wpiutil",
        ],
        dynamic_deps = [
            "//apriltag:shared/apriltag",
            "//wpimath:shared/wpimath",
            "//wpiutil:shared/wpiutil",
        ],
        extra_hdrs = extra_hdrs,
        extra_srcs = srcs,
        includes = includes,
    )

    native.filegroup(
        name = "apriltag.generated_files",
        srcs = [
            "apriltag.gen_modinit_hpp.gen",
            "apriltag.header_gen_files",
            "apriltag.gen_pkgconf",
            "apriltag.gen_lib_init",
        ],
        tags = ["manual", "robotpy"],
    )

def define_pybind_library(name, pkgcfgs = [], extra_pybind_hdrs = [], extra_pyi_deps = [], extra_pyi_srcs = []):
    # Helper used to generate all files with one target.
    native.filegroup(
        name = "{}.generated_files".format(name),
        srcs = [
            "apriltag.generated_files",
        ],
        tags = ["manual", "robotpy"],
        visibility = ["//visibility:public"],
    )

    # Files that will be included in the wheel as data deps
    native.filegroup(
        name = "{}.generated_pkgcfg_files".format(name),
        srcs = [
            "robotpy_apriltag/apriltag.pc",
        ],
        tags = ["manual", "robotpy"],
        visibility = ["//visibility:public"],
    )

    # Contains all of the non-python files that need to be included in the wheel
    native.filegroup(
        name = "{}.extra_files".format(name),
        srcs = native.glob(["robotpy_apriltag/**"], exclude = ["robotpy_apriltag/**/*.py"]),
        tags = ["manual", "robotpy"],
    )

    generate_version_file(
        name = "{}.generate_version".format(name),
        output_file = "robotpy_apriltag/version.py",
        template = "//shared/bazel/rules/robotpy:version_template.in",
        version_variable = "ROBOTPY_VERSION",
    )

    make_pyi(
        name = "robotpy_apriltag._apriltag.make_pyi",
        package_name = "robotpy_apriltag._apriltag",
        output_files = [["robotpy_apriltag/_apriltag.pyi", "robotpy_apriltag/_apriltag.pyi"]],
        module_files = [["robotpy_apriltag", "robotpy_apriltag/__init__.py"], ["robotpy_apriltag._init__apriltag", "robotpy_apriltag/_init__apriltag.py"], ["robotpy_apriltag._apriltag", "robotpy_apriltag/_apriltag"]],
        package_srcs = extra_pyi_srcs,
        runner = ":{}.make_pyi_runner".format(name),
    )

    robotpy_library(
        name = name,
        distribution = "robotpy-apriltag",
        srcs = native.glob(["robotpy_apriltag/**/*.py"]) + [
            "robotpy_apriltag/_init__apriltag.py",
            "{}.generate_version".format(name),
        ],
        data = [
            "{}.generated_pkgcfg_files".format(name),
            "{}.extra_files".format(name),
            ":robotpy_apriltag/_apriltag",
            ":apriltag.trampoline_hdr_files",
        ],
        pyi_srcs = [
            ":robotpy_apriltag._apriltag.make_pyi",
        ],
        pyi_deps = extra_pyi_deps,
        imports = ["."],
        deps = [
            "//apriltag:robotpy-native-apriltag",
            "//wpimath/src/main/python",
            "//wpiutil/src/main/python",
        ],
        strip_path_prefixes = ["apriltag/src/main/python/"],
        summary = "RobotPy bindings for WPILib's AprilTag library",
        project_urls = {"Source code": "https://github.com/robotpy/mostrobotpy"},
        author_email = "RobotPy Development Team <robotpy@googlegroups.com>",
        requires = ["robotpy-native-apriltag==0.0.0", "robotpy-wpiutil==0.0.0", "robotpy-wpimath==0.0.0"],
        python_requires = ">=3.12",
        entry_points = {
            "pkg_config": ["apriltag = robotpy_apriltag"],
        },
        visibility = ["//visibility:public"],
    )

    update_yaml_files(
        name = "{}-update-yaml".format(name),
        yaml_output_directory = "semiwrap",
        extra_hdrs = extra_pybind_hdrs + [
            "//apriltag:robotpy-native-apriltag.copy_headers",
            "//telemetry:robotpy-native-telemetry.copy_headers",
            "//tunables:robotpy-native-tunables.copy_headers",
            "//wpimath:robotpy-native-wpimath.copy_headers",
            "//wpiutil:robotpy-native-wpiutil.copy_headers",
        ],
        package_root_file = "robotpy_apriltag/__init__.py",
        pkgcfgs = pkgcfgs,
        pyproject_toml = "pyproject.toml",
        yaml_files = native.glob(["semiwrap/**"]),
    )

    scan_headers(
        name = "{}-scan-headers".format(name),
        extra_hdrs = extra_pybind_hdrs + [
            "//apriltag:robotpy-native-apriltag.copy_headers",
        ],
        package_root_file = "robotpy_apriltag/__init__.py",
        pkgcfgs = pkgcfgs,
        pyproject_toml = "pyproject.toml",
    )

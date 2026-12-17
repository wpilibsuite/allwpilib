# THIS FILE IS AUTO GENERATED

load("//shared/bazel/rules/gen:gen-version-file.bzl", "generate_version_file")
load("//shared/bazel/rules/robotpy:robotpy_rules.bzl", "create_pybind_library", "robotpy_library")
load("//shared/bazel/rules/robotpy:semiwrap_helpers.bzl", "gen_libinit", "gen_modinit_hpp", "gen_pkgconf", "make_pyi", "resolve_casters", "run_header_gen")
load("//shared/bazel/rules/robotpy:semiwrap_tool_helpers.bzl", "scan_headers", "update_yaml_files")

def hal_simulation_extension(srcs = [], header_to_dat_deps = [], extra_hdrs = [], includes = []):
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

    HAL_SIMULATION_HEADER_GEN = [
        struct(
            class_name = "DriverStationData",
            yml_file = "semiwrap/simulation/DriverStationData.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/simulation/DriverStationData.h",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "MockHooks_c",
            yml_file = "semiwrap/simulation/MockHooks_c.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/simulation/MockHooks.h",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "MockHooks",
            yml_file = "semiwrap/simulation/MockHooks.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/simulation/MockHooks.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "NotifierData",
            yml_file = "semiwrap/simulation/NotifierData.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/simulation/NotifierData.h",
            tmpl_class_names = [],
            trampolines = [
                ("HALSIM_NotifierInfo", "__HALSIM_NotifierInfo.hpp"),
            ],
        ),
        struct(
            class_name = "Reset",
            yml_file = "semiwrap/simulation/Reset.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/simulation/Reset.h",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "SimDeviceData",
            yml_file = "semiwrap/simulation/SimDeviceData.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/simulation/SimDeviceData.h",
            tmpl_class_names = [],
            trampolines = [],
        ),
    ]

    resolve_casters(
        name = "hal_simulation.resolve_casters",
        caster_deps = ["//wpiutil/src/main/python:wpiutil/wpiutil-casters.pybind11.json"],
        casters_pkl_file = "hal_simulation.casters.pkl",
        dep_file = "hal_simulation.casters.d",
    )

    gen_libinit(
        name = "hal_simulation.gen_lib_init",
        output_file = "hal/simulation/_init__simulation.py",
        modules = ["native.wpihal._init_robotpy_native_wpihal", "wpiutil._init__wpiutil", "ntcore._init__ntcore"],
    )

    gen_pkgconf(
        name = "hal_simulation.gen_pkgconf",
        libinit_py = "hal.simulation._init__simulation",
        module_pkg_name = "hal.simulation._simulation",
        output_file = "hal_simulation.pc",
        pkg_name = "hal_simulation",
        install_path = "hal/simulation",
        project_file = "pyproject.toml",
        package_root = "hal/__init__.py",
    )

    gen_modinit_hpp(
        name = "hal_simulation.gen_modinit_hpp",
        input_dats = [x.class_name for x in HAL_SIMULATION_HEADER_GEN],
        libname = "_simulation",
        output_file = "semiwrap_init.hal.simulation._simulation.hpp",
    )

    run_header_gen(
        name = "hal_simulation",
        casters_pickle = "hal_simulation.casters.pkl",
        header_gen_config = HAL_SIMULATION_HEADER_GEN,
        trampoline_subpath = "hal/simulation",
        deps = header_to_dat_deps,
        local_native_libraries = [
            "//datalog:robotpy-native-datalog.copy_headers",
            "//hal:robotpy-native-wpihal.copy_headers",
            "//ntcore:robotpy-native-ntcore.copy_headers",
            "//wpinet:robotpy-native-wpinet.copy_headers",
            "//wpiutil:robotpy-native-wpiutil.copy_headers",
        ],
        name_transforms = NAME_TRANSFORMS,
    )

    create_pybind_library(
        name = "hal_simulation",
        install_path = "hal/simulation/",
        extension_name = "_simulation",
        generated_srcs = [":hal_simulation.generated_srcs"],
        semiwrap_header = [":hal_simulation.gen_modinit_hpp"],
        deps = [
            ":hal_simulation.tmpl_hdrs",
            ":hal_simulation.trampoline_hdrs",
            "//hal:wpiHal",
            "//ntcore/src/main/python:ntcore_pybind_library",
            "//ntcore:ntcore",
            "//wpiutil/src/main/python:wpiutil_pybind_library",
            "//wpiutil:wpiutil",
        ],
        dynamic_deps = [
            "//hal:shared/wpiHal",
            "//ntcore:shared/ntcore",
            "//wpiutil:shared/wpiutil",
        ],
        extra_hdrs = extra_hdrs,
        extra_srcs = srcs,
        includes = includes,
    )

    native.filegroup(
        name = "hal_simulation.generated_files",
        srcs = [
            "hal_simulation.gen_modinit_hpp.gen",
            "hal_simulation.header_gen_files",
            "hal_simulation.gen_pkgconf",
            "hal_simulation.gen_lib_init",
        ],
        tags = ["manual", "robotpy"],
    )

def wpihal_extension(srcs = [], header_to_dat_deps = [], extra_hdrs = [], includes = []):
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

    WPIHAL_HEADER_GEN = [
        struct(
            class_name = "CANAPITypes",
            yml_file = "semiwrap/CANAPITypes.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/CANAPITypes.h",
            tmpl_class_names = [],
            trampolines = [
                ("HAL_CANMessage", "__HAL_CANMessage.hpp"),
                ("HAL_CANReceiveMessage", "__HAL_CANReceiveMessage.hpp"),
            ],
        ),
        struct(
            class_name = "DriverStation_c",
            yml_file = "semiwrap/DriverStation_c.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/DriverStation.h",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "DriverStation",
            yml_file = "semiwrap/DriverStation.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/DriverStation.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "DriverStationTypes_c",
            yml_file = "semiwrap/DriverStationTypes_c.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/DriverStationTypes.h",
            tmpl_class_names = [],
            trampolines = [
                ("HAL_ControlWord", "__HAL_ControlWord.hpp"),
                ("HAL_JoystickAxes", "__HAL_JoystickAxes.hpp"),
                ("HAL_JoystickPOVs", "__HAL_JoystickPOVs.hpp"),
                ("HAL_JoystickButtons", "__HAL_JoystickButtons.hpp"),
                ("HAL_JoystickDescriptor", "__HAL_JoystickDescriptor.hpp"),
                ("HAL_MatchInfo", "__HAL_MatchInfo.hpp"),
                ("HAL_JoystickTouchpadFinger", "__HAL_JoystickTouchpadFinger.hpp"),
                ("HAL_JoystickTouchpad", "__HAL_JoystickTouchpad.hpp"),
                ("HAL_JoystickTouchpads", "__HAL_JoystickTouchpads.hpp"),
                ("HAL_OpModeOption", "__HAL_OpModeOption.hpp"),
                ("HAL_GameData", "__HAL_GameData.hpp"),
            ],
        ),
        struct(
            class_name = "DriverStationTypes",
            yml_file = "semiwrap/DriverStationTypes.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/DriverStationTypes.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::hal::ControlWord", "wpi__hal__ControlWord.hpp"),
            ],
        ),
        struct(
            class_name = "Extensions",
            yml_file = "semiwrap/Extensions.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/Extensions.h",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "HAL",
            yml_file = "semiwrap/HAL.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/HAL.h",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "Main",
            yml_file = "semiwrap/Main.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/Main.h",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "Notifier_c",
            yml_file = "semiwrap/Notifier_c.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/Notifier.h",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "Notifier",
            yml_file = "semiwrap/Notifier.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/Notifier.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "SimDevice_c",
            yml_file = "semiwrap/SimDevice_c.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/SimDevice.h",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "SimDevice",
            yml_file = "semiwrap/SimDevice.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/SimDevice.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::hal::SimValue", "wpi__hal__SimValue.hpp"),
                ("wpi::hal::SimInt", "wpi__hal__SimInt.hpp"),
                ("wpi::hal::SimLong", "wpi__hal__SimLong.hpp"),
                ("wpi::hal::SimDouble", "wpi__hal__SimDouble.hpp"),
                ("wpi::hal::SimEnum", "wpi__hal__SimEnum.hpp"),
                ("wpi::hal::SimBoolean", "wpi__hal__SimBoolean.hpp"),
                ("wpi::hal::SimDevice", "wpi__hal__SimDevice.hpp"),
            ],
        ),
        struct(
            class_name = "Threads",
            yml_file = "semiwrap/Threads.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/Threads.h",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "UsageReporting",
            yml_file = "semiwrap/UsageReporting.yml",
            header_root = "$(execpath //hal:robotpy-native-wpihal.copy_headers)",
            header_file = "$(execpath //hal:robotpy-native-wpihal.copy_headers)/wpi/hal/UsageReporting.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
    ]

    resolve_casters(
        name = "wpihal.resolve_casters",
        caster_deps = ["//wpiutil/src/main/python:wpiutil/wpiutil-casters.pybind11.json"],
        casters_pkl_file = "wpihal.casters.pkl",
        dep_file = "wpihal.casters.d",
    )

    gen_libinit(
        name = "wpihal.gen_lib_init",
        output_file = "hal/_init__wpi_hal.py",
        modules = ["native.wpihal._init_robotpy_native_wpihal", "wpiutil._init__wpiutil", "ntcore._init__ntcore"],
    )

    gen_pkgconf(
        name = "wpihal.gen_pkgconf",
        libinit_py = "hal._init__wpi_hal",
        module_pkg_name = "hal._wpi_hal",
        output_file = "wpihal.pc",
        pkg_name = "wpihal",
        install_path = "hal",
        project_file = "pyproject.toml",
        package_root = "hal/__init__.py",
    )

    gen_modinit_hpp(
        name = "wpihal.gen_modinit_hpp",
        input_dats = [x.class_name for x in WPIHAL_HEADER_GEN],
        libname = "_wpi_hal",
        output_file = "semiwrap_init.hal._wpi_hal.hpp",
    )

    run_header_gen(
        name = "wpihal",
        casters_pickle = "wpihal.casters.pkl",
        header_gen_config = WPIHAL_HEADER_GEN,
        trampoline_subpath = "hal",
        deps = header_to_dat_deps,
        local_native_libraries = [
            "//datalog:robotpy-native-datalog.copy_headers",
            "//hal:robotpy-native-wpihal.copy_headers",
            "//ntcore:robotpy-native-ntcore.copy_headers",
            "//wpinet:robotpy-native-wpinet.copy_headers",
            "//wpiutil:robotpy-native-wpiutil.copy_headers",
        ],
        name_transforms = NAME_TRANSFORMS,
    )

    create_pybind_library(
        name = "wpihal",
        install_path = "hal/",
        extension_name = "_wpi_hal",
        generated_srcs = [":wpihal.generated_srcs"],
        semiwrap_header = [":wpihal.gen_modinit_hpp"],
        deps = [
            ":wpihal.tmpl_hdrs",
            ":wpihal.trampoline_hdrs",
            "//hal:wpiHal",
            "//ntcore/src/main/python:ntcore_pybind_library",
            "//ntcore:ntcore",
            "//wpiutil/src/main/python:wpiutil_pybind_library",
            "//wpiutil:wpiutil",
        ],
        dynamic_deps = [
            "//hal:shared/wpiHal",
            "//ntcore:shared/ntcore",
            "//wpiutil:shared/wpiutil",
        ],
        extra_hdrs = extra_hdrs,
        extra_srcs = srcs,
        includes = includes,
    )

    native.filegroup(
        name = "wpihal.generated_files",
        srcs = [
            "wpihal.gen_modinit_hpp.gen",
            "wpihal.header_gen_files",
            "wpihal.gen_pkgconf",
            "wpihal.gen_lib_init",
        ],
        tags = ["manual", "robotpy"],
    )

def define_pybind_library(name, pkgcfgs = [], extra_pybind_hdrs = [], extra_pyi_deps = [], extra_pyi_srcs = []):
    # Helper used to generate all files with one target.
    native.filegroup(
        name = "{}.generated_files".format(name),
        srcs = [
            "hal_simulation.generated_files",
            "wpihal.generated_files",
        ],
        tags = ["manual", "robotpy"],
        visibility = ["//visibility:public"],
    )

    # Files that will be included in the wheel as data deps
    native.filegroup(
        name = "{}.generated_pkgcfg_files".format(name),
        srcs = [
            "hal/simulation/hal_simulation.pc",
            "hal/wpihal.pc",
        ],
        tags = ["manual", "robotpy"],
        visibility = ["//visibility:public"],
    )

    # Contains all of the non-python files that need to be included in the wheel
    native.filegroup(
        name = "{}.extra_files".format(name),
        srcs = native.glob(["hal/**"], exclude = ["hal/**/*.py"]),
        tags = ["manual", "robotpy"],
    )

    generate_version_file(
        name = "{}.generate_version".format(name),
        output_file = "hal/version.py",
        template = "//shared/bazel/rules/robotpy:version_template.in",
        version_variable = "ROBOTPY_VERSION",
    )

    make_pyi(
        name = "hal.simulation._simulation.make_pyi",
        package_name = "hal.simulation._simulation",
        output_files = [["hal/simulation/_simulation.pyi", "hal/simulation/_simulation.pyi"]],
        module_files = [["hal.simulation", "hal/simulation/__init__.py"], ["hal.simulation._init__simulation", "hal/simulation/_init__simulation.py"], ["hal.simulation._simulation", "hal/simulation/_simulation"], ["hal", "hal/__init__.py"], ["hal._init__wpi_hal", "hal/_init__wpi_hal.py"], ["hal._wpi_hal", "hal/_wpi_hal"]],
        package_srcs = extra_pyi_srcs,
        runner = ":{}.make_pyi_runner".format(name),
    )

    make_pyi(
        name = "hal._wpi_hal.make_pyi",
        package_name = "hal._wpi_hal",
        output_files = [["hal/_wpi_hal.pyi", "hal/_wpi_hal.pyi"]],
        module_files = [["hal.simulation", "hal/simulation/__init__.py"], ["hal.simulation._init__simulation", "hal/simulation/_init__simulation.py"], ["hal.simulation._simulation", "hal/simulation/_simulation"], ["hal", "hal/__init__.py"], ["hal._init__wpi_hal", "hal/_init__wpi_hal.py"], ["hal._wpi_hal", "hal/_wpi_hal"]],
        package_srcs = extra_pyi_srcs,
        runner = ":{}.make_pyi_runner".format(name),
    )

    robotpy_library(
        name = name,
        distribution = "robotpy-hal",
        srcs = native.glob(["hal/**/*.py"]) + [
            "hal/simulation/_init__simulation.py",
            "hal/_init__wpi_hal.py",
            "{}.generate_version".format(name),
        ],
        data = [
            "{}.generated_pkgcfg_files".format(name),
            "{}.extra_files".format(name),
            ":hal/simulation/_simulation",
            ":hal/_wpi_hal",
            ":hal_simulation.trampoline_hdr_files",
            ":wpihal.trampoline_hdr_files",
        ],
        pyi_srcs = [
            ":hal.simulation._simulation.make_pyi",
            ":hal._wpi_hal.make_pyi",
        ],
        pyi_deps = extra_pyi_deps,
        imports = ["."],
        deps = [
            "//hal:robotpy-native-wpihal",
            "//ntcore/src/main/python",
            "//wpiutil/src/main/python",
        ],
        strip_path_prefixes = ["hal/src/main/python/"],
        summary = "Binary wrapper for WPILib HAL",
        project_urls = {"Source code": "https://github.com/robotpy/mostrobotpy"},
        author_email = "RobotPy Development Team <robotpy@googlegroups.com>",
        requires = ["pyntcore==0.0.0", "robotpy-native-wpihal==0.0.0", "robotpy-wpiutil==0.0.0"],
        python_requires = ">=3.12",
        entry_points = {
            "pkg_config": ["hal_simulation = hal.simulation", "wpihal = hal"],
        },
        visibility = ["//visibility:public"],
    )

    update_yaml_files(
        name = "{}-update-yaml".format(name),
        yaml_output_directory = "semiwrap",
        extra_hdrs = extra_pybind_hdrs + [
            "//datalog:robotpy-native-datalog.copy_headers",
            "//hal:robotpy-native-wpihal.copy_headers",
            "//ntcore:robotpy-native-ntcore.copy_headers",
            "//wpinet:robotpy-native-wpinet.copy_headers",
            "//wpiutil:robotpy-native-wpiutil.copy_headers",
        ],
        package_root_file = "hal/__init__.py",
        pkgcfgs = pkgcfgs,
        pyproject_toml = "pyproject.toml",
        yaml_files = native.glob(["semiwrap/**"]),
    )

    scan_headers(
        name = "{}-scan-headers".format(name),
        extra_hdrs = extra_pybind_hdrs + [
            "//hal:robotpy-native-wpihal.copy_headers",
        ],
        package_root_file = "hal/__init__.py",
        pkgcfgs = pkgcfgs,
        pyproject_toml = "pyproject.toml",
    )

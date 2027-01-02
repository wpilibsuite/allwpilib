# THIS FILE IS AUTO GENERATED

load("@allwpilib_pip_deps//:requirements.bzl", "requirement")
load("//shared/bazel/rules/gen:gen-version-file.bzl", "generate_version_file")
load("//shared/bazel/rules/robotpy:robotpy_rules.bzl", "create_pybind_library", "robotpy_library")
load("//shared/bazel/rules/robotpy:semiwrap_helpers.bzl", "gen_libinit", "gen_modinit_hpp", "gen_pkgconf", "make_pyi", "resolve_casters", "run_header_gen")
load("//shared/bazel/rules/robotpy:semiwrap_tool_helpers.bzl", "create_imports", "scan_headers", "update_yaml_files")

def wpilog_extension(srcs = [], header_to_dat_deps = [], extra_hdrs = [], includes = []):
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

    WPILOG_HEADER_GEN = [
        struct(
            class_name = "DataLog",
            yml_file = "semiwrap/DataLog.yml",
            header_root = "$(execpath //datalog:robotpy-native-datalog.copy_headers)",
            header_file = "$(execpath //datalog:robotpy-native-datalog.copy_headers)/wpi/datalog/DataLog.hpp",
            tmpl_class_names = [
                ("DataLog_tmpl1", "StructLogEntry"),
                ("DataLog_tmpl2", "StructArrayLogEntry"),
                ("DataLog_tmpl3", "_RawLogEntryImpl"),
                ("DataLog_tmpl4", "_BooleanLogEntryImpl"),
                ("DataLog_tmpl5", "_IntegerLogEntryImpl"),
                ("DataLog_tmpl6", "_FloatLogEntryImpl"),
                ("DataLog_tmpl7", "_DoubleLogEntryImpl"),
                ("DataLog_tmpl8", "_StringLogEntryImpl"),
                ("DataLog_tmpl9", "_BooleanArrayLogEntryImpl"),
                ("DataLog_tmpl10", "_IntegerArrayLogEntryImpl"),
                ("DataLog_tmpl11", "_FloatArrayLogEntryImpl"),
                ("DataLog_tmpl12", "_DoubleArrayLogEntryImpl"),
                ("DataLog_tmpl13", "_StringArrayLogEntryImpl"),
            ],
            trampolines = [
                ("wpi::log::DataLog", "wpi__log__DataLog.hpp"),
                ("wpi::log::DataLogEntry", "wpi__log__DataLogEntry.hpp"),
                ("wpi::log::DataLogValueEntryImpl", "wpi__log__DataLogValueEntryImpl.hpp"),
                ("wpi::log::RawLogEntry", "wpi__log__RawLogEntry.hpp"),
                ("wpi::log::BooleanLogEntry", "wpi__log__BooleanLogEntry.hpp"),
                ("wpi::log::IntegerLogEntry", "wpi__log__IntegerLogEntry.hpp"),
                ("wpi::log::FloatLogEntry", "wpi__log__FloatLogEntry.hpp"),
                ("wpi::log::DoubleLogEntry", "wpi__log__DoubleLogEntry.hpp"),
                ("wpi::log::StringLogEntry", "wpi__log__StringLogEntry.hpp"),
                ("wpi::log::BooleanArrayLogEntry", "wpi__log__BooleanArrayLogEntry.hpp"),
                ("wpi::log::IntegerArrayLogEntry", "wpi__log__IntegerArrayLogEntry.hpp"),
                ("wpi::log::FloatArrayLogEntry", "wpi__log__FloatArrayLogEntry.hpp"),
                ("wpi::log::DoubleArrayLogEntry", "wpi__log__DoubleArrayLogEntry.hpp"),
                ("wpi::log::StringArrayLogEntry", "wpi__log__StringArrayLogEntry.hpp"),
                ("wpi::log::StructLogEntry", "wpi__log__StructLogEntry.hpp"),
                ("wpi::log::StructArrayLogEntry", "wpi__log__StructArrayLogEntry.hpp"),
            ],
        ),
        struct(
            class_name = "DataLogBackgroundWriter",
            yml_file = "semiwrap/DataLogBackgroundWriter.yml",
            header_root = "$(execpath //datalog:robotpy-native-datalog.copy_headers)",
            header_file = "$(execpath //datalog:robotpy-native-datalog.copy_headers)/wpi/datalog/DataLogBackgroundWriter.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::log::DataLogBackgroundWriter", "wpi__log__DataLogBackgroundWriter.hpp"),
            ],
        ),
        struct(
            class_name = "DataLogReader",
            yml_file = "semiwrap/DataLogReader.yml",
            header_root = "$(execpath //datalog:robotpy-native-datalog.copy_headers)",
            header_file = "$(execpath //datalog:robotpy-native-datalog.copy_headers)/wpi/datalog/DataLogReader.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::log::StartRecordData", "wpi__log__StartRecordData.hpp"),
                ("wpi::log::MetadataRecordData", "wpi__log__MetadataRecordData.hpp"),
                ("wpi::log::DataLogRecord", "wpi__log__DataLogRecord.hpp"),
                ("wpi::log::DataLogReader", "wpi__log__DataLogReader.hpp"),
            ],
        ),
        struct(
            class_name = "DataLogWriter",
            yml_file = "semiwrap/DataLogWriter.yml",
            header_root = "$(execpath //datalog:robotpy-native-datalog.copy_headers)",
            header_file = "$(execpath //datalog:robotpy-native-datalog.copy_headers)/wpi/datalog/DataLogWriter.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::log::DataLogWriter", "wpi__log__DataLogWriter.hpp"),
            ],
        ),
    ]

    resolve_casters(
        name = "wpilog.resolve_casters",
        caster_deps = ["//wpiutil/src/main/python:wpiutil/wpiutil-casters.pybind11.json"],
        casters_pkl_file = "wpilog.casters.pkl",
        dep_file = "wpilog.casters.d",
    )

    gen_libinit(
        name = "wpilog.gen_lib_init",
        output_file = "wpilog/_init__wpilog.py",
        modules = ["native.datalog._init_robotpy_native_datalog", "wpiutil._init__wpiutil"],
    )

    gen_pkgconf(
        name = "wpilog.gen_pkgconf",
        libinit_py = "wpilog._init__wpilog",
        module_pkg_name = "wpilog._wpilog",
        output_file = "wpilog.pc",
        pkg_name = "wpilog",
        install_path = "wpilog",
        project_file = "pyproject.toml",
        package_root = "wpilog/__init__.py",
    )

    gen_modinit_hpp(
        name = "wpilog.gen_modinit_hpp",
        input_dats = [x.class_name for x in WPILOG_HEADER_GEN],
        libname = "_wpilog",
        output_file = "semiwrap_init.wpilog._wpilog.hpp",
    )

    run_header_gen(
        name = "wpilog",
        casters_pickle = "wpilog.casters.pkl",
        header_gen_config = WPILOG_HEADER_GEN,
        trampoline_subpath = "wpilog",
        deps = header_to_dat_deps,
        local_native_libraries = [
            "//datalog:robotpy-native-datalog.copy_headers",
            "//wpiutil:robotpy-native-wpiutil.copy_headers",
        ],
        name_transforms = NAME_TRANSFORMS,
    )

    create_pybind_library(
        name = "wpilog",
        install_path = "wpilog/",
        extension_name = "_wpilog",
        generated_srcs = [":wpilog.generated_srcs"],
        semiwrap_header = [":wpilog.gen_modinit_hpp"],
        deps = [
            ":wpilog.tmpl_hdrs",
            ":wpilog.trampoline_hdrs",
            "//datalog:datalog",
            "//wpiutil/src/main/python:wpiutil_pybind_library",
            "//wpiutil:wpiutil",
        ],
        dynamic_deps = [
            "//datalog:shared/datalog",
            "//wpiutil:shared/wpiutil",
        ],
        extra_hdrs = extra_hdrs,
        extra_srcs = srcs,
        includes = includes,
    )

    native.filegroup(
        name = "wpilog.generated_files",
        srcs = [
            "wpilog.gen_modinit_hpp.gen",
            "wpilog.header_gen_files",
            "wpilog.gen_pkgconf",
            "wpilog.gen_lib_init",
        ],
        tags = ["manual", "robotpy"],
    )

def define_pybind_library(name, pkgcfgs = [], extra_pybind_hdrs = [], extra_pyi_deps = [], extra_pyi_srcs = []):
    # Helper used to generate all files with one target.
    native.filegroup(
        name = "{}.generated_files".format(name),
        srcs = [
            "wpilog.generated_files",
        ],
        tags = ["manual", "robotpy"],
        visibility = ["//visibility:public"],
    )

    # Files that will be included in the wheel as data deps
    native.filegroup(
        name = "{}.generated_pkgcfg_files".format(name),
        srcs = [
            "wpilog/wpilog.pc",
        ],
        tags = ["manual", "robotpy"],
        visibility = ["//visibility:public"],
    )

    # Contains all of the non-python files that need to be included in the wheel
    native.filegroup(
        name = "{}.extra_files".format(name),
        srcs = native.glob(["wpilog/**"], exclude = ["wpilog/**/*.py"]),
        tags = ["manual", "robotpy"],
    )

    generate_version_file(
        name = "{}.generate_version".format(name),
        output_file = "wpilog/version.py",
        template = "//shared/bazel/rules/robotpy:version_template.in",
        version_variable = "ROBOTPY_VERSION",
    )

    make_pyi(
        name = "wpilog._wpilog.make_pyi",
        package_name = "wpilog._wpilog",
        output_files = [["wpilog/_wpilog.pyi", "wpilog/_wpilog.pyi"]],
        module_files = [["wpilog", "wpilog/__init__.py"], ["wpilog._init__wpilog", "wpilog/_init__wpilog.py"], ["wpilog._wpilog", "wpilog/_wpilog"]],
        package_srcs = extra_pyi_srcs,
        runner = ":{}.make_pyi_runner".format(name),
    )

    robotpy_library(
        name = name,
        distribution = "robotpy-wpilog",
        srcs = native.glob(["wpilog/**/*.py"]) + [
            "wpilog/_init__wpilog.py",
            "{}.generate_version".format(name),
        ],
        data = [
            "{}.generated_pkgcfg_files".format(name),
            "{}.extra_files".format(name),
            ":wpilog/_wpilog",
            ":wpilog.trampoline_hdr_files",
        ],
        pyi_srcs = [
            ":wpilog._wpilog.make_pyi",
        ],
        pyi_deps = extra_pyi_deps,
        imports = ["."],
        deps = [
            "//datalog:robotpy-native-datalog",
            "//wpiutil/src/main/python",
            requirement("protobuf"),
        ],
        strip_path_prefixes = ["datalog/src/main/python/"],
        summary = "Binary wrapper for WPILib logging library",
        project_urls = {"Source code": "https://github.com/robotpy/mostrobotpy"},
        author_email = "RobotPy Development Team <robotpy@googlegroups.com>",
        requires = ["robotpy-native-datalog==0.0.0", "robotpy-wpiutil==0.0.0", "protobuf>=7.36.2,<8"],
        python_requires = ">=3.12",
        entry_points = {
            "pkg_config": ["wpilog = wpilog"],
        },
        visibility = ["//visibility:public"],
    )

    create_imports(
        name = "{}-create-imports".format(name),
        extra_deps = extra_pyi_deps,
        include_root_prefix = "",
        library = ":{}".format(name),
        update_init = ["wpilog"],
    )

    update_yaml_files(
        name = "{}-update-yaml".format(name),
        yaml_output_directory = "semiwrap",
        extra_hdrs = extra_pybind_hdrs + [
            "//datalog:robotpy-native-datalog.copy_headers",
            "//wpiutil:robotpy-native-wpiutil.copy_headers",
        ],
        package_root_file = "wpilog/__init__.py",
        pkgcfgs = pkgcfgs,
        pyproject_toml = "pyproject.toml",
        yaml_files = native.glob(["semiwrap/**"]),
    )

    scan_headers(
        name = "{}-scan-headers".format(name),
        extra_hdrs = extra_pybind_hdrs + [
            "//datalog:robotpy-native-datalog.copy_headers",
        ],
        package_root_file = "wpilog/__init__.py",
        pkgcfgs = pkgcfgs,
        pyproject_toml = "pyproject.toml",
    )

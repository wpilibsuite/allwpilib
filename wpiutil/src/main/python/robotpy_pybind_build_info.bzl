# THIS FILE IS AUTO GENERATED

load("@allwpilib_pip_deps//:requirements.bzl", "requirement")
load("@rules_cc//cc:cc_library.bzl", "cc_library")
load("//shared/bazel/rules/gen:gen-version-file.bzl", "generate_version_file")
load("//shared/bazel/rules/robotpy:robotpy_rules.bzl", "create_pybind_library", "robotpy_library")
load("//shared/bazel/rules/robotpy:semiwrap_helpers.bzl", "gen_libinit", "gen_modinit_hpp", "gen_pkgconf", "make_pyi", "publish_casters", "resolve_casters", "run_header_gen")
load("//shared/bazel/rules/robotpy:semiwrap_tool_helpers.bzl", "create_imports", "scan_headers", "update_yaml_files")

def wpiutil_extension(srcs = [], header_to_dat_deps = [], extra_hdrs = [], includes = []):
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

    WPIUTIL_HEADER_GEN = [
        struct(
            class_name = "Color",
            yml_file = "semiwrap/Color.yml",
            header_root = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)",
            header_file = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)/wpi/util/Color.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::util::Color", "wpi__util__Color.hpp"),
            ],
        ),
        struct(
            class_name = "Color8Bit",
            yml_file = "semiwrap/Color8Bit.yml",
            header_root = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)",
            header_file = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)/wpi/util/Color8Bit.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::util::Color8Bit", "wpi__util__Color8Bit.hpp"),
            ],
        ),
        struct(
            class_name = "StackTrace",
            yml_file = "semiwrap/StackTrace.yml",
            header_root = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)",
            header_file = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)/wpi/util/StackTrace.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "Synchronization",
            yml_file = "semiwrap/Synchronization.yml",
            header_root = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)",
            header_file = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)/wpi/util/Synchronization.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "PixelFormat",
            yml_file = "semiwrap/PixelFormat.yml",
            header_root = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)",
            header_file = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)/wpi/util/PixelFormat.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "RawFrame_c",
            yml_file = "semiwrap/RawFrame_c.yml",
            header_root = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)",
            header_file = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)/wpi/util/RawFrame.h",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "RawFrame",
            yml_file = "semiwrap/RawFrame.yml",
            header_root = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)",
            header_file = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)/wpi/util/RawFrame.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "Timestamp",
            yml_file = "semiwrap/Timestamp.yml",
            header_root = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)",
            header_file = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)/wpi/util/timestamp.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "Alert",
            yml_file = "semiwrap/Alert.yml",
            header_root = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)",
            header_file = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)/wpi/util/Alert.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::util::Alert", "wpi__util__Alert.hpp"),
            ],
        ),
        struct(
            class_name = "UsageReporting",
            yml_file = "semiwrap/UsageReporting.yml",
            header_root = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)",
            header_file = "$(execpath //wpiutil:robotpy-native-wpiutil.copy_headers)/wpi/util/UsageReporting.hpp",
            tmpl_class_names = [],
            trampolines = [],
        ),
        struct(
            class_name = "WPyStruct",
            yml_file = "semiwrap/WPyStruct.yml",
            header_root = "wpiutil/src/main/python/wpiutil",
            header_file = "wpiutil/src/main/python/wpiutil/src/wpistruct/wpystruct_fns.h",
            tmpl_class_names = [],
            trampolines = [],
        ),
    ]

    resolve_casters(
        name = "wpiutil.resolve_casters",
        caster_deps = [":wpiutil/wpiutil-casters.pybind11.json"],
        casters_pkl_file = "wpiutil.casters.pkl",
        dep_file = "wpiutil.casters.d",
    )

    gen_libinit(
        name = "wpiutil.gen_lib_init",
        output_file = "wpiutil/_init__wpiutil.py",
        modules = ["native.wpiutil._init_robotpy_native_wpiutil"],
    )

    gen_pkgconf(
        name = "wpiutil.gen_pkgconf",
        libinit_py = "wpiutil._init__wpiutil",
        module_pkg_name = "wpiutil._wpiutil",
        output_file = "wpiutil.pc",
        pkg_name = "wpiutil",
        install_path = "wpiutil",
        project_file = "pyproject.toml",
        package_root = "wpiutil/__init__.py",
    )

    gen_modinit_hpp(
        name = "wpiutil.gen_modinit_hpp",
        input_dats = [x.class_name for x in WPIUTIL_HEADER_GEN],
        libname = "_wpiutil",
        output_file = "semiwrap_init.wpiutil._wpiutil.hpp",
    )

    run_header_gen(
        name = "wpiutil",
        casters_pickle = "wpiutil.casters.pkl",
        header_gen_config = WPIUTIL_HEADER_GEN,
        trampoline_subpath = "wpiutil",
        deps = header_to_dat_deps,
        local_native_libraries = [
            "//wpiutil:robotpy-native-wpiutil.copy_headers",
        ],
        name_transforms = NAME_TRANSFORMS,
    )

    create_pybind_library(
        name = "wpiutil",
        install_path = "wpiutil/",
        extension_name = "_wpiutil",
        generated_srcs = [":wpiutil.generated_srcs"],
        semiwrap_header = [":wpiutil.gen_modinit_hpp"],
        deps = [
            ":wpiutil.tmpl_hdrs",
            ":wpiutil.trampoline_hdrs",
            "//wpiutil/src/main/python:wpiutil-casters",
            "//wpiutil:wpiutil",
        ],
        dynamic_deps = [
            "//wpiutil:shared/wpiutil",
        ],
        extra_hdrs = extra_hdrs,
        extra_srcs = srcs,
        includes = includes,
    )

    native.filegroup(
        name = "wpiutil.generated_files",
        srcs = [
            "wpiutil.gen_modinit_hpp.gen",
            "wpiutil.header_gen_files",
            "wpiutil.gen_pkgconf",
            "wpiutil.gen_lib_init",
        ],
        tags = ["manual", "robotpy"],
    )

def publish_library_casters():
    publish_casters(
        name = "publish_casters",
        caster_name = "wpiutil-casters",
        output_json = "wpiutil/wpiutil-casters.pybind11.json",
        output_pc = "wpiutil/wpiutil-casters.pc",
        project_config = "pyproject.toml",
        package_root = "wpiutil/__init__.py",
        typecasters_srcs = native.glob(["wpiutil/src/type_casters/**", "wpiutil/src/wpistruct/**"]),
    )

    cc_library(
        name = "wpiutil-casters",
        hdrs = native.glob(["wpiutil/src/type_casters/*.h", "wpiutil/src/wpistruct/*.h"]),
        includes = ["wpiutil/src/type_casters", "wpiutil/src/wpistruct"],
        visibility = ["//visibility:public"],
        tags = ["robotpy"],
    )

def define_pybind_library(name, pkgcfgs = [], extra_pybind_hdrs = [], extra_pyi_deps = [], extra_pyi_srcs = []):
    # Helper used to generate all files with one target.
    native.filegroup(
        name = "{}.generated_files".format(name),
        srcs = [
            "wpiutil.generated_files",
        ],
        tags = ["manual", "robotpy"],
        visibility = ["//visibility:public"],
    )

    # Files that will be included in the wheel as data deps
    native.filegroup(
        name = "{}.generated_pkgcfg_files".format(name),
        srcs = [
            "wpiutil/wpiutil.pc",
            "wpiutil/wpiutil-casters.pc",
            "wpiutil/wpiutil-casters.pybind11.json",
        ],
        tags = ["manual", "robotpy"],
        visibility = ["//visibility:public"],
    )

    # Contains all of the non-python files that need to be included in the wheel
    native.filegroup(
        name = "{}.extra_files".format(name),
        srcs = native.glob(["wpiutil/**"], exclude = ["wpiutil/**/*.py"]),
        tags = ["manual", "robotpy"],
    )

    generate_version_file(
        name = "{}.generate_version".format(name),
        output_file = "wpiutil/version.py",
        template = "//shared/bazel/rules/robotpy:version_template.in",
        version_variable = "ROBOTPY_VERSION",
    )

    make_pyi(
        name = "wpiutil._wpiutil.make_pyi",
        package_name = "wpiutil._wpiutil",
        output_files = [["wpiutil/_wpiutil/__init__.pyi", "wpiutil/_wpiutil/__init__.pyi"], ["wpiutil/_wpiutil/sync.pyi", "wpiutil/_wpiutil/sync.pyi"], ["wpiutil/_wpiutil/wpistruct.pyi", "wpiutil/_wpiutil/wpistruct.pyi"]],
        module_files = [["wpiutil", "wpiutil/__init__.py"], ["wpiutil._init__wpiutil", "wpiutil/_init__wpiutil.py"], ["wpiutil._wpiutil", "wpiutil/_wpiutil"]],
        package_srcs = extra_pyi_srcs,
        runner = ":{}.make_pyi_runner".format(name),
    )

    robotpy_library(
        name = name,
        distribution = "robotpy-wpiutil",
        srcs = native.glob(["wpiutil/**/*.py"]) + [
            "wpiutil/_init__wpiutil.py",
            "{}.generate_version".format(name),
        ],
        data = [
            "{}.generated_pkgcfg_files".format(name),
            "{}.extra_files".format(name),
            ":wpiutil/_wpiutil",
            ":wpiutil.trampoline_hdr_files",
        ],
        pyi_srcs = [
            ":wpiutil._wpiutil.make_pyi",
        ],
        pyi_deps = extra_pyi_deps,
        imports = ["."],
        deps = [
            "//wpiutil:robotpy-native-wpiutil",
            requirement("protobuf"),
        ],
        strip_path_prefixes = ["wpiutil/src/main/python/"],
        summary = "Binary wrapper for WPILib utilities library",
        project_urls = {"Source code": "https://github.com/robotpy/mostrobotpy"},
        author_email = "RobotPy Development Team <robotpy@googlegroups.com>",
        requires = ["robotpy-native-wpiutil==0.0.0", "protobuf>=7.36.2,<8"],
        python_requires = ">=3.12",
        entry_points = {
            "pkg_config": ["wpiutil-casters = wpiutil", "wpiutil = wpiutil"],
        },
        visibility = ["//visibility:public"],
    )

    create_imports(
        name = "{}-create-imports".format(name),
        extra_deps = extra_pyi_deps,
        include_root_prefix = "",
        library = ":{}".format(name),
        update_init = ["wpiutil", "wpiutil.sync wpiutil._wpiutil.sync", "wpiutil.wpistruct wpiutil._wpiutil.wpistruct"],
    )

    update_yaml_files(
        name = "{}-update-yaml".format(name),
        yaml_output_directory = "semiwrap",
        extra_hdrs = extra_pybind_hdrs + [
            "//wpiutil:robotpy-native-wpiutil.copy_headers",
        ],
        package_root_file = "wpiutil/__init__.py",
        pkgcfgs = pkgcfgs,
        pyproject_toml = "pyproject.toml",
        yaml_files = native.glob(["semiwrap/**"]),
    )

    scan_headers(
        name = "{}-scan-headers".format(name),
        extra_hdrs = extra_pybind_hdrs + [
            "//wpiutil:robotpy-native-wpiutil.copy_headers",
        ],
        package_root_file = "wpiutil/__init__.py",
        pkgcfgs = pkgcfgs,
        pyproject_toml = "pyproject.toml",
    )

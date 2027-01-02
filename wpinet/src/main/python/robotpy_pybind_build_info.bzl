# THIS FILE IS AUTO GENERATED

load("//shared/bazel/rules/gen:gen-version-file.bzl", "generate_version_file")
load("//shared/bazel/rules/robotpy:robotpy_rules.bzl", "create_pybind_library", "robotpy_library")
load("//shared/bazel/rules/robotpy:semiwrap_helpers.bzl", "gen_libinit", "gen_modinit_hpp", "gen_pkgconf", "make_pyi", "resolve_casters", "run_header_gen")
load("//shared/bazel/rules/robotpy:semiwrap_tool_helpers.bzl", "create_imports", "scan_headers", "update_yaml_files")

def wpinet_extension(srcs = [], header_to_dat_deps = [], extra_hdrs = [], includes = []):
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

    WPINET_HEADER_GEN = [
        struct(
            class_name = "PortForwarder",
            yml_file = "semiwrap/PortForwarder.yml",
            header_root = "$(execpath //wpinet:robotpy-native-wpinet.copy_headers)",
            header_file = "$(execpath //wpinet:robotpy-native-wpinet.copy_headers)/wpi/net/PortForwarder.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::net::PortForwarder", "wpi__net__PortForwarder.hpp"),
            ],
        ),
        struct(
            class_name = "UsbDeviceDetector",
            yml_file = "semiwrap/UsbDeviceDetector.yml",
            header_root = "$(execpath //wpinet:robotpy-native-wpinet.copy_headers)",
            header_file = "$(execpath //wpinet:robotpy-native-wpinet.copy_headers)/wpi/net/UsbDeviceDetector.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::net::UsbDevice", "wpi__net__UsbDevice.hpp"),
                ("wpi::net::UsbDeviceDetector", "wpi__net__UsbDeviceDetector.hpp"),
            ],
        ),
        struct(
            class_name = "WebServer",
            yml_file = "semiwrap/WebServer.yml",
            header_root = "$(execpath //wpinet:robotpy-native-wpinet.copy_headers)",
            header_file = "$(execpath //wpinet:robotpy-native-wpinet.copy_headers)/wpi/net/WebServer.hpp",
            tmpl_class_names = [],
            trampolines = [
                ("wpi::net::WebServer", "wpi__net__WebServer.hpp"),
            ],
        ),
    ]

    resolve_casters(
        name = "wpinet.resolve_casters",
        caster_deps = ["//wpiutil/src/main/python:wpiutil/wpiutil-casters.pybind11.json"],
        casters_pkl_file = "wpinet.casters.pkl",
        dep_file = "wpinet.casters.d",
    )

    gen_libinit(
        name = "wpinet.gen_lib_init",
        output_file = "wpinet/_init__wpinet.py",
        modules = ["native.wpinet._init_robotpy_native_wpinet", "wpiutil._init__wpiutil"],
    )

    gen_pkgconf(
        name = "wpinet.gen_pkgconf",
        libinit_py = "wpinet._init__wpinet",
        module_pkg_name = "wpinet._wpinet",
        output_file = "wpinet.pc",
        pkg_name = "wpinet",
        install_path = "wpinet",
        project_file = "pyproject.toml",
        package_root = "wpinet/__init__.py",
    )

    gen_modinit_hpp(
        name = "wpinet.gen_modinit_hpp",
        input_dats = [x.class_name for x in WPINET_HEADER_GEN],
        libname = "_wpinet",
        output_file = "semiwrap_init.wpinet._wpinet.hpp",
    )

    run_header_gen(
        name = "wpinet",
        casters_pickle = "wpinet.casters.pkl",
        header_gen_config = WPINET_HEADER_GEN,
        trampoline_subpath = "wpinet",
        deps = header_to_dat_deps,
        local_native_libraries = [
            "//wpinet:robotpy-native-wpinet.copy_headers",
            "//wpiutil:robotpy-native-wpiutil.copy_headers",
        ],
        name_transforms = NAME_TRANSFORMS,
    )

    create_pybind_library(
        name = "wpinet",
        install_path = "wpinet/",
        extension_name = "_wpinet",
        generated_srcs = [":wpinet.generated_srcs"],
        semiwrap_header = [":wpinet.gen_modinit_hpp"],
        deps = [
            ":wpinet.tmpl_hdrs",
            ":wpinet.trampoline_hdrs",
            "//wpinet:wpinet",
            "//wpiutil/src/main/python:wpiutil_pybind_library",
            "//wpiutil:wpiutil",
        ],
        dynamic_deps = [
            "//wpinet:shared/wpinet",
            "//wpiutil:shared/wpiutil",
        ],
        extra_hdrs = extra_hdrs,
        extra_srcs = srcs,
        includes = includes,
    )

    native.filegroup(
        name = "wpinet.generated_files",
        srcs = [
            "wpinet.gen_modinit_hpp.gen",
            "wpinet.header_gen_files",
            "wpinet.gen_pkgconf",
            "wpinet.gen_lib_init",
        ],
        tags = ["manual", "robotpy"],
    )

def define_pybind_library(name, pkgcfgs = [], extra_pybind_hdrs = [], extra_pyi_deps = [], extra_pyi_srcs = []):
    # Helper used to generate all files with one target.
    native.filegroup(
        name = "{}.generated_files".format(name),
        srcs = [
            "wpinet.generated_files",
        ],
        tags = ["manual", "robotpy"],
        visibility = ["//visibility:public"],
    )

    # Files that will be included in the wheel as data deps
    native.filegroup(
        name = "{}.generated_pkgcfg_files".format(name),
        srcs = [
            "wpinet/wpinet.pc",
        ],
        tags = ["manual", "robotpy"],
        visibility = ["//visibility:public"],
    )

    # Contains all of the non-python files that need to be included in the wheel
    native.filegroup(
        name = "{}.extra_files".format(name),
        srcs = native.glob(["wpinet/**"], exclude = ["wpinet/**/*.py"]),
        tags = ["manual", "robotpy"],
    )

    generate_version_file(
        name = "{}.generate_version".format(name),
        output_file = "wpinet/version.py",
        template = "//shared/bazel/rules/robotpy:version_template.in",
        version_variable = "ROBOTPY_VERSION",
    )

    make_pyi(
        name = "wpinet._wpinet.make_pyi",
        package_name = "wpinet._wpinet",
        output_files = [["wpinet/_wpinet.pyi", "wpinet/_wpinet.pyi"]],
        module_files = [["wpinet", "wpinet/__init__.py"], ["wpinet._init__wpinet", "wpinet/_init__wpinet.py"], ["wpinet._wpinet", "wpinet/_wpinet"]],
        package_srcs = extra_pyi_srcs,
        runner = ":{}.make_pyi_runner".format(name),
    )

    robotpy_library(
        name = name,
        distribution = "robotpy-wpinet",
        srcs = native.glob(["wpinet/**/*.py"]) + [
            "wpinet/_init__wpinet.py",
            "{}.generate_version".format(name),
        ],
        data = [
            "{}.generated_pkgcfg_files".format(name),
            "{}.extra_files".format(name),
            ":wpinet/_wpinet",
            ":wpinet.trampoline_hdr_files",
        ],
        pyi_srcs = [
            ":wpinet._wpinet.make_pyi",
        ],
        pyi_deps = extra_pyi_deps,
        imports = ["."],
        deps = [
            "//wpinet:robotpy-native-wpinet",
            "//wpiutil/src/main/python",
        ],
        strip_path_prefixes = ["wpinet/src/main/python/"],
        summary = "Binary wrapper for WPILib networking library",
        project_urls = {"Source code": "https://github.com/robotpy/mostrobotpy"},
        author_email = "RobotPy Development Team <robotpy@googlegroups.com>",
        requires = ["robotpy-native-wpinet==0.0.0", "robotpy-wpiutil==0.0.0"],
        python_requires = ">=3.12",
        entry_points = {
            "pkg_config": ["wpinet = wpinet"],
        },
        visibility = ["//visibility:public"],
    )

    create_imports(
        name = "{}-create-imports".format(name),
        extra_deps = extra_pyi_deps,
        include_root_prefix = "",
        library = ":{}".format(name),
        update_init = ["wpinet"],
    )

    update_yaml_files(
        name = "{}-update-yaml".format(name),
        yaml_output_directory = "semiwrap",
        extra_hdrs = extra_pybind_hdrs + [
            "//wpinet:robotpy-native-wpinet.copy_headers",
            "//wpiutil:robotpy-native-wpiutil.copy_headers",
        ],
        package_root_file = "wpinet/__init__.py",
        pkgcfgs = pkgcfgs,
        pyproject_toml = "pyproject.toml",
        yaml_files = native.glob(["semiwrap/**"]),
    )

    scan_headers(
        name = "{}-scan-headers".format(name),
        extra_hdrs = extra_pybind_hdrs + [
            "//wpinet:robotpy-native-wpinet.copy_headers",
        ],
        package_root_file = "wpinet/__init__.py",
        pkgcfgs = pkgcfgs,
        pyproject_toml = "pyproject.toml",
    )

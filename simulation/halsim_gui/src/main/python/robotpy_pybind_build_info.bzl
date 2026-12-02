# THIS FILE IS AUTO GENERATED

load("//shared/bazel/rules/gen:gen-version-file.bzl", "generate_version_file")
load("//shared/bazel/rules/robotpy:robotpy_rules.bzl", "create_pybind_library", "robotpy_library")
load("//shared/bazel/rules/robotpy:semiwrap_helpers.bzl", "gen_libinit", "gen_modinit_hpp", "gen_pkgconf", "make_pyi", "resolve_casters", "run_header_gen")

def halsim_gui_ext_extension(srcs = [], header_to_dat_deps = [], extra_hdrs = [], includes = []):
    NAME_TRANSFORMS = [
    ]

    HALSIM_GUI_EXT_HEADER_GEN = [
    ]

    resolve_casters(
        name = "halsim_gui_ext.resolve_casters",
        caster_deps = ["//wpimath/src/main/python:wpimath/wpimath-casters.pybind11.json", "//wpiutil/src/main/python:wpiutil/wpiutil-casters.pybind11.json"],
        casters_pkl_file = "halsim_gui_ext.casters.pkl",
        dep_file = "halsim_gui_ext.casters.d",
    )

    gen_libinit(
        name = "halsim_gui_ext.gen_lib_init",
        output_file = "halsim_gui/_ext/_init__halsim_gui_ext.py",
        modules = ["native.halsim_gui._init_robotpy_native_halsim_gui", "hal._init__wpi_hal", "wpimath._init__wpimath", "ntcore._init__ntcore"],
    )

    gen_pkgconf(
        name = "halsim_gui_ext.gen_pkgconf",
        libinit_py = "halsim_gui._ext._init__halsim_gui_ext",
        module_pkg_name = "halsim_gui._ext._halsim_gui_ext",
        output_file = "halsim_gui_ext.pc",
        pkg_name = "halsim_gui_ext",
        install_path = "halsim_gui/_ext",
        project_file = "pyproject.toml",
        package_root = "halsim_gui/_ext/__init__.py",
    )

    gen_modinit_hpp(
        name = "halsim_gui_ext.gen_modinit_hpp",
        input_dats = [x.class_name for x in HALSIM_GUI_EXT_HEADER_GEN],
        libname = "_halsim_gui_ext",
        output_file = "semiwrap_init.halsim_gui._ext._halsim_gui_ext.hpp",
    )

    run_header_gen(
        name = "halsim_gui_ext",
        casters_pickle = "halsim_gui_ext.casters.pkl",
        header_gen_config = HALSIM_GUI_EXT_HEADER_GEN,
        trampoline_subpath = "halsim_gui/_ext",
        deps = header_to_dat_deps,
        local_native_libraries = [
            "//datalog:robotpy-native-datalog.copy_headers",
            "//hal:robotpy-native-wpihal.copy_headers",
            "//ntcore:robotpy-native-ntcore.copy_headers",
            "//simulation/halsim_gui:robotpy-native-halsim-gui.copy_headers",
            "//telemetry:robotpy-native-telemetry.copy_headers",
            "//tunables:robotpy-native-tunables.copy_headers",
            "//wpimath:robotpy-native-wpimath.copy_headers",
            "//wpinet:robotpy-native-wpinet.copy_headers",
            "//wpiutil:robotpy-native-wpiutil.copy_headers",
        ],
        name_transforms = NAME_TRANSFORMS,
    )

    create_pybind_library(
        name = "halsim_gui_ext",
        install_path = "halsim_gui/_ext/",
        extension_name = "_halsim_gui_ext",
        generated_srcs = [],
        semiwrap_header = [":halsim_gui_ext.gen_modinit_hpp"],
        deps = [
            ":halsim_gui_ext.tmpl_hdrs",
            ":halsim_gui_ext.trampoline_hdrs",
            "//hal/src/main/python:wpihal_pybind_library",
            "//hal:wpiHal",
            "//ntcore/src/main/python:ntcore_pybind_library",
            "//ntcore:ntcore",
            "//simulation/halsim_gui:halsim_gui",
            "//wpimath/src/main/python:wpimath_pybind_library",
            "//wpimath:wpimath",
        ],
        dynamic_deps = [
            "//hal:shared/wpiHal",
            "//ntcore:shared/ntcore",
            "//simulation/halsim_gui:shared/halsim_gui",
            "//wpimath:shared/wpimath",
        ],
        extra_hdrs = extra_hdrs,
        extra_srcs = srcs,
        includes = includes,
    )

    native.filegroup(
        name = "halsim_gui_ext.generated_files",
        srcs = [
            "halsim_gui_ext.gen_modinit_hpp.gen",
            "halsim_gui_ext.header_gen_files",
            "halsim_gui_ext.gen_pkgconf",
            "halsim_gui_ext.gen_lib_init",
        ],
        tags = ["manual", "robotpy"],
    )

def define_pybind_library(name, pkgcfgs = [], extra_pybind_hdrs = [], extra_pyi_deps = [], extra_pyi_srcs = []):
    # Helper used to generate all files with one target.
    native.filegroup(
        name = "{}.generated_files".format(name),
        srcs = [
            "halsim_gui_ext.generated_files",
        ],
        tags = ["manual", "robotpy"],
        visibility = ["//visibility:public"],
    )

    # Files that will be included in the wheel as data deps
    native.filegroup(
        name = "{}.generated_pkgcfg_files".format(name),
        srcs = [
            "halsim_gui/_ext/halsim_gui_ext.pc",
        ],
        tags = ["manual", "robotpy"],
        visibility = ["//visibility:public"],
    )

    # Contains all of the non-python files that need to be included in the wheel
    native.filegroup(
        name = "{}.extra_files".format(name),
        srcs = native.glob(["halsim_gui/**"], exclude = ["halsim_gui/**/*.py"]),
        tags = ["manual", "robotpy"],
    )

    generate_version_file(
        name = "{}.generate_version".format(name),
        output_file = "halsim_gui/version.py",
        template = "//shared/bazel/rules/robotpy:version_template.in",
        version_variable = "ROBOTPY_VERSION",
    )

    make_pyi(
        name = "halsim_gui._ext._halsim_gui_ext.make_pyi",
        package_name = "halsim_gui._ext._halsim_gui_ext",
        output_files = [["halsim_gui/_ext/_halsim_gui_ext.pyi", "halsim_gui/_ext/_halsim_gui_ext.pyi"]],
        module_files = [["halsim_gui._ext", "halsim_gui/_ext/__init__.py"], ["halsim_gui._ext._init__halsim_gui_ext", "halsim_gui/_ext/_init__halsim_gui_ext.py"], ["halsim_gui._ext._halsim_gui_ext", "halsim_gui/_ext/_halsim_gui_ext"]],
        package_srcs = extra_pyi_srcs,
        runner = ":{}.make_pyi_runner".format(name),
    )

    robotpy_library(
        name = name,
        distribution = "robotpy-halsim-gui",
        srcs = native.glob(["halsim_gui/**/*.py"]) + [
            "halsim_gui/_ext/_init__halsim_gui_ext.py",
            "{}.generate_version".format(name),
        ],
        data = [
            "{}.generated_pkgcfg_files".format(name),
            "{}.extra_files".format(name),
            ":halsim_gui/_ext/_halsim_gui_ext",
            ":halsim_gui_ext.trampoline_hdr_files",
        ],
        pyi_srcs = [
            ":halsim_gui._ext._halsim_gui_ext.make_pyi",
        ],
        pyi_deps = extra_pyi_deps,
        imports = ["."],
        deps = [
            "//hal/src/main/python",
            "//ntcore/src/main/python",
            "//simulation/halsim_gui:robotpy-native-halsim-gui",
            "//wpimath/src/main/python",
            "//wpiutil/src/main/python",
        ],
        strip_path_prefixes = ["simulation/halsim_gui/src/main/python/"],
        summary = "WPILib simulation GUI",
        project_urls = {"Source code": "https://github.com/robotpy/mostrobotpy"},
        author_email = "RobotPy Development Team <robotpy@googlegroups.com>",
        requires = ["robotpy-wpiutil==0.0.0", "robotpy-wpimath==0.0.0", "robotpy-hal==0.0.0", "pyntcore==0.0.0", "robotpy-native-halsim-gui==0.0.0"],
        python_requires = ">=3.12",
        entry_points = {
            "pkg_config": ["halsim_gui_ext = halsim_gui._ext"],
        },
        visibility = ["//visibility:public"],
    )

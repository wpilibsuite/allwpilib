load("@allwpilib_pip_deps//:requirements.bzl", "requirement")
load("@bazel_lib//lib:write_source_files.bzl", "write_source_files")
load("@rules_python//python:defs.bzl", "py_binary", "py_test")
load("//shared/bazel/rules/robotpy:compatibility_select.bzl", "robotpy_compatibility_select")
load("//shared/bazel/rules/robotpy:stubgen_toolchain.bzl", "STUBGEN_TOOLCHAIN_TYPE")

def __update_yaml_files_impl(ctx):
    output_dir = ctx.actions.declare_directory(ctx.attr.gen_dir)

    args = ctx.actions.args()
    args.add("semiwrap.tool")
    args.add("update-yaml")
    args.add("--write")
    args.add("-v")
    args.add("-q")
    args.add("--project_file=" + ctx.files.pyproject_toml[0].path)
    args.add("--override_output_directory=" + output_dir.path)

    if ctx.files.pkgcfgs:
        args.add("--pkgcfgs")
        for f in ctx.files.pkgcfgs:
            args.add(str(f.path))

    ctx.actions.run(
        inputs = ctx.files.package_root_file + ctx.files.pyproject_toml + ctx.files.pkgcfgs + ctx.files.extra_hdrs + ctx.files.yaml_files,
        outputs = [output_dir],
        executable = ctx.executable._tool,
        arguments = [args],
    )

    return [DefaultInfo(files = depset([output_dir]))]

__update_yaml_files = rule(
    implementation = __update_yaml_files_impl,
    attrs = {
        "extra_hdrs": attr.label_list(allow_files = True),
        "gen_dir": attr.string(mandatory = True),
        "package_root_file": attr.label(mandatory = True, allow_files = True),
        "pkgcfgs": attr.label_list(allow_files = True),
        "pyproject_toml": attr.label(mandatory = True, allow_files = True),
        "yaml_files": attr.label_list(mandatory = True, allow_files = True),
        "_tool": attr.label(
            default = Label("//shared/bazel/rules/robotpy:wrapper"),
            cfg = "exec",
            executable = True,
        ),
    },
)

def update_yaml_files(name, yaml_output_directory = "src/main/python/semiwrap", **kwargs):
    __update_yaml_files(
        name = name,
        gen_dir = "{}_gen_update_yaml".format(name),
        target_compatible_with = robotpy_compatibility_select(),
        **kwargs
    )

    write_source_files(
        name = "write_{}".format(name),
        files = {
            yaml_output_directory: ":" + name,
        },
        suggested_update_target = "//:write_all",
        target_compatible_with = robotpy_compatibility_select(),
        visibility = ["//visibility:public"],
        diff_args = ["-u"],
    )

def scan_headers(name, pyproject_toml, package_root_file, extra_hdrs, pkgcfgs):
    if pkgcfgs:
        pkgcfg_args = ["--pkgcfgs"]
        for pkgcfg in pkgcfgs:
            pkgcfg_args.append(" $(locations " + pkgcfg + ")")
    else:
        pkgcfg_args = []

    py_test(
        name = name,
        srcs = [
            "//shared/bazel/rules/robotpy:wrapper.py",
        ],
        deps = [
            "//shared/bazel/rules/robotpy:hack_pkgcfgs",
            requirement("semiwrap"),
        ],
        args = [
            "semiwrap.tool",
            "scan-headers",
            "--pyproject=$(location " + pyproject_toml + ")",
            "--check",
        ] + pkgcfg_args,
        data = extra_hdrs + pkgcfgs + [pyproject_toml, package_root_file],
        main = "shared/bazel/rules/robotpy/wrapper.py",
        size = "small",
        target_compatible_with = robotpy_compatibility_select(),
        tags = ["robotpy_scan_headers"],
    )

def _create_imports_impl(ctx):
    output = ctx.actions.declare_file("{}/{}/__init__.py".format(ctx.label.name, ctx.attr.base.replace(".", "/")))

    # Like make_pyi, this has to import the compiled extension. When no executor can do that
    # (e.g. cross compiling), echo the checked in file so the diff test stays a no-op.
    if ctx.exec_groups["stubgen"].toolchains[STUBGEN_TOOLCHAIN_TYPE] == None:
        ctx.actions.symlink(output = output, target_file = ctx.file.init_file)
        return [DefaultInfo(files = depset([output]))]

    args = ctx.actions.args()
    args.add("semiwrap.tool")
    args.add("create-imports")
    args.add(ctx.attr.base)
    if ctx.attr.compiled:
        args.add(ctx.attr.compiled)
    args.add("--write")
    args.add("--override_output_file=" + output.path)

    ctx.actions.run(
        arguments = [args],
        executable = ctx.attr.runner[DefaultInfo].files_to_run,
        exec_group = "stubgen",
        outputs = [output],
        mnemonic = "CreateImports",
        progress_message = "Creating imports for {}".format(ctx.attr.base),
    )
    return [DefaultInfo(files = depset([output]))]

_create_imports = rule(
    implementation = _create_imports_impl,
    attrs = {
        "base": attr.string(mandatory = True),
        "compiled": attr.string(),
        "init_file": attr.label(allow_single_file = True, mandatory = True),
        # Built in the target configuration, so the extension imported here is the same one that
        # goes into the wheel instead of a second copy built for the exec configuration.
        "runner": attr.label(executable = True, cfg = "target", mandatory = True),
    },
    exec_groups = {
        "stubgen": exec_group(toolchains = [config_common.toolchain_type(STUBGEN_TOOLCHAIN_TYPE, mandatory = False)]),
    },
)

def create_imports(name, library, update_init, include_root_prefix = "", extra_deps = []):
    """Bazel equivalent of `semiwrap create-imports`.

    Runs `semiwrap create-imports` for every `tool.semiwrap.update_init` entry in a pyproject.toml.
    The library is imported from the target configuration, so this reuses the extensions built for
    the wheel rather than building them a second time for the exec configuration.

    Outputs:
        <name> - write_source_files target that updates the __init__.py files in the source tree.
        <name>.<base> - write_source_files target that updates a single __init__.py file.
        <name>.<base>_test - diff test that fails if that __init__.py file is out of date.

    Args:
        name: Name of the write_source_files target.
        library: The python library containing the compiled extensions.
        update_init: The `tool.semiwrap.update_init` entries, formatted as "base [compiled]".
        include_root_prefix: Package relative path to the directory containing the python packages.
        extra_deps: Additional python dependencies needed to import the library.
    """
    py_binary(
        name = name + ".runner",
        srcs = ["//shared/bazel/rules/robotpy:wrapper.py"],
        main = "//shared/bazel/rules/robotpy:wrapper.py",
        deps = [library] + extra_deps + [
            "//shared/bazel/rules/robotpy:hack_pkgcfgs",
            requirement("black"),
            requirement("semiwrap"),
        ],
        tags = ["manual", "robotpy"],
        target_compatible_with = robotpy_compatibility_select(),
    )

    write_targets = []
    for entry in update_init:
        parts = entry.split(" ")
        if len(parts) > 2:
            fail("Unexpected update_init entry '{}'".format(entry))
        base = parts[0]
        init_file = include_root_prefix + base.replace(".", "/") + "/__init__.py"
        _create_imports(
            name = "{}.{}.gen".format(name, base),
            base = base,
            compiled = parts[1] if len(parts) == 2 else "",
            init_file = init_file,
            runner = name + ".runner",
            tags = ["robotpy"],
            target_compatible_with = robotpy_compatibility_select(),
        )

        write_source_files(
            name = "{}.{}".format(name, base),
            files = {init_file: "{}.{}.gen".format(name, base)},
            suggested_update_target = "//:write_robotpy_create_imports",
            tags = ["robotpy"],
            target_compatible_with = robotpy_compatibility_select(),
            visibility = ["//visibility:public"],
            diff_args = ["-u"],
        )
        write_targets.append("{}.{}".format(name, base))

    write_source_files(
        name = name,
        additional_update_targets = write_targets,
        tags = ["robotpy"],
        target_compatible_with = robotpy_compatibility_select(),
        visibility = ["//visibility:public"],
    )

import argparse
import collections
import json
import pathlib
import re

import jinja2
import tomli
from jinja2 import BaseLoader, Environment
from semiwrap.makeplan import (
    BuildTarget,
    BuildTargetOutput,
    CppMacroValue,
    Entrypoint,
    ExtensionModule,
    InputFile,
    LocalDependency,
    OutputFile,
    makeplan,
)
from semiwrap.pkgconf_cache import PkgconfCache
from semiwrap.pyproject import PyProject

from shared.bazel.rules.robotpy.generation_utils import (
    fixup_native_lib_name,
    fixup_python_dep_name,
    fixup_root_package_name,
    fixup_shared_lib_name,
)
from shared.bazel.rules.robotpy.hack_pkgcfgs import hack_pkgconfig


class HeaderToDatConfig:
    def __init__(
        self,
        header_to_dat_args: BuildTarget,
        extension_name_transforms: list[tuple[str, str]],
    ):
        includes = []
        defines = []

        idx = 0
        while True:
            if header_to_dat_args.args[idx] == "-I":
                includes.append(header_to_dat_args.args[idx + 1])
            elif header_to_dat_args.args[idx] == "-D":
                defines.append(header_to_dat_args.args[idx + 1])
            elif header_to_dat_args.args[idx] == "--enum-native":
                # Added in semiwrap 0.10. header2dat defaults to true, which is
                # what the bazel header_to_dat rule relies on, so a project that
                # turns it off would need it plumbed through to
                # semiwrap_helpers.bzl.
                enum_native = header_to_dat_args.args[idx + 1]
                if enum_native != "true":
                    raise NotImplementedError(
                        f"--enum-native {enum_native} is not supported by the bazel build"
                    )
            else:
                break
            idx += 2
        if header_to_dat_args.args[idx] == "--cpp":
            idx += 2

        transforms = []
        while True:
            if header_to_dat_args.args[idx] in [
                "--name-transform-attribute",
                "--name-transform-default",
                "--name-transform-enum-value",
                "--name-transform-function",
                "--name-transform-known-word",
                "--name-transform-method",
                "--name-transform-parameter",
            ]:
                transforms.append(
                    (header_to_dat_args.args[idx], header_to_dat_args.args[idx + 1])
                )
                idx += 2
            else:
                break

        # We assume that the transforms remain the same in a given extension
        if extension_name_transforms:
            assert extension_name_transforms == transforms
        else:
            extension_name_transforms.extend(transforms)

        args = header_to_dat_args.args[idx:]
        self.class_name = args[0]
        self.yml_file = pathlib.Path(args[1].path).as_posix()
        self.defines = defines

        include_root = str(args[3]).replace("\\", "/")
        if "native" in include_root:
            # base_include_root = pathlib.Path(*args[3].relative_to(root_dir).parts[3:])
            base_include_file = args[2].relative_to(include_root).as_posix()
            base_library = re.search("native/(.*?)/", include_root).groups(1)[0]

            native_library = fixup_native_lib_name("robotpy-native-" + base_library)
            self.include_file = f"$(execpath //{fixup_root_package_name(base_library)}:{native_library}.copy_headers)/{base_include_file}"
            self.include_root = f"$(execpath //{fixup_root_package_name(base_library)}:{native_library}.copy_headers)"
        else:
            root_dir = pathlib.Path.cwd().absolute()
            self.include_file = (
                pathlib.Path(args[2]).absolute().relative_to(root_dir).as_posix()
            )
            self.include_root = (
                pathlib.Path(args[3]).absolute().relative_to(root_dir).as_posix()
            )
        # type casters         = 4
        # dat file             = 5
        # d file               = 6
        # compiler info        = 7

        self.templates = []
        self.trampolines = []

        args = args[8:]
        assert 0 == len(args)


class ResolveCastersConfig:
    def __init__(self, item: BuildTarget, stripped_include_prefix: str):
        self.pkl_file = item.args[0].name
        self.dep_file = item.args[1].name
        # semiwrap casters = 2
        self.caster_files = []
        caster_deps = set()

        for dep_path in item.args[3:]:
            if isinstance(dep_path, BuildTargetOutput):
                output_file = dep_path.target.args[2]
                caster_deps.add(
                    f":{stripped_include_prefix}{dep_path.target.install_path}/{output_file.name}"
                )
            else:
                relevant_parts = dep_path.parts[3:]
                package = relevant_parts[0]
                caster_deps.add(
                    f"//{package}/src/main/python:" + "/".join(relevant_parts[4:])
                )

        self.caster_deps = sorted(caster_deps)


class GenLibInitPyConfig:
    def __init__(self, item: BuildTarget):
        self.output_file = item.args[0].name
        self.modules = item.args[1:]
        self.install_path = item.install_path


class GenPkgConfConfig:
    def __init__(self, item: BuildTarget):
        self.module_pkg_name = item.args[0]
        self.pkg_name = item.args[1]
        self.project_file = item.args[2].path
        self.output_file = item.args[3].name
        # --libinit-py = 4
        self.libinit_py = item.args[5]

        assert 0 == len(item.args[6:])

        self.install_path = item.install_path


class GenModInitHpp:
    def __init__(self, item: BuildTarget):
        self.lib_name = item.args[0]
        self.output_file = item.args[1].name
        idx = 2
        while idx < len(item.args):
            if item.args[idx].command != "header2dat":
                break
            idx += 1

        assert 0 == len(item.args[idx:])


class MakePyiConfig:
    def __init__(
        self,
        item: BuildTarget,
        project_dir: pathlib.Path,
        stripped_include_prefix: str,
    ):
        args = item.args
        self.package_name = args[0]
        self.output_files = []

        idx = 1
        while args[idx] != "--":
            output = args[idx + 1]
            assert isinstance(output, OutputFile)
            output_path = (
                pathlib.PurePosixPath(stripped_include_prefix)
                / item.install_path
                / output.name
            ).as_posix()
            self.output_files.append((args[idx], output_path))
            idx += 2

        # Semiwrap can enumerate stub outputs in different orders. Keep the
        # generated build file stable without changing module import order.
        self.output_files.sort()

        self.module_files = []
        idx += 1
        while idx < len(args):
            module_name = args[idx]
            module = args[idx + 1]

            if isinstance(module, InputFile):
                module_path = (
                    pathlib.PurePosixPath(stripped_include_prefix) / module.path
                )
            elif isinstance(module, (str, pathlib.Path)):
                source_path = pathlib.Path(module)
                if source_path.is_absolute():
                    source_path = source_path.relative_to(project_dir.resolve())
                module_path = (
                    pathlib.PurePosixPath(stripped_include_prefix) / source_path
                )
            elif isinstance(module, BuildTarget):
                output = next(arg for arg in module.args if isinstance(arg, OutputFile))
                module_path = (
                    pathlib.PurePosixPath(stripped_include_prefix)
                    / module.install_path
                    / output.name
                )
            elif isinstance(module, ExtensionModule):
                module_path = (
                    pathlib.PurePosixPath(stripped_include_prefix)
                    / module.install_path
                    / module.package_name.rsplit(".", 1)[-1]
                )
            else:
                raise TypeError(f"Unknown make-pyi module type {type(module)}")

            self.module_files.append((module_name, module_path.as_posix()))
            idx += 2


class PublishCastersConfig:
    def __init__(self, projectcfg, item: BuildTarget, stripped_include_prefix: str):
        self.project_file = item.args[0].path
        self.casters_name = item.args[1]
        self.json_output = item.args[2].name
        self.pc_output = item.args[3].name
        assert 0 == len(item.args[4:])

        self.install_path = item.install_path

        self.include_paths = []
        caster_cfg = projectcfg.export_type_casters[self.casters_name]

        for inc_dir in caster_cfg.includedir:
            self.include_paths.append(f"{stripped_include_prefix}{inc_dir}")


class BazelExtensionModule:
    def __init__(
        self,
        extension_module: ExtensionModule,
        additional_extension_targets: dict[str, BuildTarget],
        stripped_include_prefix: str,
    ):
        self.name = extension_module.name
        self.package_name = extension_module.package_name
        self.install_path = extension_module.install_path

        self.extension_name_transforms: list[tuple[str, str]] = []
        self.generation_data = self._extract_header_generation(
            extension_module.sources, self.extension_name_transforms
        )
        self.resolve_casters = ResolveCastersConfig(
            additional_extension_targets["resolve-casters"], stripped_include_prefix
        )
        self.gen_libinit = GenLibInitPyConfig(
            additional_extension_targets["gen-libinit-py"]
        )
        self.gen_pkgconf = GenPkgConfConfig(additional_extension_targets["gen-pkgconf"])
        self.gen_modinit = GenModInitHpp(
            additional_extension_targets["gen-modinit-hpp"]
        )

        self.pkgcache = PkgconfCache()

        all_dependencies = set()

        for d in extension_module.depends:
            if isinstance(d, LocalDependency):
                all_dependencies.add(d.name)
            self._collect_local_dependency_names(d, all_dependencies)

        native_wrapper_dependencies = set()
        local_extension_dependencies = set()
        dynamic_dependencies = set()
        for dep_name in all_dependencies:
            if "native" in dep_name:
                transitive_deps = set()
                self._get_transitive_native_dependencies(dep_name, transitive_deps)
                for d in transitive_deps:
                    if d == "robotpy-native-mrclib":
                        continue
                    base_library = fixup_root_package_name(
                        d.replace("robotpy-native-", "").replace("-", "_")
                    )
                    native_wrapper_dependencies.add(
                        f"//{base_library}:{fixup_native_lib_name(d)}.copy_headers"
                    )
            elif "-casters" in dep_name:
                base_library = dep_name.split("-")[0]
                local_extension_dependencies.add(
                    f"//{base_library}/src/main/python:{dep_name}"
                )
            else:
                base_library = fixup_root_package_name(dep_name.rsplit("_", 1)[0])
                shared_lib_name = fixup_shared_lib_name(base_library.rsplit("/", 1)[-1])
                local_extension_dependencies.add(f"//{base_library}:{shared_lib_name}")
                dynamic_dependencies.add(f"//{base_library}:shared/{shared_lib_name}")
                if dep_name != self.name:
                    local_extension_dependencies.add(
                        f"//{base_library}/src/main/python:{dep_name}_pybind_library"
                    )

        self.native_wrapper_dependencies = sorted(native_wrapper_dependencies)
        self.local_extension_dependencies = sorted(local_extension_dependencies)
        self.dynamic_dependencies = sorted(dynamic_dependencies)

    def get_defines(self):
        defines = set()
        for h2d_def in self.generation_data.values():
            defines.update(h2d_def.defines)
        return sorted(defines)

    def _get_transitive_native_dependencies(self, dep_name, transitive_deps):
        entry = self.pkgcache.get(dep_name)
        transitive_deps.add(dep_name)
        for req in entry.requires:
            if req not in transitive_deps:
                transitive_deps.add(req)
                self._get_transitive_native_dependencies(req, transitive_deps)

    def _collect_local_dependency_names(self, dep, all_dependencies):
        for child_dep in dep.depends:
            if isinstance(child_dep, str):
                if child_dep != "semiwrap":
                    all_dependencies.add(child_dep)
            elif isinstance(child_dep, LocalDependency):
                all_dependencies.add(child_dep.name)
                self._collect_local_dependency_names(child_dep, all_dependencies)
            else:
                raise  # noqa: PLE0704

    def _extract_header_generation(
        self, sources, extension_name_transforms: list[tuple[str, str]]
    ) -> dict[str, HeaderToDatConfig]:
        generation_data: dict[str, HeaderToDatConfig] = {}

        def get_h2d_config(target_info: BuildTarget) -> HeaderToDatConfig:
            config = HeaderToDatConfig(target_info, extension_name_transforms)
            if config.class_name not in generation_data:
                generation_data[config.class_name] = config
            return generation_data[config.class_name]

        for source in sources:
            if source.command == "dat2cpp":
                h2d_config = get_h2d_config(source.args[0])
            elif source.command == "dat2trampoline":
                h2d_config = get_h2d_config(source.args[0])
                name, out_file = source.args[1:]
                h2d_config.trampolines.append((name, out_file.name))
            elif source.command == "dat2tmplcpp":
                h2d_config = get_h2d_config(source.args[0])
                name, out_file = source.args[1:]
                h2d_config.templates.append((out_file.name[:-4], name))
            elif source.command == "dat2tmplhpp":
                # Handled by dat2tmplcpp
                continue
            elif source.command == "gen-modinit-hpp":
                # Handled elsewhere
                continue
            else:
                raise RuntimeError("Unknown command", source.command)

        return generation_data


def generate_pybind_build_file(
    pkgcfgs: list[pathlib.Path],
    project_file: pathlib.Path,
    package_root_file: str,
    stripped_include_prefix: str,
    yml_prefix: str | None,
    output_file: pathlib.Path,
    package_name: str | None = None,
):
    project_dir = project_file.parent
    plan = makeplan(project_dir)

    hack_pkgconfig(pkgcfgs)

    extension_modules = []
    entry_points = collections.defaultdict(list)

    pyproject = PyProject(project_file)
    projectcfg = pyproject.project

    # Cache built up for an extension module. Gets reset when an ExtensionModule is encountered
    additional_extension_targets: dict[str, BuildTarget] = {}
    publish_casters_targets = []
    make_pyi_targets = []

    for item in plan:
        if isinstance(item, ExtensionModule):
            extension_modules.append(
                BazelExtensionModule(
                    item, additional_extension_targets, stripped_include_prefix
                )
            )
            additional_extension_targets = {}
        elif isinstance(item, BuildTarget):
            if item.command in [
                "resolve-casters",
                "gen-libinit-py",
                "gen-pkgconf",
                "gen-modinit-hpp",
            ]:
                if item.command in additional_extension_targets:
                    raise RuntimeError(f"Repeated target {item.command}")
                additional_extension_targets[item.command] = item
            elif item.command == "make-pyi":
                make_pyi_targets.append(
                    MakePyiConfig(item, project_dir, stripped_include_prefix)
                )
            elif item.command in [
                "header2dat",
                "dat2cpp",
                "dat2tmplcpp",
                "dat2tmplhpp",
                "dat2trampoline",
            ]:
                pass
            elif item.command == "publish-casters":
                publish_casters_targets.append(
                    PublishCastersConfig(projectcfg, item, stripped_include_prefix)
                )
            else:
                raise RuntimeError(f"Unhandled build target {item.command}")
        elif isinstance(item, Entrypoint):
            entry_points[item.group].append(f"{item.name} = {item.package}")
        elif isinstance(item, (LocalDependency, CppMacroValue)):
            pass
        else:
            raise TypeError(f"Unknown item {type(item)}")

    with open(project_file, "rb") as fp:
        raw_config = tomli.load(fp)

    try:
        top_level_name = raw_config["tool"]["hatch"]["build"]["targets"]["wheel"][
            "packages"
        ]
    except KeyError:
        top_level_name = [raw_config["project"]["name"]]
    assert len(top_level_name) == 1
    top_level_name = top_level_name[0]

    template_file = "shared/bazel/rules/robotpy/pybind_build_file_template.jinja2"
    with open(template_file, "r") as f:
        template_contents = f.read()

    def jsonify(item):
        if isinstance(item, jinja2.runtime.Undefined):
            return "None"
        return json.dumps(item)

    def target_from_python_dep(python_dep):
        if "native" in python_dep:
            base_library = python_dep.replace("robotpy-native-", "").replace("-", "_")
            return f"//{fixup_root_package_name(base_library)}:{fixup_python_dep_name(python_dep)}"
        else:
            base_library = python_dep.replace("robotpy-", "")
            return f"//{fixup_root_package_name(base_library)}/src/main/python"

    EXTERNAL_PYPI_DEPS = [
        "robotpy-cli",
        "pytest-reraise",
        "pytest",
        "protobuf",
    ]

    python_deps = []
    has_external_python_deps = False
    if "dependencies" in raw_config["project"]:
        for d in raw_config["project"]["dependencies"]:
            for external_dep in EXTERNAL_PYPI_DEPS:
                if external_dep in d:
                    has_external_python_deps = True
                    python_deps.append(f'requirement("{external_dep}")')
                    break
            else:
                pd = target_from_python_dep(d.split("==")[0])
                python_deps.append(pd)

    env = Environment(loader=BaseLoader)
    env.filters["jsonify"] = jsonify
    template = env.from_string(template_contents)

    all_local_native_deps = set()
    for em in extension_modules:
        all_local_native_deps.update(em.native_wrapper_dependencies)
    all_local_native_deps = sorted(all_local_native_deps)

    try:
        version_file = raw_config["tool"]["hatch"]["build"]["hooks"]["robotpy"][
            "version_file"
        ]
    except KeyError:
        version_file = None

    # The entry points defined above are implicit to how the project is broken down in the toml files.
    # This adds potentially extra explicitly declared entry points
    if "entry-points" in raw_config["project"]:
        explicit_entry_points = raw_config["project"]["entry-points"]
        for entry_point_type in explicit_entry_points:
            for ep_key, ep_value in explicit_entry_points[entry_point_type].items():
                entry_points[entry_point_type].append(f"{ep_key} = {ep_value}")

    imports_dir = stripped_include_prefix if stripped_include_prefix else "."

    # The package the generated file is loaded from is usually the project root, but a
    # project can generate a build file for a module in a subpackage (e.g. test modules).
    bazel_package = package_name or fixup_root_package_name(top_level_name)
    strip_path_prefixes = [
        f"{bazel_package}/{stripped_include_prefix}",
    ]

    has_semiwrap_files = False
    for em in extension_modules:
        if em.generation_data:
            has_semiwrap_files = True
            break

    update_init = projectcfg.update_init

    tool_helper_loads = []
    if update_init:
        tool_helper_loads.append("create_imports")
    if has_semiwrap_files:
        tool_helper_loads += ["scan_headers", "update_yaml_files"]

    with open(output_file, "w", newline="\n") as f:
        f.write(
            template.render(
                extension_modules=extension_modules,
                top_level_name=top_level_name,
                publish_casters_targets=publish_casters_targets,
                make_pyi_targets=make_pyi_targets,
                python_deps=sorted(python_deps),
                all_local_native_deps=all_local_native_deps,
                include_root_prefix=stripped_include_prefix,
                imports_dir=imports_dir,
                strip_path_prefixes=strip_path_prefixes,
                yml_prefix=yml_prefix,
                package_root_file=package_root_file,
                raw_project_config=raw_config["project"],
                entry_points=entry_points,
                version_file=version_file,
                has_external_python_deps=has_external_python_deps,
                has_semiwrap_files=has_semiwrap_files,
                update_init=update_init,
                tool_helper_loads=tool_helper_loads,
            )
            + "\n"
        )


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--project_file", type=pathlib.Path, required=True)
    parser.add_argument("--output_file", type=pathlib.Path, required=True)
    parser.add_argument("--stripped_include_prefix", type=str, default="")
    parser.add_argument("--yml_prefix", type=str)
    parser.add_argument("--package_root_file", type=str)
    parser.add_argument("--package_name", type=str)
    parser.add_argument("--pkgcfgs", type=pathlib.Path, nargs="+")

    args = parser.parse_args()

    generate_pybind_build_file(
        args.pkgcfgs,
        args.project_file,
        args.package_root_file,
        args.stripped_include_prefix,
        args.yml_prefix,
        args.output_file,
        args.package_name,
    )


if __name__ == "__main__":
    main()

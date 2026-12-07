def __generate_wpimath_impl(ctx):
    """
    Custom rule used to create the wpimath pre-generated files. See `./README-Bazel.md` for the reasoning.
    """
    output_dir = ctx.actions.declare_directory("_gendir")

    # separate output directory so that generated python files can live in the
    # Python source tree, apart from the C++/Java outputs in _gendir
    python_output_dir = ctx.actions.declare_directory("_pygendir")

    protoc = ctx.toolchains["@protobuf//bazel/private:proto_toolchain_type"].proto.proto_compiler

    args = ctx.actions.args()
    args.add("--output_directory", output_dir.path)
    args.add("--template_root", "wpimath/src/generate")
    args.add("--proto_directory", "wpimath/src/main/proto")
    args.add("--python_output_directory", python_output_dir.path)
    args.add("--protoc", protoc.executable)
    args.add("--quickbuf_plugin", ctx.executable._quickbuf)
    args.add("--nanopb", ctx.executable._nanopb)

    ctx.actions.run(
        inputs = ctx.attr._templates.files.to_list() + ctx.attr.proto_files.files.to_list(),
        outputs = [output_dir, python_output_dir],
        executable = ctx.executable._tool,
        arguments = [args],
        tools = [protoc, ctx.executable._nanopb, ctx.executable._quickbuf],
    )

    return [
        DefaultInfo(files = depset([output_dir])),
        OutputGroupInfo(python = depset([python_output_dir])),
    ]

generate_wpimath = rule(
    implementation = __generate_wpimath_impl,
    attrs = {
        "proto_files": attr.label(
            allow_files = True,
            default = Label("//wpimath:proto_files"),
        ),
        "_nanopb": attr.label(
            default = Label("//wpiutil:nanopb_generator"),
            cfg = "exec",
            executable = True,
        ),
        "_quickbuf": attr.label(
            default = Label("//:quickbuf_protoc"),
            cfg = "exec",
            executable = True,
        ),
        "_templates": attr.label(
            default = Label("//wpimath:templates"),
        ),
        "_tool": attr.label(
            default = Label("//wpimath:generate_wpimath_py"),
            cfg = "exec",
            executable = True,
        ),
    },
    toolchains = ["@protobuf//bazel/private:proto_toolchain_type"],
)

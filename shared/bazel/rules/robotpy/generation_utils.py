def fixup_root_package_name(name):
    if name == "wpihal":
        return "hal"
    if name == "wpilib":
        return "wpilibc"
    if name == "wpilog":
        return "datalog"
    if name == "xrp":
        return "xrpVendordep"
    if name == "romi":
        return "romiVendordep"
    if name == "pyntcore":
        return "ntcore"
    if name == "halsim-ws":
        return "simulation/halsim_ws_core"
    if name == "halsim_gui":
        return "simulation/halsim_gui"
    if name == "wpimath_test":
        return "wpimath"
    if name == "robotpy_apriltag":
        return "apriltag"
    if name == "wpilib_drivers":
        return "drivers"
    if name == "robotpy_fields":
        return "fields"
    return name


def fixup_native_lib_name(name):
    return name.replace("_", "-")


def fixup_shared_lib_name(name):
    if name == "wpihal":
        return "wpiHal"
    if name == "hal":
        return "wpiHal"
    if name == "wpilib":
        return "wpilibc"
    if name == "xrp":
        return "xrpVendordep"
    if name == "romi":
        return "romiVendordep"
    return name


def fixup_dynamic_lib_name(name):
    # The robotpy wheel ships a variant of apriltag with OpenCV linked statically
    if name == "apriltag":
        return "apriltagcvstatic"
    return name


def fixup_python_dep_name(name):
    if name == "robotpy-datalog":
        return "robotpy-wpilog"
    if name == "robotpy-ntcore":
        return "pyntcore"
    if name == "wpilib":
        return "robotpy-wpilib"
    return name

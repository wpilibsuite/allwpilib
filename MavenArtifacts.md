# WPILib Maven Artifacts

WPILib publishes its built artifacts to our Maven server for use by downstream projects. This document explains the repositories, artifact naming, and the artifacts published from this repository.

## Repositories

We provide two repositories:

* (Release)     https://frcmaven.wpi.edu/artifactory/release/
* (Development) https://frcmaven.wpi.edu/artifactory/development/

The release repository is where official WPILib releases are published.
The development repository is where development artifacts from each commit to [main](https://github.com/wpilibsuite/allwpilib/tree/main) are published.

## Artifact naming and classifiers

### Java artifacts

Java artifacts are published as JARs. The main JAR has no classifier, sources use `-sources`, and javadocs use `-javadoc`.

Java artifacts published by the standard Java build use the artifact ID `<baseId>-java` under their module group ID.

Example:

```text
org.wpilib.wpiutil:wpiutil-java:<version>
```

### Native C++ artifacts

Native C++ artifacts are published as ZIPs. Common classifiers are:

* `sources` - C++ sources
* `headers` - C++ headers
* `<platform>` - binaries for a platform
* `<platform>static` - static binaries for a platform
* `<platform>debug` - debug binaries for a platform
* `<platform>staticdebug` - static debug binaries for a platform

Platform names are in the format `{os}{arch}`. Supported platforms are defined by native-utils in [`WPINativeUtilsExtension.Platforms`](https://github.com/wpilibsuite/native-utils/blob/main/src/main/java/org/wpilib/nativeutils/WPINativeUtilsExtension.java).

Binary artifacts do not include headers; use the `headers` classifier when consuming C++ headers.

For libraries with JNI support, the platform binary artifact contains the C++ library and a JNI shared library. The JNI shared library has a `jni` suffix in its file name.

Standard native C++ artifacts use the artifact ID `<baseId>-cpp`.

Example:

```text
org.wpilib.wpimath:wpimath-cpp:<version>:<classifier>@zip
org.wpilib.wpimath:wpimath-cpp:<version>:windowsx86-64staticdebug@zip
```

### Tool/application artifacts

Desktop tools are published as ZIPs containing executable bundles/artifacts for supported desktop platforms. These use platform-specific classifiers from native-utils.

## Published artifacts

The coordinates below are the Maven group/artifact IDs published by this repository. Unless noted otherwise, versions use the WPILib version for the build.

### Core libraries

| Module | Group ID | Java artifact | C++ artifact | Dependencies | Notes |
|---|---|---|---|---|---|
| wpiutil | `org.wpilib.wpiutil` | `wpiutil-java` | `wpiutil-cpp` | - | Base utility library. |
| wpinet | `org.wpilib.wpinet` | `wpinet-java` | `wpinet-cpp` | wpiutil | Networking library. |
| ntcore | `org.wpilib.ntcore` | `ntcore-java` | `ntcore-cpp` | wpinet, wpiutil, datalog | NetworkTables core. |
| ntcoreffi | `org.wpilib.ntcoreffi` | - | `ntcoreffi-cpp` | ntcore | C++ FFI artifact for ntcore. |
| hal | `org.wpilib.hal` | `hal-java` | `hal-cpp` | ntcore, wpinet, wpiutil | Hardware Abstraction Layer; uses MRC libraries. |
| wpimath | `org.wpilib.wpimath` | `wpimath-java` | `wpimath-cpp` | wpiutil, telemetry, tunables, wpiunits | Math library. Also publishes `units` headers ZIP classifier. |
| datalog | `org.wpilib.datalog` | `datalog-java` | `datalog-cpp` | wpiutil | Data log library. |
| cscore | `org.wpilib.cscore` | `cscore-java` | `cscore-cpp` | wpinet, wpiutil, OpenCV | Camera server core. Also publishes `cscore-jnicvstatic` C++ artifact for static OpenCV JNI builds. |
| drivers | `org.wpilib.drivers` | `drivers-java` | `drivers-cpp` | hal, ntcore, telemetry, tunables, wpilibc/wpilibj, wpimath, wpinet, wpiutil, wpiunits | Driver support library. |
| wpilibj | `org.wpilib.wpilibj` | `wpilibj-java` | - | hal, wpiutil, wpinet, wpimath, ntcore, telemetry, tunables, datalog | Java robot library. |
| wpilibc | `org.wpilib.wpilibc` | - | `wpilibc-cpp` | hal, ntcore, wpinet, wpiutil, wpimath, telemetry, tunables, datalog | C++ robot library. |
| telemetry | `org.wpilib.telemetry` | `telemetry-java` | `telemetry-cpp` | wpiutil | Telemetry library. |
| tunables | `org.wpilib.tunables` | `tunables-java` | `tunables-cpp` | wpiutil | Tunables library. |
| wpiunits | `org.wpilib.wpiunits` | `wpiunits-java` | - | - | Java units library. |
| fields | `org.wpilib.fields` | `fields-java` | `fields-cpp` | wpimath, wpiutil | Field layout/resources library. |
| wpigui | `org.wpilib.wpigui` | - | `wpigui-cpp` | imguiSuite, SDL GPU dependencies | C++ GUI library. |

### Field image artifacts

| Artifact | Group ID | Artifact ID | Dependencies | Notes |
|---|---|---|---|---|
| Field images (Java) | `org.wpilib.fields` | `field-images-java` | - | JAR containing field images. |
| Field images (C++) | `org.wpilib.fields` | `field-images-cpp` | - | Native ZIP artifact containing field image. |

### Libraries published as vendordeps

| Module | Group ID | Java artifact | C++ artifact | Dependencies | Notes |
|---|---|---|---|---|---|
| apriltag | `org.wpilib.apriltag` | `apriltag-java` | `apriltag-cpp` | wpimath, wpiutil, telemetry, tunables, OpenCV | AprilTag detection library. |
| cameraserver | `org.wpilib.cameraserver` | `cameraserver-java` | `cameraserver-cpp` | cscore, ntcore, hal, wpilibc/wpilibj, wpimath, wpinet, wpiutil, datalog, telemetry, tunables, OpenCV | CameraServer library. |
| commandsv2 | `org.wpilib.commandsv2` | `commandsv2-java` | `commandsv2-cpp` | wpilibc/wpilibj, hal, ntcore, wpimath, wpinet, wpiutil, datalog, telemetry, tunables, wpiannotations | WPILib Commands v2 framework. |
| commandsv3 | `org.wpilib` | `commandsv3-java` | - | wpiutil, wpinet, ntcore, hal, wpimath, wpilibj, tunables, wpiannotations | WPILib Commands v3 framework (Java). |
| romiVendordep | `org.wpilib.romiVendordep` | `romiVendordep-java` | `romiVendordep-cpp` | wpilibc/wpilibj, hal, ntcore, wpimath, wpinet, wpiutil, telemetry, tunables | Romi vendordep. |
| xrpVendordep | `org.wpilib.xrpVendordep` | `xrpVendordep-java` | `xrpVendordep-cpp` | wpilibc/wpilibj, hal, ntcore, wpimath, wpinet, wpiutil, telemetry, tunables | XRP vendordep. |

### Annotation/processor/utility Java artifacts

| Module | Group ID | Artifact ID | Dependencies | Notes |
|---|---|---|---|---|
| wpiannotations | `org.wpilib` | `annotations-java` | - | Annotation definitions used by WPILib Java tooling. |
| javacPlugin | `org.wpilib` | `javac-plugin-java` | wpiannotations | Java compiler plugin. |
| epilogue-runtime | `org.wpilib.epilogue` | `epilogue-runtime-java` | wpilibj, wpiunits, telemetry, ntcore, tunables, wpimath, hal | Epilogue runtime. |
| epilogue-processor | `org.wpilib.epilogue` | `epilogue-processor-java` | epilogue-runtime, commandsv2, hal, ntcore, tunables, wpilibj, wpimath | Epilogue annotation processor. |
| allwpilib-java | `org.wpilib.allwpilib` | `allwpilib-java` | datalog, epilogue-runtime, hal, telemetry, tunables, ntcore, wpilibj, wpimath, wpinet, wpiunits, wpiutil | Aggregate Java artifact/module metadata for WPILib Java modules. |

### Glass and simulation GUI artifacts

| Module | Group ID | Artifact ID | Dependencies | Notes |
|---|---|---|---|---|
| Glass app | `org.wpilib.tools` | `Glass` | - | Desktop Glass application ZIP. |
| libglass | `org.wpilib.glass` | `libglass` | wpigui, wpimath, wpiutil, fields, telemetry, tunables, imguiSuite | Glass C++ library. |
| libglassnt | `org.wpilib.glass` | `libglassnt` | libglass, ntcore, wpinet, wpimath, wpigui, fields, wpiutil, telemetry, tunables, imguiSuite | Glass NT integration library. |

### HALSim extensions

HALSim extensions are published as native C++ ZIP artifacts under `org.wpilib.halsim`.

| Module | Artifact ID | Dependencies | Notes |
|---|---|---|---|
| halsim_gui | `halsim_gui` | glass/glassnt, wpigui, fields, wpimath, hal, ntcore, wpinet, wpiutil, telemetry, tunables, imguiSuite | GUI simulation extension. |
| halsim_ws_core | `halsim_ws_core` | hal, ntcore, wpinet, wpiutil | WebSocket simulation core library. |
| halsim_ws_server | `halsim_ws_server` | halsim_ws_core, hal, ntcore, wpinet, wpiutil | WebSocket server simulation extension. |
| halsim_ws_client | `halsim_ws_client` | halsim_ws_core, hal, ntcore, wpinet, wpiutil | WebSocket client simulation extension. |
| halsim_ds_socket | `halsim_ds_socket` | hal, halMrc/mrclib, ntcore, wpinet, wpiutil | Driver Station socket simulation extension. |
| halsim_xrp | `halsim_xrp` | halsim_ws_core, ntcore, wpinet, wpiutil | XRP simulation extension. |

### Tools

Desktop tools are published under `org.wpilib.tools` as platform ZIP artifacts.

| Tool | Artifact ID | Dependencies | Notes |
|---|---|---|---|
| DataLogTool | `DataLogTool` | - | Desktop log viewer tool. |
| OutlineViewer | `OutlineViewer` | - | NetworkTables viewer tool. |
| SysId | `SysId` | - | System identification tool. |
| WPIcal | `wpical` | - | Calibration tool. |
| FilterDesigner | `FilterDesigner` | - | Filter design tool. |

### Documentation and examples

| Artifact | Group ID | Artifact ID | Dependencies | Notes |
|---|---|---|---|---|
| Java documentation | `org.wpilib.wpilibj` | `documentation` | - | ZIP containing generated Java API documentation. |
| C++ documentation | `org.wpilib.wpilibc` | `documentation` | - | ZIP containing generated C++ API documentation. |
| Java examples | `org.wpilib.wpilibj` | `examples` | - | ZIP containing Java examples. |
| Java templates | `org.wpilib.wpilibj` | `templates` | - | ZIP containing Java template. |
| Java commands | `org.wpilib.wpilibj` | `commands` | - | ZIP containing Java command templates. |
| Java snippets | `org.wpilib.wpilibj` | `snippets` | - | ZIP containing Java snippets. |
| C++ examples | `org.wpilib.wpilibc` | `examples` | - | ZIP containing C++ exampless. |
| C++ templates | `org.wpilib.wpilibc` | `templates` | - | ZIP containing C++ templates. |
| C++ commands | `org.wpilib.wpilibc` | `commands` | - | ZIP containing C++ command templates. |
| C++ snippets | `org.wpilib.wpilibc` | `snippets` | - | ZIP containing C++ snippets. |

### Miscellaneous

| Module | Group ID | Java artifact | C++ artifact | Dependencies | Notes |
|---|---|---|---|---|---|
| msvcruntime | `org.wpilib.msvc` | - | - | - | Publishes `runtime` ZIPs with classifiers for Windows runtime redistributables (for example `x64`, `arm64`). |

## Third-party artifacts

This repository publishes builds of the following third-party software:

| Artifact | Group ID | Artifact ID | Dependencies | Notes |
|---|---|---|---|---|
| Catch2 | `org.wpilib.thirdparty.catch2` | `catch2-cpp` | - | C++ test framework headers/sources/binaries as used by WPILib builds. |
| ImGui Suite | `org.wpilib.thirdparty.imguiSuite` | `imguiSuite-cpp` | - | ImGui/ImPlot/related UI dependencies used by WPILib GUI tools. |

Other third-party software is published from separate repositories:

* Ceres: https://github.com/wpilibsuite/thirdparty-ceres
* GTSAM: https://github.com/wpilibsuite/thirdparty-gtsam
* OpenCV: https://github.com/wpilibsuite/thirdparty-opencv
* [libssh2](https://github.com/wpilibsuite/thirdparty-libssh) is published as `libssh`.
* libsdl: https://github.com/wpilibsuite/thirdparty-libsdl

The artifacts are based at `org.wpilib.thirdparty` in the repository.

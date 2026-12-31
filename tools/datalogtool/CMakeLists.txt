project(datalogtool)

find_package(libssh2 CONFIG QUIET)
if(NOT TARGET libssh2::libssh2)
    # Some distributions only ship the pkg-config file.
    find_package(PkgConfig QUIET)
    if(PkgConfig_FOUND)
        pkg_check_modules(LIBSSH2 QUIET IMPORTED_TARGET libssh2)
    endif()
    if(NOT TARGET PkgConfig::LIBSSH2)
        message(STATUS "Skipping Data Log Tool because libssh2 was not found")
        return()
    endif()
    add_library(libssh2::libssh2 ALIAS PkgConfig::LIBSSH2)
endif()

include(CompileWarnings)
include(AddTest)
include(GenResources)
include(LinkMacOSGUI)

configure_file(src/main/generate/WPILibVersion.cpp.in WPILibVersion.cpp)
generate_resources(src/main/native/resources generated/main/cpp DLT dlt datalogtool_resources_src)

file(GLOB datalogtool_src src/main/native/cpp/*.cpp ${CMAKE_CURRENT_BINARY_DIR}/WPILibVersion.cpp)

if(WIN32)
    set(datalogtool_rc src/main/native/win/datalogtool.rc)
elseif(APPLE)
    set(MACOSX_BUNDLE_ICON_FILE datalogtool.icns)
    set(APP_ICON_MACOSX src/main/native/mac/datalogtool.icns)
    set_source_files_properties(${APP_ICON_MACOSX} PROPERTIES MACOSX_PACKAGE_LOCATION "Resources")
endif()

add_executable(
    datalogtool
    ${datalogtool_src}
    ${datalogtool_resources_src}
    ${datalogtool_rc}
    ${APP_ICON_MACOSX}
)
wpilib_link_macos_gui(datalogtool)
wpilib_target_warnings(datalogtool)
target_link_libraries(
    datalogtool
    libglass
    libssh2::libssh2
    datalog
    wpinet
    wpiutil
)

if(WIN32)
    set_target_properties(datalogtool PROPERTIES WIN32_EXECUTABLE YES)
elseif(APPLE)
    set_target_properties(datalogtool PROPERTIES MACOSX_BUNDLE YES OUTPUT_NAME "datalogTool")
endif()

if(WPILIB_WITH_TESTS)
    wpilib_add_test(datalogtool src/test/native/cpp)
    target_sources(
        datalogtool_test
        PRIVATE src/main/native/cpp/CsvExport.cpp src/main/native/cpp/DownloadFile.cpp
    )
    target_include_directories(datalogtool_test PRIVATE src/main/native/cpp)
    target_link_libraries(datalogtool_test libssh2::libssh2 datalog wpinet wpiutil)
endif()

if(WPILIB_WITH_IMGUI_TESTS)
    wpilib_add_imgui_test(datalogtool src/test/native/imgui)
    wpilib_link_macos_gui(datalogtool_imgui_test)
    target_sources(
        datalogtool_imgui_test
        PRIVATE ${datalogtool_src} ${datalogtool_resources_src} ${datalogtool_rc} ${APP_ICON_MACOSX}
    )
    target_link_libraries(
        datalogtool_imgui_test
        libglass_for_tests
        libssh2::libssh2
        datalog
        wpinet
        wpiutil
    )
endif()

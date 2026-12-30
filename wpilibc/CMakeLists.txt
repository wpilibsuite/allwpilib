project(wpilibc)

include(CompileWarnings)
include(AddTest)

configure_file(src/generate/WPILibVersion.cpp.in WPILibVersion.cpp)

file(GLOB_RECURSE wpilibc_native_src src/main/native/cpp/*.cpp src/generated/main/native/cpp/*.cpp)

add_library(wpilibc ${wpilibc_native_src} ${CMAKE_CURRENT_BINARY_DIR}/WPILibVersion.cpp)
set_target_properties(wpilibc PROPERTIES DEBUG_POSTFIX "d")

target_include_directories(
    wpilibc
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src/main/native/include>
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/src/generated/main/native/include>
        $<INSTALL_INTERFACE:${include_dest}/wpilibc>
)
wpilib_target_warnings(wpilibc)
target_link_libraries(
    wpilibc
    PUBLIC hal telemetry tunables ntcore wpimath datalog
)

set_property(TARGET wpilibc PROPERTY FOLDER "libraries")

install(TARGETS wpilibc EXPORT wpilibc)
export(TARGETS wpilibc FILE wpilibc.cmake NAMESPACE wpilibc::)
install(DIRECTORY src/main/native/include/ DESTINATION "${include_dest}/wpilibc")
install(DIRECTORY src/generated/main/native/include/ DESTINATION "${include_dest}/wpilibc")

configure_file(wpilibc-config.cmake.in ${WPILIB_BINARY_DIR}/wpilibc-config.cmake)
install(FILES ${WPILIB_BINARY_DIR}/wpilibc-config.cmake DESTINATION share/wpilibc)
install(EXPORT wpilibc DESTINATION share/wpilibc)

if(WPILIB_WITH_TESTS)
    wpilib_add_test(wpilibc src/test/native/cpp)
    file(GLOB_RECURSE wpilibc_generated_test_src src/generated/test/native/cpp/*.cpp)
    target_sources(wpilibc_test PRIVATE ${wpilibc_generated_test_src})
    target_include_directories(wpilibc_test PRIVATE src/test/native/include)
    target_link_libraries(wpilibc_test wpilibc)

    add_executable(
        wpilibc_shutdown_test
        src/test/native/shutdown/TracerShutdownTest.cpp
        src/main/native/cpp/system/Tracer.cpp
    )
    wpilib_target_warnings(wpilibc_shutdown_test)
    target_link_libraries(wpilibc_shutdown_test catch2 wpilibc)
    add_test(NAME wpilibc_shutdown_test COMMAND wpilibc_shutdown_test)
    set_tests_properties(wpilibc_shutdown_test PROPERTIES TIMEOUT 15)

    add_executable(
        wpilibc_early_tracer_shutdown_test
        src/test/native/shutdown/early/TracerEarlyShutdownTest.cpp
        src/main/native/cpp/system/Tracer.cpp
    )
    wpilib_target_warnings(wpilibc_early_tracer_shutdown_test)
    target_link_libraries(wpilibc_early_tracer_shutdown_test catch2 wpilibc)
    add_test(NAME wpilibc_early_tracer_shutdown_test COMMAND wpilibc_early_tracer_shutdown_test)
    set_tests_properties(wpilibc_early_tracer_shutdown_test PROPERTIES TIMEOUT 15)
endif()

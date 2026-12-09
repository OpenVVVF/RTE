add_executable(RTEFirmwareBuilder
    src/Main.cpp
    src/Builder.cpp
    src/ImageManifest.cpp
    src/Toolchain.cpp
)

target_link_libraries(RTEFirmwareBuilder
    PRIVATE RTELogger nlohmann_json project_warnings
)

# Ensure RTECodeEmitter is built so the builder can invoke it for --graph flows.
add_dependencies(RTEFirmwareBuilder RTECodeEmitter)

add_executable(RTEFirmwareBuilder_tests
    tests/test_image_manifest.cpp
    src/ImageManifest.cpp
)

target_include_directories(RTEFirmwareBuilder_tests PRIVATE src)
target_link_libraries(RTEFirmwareBuilder_tests
    PRIVATE nlohmann_json GTest::gtest_main project_warnings
)

gtest_discover_tests(RTEFirmwareBuilder_tests)

#include <RTEAutomation/Target.h>

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>

namespace {

TEST(TargetConfig, DefaultsPreserveStm32Contract) {
    const auto root = std::filesystem::temp_directory_path() / "rte_target_defaults";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);

    RTEAutomation::TargetConfig target;
    std::string error;
    ASSERT_TRUE(RTEAutomation::LoadTargetConfig(root, target, error)) << error;
    EXPECT_EQ(target.buildTarget, "STM32CubeMX");
    EXPECT_EQ(target.executableArtifact, "STM32CubeMX.elf");
    EXPECT_EQ(target.binaryArtifact, "STM32CubeMX.bin");
    EXPECT_EQ(target.flashTarget, "main");
    std::filesystem::remove_all(root);
}

TEST(TargetConfig, ReadsC2000BuildAndFlashMetadata) {
    const auto root = std::filesystem::temp_directory_path() / "rte_target_c2000";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    std::ofstream(root / "rte_target.json") << R"({
        "schema": 1,
        "id": "f28379d",
        "toolchain": "ti-c2000",
        "build_target": "F28379D",
        "executable_artifact": "F28379D.out",
        "binary_artifact": "F28379D.bin",
        "flash_target": "c2000",
        "connection_file": "F28379D.ccxml",
        "protocol": "ivp",
        "baud": 921600,
        "serial_match": "XDS100"
    })";

    RTEAutomation::TargetConfig target;
    std::string error;
    ASSERT_TRUE(RTEAutomation::LoadTargetConfig(root, target, error)) << error;
    EXPECT_EQ(target.id, "f28379d");
    EXPECT_EQ(target.toolchain, "ti-c2000");
    EXPECT_EQ(target.buildTarget, "F28379D");
    EXPECT_EQ(target.executableArtifact, "F28379D.out");
    EXPECT_EQ(target.binaryArtifact, "F28379D.bin");
    EXPECT_EQ(target.flashTarget, "c2000");
    EXPECT_EQ(target.connectionFile, "F28379D.ccxml");
    EXPECT_EQ(target.protocol, "ivp");
    EXPECT_EQ(target.baud, 921600);
    EXPECT_EQ(target.serialMatch, "XDS100");
    const auto nested = root / "Images/C2000/F28379D";
    std::filesystem::create_directories(nested);
    std::filesystem::copy_file(root / "rte_target.json", nested / "rte_target.json");
    EXPECT_EQ(RTEAutomation::FindTargetBase(root, "f28379d"), nested);
    EXPECT_TRUE(RTEAutomation::FindTargetBase(root, "missing").empty());
    std::filesystem::remove_all(root);
}

TEST(TargetConfig, RejectsArtifactPaths) {
    const auto root = std::filesystem::temp_directory_path() / "rte_target_bad_artifact";
    std::filesystem::remove_all(root);
    std::filesystem::create_directories(root);
    std::ofstream(root / "rte_target.json")
        << R"({"executable_artifact":"../firmware.out"})";

    RTEAutomation::TargetConfig target;
    std::string error;
    EXPECT_FALSE(RTEAutomation::LoadTargetConfig(root, target, error));
    EXPECT_NE(error.find("plain file names"), std::string::npos);
    std::filesystem::remove_all(root);
}

}  // namespace

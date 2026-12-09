#include "ImageManifest.h"

#include <gtest/gtest.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace {

class ImageManifestTest : public testing::Test {
protected:
    void SetUp() override {
        directory = std::filesystem::temp_directory_path() /
                    ("rte-image-manifest-" + std::to_string(counter++));
        std::filesystem::create_directories(directory);
    }

    void TearDown() override {
        std::filesystem::remove_all(directory);
    }

    void Write(const std::string& text) {
        std::ofstream(directory / "rte-image.json") << text;
    }

    std::filesystem::path directory;
    static int counter;
};

int ImageManifestTest::counter = 0;

TEST_F(ImageManifestTest, MissingManifestKeepsStm32Defaults) {
    std::string error;
    const auto manifest = RTEFirmwareBuilder::LoadImageManifest(directory, error);
    ASSERT_TRUE(manifest.has_value());
    EXPECT_EQ(manifest->buildTarget, "STM32CubeMX");
    EXPECT_EQ(manifest->elfArtifact, "STM32CubeMX.elf");
    EXPECT_EQ(manifest->toolchain, "auto");
    EXPECT_FALSE(manifest->provisionScript.has_value());
}

TEST_F(ImageManifestTest, ReadsTargetArtifactsAndProvisioning) {
    Write(R"({
        "schemaVersion": 1,
        "name": "example",
        "toolchain": "ti-c2000",
        "build": {"target": "ExampleFW", "elf": "ExampleFW.out", "bin": "ExampleFW.bin"},
        "provisioning": {"script": "tools/provision.sh"}
    })");
    std::string error;
    const auto manifest = RTEFirmwareBuilder::LoadImageManifest(directory, error);
    ASSERT_TRUE(manifest.has_value()) << error;
    EXPECT_EQ(manifest->name, "example");
    EXPECT_EQ(manifest->buildTarget, "ExampleFW");
    EXPECT_EQ(manifest->elfArtifact, "ExampleFW.out");
    EXPECT_EQ(manifest->binArtifact, "ExampleFW.bin");
    ASSERT_TRUE(manifest->provisionScript.has_value());
    EXPECT_EQ(*manifest->provisionScript, "tools/provision.sh");
}

TEST_F(ImageManifestTest, RejectsAbsoluteArtifacts) {
    Write(R"({
        "schemaVersion": 1,
        "build": {"elf": "/tmp/firmware.out"}
    })");
    std::string error;
    EXPECT_FALSE(RTEFirmwareBuilder::LoadImageManifest(directory, error).has_value());
    EXPECT_NE(error.find("relative path"), std::string::npos);
}

TEST_F(ImageManifestTest, RejectsUnsupportedSchema) {
    Write(R"({"schemaVersion": 2})");
    std::string error;
    EXPECT_FALSE(RTEFirmwareBuilder::LoadImageManifest(directory, error).has_value());
    EXPECT_NE(error.find("schemaVersion"), std::string::npos);
}

}  // namespace

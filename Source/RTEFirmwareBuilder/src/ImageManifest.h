#pragma once

#include <filesystem>
#include <optional>
#include <string>

namespace RTEFirmwareBuilder {

struct ImageManifest {
    std::string name = "STM32CubeMX";
    std::string toolchain = "auto";
    std::string buildTarget = "STM32CubeMX";
    std::filesystem::path elfArtifact = "STM32CubeMX.elf";
    std::filesystem::path binArtifact = "STM32CubeMX.bin";
    std::optional<std::filesystem::path> provisionScript;
};

std::optional<ImageManifest> LoadImageManifest(
    const std::filesystem::path& firmwareSource,
    std::string& error);

}  // namespace RTEFirmwareBuilder

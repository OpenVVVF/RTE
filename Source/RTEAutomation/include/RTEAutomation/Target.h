#pragma once

#include <filesystem>
#include <string>

namespace RTEAutomation {

struct TargetConfig {
    std::string id = "stm32";
    std::string toolchain;
    std::string buildTarget = "STM32CubeMX";
    std::string executableArtifact = "STM32CubeMX.elf";
    std::string binaryArtifact = "STM32CubeMX.bin";
    std::string flashTarget = "main";
    std::string connectionFile;
};

bool LoadTargetConfig(const std::filesystem::path& firmwareSource,
                      TargetConfig& config, std::string& error);

}  // namespace RTEAutomation

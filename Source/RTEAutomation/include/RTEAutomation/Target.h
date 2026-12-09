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
    std::string protocol;
    int baud = 0;
    std::string serialMatch;
};

bool LoadTargetConfig(const std::filesystem::path& firmwareSource,
                      TargetConfig& config, std::string& error);
std::filesystem::path FindTargetBase(const std::filesystem::path& start,
                                     const std::string& targetId);
std::string DiscoverTargetSerial(const TargetConfig& config);

}  // namespace RTEAutomation

#include <RTEAutomation/Target.h>

#include <nlohmann/json.hpp>

#include <fstream>
#include <sstream>

namespace RTEAutomation {
namespace {

bool ReadString(const nlohmann::json& json, const char* key,
                std::string& destination, std::string& error) {
    if (!json.contains(key)) return true;
    if (!json[key].is_string() || json[key].get<std::string>().empty()) {
        error = std::string("target field '") + key + "' must be a non-empty string";
        return false;
    }
    destination = json[key].get<std::string>();
    return true;
}

bool IsArtifactName(const std::string& value) {
    const std::filesystem::path path(value);
    return !value.empty() && path.filename() == path && value != "." && value != "..";
}

}  // namespace

bool LoadTargetConfig(const std::filesystem::path& firmwareSource,
                      TargetConfig& config, std::string& error) {
    const auto path = firmwareSource / "rte_target.json";
    if (!std::filesystem::exists(path)) {
        config = TargetConfig{};
        return true;
    }

    std::ifstream input(path);
    if (!input) {
        error = "could not open target descriptor: " + path.string();
        return false;
    }
    std::ostringstream contents;
    contents << input.rdbuf();

    nlohmann::json json;
    try {
        json = nlohmann::json::parse(contents.str());
    } catch (const std::exception& exception) {
        error = "could not parse " + path.string() + ": " + exception.what();
        return false;
    }
    if (!json.is_object()) {
        error = "target descriptor must contain a JSON object: " + path.string();
        return false;
    }
    if (json.contains("schema") && json["schema"] != 1) {
        error = "unsupported target descriptor schema in " + path.string();
        return false;
    }

    config = TargetConfig{};
    if (!ReadString(json, "id", config.id, error) ||
        !ReadString(json, "toolchain", config.toolchain, error) ||
        !ReadString(json, "build_target", config.buildTarget, error) ||
        !ReadString(json, "executable_artifact", config.executableArtifact, error) ||
        !ReadString(json, "binary_artifact", config.binaryArtifact, error) ||
        !ReadString(json, "flash_target", config.flashTarget, error) ||
        !ReadString(json, "connection_file", config.connectionFile, error)) {
        return false;
    }
    if (!IsArtifactName(config.executableArtifact) || !IsArtifactName(config.binaryArtifact)) {
        error = "target artifact names must be plain file names: " + path.string();
        return false;
    }
    return true;
}

}  // namespace RTEAutomation

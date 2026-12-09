#include <RTEAutomation/Target.h>

#include <nlohmann/json.hpp>

#include <cstdlib>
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
        !ReadString(json, "connection_file", config.connectionFile, error) ||
        !ReadString(json, "protocol", config.protocol, error) ||
        !ReadString(json, "serial_match", config.serialMatch, error)) {
        return false;
    }
    if (json.contains("baud")) {
        if (!json["baud"].is_number_integer() || json["baud"].get<int>() <= 0) {
            error = "target field 'baud' must be a positive integer";
            return false;
        }
        config.baud = json["baud"].get<int>();
    }
    if (!IsArtifactName(config.executableArtifact) || !IsArtifactName(config.binaryArtifact)) {
        error = "target artifact names must be plain file names: " + path.string();
        return false;
    }
    return true;
}

std::filesystem::path FindTargetBase(const std::filesystem::path& start,
                                     const std::string& targetId) {
    if (targetId.empty()) return {};
    std::filesystem::path dir = std::filesystem::absolute(start);
    for (int level = 0; level < 8 && !dir.empty(); ++level) {
        const auto images = dir / "Images";
        std::error_code ec;
        if (std::filesystem::is_directory(images, ec)) {
            std::filesystem::recursive_directory_iterator it(images, ec), end;
            while (!ec && it != end) {
                if (it.depth() > 4) {
                    it.disable_recursion_pending();
                    it.increment(ec);
                    continue;
                }
                if (it->is_regular_file(ec) && it->path().filename() == "rte_target.json") {
                    TargetConfig candidate;
                    std::string ignored;
                    if (LoadTargetConfig(it->path().parent_path(), candidate, ignored) &&
                        candidate.id == targetId) {
                        return it->path().parent_path();
                    }
                }
                it.increment(ec);
            }
        }
        const auto parent = dir.parent_path();
        if (parent == dir) break;
        dir = parent;
    }
    return {};
}

std::string DiscoverTargetSerial(const TargetConfig& config) {
    if (config.serialMatch.empty()) return {};
#if defined(__linux__)
    std::filesystem::path directory = "/dev/serial/by-id";
    if (const char* override = std::getenv("RTE_SERIAL_BY_ID_DIR")) directory = override;
    std::error_code ec;
    if (!std::filesystem::is_directory(directory, ec)) return {};
    std::string match;
    for (const auto& entry : std::filesystem::directory_iterator(directory, ec)) {
        if (entry.path().filename().string().find(config.serialMatch) == std::string::npos)
            continue;
        if (!match.empty()) return {};
        match = entry.path().string();
    }
    return match;
#else
    return {};
#endif
}

}  // namespace RTEAutomation

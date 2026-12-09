#include "ImageManifest.h"

#include <nlohmann/json.hpp>

#include <fstream>

namespace RTEFirmwareBuilder {
namespace {

bool ReadString(const nlohmann::json& object,
                const char* key,
                std::string& value,
                std::string& error) {
    const auto it = object.find(key);
    if (it == object.end()) return true;
    if (!it->is_string() || it->get<std::string>().empty()) {
        error = std::string("rte-image.json field '") + key + "' must be a non-empty string";
        return false;
    }
    value = it->get<std::string>();
    return true;
}

bool ReadRelativePath(const nlohmann::json& object,
                      const char* key,
                      std::filesystem::path& value,
                      std::string& error) {
    std::string text;
    if (!ReadString(object, key, text, error)) return false;
    if (text.empty()) return true;
    const std::filesystem::path path(text);
    if (path.is_absolute() || path.has_root_name()) {
        error = std::string("rte-image.json field '") + key + "' must be a relative path";
        return false;
    }
    value = path;
    return true;
}

}  // namespace

std::optional<ImageManifest> LoadImageManifest(
    const std::filesystem::path& firmwareSource,
    std::string& error) {
    ImageManifest manifest;
    const auto path = firmwareSource / "rte-image.json";
    if (!std::filesystem::exists(path)) return manifest;

    std::ifstream input(path);
    if (!input) {
        error = "Unable to open image manifest: " + path.string();
        return std::nullopt;
    }

    nlohmann::json root;
    try {
        input >> root;
    } catch (const nlohmann::json::exception& exception) {
        error = "Invalid image manifest " + path.string() + ": " + exception.what();
        return std::nullopt;
    }
    if (!root.is_object()) {
        error = "Image manifest must contain a JSON object: " + path.string();
        return std::nullopt;
    }

    const auto schema = root.value("schemaVersion", 0);
    if (schema != 1) {
        error = "Unsupported or missing schemaVersion in " + path.string();
        return std::nullopt;
    }
    if (!ReadString(root, "name", manifest.name, error) ||
        !ReadString(root, "toolchain", manifest.toolchain, error)) {
        return std::nullopt;
    }

    if (const auto it = root.find("build"); it != root.end()) {
        if (!it->is_object()) {
            error = "rte-image.json field 'build' must be an object";
            return std::nullopt;
        }
        if (!ReadString(*it, "target", manifest.buildTarget, error) ||
            !ReadRelativePath(*it, "elf", manifest.elfArtifact, error) ||
            !ReadRelativePath(*it, "bin", manifest.binArtifact, error)) {
            return std::nullopt;
        }
    }

    if (const auto it = root.find("provisioning"); it != root.end()) {
        if (!it->is_object()) {
            error = "rte-image.json field 'provisioning' must be an object";
            return std::nullopt;
        }
        std::filesystem::path script;
        if (!ReadRelativePath(*it, "script", script, error)) return std::nullopt;
        if (script.empty()) {
            error = "rte-image.json provisioning.script must not be empty";
            return std::nullopt;
        }
        manifest.provisionScript = script;
    }

    return manifest;
}

}  // namespace RTEFirmwareBuilder

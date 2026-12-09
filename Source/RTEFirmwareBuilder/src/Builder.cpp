#include "Builder.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <sstream>
#include <thread>
#include <unistd.h>

namespace RTEFirmwareBuilder {

namespace {

std::vector<std::filesystem::path> GetPathDirs() {
    std::vector<std::filesystem::path> dirs;
    const char* pathEnv = std::getenv("PATH");
    if (!pathEnv) return dirs;

    std::string segment;
    std::istringstream iss(pathEnv);
    while (std::getline(iss, segment, ':')) {
        if (!segment.empty()) {
            dirs.emplace_back(segment);
        }
    }
    return dirs;
}

std::optional<std::filesystem::path> FindExecutableInPath(const std::string& name) {
    for (const auto& dir : GetPathDirs()) {
        auto candidate = dir / name;
        if (std::filesystem::is_regular_file(candidate)) {
            return candidate;
        }
    }
    return std::nullopt;
}

std::string ShellQuote(std::string_view arg) {
    std::string result;
    result.reserve(arg.size() + 2);
    result.push_back('\'');
    for (char c : arg) {
        if (c == '\'') {
            result += "'\\''";
        } else {
            result.push_back(c);
        }
    }
    result.push_back('\'');
    return result;
}

std::string JoinArgs(const std::vector<std::string>& args) {
    std::string result;
    for (size_t i = 0; i < args.size(); ++i) {
        if (i > 0) result.push_back(' ');
        result += ShellQuote(args[i]);
    }
    return result;
}

std::string ToLower(std::string_view s) {
    std::string out(s);
    std::transform(out.begin(), out.end(), out.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

std::optional<std::filesystem::path> SelfExecutablePath() {
    std::array<char, 4096> buf{};
    ssize_t len = readlink("/proc/self/exe", buf.data(), buf.size() - 1);
    if (len <= 0) return std::nullopt;
    buf[static_cast<size_t>(len)] = '\0';
    return std::filesystem::canonical(buf.data());
}

std::filesystem::path FindProjectRoot(std::filesystem::path dir) {
    dir = std::filesystem::absolute(dir);
    for (int i = 0; i < 8 && !dir.empty(); ++i, dir = dir.parent_path()) {
        if (std::filesystem::exists(dir / ".git") ||
            (std::filesystem::is_directory(dir / "Images") &&
             std::filesystem::is_directory(dir / "Tools"))) {
            return dir;
        }
    }
    return std::filesystem::current_path();
}

}  // namespace

Builder::Builder(RTECodeEmitter::Logger& logger) : logger_(logger) {}

bool Builder::Run(const BuilderOptions& options) {
    if (!ValidateOptions(options)) return false;

    std::string manifestError;
    const auto manifest = LoadImageManifest(options.fwSrc, manifestError);
    if (!manifest) {
        logger_.Error(manifestError);
        return false;
    }

    std::filesystem::path effectiveFwSrc = options.fwSrc;

    if (options.graphPath) {
        if (!RunEmitter(options, effectiveFwSrc)) return false;
    }

    const std::string toolchainMode = options.toolchainMode == "auto"
        ? manifest->toolchain
        : options.toolchainMode;
    if (options.toolchainMode == "auto" || options.toolchainMode == manifest->toolchain) {
        if (!ProvisionImage(options, effectiveFwSrc, *manifest)) return false;
    }

    auto toolchain = DetectToolchain(effectiveFwSrc, toolchainMode, logger_);
    if (!toolchain) {
        if (toolchainMode == "ti-c2000") {
            logger_.Error("No usable TI C2000 toolchain found after image provisioning. "
                          "Re-run with --verbosity debug for provisioning details.");
        } else {
            logger_.Error("No usable ARM toolchain found. The firmware needs both "
                          "arm-none-eabi-gcc and arm-none-eabi-g++. Options:\n"
                          "  1. Run Tools/install_stm32_toolchain.sh to download the xPack toolchain "
                          "     into a project-local .tools/ directory.\n"
                          "  2. Install via your distro package manager, e.g.:\n"
                          "       Debian/Ubuntu: sudo apt install gcc-arm-none-eabi\n"
                          "       Fedora:        sudo dnf install arm-none-eabi-gcc-cs arm-none-eabi-gcc-cs-c++\n"
                          "       Arch:          sudo pacman -S arm-none-eabi-gcc arm-none-eabi-newlib\n"
                          "  3. Use the xPack/Arm GNU toolchain and ensure its bin directory is in PATH.");
        }
        return false;
    }

    if (options.clean && !options.dryRun) {
        logger_.Info("Cleaning build directory: " + options.buildDir.string());
        std::filesystem::remove_all(options.buildDir);
    }

    if (!Configure(options, effectiveFwSrc, *toolchain)) return false;
    if (!Build(options, *manifest, *toolchain)) return false;
    if (!Verify(options, *manifest, *toolchain)) return false;

    logger_.Info("Firmware build completed successfully: " + manifest->name);
    return true;
}

bool Builder::ValidateOptions(const BuilderOptions& options) const {
    auto cmakeLists = options.fwSrc / "CMakeLists.txt";
    if (!std::filesystem::is_regular_file(cmakeLists)) {
        logger_.Error("Firmware source does not contain CMakeLists.txt: " +
                      options.fwSrc.string());
        return false;
    }

    if (options.graphPath || options.baseSrc || options.outputDir) {
        if (!options.graphPath || !options.baseSrc || !options.outputDir) {
            logger_.Error("--graph, --base-src, and --output must all be supplied together.");
            return false;
        }
        if (!std::filesystem::is_regular_file(*options.graphPath)) {
            logger_.Error("Graph file not found: " + options.graphPath->string());
            return false;
        }
        auto baseCmake = *options.baseSrc / "CMakeLists.txt";
        if (!std::filesystem::is_regular_file(baseCmake)) {
            logger_.Error("Base firmware source missing CMakeLists.txt: " +
                          options.baseSrc->string());
            return false;
        }
    }

    return true;
}

bool Builder::RunEmitter(const BuilderOptions& options,
                         std::filesystem::path& effectiveFwSrc) const {
    auto emitterExe = FindRTECodeEmitter();
    if (!emitterExe) {
        logger_.Error("Could not locate RTECodeEmitter executable. Make sure the RTE project "
                      "is built and RTEFirmwareBuilder is run from the build output directory.");
        return false;
    }

    std::vector<std::string> args;
    args.push_back(emitterExe->string());
    args.push_back("--base-src");
    args.push_back(options.baseSrc->string());
    args.push_back("--graph");
    args.push_back(options.graphPath->string());
    args.push_back("--output");
    args.push_back(options.outputDir->string());
    args.push_back("--verbosity");
    args.push_back(RTECodeEmitter::Logger::LevelToString(options.verbosity));

    if (!RunCommand("Running RTECodeEmitter", args, options.dryRun)) {
        logger_.Error("RTECodeEmitter failed.");
        return false;
    }

    effectiveFwSrc = *options.outputDir;
    logger_.Info("Emitter produced firmware tree at: " + effectiveFwSrc.string());
    return true;
}

bool Builder::ProvisionImage(const BuilderOptions& options,
                             const std::filesystem::path& fwSrc,
                             const ImageManifest& manifest) const {
    if (!manifest.provisionScript) return true;

    const auto script = fwSrc / *manifest.provisionScript;
    if (!std::filesystem::is_regular_file(script)) {
        logger_.Error("Image provisioning script not found: " + script.string());
        return false;
    }
    const auto cacheDir = FindProjectRoot(options.fwSrc) / ".tools";
    logger_.Info("Ensuring dependencies for " + manifest.name +
                 " (cache: " + cacheDir.string() + ")");
    return RunCommand("Provisioning " + manifest.name,
                      {"bash", script.string(), "--cache-dir", cacheDir.string()},
                      options.dryRun);
}

bool Builder::Configure(const BuilderOptions& options,
                        const std::filesystem::path& fwSrc,
                        const ToolchainInfo& toolchain) const {
    std::string generator = options.generator;

    if (ToLower(generator) == "ninja") {
        if (!FindExecutableInPath("ninja") && !FindExecutableInPath("ninja-build")) {
            logger_.Warning("Ninja generator requested but ninja/ninja-build not found; "
                            "falling back to Unix Makefiles.");
            generator = "Unix Makefiles";
        }
    }

    std::vector<std::string> args;
    args.push_back("cmake");
    args.push_back("-S");
    args.push_back(fwSrc.string());
    args.push_back("-B");
    args.push_back(options.buildDir.string());
    args.push_back("-G");
    args.push_back(generator);
    args.push_back("-DCMAKE_TOOLCHAIN_FILE=" + toolchain.toolchainFile.string());
    args.push_back("-DCMAKE_BUILD_TYPE=" + options.buildType);
    if (toolchain.type == ToolchainType::TiC2000) {
        args.push_back("-DC2000_CGT_ROOT=" + toolchain.compilerDir.parent_path().string());
        args.push_back("-DC2000WARE_ROOT=" + toolchain.sdkDir.string());
    }

    /* The emitted tree lives outside the repo: point the firmware at the
     * shared InverterProtocol library explicitly (default in the firmware
     * CMake only covers in-tree builds). */
    {
        std::error_code ec;
        const auto ivpCore = std::filesystem::weakly_canonical(
            options.fwSrc / ".." / ".." / "Lib" / "InverterProtocol", ec);
        if (!ec && std::filesystem::is_directory(ivpCore)) {
            args.push_back("-DIVP_CORE_DIR=" + ivpCore.string());
        }
    }

    return RunCommand("Configuring firmware", args, options.dryRun, toolchain.compilerDir);
}

bool Builder::Build(const BuilderOptions& options,
                    const ImageManifest& manifest,
                    const ToolchainInfo& toolchain) const {
    unsigned int concurrency = std::max(1u, std::thread::hardware_concurrency());

    std::vector<std::string> args;
    args.push_back("cmake");
    args.push_back("--build");
    args.push_back(options.buildDir.string());
    args.push_back("--target");
    args.push_back(manifest.buildTarget);
    args.push_back("-j");
    args.push_back(std::to_string(concurrency));

    return RunCommand("Building firmware", args, options.dryRun, toolchain.compilerDir);
}

bool Builder::Verify(const BuilderOptions& options,
                     const ImageManifest& manifest,
                     const ToolchainInfo& toolchain) const {
    const auto elf = options.buildDir / manifest.elfArtifact;
    const auto bin = options.buildDir / manifest.binArtifact;

    if (!std::filesystem::is_regular_file(elf)) {
        logger_.Error("Build did not produce expected ELF: " + elf.string());
        return false;
    }
    if (!std::filesystem::is_regular_file(bin)) {
        logger_.Error("Build did not produce expected BIN: " + bin.string());
        return false;
    }

    logger_.Info("ELF: " + elf.string());
    logger_.Info("BIN: " + bin.string());
    logger_.Info("ELF size: " + std::to_string(std::filesystem::file_size(elf)) + " bytes");
    logger_.Info("BIN size: " + std::to_string(std::filesystem::file_size(bin)) + " bytes");

    if (auto sizeTool = FindSizeTool(toolchain)) {
        std::vector<std::string> args;
        args.push_back(sizeTool->string());
        args.push_back(elf.string());
        RunCommand("Firmware size summary", args, options.dryRun, toolchain.compilerDir);
    } else {
        logger_.Debug("Size tool not available; skipping size summary.");
    }

    return true;
}

bool Builder::RunCommand(const std::string& description,
                         const std::vector<std::string>& args,
                         bool dryRun,
                         const std::filesystem::path& pathPrefix) const {
    std::string cmd = JoinArgs(args);
    if (!pathPrefix.empty()) {
        cmd = "export PATH=" + ShellQuote(pathPrefix.string()) + ":$PATH; " + cmd;
    }
    logger_.Info(description + ": " + cmd);

    if (dryRun) {
        logger_.Info("[dry-run] skipping execution");
        return true;
    }

    // Merge stderr into the pipe so compiler errors are captured too, and
    // buffer the output: on failure the full message is replayed at Error
    // level (it used to be logged at Debug, where default verbosity hid it).
    FILE* pipe = popen((cmd + " 2>&1").c_str(), "r");
    if (!pipe) {
        logger_.Error("Failed to start command: " + cmd);
        return false;
    }

    std::vector<std::string> output;
    std::array<char, 1024> buffer{};
    while (fgets(buffer.data(), static_cast<int>(buffer.size()), pipe) != nullptr) {
        size_t len = std::strlen(buffer.data());
        if (len > 0 && buffer[len - 1] == '\n') --len;
        output.emplace_back(buffer.data(), len);
    }

    const int status = pclose(pipe);
    if (status != 0) {
        logger_.Error("Command failed with exit code " + std::to_string(status) +
                      ": " + cmd);
        logger_.Error("---- full output ----");
        for (const auto& line : output) {
            logger_.Error(line);
        }
        logger_.Error("---------------------");
        return false;
    }

    for (const auto& line : output) {
        logger_.Debug(line);
    }
    return true;
}

std::optional<std::filesystem::path> Builder::FindRTECodeEmitter() const {
    auto self = SelfExecutablePath();
    if (!self) return std::nullopt;

    auto dir = self->parent_path();

    // Same directory as this executable.
    auto sameDir = dir / "RTECodeEmitter";
    if (std::filesystem::is_regular_file(sameDir)) return sameDir;

    // Sibling source directory layout: Source/RTEFirmwareBuilder and Source/RTECodeEmitter.
    auto siblingDir = dir.parent_path() / "RTECodeEmitter" / "RTECodeEmitter";
    if (std::filesystem::is_regular_file(siblingDir)) return siblingDir;

    // Finally, fall back to PATH.
    if (auto fromPath = FindExecutableInPath("RTECodeEmitter")) return fromPath;

    return std::nullopt;
}

std::optional<std::filesystem::path> Builder::FindSizeTool(
    const ToolchainInfo& toolchain) const {
    if (toolchain.type == ToolchainType::Gcc) {
        auto size = toolchain.compilerDir / "arm-none-eabi-size";
        if (std::filesystem::is_regular_file(size)) return size;
    }

    // Fall back to PATH.
    if (toolchain.type == ToolchainType::Gcc) {
        if (auto candidate = FindExecutableInPath("arm-none-eabi-size")) {
            return candidate;
        }
    }
    return std::nullopt;
}

}  // namespace RTEFirmwareBuilder

#include "config.hpp"
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <json.hpp>
#include <limits>
#include <stdexcept>
#include <vector>

namespace app {
namespace {

std::filesystem::path findDirectory(const std::vector<std::filesystem::path>& candidates,
                                    const std::string& child) {
    for (const auto& candidate : candidates) {
        if (std::filesystem::is_directory(candidate / child)) return candidate / child;
    }
    return {};
}

int environmentPort() {
    const char* value = std::getenv("PORT");
    if (value == nullptr || *value == '\0') return 0;
    char* end = nullptr;
    errno = 0;
    const auto parsed = std::strtol(value, &end, 10);
    if (errno != 0 || end == value || *end != '\0' ||
        parsed < 1 || parsed > std::numeric_limits<int>::max()) {
        throw std::runtime_error("PORT must be an integer from 1 to 65535.");
    }
    if (parsed > 65535) throw std::runtime_error("PORT must be an integer from 1 to 65535.");
    return static_cast<int>(parsed);
}

}

Config Config::load(const std::filesystem::path& executable, const std::filesystem::path& workingDirectory) {
    const auto executableDirectory = std::filesystem::absolute(executable).parent_path();
    const std::vector<std::filesystem::path> roots = {
        workingDirectory, executableDirectory, executableDirectory.parent_path()
    };
    Config result;
    result.webDirectory = findDirectory(roots, "web");
    result.dataDirectory = findDirectory(roots, "data");
    if (result.webDirectory.empty() || result.dataDirectory.empty()) {
        throw std::runtime_error("Could not locate /web and /data beside the executable or current directory.");
    }
    result.projectRoot = result.webDirectory.parent_path();
    result.logDirectory = result.projectRoot / "logs";

    const auto configFile = result.projectRoot / "config.json";
    if (std::filesystem::exists(configFile)) {
        std::ifstream input(configFile);
        if (!input) throw std::runtime_error("Unable to read config.json");
        nlohmann::json settings;
        input >> settings;
        result.port = settings.value("port", result.port);
        result.schoolName = settings.value("schoolName", result.schoolName);
        result.academicYear = settings.value("academicYear", result.academicYear);
        if (result.port < 1 || result.port > 65535) throw std::runtime_error("config.json port must be 1..65535");
    }
    const int environment = environmentPort();
    if (environment != 0) result.port = environment;
    return result;
}

}

#pragma once

#include <filesystem>
#include <string>

namespace app {

struct Config {
    int port = 8080;
    std::string schoolName = "Northstar Academy";
    std::string academicYear = "2026-2027";
    std::filesystem::path projectRoot;
    std::filesystem::path webDirectory;
    std::filesystem::path dataDirectory;
    std::filesystem::path logDirectory;

    static Config load(const std::filesystem::path& executable, const std::filesystem::path& workingDirectory);
};

}

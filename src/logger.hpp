#pragma once

#include <filesystem>
#include <mutex>
#include <string>

namespace app {

class Logger {
public:
    explicit Logger(std::filesystem::path logFile);
    void info(const std::string& message);
    void warning(const std::string& message);
    void error(const std::string& message);

private:
    void write(const std::string& level, const std::string& message);
    std::filesystem::path logFile_;
    std::mutex mutex_;
};

}

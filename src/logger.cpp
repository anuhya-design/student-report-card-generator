#include "logger.hpp"
#include <chrono>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <sstream>

namespace app {

Logger::Logger(std::filesystem::path logFile) : logFile_(std::move(logFile)) {
    std::filesystem::create_directories(logFile_.parent_path());
}

void Logger::info(const std::string& message) { write("INFO", message); }
void Logger::warning(const std::string& message) { write("WARN", message); }
void Logger::error(const std::string& message) { write("ERROR", message); }

void Logger::write(const std::string& level, const std::string& message) {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    std::tm localTime{};
#ifdef _WIN32
    localtime_s(&localTime, &time);
#else
    localtime_r(&time, &localTime);
#endif
    std::lock_guard<std::mutex> guard(mutex_);
    std::ofstream output(logFile_, std::ios::app);
    if (!output) return;
    output << std::put_time(&localTime, "%Y-%m-%d %H:%M:%S") << " [" << level << "] " << message << '\n';
}

}

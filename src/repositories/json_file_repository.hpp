#pragma once

#include "repository.hpp"
#include <filesystem>
#include <cstdio>
#include <functional>
#include <fstream>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <vector>
#include <json.hpp>
#ifdef _WIN32
#include <windows.h>
#endif

namespace app {

template <typename T>
class JsonFileRepository final : public Repository<T> {
public:
    using Decoder = std::function<T(const nlohmann::json&)>;
    using Encoder = std::function<nlohmann::json(const T&)>;

    JsonFileRepository(std::filesystem::path path, std::shared_ptr<std::recursive_mutex> mutex,
                       Decoder decoder, Encoder encoder)
        : path_(std::move(path)), mutex_(std::move(mutex)),
          decoder_(std::move(decoder)), encoder_(std::move(encoder)) {}

    std::vector<T> all() const override {
        std::lock_guard<std::recursive_mutex> guard(*mutex_);
        std::ifstream input(path_);
        if (!input) return {};
        nlohmann::json document;
        try {
            input >> document;
            if (!document.is_array()) throw std::runtime_error("Expected a JSON array in " + path_.string());
            std::vector<T> records;
            for (const auto& item : document) records.push_back(decoder_(item));
            return records;
        } catch (const std::exception& error) {
            throw std::runtime_error("Unable to load " + path_.string() + ": " + error.what());
        }
    }

    void saveAll(const std::vector<T>& records) override {
        nlohmann::json document = nlohmann::json::array();
        for (const auto& record : records) document.push_back(encoder_(record));
        std::lock_guard<std::recursive_mutex> guard(*mutex_);
        std::filesystem::create_directories(path_.parent_path());
        const auto temporary = path_.string() + ".tmp";
        std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
        if (!output) throw std::runtime_error("Unable to write " + temporary);
        output << document.dump(2);
        output.close();
        if (!output) throw std::runtime_error("Unable to finish writing " + temporary);
        for (int backup = 5; backup >= 2; --backup) {
            const auto from = path_.string() + ".bak." + std::to_string(backup - 1);
            const auto to = path_.string() + ".bak." + std::to_string(backup);
            if (std::filesystem::exists(from)) {
                std::error_code error;
                std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, error);
                if (!error) std::filesystem::remove(from, error);
                if (error) throw std::runtime_error("Unable to rotate repository backup: " + error.message());
            }
        }
        if (std::filesystem::exists(path_)) {
            std::error_code error;
            std::filesystem::copy_file(path_, path_.string() + ".bak.1",
                std::filesystem::copy_options::overwrite_existing, error);
            if (error) throw std::runtime_error("Unable to create repository backup: " + error.message());
        }
#ifdef _WIN32
        if (!MoveFileExW(std::filesystem::path(temporary).c_str(), path_.c_str(),
                         MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
            throw std::runtime_error("Unable to replace repository file: " + path_.string());
#else
        if (std::rename(temporary.c_str(), path_.c_str()) != 0)
            throw std::runtime_error("Unable to replace repository file: " + path_.string());
#endif
    }

private:
    std::filesystem::path path_;
    std::shared_ptr<std::recursive_mutex> mutex_;
    Decoder decoder_;
    Encoder encoder_;
};

}

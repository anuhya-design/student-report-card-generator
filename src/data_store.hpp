#pragma once

#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <json.hpp>

namespace app {

class Logger;
class Student;
class Teacher;
template <typename T> class Repository;

class DataStore {
public:
    DataStore(std::filesystem::path directory, Logger& logger);
    ~DataStore();
    nlohmann::json read(const std::string& collection) const;
    void write(const std::string& collection, const nlohmann::json& value);
    std::filesystem::path file(const std::string& collection) const;
    std::recursive_mutex& mutex() const noexcept { return *mutex_; }
    void seed();
    std::vector<Student> allStudents() const;
    std::vector<Teacher> allTeachers() const;
    void saveStudents(const std::vector<Student>& students);
    void saveTeachers(const std::vector<Teacher>& teachers);
    void addAudit(const std::string& actor, const std::string& action, const std::string& detail);

private:
    void createEmptyCollections();
    std::filesystem::path directory_;
    Logger& logger_;
    std::shared_ptr<std::recursive_mutex> mutex_;
    std::unique_ptr<Repository<Student>> students_;
    std::unique_ptr<Repository<Teacher>> teachers_;
};

}

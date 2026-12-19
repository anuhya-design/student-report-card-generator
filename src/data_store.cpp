#include "data_store.hpp"
#include "logger.hpp"
#include "models/grade.hpp"
#include "models/student.hpp"
#include "models/teacher.hpp"
#include "repositories/json_file_repository.hpp"
#include "security/sha256.hpp"
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iomanip>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#ifdef _WIN32
#include <windows.h>
#endif

namespace app {
namespace {
using json = nlohmann::json;

json studentJson(const Student& student) {
    return {{"studentId", student.id()}, {"name", student.name()}, {"rollNumber", student.rollNumber()},
            {"className", student.className()}, {"dateOfBirth", student.dateOfBirth()}};
}

Student studentFromJson(const json& value) {
    return Student(value.at("studentId").get<std::string>(), value.at("name").get<std::string>(),
                   value.at("rollNumber").get<std::string>(), value.at("className").get<std::string>(),
                   value.value("dateOfBirth", ""));
}

json teacherJson(const Teacher& teacher) {
    return {{"teacherId", teacher.id()}, {"name", teacher.name()}, {"subject", teacher.subject()},
            {"role", teacher.teacherRole()}, {"className", teacher.className()}};
}

Teacher teacherFromJson(const json& value) {
    return Teacher(value.at("teacherId").get<std::string>(), value.at("name").get<std::string>(),
                   value.value("subject", ""), value.at("role").get<std::string>(),
                   value.value("className", ""));
}

std::string timestamp() {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    std::tm localTime{};
#ifdef _WIN32
    localtime_s(&localTime, &time);
#else
    localtime_r(&time, &localTime);
#endif
    std::ostringstream stream;
    stream << std::put_time(&localTime, "%Y-%m-%dT%H:%M:%S");
    return stream.str();
}

std::string randomSalt() {
    std::random_device source;
    std::uniform_int_distribution<unsigned int> distribution(0, 255);
    std::ostringstream stream;
    stream << std::hex << std::setfill('0');
    for (int i = 0; i < 32; ++i) stream << std::setw(2) << distribution(source);
    return stream.str();
}

void atomicReplace(const std::filesystem::path& temporary, const std::filesystem::path& destination) {
#ifdef _WIN32
    if (!MoveFileExW(temporary.c_str(), destination.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        throw std::runtime_error("Unable to replace " + destination.string());
    }
#else
    if (std::rename(temporary.c_str(), destination.c_str()) != 0) {
        throw std::runtime_error("Unable to replace " + destination.string());
    }
#endif
}

}

DataStore::DataStore(std::filesystem::path directory, Logger& logger)
    : directory_(std::move(directory)), logger_(logger), mutex_(std::make_shared<std::recursive_mutex>()) {
    std::filesystem::create_directories(directory_);
    createEmptyCollections();
    students_ = std::make_unique<JsonFileRepository<Student>>(
        file("students"), mutex_, studentFromJson, studentJson);
    teachers_ = std::make_unique<JsonFileRepository<Teacher>>(
        file("teachers"), mutex_, teacherFromJson, teacherJson);
}

DataStore::~DataStore() = default;

std::filesystem::path DataStore::file(const std::string& collection) const {
    static const std::set<std::string> valid = {"students", "subjects", "teachers", "marks", "reports",
        "grades", "users", "audit", "classes", "exams", "attendance"};
    if (valid.find(collection) == valid.end()) throw std::invalid_argument("Unknown data collection");
    return directory_ / (collection + ".json");
}

void DataStore::createEmptyCollections() {
    const std::vector<std::string> names = {"students", "subjects", "teachers", "marks", "reports",
        "grades", "users", "audit", "classes", "exams", "attendance"};
    for (const auto& name : names) {
        const auto path = file(name);
        if (!std::filesystem::exists(path)) {
            std::ofstream output(path);
            if (!output) throw std::runtime_error("Unable to create data file: " + path.string());
            output << "[]";
        }
    }
}

nlohmann::json DataStore::read(const std::string& collection) const {
    std::lock_guard<std::recursive_mutex> guard(*mutex_);
    const auto path = file(collection);
    std::ifstream input(path);
    if (!input) throw std::runtime_error("Unable to open data file: " + path.string());
    try {
        nlohmann::json value;
        input >> value;
        if (!value.is_array()) throw std::runtime_error("Expected a JSON array");
        return value;
    } catch (const std::exception& error) {
        const auto message = "Corrupt data file " + path.string() + ": " + error.what();
        logger_.error(message);
        throw std::runtime_error(message);
    }
}

void DataStore::write(const std::string& collection, const nlohmann::json& value) {
    if (!value.is_array()) throw std::invalid_argument("Stored collections must be JSON arrays");
    std::lock_guard<std::recursive_mutex> guard(*mutex_);
    const auto path = file(collection);
    const auto temporary = std::filesystem::path(path.string() + ".tmp");
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (!output) throw std::runtime_error("Unable to write data file: " + temporary.string());
    output << value.dump(2);
    output.close();
    if (!output) throw std::runtime_error("Unable to finish writing data file: " + temporary.string());

    for (int backup = 5; backup >= 2; --backup) {
        const auto from = path.string() + ".bak." + std::to_string(backup - 1);
        const auto to = path.string() + ".bak." + std::to_string(backup);
        if (std::filesystem::exists(from)) {
            std::error_code error;
            std::filesystem::copy_file(from, to, std::filesystem::copy_options::overwrite_existing, error);
            if (!error) std::filesystem::remove(from, error);
            if (error) logger_.warning("Could not rotate backup " + from + ": " + error.message());
        }
    }
    if (std::filesystem::exists(path)) {
        std::error_code error;
        std::filesystem::copy_file(path, path.string() + ".bak.1",
                                   std::filesystem::copy_options::overwrite_existing, error);
        if (error) logger_.warning("Could not create rolling backup: " + error.message());
    }
    atomicReplace(temporary, path);
}

std::vector<Student> DataStore::allStudents() const { return students_->all(); }
std::vector<Teacher> DataStore::allTeachers() const { return teachers_->all(); }

void DataStore::saveStudents(const std::vector<Student>& students) {
    students_->saveAll(students);
}

void DataStore::saveTeachers(const std::vector<Teacher>& teachers) {
    teachers_->saveAll(teachers);
}

void DataStore::addAudit(const std::string& actor, const std::string& action, const std::string& detail) {
    auto events = read("audit");
    events.push_back({{"id", "AUD-" + std::to_string(events.size() + 1)}, {"actor", actor},
                      {"action", action}, {"detail", detail}, {"timestamp", timestamp()}});
    write("audit", events);
}

void DataStore::seed() {
    std::lock_guard<std::recursive_mutex> guard(*mutex_);
    const auto students = read("students");
    if (!students.empty()) return;

    const std::vector<std::string> classes = {"Grade 10-A", "Grade 10-B"};
    auto classRows = json::array();
    for (const auto& className : classes) classRows.push_back({{"className", className}});
    write("classes", classRows);

    auto subjectRows = json::array();
    const std::vector<std::pair<std::string, std::string>> subjectList = {
        {"SUB-MATH", "Mathematics"}, {"SUB-ENG", "English"}, {"SUB-SCI", "Science"},
        {"SUB-HIST", "History"}, {"SUB-CS", "Computer Science"}, {"SUB-GEO", "Geography"}};
    for (const auto& subject : subjectList) {
        subjectRows.push_back({{"subjectId", subject.first}, {"subjectName", subject.second},
                               {"maxMarks", 100}, {"passingMarks", 40}});
    }
    write("subjects", subjectRows);

    auto teacherRows = json::array();
    auto userRows = json::array();
    const std::vector<std::string> teacherNames = {"Avery Morgan", "Jordan Lee", "Taylor Kim", "Riley Patel",
        "Morgan Chen", "Casey Brooks", "Jamie Singh", "Alex Rivera"};
    const std::vector<std::string> teacherSubjects = {"", "", "Mathematics", "English", "Science",
        "History", "Computer Science", "Geography"};
    for (std::size_t i = 0; i < teacherNames.size(); ++i) {
        const std::string id = "TCH-" + std::to_string(1001 + i);
        const bool classTeacher = i < 2;
        const std::string role = classTeacher ? "Class Teacher" : "Subject Teacher";
        const std::string className = i == 0 ? classes[0] : (i == 1 ? classes[1] : "");
        teacherRows.push_back({{"teacherId", id}, {"name", teacherNames[i]},
                               {"subject", teacherSubjects[i]}, {"role", role}, {"className", className}});
        const std::string password = classTeacher ? (i == 0 ? "class123" : "class456") :
            "subject" + std::to_string(i - 1) + "123";
        const std::string salt = randomSalt();
        userRows.push_back({{"id", id}, {"name", teacherNames[i]}, {"role", role}, {"className", className},
                            {"subject", teacherSubjects[i]}, {"salt", salt},
                            {"passwordHash", sha256(salt + password)}, {"failedAttempts", 0},
                            {"lockedUntil", 0}});
    }
    write("teachers", teacherRows);

    auto studentRows = json::array();
    for (int i = 0; i < 30; ++i) {
        const std::string id = "STU-" + std::to_string(2001 + i);
        const std::string className = classes[static_cast<std::size_t>(i / 15)];
        const std::string name = "Student " + std::string((i + 1 < 10) ? "0" : "") + std::to_string(i + 1);
        const std::string roll = std::to_string((i % 15) + 1);
        studentRows.push_back({{"studentId", id}, {"name", name}, {"rollNumber", roll},
                               {"className", className}, {"dateOfBirth", "2010-03-15"}});
        const std::string password = "student" + std::to_string(i + 1) + "123";
        const std::string salt = randomSalt();
        userRows.push_back({{"id", id}, {"name", name}, {"role", "Student"}, {"className", className},
                            {"salt", salt}, {"passwordHash", sha256(salt + password)},
                            {"failedAttempts", 0}, {"lockedUntil", 0}});
    }
    write("students", studentRows);
    const auto defaults = app::Grade::defaults();
    auto gradeRows = json::array();
    for (const auto& grade : defaults) {
        gradeRows.push_back({{"gradeValue", grade.value()}, {"minPercentage", grade.minimum()},
                             {"maxPercentage", grade.maximum()}});
    }
    write("grades", gradeRows);
    write("exams", json::array({
        {{"examId", "EX-UNIT"}, {"examName", "Unit Test"}, {"weightage", 20}},
        {{"examId", "EX-MID"}, {"examName", "Mid Term"}, {"weightage", 30}},
        {{"examId", "EX-FINAL"}, {"examName", "Final"}, {"weightage", 50}}
    }));

    auto marksRows = json::array();
    auto attendanceRows = json::array();
    for (int student = 0; student < 30; ++student) {
        const std::string studentId = "STU-" + std::to_string(2001 + student);
        for (int exam = 0; exam < 3; ++exam) {
            const std::string examId = exam == 0 ? "EX-UNIT" : (exam == 1 ? "EX-MID" : "EX-FINAL");
            for (std::size_t subject = 0; subject < subjectList.size(); ++subject) {
                int score = 55 + ((student * 7 + static_cast<int>(subject) * 9 + exam * 5) % 46);
                if (student == 0) score = 90 + ((static_cast<int>(subject) * 2 + exam) % 11);
                if (student == 28 && subject == 0) score = 28;
                if (student == 29) score = 25 + ((static_cast<int>(subject) * 3 + exam) % 12);
                marksRows.push_back({{"studentId", studentId}, {"subjectId", subjectList[subject].first},
                                     {"examId", examId}, {"marksObtained", score}});
            }
            attendanceRows.push_back({{"studentId", studentId}, {"examId", examId},
                                      {"attendancePercentage", 82 + ((student * 3 + exam) % 19)}});
        }
    }
    write("marks", marksRows);
    write("attendance", attendanceRows);

    const std::string adminSalt = randomSalt();
    userRows.push_back({{"id", "ADM-001"}, {"name", "School Administrator"}, {"role", "Admin"},
                        {"salt", adminSalt}, {"passwordHash", sha256(adminSalt + "admin123")},
                        {"failedAttempts", 0}, {"lockedUntil", 0}});
    write("users", userRows);
    write("reports", json::array());
    write("audit", json::array());
    logger_.info("Created demo dataset with 30 students, 6 subjects, 8 teachers and 3 exams.");
}

}

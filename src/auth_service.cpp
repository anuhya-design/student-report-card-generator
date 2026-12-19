#include "auth_service.hpp"
#include "models/student.hpp"
#include "models/teacher.hpp"
#include "security/sha256.hpp"
#include <algorithm>
#include <chrono>
#include <iomanip>
#include <random>
#include <sstream>

namespace app {
namespace {

std::string randomToken() {
    std::random_device source;
    std::uniform_int_distribution<unsigned int> distribution(0, 255);
    std::ostringstream stream;
    stream << std::hex << std::setfill('0');
    for (int i = 0; i < 32; ++i) stream << std::setw(2) << distribution(source);
    return stream.str();
}

bool constantTimeEqual(const std::string& left, const std::string& right) {
    std::size_t difference = left.size() ^ right.size();
    const auto length = std::max(left.size(), right.size());
    for (std::size_t i = 0; i < length; ++i) {
        const unsigned char a = i < left.size() ? static_cast<unsigned char>(left[i]) : 0;
        const unsigned char b = i < right.size() ? static_cast<unsigned char>(right[i]) : 0;
        difference |= static_cast<std::size_t>(a ^ b);
    }
    return difference == 0;
}

}

AuthService::AuthService(DataStore& store) : store_(store) {}

AuthSession AuthService::login(const std::string& id, const std::string& password) {
    if (id.empty() || password.empty() || id.size() > 80 || password.size() > 256) {
        throw ApiError(400, "Enter a valid ID and password.");
    }
    std::lock_guard<std::recursive_mutex> dataGuard(store_.mutex());
    auto users = store_.read("users");
    auto iterator = std::find_if(users.begin(), users.end(), [&id](const auto& user) {
        return user.value("id", "") == id;
    });
    if (iterator == users.end()) throw ApiError(401, "The ID or password is incorrect.");

    const auto now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    const auto lockedUntil = iterator->value("lockedUntil", static_cast<std::int64_t>(0));
    if (lockedUntil > now) throw ApiError(423, "This account is temporarily locked. Try again in one minute.");
    const auto expected = iterator->value("passwordHash", "");
    const auto actual = sha256(iterator->value("salt", "") + password);
    if (!constantTimeEqual(expected, actual)) {
        int failures = iterator->value("failedAttempts", 0) + 1;
        (*iterator)["failedAttempts"] = failures;
        if (failures >= 5) {
            (*iterator)["failedAttempts"] = 0;
            (*iterator)["lockedUntil"] = now + 60;
            store_.write("users", users);
            throw ApiError(423, "Five failed attempts. This account is locked for one minute.");
        }
        store_.write("users", users);
        throw ApiError(401, "The ID or password is incorrect.");
    }
    (*iterator)["failedAttempts"] = 0;
    (*iterator)["lockedUntil"] = 0;
    store_.write("users", users);

    AuthSession session;
    session.token = randomToken();
    session.id = iterator->at("id").get<std::string>();
    session.name = iterator->at("name").get<std::string>();
    session.role = iterator->at("role").get<std::string>();
    session.className = iterator->value("className", "");
    session.subject = iterator->value("subject", "");
    session.expiresAt = std::chrono::system_clock::now() + std::chrono::hours(8);
    {
        std::lock_guard<std::mutex> guard(mutex_);
        sessions_[session.token] = session;
    }
    store_.addAudit(session.id, "login", "Signed in");
    return session;
}

AuthSession AuthService::authenticate(const std::string& token) {
    if (token.empty()) throw ApiError(401, "Sign in to continue.");
    std::lock_guard<std::mutex> guard(mutex_);
    const auto iterator = sessions_.find(token);
    if (iterator == sessions_.end()) throw ApiError(401, "Session is invalid or has expired.");
    if (iterator->second.expiresAt <= std::chrono::system_clock::now()) {
        sessions_.erase(iterator);
        throw ApiError(401, "Session is invalid or has expired.");
    }
    return iterator->second;
}

void AuthService::logout(const std::string& token) {
    std::lock_guard<std::mutex> guard(mutex_);
    sessions_.erase(token);
}

void AuthService::revokeUser(const std::string& id) {
    std::lock_guard<std::mutex> guard(mutex_);
    for (auto iterator = sessions_.begin(); iterator != sessions_.end();) {
        if (iterator->second.id == id) iterator = sessions_.erase(iterator);
        else ++iterator;
    }
}

std::unique_ptr<Person> AuthService::profile(const AuthSession& session) const {
    if (session.role == "Student") {
        const auto students = store_.allStudents();
        const auto iterator = std::find_if(students.begin(), students.end(), [&session](const Student& student) {
            return student.id() == session.id;
        });
        if (iterator == students.end()) throw ApiError(404, "Student profile was not found.");
        return std::make_unique<Student>(*iterator);
    }
    const auto teachers = store_.allTeachers();
    const auto iterator = std::find_if(teachers.begin(), teachers.end(), [&session](const Teacher& teacher) {
        return teacher.id() == session.id;
    });
    if (iterator != teachers.end()) return std::make_unique<Teacher>(*iterator);
    if (session.role == "Admin") {
        return std::make_unique<Teacher>(session.id, session.name, "", "Admin");
    }
    throw ApiError(404, "User profile was not found.");
}

bool AuthService::canManageClass(const AuthSession& session, const std::string& className) const {
    return session.role == "Admin" || (session.role == "Class Teacher" && session.className == className);
}

bool AuthService::canManageSubject(const AuthSession& session, const std::string& subject) const {
    return session.role == "Admin" ||
        (session.role == "Subject Teacher" && session.subject == subject);
}

}

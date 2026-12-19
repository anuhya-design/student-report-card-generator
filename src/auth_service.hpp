#pragma once

#include "data_store.hpp"
#include "models/person.hpp"
#include <chrono>
#include <map>
#include <mutex>
#include <stdexcept>

namespace app {

struct ApiError : std::runtime_error {
    ApiError(int statusCode, const std::string& message) : std::runtime_error(message), status(statusCode) {}
    int status;
};

struct AuthSession {
    std::string token;
    std::string id;
    std::string name;
    std::string role;
    std::string className;
    std::string subject;
    std::chrono::system_clock::time_point expiresAt;
};

class AuthService {
public:
    explicit AuthService(DataStore& store);
    AuthSession login(const std::string& id, const std::string& password);
    AuthSession authenticate(const std::string& token);
    void logout(const std::string& token);
    void revokeUser(const std::string& id);
    std::unique_ptr<Person> profile(const AuthSession& session) const;
    bool canManageClass(const AuthSession& session, const std::string& className) const;
    bool canManageSubject(const AuthSession& session, const std::string& subject) const;

private:
    DataStore& store_;
    std::mutex mutex_;
    std::map<std::string, AuthSession> sessions_;
};

}

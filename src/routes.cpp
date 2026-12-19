#include "routes.hpp"
#include "security/sha256.hpp"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <map>
#include <random>
#include <set>
#include <sstream>
#ifdef _WIN32
#include <windows.h>
#else
#include <cstdio>
#endif

namespace app {
namespace {
using json = nlohmann::json;

json bodyJson(const httplib::Request& request) {
    if (request.body.size() > 2 * 1024 * 1024) throw ApiError(413, "Request body is too large.");
    try {
        const auto value = json::parse(request.body);
        if (!value.is_object()) throw ApiError(400, "A JSON object is required.");
        return value;
    } catch (const json::parse_error&) {
        throw ApiError(400, "Request body must contain valid JSON.");
    }
}

std::string clean(const json& value, const std::string& field, std::size_t maximum = 120) {
    if (!value.is_string()) throw ApiError(400, field + " must be text.");
    std::string result = value.get<std::string>();
    result.erase(std::remove_if(result.begin(), result.end(), [](unsigned char ch) {
        return ch < 32 && ch != '\t';
    }), result.end());
    const auto first = result.find_first_not_of(" \t\r\n");
    const auto last = result.find_last_not_of(" \t\r\n");
    if (first == std::string::npos) throw ApiError(400, field + " is required.");
    result = result.substr(first, last - first + 1);
    if (result.size() > maximum) throw ApiError(400, field + " is too long.");
    return result;
}

double number(const json& value, const std::string& field) {
    if (!value.is_number()) throw ApiError(400, field + " must be a number.");
    const double result = value.get<double>();
    if (!std::isfinite(result)) throw ApiError(400, field + " must be finite.");
    return result;
}

std::string passwordValue(const json& value) {
    if (!value.is_string()) throw ApiError(400, "Password must be text.");
    const auto password = value.get<std::string>();
    if (password.empty() || password.size() > 256) throw ApiError(400, "Password must contain 1 to 256 characters.");
    if (std::any_of(password.begin(), password.end(), [](unsigned char ch) { return ch < 32; }))
        throw ApiError(400, "Password contains an invalid control character.");
    return password;
}

void sendJson(httplib::Response& response, const json& value, int status = 200) {
    response.status = status;
    response.set_content(value.dump(), "application/json; charset=utf-8");
}

std::string csvEscape(const std::string& value) {
    std::string escaped = "\"";
    for (const char character : value) {
        if (character == '"') escaped += "\"\"";
        else escaped += character;
    }
    escaped += '"';
    return escaped;
}

std::vector<std::vector<std::string>> parseCsv(const std::string& input) {
    std::vector<std::vector<std::string>> rows;
    std::vector<std::string> row;
    std::string field;
    bool quoted = false;
    for (std::size_t i = 0; i < input.size(); ++i) {
        const char ch = input[i];
        if (quoted) {
            if (ch == '"' && i + 1 < input.size() && input[i + 1] == '"') {
                field += '"';
                ++i;
            } else if (ch == '"') {
                quoted = false;
            } else {
                field += ch;
            }
        } else if (ch == '"') {
            quoted = true;
        } else if (ch == ',') {
            row.push_back(field);
            field.clear();
        } else if (ch == '\n') {
            row.push_back(field);
            field.clear();
            if (!row.empty() && !(row.size() == 1 && row[0].empty())) rows.push_back(row);
            row.clear();
        } else if (ch != '\r') {
            field += ch;
        }
    }
    if (quoted) throw ApiError(400, "CSV contains an unclosed quoted field.");
    if (!field.empty() || !row.empty()) {
        row.push_back(field);
        rows.push_back(row);
    }
    return rows;
}

std::string csvCell(const std::vector<std::string>& row, std::size_t index) {
    return index < row.size() ? row[index] : "";
}

std::string newSalt(const std::string& id) {
    std::random_device source;
    std::uniform_int_distribution<unsigned int> distribution(0, 255);
    std::ostringstream salt;
    salt << id << '-';
    for (int i = 0; i < 32; ++i) salt << std::hex << distribution(source);
    return salt.str();
}

}

Routes::Routes(Config& config, DataStore& store, AuthService& auth,
               ReportService& reports, Logger& logger)
    : config_(config), store_(store), auth_(auth), reports_(reports), logger_(logger) {}

AuthSession Routes::session(const httplib::Request& request) const {
    const auto header = request.get_header_value("Authorization");
    constexpr char prefix[] = "Bearer ";
    if (header.compare(0, sizeof(prefix) - 1, prefix) != 0) throw ApiError(401, "Sign in to continue.");
    return auth_.authenticate(header.substr(sizeof(prefix) - 1));
}

void Routes::requireRole(const AuthSession& current, const std::vector<std::string>& roles) const {
    if (std::find(roles.begin(), roles.end(), current.role) == roles.end()) {
        throw ApiError(403, "Your role does not have permission to perform this action.");
    }
}

void Routes::registerHandlers(httplib::Server& server) {
    server.set_default_headers({
        {"Access-Control-Allow-Origin", "*"},
        {"Access-Control-Allow-Headers", "Content-Type, Authorization"},
        {"Access-Control-Allow-Methods", "GET, POST, PUT, DELETE, OPTIONS"},
        {"X-Content-Type-Options", "nosniff"},
        {"X-Frame-Options", "DENY"},
        {"Referrer-Policy", "same-origin"}
    });
    server.Options(R"(/api/.*)", [](const httplib::Request&, httplib::Response& response) {
        response.status = 204;
    });

    server.Post("/api/login", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto body = bodyJson(request);
            auto loggedIn = auth_.login(clean(body.at("id"), "ID", 80),
                                        passwordValue(body.at("password")));
            sendJson(response, {{"token", loggedIn.token}, {"role", loggedIn.role},
                {"expiresIn", 28800}, {"user", {{"id", loggedIn.id}, {"name", loggedIn.name},
                {"role", loggedIn.role}, {"className", loggedIn.className}, {"subject", loggedIn.subject}}}});
        });
    });
    server.Post("/api/logout", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request);
            auth_.logout(current.token);
            store_.addAudit(current.id, "logout", "Signed out");
            sendJson(response, {{"ok", true}});
        });
    });
    server.Get("/api/me", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request);
            const auto person = auth_.profile(current);
            sendJson(response, {{"id", person->id()}, {"name", person->name()},
                                {"role", person->getRole()}, {"description", person->describe()},
                                {"className", current.className}, {"subject", current.subject}});
        });
    });

    server.Get("/api/students", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request);
            requireRole(current, {"Admin", "Class Teacher", "Subject Teacher"});
            auto rows = store_.read("students");
            if (current.role == "Class Teacher") {
                for (auto it = rows.begin(); it != rows.end();) {
                    if (it->value("className", "") != current.className) it = rows.erase(it);
                    else ++it;
                }
            }
            if (request.has_param("q")) {
                std::string query = request.get_param_value("q");
                std::transform(query.begin(), query.end(), query.begin(), [](unsigned char c) { return std::tolower(c); });
                for (auto it = rows.begin(); it != rows.end();) {
                    std::string searchable = it->value("name", "") + " " + it->value("studentId", "") +
                        " " + it->value("rollNumber", "") + " " + it->value("className", "");
                    std::transform(searchable.begin(), searchable.end(), searchable.begin(),
                                   [](unsigned char c) { return std::tolower(c); });
                    if (searchable.find(query) == std::string::npos) it = rows.erase(it);
                    else ++it;
                }
            }
            sendJson(response, rows);
        });
    });
    server.Post("/api/students", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request);
            requireRole(current, {"Admin", "Class Teacher"});
            const auto body = bodyJson(request);
            json student = {{"studentId", clean(body.at("studentId"), "Student ID")},
                {"name", clean(body.at("name"), "Name")}, {"rollNumber", clean(body.at("rollNumber"), "Roll number")},
                {"className", clean(body.at("className"), "Class")},
                {"dateOfBirth", clean(body.at("dateOfBirth"), "Date of birth", 32)}};
            if (!auth_.canManageClass(current, student.at("className"))) throw ApiError(403, "You cannot manage this class.");
            auto students = store_.read("students");
            if (std::any_of(students.begin(), students.end(), [&](const json& row) {
                return row.value("studentId", "") == student.at("studentId").get<std::string>() ||
                    (row.value("className", "") == student.at("className").get<std::string>() &&
                     row.value("rollNumber", "") == student.at("rollNumber").get<std::string>());
            })) throw ApiError(409, "Student ID and roll number must be unique.");
            const auto existingUsers = store_.read("users");
            if (std::any_of(existingUsers.begin(), existingUsers.end(), [&](const json& row) {
                return row.value("id", "") == student.at("studentId").get<std::string>();
            })) throw ApiError(409, "That ID already belongs to another account.");
            students.push_back(student);
            store_.write("students", students);
            auto users = store_.read("users");
            const std::string salt = newSalt(student.at("studentId").get<std::string>());
            users.push_back({{"id", student.at("studentId")}, {"name", student.at("name")}, {"role", "Student"},
                {"className", student.at("className")}, {"salt", salt},
                {"passwordHash", sha256(salt + "welcome123")}, {"failedAttempts", 0}, {"lockedUntil", 0}});
            store_.write("users", users);
            store_.addAudit(current.id, "create_student", student.at("studentId").get<std::string>());
            sendJson(response, student, 201);
        });
    });
    server.Put(R"(/api/students/([^/]+))", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request);
            requireRole(current, {"Admin", "Class Teacher"});
            const auto id = request.matches[1].str();
            const auto body = bodyJson(request);
            auto students = store_.read("students");
            auto row = std::find_if(students.begin(), students.end(), [&id](const json& student) {
                return student.value("studentId", "") == id;
            });
            if (row == students.end()) throw ApiError(404, "Student was not found.");
            if (!auth_.canManageClass(current, row->value("className", ""))) throw ApiError(403, "You cannot manage this class.");
            json updated = {{"studentId", id}, {"name", clean(body.at("name"), "Name")},
                {"rollNumber", clean(body.at("rollNumber"), "Roll number")},
                {"className", clean(body.at("className"), "Class")},
                {"dateOfBirth", clean(body.value("dateOfBirth", row->value("dateOfBirth", "")), "Date of birth", 32)}};
            if (!auth_.canManageClass(current, updated.at("className"))) throw ApiError(403, "You cannot move this student to that class.");
            *row = updated;
            store_.write("students", students);
            auto users = store_.read("users");
            for (auto& user : users) if (user.value("id", "") == id) {
                user["name"] = updated.at("name");
                user["className"] = updated.at("className");
            }
            store_.write("users", users);
            auth_.revokeUser(id);
            store_.addAudit(current.id, "update_student", id);
            sendJson(response, updated);
        });
    });
    server.Delete(R"(/api/students/([^/]+))", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request);
            requireRole(current, {"Admin", "Class Teacher"});
            const auto id = request.matches[1].str();
            auto students = store_.read("students");
            const auto priorSize = students.size();
            for (const auto& student : students) if (student.value("studentId", "") == id &&
                !auth_.canManageClass(current, student.value("className", ""))) throw ApiError(403, "You cannot manage this class.");
            students.erase(std::remove_if(students.begin(), students.end(), [&id](const json& row) {
                return row.value("studentId", "") == id;
            }), students.end());
            if (students.size() == priorSize) throw ApiError(404, "Student was not found.");
            store_.write("students", students);
            for (const auto& collection : {"users", "marks", "reports", "attendance"}) {
                auto rows = store_.read(collection);
                rows.erase(std::remove_if(rows.begin(), rows.end(), [&id](const json& row) {
                    return row.value("studentId", "") == id || row.value("id", "") == id;
                }), rows.end());
                store_.write(collection, rows);
            }
                auth_.revokeUser(id);
            store_.addAudit(current.id, "delete_student", id);
            sendJson(response, {{"ok", true}});
        });
    });

    server.Get("/api/subjects", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] { const auto current = session(request);
            requireRole(current, {"Admin", "Class Teacher", "Subject Teacher"});
            sendJson(response, store_.read("subjects")); });
    });
    server.Post("/api/subjects", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin"});
            const auto body = bodyJson(request);
            const auto id = clean(body.at("subjectId"), "Subject ID");
            const auto name = clean(body.at("subjectName"), "Subject name");
            const auto maximum = number(body.at("maxMarks"), "Maximum marks");
            const auto passing = number(body.at("passingMarks"), "Passing marks");
            if (maximum <= 0 || passing < 0 || passing > maximum) throw ApiError(400, "Passing marks must be between zero and maximum marks.");
            auto rows = store_.read("subjects");
            if (std::any_of(rows.begin(), rows.end(), [&id](const json& row) { return row.value("subjectId", "") == id; }))
                throw ApiError(409, "Subject ID already exists.");
            json created = {{"subjectId", id}, {"subjectName", name}, {"maxMarks", maximum}, {"passingMarks", passing}};
            rows.push_back(created); store_.write("subjects", rows); store_.addAudit(current.id, "create_subject", id);
            sendJson(response, created, 201);
        });
    });
    server.Put(R"(/api/subjects/([^/]+))", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin"});
            const auto id = request.matches[1].str(); const auto body = bodyJson(request);
            auto rows = store_.read("subjects");
            auto row = std::find_if(rows.begin(), rows.end(), [&id](const json& item) { return item.value("subjectId", "") == id; });
            if (row == rows.end()) throw ApiError(404, "Subject was not found.");
            const auto maximum = number(body.at("maxMarks"), "Maximum marks");
            const auto passing = number(body.at("passingMarks"), "Passing marks");
            if (maximum <= 0 || passing < 0 || passing > maximum) throw ApiError(400, "Passing marks must be between zero and maximum marks.");
            const auto name = clean(body.at("subjectName"), "Subject name");
            const auto marks = store_.read("marks");
            if (std::any_of(marks.begin(), marks.end(), [&id, maximum](const json& mark) {
                return mark.value("subjectId", "") == id &&
                    mark.value("marksObtained", 0.0) > maximum;
            })) throw ApiError(409, "Maximum marks cannot be lower than marks already recorded.");
            const auto oldName = row->value("subjectName", "");
            *row = {{"subjectId", id}, {"subjectName", name},
                    {"maxMarks", maximum}, {"passingMarks", passing}};
            store_.write("subjects", rows);
            if (oldName != name) {
                auto teachers = store_.read("teachers");
                auto users = store_.read("users");
                for (auto& teacher : teachers) if (teacher.value("subject", "") == oldName) teacher["subject"] = name;
                for (auto& user : users) if (user.value("subject", "") == oldName) user["subject"] = name;
                store_.write("teachers", teachers);
                store_.write("users", users);
            }
            store_.addAudit(current.id, "update_subject", id); sendJson(response, *row);
        });
    });
    server.Delete(R"(/api/subjects/([^/]+))", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin"});
            const auto id = request.matches[1].str();
            auto subjects = store_.read("subjects");
            const auto existing = std::find_if(subjects.begin(), subjects.end(), [&id](const json& row) {
                return row.value("subjectId", "") == id;
            });
            if (existing == subjects.end()) throw ApiError(404, "Subject was not found.");
            const auto name = existing->value("subjectName", "");
            const auto marks = store_.read("marks");
            const auto reports = store_.read("reports");
            const auto teachers = store_.read("teachers");
            if (std::any_of(marks.begin(), marks.end(), [&id](const json& mark) { return mark.value("subjectId", "") == id; }) ||
                std::any_of(reports.begin(), reports.end(), [&id](const json& report) {
                    for (const auto& subject : report.value("subjects", json::array()))
                        if (subject.value("subjectId", "") == id) return true;
                    return false;
                }) || std::any_of(teachers.begin(), teachers.end(), [&name](const json& teacher) {
                    return teacher.value("subject", "") == name;
                })) throw ApiError(409, "This subject is in use; remove its marks and teacher assignment first.");
            subjects.erase(existing);
            store_.write("subjects", subjects);
            store_.addAudit(current.id, "delete_subject", id);
            sendJson(response, {{"ok", true}});
        });
    });

    server.Get("/api/teachers", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] { const auto current = session(request);
            requireRole(current, {"Admin"});
            sendJson(response, store_.read("teachers")); });
    });
    server.Post("/api/teachers", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin"});
            const auto body = bodyJson(request);
            json teacher = {{"teacherId", clean(body.at("teacherId"), "Teacher ID")},
                {"name", clean(body.at("name"), "Name")}, {"subject", body.value("subject", "")},
                {"role", clean(body.at("role"), "Role")}, {"className", body.value("className", "")}};
            const auto role = teacher.at("role").get<std::string>();
            if (role != "Class Teacher" && role != "Subject Teacher") throw ApiError(400, "Choose Class Teacher or Subject Teacher.");
            if (role == "Class Teacher" && clean(teacher.at("className"), "Assigned class").empty())
                throw ApiError(400, "Class teachers must have an assigned class.");
            if (role == "Subject Teacher" && clean(teacher.at("subject"), "Assigned subject").empty())
                throw ApiError(400, "Subject teachers must have an assigned subject.");
            auto teachers = store_.read("teachers");
            const auto id = teacher.at("teacherId").get<std::string>();
            if (std::any_of(teachers.begin(), teachers.end(), [&id](const json& row) { return row.value("teacherId", "") == id; }))
                throw ApiError(409, "Teacher ID already exists.");
            const auto existingUsers = store_.read("users");
            if (std::any_of(existingUsers.begin(), existingUsers.end(), [&id](const json& row) { return row.value("id", "") == id; }))
                throw ApiError(409, "That ID already belongs to another account.");
            teachers.push_back(teacher); store_.write("teachers", teachers);
            const auto salt = newSalt(id);
            auto users = store_.read("users");
            users.push_back({{"id", id}, {"name", teacher.at("name")}, {"role", role},
                {"subject", teacher.at("subject")}, {"className", teacher.at("className")},
                {"salt", salt}, {"passwordHash", sha256(salt + "welcome123")},
                {"failedAttempts", 0}, {"lockedUntil", 0}});
            store_.write("users", users); store_.addAudit(current.id, "create_teacher", id);
            sendJson(response, teacher, 201);
        });
    });
    server.Put(R"(/api/teachers/([^/]+))", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin"});
            const auto id = request.matches[1].str();
            const auto body = bodyJson(request);
            auto teachers = store_.read("teachers");
            auto teacher = std::find_if(teachers.begin(), teachers.end(), [&id](const json& row) {
                return row.value("teacherId", "") == id;
            });
            if (teacher == teachers.end()) throw ApiError(404, "Teacher was not found.");
            const auto role = clean(body.at("role"), "Role");
            const auto subject = body.value("subject", "");
            const auto className = body.value("className", "");
            if (role != "Class Teacher" && role != "Subject Teacher")
                throw ApiError(400, "Choose Class Teacher or Subject Teacher.");
            if (role == "Class Teacher" && className.empty()) throw ApiError(400, "Class teachers need an assigned class.");
            if (role == "Subject Teacher" && subject.empty()) throw ApiError(400, "Subject teachers need an assigned subject.");
            json updated = {{"teacherId", id}, {"name", clean(body.at("name"), "Name")},
                {"subject", subject}, {"role", role}, {"className", className}};
            *teacher = updated;
            store_.write("teachers", teachers);
            auto users = store_.read("users");
            auto user = std::find_if(users.begin(), users.end(), [&id](const json& row) { return row.value("id", "") == id; });
            if (user == users.end()) throw ApiError(409, "Teacher login account is missing.");
            (*user)["name"] = updated.at("name");
            (*user)["role"] = role;
            (*user)["subject"] = subject;
            (*user)["className"] = className;
            store_.write("users", users);
            auth_.revokeUser(id);
            store_.addAudit(current.id, "update_teacher", id);
            sendJson(response, updated);
        });
    });
    server.Delete(R"(/api/teachers/([^/]+))", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin"});
            const auto id = request.matches[1].str();
            auto teachers = store_.read("teachers");
            const auto before = teachers.size();
            teachers.erase(std::remove_if(teachers.begin(), teachers.end(), [&id](const json& row) {
                return row.value("teacherId", "") == id;
            }), teachers.end());
            if (teachers.size() == before) throw ApiError(404, "Teacher was not found.");
            auto users = store_.read("users");
            users.erase(std::remove_if(users.begin(), users.end(), [&id](const json& row) {
                return row.value("id", "") == id;
            }), users.end());
            store_.write("teachers", teachers);
            store_.write("users", users);
            auth_.revokeUser(id);
            store_.addAudit(current.id, "delete_teacher", id);
            sendJson(response, {{"ok", true}});
        });
    });

    server.Get("/api/classes", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] { const auto current = session(request);
            requireRole(current, {"Admin", "Class Teacher", "Subject Teacher"});
            auto rows = store_.read("classes");
            if (current.role == "Class Teacher") {
                for (auto it = rows.begin(); it != rows.end();) {
                    if (it->value("className", "") != current.className) it = rows.erase(it); else ++it;
                }
            }
            sendJson(response, rows); });
    });
    server.Post("/api/classes", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin"});
            const auto name = clean(bodyJson(request).at("className"), "Class name");
            auto rows = store_.read("classes");
            if (std::any_of(rows.begin(), rows.end(), [&name](const json& row) { return row.value("className", "") == name; }))
                throw ApiError(409, "Class already exists.");
            rows.push_back({{"className", name}}); store_.write("classes", rows);
            store_.addAudit(current.id, "create_class", name); sendJson(response, rows.back(), 201);
        });
    });
    server.Put("/api/classes", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin"});
            const auto body = bodyJson(request);
            const auto oldName = clean(body.at("className"), "Class name");
            const auto newName = clean(body.at("newClassName"), "New class name");
            auto classes = store_.read("classes");
            const auto existing = std::find_if(classes.begin(), classes.end(), [&oldName](const json& row) {
                return row.value("className", "") == oldName;
            });
            if (existing == classes.end()) throw ApiError(404, "Class was not found.");
            if (oldName != newName && std::any_of(classes.begin(), classes.end(), [&newName](const json& row) {
                return row.value("className", "") == newName;
            })) throw ApiError(409, "Class name already exists.");
            existing->at("className") = newName;
            store_.write("classes", classes);
            for (const auto& collection : {"students", "teachers", "users", "reports"}) {
                auto rows = store_.read(collection);
                for (auto& row : rows) if (row.value("className", "") == oldName) row["className"] = newName;
                store_.write(collection, rows);
            }
            store_.addAudit(current.id, "rename_class", oldName + " -> " + newName);
            sendJson(response, {{"className", newName}});
        });
    });
    server.Delete("/api/classes", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin"});
            const auto name = clean(bodyJson(request).at("className"), "Class name");
            auto classes = store_.read("classes");
            auto found = std::find_if(classes.begin(), classes.end(), [&name](const json& row) {
                return row.value("className", "") == name;
            });
            if (found == classes.end()) throw ApiError(404, "Class was not found.");
            const auto students = store_.read("students");
            if (std::any_of(students.begin(), students.end(), [&name](const json& student) {
                return student.value("className", "") == name;
            })) throw ApiError(409, "Move or remove this class's students before deleting it.");
            classes.erase(found); store_.write("classes", classes);
            store_.addAudit(current.id, "delete_class", name);
            sendJson(response, {{"ok", true}});
        });
    });
    server.Get("/api/exams", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] { const auto current = session(request);
            requireRole(current, {"Admin", "Class Teacher", "Subject Teacher"});
            sendJson(response, store_.read("exams")); });
    });
    server.Post("/api/exams", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin"});
            const auto body = bodyJson(request);
            const auto id = clean(body.at("examId"), "Exam ID");
            const auto name = clean(body.at("examName"), "Exam name");
            const auto weight = number(body.at("weightage"), "Weightage");
            if (weight <= 0 || weight > 100) throw ApiError(400, "Weightage must be between 0 and 100.");
            auto rows = store_.read("exams");
            if (std::any_of(rows.begin(), rows.end(), [&id](const json& row) { return row.value("examId", "") == id; }))
                throw ApiError(409, "Exam ID already exists.");
            rows.push_back({{"examId", id}, {"examName", name}, {"weightage", weight}});
            store_.write("exams", rows); store_.addAudit(current.id, "create_exam", id); sendJson(response, rows.back(), 201);
        });
    });
    server.Put(R"(/api/exams/([^/]+))", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin"});
            const auto id = request.matches[1].str();
            const auto body = bodyJson(request);
            const auto name = clean(body.at("examName"), "Exam name");
            const auto weight = number(body.at("weightage"), "Weightage");
            if (weight <= 0 || weight > 100) throw ApiError(400, "Weightage must be between 0 and 100.");
            auto exams = store_.read("exams");
            auto exam = std::find_if(exams.begin(), exams.end(), [&id](const json& row) {
                return row.value("examId", "") == id;
            });
            if (exam == exams.end()) throw ApiError(404, "Exam was not found.");
            *exam = {{"examId", id}, {"examName", name}, {"weightage", weight}};
            store_.write("exams", exams);
            store_.addAudit(current.id, "update_exam", id);
            sendJson(response, *exam);
        });
    });
    server.Delete(R"(/api/exams/([^/]+))", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin"});
            const auto id = request.matches[1].str();
            auto exams = store_.read("exams");
            const auto before = exams.size();
            exams.erase(std::remove_if(exams.begin(), exams.end(), [&id](const json& row) {
                return row.value("examId", "") == id;
            }), exams.end());
            if (exams.size() == before) throw ApiError(404, "Exam was not found.");
            for (const auto& collection : {"marks", "reports", "attendance"}) {
                auto rows = store_.read(collection);
                rows.erase(std::remove_if(rows.begin(), rows.end(), [&id](const json& row) {
                    return row.value("examId", "") == id;
                }), rows.end());
                store_.write(collection, rows);
            }
            store_.write("exams", exams);
            store_.addAudit(current.id, "delete_exam", id);
            sendJson(response, {{"ok", true}});
        });
    });

    server.Get("/api/grades", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] { const auto current = session(request);
            requireRole(current, {"Admin", "Class Teacher", "Subject Teacher", "Student"});
            sendJson(response, store_.read("grades")); });
    });
    server.Put("/api/grades", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin"});
            const auto body = bodyJson(request);
            if (!body.contains("grades") || !body["grades"].is_array() || body["grades"].empty())
                throw ApiError(400, "Provide a non-empty grades array.");
            json grades = json::array();
            std::set<std::string> values;
            for (const auto& item : body["grades"]) {
                const auto value = clean(item.at("gradeValue"), "Grade", 8);
                const double minimum = number(item.at("minPercentage"), "Minimum percentage");
                const double maximum = number(item.at("maxPercentage"), "Maximum percentage");
                if (minimum < 0 || maximum > 100 || minimum > maximum || !values.insert(value).second)
                    throw ApiError(400, "Grade values and ranges must be unique and within 0..100.");
                grades.push_back({{"gradeValue", value}, {"minPercentage", minimum}, {"maxPercentage", maximum}});
            }
            std::sort(grades.begin(), grades.end(), [](const json& a, const json& b) {
                return a.at("minPercentage").get<double>() < b.at("minPercentage").get<double>();
            });
            if (grades.front().at("minPercentage").get<double>() != 0.0 ||
                grades.back().at("maxPercentage").get<double>() != 100.0)
                throw ApiError(400, "The grading scale must cover 0 through 100.");
            for (std::size_t i = 1; i < grades.size(); ++i) {
                if (std::abs(grades[i - 1].at("maxPercentage").get<double>() -
                             grades[i].at("minPercentage").get<double>()) > 0.011)
                    throw ApiError(400, "Grade ranges cannot overlap or leave gaps.");
            }
            store_.write("grades", grades); store_.addAudit(current.id, "update_grades", "Updated grading scale");
            sendJson(response, grades);
        });
    });

    auto handleMarks = [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request);
            requireRole(current, {"Admin", "Class Teacher", "Subject Teacher"});
            const auto body = bodyJson(request);
            const auto studentId = clean(body.at("studentId"), "Student ID");
            const auto subjectId = clean(body.at("subjectId"), "Subject ID");
            const auto examId = clean(body.at("examId"), "Exam ID");
            const double obtained = number(body.at("marksObtained"), "Marks");
            const auto students = store_.read("students");
            const auto student = std::find_if(students.begin(), students.end(), [&studentId](const json& item) {
                return item.value("studentId", "") == studentId;
            });
            if (student == students.end()) throw ApiError(404, "Student was not found.");
            if (current.role == "Class Teacher" && !auth_.canManageClass(current, student->value("className", "")))
                throw ApiError(403, "You can only manage students in your class.");
            const auto subjects = store_.read("subjects");
            const auto subject = std::find_if(subjects.begin(), subjects.end(), [&subjectId](const json& item) {
                return item.value("subjectId", "") == subjectId;
            });
            if (subject == subjects.end()) throw ApiError(404, "Subject was not found.");
            if (current.role == "Subject Teacher" && current.subject != subject->value("subjectName", ""))
                throw ApiError(403, "You can only enter marks for your assigned subject.");
            const auto exams = store_.read("exams");
            if (std::none_of(exams.begin(), exams.end(), [&examId](const json& row) {
                return row.value("examId", "") == examId;
            })) throw ApiError(404, "Exam was not found.");
            if (std::none_of(exams.begin(), exams.end(), [&examId](const json& item) {
                return item.value("examId", "") == examId;
            })) throw ApiError(404, "Exam was not found.");
            if (obtained < 0 || obtained > subject->at("maxMarks").get<double>())
                throw ApiError(400, "Marks must be between 0 and the subject maximum.");
            auto marks = store_.read("marks");
            auto mark = std::find_if(marks.begin(), marks.end(), [&](const json& item) {
                return item.value("studentId", "") == studentId && item.value("subjectId", "") == subjectId &&
                    item.value("examId", "") == examId;
            });
            const bool created = mark == marks.end();
            if (created) marks.push_back({{"studentId", studentId}, {"subjectId", subjectId},
                {"examId", examId}, {"marksObtained", obtained}});
            else (*mark)["marksObtained"] = obtained;
            store_.write("marks", marks);
            store_.addAudit(current.id, "save_mark", studentId + " / " + subjectId + " / " + examId);
            const auto existingReports = store_.read("reports");
            if (std::any_of(existingReports.begin(), existingReports.end(), [&studentId, &examId](const json& row) {
                return row.value("studentId", "") == studentId && row.value("examId", "") == examId;
            })) reports_.generate(studentId, examId, current.id);
            sendJson(response, {{"studentId", studentId}, {"subjectId", subjectId}, {"examId", examId},
                                {"marksObtained", obtained}}, created ? 201 : 200);
        });
    };
    server.Get("/api/marks", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin", "Class Teacher", "Subject Teacher"});
            auto marks = store_.read("marks");
            if (current.role == "Class Teacher") {
                const auto students = store_.read("students");
                std::set<std::string> own;
                for (const auto& student : students) if (student.value("className", "") == current.className)
                    own.insert(student.value("studentId", ""));
                for (auto it = marks.begin(); it != marks.end();) {
                    if (own.count(it->value("studentId", "")) == 0) it = marks.erase(it); else ++it;
                }
            }
            if (request.has_param("studentId")) {
                const auto id = request.get_param_value("studentId");
                if (current.role == "Class Teacher") {
                    auto students = store_.read("students");
                    auto student = std::find_if(students.begin(), students.end(), [&id](const json& row) { return row.value("studentId", "") == id; });
                    if (student == students.end() || !auth_.canManageClass(current, student->value("className", "")))
                        throw ApiError(403, "You cannot view marks for this student.");
                }
                for (auto it = marks.begin(); it != marks.end();) {
                    if (it->value("studentId", "") != id) it = marks.erase(it); else ++it;
                }
            }
            if (request.has_param("examId")) {
                const auto id = request.get_param_value("examId");
                for (auto it = marks.begin(); it != marks.end();) {
                    if (it->value("examId", "") != id) it = marks.erase(it); else ++it;
                }
            }
            if (current.role == "Subject Teacher") {
                const auto subjects = store_.read("subjects");
                std::string subjectId;
                for (const auto& subject : subjects) if (subject.value("subjectName", "") == current.subject)
                    subjectId = subject.value("subjectId", "");
                for (auto it = marks.begin(); it != marks.end();) {
                    if (it->value("subjectId", "") != subjectId) it = marks.erase(it); else ++it;
                }
            }
            sendJson(response, marks);
        });
    });
    server.Post("/api/marks", handleMarks);
    server.Put("/api/marks", handleMarks);

    server.Get("/api/attendance", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin", "Class Teacher"});
            auto rows = store_.read("attendance");
            if (current.role == "Class Teacher") {
                const auto students = store_.read("students");
                std::set<std::string> own;
                for (const auto& student : students) if (student.value("className", "") == current.className)
                    own.insert(student.value("studentId", ""));
                for (auto it = rows.begin(); it != rows.end();) {
                    if (own.count(it->value("studentId", "")) == 0) it = rows.erase(it); else ++it;
                }
            }
            sendJson(response, rows);
        });
    });
    server.Post("/api/attendance", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin", "Class Teacher"});
            const auto body = bodyJson(request);
            const auto studentId = clean(body.at("studentId"), "Student ID");
            const auto examId = clean(body.at("examId"), "Exam ID");
            const auto percent = number(body.at("attendancePercentage"), "Attendance");
            if (percent < 0 || percent > 100) throw ApiError(400, "Attendance must be between 0 and 100.");
            const auto students = store_.read("students");
            auto student = std::find_if(students.begin(), students.end(), [&studentId](const json& row) { return row.value("studentId", "") == studentId; });
            if (student == students.end()) throw ApiError(404, "Student was not found.");
            if (!auth_.canManageClass(current, student->value("className", ""))) throw ApiError(403, "You cannot update this student's attendance.");
            auto rows = store_.read("attendance");
            auto row = std::find_if(rows.begin(), rows.end(), [&](const json& item) {
                return item.value("studentId", "") == studentId && item.value("examId", "") == examId;
            });
            if (row == rows.end()) rows.push_back({{"studentId", studentId}, {"examId", examId}, {"attendancePercentage", percent}});
            else (*row)["attendancePercentage"] = percent;
            store_.write("attendance", rows); store_.addAudit(current.id, "update_attendance", studentId + " / " + examId);
            sendJson(response, {{"studentId", studentId}, {"examId", examId}, {"attendancePercentage", percent}});
        });
    });

    server.Post("/api/reports/generate", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin", "Class Teacher"});
            const auto body = bodyJson(request);
            const auto examId = clean(body.value("examId", "overall"), "Exam ID");
            if (body.contains("studentId")) {
                const auto studentId = clean(body.at("studentId"), "Student ID");
                auto students = store_.read("students");
                auto student = std::find_if(students.begin(), students.end(), [&studentId](const json& item) { return item.value("studentId", "") == studentId; });
                if (student == students.end()) throw ApiError(404, "Student was not found.");
                if (!auth_.canManageClass(current, student->value("className", ""))) throw ApiError(403, "You cannot generate a report for this class.");
                sendJson(response, reports_.generate(studentId, examId, current.id));
            } else {
                const auto className = clean(body.at("className"), "Class");
                if (!auth_.canManageClass(current, className)) throw ApiError(403, "You cannot generate reports for this class.");
                sendJson(response, reports_.generateClass(className, examId, current.id));
            }
        });
    });
    server.Get("/api/reports", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request);
            if (current.role == "Student" && request.has_param("className"))
                throw ApiError(403, "Students cannot access class-wide report lists.");
            auto rows = reports_.reports();
            if (current.role == "Student") {
                for (auto it = rows.begin(); it != rows.end();) {
                    if (it->value("studentId", "") != current.id || !it->value("published", false)) it = rows.erase(it);
                    else ++it;
                }
            } else if (current.role == "Class Teacher") {
                for (auto it = rows.begin(); it != rows.end();) {
                    if (it->value("className", "") != current.className) it = rows.erase(it); else ++it;
                }
            } else if (current.role == "Subject Teacher") {
                throw ApiError(403, "Subject teachers do not have report-card access.");
            } else {
                requireRole(current, {"Admin"});
            }
            if (request.has_param("examId")) {
                const auto id = request.get_param_value("examId");
                for (auto it = rows.begin(); it != rows.end();) {
                    if (it->value("examId", "") != id) it = rows.erase(it); else ++it;
                }
            }
            sendJson(response, rows);
        });
    });
    server.Get(R"(/api/reports/([^/]+))", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request);
            const auto studentId = request.matches[1].str();
            if (current.role == "Student" && current.id != studentId) throw ApiError(403, "You can only view your own report.");
            if (current.role == "Class Teacher") {
                const auto students = store_.read("students");
                auto student = std::find_if(students.begin(), students.end(), [&studentId](const json& row) { return row.value("studentId", "") == studentId; });
                if (student == students.end() || !auth_.canManageClass(current, student->value("className", "")))
                    throw ApiError(403, "You cannot view this class.");
            } else if (current.role != "Student") {
                requireRole(current, {"Admin"});
            }
            auto rows = reports_.reportForStudent(studentId);
            if (current.role == "Student") {
                for (auto it = rows.begin(); it != rows.end();) {
                    if (!it->value("published", false)) it = rows.erase(it); else ++it;
                }
            }
            for (auto& row : rows) {
                row["schoolName"] = config_.schoolName;
                row["academicYear"] = config_.academicYear;
            }
            sendJson(response, rows);
        });
    });
    server.Post("/api/reports/publish", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin", "Class Teacher"});
            const auto body = bodyJson(request);
            if (!body.contains("examId")) throw ApiError(400, "examId is required to publish report cards.");
            const auto examId = clean(body.at("examId"), "Exam ID");
            if (examId != "overall") {
                const auto exams = store_.read("exams");
                const bool validExam = std::any_of(exams.begin(), exams.end(), [&examId](const json& exam) {
                    return exam.value("examId", "") == examId;
                });
                if (!validExam) throw ApiError(404, "Exam was not found.");
            }
            const bool published = body.value("published", true);
            const bool hasClassName = body.contains("className");
            const bool hasClassId = body.contains("classId");
            const bool hasClass = hasClassName || hasClassId;
            const bool hasStudentIds = body.contains("studentIds");
            if ((hasClassName && hasClassId) || hasClass == hasStudentIds)
                throw ApiError(400, "Provide exactly one target: classId or studentIds.");
            const auto students = store_.read("students");
            std::set<std::string> targetIds;
            if (hasClass) {
                const auto className = clean(body.at(hasClassName ? "className" : "classId"), "Class");
                if (!auth_.canManageClass(current, className)) throw ApiError(403, "You cannot publish this class.");
                const auto classes = store_.read("classes");
                const bool validClass = std::any_of(classes.begin(), classes.end(), [&className](const json& row) {
                    return row.value("className", "") == className;
                });
                if (!validClass) throw ApiError(404, "Class was not found.");
                for (const auto& student : students) {
                    if (student.value("className", "") == className)
                        targetIds.insert(student.value("studentId", ""));
                }
            } else {
                if (!body["studentIds"].is_array() || body["studentIds"].empty())
                    throw ApiError(400, "studentIds must be a non-empty array.");
                for (const auto& value : body["studentIds"]) {
                    const auto studentId = clean(value, "Student ID");
                    const auto student = std::find_if(students.begin(), students.end(),
                        [&studentId](const json& row) { return row.value("studentId", "") == studentId; });
                    if (student == students.end()) throw ApiError(404, "Student was not found.");
                    if (!auth_.canManageClass(current, student->value("className", "")))
                        throw ApiError(403, "You cannot publish this student's class.");
                    targetIds.insert(studentId);
                }
            }
            if (targetIds.empty()) throw ApiError(422, "There are no students in the selected target.");

            std::size_t skipped = 0;
            std::set<std::string> reportIds;
            if (published) {
                const std::vector<std::string> selectedStudents(targetIds.begin(), targetIds.end());
                const auto generated = reports_.generateStudents(selectedStudents, examId, current.id, skipped);
                for (const auto& report : generated) reportIds.insert(report.value("reportId", ""));
            } else {
                const auto existingReports = store_.read("reports");
                for (const auto& studentId : targetIds) {
                    const bool hasReport = std::any_of(existingReports.begin(), existingReports.end(),
                        [&studentId, &examId](const json& report) {
                            return report.value("studentId", "") == studentId &&
                                report.value("examId", "") == examId;
                        });
                    if (!hasReport) ++skipped;
                }
            }

            auto rows = store_.read("reports");
            std::size_t changed = 0;
            for (auto& row : rows) {
                const auto studentId = row.value("studentId", "");
                const bool selected = published
                    ? reportIds.count(row.value("reportId", "")) != 0
                    : targetIds.count(studentId) != 0;
                if (!selected || row.value("examId", "") != examId) continue;
                if (!auth_.canManageClass(current, row.value("className", ""))) throw ApiError(403, "You cannot publish this class.");
                if (row.value("published", false) != published) {
                    row["published"] = published;
                    ++changed;
                }
            }
            if (changed > 0) store_.write("reports", rows);
            const auto scope = hasClass ? body.at(hasClassName ? "className" : "classId").get<std::string>() :
                std::to_string(targetIds.size()) + " selected student(s)";
            store_.addAudit(current.id, published ? "publish_exam_reports" : "unpublish_exam_reports",
                examId + " / " + scope + " / " + std::to_string(changed) + " changed / " +
                std::to_string(skipped) + " skipped");
            const std::string warning = skipped == 0 ? "" : published
                ? std::to_string(skipped) + " student(s) skipped: marks not entered."
                : std::to_string(skipped) + " student(s) skipped: no report to update.";
            sendJson(response, {{"updated", changed}, {"skipped", skipped},
                                {"published", published}, {"examId", examId}, {"warning", warning}});
        });
    });
    server.Put("/api/reports/remark", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin", "Class Teacher"});
            const auto body = bodyJson(request);
            const auto id = clean(body.at("reportId"), "Report ID");
            const auto remark = clean(body.at("teacherRemark"), "Remark", 500);
            auto rows = store_.read("reports");
            auto row = std::find_if(rows.begin(), rows.end(), [&id](const json& item) { return item.value("reportId", "") == id; });
            if (row == rows.end()) throw ApiError(404, "Report was not found.");
            if (!auth_.canManageClass(current, row->value("className", ""))) throw ApiError(403, "You cannot edit this report.");
            (*row)["teacherRemark"] = remark; store_.write("reports", rows);
            store_.addAudit(current.id, "update_remark", id); sendJson(response, *row);
        });
    });

    server.Get("/api/dashboard/stats", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request);
            requireRole(current, {"Admin", "Class Teacher", "Subject Teacher", "Student"});
            std::string className = request.has_param("className") ? request.get_param_value("className") : "";
            if (current.role == "Class Teacher") className = current.className;
            if (current.role == "Student") {
                const auto reports = reports_.reportForStudent(current.id);
                json published = json::array();
                for (const auto& report : reports) if (report.value("published", false)) published.push_back(report);
                sendJson(response, {{"student", current.name}, {"reports", published}});
                return;
            }
            if (className.empty()) {
                if (current.role == "Subject Teacher") throw ApiError(403, "Dashboard class scope is unavailable.");
                className = "all";
            }
            auto rows = reports_.reports();
            std::string examId = request.has_param("examId") ? request.get_param_value("examId") : "overall";
            const auto matching = std::count_if(rows.begin(), rows.end(), [&](const json& report) {
                return report.value("examId", "") == examId &&
                    (className == "all" || report.value("className", "") == className);
            });
            if (matching == 0) {
                const auto classes = store_.read("classes");
                for (const auto& item : classes) {
                    const auto name = item.value("className", "");
                    if (className != "all" && name != className) continue;
                    try {
                        reports_.generateClass(name, examId, current.id);
                    } catch (const ApiError& error) {
                        if (error.status != 422) throw;
                        logger_.warning("Dashboard data unavailable for " + name + " / " + examId +
                                        ": " + error.what());
                    }
                }
                rows = reports_.reports();
            }
            json scoped = json::array();
            for (const auto& row : rows) {
                if (row.value("examId", "") == examId &&
                    (className == "all" || row.value("className", "") == className)) scoped.push_back(row);
            }
            std::size_t passed = 0;
            double average = 0;
            double top = -1;
            json topStudent = nullptr;
            std::map<std::string, int> gradeCounts;
            for (const auto& row : scoped) {
                const auto pct = row.value("percentage", 0.0);
                average += pct;
                if (row.value("result", "") == "Pass") ++passed;
                if (pct > top) { top = pct; topStudent = row; }
                gradeCounts[row.value("grade", "F")]++;
            }
            if (!scoped.empty()) average /= scoped.size();
            json subjectAverages = json::array();
            for (const auto& subject : store_.read("subjects")) {
                double subjectTotal = 0;
                std::size_t count = 0;
                for (const auto& report : scoped) for (const auto& result : report.value("subjects", json::array())) {
                    if (result.value("subjectId", "") == subject.value("subjectId", "")) {
                        subjectTotal += result.value("percentage", 0.0); ++count;
                    }
                }
                subjectAverages.push_back({{"subjectName", subject.value("subjectName", "")},
                    {"average", count ? std::round(subjectTotal / count * 100.0) / 100.0 : 0.0}});
            }
            std::sort(scoped.begin(), scoped.end(), [](const json& a, const json& b) {
                if (a.value("percentage", 0.0) != b.value("percentage", 0.0))
                    return a.value("percentage", 0.0) > b.value("percentage", 0.0);
                return a.value("studentName", "") < b.value("studentName", "");
            });
            json topFive = json::array(); json bottomFive = json::array();
            for (std::size_t i = 0; i < scoped.size() && i < 5; ++i) topFive.push_back(scoped[i]);
            for (std::size_t i = scoped.size() > 5 ? scoped.size() - 5 : 0; i < scoped.size(); ++i) bottomFive.push_back(scoped[i]);
            json grades = json::object();
            for (const auto& item : gradeCounts) grades[item.first] = item.second;
            const bool assessmentAvailable = !scoped.empty();
            const std::string unavailableMessage = assessmentAvailable ? "" :
                examId == "overall" ? "Weighted overall is not available until all exams have marks." :
                                      "No marks are available for this assessment.";
            sendJson(response, {{"totalStudents", scoped.size()}, {"passPercentage", scoped.empty() ? 0.0 :
                std::round(static_cast<double>(passed) / scoped.size() * 10000.0) / 100.0},
                {"classAverage", std::round(average * 100.0) / 100.0}, {"topScorer", topStudent},
                {"gradeDistribution", grades}, {"passCount", passed}, {"failCount", scoped.size() - passed},
                {"subjectAverages", subjectAverages}, {"topFive", topFive}, {"bottomFive", bottomFive},
                {"className", className}, {"examId", examId},
                {"assessmentAvailable", assessmentAvailable}, {"message", unavailableMessage}});
        });
    });
    server.Get("/api/audit", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] { const auto current = session(request); requireRole(current, {"Admin"});
                              sendJson(response, store_.read("audit")); });
    });
    server.Get("/api/settings", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request);
            requireRole(current, {"Admin"});
            sendJson(response, {{"schoolName", config_.schoolName}, {"academicYear", config_.academicYear},
                {"port", config_.port}, {"passingRule", "Fail if below passing marks in any subject"}});
        });
    });
    server.Put("/api/settings", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request);
            requireRole(current, {"Admin"});
            const auto body = bodyJson(request);
            config_.schoolName = clean(body.at("schoolName"), "School name");
            config_.academicYear = clean(body.at("academicYear"), "Academic year", 32);
            const json settings = {{"port", config_.port}, {"schoolName", config_.schoolName},
                                   {"academicYear", config_.academicYear}};
            const auto temporary = config_.projectRoot / "config.json.tmp";
            std::ofstream output(temporary, std::ios::trunc);
            if (!output) throw std::runtime_error("Unable to write config.json.");
            output << settings.dump(2); output.close();
            if (!output) throw std::runtime_error("Unable to finish writing config.json.");
            const auto destination = config_.projectRoot / "config.json";
#ifdef _WIN32
            if (!MoveFileExW(temporary.c_str(), destination.c_str(),
                             MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
                throw std::runtime_error("Unable to replace config.json.");
#else
            if (std::rename(temporary.c_str(), destination.c_str()) != 0)
                throw std::runtime_error("Unable to replace config.json.");
#endif
            store_.addAudit(current.id, "update_settings", "Updated school settings");
            sendJson(response, settings);
        });
    });

    server.Post("/api/import/students", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin", "Class Teacher"});
            const auto body = bodyJson(request);
            const auto csv = clean(body.at("csv"), "CSV", 1'000'000);
            const auto rows = parseCsv(csv);
            if (rows.size() < 2) throw ApiError(400, "CSV needs a header row and at least one student.");
            std::map<std::string, std::size_t> columns;
            for (std::size_t i = 0; i < rows[0].size(); ++i) columns[rows[0][i]] = i;
            for (const auto& required : {"studentId", "name", "rollNumber", "className", "dateOfBirth"}) {
                if (columns.find(required) == columns.end()) throw ApiError(400, std::string("CSV missing column: ") + required);
            }
            auto existing = store_.read("students"); json preview = json::array(); json errors = json::array();
            const auto existingUsers = store_.read("users");
            std::set<std::string> ids; std::set<std::string> rollKeys;
            for (std::size_t i = 1; i < rows.size(); ++i) {
                try {
                    const auto get = [&](const std::string& key) { return csvCell(rows[i], columns.at(key)); };
                    const std::string id = clean(get("studentId"), "Student ID");
                    const std::string name = clean(get("name"), "Name");
                    const std::string roll = clean(get("rollNumber"), "Roll number");
                    const std::string className = clean(get("className"), "Class");
                    if (!auth_.canManageClass(current, className)) throw ApiError(403, "Class is outside your access.");
                    const std::string rollKey = className + ":" + roll;
                    if (!ids.insert(id).second || !rollKeys.insert(rollKey).second ||
                        std::any_of(existingUsers.begin(), existingUsers.end(), [&id](const json& user) {
                            return user.value("id", "") == id;
                        }) ||
                        std::any_of(existing.begin(), existing.end(), [&](const json& row) {
                            return row.value("studentId", "") == id ||
                                (row.value("className", "") == className && row.value("rollNumber", "") == roll);
                        })) throw ApiError(409, "Duplicate student ID or roll number.");
                    preview.push_back({{"studentId", id}, {"name", name}, {"rollNumber", roll},
                        {"className", className}, {"dateOfBirth", get("dateOfBirth")}});
                } catch (const std::exception& error) {
                    errors.push_back({{"row", i + 1}, {"error", error.what()}});
                }
            }
            const bool commit = body.value("commit", false);
            if (commit && !errors.empty()) throw ApiError(422, "Fix the CSV errors before importing.");
            if (commit) {
                auto users = store_.read("users");
                for (const auto& item : preview) {
                    existing.push_back(item);
                    const auto salt = newSalt(item.at("studentId").get<std::string>());
                    users.push_back({{"id", item.at("studentId")}, {"name", item.at("name")}, {"role", "Student"},
                        {"className", item.at("className")}, {"salt", salt},
                        {"passwordHash", sha256(salt + "welcome123")}, {"failedAttempts", 0}, {"lockedUntil", 0}});
                }
                store_.write("students", existing); store_.write("users", users);
                store_.addAudit(current.id, "import_students", std::to_string(preview.size()) + " rows");
            }
            sendJson(response, {{"preview", preview}, {"errors", errors},
                {"imported", commit ? preview.size() : 0}, {"valid", errors.empty()}});
        });
    });
    server.Post("/api/import/marks", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin", "Class Teacher", "Subject Teacher"});
            const auto body = bodyJson(request);
            const auto rows = parseCsv(clean(body.at("csv"), "CSV", 1'000'000));
            if (rows.size() < 2) throw ApiError(400, "CSV needs a header row and at least one marks row.");
            std::map<std::string, std::size_t> columns;
            for (std::size_t i = 0; i < rows[0].size(); ++i) columns[rows[0][i]] = i;
            for (const auto& required : {"studentId", "subjectId", "examId", "marksObtained"}) {
                if (columns.find(required) == columns.end()) throw ApiError(400, std::string("CSV missing column: ") + required);
            }
            auto marks = store_.read("marks"); json preview = json::array(); json errors = json::array();
            for (std::size_t i = 1; i < rows.size(); ++i) {
                try {
                    const auto get = [&](const std::string& key) { return csvCell(rows[i], columns.at(key)); };
                    const auto studentId = clean(get("studentId"), "Student ID");
                    const auto subjectId = clean(get("subjectId"), "Subject ID");
                    const auto examId = clean(get("examId"), "Exam ID");
                    const auto students = store_.read("students");
                    auto student = std::find_if(students.begin(), students.end(), [&studentId](const json& row) { return row.value("studentId", "") == studentId; });
                    if (student == students.end()) throw ApiError(404, "Student was not found.");
                    if (current.role == "Class Teacher" && !auth_.canManageClass(current, student->value("className", "")))
                        throw ApiError(403, "Student is outside your class.");
                    const auto subjects = store_.read("subjects");
                    auto subject = std::find_if(subjects.begin(), subjects.end(), [&subjectId](const json& row) { return row.value("subjectId", "") == subjectId; });
                    if (subject == subjects.end()) throw ApiError(404, "Subject was not found.");
                    if (current.role == "Subject Teacher" && current.subject != subject->value("subjectName", ""))
                        throw ApiError(403, "Subject is outside your assignment.");
                    std::size_t parsedLength = 0;
                    const double score = std::stod(get("marksObtained"), &parsedLength);
                    if (parsedLength != get("marksObtained").size() || !std::isfinite(score))
                        throw ApiError(400, "Marks must be a valid finite number.");
                    if (score < 0 || score > subject->at("maxMarks").get<double>()) throw ApiError(400, "Marks are outside the allowed range.");
                    preview.push_back({{"studentId", studentId}, {"subjectId", subjectId}, {"examId", examId}, {"marksObtained", score}});
                } catch (const std::exception& error) {
                    errors.push_back({{"row", i + 1}, {"error", error.what()}});
                }
            }
            const bool commit = body.value("commit", false);
            if (commit && !errors.empty()) throw ApiError(422, "Fix the CSV errors before importing.");
            if (commit) {
                for (const auto& item : preview) {
                    auto mark = std::find_if(marks.begin(), marks.end(), [&item](const json& row) {
                        return row.value("studentId", "") == item.at("studentId").get<std::string>() &&
                            row.value("subjectId", "") == item.at("subjectId").get<std::string>() &&
                            row.value("examId", "") == item.at("examId").get<std::string>();
                    });
                    if (mark == marks.end()) marks.push_back(item);
                    else mark->at("marksObtained") = item.at("marksObtained");
                }
                store_.write("marks", marks); store_.addAudit(current.id, "import_marks", std::to_string(preview.size()) + " rows");
            }
            sendJson(response, {{"preview", preview}, {"errors", errors},
                {"imported", commit ? preview.size() : 0}, {"valid", errors.empty()}});
        });
    });
    server.Get("/api/export/results.csv", [this](const httplib::Request& request, httplib::Response& response) {
        guard(response, [&] {
            const auto current = session(request); requireRole(current, {"Admin", "Class Teacher"});
            const auto className = request.has_param("className") ? request.get_param_value("className") : "";
            if (current.role == "Class Teacher" && !className.empty() && className != current.className)
                throw ApiError(403, "You cannot export this class.");
            const auto examId = request.has_param("examId") ? request.get_param_value("examId") : "overall";
            const auto rows = reports_.reports();
            std::ostringstream csv;
            csv << "studentId,studentName,rollNumber,className,examName,totalMarks,maxMarks,percentage,grade,result,rank,attendancePercentage,published\n";
            for (const auto& row : rows) {
                if (row.value("examId", "") != examId ||
                    (!className.empty() && row.value("className", "") != className) ||
                    (current.role == "Class Teacher" && row.value("className", "") != current.className)) continue;
                csv << csvEscape(row.value("studentId", "")) << ',' << csvEscape(row.value("studentName", "")) << ','
                    << csvEscape(row.value("rollNumber", "")) << ',' << csvEscape(row.value("className", "")) << ','
                    << csvEscape(row.value("examName", "")) << ',' << row.value("totalMarks", 0.0) << ','
                    << row.value("maxMarks", 0.0) << ',' << row.value("percentage", 0.0) << ','
                    << csvEscape(row.value("grade", "")) << ',' << csvEscape(row.value("result", "")) << ','
                    << csvEscape(row.value("rank", "")) << ',' << row.value("attendancePercentage", 0.0) << ','
                    << (row.value("published", false) ? "true" : "false") << '\n';
            }
            response.set_header("Content-Disposition", "attachment; filename=\"class-results.csv\"");
            response.set_content(csv.str(), "text/csv; charset=utf-8");
        });
    });

    server.Get("/", [&config = config_](const httplib::Request&, httplib::Response& response) {
        const auto file = config.webDirectory / "index.html";
        std::ifstream input(file);
        if (!input) { response.status = 404; response.set_content("The local web interface is missing.", "text/plain"); return; }
        std::ostringstream html; html << input.rdbuf(); response.set_content(html.str(), "text/html; charset=utf-8");
    });
    if (!server.set_mount_point("/", config_.webDirectory.string())) {
        throw std::runtime_error("Unable to mount static web directory: " + config_.webDirectory.string());
    }
}

}

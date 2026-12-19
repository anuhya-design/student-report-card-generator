#pragma once

#include "person.hpp"
#include <string>

namespace app {

class Teacher final : public Person {
public:
    Teacher(std::string id, std::string name, std::string subject, std::string role,
            std::string className = {})
        : Person(std::move(id), std::move(name)), subject_(std::move(subject)),
          role_(std::move(role)), className_(std::move(className)) {
        if (role_ != "Class Teacher" && role_ != "Subject Teacher" && role_ != "Admin") {
            throw std::invalid_argument("Teacher role is invalid");
        }
    }
    const std::string& subject() const noexcept { return subject_; }
    const std::string& teacherRole() const noexcept { return role_; }
    const std::string& className() const noexcept { return className_; }
    std::string getRole() const override { return role_; }

private:
    std::string subject_;
    std::string role_;
    std::string className_;
};

}

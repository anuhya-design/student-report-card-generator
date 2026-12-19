#pragma once

#include "person.hpp"
#include <string>

namespace app {

class Student final : public Person {
public:
    Student(std::string id, std::string name, std::string rollNumber, std::string className,
            std::string dateOfBirth)
        : Person(std::move(id), std::move(name)), rollNumber_(std::move(rollNumber)),
          className_(std::move(className)), dateOfBirth_(std::move(dateOfBirth)) {
        if (rollNumber_.empty() || className_.empty()) {
            throw std::invalid_argument("Roll number and class are required");
        }
    }
    const std::string& rollNumber() const noexcept { return rollNumber_; }
    const std::string& className() const noexcept { return className_; }
    const std::string& dateOfBirth() const noexcept { return dateOfBirth_; }
    std::string getRole() const override { return "Student"; }

private:
    std::string rollNumber_;
    std::string className_;
    std::string dateOfBirth_;
};

}

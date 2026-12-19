#pragma once

#include <stdexcept>
#include <string>
#include <utility>

namespace app {

class Subject {
public:
    Subject(std::string id, std::string name, double maxMarks, double passingMarks)
        : id_(std::move(id)), name_(std::move(name)), maxMarks_(maxMarks), passingMarks_(passingMarks) {
        if (id_.empty() || name_.empty()) throw std::invalid_argument("Subject ID and name are required");
        if (maxMarks_ <= 0.0 || passingMarks_ < 0.0 || passingMarks_ > maxMarks_) {
            throw std::invalid_argument("Marks must satisfy 0 <= passing marks <= maximum marks");
        }
    }
    const std::string& id() const noexcept { return id_; }
    const std::string& name() const noexcept { return name_; }
    double maxMarks() const noexcept { return maxMarks_; }
    double passingMarks() const noexcept { return passingMarks_; }

private:
    std::string id_;
    std::string name_;
    double maxMarks_;
    double passingMarks_;
};

}

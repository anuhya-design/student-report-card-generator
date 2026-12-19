#pragma once

#include <stdexcept>
#include <string>
#include <utility>

namespace app {

class Exam {
public:
    Exam(std::string id, std::string name, double weightage)
        : id_(std::move(id)), name_(std::move(name)), weightage_(weightage) {
        if (id_.empty() || name_.empty() || weightage_ <= 0.0 || weightage_ > 100.0) {
            throw std::invalid_argument("Exam requires an ID, name, and weightage from 0 to 100");
        }
    }
    const std::string& id() const noexcept { return id_; }
    const std::string& name() const noexcept { return name_; }
    double weightage() const noexcept { return weightage_; }

private:
    std::string id_;
    std::string name_;
    double weightage_;
};

}

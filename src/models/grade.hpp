#pragma once

#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace app {

class Grade {
public:
    Grade(std::string value, double minimum, double maximum)
        : value_(std::move(value)), minimum_(minimum), maximum_(maximum) {
        if (value_.empty() || minimum_ < 0.0 || maximum_ > 100.0 || minimum_ > maximum_) {
            throw std::invalid_argument("Invalid grade range");
        }
    }
    const std::string& value() const noexcept { return value_; }
    double minimum() const noexcept { return minimum_; }
    double maximum() const noexcept { return maximum_; }
    bool contains(double percentage) const noexcept {
        return percentage >= minimum_ && percentage <= maximum_;
    }
    static std::vector<Grade> defaults() {
        return {{"A+", 90.0, 100.0}, {"A", 80.0, 89.99}, {"B+", 70.0, 79.99},
                {"B", 60.0, 69.99}, {"C", 50.0, 59.99}, {"D", 40.0, 49.99},
                {"F", 0.0, 39.99}};
    }

private:
    std::string value_;
    double minimum_;
    double maximum_;
};

}

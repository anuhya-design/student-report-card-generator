#pragma once

#include <stdexcept>
#include <string>

namespace app {

class Person {
public:
    Person(std::string id, std::string name) : id_(std::move(id)), name_(std::move(name)) {
        if (id_.empty() || name_.empty()) {
            throw std::invalid_argument("Person ID and name are required");
        }
    }
    virtual ~Person() = default;

    const std::string& id() const noexcept { return id_; }
    const std::string& name() const noexcept { return name_; }
    void setName(std::string name) {
        if (name.empty()) throw std::invalid_argument("Name is required");
        name_ = std::move(name);
    }
    virtual std::string getRole() const = 0;
    virtual std::string describe() const { return name_ + " (" + getRole() + ")"; }

private:
    std::string id_;
    std::string name_;
};

}

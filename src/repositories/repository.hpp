#pragma once

#include <vector>

namespace app {

template <typename T>
class Repository {
public:
    virtual ~Repository() = default;
    virtual std::vector<T> all() const = 0;
    virtual void saveAll(const std::vector<T>& records) = 0;
};

}

#pragma once

#include "data_store.hpp"
#include <string>
#include <vector>
#include <json.hpp>

namespace app {

class ReportService {
public:
    explicit ReportService(DataStore& store);
    nlohmann::json generate(const std::string& studentId, const std::string& examId,
                            const std::string& actor);
    nlohmann::json generateClass(const std::string& className, const std::string& examId,
                                 const std::string& actor);
    nlohmann::json generateStudents(const std::vector<std::string>& studentIds,
                                    const std::string& examId, const std::string& actor,
                                    std::size_t& skipped);
    std::size_t cleanupInvalidReports(const std::string& actor);
    nlohmann::json reports() const;
    nlohmann::json reportForStudent(const std::string& studentId) const;
    static double percentage(double total, double maximum);
    static std::string gradeFor(double percentage, const nlohmann::json& grades);

private:
    nlohmann::json calculate(const nlohmann::json& student, const std::string& examId) const;
    void recalculateRanks(const std::string& className, const std::string& examId,
                          nlohmann::json& allReports) const;
    DataStore& store_;
};

}

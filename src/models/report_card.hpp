#pragma once

#include <cmath>
#include <stdexcept>
#include <string>
#include <utility>

namespace app {

class ReportCard {
public:
    ReportCard(std::string reportId, std::string studentId, std::string examId,
               double totalMarks, double maximumMarks, double percentage, std::string grade,
               std::string result, std::string rank)
        : reportId_(std::move(reportId)), studentId_(std::move(studentId)), examId_(std::move(examId)),
          totalMarks_(totalMarks), maximumMarks_(maximumMarks), percentage_(percentage),
          grade_(std::move(grade)), result_(std::move(result)), rank_(std::move(rank)) {
        if (reportId_.empty() || studentId_.empty() || examId_.empty() ||
            !std::isfinite(totalMarks_) || !std::isfinite(maximumMarks_) ||
            !std::isfinite(percentage_) || maximumMarks_ <= 0.0 ||
            totalMarks_ < 0.0 || totalMarks_ > maximumMarks_ || percentage_ < 0.0 ||
            percentage_ > 100.0 || grade_.empty() ||
            (result_ != "Pass" && result_ != "Fail")) {
            throw std::invalid_argument("Invalid report card values");
        }
    }

    const std::string& reportId() const noexcept { return reportId_; }
    const std::string& studentId() const noexcept { return studentId_; }
    const std::string& examId() const noexcept { return examId_; }
    double totalMarks() const noexcept { return totalMarks_; }
    double maximumMarks() const noexcept { return maximumMarks_; }
    double percentage() const noexcept { return percentage_; }
    const std::string& grade() const noexcept { return grade_; }
    const std::string& result() const noexcept { return result_; }
    const std::string& rank() const noexcept { return rank_; }

private:
    std::string reportId_;
    std::string studentId_;
    std::string examId_;
    double totalMarks_;
    double maximumMarks_;
    double percentage_;
    std::string grade_;
    std::string result_;
    std::string rank_;
};

}

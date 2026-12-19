#include "report_service.hpp"
#include "auth_service.hpp"
#include "models/exam.hpp"
#include "models/grade.hpp"
#include "models/report_card.hpp"
#include "models/subject.hpp"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <ctime>
#include <iomanip>
#include <set>
#include <sstream>
#include <stdexcept>

namespace app {
namespace {
using json = nlohmann::json;

std::string generatedAt() {
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    std::tm localTime{};
#ifdef _WIN32
    localtime_s(&localTime, &time);
#else
    localtime_r(&time, &localTime);
#endif
    std::ostringstream stream;
    stream << std::put_time(&localTime, "%Y-%m-%d %H:%M:%S");
    return stream.str();
}

std::string performanceRemark(double percentage) {
    if (percentage >= 90.0) return "Outstanding";
    if (percentage >= 80.0) return "Very Good";
    if (percentage >= 60.0) return "Good";
    return "Needs Improvement";
}

}

ReportService::ReportService(DataStore& store) : store_(store) {}

double ReportService::percentage(double total, double maximum) {
    if (maximum <= 0.0) throw std::invalid_argument("Maximum marks must be greater than zero.");
    return std::round((total / maximum * 100.0) * 100.0) / 100.0;
}

std::string ReportService::gradeFor(double value, const nlohmann::json& grades) {
    if (!std::isfinite(value) || value < 0.0 || value > 100.0) {
        throw std::invalid_argument("Percentage must be between 0 and 100.");
    }
    for (const auto& grade : grades) {
        const Grade domainGrade(grade.at("gradeValue").get<std::string>(),
            grade.at("minPercentage").get<double>(), grade.at("maxPercentage").get<double>());
        if (domainGrade.contains(value)) return domainGrade.value();
    }
    throw std::runtime_error("The grading scale does not cover " + std::to_string(value) + "%.");
}

json ReportService::calculate(const json& student, const std::string& examId) const {
    const auto subjects = store_.read("subjects");
    const auto marks = store_.read("marks");
    const auto exams = store_.read("exams");
    const auto grades = store_.read("grades");
    const auto attendance = store_.read("attendance");
    const bool overall = examId == "overall";
    json selectedExams = json::array();
    if (overall) {
        selectedExams = exams;
    } else {
        const auto iterator = std::find_if(exams.begin(), exams.end(), [&examId](const json& exam) {
            return exam.value("examId", "") == examId;
        });
        if (iterator == exams.end()) throw ApiError(404, "Exam was not found.");
        selectedExams.push_back(*iterator);
    }
    if (subjects.empty()) throw ApiError(422, "Add at least one subject before generating reports.");

    if (overall) {
        const auto studentId = student.at("studentId").get<std::string>();
        for (const auto& exam : selectedExams) {
            const auto requiredExamId = exam.at("examId").get<std::string>();
            for (const auto& subject : subjects) {
                const auto subjectId = subject.at("subjectId").get<std::string>();
                const bool hasMark = std::any_of(marks.begin(), marks.end(), [&](const json& row) {
                    return row.value("studentId", "") == studentId &&
                        row.value("subjectId", "") == subjectId &&
                        row.value("examId", "") == requiredExamId;
                });
                if (!hasMark) {
                    throw ApiError(422, "Weighted overall is not available until all exams have marks.");
                }
            }
        }
    }

    double total = 0.0;
    double maximum = 0.0;
    bool passed = true;
    json subjectResults = json::array();
    double totalWeight = 0.0;
    for (const auto& exam : selectedExams) {
        const Exam domainExam(exam.at("examId").get<std::string>(), exam.at("examName").get<std::string>(),
                              exam.at("weightage").get<double>());
        totalWeight += domainExam.weightage();
    }
    if (totalWeight <= 0.0) throw ApiError(422, "Exam weightage must be greater than zero.");

    for (const auto& subject : subjects) {
        const Subject domainSubject(subject.at("subjectId").get<std::string>(),
            subject.at("subjectName").get<std::string>(), subject.at("maxMarks").get<double>(),
            subject.at("passingMarks").get<double>());
        const auto subjectId = domainSubject.id();
        const double maxMarks = domainSubject.maxMarks();
        const double passingMarks = domainSubject.passingMarks();
        double weightedFraction = 0.0;
        double subjectWeight = 0.0;
        json examMarks = json::array();
        for (const auto& exam : selectedExams) {
            const auto currentExam = exam.at("examId").get<std::string>();
            const auto mark = std::find_if(marks.begin(), marks.end(), [&](const json& row) {
                return row.value("studentId", "") == student.at("studentId").get<std::string>() &&
                    row.value("subjectId", "") == subjectId && row.value("examId", "") == currentExam;
            });
            if (mark == marks.end()) continue;
            const double obtained = mark->at("marksObtained").get<double>();
            const double weight = overall ? exam.value("weightage", 0.0) : 1.0;
            weightedFraction += (obtained / maxMarks) * weight;
            subjectWeight += weight;
            examMarks.push_back({{"examId", currentExam}, {"marksObtained", obtained},
                                 {"weightage", weight}});
        }
        if (subjectWeight <= 0.0) {
            if (!overall) throw ApiError(422, "No marks are available for this student and exam.");
            continue;
        }
        const double subjectFraction = weightedFraction / subjectWeight;
        const double obtained = std::round(subjectFraction * maxMarks * 100.0) / 100.0;
        total += obtained;
        maximum += maxMarks;
        if (obtained + 1e-9 < passingMarks) passed = false;
        subjectResults.push_back({{"subjectId", subjectId}, {"subjectName", subject.value("subjectName", "")},
            {"marksObtained", obtained}, {"maxMarks", maxMarks}, {"passingMarks", passingMarks},
            {"percentage", percentage(obtained, maxMarks)}, {"examMarks", examMarks},
            {"passed", obtained + 1e-9 >= passingMarks}});
    }
    if (maximum <= 0.0) throw ApiError(422, "No marks are available for this student and exam.");
    const double percent = percentage(total, maximum);
    const auto examsAll = store_.read("exams");
    std::string examName = overall ? "Weighted Overall" : examId;
    if (!overall) {
        const auto iterator = std::find_if(examsAll.begin(), examsAll.end(), [&examId](const json& exam) {
            return exam.value("examId", "") == examId;
        });
        if (iterator != examsAll.end()) examName = iterator->value("examName", examId);
    }
    double attendancePercent = 0.0;
    int attendanceCount = 0;
    for (const auto& row : attendance) {
        const bool matches = row.value("studentId", "") == student.at("studentId").get<std::string>() &&
            (overall || row.value("examId", "") == examId);
        if (matches) {
            attendancePercent += row.value("attendancePercentage", 0.0);
            ++attendanceCount;
        }
    }
    if (attendanceCount > 0) attendancePercent = std::round(attendancePercent / attendanceCount * 100.0) / 100.0;
    std::string code = student.at("studentId").get<std::string>() + "-" + examId + "-" +
        std::to_string(static_cast<long long>(percent * 100));
    std::string reportId = student.at("studentId").get<std::string>() + "-" + examId;
    const std::string result = passed ? "Pass" : "Fail";
    const std::string grade = gradeFor(percent, grades);
    const ReportCard reportCard(reportId, student.at("studentId").get<std::string>(), examId,
        total, maximum, percent, grade, result, "-");
    return {{"reportId", reportCard.reportId()}, {"studentId", reportCard.studentId()},
        {"studentName", student.value("name", "")}, {"rollNumber", student.value("rollNumber", "")},
        {"className", student.value("className", "")}, {"examId", reportCard.examId()}, {"examName", examName},
        {"totalMarks", reportCard.totalMarks()}, {"maxMarks", reportCard.maximumMarks()},
        {"percentage", reportCard.percentage()}, {"grade", reportCard.grade()},
        {"result", reportCard.result()}, {"rank", reportCard.rank()}, {"attendancePercentage", attendancePercent},
        {"subjects", subjectResults}, {"teacherRemark", ""}, {"autoRemark", performanceRemark(percent)},
        {"published", false}, {"verificationCode", code}, {"generatedAt", generatedAt()}};
}

void ReportService::recalculateRanks(const std::string& className, const std::string& examId,
                                     nlohmann::json& allReports) const {
    std::vector<std::size_t> passing;
    for (std::size_t i = 0; i < allReports.size(); ++i) {
        if (allReports[i].value("className", "") == className &&
            allReports[i].value("examId", "") == examId &&
            allReports[i].value("result", "") == "Pass") passing.push_back(i);
    }
    std::sort(passing.begin(), passing.end(), [&allReports](std::size_t a, std::size_t b) {
        const double pa = allReports[a].value("percentage", 0.0);
        const double pb = allReports[b].value("percentage", 0.0);
        if (pa != pb) return pa > pb;
        return allReports[a].value("studentId", "") < allReports[b].value("studentId", "");
    });
    double previous = -1.0;
    std::size_t rank = 0;
    for (std::size_t position = 0; position < passing.size(); ++position) {
        auto& report = allReports[passing[position]];
        const double current = report.value("percentage", 0.0);
        if (position == 0 || current != previous) rank = position + 1;
        report["rank"] = std::to_string(rank);
        previous = current;
    }
    for (auto& report : allReports) {
        if (report.value("className", "") == className && report.value("examId", "") == examId &&
            report.value("result", "") != "Pass") report["rank"] = "-";
    }
}

json ReportService::generate(const std::string& studentId, const std::string& examId,
                             const std::string& actor) {
    std::size_t skipped = 0;
    const auto generated = generateStudents({studentId}, examId, actor, skipped);
    if (generated.empty()) throw ApiError(422, "No marks are available for this student and exam.");
    return generated.front();
}

nlohmann::json ReportService::generateStudents(const std::vector<std::string>& studentIds,
                                                const std::string& examId, const std::string& actor,
                                                std::size_t& skipped) {
    std::lock_guard<std::recursive_mutex> guard(store_.mutex());
    skipped = 0;
    if (studentIds.empty()) throw ApiError(400, "Select at least one student.");

    const auto students = store_.read("students");
    const auto marks = store_.read("marks");
    std::set<std::string> requestedIds(studentIds.begin(), studentIds.end());
    json generated = json::array();
    std::set<std::string> generatedIds;
    std::set<std::string> affectedClasses;
    for (const auto& studentId : requestedIds) {
        const auto student = std::find_if(students.begin(), students.end(), [&studentId](const json& row) {
            return row.value("studentId", "") == studentId;
        });
        if (student == students.end()) throw ApiError(404, "Student was not found.");
        affectedClasses.insert(student->value("className", ""));
        const bool hasMarks = std::any_of(marks.begin(), marks.end(), [&](const json& row) {
            return row.value("studentId", "") == studentId && row.value("examId", "") == examId;
        });
        if (examId != "overall" && !hasMarks) {
            ++skipped;
            continue;
        }
        generated.push_back(calculate(*student, examId));
        generatedIds.insert(studentId);
    }

    auto allReports = store_.read("reports");
    for (auto it = allReports.begin(); it != allReports.end();) {
        const auto reportStudentId = it->value("studentId", "");
        if (it->value("examId", "") == examId && requestedIds.count(reportStudentId) != 0 &&
            generatedIds.count(reportStudentId) == 0) {
            it = allReports.erase(it);
        } else {
            ++it;
        }
    }

    for (auto& updated : generated) {
        auto existing = std::find_if(allReports.begin(), allReports.end(), [&updated](const json& row) {
            return row.value("reportId", "") == updated.value("reportId", "");
        });
        if (existing != allReports.end()) {
            updated["published"] = existing->value("published", false);
            updated["teacherRemark"] = existing->value("teacherRemark", "");
            *existing = std::move(updated);
        } else {
            allReports.push_back(std::move(updated));
        }
    }

    for (const auto& className : affectedClasses) recalculateRanks(className, examId, allReports);
    store_.write("reports", allReports);
    store_.addAudit(actor, "generate_reports", examId + " / " +
        std::to_string(generated.size()) + " generated / " + std::to_string(skipped) + " skipped");
    json results = json::array();
    for (const auto& studentId : generatedIds) {
        const auto reportId = studentId + "-" + examId;
        const auto report = std::find_if(allReports.begin(), allReports.end(), [&reportId](const json& row) {
            return row.value("reportId", "") == reportId;
        });
        if (report != allReports.end()) results.push_back(*report);
    }
    return results;
}

json ReportService::generateClass(const std::string& className, const std::string& examId,
                                  const std::string& actor) {
    const auto students = store_.read("students");
    std::vector<std::string> studentIds;
    for (const auto& student : students) {
        if (student.value("className", "") == className)
            studentIds.push_back(student.value("studentId", ""));
    }
    if (studentIds.empty()) throw ApiError(404, "Class was not found or has no students.");
    std::size_t skipped = 0;
    const auto results = generateStudents(studentIds, examId, actor, skipped);
    if (results.empty()) throw ApiError(422, "No marks are available for this class and assessment.");
    return results;
}

std::size_t ReportService::cleanupInvalidReports(const std::string& actor) {
    std::lock_guard<std::recursive_mutex> guard(store_.mutex());
    const auto students = store_.read("students");
    auto allReports = store_.read("reports");
    const auto originalSize = allReports.size();
    for (auto it = allReports.begin(); it != allReports.end();) {
        const auto studentId = it->value("studentId", "");
        const auto student = std::find_if(students.begin(), students.end(), [&studentId](const json& row) {
            return row.value("studentId", "") == studentId;
        });
        bool valid = student != students.end();
        if (valid) {
            try {
                calculate(*student, it->value("examId", ""));
            } catch (const ApiError& error) {
                if (error.status != 404 && error.status != 422) throw;
                valid = false;
            }
        }
        if (!valid) it = allReports.erase(it);
        else ++it;
    }
    const auto removed = originalSize - allReports.size();
    if (removed > 0) {
        store_.write("reports", allReports);
        store_.addAudit(actor, "cleanup_invalid_reports", std::to_string(removed) + " report(s) removed");
    }
    return removed;
}

json ReportService::reports() const { return store_.read("reports"); }

json ReportService::reportForStudent(const std::string& studentId) const {
    const auto all = store_.read("reports");
    json results = json::array();
    for (const auto& report : all) {
        if (report.value("studentId", "") == studentId) results.push_back(report);
    }
    return results;
}

}

#include "auth_service.hpp"
#include "data_store.hpp"
#include "logger.hpp"
#include "report_service.hpp"
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace {

int failures = 0;
int checks = 0;

void check(bool condition, const std::string& message) {
    ++checks;
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << '\n';
    } else {
        std::cout << "PASS: " << message << '\n';
    }
}

class Fixture {
public:
    Fixture()
        : root_(std::filesystem::temp_directory_path() /
              ("northstar-report-tests-" + std::to_string(
                  std::chrono::high_resolution_clock::now().time_since_epoch().count()))),
          logger_(root_ / "logs" / "app.log"), store_(root_ / "data", logger_), service_(store_) {
        store_.write("classes", nlohmann::json::array({{{"className", "Grade 10-A"}}}));
        store_.write("subjects", nlohmann::json::array({
            {{"subjectId", "SUB-A"}, {"subjectName", "Mathematics"}, {"maxMarks", 100}, {"passingMarks", 40}},
            {{"subjectId", "SUB-B"}, {"subjectName", "Science"}, {"maxMarks", 100}, {"passingMarks", 40}}
        }));
        store_.write("exams", nlohmann::json::array({
            {{"examId", "EX-FINAL"}, {"examName", "Final"}, {"weightage", 100}}
        }));
        store_.write("grades", nlohmann::json::array({
            {{"gradeValue", "A+"}, {"minPercentage", 90.0}, {"maxPercentage", 100.0}},
            {{"gradeValue", "A"}, {"minPercentage", 80.0}, {"maxPercentage", 89.99}},
            {{"gradeValue", "B+"}, {"minPercentage", 70.0}, {"maxPercentage", 79.99}},
            {{"gradeValue", "B"}, {"minPercentage", 60.0}, {"maxPercentage", 69.99}},
            {{"gradeValue", "C"}, {"minPercentage", 50.0}, {"maxPercentage", 59.99}},
            {{"gradeValue", "D"}, {"minPercentage", 40.0}, {"maxPercentage", 49.99}},
            {{"gradeValue", "F"}, {"minPercentage", 0.0}, {"maxPercentage", 39.99}}
        }));
        store_.write("attendance", nlohmann::json::array());
        store_.write("reports", nlohmann::json::array());
        store_.write("marks", nlohmann::json::array());
        store_.write("students", nlohmann::json::array({
            student("S1"), student("S2"), student("S3"), student("S4"), student("EMPTY")
        }));
    }
    ~Fixture() {
        std::error_code error;
        std::filesystem::remove_all(root_, error);
    }

    void setMarks(const nlohmann::json& marks) { store_.write("marks", marks); }
    app::DataStore& store() { return store_; }
    app::ReportService& service() { return service_; }

private:
    static nlohmann::json student(const std::string& id) {
        return {{"studentId", id}, {"name", "Student " + id}, {"rollNumber", id},
                {"className", "Grade 10-A"}, {"dateOfBirth", "2010-01-01"}};
    }
    std::filesystem::path root_;
    app::Logger logger_;
    app::DataStore store_;
    app::ReportService service_;
};

void testTotalsAndPercentages() {
    Fixture fixture;
    fixture.setMarks(nlohmann::json::array({
        {{"studentId", "S1"}, {"subjectId", "SUB-A"}, {"examId", "EX-FINAL"}, {"marksObtained", 45}},
        {{"studentId", "S1"}, {"subjectId", "SUB-B"}, {"examId", "EX-FINAL"}, {"marksObtained", 55}}
    }));
    const auto report = fixture.service().generate("S1", "EX-FINAL", "TEST");
    check(std::abs(report.at("totalMarks").get<double>() - 100.0) < 0.001, "Total is the sum of subject marks");
    check(std::abs(report.at("maxMarks").get<double>() - 200.0) < 0.001, "Maximum is the sum of subject maxima");
    check(std::abs(report.at("percentage").get<double>() - 50.0) < 0.001, "Percentage uses the subject maximum total");
    check(report.at("grade") == "C", "Grade is assigned from percentage");
    check(report.at("result") == "Pass", "Students passing every subject pass the report");
}

void testGradeBoundaries() {
    const auto grades = nlohmann::json::array({
        {{"gradeValue", "A+"}, {"minPercentage", 90.0}, {"maxPercentage", 100.0}},
        {{"gradeValue", "A"}, {"minPercentage", 80.0}, {"maxPercentage", 89.99}},
        {{"gradeValue", "B+"}, {"minPercentage", 70.0}, {"maxPercentage", 79.99}},
        {{"gradeValue", "B"}, {"minPercentage", 60.0}, {"maxPercentage", 69.99}},
        {{"gradeValue", "C"}, {"minPercentage", 50.0}, {"maxPercentage", 59.99}},
        {{"gradeValue", "D"}, {"minPercentage", 40.0}, {"maxPercentage", 49.99}},
        {{"gradeValue", "F"}, {"minPercentage", 0.0}, {"maxPercentage", 39.99}}
    });
    check(app::ReportService::gradeFor(89.99, grades) == "A", "89.99% remains in grade A");
    check(app::ReportService::gradeFor(90.0, grades) == "A+", "90% enters grade A+");
    check(app::ReportService::percentage(1, 3) == 33.33, "Percentage rounds to two decimals");
}

void testFailInOneSubject() {
    Fixture fixture;
    fixture.setMarks(nlohmann::json::array({
        {{"studentId", "S1"}, {"subjectId", "SUB-A"}, {"examId", "EX-FINAL"}, {"marksObtained", 88}},
        {{"studentId", "S1"}, {"subjectId", "SUB-B"}, {"examId", "EX-FINAL"}, {"marksObtained", 39}}
    }));
    const auto report = fixture.service().generate("S1", "EX-FINAL", "TEST");
    check(report.at("result") == "Fail", "One subject below its passing mark makes the result fail");
    check(report.at("rank") == "-", "Failing students have no class rank");
}

void testCompetitionRanksAndTies() {
    Fixture fixture;
    nlohmann::json marks = nlohmann::json::array();
    const int scores[] = {95, 80, 80, 65};
    const char* ids[] = {"S1", "S2", "S3", "S4"};
    for (int i = 0; i < 4; ++i) {
        marks.push_back({{"studentId", ids[i]}, {"subjectId", "SUB-A"},
                         {"examId", "EX-FINAL"}, {"marksObtained", scores[i]}});
        marks.push_back({{"studentId", ids[i]}, {"subjectId", "SUB-B"},
                         {"examId", "EX-FINAL"}, {"marksObtained", scores[i]}});
    }
    fixture.setMarks(marks);
    const auto reports = fixture.service().generateClass("Grade 10-A", "EX-FINAL", "TEST");
    check(reports.size() == 4, "A generated class contains all students with marks");
    check(reports[0].at("rank") == "1", "Highest score has rank 1");
    check(reports[1].at("rank") == "2" && reports[2].at("rank") == "2", "Tied percentages share the same rank");
    check(reports[3].at("rank") == "4", "Competition ranking skips the next position after a tie");
}

void testEmptyMarks() {
    Fixture fixture;
    try {
        fixture.service().generate("EMPTY", "EX-FINAL", "TEST");
        check(false, "Generating with no marks is rejected");
    } catch (const app::ApiError& error) {
        check(error.status == 422, "No marks produces a clear 422 validation error");
    }
}

void testClassGenerationSkipsStudentsWithoutMarks() {
    Fixture fixture;
    fixture.setMarks(nlohmann::json::array({
        {{"studentId", "S1"}, {"subjectId", "SUB-A"}, {"examId", "EX-FINAL"}, {"marksObtained", 75}},
        {{"studentId", "S1"}, {"subjectId", "SUB-B"}, {"examId", "EX-FINAL"}, {"marksObtained", 75}}
    }));
    const auto reports = fixture.service().generateClass("Grade 10-A", "EX-FINAL", "TEST");
    check(reports.size() == 1, "Class generation creates reports only for students with marks");
    check(reports.front().at("studentId") == "S1", "Students without exam marks are skipped");
    check(fixture.service().reports().size() == 1, "Skipped students do not get empty report records");
}

void testWeightedOverallRequiresEveryExamAndSubject() {
    Fixture fixture;
    fixture.store().write("exams", nlohmann::json::array({
        {{"examId", "EX-UNIT"}, {"examName", "Unit Test"}, {"weightage", 20}},
        {{"examId", "EX-MID"}, {"examName", "Mid Term"}, {"weightage", 30}},
        {{"examId", "EX-FINAL"}, {"examName", "Final"}, {"weightage", 50}}
    }));
    nlohmann::json marks = nlohmann::json::array();
    for (const auto* examId : {"EX-UNIT", "EX-MID"}) {
        marks.push_back({{"studentId", "S1"}, {"subjectId", "SUB-A"},
                         {"examId", examId}, {"marksObtained", 80}});
        marks.push_back({{"studentId", "S1"}, {"subjectId", "SUB-B"},
                         {"examId", examId}, {"marksObtained", 80}});
    }
    fixture.setMarks(marks);
    try {
        fixture.service().generate("S1", "overall", "TEST");
        check(false, "Weighted overall rejects a missing weighted exam");
    } catch (const app::ApiError& error) {
        check(error.status == 422, "Missing weighted exam returns HTTP 422");
        check(std::string(error.what()).find("Weighted overall is not available until all exams have marks") !=
                  std::string::npos,
              "Missing weighted exam returns the clear availability message");
    }
    check(fixture.service().reports().empty(), "Incomplete weighted overall does not create a report");
}

void testWeightedOverallUsesConfiguredExamWeights() {
    Fixture fixture;
    fixture.store().write("exams", nlohmann::json::array({
        {{"examId", "EX-UNIT"}, {"examName", "Unit Test"}, {"weightage", 20}},
        {{"examId", "EX-MID"}, {"examName", "Mid Term"}, {"weightage", 30}},
        {{"examId", "EX-FINAL"}, {"examName", "Final"}, {"weightage", 50}}
    }));
    nlohmann::json marks = nlohmann::json::array();
    const int scores[] = {50, 80, 100};
    const char* examIds[] = {"EX-UNIT", "EX-MID", "EX-FINAL"};
    for (int exam = 0; exam < 3; ++exam) {
        for (const auto* subjectId : {"SUB-A", "SUB-B"}) {
            marks.push_back({{"studentId", "S1"}, {"subjectId", subjectId},
                             {"examId", examIds[exam]}, {"marksObtained", scores[exam]}});
        }
    }
    fixture.setMarks(marks);
    const auto report = fixture.service().generate("S1", "overall", "TEST");
    const double overallPercentage = report.at("percentage").get<double>();
    check(std::abs(overallPercentage - 84.0) < 0.001,
          "Weighted overall uses all configured exam weights (got " + std::to_string(overallPercentage) + "%)");
}

void testCleanupRemovesReportsWithoutMarksOnly() {
    Fixture fixture;
    fixture.setMarks(nlohmann::json::array({
        {{"studentId", "S1"}, {"subjectId", "SUB-A"}, {"examId", "EX-FINAL"}, {"marksObtained", 80}},
        {{"studentId", "S1"}, {"subjectId", "SUB-B"}, {"examId", "EX-FINAL"}, {"marksObtained", 80}}
    }));
    auto reports = nlohmann::json::array({
        {{"reportId", "S1-EX-FINAL"}, {"studentId", "S1"}, {"examId", "EX-FINAL"},
         {"className", "Grade 10-A"}, {"published", true}},
        {{"reportId", "S2-EX-FINAL"}, {"studentId", "S2"}, {"examId", "EX-FINAL"},
         {"className", "Grade 10-A"}, {"published", true}}
    });
    fixture.store().write("reports", reports);
    const auto marksBefore = fixture.store().read("marks");
    const auto removed = fixture.service().cleanupInvalidReports("TEST");
    const auto remaining = fixture.service().reports();
    check(removed == 1 && remaining.size() == 1, "Cleanup removes the report with no source marks");
    check(remaining.front().at("studentId") == "S1", "Report backed by marks remains");
    check(fixture.store().read("marks") == marksBefore, "Cleanup never deletes marks");
}

}

int main() {
    testTotalsAndPercentages();
    testGradeBoundaries();
    testFailInOneSubject();
    testCompetitionRanksAndTies();
    testEmptyMarks();
    testClassGenerationSkipsStudentsWithoutMarks();
    testWeightedOverallRequiresEveryExamAndSubject();
    testWeightedOverallUsesConfiguredExamWeights();
    testCleanupRemovesReportsWithoutMarksOnly();
    std::cout << "\n" << (checks - failures) << "/" << checks << " checks passed.\n";
    return failures == 0 ? 0 : 1;
}

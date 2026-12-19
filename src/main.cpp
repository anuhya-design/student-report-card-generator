#include "auth_service.hpp"
#include "config.hpp"
#include "data_store.hpp"
#include "logger.hpp"
#include "report_service.hpp"
#include "routes.hpp"
#include <algorithm>
#include <iostream>
#include <vector>

int main(int argc, char* argv[]) {
    try {
        const std::filesystem::path executable = argc > 0 ? argv[0] : "student_report_card";
        auto config = app::Config::load(executable, std::filesystem::current_path());
        app::Logger logger(config.logDirectory / "app.log");
        app::DataStore store(config.dataDirectory, logger);
        store.seed();
        app::AuthService auth(store);
        app::ReportService reports(store);
        const auto cleanedReports = reports.cleanupInvalidReports("SYSTEM");
        if (cleanedReports > 0) {
            logger.info("Removed " + std::to_string(cleanedReports) +
                        " report(s) that no longer have complete source marks.");
        }
        {
            const auto classes = store.read("classes");
            const auto exams = store.read("exams");
            for (const auto& classRow : classes) {
                const auto className = classRow.at("className").get<std::string>();
                std::vector<std::string> assessments = {"overall"};
                for (const auto& exam : exams) assessments.push_back(exam.at("examId").get<std::string>());
                for (const auto& assessment : assessments) {
                    const auto existing = store.read("reports");
                    const bool alreadyGenerated = std::any_of(existing.begin(), existing.end(),
                        [&className, &assessment](const nlohmann::json& report) {
                            return report.value("className", "") == className &&
                                report.value("examId", "") == assessment;
                        });
                    if (!alreadyGenerated) {
                        try {
                            reports.generateClass(className, assessment, "SYSTEM");
                        } catch (const app::ApiError& error) {
                            if (error.status != 422) throw;
                            logger.warning("Skipping first-run reports for " + className + " / " +
                                           assessment + ": " + error.what());
                        }
                    }
                }
            }
        }
        app::Routes routes(config, store, auth, reports, logger);

        httplib::Server server;
        server.set_payload_max_length(2 * 1024 * 1024);
        server.set_read_timeout(10, 0);
        server.set_write_timeout(30, 0);
        routes.registerHandlers(server);
        logger.info("Starting web server on 0.0.0.0:" + std::to_string(config.port));
        std::cout << "Student Report Card Generator is listening on 0.0.0.0:"
                  << config.port << std::endl;
        if (!server.listen("0.0.0.0", config.port)) {
            throw std::runtime_error("Unable to listen on 0.0.0.0:" + std::to_string(config.port));
        }
    } catch (const std::exception& error) {
        std::cerr << "Startup error: " << error.what() << '\n';
        return 1;
    }
    return 0;
}

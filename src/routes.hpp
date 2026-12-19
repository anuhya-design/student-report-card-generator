#pragma once

#include "auth_service.hpp"
#include "config.hpp"
#include "data_store.hpp"
#include "logger.hpp"
#include "report_service.hpp"
#include <httplib.h>
#include <functional>

namespace app {

class Routes {
public:
    Routes(Config& config, DataStore& store, AuthService& auth,
           ReportService& reports, Logger& logger);
    void registerHandlers(httplib::Server& server);

private:
    template <typename Action>
    void guard(httplib::Response& response, Action action) {
        try {
            action();
        } catch (const ApiError& error) {
            response.status = error.status;
            response.set_content(nlohmann::json{{"error", error.what()}}.dump(), "application/json");
        } catch (const nlohmann::json::exception& error) {
            response.status = 400;
            response.set_content(nlohmann::json{{"error", std::string("Invalid request: ") + error.what()}}.dump(),
                                 "application/json");
        } catch (const std::invalid_argument& error) {
            response.status = 400;
            response.set_content(nlohmann::json{{"error", error.what()}}.dump(), "application/json");
        } catch (const std::exception& error) {
            logger_.error(error.what());
            response.status = 500;
            response.set_content(nlohmann::json{{"error", "The request could not be completed."}}.dump(),
                                 "application/json");
        }
    }

    AuthSession session(const httplib::Request& request) const;
    void requireRole(const AuthSession& session, const std::vector<std::string>& roles) const;
    Config& config_;
    DataStore& store_;
    AuthService& auth_;
    ReportService& reports_;
    Logger& logger_;
};

}

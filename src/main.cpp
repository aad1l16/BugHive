#include <iostream>
#include "httplib.h"
#include "json.hpp"
#include "structs.h"

int main() {
    httplib::Server svr;

    svr.Get("/health", [](const httplib::Request&, httplib::Response& res) {
        nlohmann::json payload = {
            {"status", "ok"},
            {"project", "BugHive"}
        };
        res.set_content(payload.dump(), "application/json");
    });

    std::cout << "BugHive server listening on port 8080\n";
    svr.listen("0.0.0.0", 8080);
    return 0;
}
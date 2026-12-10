#ifdef _WIN32
    #ifndef _WIN32_WINNT
        #define _WIN32_WINNT 0x0A00
    #endif
    #define WIN32_LEAN_AND_MEAN
    #define NOMINMAX
#endif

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
#ifdef _WIN32
    #ifndef WIN32_LEAN_AND_MEAN
        #define WIN32_LEAN_AND_MEAN
    #endif
#endif

#include "httplib.h"
#include "json.hpp"
#include "storage_engine.h"
#include "structs.h"

#include <chrono>
#include <csignal>
#include <cstring>
#include <iostream>
#include <mutex>
#include <string>
#include <vector>

using json = nlohmann::json;

struct AppState {
    StorageEngine engine;
    std::vector<UserRecord> users;
    std::vector<TicketRecord> tickets;
    std::vector<CommentRecord> comments;
    ConfigRecord config{};
    std::mutex mtx;

    explicit AppState(const std::string& dir) : engine(dir) {}
};

static httplib::Server* global_svr = nullptr;

void handleSignal(int) {
    if (global_svr) {
        global_svr->stop();
    }
}

uint64_t nowSeconds() {
    return static_cast<uint64_t>(
        std::chrono::duration_cast<std::chrono::seconds>(
            std::chrono::system_clock::now().time_since_epoch()
        ).count()
    );
}

void recordLog(AppState& state, uint8_t action, uint32_t actor_id, uint32_t target_id, const std::string& msg) {
    LogEntry entry{};
    entry.timestamp = nowSeconds();
    entry.action_type = action;
    entry.actor_id = actor_id;
    entry.target_id = target_id;
    std::strncpy(entry.summary, msg.c_str(), sizeof(entry.summary) - 1);
    state.engine.appendLog(entry);
}

json userToJson(const UserRecord& u) {
    return {
        {"user_id", u.user_id},
        {"username", std::string(u.username)},
        {"is_admin", u.is_admin},
        {"bounty_score", u.bounty_score}
    };
}

json ticketToJson(const TicketRecord& t) {
    return {
        {"ticket_id", t.ticket_id},
        {"reporter_id", t.reporter_id},
        {"module_id", t.module_id},
        {"title", std::string(t.title)},
        {"severity", t.severity},
        {"status", t.status},
        {"bounty", t.bounty},
        {"created_at", t.created_at},
        {"updated_at", t.updated_at}
    };
}

json commentToJson(const CommentRecord& c) {
    return {
        {"comment_id", c.comment_id},
        {"ticket_id", c.ticket_id},
        {"author_id", c.author_id},
        {"body", std::string(c.body)},
        {"created_at", c.created_at}
    };
}

int main() {
    AppState state("data");
    state.engine.loadFromDisk(state.users, state.tickets, state.comments, state.config);

    size_t active_tickets = 0;
    for (const auto& t : state.tickets) {
        if (t.status != TICKET_DELETED) {
            active_tickets++;
        }
    }

    std::cout << "BugHive loaded: " << state.users.size() << " users, "
              << active_tickets << " tickets, "
              << state.comments.size() << " comments\n";

    httplib::Server svr;
    global_svr = &svr;
    std::signal(SIGINT, handleSignal);
    std::signal(SIGTERM, handleSignal);

    svr.Get("/api/health", [](const httplib::Request&, httplib::Response& res) {
        res.set_content(json{{"status", "ok"}}.dump(), "application/json");
    });

    svr.Get("/api/users", [&](const httplib::Request&, httplib::Response& res) {
        std::lock_guard<std::mutex> lock(state.mtx);
        json arr = json::array();
        for (const auto& u : state.users) {
            if (u.is_deleted == USER_ACTIVE) {
                arr.push_back(userToJson(u));
            }
        }
        res.set_content(arr.dump(), "application/json");
    });

    svr.Post("/api/users", [&](const httplib::Request& req, httplib::Response& res) {
        auto body = json::parse(req.body, nullptr, false);
        if (body.is_discarded() || !body.contains("username") || !body.contains("password_hash")) {
            res.status = 400;
            res.set_content(json{{"error", "Invalid payload"}}.dump(), "application/json");
            return;
        }

        std::lock_guard<std::mutex> lock(state.mtx);
        UserRecord u{};
        std::string uname = body["username"].get<std::string>();
        std::string phash = body["password_hash"].get<std::string>();
        std::strncpy(u.username, uname.c_str(), sizeof(u.username) - 1);
        std::strncpy(u.password_hash, phash.c_str(), sizeof(u.password_hash) - 1);
        u.is_admin = body.value("is_admin", 0);
        u.is_deleted = USER_ACTIVE;
        u.window_start = nowSeconds();

        uint32_t id = state.engine.appendUser(u);
        if (id == 0) {
            res.status = 500;
            res.set_content(json{{"error", "Storage write failed"}}.dump(), "application/json");
            return;
        }

        state.users.push_back(u);
        recordLog(state, 1, id, id, "Created user " + uname);
        res.status = 201;
        res.set_content(userToJson(u).dump(), "application/json");
    });

    svr.Delete(R"(/api/users/(\d+))", [&](const httplib::Request& req, httplib::Response& res) {
        uint32_t id = static_cast<uint32_t>(std::stoul(req.matches[1]));
        std::lock_guard<std::mutex> lock(state.mtx);

        if (id < 1 || id > state.users.size() || state.users[id - 1].is_deleted == USER_DELETED) {
            res.status = 404;
            res.set_content(json{{"error", "User not found"}}.dump(), "application/json");
            return;
        }

        state.users[id - 1].is_deleted = USER_DELETED;
        if (!state.engine.updateUser(state.users[id - 1])) {
            res.status = 500;
            res.set_content(json{{"error", "Failed to update storage"}}.dump(), "application/json");
            return;
        }

        recordLog(state, 2, id, id, "Soft-deleted user " + std::to_string(id));
        res.set_content(json{{"deleted", id}}.dump(), "application/json");
    });

    svr.Get("/api/tickets", [&](const httplib::Request&, httplib::Response& res) {
        std::lock_guard<std::mutex> lock(state.mtx);
        json arr = json::array();
        for (const auto& t : state.tickets) {
            if (t.status != TICKET_DELETED) {
                arr.push_back(ticketToJson(t));
            }
        }
        res.set_content(arr.dump(), "application/json");
    });

    svr.Post("/api/tickets", [&](const httplib::Request& req, httplib::Response& res) {
        auto body = json::parse(req.body, nullptr, false);
        if (body.is_discarded() || !body.contains("reporter_id") || !body.contains("title")) {
            res.status = 400;
            res.set_content(json{{"error", "Invalid payload"}}.dump(), "application/json");
            return;
        }

        std::lock_guard<std::mutex> lock(state.mtx);
        if (state.config.board_locked) {
            res.status = 403;
            res.set_content(json{{"error", "Board is locked"}}.dump(), "application/json");
            return;
        }

        TicketRecord t{};
        t.reporter_id = body["reporter_id"].get<uint32_t>();
        t.module_id = body.value("module_id", 1u);
        std::string title = body["title"].get<std::string>();
        std::strncpy(t.title, title.c_str(), sizeof(t.title) - 1);
        t.severity = body.value("severity", 1);
        t.status = TICKET_OPEN;
        unsigned int fallback_bounty = state.config.default_bounty;
        t.bounty = body.value("bounty", fallback_bounty);
        t.created_at = nowSeconds();
        t.updated_at = t.created_at;
        std::memset(t.blocker_ids, -1, sizeof(t.blocker_ids));

        uint32_t id = state.engine.appendTicket(t);
        if (id == 0) {
            res.status = 500;
            res.set_content(json{{"error", "Storage write failed"}}.dump(), "application/json");
            return;
        }

        state.tickets.push_back(t);
        recordLog(state, 3, t.reporter_id, id, "Created ticket #" + std::to_string(id));
        res.status = 201;
        res.set_content(ticketToJson(t).dump(), "application/json");
    });

    svr.Put(R"(/api/tickets/(\d+))", [&](const httplib::Request& req, httplib::Response& res) {
        uint32_t id = static_cast<uint32_t>(std::stoul(req.matches[1]));
        auto body = json::parse(req.body, nullptr, false);
        if (body.is_discarded()) {
            res.status = 400;
            res.set_content(json{{"error", "Invalid JSON"}}.dump(), "application/json");
            return;
        }

        std::lock_guard<std::mutex> lock(state.mtx);
        if (id < 1 || id > state.tickets.size() || state.tickets[id - 1].status == TICKET_DELETED) {
            res.status = 404;
            res.set_content(json{{"error", "Ticket not found"}}.dump(), "application/json");
            return;
        }

        TicketRecord& t = state.tickets[id - 1];
        if (body.contains("status")) t.status = body["status"].get<uint8_t>();
        if (body.contains("severity")) t.severity = body["severity"].get<uint8_t>();
        if (body.contains("bounty")) t.bounty = body["bounty"].get<uint32_t>();
        if (body.contains("title")) {
            std::memset(t.title, 0, sizeof(t.title));
            std::string title = body["title"].get<std::string>();
            std::strncpy(t.title, title.c_str(), sizeof(t.title) - 1);
        }
        t.updated_at = nowSeconds();

        if (!state.engine.updateTicket(t)) {
            res.status = 500;
            res.set_content(json{{"error", "Failed to update storage"}}.dump(), "application/json");
            return;
        }

        recordLog(state, 4, t.reporter_id, id, "Updated ticket #" + std::to_string(id));
        res.set_content(ticketToJson(t).dump(), "application/json");
    });

    svr.Delete(R"(/api/tickets/(\d+))", [&](const httplib::Request& req, httplib::Response& res) {
        uint32_t id = static_cast<uint32_t>(std::stoul(req.matches[1]));
        std::lock_guard<std::mutex> lock(state.mtx);

        if (id < 1 || id > state.tickets.size() || state.tickets[id - 1].status == TICKET_DELETED) {
            res.status = 404;
            res.set_content(json{{"error", "Ticket not found"}}.dump(), "application/json");
            return;
        }

        state.tickets[id - 1].status = TICKET_DELETED;
        state.tickets[id - 1].updated_at = nowSeconds();
        if (!state.engine.updateTicket(state.tickets[id - 1])) {
            res.status = 500;
            res.set_content(json{{"error", "Failed to update storage"}}.dump(), "application/json");
            return;
        }

        recordLog(state, 5, state.tickets[id - 1].reporter_id, id, "Deleted ticket #" + std::to_string(id));
        res.set_content(json{{"deleted", id}}.dump(), "application/json");
    });

    svr.Get(R"(/api/tickets/(\d+)/comments)", [&](const httplib::Request& req, httplib::Response& res) {
        uint32_t ticket_id = static_cast<uint32_t>(std::stoul(req.matches[1]));
        std::lock_guard<std::mutex> lock(state.mtx);

        json arr = json::array();
        for (const auto& c : state.comments) {
            if (c.ticket_id == ticket_id) {
                arr.push_back(commentToJson(c));
            }
        }
        res.set_content(arr.dump(), "application/json");
    });

    svr.Post(R"(/api/tickets/(\d+)/comments)", [&](const httplib::Request& req, httplib::Response& res) {
        uint32_t ticket_id = static_cast<uint32_t>(std::stoul(req.matches[1]));
        auto body = json::parse(req.body, nullptr, false);
        if (body.is_discarded() || !body.contains("author_id") || !body.contains("body")) {
            res.status = 400;
            res.set_content(json{{"error", "Invalid payload"}}.dump(), "application/json");
            return;
        }

        std::lock_guard<std::mutex> lock(state.mtx);
        if (ticket_id < 1 || ticket_id > state.tickets.size() || state.tickets[ticket_id - 1].status == TICKET_DELETED) {
            res.status = 404;
            res.set_content(json{{"error", "Ticket not found"}}.dump(), "application/json");
            return;
        }

        CommentRecord c{};
        c.ticket_id = ticket_id;
        c.author_id = body["author_id"].get<uint32_t>();
        std::string text = body["body"].get<std::string>();
        std::strncpy(c.body, text.c_str(), sizeof(c.body) - 1);
        c.created_at = nowSeconds();

        uint32_t id = state.engine.appendComment(c);
        if (id == 0) {
            res.status = 500;
            res.set_content(json{{"error", "Storage write failed"}}.dump(), "application/json");
            return;
        }

        state.comments.push_back(c);
        recordLog(state, 6, c.author_id, ticket_id, "Commented on ticket #" + std::to_string(ticket_id));
        res.status = 201;
        res.set_content(commentToJson(c).dump(), "application/json");
    });

    svr.Get("/api/logs", [&](const httplib::Request&, httplib::Response& res) {
        std::lock_guard<std::mutex> lock(state.mtx);
        auto logs = state.engine.readAllLogs();
        json arr = json::array();
        for (const auto& l : logs) {
            arr.push_back({
                {"timestamp", l.timestamp},
                {"action_type", l.action_type},
                {"actor_id", l.actor_id},
                {"target_id", l.target_id},
                {"summary", std::string(l.summary)}
            });
        }
        res.set_content(arr.dump(), "application/json");
    });

    std::cout << "Listening on http://0.0.0.0:8080\n";
    svr.listen("0.0.0.0", 8080);
    return 0;
}
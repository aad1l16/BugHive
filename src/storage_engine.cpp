#include "storage_engine.h"
#include <cstring>
#include <filesystem>

namespace fs = std::filesystem;

static constexpr uint64_t INITIAL_MAX_USERS = 2000;
static constexpr uint64_t INITIAL_MAX_TICKETS = 10000;

StorageEngine::StorageEngine(const std::string& dir) : 
    data_dir(dir),
    main_path((fs::path(dir) / "bughive.bin").string()),
    log_path((fs::path(dir) / "triage.log").string()),
    index_path((fs::path(dir) / "index.bin").string()),
    config_path((fs::path(dir) / "config.bin").string()) {
        fs::create_directories(data_dir);
        std::memset(&header, 0, sizeof(FileHeader));

        if(!fs::exists(main_path) || fs::file_size(main_path) < sizeof(FileHeader)){
            initMainFile();
        }
        else{
            std::ifstream in(main_path, std::ios::binary);
            in.read(reinterpret_cast<char*>(&header), sizeof(FileHeader));
        }

        if(!fs::exists(config_path) || fs::file_size(config_path) < sizeof(ConfigRecord)){
            initConfigFile();
        }

        if(!fs::exists(log_path)){
            std::ofstream(log_path, std::ios::binary).close();
        }

        if(!fs::exists(index_path)){
            std::ofstream(index_path, std::ios::binary).close();
        }
    }

void StorageEngine::initMainFile() {
    std::memset(&header, 0, sizeof(FileHeader));
    std::memcpy(&header.magic, "BGHV", 4);
    header.version = 1;
    header.user_count = 0;
    header.ticket_count = 0;
    header.comment_count = 0;

    header.user_offset = sizeof(FileHeader);
    header.ticket_offset = header.user_offset + INITIAL_MAX_USERS * sizeof(UserRecord);
    header.comment_offset = header.ticket_offset + INITIAL_MAX_TICKETS * sizeof(TicketRecord);

    std::ofstream out(main_path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(&header), sizeof(FileHeader));    
    out.flush();
}

void StorageEngine::initConfigFile() {
    ConfigRecord cfg{};
    cfg.tickets_per_window = 10;
    cfg.window_hours = 4;
    cfg.max_open_tickets = 150;
    cfg.default_bounty = 50;
    cfg.max_dependency_depth = 6;
    cfg.compress_logs = 1;
    cfg.history_checkpoint_sec = 60;
    cfg.board_locked = 0;
    saveConfig(cfg);
}

void StorageEngine::flushHeader() {
    std::fstream fs_io(main_path, std::ios::binary | std::ios::in | std::ios::out);
    fs_io.seekp(0, std::ios::beg);
    fs_io.write(reinterpret_cast<const char*>(&header), sizeof(FileHeader));
    fs_io.flush();
}

void StorageEngine::saveConfig(const ConfigRecord& config) {
    std::ofstream out(config_path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(&config), sizeof(ConfigRecord));
    out.flush();
}

ConfigRecord StorageEngine::loadConfig() {
    ConfigRecord cfg{};
    std::ifstream in(config_path, std::ios::binary);
    in.read(reinterpret_cast<char*>(&cfg), sizeof(ConfigRecord));
    in.close();
    return cfg;
}

void StorageEngine::loadFromDisk(std::vector<UserRecord>& users, std::vector<TicketRecord>& tickets, std::vector<CommentRecord>& comments, ConfigRecord& config) {
    users.clear();
    tickets.clear();
    comments.clear();

    std::ifstream in(main_path, std::ios::binary);
    in.read(reinterpret_cast<char*>(&header), sizeof(header));

    users.resize(header.user_count);
    for(uint32_t i = 0; i < header.user_count; i++){
        in.seekg(header.user_offset + static_cast<uint64_t>(i) * sizeof(UserRecord), std::ios::beg);
        in.read(reinterpret_cast<char*>(&users[i]), sizeof(UserRecord));
    }

    tickets.resize(header.ticket_count);
    for(uint32_t i = 0; i < header.ticket_count; i++){
        in.seekg(header.ticket_offset + static_cast<uint64_t>(i) * sizeof(TicketRecord), std::ios::beg);
        in.read(reinterpret_cast<char*>(&tickets[i]), sizeof(TicketRecord));
    }

    comments.resize(header.comment_count);
    for(uint32_t i = 0; i < header.comment_count; i++){
        in.seekg(header.comment_offset + static_cast<uint64_t>(i) * sizeof(CommentRecord), std::ios::beg);
        in.read(reinterpret_cast<char*>(&comments[i]), sizeof(CommentRecord));
    }

    config = loadConfig();
}

bool StorageEngine::resizeStorage(uint32_t new_max_users, uint64_t new_max_tickets) {
    if(new_max_users < header.user_count || new_max_tickets < header.ticket_count) return false;

    std::vector<UserRecord> users;
    std::vector<TicketRecord> tickets;
    std::vector<CommentRecord> comments;
    ConfigRecord cfg{};

    loadFromDisk(users, tickets, comments, cfg);

    header.user_offset = sizeof(FileHeader);
    header.ticket_offset = header.user_offset + static_cast<uint64_t>(new_max_users) * sizeof(UserRecord);
    header.comment_offset = header.ticket_offset + new_max_tickets * sizeof(TicketRecord);
    
    std::string tmp_path = main_path + ".tmp";
    
    {
        std::ofstream out(tmp_path, std::ios::binary | std::ios::trunc);
        if(!out.is_open()) return false;
        out.seekp(0, std::ios::beg);
        out.write(reinterpret_cast<const char*>(&header), sizeof(FileHeader));
        for(size_t i = 0; i < users.size(); i++){
            out.seekp(header.user_offset + static_cast<uint64_t>(i) * sizeof(UserRecord), std::ios::beg);
            out.write(reinterpret_cast<const char*>(&users[i]), sizeof(UserRecord));
        }
        for(size_t i = 0; i < tickets.size(); i++){
            out.seekp(header.ticket_offset + static_cast<uint64_t>(i) * sizeof(TicketRecord), std::ios::beg);
            out.write(reinterpret_cast<const char*>(&tickets[i]), sizeof(TicketRecord));
        }
        for(size_t i = 0; i < comments.size()  ; i++){
            out.seekp(header.comment_offset + static_cast<uint64_t>(i) * sizeof(CommentRecord), std::ios::beg);
            out.write(reinterpret_cast<const char*>(&comments[i]), sizeof(CommentRecord));
        }
        out.flush();
        if(!out.good()) return false;
    }

    std::error_code ec;
    fs::remove(main_path, ec);
    fs::rename(tmp_path, main_path, ec);
    return !ec;
}
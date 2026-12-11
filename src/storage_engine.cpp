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
    fs::rename(tmp_path, main_path, ec);
    if (ec) {
        ec.clear();
        fs::remove(main_path, ec);
        fs::rename(tmp_path, main_path, ec);
    }
    return !ec;
}

uint32_t StorageEngine::appendUser(UserRecord& user) {
    uint64_t capacity = (header.ticket_offset - header.user_offset) / sizeof(UserRecord);

    if(header.user_count >= capacity){
        uint64_t ticket_cap = (header.comment_offset - header.ticket_offset) / sizeof(TicketRecord);

        if(!resizeStorage(static_cast<uint32_t>(capacity * 2), ticket_cap)){
            return 0;
        }
    }

    user.user_id = header.user_count + 1;

    uint64_t pos = header.user_offset + static_cast<uint64_t>(header.user_count) * sizeof(UserRecord);

    std::fstream fs_io(main_path, std::ios::binary | std::ios::in | std::ios::out);

    fs_io.seekp(pos, std::ios::beg);
    fs_io.write(reinterpret_cast<const char*>(&user), sizeof(UserRecord));
    fs_io.flush();

    if (!fs_io.good()) return 0;

    header.user_count++;

    flushHeader();

    return user.user_id;
}

bool StorageEngine::updateUser(const UserRecord& user) {
    if(user.user_id < 1 || user.user_id > header.user_count) return false;

    uint64_t pos = header.user_offset + static_cast<uint64_t>(user.user_id - 1) * sizeof(UserRecord);

    std::fstream fs_io(main_path, std::ios::binary | std::ios::in | std::ios::out);

    fs_io.seekp(pos, std::ios::beg);
    fs_io.write(reinterpret_cast<const char*>(&user), sizeof(UserRecord));
    fs_io.flush();

    return fs_io.good();
}

bool StorageEngine::readUser(uint32_t user_id, UserRecord& out) {
    if(user_id < 1 || user_id > header.user_count) return false;

    uint64_t pos = header.user_offset + static_cast<uint64_t>(user_id - 1) * sizeof(UserRecord);

    std::ifstream in(main_path, std::ios::binary);

    in.seekg(pos, std::ios::beg);
    in.read(reinterpret_cast<char*>(&out), sizeof(UserRecord));

    return in.good();
}

uint32_t StorageEngine::appendTicket(TicketRecord& ticket) {
    uint64_t capacity = (header.comment_offset - header.ticket_offset) / sizeof(TicketRecord);

    if(header.ticket_count >= capacity){
        uint64_t user_cap = (header.ticket_offset - header.user_offset) / sizeof(UserRecord);

        if(!resizeStorage(static_cast<uint32_t>(user_cap), capacity * 2)){
            return 0;
        }
    }

    ticket.ticket_id = header.ticket_count + 1;

    uint64_t pos = header.ticket_offset + static_cast<uint64_t>(header.ticket_count) * sizeof(TicketRecord);

    std::fstream fs_io(main_path, std::ios::binary | std::ios::in | std::ios::out);

    fs_io.seekp(pos, std::ios::beg);
    fs_io.write(reinterpret_cast<const char*>(&ticket), sizeof(TicketRecord));
    fs_io.flush();

    if (!fs_io.good()) return 0;

    header.ticket_count++;

    flushHeader();

    return ticket.ticket_id;
}

bool StorageEngine::updateTicket(const TicketRecord& ticket) {
    if(ticket.ticket_id < 1 || ticket.ticket_id > header.ticket_count) return false;

    uint64_t pos = header.ticket_offset + static_cast<uint64_t>(ticket.ticket_id - 1) * sizeof(TicketRecord);

    std::fstream fs_io(main_path, std::ios::binary | std::ios::in | std::ios::out);

    fs_io.seekp(pos, std::ios::beg);
    fs_io.write(reinterpret_cast<const char*>(&ticket), sizeof(TicketRecord));
    fs_io.flush();

    return fs_io.good();
}

bool StorageEngine::readTicket(uint32_t ticket_id, TicketRecord& out) {
    if(ticket_id < 1 || ticket_id > header.ticket_count) return false;

    uint64_t pos = header.ticket_offset + static_cast<uint64_t>(ticket_id - 1) * sizeof(TicketRecord);

    std::ifstream in(main_path, std::ios::binary);

    in.seekg(pos, std::ios::beg);
    in.read(reinterpret_cast<char*>(&out), sizeof(TicketRecord));

    return in.good();
}

uint32_t StorageEngine::appendComment(CommentRecord& comment) {
    comment.comment_id = header.comment_count + 1;

    uint64_t pos = header.comment_offset + static_cast<uint64_t>(header.comment_count) * sizeof(CommentRecord);

    std::fstream fs_io(main_path, std::ios::binary | std::ios::in | std::ios::out);

    fs_io.seekp(pos, std::ios::beg);
    fs_io.write(reinterpret_cast<const char*>(&comment), sizeof(CommentRecord));
    fs_io.flush();

    if (!fs_io.good()) return 0;

    header.comment_count++;

    flushHeader();

    return comment.comment_id;
}

bool StorageEngine::readComment(uint32_t comment_id, CommentRecord& out) {
    if(comment_id < 1 || comment_id > header.comment_count) return false;

    uint64_t pos = header.comment_offset + static_cast<uint64_t>(comment_id - 1) * sizeof(CommentRecord);

    std::ifstream in(main_path, std::ios::binary);

    in.seekg(pos, std::ios::beg);
    in.read(reinterpret_cast<char*>(&out), sizeof(CommentRecord));

    return in.good();
}

void StorageEngine::appendLog(const LogEntry& log) {
    std::ofstream out(log_path, std::ios::binary | std::ios::app);

    out.write(reinterpret_cast<const char*>(&log), sizeof(LogEntry));
    out.flush();
}

std::vector<LogEntry> StorageEngine::readAllLogs() {
    std::vector<LogEntry> logs;
    LogEntry entry{};

    std::ifstream in(log_path, std::ios::binary);

    while(in.read(reinterpret_cast<char*>(&entry), sizeof(LogEntry))){
        logs.push_back(entry);
    }

    return logs;
}

void StorageEngine::writeIndex(const IndexEntry& entry) {
    if(entry.id < 1) return;

    uint64_t pos = static_cast<uint64_t>(entry.id - 1) * sizeof(IndexEntry);

    std::fstream fs_io(index_path, std::ios::binary | std::ios::in | std::ios::out);

    if (!fs_io.is_open()) {
        fs_io.open(index_path, std::ios::binary | std::ios::out);
    }

    fs_io.seekp(pos, std::ios::beg);
    fs_io.write(reinterpret_cast<const char*>(&entry), sizeof(IndexEntry));
    fs_io.flush();
}

bool StorageEngine::readIndex(uint32_t id, IndexEntry& out) {
    if(id < 1) return false;
    uint64_t pos = static_cast<uint64_t>(id - 1) * sizeof(IndexEntry);
    if(!fs::exists(index_path) || pos + sizeof(IndexEntry) > fs::file_size(index_path)) return false;

    std::ifstream in(index_path, std::ios::binary);

    in.seekg(pos, std::ios::beg);
    in.read(reinterpret_cast<char*>(&out), sizeof(IndexEntry));

    return in.good() && out.id == id;
}
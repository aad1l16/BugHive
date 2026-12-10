#pragma once
#include <string>
#include <vector>
#include <fstream>
#include "structs.h"

class StorageEngine {
private:
    std::string data_dir;
    std::string main_path;
    std::string log_path;
    std::string index_path;
    std::string config_path;
    
    FileHeader header;

    void initMainFile();
    void initConfigFile();
    void flushHeader();

public:
    explicit StorageEngine(const std::string& dir = "data");

    void loadFromDisk(
        std::vector<UserRecord>& users,
        std::vector<TicketRecord>& tickets,
        std::vector<CommentRecord>& comments,
        ConfigRecord& config
    );

    uint32_t appendUser(UserRecord& user);
    bool updateUser(const UserRecord& user);
    bool readUser(uint32_t user_id, UserRecord& out);

    uint32_t appendTicket(TicketRecord& ticket);
    bool updateTicket(const TicketRecord& ticket);
    bool readTicket(uint32_t ticket_id, TicketRecord& out);

    uint32_t appendComment(CommentRecord& comment);
    bool readComment(uint32_t comment_id, CommentRecord& out);

    void appendLog(const LogEntry& entry);
    std::vector<LogEntry> readAllLogs();

    void writeIndex(const IndexEntry& entry);
    bool readIndex(uint32_t id, IndexEntry& out);

    void saveConfig(const ConfigRecord& config);
    ConfigRecord loadConfig();

    const FileHeader& getHeader() const { return header; }

    bool resizeStorage(uint32_t new_max_users, uint64_t new_max_tickets);
}; 
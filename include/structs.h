#pragma once
#include <cstdint>

#if defined(__GNUC__) || defined(__clang__)
    #define PACKED __attribute__((packed))
#else
    #define PACKED
#endif

#pragma pack(push, 1)

enum UserStatus : uint8_t { USER_ACTIVE = 0, USER_DELETED = 1 };
enum TicketStatus : uint8_t { TICKET_OPEN = 0, TICKET_IN_PROGRESS = 1, TICKET_RESOLVED = 2, TICKET_DELETED = 3 };

struct FileHeader {
    char magic[4];
    uint16_t version;
    uint32_t user_count;
    uint32_t ticket_count;
    uint32_t comment_count;
    uint64_t user_offset;
    uint64_t ticket_offset;
    uint64_t comment_offset;
    uint8_t reserved[22];
} PACKED;

struct UserRecord {
    uint32_t user_id;
    char username[24];
    char password_hash[32];
    uint8_t is_admin;
    uint8_t is_deleted;
    uint32_t bounty_score;
    uint16_t tickets_in_window;
    uint64_t window_start;
    uint8_t reserved[20];
} PACKED;

struct TicketRecord {
    uint32_t ticket_id;
    uint32_t reporter_id;
    uint32_t module_id;
    char title[48];
    uint8_t severity;
    uint8_t status;
    uint32_t bounty;
    int32_t blocker_ids[4];
    uint64_t created_at;
    uint64_t updated_at;
    uint64_t log_offset;
    uint32_t log_size;
    uint8_t reserved[18];
} PACKED;

struct CommentRecord {
    uint32_t comment_id;
    uint32_t ticket_id;
    uint32_t author_id;
    char body[228];
    uint64_t created_at;
    uint8_t reserved[8];
} PACKED;

struct LogEntry {
    uint64_t timestamp;
    uint8_t action_type;
    uint32_t actor_id;
    uint32_t target_id;
    char summary[47];
} PACKED;

struct IndexEntry {
    uint32_t id;
    uint64_t byte_offset;
    uint32_t byte_length;
} PACKED;

struct ConfigRecord {
    uint32_t tickets_per_window;
    uint32_t window_hours;
    uint32_t max_open_tickets;
    uint32_t default_bounty;
    uint32_t max_dependency_depth;
    uint8_t compress_logs;
    uint32_t history_checkpoint_sec;
    uint8_t board_locked;
    uint8_t reserved[38];
} PACKED;

#pragma pack(pop)

static_assert(sizeof(FileHeader) == 64, "FileHeader must be 64 bytes");
static_assert(sizeof(UserRecord) == 96, "UserRecord must be 96 bytes");
static_assert(sizeof(TicketRecord) == 128, "TicketRecord must be 128 bytes");
static_assert(sizeof(CommentRecord) == 256, "CommentRecord must be 256 bytes");
static_assert(sizeof(LogEntry) == 64, "LogEntry must be 64 bytes");
static_assert(sizeof(IndexEntry) == 16, "IndexEntry must be 16 bytes");
static_assert(sizeof(ConfigRecord) == 64, "ConfigRecord must be 64 bytes");
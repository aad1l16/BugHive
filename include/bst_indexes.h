#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <map>
#include <set>
#include <unordered_map>
#include <cctype>
#include <algorithm>
#include "structs.h"

struct LeaderboardEntry {
    uint32_t bounty_score;
    uint32_t user_id;
    std::string username;

    bool operator<(const LeaderboardEntry& other) const {
        if(bounty_score != other.bounty_score){
            return bounty_score > other.bounty_score;
        }
        return user_id < other.user_id;
    }
};

class BstIndexes {
private:
    std::map<std::string, std::set<uint32_t>> title_index;
    std::unordered_map<uint32_t, std::string> id_to_lower_title;

    std::set<LeaderboardEntry> leaderboard;
    std::unordered_map<uint32_t, LeaderboardEntry> user_lookup;

    static std::string toLower(const std::string& s) {
        // Return lowercase copy of s using std::tolower(static_cast<unsigned char>(c))
        std::string temp;
        temp.reserve(s.size());
        for(char c : s){
            temp.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
        return temp;
    }

public:
    void indexTicket(const TicketRecord& t) {
        removeTicket(t.ticket_id);
        if (t.status == TICKET_DELETED) return;

        std::string key = toLower(t.title);

        title_index[key].insert(t.ticket_id);

        id_to_lower_title[t.ticket_id] = key;
    }

    void removeTicket(uint32_t ticket_id) {
        auto it = id_to_lower_title.find(ticket_id);

        if(it == id_to_lower_title.end()) return;

        auto map_it = title_index.find(it->second);

        if (map_it != title_index.end()) {
            map_it->second.erase(ticket_id);
            if (map_it->second.empty()) {
                title_index.erase(map_it);
            }
        }
        id_to_lower_title.erase(it);
    }

    std::vector<uint32_t> searchByPrefix(const std::string& query) const {
        // Lowercase query; iterate from title_index.lower_bound(prefix) while keys start with prefix
        std::string prefix = toLower(query);
        std::vector<uint32_t> results;

        for(auto it = title_index.lower_bound(prefix); it != title_index.end(); ++it){
            if(it->first.compare(0, prefix.size(), prefix) != 0) break;
            results.insert(results.end(), it->second.begin(), it->second.end());
        }
        return results;
    }

    void upsertUser(const UserRecord& u) {
        auto it = user_lookup.find(u.user_id);

        if(it != user_lookup.end()){
            leaderboard.erase(it->second);
            user_lookup.erase(it);
        }

        if(u.is_deleted == USER_DELETED) return;

        LeaderboardEntry entry{u.bounty_score, u.user_id, u.username};

        leaderboard.insert(entry);

        user_lookup[u.user_id] = entry;
    }

    std::vector<LeaderboardEntry> getTopUsers(size_t limit = 10) const {
        std::vector<LeaderboardEntry> top;
        top.reserve(std::min(limit, leaderboard.size()));

        for(const auto& e : leaderboard){
            if(top.size() == limit) break;
            top.push_back(e);
        }

        return top;
    }

    void rebuildAll(const std::vector<UserRecord>& users, const std::vector<TicketRecord>& tickets) {
        title_index.clear();
        id_to_lower_title.clear();
        leaderboard.clear();
        user_lookup.clear();

        for(const auto& u : users) upsertUser(u);
        for(const auto& t : tickets) indexTicket(t);
    }
};
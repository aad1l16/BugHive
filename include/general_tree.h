#pragma once
#include <cstdint>
#include <string>
#include <vector>
#include <unordered_map>
#include <algorithm>
#include "json.hpp"
#include "structs.h"

enum class TreeNodeType : uint8_t {
    PROJECT = 0,
    SERVICE = 1,
    MODULE  = 2,
    TICKET  = 3
};

struct TreeNode {
    uint32_t id;
    TreeNodeType type;
    std::string name;
    TreeNode* parent = nullptr;
    std::vector<TreeNode*> children;

    TreeNode(uint32_t id, TreeNodeType type, std::string name, TreeNode* parent = nullptr)
        : id(id), type(type), name(std::move(name)), parent(parent) {}
};

class ExplorerTree {
private:
    TreeNode* root = nullptr;
    std::unordered_map<uint32_t, TreeNode*> module_index;
    std::unordered_map<uint32_t, TreeNode*> ticket_index;

    void destroySubtree(TreeNode* node) {
        if(!node) return;
        for(TreeNode* child : node->children){
            destroySubtree(child);
        }
        delete node;
    }

    const char* typeToString(TreeNodeType t) const {
        switch(t){
            case TreeNodeType::PROJECT: return "project";
            case TreeNodeType::SERVICE: return "service";
            case TreeNodeType::MODULE: return "module";
            case TreeNodeType::TICKET: return "ticket";
        }
        return "unknown";
    }

    nlohmann::json serializeNode(const TreeNode* node) const {
        if(!node) return nlohmann::json::object();
        
        nlohmann::json kids = nlohmann::json::array();
        for(const TreeNode* child : node->children){
            kids.push_back(serializeNode(child));
        }
        
        return {
            {"id", node->id},
            {"type", typeToString(node->type)},
            {"name", node->name},
            {"children", kids}
        };
    }

public:
    ExplorerTree() { buildDefaultHierarchy(); }
    ~ExplorerTree() { destroySubtree(root); }

    ExplorerTree(const ExplorerTree&) = delete;
    ExplorerTree& operator=(const ExplorerTree&) = delete;

    void buildDefaultHierarchy() {
        destroySubtree(root);
        root = nullptr;
        module_index.clear();
        ticket_index.clear();

        root = new TreeNode(1, TreeNodeType::PROJECT, "BugHive Platform");

        root->children.push_back(new TreeNode(1, TreeNodeType::SERVICE, "Core Backend", root));
        root->children.push_back(new TreeNode(2, TreeNodeType::SERVICE, "Client & API", root));

        root->children[0]->children.push_back(new TreeNode(1, TreeNodeType::MODULE, "Authentication", root->children[0]));
        root->children[0]->children.push_back(new TreeNode(2, TreeNodeType::MODULE, "Storage Engine", root->children[0]));

        root->children[1]->children.push_back(new TreeNode(3, TreeNodeType::MODULE, "HTTP Router", root->children[1]));
        root->children[1]->children.push_back(new TreeNode(4, TreeNodeType::MODULE, "Triage UI", root->children[1]));

        module_index[1] = root->children[0]->children[0];
        module_index[2] = root->children[0]->children[1];
        module_index[3] = root->children[1]->children[0];
        module_index[4] = root->children[1]->children[1];
    }

    void upsertTicket(const TicketRecord& t) {
        if(t.status == TICKET_DELETED) {
            removeTicket(t.ticket_id);
            return;
        }

        auto existing = ticket_index.find(t.ticket_id);
        if (existing != ticket_index.end()) {
            existing->second->name = t.title;

            if (existing->second->parent && existing->second->parent->id != t.module_id) {
                removeTicket(t.ticket_id);
            } else {
                return;
            }
        }

        TreeNode* parent_mod = module_index.count(t.module_id) ? module_index[t.module_id] : module_index[1];
        TreeNode* node = new TreeNode(t.ticket_id, TreeNodeType::TICKET, t.title, parent_mod);
        parent_mod->children.push_back(node);
        ticket_index[t.ticket_id] = node;
    }

    void removeTicket(uint32_t ticket_id) {
        auto it = ticket_index.find(ticket_id);

        if(it == ticket_index.end()) return;

        TreeNode* node = it->second;

        if(node->parent){
            auto& siblings = node->parent->children;
            siblings.erase(
                std::remove(siblings.begin(), siblings.end(), node),
                siblings.end()
            );
        }

        delete node;

        ticket_index.erase(it);
    }

    void rebuildFromTickets(const std::vector<TicketRecord>& tickets) {
        buildDefaultHierarchy();
        for(const auto& ticket : tickets){
            if(ticket.status != TICKET_DELETED){
                upsertTicket(ticket);
            }
        }
    }

    nlohmann::json toJson() const {
        return root ? serializeNode(root) : nlohmann::json::object();
    }
};
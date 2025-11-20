#ifndef FILESYSTEM_H
#define FILESYSTEM_H

#include "odf_types.hpp"
#include "../../data_structures/DirectoryNode.h"
#include "../../data_structures/HashTable.h"
#include "../../data_structures/AVLTree.h"
#include "Security.h"
#include <fstream>
#include <vector>
#include <ctime>
#include <cstring>
#include <sys/stat.h>

struct MetadataEntry {
    uint8_t validity_flag;
    uint8_t type_flag;
    uint32_t parent_index;
    char short_name[12];
    uint32_t start_index;
    uint64_t total_size;
    uint32_t permissions;
    char owner[32];
    uint64_t created_time;
    uint64_t modified_time;
    uint32_t inode;
    uint8_t reserved[20];
    
    MetadataEntry() : validity_flag(1), type_flag(0), parent_index(0), start_index(0), total_size(0), permissions(0644), created_time(0), modified_time(0), inode(0) {
        std::memset(short_name, 0, 12);
        std::memset(owner, 0, 32);
        std::memset(reserved, 0, 20);
    }
};

struct BlockHeader {
    uint32_t next_block;
    uint8_t data[65532];
};

class FileSystemInstance {
private:
    std::string omni_path;
    std::fstream omni_file;
    OMNIHeader header;
    uint64_t block_size;
    uint32_t total_blocks;
    uint32_t max_entries;
    
    HashTable<std::vector<unsigned char>, UserInfo> users;
    DirectoryNode* root_directory;
    HashTable<unsigned long long, MetadataEntry> metadata_cache;
    std::vector<bool> block_usage_map;
    
    AVLTree<std::vector<unsigned char>, uint32_t> path_to_entry_index;
    
    Security* security;
    
    unsigned long long hash_path(const std::string& path) {
        unsigned long long h = 14695981039346656037ULL;
        for (char c : path) {
            h ^= static_cast<unsigned char>(c);
            h *= 1099511628211ULL;
        }
        return h;
    }
    
    std::vector<unsigned char> str_to_vec(const std::string& s) {
        return std::vector<unsigned char>(s.begin(), s.end());
    }
    
    std::string vec_to_str(const std::vector<unsigned char>& v) {
        return std::string(v.begin(), v.end());
    }
    
    uint64_t get_metadata_offset(uint32_t entry_index) {
        return header.header_size + (header.max_users * sizeof(UserInfo)) + ((entry_index - 1) * sizeof(MetadataEntry));
    }
    
    uint64_t get_block_offset(uint32_t block_index) {
        uint64_t metadata_area_size = max_entries * sizeof(MetadataEntry);
        uint64_t free_space_area_size = ((total_blocks + 7) / 8);
        return header.header_size + (header.max_users * sizeof(UserInfo)) + metadata_area_size + free_space_area_size + ((block_index - 1) * block_size);
    }
    
    uint64_t get_free_space_offset() {
        uint64_t metadata_area_size = max_entries * sizeof(MetadataEntry);
        return header.header_size + (header.max_users * sizeof(UserInfo)) + metadata_area_size;
    }
    
    bool read_metadata(uint32_t entry_index, MetadataEntry& entry) {
        if (entry_index == 0 || entry_index > max_entries) return false;
        
        uint64_t offset = get_metadata_offset(entry_index);
        omni_file.seekg(offset);
        omni_file.read(reinterpret_cast<char*>(&entry), sizeof(MetadataEntry));
        return omni_file.good();
    }
    
    bool write_metadata(uint32_t entry_index, const MetadataEntry& entry) {
        if (entry_index == 0 || entry_index > max_entries) return false;
        
        uint64_t offset = get_metadata_offset(entry_index);
        omni_file.seekp(offset);
        omni_file.write(reinterpret_cast<const char*>(&entry), sizeof(MetadataEntry));
        omni_file.flush();
        return omni_file.good();
    }
    
    bool read_block(uint32_t block_index, BlockHeader& block) {
    if (block_index == 0 || block_index > total_blocks) {
        std::cout << "[FS] read_block: Invalid block_index " << block_index << " (total_blocks=" << total_blocks << ")" << std::endl;
        return false;
    }
    
    uint64_t offset = get_block_offset(block_index);
    std::cout << "[FS] read_block: block_index=" << block_index << ", offset=" << offset << ", block_size=" << block_size << std::endl;
    
    omni_file.seekg(offset);
    omni_file.read(reinterpret_cast<char*>(&block), block_size);
    
    if (!omni_file.good()) {
        std::cout << "[FS] read_block: File read failed! tellg=" << omni_file.tellg() << ", eof=" << omni_file.eof() << ", fail=" << omni_file.fail() << std::endl;
        return false;
    }
    
    security->decode(block.data, 65532);
    
    std::cout << "[FS] read_block: SUCCESS, next_block=" << block.next_block << std::endl;
    return true;
}
    
    bool write_block(uint32_t block_index, const BlockHeader& block) {
        if (block_index == 0 || block_index > total_blocks) return false;
        
        BlockHeader encoded_block = block;
        security->encode(encoded_block.data, 65532);
        
        uint64_t offset = get_block_offset(block_index);
        omni_file.seekp(offset);
        omni_file.write(reinterpret_cast<const char*>(&encoded_block), block_size);
        omni_file.flush();
        return omni_file.good();
    }
    
    uint32_t allocate_block() {
        for (uint32_t i = 0; i < total_blocks; i++) {
            if (!block_usage_map[i]) {
                block_usage_map[i] = true;
                save_free_space_map();
                return i + 1;
            }
        }
        return 0;
    }
    
    void free_block(uint32_t block_index) {
        if (block_index > 0 && block_index <= total_blocks) {
            block_usage_map[block_index - 1] = false;
            save_free_space_map();
        }
    }
    
    void free_block_chain(uint32_t start_block) {
        uint32_t current = start_block;
        while (current != 0) {
            BlockHeader block;
            if (!read_block(current, block)) break;
            uint32_t next = block.next_block;
            free_block(current);
            current = next;
        }
    }
    
    uint32_t allocate_entry() {
        for (uint32_t i = 2; i <= max_entries; i++) {
            MetadataEntry entry;
            if (read_metadata(i, entry) && entry.validity_flag == 1) {
                return i;
            }
        }
        return 0;
    }
    
    void save_free_space_map() {
        uint64_t offset = get_free_space_offset();
        omni_file.seekp(offset);
        for (size_t i = 0; i < block_usage_map.size(); i += 8) {
            uint8_t byte = 0;
            for (int j = 0; j < 8 && (i + j) < block_usage_map.size(); j++) {
                if (block_usage_map[i + j]) {
                    byte |= (1 << j);
                }
            }
            omni_file.write(reinterpret_cast<char*>(&byte), 1);
        }
        omni_file.flush();
    }
    
    void load_free_space_map() {
        uint64_t offset = get_free_space_offset();
        omni_file.seekg(offset);
        
        block_usage_map.clear();
        block_usage_map.resize(total_blocks, false);
        
        for (size_t i = 0; i < total_blocks; i += 8) {
            uint8_t byte;
            omni_file.read(reinterpret_cast<char*>(&byte), 1);
            for (int j = 0; j < 8 && (i + j) < total_blocks; j++) {
                block_usage_map[i + j] = (byte & (1 << j)) != 0;
            }
        }
    }
    
    void build_directory_tree_recursive(DirectoryNode* parent_node, uint32_t parent_entry_index) {
        MetadataEntry parent_entry;
        if (!read_metadata(parent_entry_index, parent_entry)) return;
        
        if (parent_entry.type_flag != 1 || parent_entry.start_index == 0) return;
        
        std::vector<uint32_t> child_indices;
        uint32_t current_block = parent_entry.start_index;
        
        while (current_block != 0) {
            BlockHeader block;
            if (!read_block(current_block, block)) break;
            
            size_t count = 65532 / sizeof(uint32_t);
            for (size_t i = 0; i < count; i++) {
                uint32_t child_idx;
                std::memcpy(&child_idx, &block.data[i * sizeof(uint32_t)], sizeof(uint32_t));
                if (child_idx != 0) {
                    child_indices.push_back(child_idx);
                }
            }
            
            current_block = block.next_block;
        }
        
        for (uint32_t child_idx : child_indices) {
            MetadataEntry child_entry;
            if (!read_metadata(child_idx, child_entry)) continue;
            
            parent_node->add_child(child_entry.short_name, child_idx);
            
            if (child_entry.type_flag == 1) {
                DirectoryNode* child_node = new DirectoryNode(child_entry.short_name, child_idx, parent_node);
                build_directory_tree_recursive(child_node, child_idx);
            }
        }
    }
    
    std::vector<std::string> split_path(const std::string& path) {
        std::vector<std::string> parts;
        std::string current;
        for (char c : path) {
            if (c == '/') {
                if (!current.empty()) {
                    parts.push_back(current);
                    current.clear();
                }
            } else {
                current += c;
            }
        }
        if (!current.empty()) {
            parts.push_back(current);
        }
        return parts;
    }
    
    DirectoryNode* traverse_to_parent(const std::string& path, std::string& filename) {
        std::vector<std::string> parts = split_path(path);
        if (parts.empty()) return nullptr;
        
        filename = parts.back();
        parts.pop_back();
        
        DirectoryNode* current = root_directory;
        for (const std::string& part : parts) {
            char name[12];
            std::strncpy(name, part.c_str(), 11);
            name[11] = '\0';
            
            DirChild child;
            if (!current->get_child(name, child)) {
                return nullptr;
            }
            
            MetadataEntry entry;
            if (!read_metadata(child.entry_index, entry) || entry.type_flag != 1) {
                return nullptr;
            }
            
            current = new DirectoryNode(entry.short_name, child.entry_index, current);
        }
        
        return current;
    }
    
    uint32_t resolve_path(const std::string& path) {
        uint32_t idx;
        if (path_to_entry_index.get(str_to_vec(path), idx)) {
            return idx;
        }
        
        if (path == "/" || path.empty()) return 1;
        
        std::string filename;
        DirectoryNode* parent = traverse_to_parent(path, filename);
        if (!parent) return 0;
        
        char name[12];
        std::strncpy(name, filename.c_str(), 11);
        name[11] = '\0';
        
        DirChild child;
        if (!parent->get_child(name, child)) {
            return 0;
        }
        
        path_to_entry_index.insert(str_to_vec(path), child.entry_index);
        
        return child.entry_index;
    }
    
public:
    FileSystemInstance(const std::string& path, Security* sec) : omni_path(path), security(sec), root_directory(nullptr) {
        block_size = 65536;
    }
    
    ~FileSystemInstance() {
        if (omni_file.is_open()) {
            omni_file.close();
        }
        if (root_directory) {
            delete root_directory;
        }
    }
    
    bool initialize() {
    omni_file.open(omni_path, std::ios::in | std::ios::out | std::ios::binary);
    if (!omni_file.is_open()) return false;
    
    omni_file.seekg(0, std::ios::beg);
    omni_file.read(reinterpret_cast<char*>(&header), sizeof(OMNIHeader));
    
    if (std::strncmp(header.magic, "OMNIFS01", 8) != 0) return false;
    
    block_size = header.block_size;
    max_entries = 1000;  // Fixed from config
    
    // Calculate sizes correctly
    uint64_t user_table_size = header.max_users * sizeof(UserInfo);
    uint64_t metadata_area_size = max_entries * sizeof(MetadataEntry);
    
    // Total blocks calculation
    uint64_t used_before_blocks = header.header_size + user_table_size + metadata_area_size;
    uint64_t remaining_for_blocks = header.total_size - used_before_blocks;
    total_blocks = remaining_for_blocks / block_size;
    
    uint64_t free_space_area_size = (total_blocks + 7) / 8;
    
    std::cout << "[FS] Header size: " << header.header_size << std::endl;
    std::cout << "[FS] User table size: " << user_table_size << std::endl;
    std::cout << "[FS] Metadata area size: " << metadata_area_size << std::endl;
    std::cout << "[FS] Free space map size: " << free_space_area_size << std::endl;
    std::cout << "[FS] Total blocks: " << total_blocks << std::endl;
    std::cout << "[FS] Block 1 should be at offset: " << (used_before_blocks + free_space_area_size) << std::endl;
    
    // Seek to user table
    omni_file.seekg(512, std::ios::beg);
    
    for (uint32_t i = 0; i < header.max_users; i++) {
        UserInfo user;
        omni_file.read(reinterpret_cast<char*>(&user), sizeof(UserInfo));
        
        if (user.is_active) {
            users.put(str_to_vec(std::string(user.username)), user);
            std::cout << "[FS] Added user: " << user.username << std::endl;
        }
    }
    
    load_free_space_map();
    
    std::cout << "[FS] Loading root directory..." << std::endl;
    MetadataEntry root_entry;
    if (read_metadata(1, root_entry)) {
        std::cout << "[FS] Root entry: name=" << root_entry.short_name 
                  << ", start_index=" << root_entry.start_index 
                  << ", type=" << (int)root_entry.type_flag << std::endl;
        root_directory = new DirectoryNode(root_entry.short_name, 1, nullptr);
        build_directory_tree_recursive(root_directory, 1);
        std::cout << "[FS] Root directory loaded" << std::endl;
    } else {
        std::cout << "[FS] Failed to read root metadata!" << std::endl;
        return false;
    }
    
    return true;
}

    int create_file(const std::string& session_user, const std::string& path, const char* data, size_t size) {
    std::cout << "[FS] create_file called: path=" << path << ", size=" << size << std::endl;
    
    if (resolve_path(path) != 0) {
        std::cout << "[FS] File already exists!" << std::endl;
        return static_cast<int>(OFSErrorCodes::ERROR_FILE_EXISTS);
    }
    
    std::string filename;
    DirectoryNode* parent = traverse_to_parent(path, filename);
    if (!parent) {
        std::cout << "[FS] Invalid path - parent not found!" << std::endl;
        return static_cast<int>(OFSErrorCodes::ERROR_INVALID_PATH);
    }
    
    std::cout << "[FS] Parent found, filename: " << filename << std::endl;
    
    if (filename.length() > 10) {
        std::cout << "[FS] Filename too long!" << std::endl;
        return static_cast<int>(OFSErrorCodes::ERROR_INVALID_PATH);
    }
    
    uint32_t entry_idx = allocate_entry();
    if (entry_idx == 0) {
        std::cout << "[FS] No space for entry!" << std::endl;
        return static_cast<int>(OFSErrorCodes::ERROR_NO_SPACE);
    }
    
    std::cout << "[FS] Allocated entry index: " << entry_idx << std::endl;
    
    MetadataEntry entry;
    std::memset(&entry, 0, sizeof(MetadataEntry));
    entry.validity_flag = 0;
    entry.type_flag = 0;
    entry.parent_index = parent->index();
    std::strncpy(entry.short_name, filename.c_str(), 11);
    entry.short_name[11] = '\0';
    entry.permissions = 0644;
    std::strncpy(entry.owner, session_user.c_str(), 31);
    entry.owner[31] = '\0';
    entry.created_time = std::time(nullptr);
    entry.modified_time = entry.created_time;
    entry.inode = entry_idx;
    entry.total_size = size;
    entry.start_index = 0;
    
    if (size > 0) {
        size_t remaining = size;
        const char* ptr = data;
        uint32_t first_block = 0;
        uint32_t prev_block = 0;
        
        while (remaining > 0) {
            uint32_t block_idx = allocate_block();
            if (block_idx == 0) {
                std::cout << "[FS] Failed to allocate block!" << std::endl;
                if (first_block != 0) {
                    free_block_chain(first_block);
                }
                return static_cast<int>(OFSErrorCodes::ERROR_NO_SPACE);
            }
            
            if (first_block == 0) {
                first_block = block_idx;
            }
            
            if (prev_block != 0) {
                BlockHeader prev;
                read_block(prev_block, prev);
                prev.next_block = block_idx;
                write_block(prev_block, prev);
            }
            
            BlockHeader block;
            block.next_block = 0;
            size_t to_copy = (remaining > 65532) ? 65532 : remaining;
            std::memcpy(block.data, ptr, to_copy);
            std::memset(block.data + to_copy, 0, 65532 - to_copy);
            
            write_block(block_idx, block);
            
            ptr += to_copy;
            remaining -= to_copy;
            prev_block = block_idx;
        }
        
        entry.start_index = first_block;
    }
    
    if (!write_metadata(entry_idx, entry)) {
        std::cout << "[FS] Failed to write metadata!" << std::endl;
        if (entry.start_index != 0) {
            free_block_chain(entry.start_index);
        }
        return static_cast<int>(OFSErrorCodes::ERROR_IO_ERROR);
    }
    
    std::cout << "[FS] Metadata written successfully" << std::endl;
    
    // Add to parent's in-memory tree
    char name[12];
    std::strncpy(name, filename.c_str(), 11);
    name[11] = '\0';
    parent->add_child(name, entry_idx);
    
    // Update parent directory's block to include this entry
    MetadataEntry parent_entry;
    if (!read_metadata(parent->index(), parent_entry)) {
        std::cout << "[FS] Failed to read parent metadata!" << std::endl;
        return static_cast<int>(OFSErrorCodes::ERROR_IO_ERROR);
    }
    
    std::cout << "[FS] Parent entry read, start_index=" << parent_entry.start_index << std::endl;
    
    bool found_space = false;
    uint32_t current_block = parent_entry.start_index;
    
    while (current_block != 0 && !found_space) {
        BlockHeader block;
        if (!read_block(current_block, block)) {
            std::cout << "[FS] Failed to read parent block!" << std::endl;
            break;
        }
        
        size_t count = 65532 / sizeof(uint32_t);
        for (size_t i = 0; i < count; i++) {
            uint32_t stored_idx;
            std::memcpy(&stored_idx, &block.data[i * sizeof(uint32_t)], sizeof(uint32_t));
            if (stored_idx == 0) {
                std::memcpy(&block.data[i * sizeof(uint32_t)], &entry_idx, sizeof(uint32_t));
                if (!write_block(current_block, block)) {
                    std::cout << "[FS] Failed to write parent block!" << std::endl;
                    return static_cast<int>(OFSErrorCodes::ERROR_IO_ERROR);
                }
                found_space = true;
                std::cout << "[FS] Added entry to parent block" << std::endl;
                break;
            }
        }
        
        if (!found_space) {
            uint32_t next = block.next_block;
            if (next == 0) {
                // Need to allocate new block for parent
                uint32_t new_block = allocate_block();
                if (new_block == 0) {
                    std::cout << "[FS] Failed to allocate parent block!" << std::endl;
                    return static_cast<int>(OFSErrorCodes::ERROR_NO_SPACE);
                }
                
                BlockHeader new_block_data;
                new_block_data.next_block = 0;
                std::memcpy(new_block_data.data, &entry_idx, sizeof(uint32_t));
                std::memset(new_block_data.data + sizeof(uint32_t), 0, 65532 - sizeof(uint32_t));
                write_block(new_block, new_block_data);
                
                block.next_block = new_block;
                write_block(current_block, block);
                
                found_space = true;
                std::cout << "[FS] Created new parent block" << std::endl;
                break;
            }
            current_block = next;
        }
    }
    
    path_to_entry_index.insert(str_to_vec(path), entry_idx);
    
    std::cout << "[FS] File created successfully!" << std::endl;
    
    return static_cast<int>(OFSErrorCodes::SUCCESS);
}

int read_file(const std::string& session_user, const std::string& path, char** buffer, size_t* size) {
        uint32_t entry_idx = resolve_path(path);
        if (entry_idx == 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        MetadataEntry entry;
        if (!read_metadata(entry_idx, entry) || entry.validity_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        if (entry.type_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_OPERATION);
        }
        
        UserInfo user;
        if (!users.get(str_to_vec(session_user), user)) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION);
        }
        
        if (user.role != UserRole::ADMIN) {
            if (std::strcmp(entry.owner, session_user.c_str()) != 0) {
                if ((entry.permissions & 0004) == 0) {
                    return static_cast<int>(OFSErrorCodes::ERROR_PERMISSION_DENIED);
                }
            } else {
                if ((entry.permissions & 0400) == 0) {
                    return static_cast<int>(OFSErrorCodes::ERROR_PERMISSION_DENIED);
                }
            }
        }
        
        *size = entry.total_size;
        *buffer = new char[entry.total_size + 1];
        
        if (entry.total_size == 0) {
            (*buffer)[0] = '\0';
            return static_cast<int>(OFSErrorCodes::SUCCESS);
        }
        
        char* ptr = *buffer;
        size_t remaining = entry.total_size;
        uint32_t current_block = entry.start_index;
        
        while (current_block != 0 && remaining > 0) {
            BlockHeader block;
            if (!read_block(current_block, block)) {
                delete[] *buffer;
                *buffer = nullptr;
                return static_cast<int>(OFSErrorCodes::ERROR_IO_ERROR);
            }
            
            size_t to_copy = (remaining > 65532) ? 65532 : remaining;
            std::memcpy(ptr, block.data, to_copy);
            
            ptr += to_copy;
            remaining -= to_copy;
            current_block = block.next_block;
        }
        
        (*buffer)[*size] = '\0';
        
        return static_cast<int>(OFSErrorCodes::SUCCESS);
    }
    
    int delete_file(const std::string& session_user, const std::string& path) {
        uint32_t entry_idx = resolve_path(path);
        if (entry_idx == 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        MetadataEntry entry;
        if (!read_metadata(entry_idx, entry) || entry.validity_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        if (entry.type_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_OPERATION);
        }
        
        UserInfo user;
        if (!users.get(str_to_vec(session_user), user)) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION);
        }
        
        if (user.role != UserRole::ADMIN && std::strcmp(entry.owner, session_user.c_str()) != 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_PERMISSION_DENIED);
        }
        
        if (entry.start_index != 0) {
            free_block_chain(entry.start_index);
        }
        
        entry.validity_flag = 1;
        entry.start_index = 0;
        entry.total_size = 0;
        write_metadata(entry_idx, entry);
        
        std::string filename;
        DirectoryNode* parent = traverse_to_parent(path, filename);
        if (parent) {
            char name[12];
            std::strncpy(name, filename.c_str(), 11);
            name[11] = '\0';
            parent->remove_child(name);
            
            MetadataEntry parent_entry;
            read_metadata(parent->index(), parent_entry);
            
            uint32_t current_block = parent_entry.start_index;
            while (current_block != 0) {
                BlockHeader block;
                read_block(current_block, block);
                
                bool modified = false;
                size_t count = 65532 / sizeof(uint32_t);
                for (size_t i = 0; i < count; i++) {
                    uint32_t stored_idx;
                    std::memcpy(&stored_idx, &block.data[i * sizeof(uint32_t)], sizeof(uint32_t));
                    if (stored_idx == entry_idx) {
                        uint32_t zero = 0;
                        std::memcpy(&block.data[i * sizeof(uint32_t)], &zero, sizeof(uint32_t));
                        modified = true;
                    }
                }
                
                if (modified) {
                    write_block(current_block, block);
                }
                
                current_block = block.next_block;
            }
        }
        
        path_to_entry_index.erase(str_to_vec(path));
        
        return static_cast<int>(OFSErrorCodes::SUCCESS);
    }
    
    int edit_file(const std::string& session_user, const std::string& path, const char* data, size_t size, uint32_t index) {
        uint32_t entry_idx = resolve_path(path);
        if (entry_idx == 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        MetadataEntry entry;
        if (!read_metadata(entry_idx, entry) || entry.validity_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        if (entry.type_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_OPERATION);
        }
        
        UserInfo user;
        if (!users.get(str_to_vec(session_user), user)) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION);
        }
        
        if (user.role != UserRole::ADMIN) {
            if (std::strcmp(entry.owner, session_user.c_str()) != 0) {
                if ((entry.permissions & 0002) == 0) {
                    return static_cast<int>(OFSErrorCodes::ERROR_PERMISSION_DENIED);
                }
            } else {
                if ((entry.permissions & 0200) == 0) {
                    return static_cast<int>(OFSErrorCodes::ERROR_PERMISSION_DENIED);
                }
            }
        }
        
        if (index >= entry.total_size) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_OPERATION);
        }
        
        uint32_t current_block = entry.start_index;
        size_t current_offset = 0;
        
        while (current_block != 0) {
            BlockHeader block;
            if (!read_block(current_block, block)) {
                return static_cast<int>(OFSErrorCodes::ERROR_IO_ERROR);
            }
            
            if (index >= current_offset && index < current_offset + 65532) {
                size_t block_offset = index - current_offset;
                size_t to_write = std::min(size, static_cast<size_t>(65532 - block_offset));
                std::memcpy(block.data + block_offset, data, to_write);
                
                if (!write_block(current_block, block)) {
                    return static_cast<int>(OFSErrorCodes::ERROR_IO_ERROR);
                }
                
                if (to_write < size) {
                    return edit_file(session_user, path, data + to_write, size - to_write, index + to_write);
                }
                
                entry.modified_time = std::time(nullptr);
                write_metadata(entry_idx, entry);
                
                return static_cast<int>(OFSErrorCodes::SUCCESS);
            }
            
            current_offset += 65532;
            current_block = block.next_block;
        }
        
        return static_cast<int>(OFSErrorCodes::ERROR_INVALID_OPERATION);
    }
    
    int truncate_file(const std::string& session_user, const std::string& path) {
        uint32_t entry_idx = resolve_path(path);
        if (entry_idx == 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        MetadataEntry entry;
        if (!read_metadata(entry_idx, entry) || entry.validity_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        if (entry.type_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_OPERATION);
        }
        
        UserInfo user;
        if (!users.get(str_to_vec(session_user), user)) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION);
        }
        
        if (user.role != UserRole::ADMIN && std::strcmp(entry.owner, session_user.c_str()) != 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_PERMISSION_DENIED);
        }
        
        if (entry.start_index != 0) {
            free_block_chain(entry.start_index);
        }
        
        const char* siruamr_text = "siruamr";
        size_t text_len = std::strlen(siruamr_text);
        
        uint32_t block_idx = allocate_block();
        if (block_idx == 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_NO_SPACE);
        }
        
        BlockHeader block;
        block.next_block = 0;
        std::memcpy(block.data, siruamr_text, text_len);
        std::memset(block.data + text_len, 0, 65532 - text_len);
        write_block(block_idx, block);
        
        entry.start_index = block_idx;
        entry.total_size = text_len;
        entry.modified_time = std::time(nullptr);
        write_metadata(entry_idx, entry);
        
        return static_cast<int>(OFSErrorCodes::SUCCESS);
    }
    
    int rename_file(const std::string& session_user, const std::string& old_path, const std::string& new_path) {
        uint32_t entry_idx = resolve_path(old_path);
        if (entry_idx == 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        if (resolve_path(new_path) != 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_FILE_EXISTS);
        }
        
        MetadataEntry entry;
        if (!read_metadata(entry_idx, entry) || entry.validity_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        UserInfo user;
        if (!users.get(str_to_vec(session_user), user)) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION);
        }
        
        if (user.role != UserRole::ADMIN && std::strcmp(entry.owner, session_user.c_str()) != 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_PERMISSION_DENIED);
        }
        
        std::string old_filename, new_filename;
        DirectoryNode* old_parent = traverse_to_parent(old_path, old_filename);
        DirectoryNode* new_parent = traverse_to_parent(new_path, new_filename);
        
        if (!old_parent || !new_parent) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_PATH);
        }
        
        if (new_filename.length() > 10) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_PATH);
        }
        
        char old_name[12], new_name[12];
        std::strncpy(old_name, old_filename.c_str(), 11);
        old_name[11] = '\0';
        std::strncpy(new_name, new_filename.c_str(), 11);
        new_name[11] = '\0';
        
        old_parent->remove_child(old_name);
        new_parent->add_child(new_name, entry_idx);
        
        std::strncpy(entry.short_name, new_filename.c_str(), 11);
        entry.short_name[11] = '\0';
        entry.parent_index = new_parent->index();
        entry.modified_time = std::time(nullptr);
        write_metadata(entry_idx, entry);
        
        path_to_entry_index.erase(str_to_vec(old_path));
        path_to_entry_index.insert(str_to_vec(new_path), entry_idx);
        
        return static_cast<int>(OFSErrorCodes::SUCCESS);
    }
    
    int file_exists(const std::string& path) {
        uint32_t entry_idx = resolve_path(path);
        if (entry_idx == 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        MetadataEntry entry;
        if (!read_metadata(entry_idx, entry) || entry.validity_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        if (entry.type_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        return static_cast<int>(OFSErrorCodes::SUCCESS);
    }
    
    int create_directory(const std::string& session_user, const std::string& path) {
        if (resolve_path(path) != 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_FILE_EXISTS);
        }
        
        std::string dirname;
        DirectoryNode* parent = traverse_to_parent(path, dirname);
        if (!parent) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_PATH);
        }
        
        if (dirname.length() > 10) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_PATH);
        }
        
        uint32_t entry_idx = allocate_entry();
        if (entry_idx == 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_NO_SPACE);
        }
        
        uint32_t block_idx = allocate_block();
        if (block_idx == 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_NO_SPACE);
        }
        
        BlockHeader block;
        block.next_block = 0;
        std::memset(block.data, 0, 65532);
        write_block(block_idx, block);
        
        MetadataEntry entry;
        entry.validity_flag = 0;
        entry.type_flag = 1;
        entry.parent_index = parent->index();
        std::strncpy(entry.short_name, dirname.c_str(), 11);
        entry.short_name[11] = '\0';
        entry.start_index = block_idx;
        entry.total_size = 0;
        entry.permissions = 0755;
        std::strncpy(entry.owner, session_user.c_str(), 31);
        entry.owner[31] = '\0';
        entry.created_time = std::time(nullptr);
        entry.modified_time = entry.created_time;
        entry.inode = entry_idx;
        
        write_metadata(entry_idx, entry);
        
        char name[12];
        std::strncpy(name, dirname.c_str(), 11);
        name[11] = '\0';
        parent->add_child(name, entry_idx);
        
        MetadataEntry parent_entry;
        read_metadata(parent->index(), parent_entry);
        
        bool found_space = false;
        uint32_t current_block = parent_entry.start_index;
        uint32_t last_block = 0;
        
        while (current_block != 0) {
            BlockHeader pblock;
            read_block(current_block, pblock);
            
            size_t count = 65532 / sizeof(uint32_t);
            for (size_t i = 0; i < count; i++) {
                uint32_t stored_idx;
                std::memcpy(&stored_idx, &pblock.data[i * sizeof(uint32_t)], sizeof(uint32_t));
                if (stored_idx == 0) {
                    std::memcpy(&pblock.data[i * sizeof(uint32_t)], &entry_idx, sizeof(uint32_t));
                    write_block(current_block, pblock);
                    found_space = true;
                    break;
                }
            }
            
            if (found_space) break;
            
            last_block = current_block;
            current_block = pblock.next_block;
        }
        
        if (!found_space) {
            uint32_t new_block = allocate_block();
            if (new_block == 0) {
                return static_cast<int>(OFSErrorCodes::ERROR_NO_SPACE);
            }
            
            BlockHeader pblock;
            pblock.next_block = 0;
            std::memcpy(pblock.data, &entry_idx, sizeof(uint32_t));
            std::memset(pblock.data + sizeof(uint32_t), 0, 65532 - sizeof(uint32_t));
            write_block(new_block, pblock);
            
            if (last_block != 0) {
                BlockHeader last;
                read_block(last_block, last);
                last.next_block = new_block;
                write_block(last_block, last);
            }
        }
        
        path_to_entry_index.insert(str_to_vec(path), entry_idx);
        
        return static_cast<int>(OFSErrorCodes::SUCCESS);
    }
    
    int list_directory(const std::string& session_user, const std::string& path, FileEntry** entries, int* count) {
        uint32_t entry_idx = resolve_path(path);
        if (entry_idx == 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        MetadataEntry entry;
        if (!read_metadata(entry_idx, entry) || entry.validity_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        if (entry.type_flag != 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_OPERATION);
        }
        
        std::vector<FileEntry> result;
        
        if (entry.start_index == 0) {
            *count = 0;
            *entries = nullptr;
            return static_cast<int>(OFSErrorCodes::SUCCESS);
        }
        
        uint32_t current_block = entry.start_index;
        while (current_block != 0) {
            BlockHeader block;
            if (!read_block(current_block, block)) {
                return static_cast<int>(OFSErrorCodes::ERROR_IO_ERROR);
            }
            
            size_t count_per_block = 65532 / sizeof(uint32_t);
            for (size_t i = 0; i < count_per_block; i++) {
                uint32_t child_idx;
                std::memcpy(&child_idx, &block.data[i * sizeof(uint32_t)], sizeof(uint32_t));
                
                if (child_idx != 0) {
                    MetadataEntry child_entry;
                    if (read_metadata(child_idx, child_entry) && child_entry.validity_flag == 0) {
                        FileEntry fe;
                        std::strncpy(fe.name, child_entry.short_name, 255);
                        fe.name[255] = '\0';
                        fe.type = child_entry.type_flag;
                        fe.size = child_entry.total_size;
                        fe.permissions = child_entry.permissions;
                        fe.created_time = child_entry.created_time;
                        fe.modified_time = child_entry.modified_time;
                        std::strncpy(fe.owner, child_entry.owner, 31);
                        fe.owner[31] = '\0';
                        fe.inode = child_entry.inode;
                        std::memset(fe.reserved, 0, sizeof(fe.reserved));
                        
                        result.push_back(fe);
                    }
                }
            }
            
            current_block = block.next_block;
        }
        
        *count = result.size();
        if (*count > 0) {
            *entries = new FileEntry[*count];
            for (int i = 0; i < *count; i++) {
                (*entries)[i] = result[i];
            }
        } else {
            *entries = nullptr;
        }
        
        return static_cast<int>(OFSErrorCodes::SUCCESS);
    }
    
    int delete_directory(const std::string& session_user, const std::string& path) {
        if (path == "/" || path.empty()) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_OPERATION);
        }
        
        uint32_t entry_idx = resolve_path(path);
        if (entry_idx == 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        MetadataEntry entry;
        if (!read_metadata(entry_idx, entry) || entry.validity_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        if (entry.type_flag != 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_OPERATION);
        }
        
        UserInfo user;
        if (!users.get(str_to_vec(session_user), user)) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION);
        }
        
        if (user.role != UserRole::ADMIN && std::strcmp(entry.owner, session_user.c_str()) != 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_PERMISSION_DENIED);
        }
        
        if (entry.start_index != 0) {
            uint32_t current_block = entry.start_index;
            bool has_children = false;
            
            while (current_block != 0) {
                BlockHeader block;
                read_block(current_block, block);
                
                size_t count = 65532 / sizeof(uint32_t);
                for (size_t i = 0; i < count; i++) {
                    uint32_t child_idx;
                    std::memcpy(&child_idx, &block.data[i * sizeof(uint32_t)], sizeof(uint32_t));
                    if (child_idx != 0) {
                        has_children = true;
                        break;
                    }
                }
                
                if (has_children) break;
                current_block = block.next_block;
            }
            
            if (has_children) {
                return static_cast<int>(OFSErrorCodes::ERROR_DIRECTORY_NOT_EMPTY);
            }
            
            free_block_chain(entry.start_index);
        }
        
        entry.validity_flag = 1;
        entry.start_index = 0;
        write_metadata(entry_idx, entry);
        
        std::string dirname;
        DirectoryNode* parent = traverse_to_parent(path, dirname);
        if (parent) {
            char name[12];
            std::strncpy(name, dirname.c_str(), 11);
            name[11] = '\0';
            parent->remove_child(name);
        }
        
        path_to_entry_index.erase(str_to_vec(path));
        
        return static_cast<int>(OFSErrorCodes::SUCCESS);
    }
    
    int directory_exists(const std::string& path) {
        if (path == "/" || path.empty()) {
            return static_cast<int>(OFSErrorCodes::SUCCESS);
        }
        
        uint32_t entry_idx = resolve_path(path);
        if (entry_idx == 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        MetadataEntry entry;
        if (!read_metadata(entry_idx, entry) || entry.validity_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        if (entry.type_flag != 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        return static_cast<int>(OFSErrorCodes::SUCCESS);
    }
    
    int get_metadata(const std::string& session_user, const std::string& path, FileMetadata* meta) {
        uint32_t entry_idx = resolve_path(path);
        if (entry_idx == 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        MetadataEntry entry;
        if (!read_metadata(entry_idx, entry) || entry.validity_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        std::strncpy(meta->path, path.c_str(), 511);
        meta->path[511] = '\0';
        
        std::strncpy(meta->entry.name, entry.short_name, 255);
        meta->entry.name[255] = '\0';
        meta->entry.type = entry.type_flag;
        meta->entry.size = entry.total_size;
        meta->entry.permissions = entry.permissions;
        meta->entry.created_time = entry.created_time;
        meta->entry.modified_time = entry.modified_time;
        std::strncpy(meta->entry.owner, entry.owner, 31);
        meta->entry.owner[31] = '\0';
        meta->entry.inode = entry.inode;
        
        uint64_t blocks_count = 0;
        uint32_t current_block = entry.start_index;
        while (current_block != 0) {
            blocks_count++;
            BlockHeader block;
            if (!read_block(current_block, block)) break;
            current_block = block.next_block;
        }
        
        meta->blocks_used = blocks_count;
        meta->actual_size = blocks_count * block_size;
        
        std::memset(meta->reserved, 0, sizeof(meta->reserved));
        
        return static_cast<int>(OFSErrorCodes::SUCCESS);
    }
    
    int set_permissions(const std::string& session_user, const std::string& path, uint32_t permissions) {
        uint32_t entry_idx = resolve_path(path);
        if (entry_idx == 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        MetadataEntry entry;
        if (!read_metadata(entry_idx, entry) || entry.validity_flag == 1) {
            return static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND);
        }
        
        UserInfo user;
        if (!users.get(str_to_vec(session_user), user)) {
            return static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION);
        }
        
        if (user.role != UserRole::ADMIN && std::strcmp(entry.owner, session_user.c_str()) != 0) {
            return static_cast<int>(OFSErrorCodes::ERROR_PERMISSION_DENIED);
        }
        
        entry.permissions = permissions;
        entry.modified_time = std::time(nullptr);
        write_metadata(entry_idx, entry);
        
        return static_cast<int>(OFSErrorCodes::SUCCESS);
    }
    
    int get_stats(FSStats* stats) {
    stats->total_size = header.total_size;
    
    uint64_t used_blocks = 0;
    for (size_t i = 0; i < block_usage_map.size(); i++) {
        if (block_usage_map[i]) used_blocks++;
    }
    
    stats->used_space = used_blocks * block_size;
    stats->free_space = (total_blocks - used_blocks) * block_size;
    
    uint32_t file_count = 0;
    uint32_t dir_count = 0;
    
    for (uint32_t i = 1; i <= max_entries; i++) {
        MetadataEntry entry;
        if (read_metadata(i, entry) && entry.validity_flag == 0) {
            if (entry.type_flag == 0) {
                file_count++;
            } else if (entry.type_flag == 1) {
                dir_count++;
            }
        }
    }
    
    stats->total_files = file_count;
    stats->total_directories = dir_count;
    
    std::vector<std::vector<unsigned char>> user_keys = users.keys();
    uint32_t active_user_count = 0;
    for (const auto& key : user_keys) {
        UserInfo u;
        if (users.get(key, u) && u.is_active) {
            active_user_count++;
        }
    }
    
    stats->total_users = active_user_count;
    stats->active_sessions = 0;
    stats->fragmentation = 0.0;
    
    std::memset(stats->reserved, 0, sizeof(stats->reserved));
    
    return static_cast<int>(OFSErrorCodes::SUCCESS);
}

    bool add_user(const UserInfo& user) {
    users.put(str_to_vec(std::string(user.username)), user);
    
    uint64_t user_table_offset = header.header_size;
    omni_file.seekp(user_table_offset);
    
    std::vector<std::vector<unsigned char>> all_usernames = users.keys();
    uint32_t idx = 0;
    for (const auto& uname_vec : all_usernames) {
        if (idx >= header.max_users) break;
        
        UserInfo u;
        if (users.get(uname_vec, u)) {
            omni_file.write(reinterpret_cast<char*>(&u), sizeof(UserInfo));
            idx++;
        }
    }
    
    omni_file.flush();
    return true;
}
    bool remove_user(const std::string& username) {
    UserInfo user;
    if (!users.get(str_to_vec(username), user)) {
        return false;
    }
    
    user.is_active = 0;
    users.put(str_to_vec(username), user);
    
    uint64_t user_table_offset = header.header_size;
    omni_file.seekp(user_table_offset);
    
    std::vector<std::vector<unsigned char>> all_usernames = users.keys();
    for (const auto& uname_vec : all_usernames) {
        UserInfo u;
        if (users.get(uname_vec, u)) {
            omni_file.write(reinterpret_cast<char*>(&u), sizeof(UserInfo));
        }
    }
    
    omni_file.flush();
    return true;
}
    
    bool get_user(const std::string& username, UserInfo& user) {
        return users.get(str_to_vec(username), user);
    }
    
    std::vector<UserInfo> get_all_users() {
    std::vector<UserInfo> result;
    std::vector<std::vector<unsigned char>> keys = users.keys();
    for (const auto& key : keys) {
        UserInfo user;
        if (users.get(key, user) && user.is_active) {
            result.push_back(user);
        }
    }
    return result;
}

};

#endif
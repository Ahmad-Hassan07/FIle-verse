#include <iostream>
#include <fstream>
#include <cstring>
#include <ctime>
#include <vector>
#include "../include/odf_types.hpp"
#include "../include/Config.h"
#include "../include/Security.h"

bool create_omni_file(const std::string& omni_path, const Config& config, Security& security) {
    uint64_t total_size = config.get_uint64("total_size", 104857600);
    uint64_t header_size = 512;
    uint64_t block_size = 65536;
    uint32_t max_users = config.get_int("max_users", 50);
    uint32_t max_files = config.get_int("max_files", 1000);
    
    std::string admin_username = "admin";
    std::string admin_password = "admin123";
    
    std::ofstream file(omni_path, std::ios::binary | std::ios::trunc);
    if (!file.is_open()) {
        std::cerr << "Failed to create file: " << omni_path << std::endl;
        return false;
    }
    
    // Write header
    OMNIHeader header(0x00010000, total_size, header_size, block_size);
    std::strncpy(header.magic, "OMNIFS01", 8);
    std::strncpy(header.student_id, "bsai24007", 31);
    header.student_id[31] = '\0';
    
    time_t now = std::time(nullptr);
    struct tm* timeinfo = std::localtime(&now);
    char date_buffer[16];
    std::strftime(date_buffer, 16, "%Y-%m-%d", timeinfo);
    std::strncpy(header.submission_date, date_buffer, 15);
    header.submission_date[15] = '\0';
    
    header.user_table_offset = header_size;
    header.max_users = max_users;
    header.file_state_storage_offset = 0;
    header.change_log_offset = 0;
    
    std::memset(header.config_hash, 0, 64);
    header.config_timestamp = now;
    std::memset(header.reserved, 0, 328);
    
    file.write(reinterpret_cast<char*>(&header), sizeof(OMNIHeader));
    
    // Pad header to 512 bytes
    size_t header_actual_size = sizeof(OMNIHeader);
    if (header_actual_size < 512) {
        std::vector<char> padding(512 - header_actual_size, 0);
        file.write(padding.data(), padding.size());
        std::cout << "[Format] Added " << (512 - header_actual_size) << " bytes padding to header" << std::endl;
    }
    
    // Write admin user
    UserInfo admin;
    std::memset(&admin, 0, sizeof(UserInfo));
    std::strncpy(admin.username, admin_username.c_str(), 31);
    admin.username[31] = '\0';
    std::strncpy(admin.password_hash, admin_password.c_str(), 63);
    admin.password_hash[63] = '\0';
    admin.role = UserRole::ADMIN;
    admin.created_time = now;
    admin.last_login = 0;
    admin.is_active = 1;
    std::memset(admin.reserved, 0, sizeof(admin.reserved));
    
    file.write(reinterpret_cast<char*>(&admin), sizeof(UserInfo));
    std::cout << "[Format] Admin user written" << std::endl;
    
    // Write empty users
    UserInfo empty_user;
    std::memset(&empty_user, 0, sizeof(UserInfo));
    empty_user.is_active = 0;
    for (uint32_t i = 1; i < max_users; i++) {
        file.write(reinterpret_cast<char*>(&empty_user), sizeof(UserInfo));
    }
    
    // Write metadata entries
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
    };
    
    // Root directory entry (index 1)
    MetadataEntry root_entry;
    std::memset(&root_entry, 0, sizeof(MetadataEntry));
    root_entry.validity_flag = 0;  // 0 = valid
    root_entry.type_flag = 1;      // 1 = directory
    root_entry.parent_index = 0;
    std::strncpy(root_entry.short_name, "/", 11);
    root_entry.short_name[11] = '\0';
    root_entry.start_index = 1;    // Points to block 1
    root_entry.total_size = 0;
    root_entry.permissions = 0755;
    std::strncpy(root_entry.owner, admin_username.c_str(), 31);
    root_entry.owner[31] = '\0';
    root_entry.created_time = now;
    root_entry.modified_time = now;
    root_entry.inode = 1;
    
    file.write(reinterpret_cast<char*>(&root_entry), sizeof(MetadataEntry));
    std::cout << "[Format] Root directory entry written (index 1)" << std::endl;
    
    // Write remaining empty metadata entries
    MetadataEntry empty_entry;
    std::memset(&empty_entry, 0, sizeof(MetadataEntry));
    empty_entry.validity_flag = 1;  // 1 = free/invalid
    for (uint32_t i = 1; i < max_files; i++) {
        file.write(reinterpret_cast<char*>(&empty_entry), sizeof(MetadataEntry));
    }
    
    // Calculate offsets
    uint64_t metadata_area_size = max_files * sizeof(MetadataEntry);
    uint64_t remaining_size = total_size - header_size - (max_users * sizeof(UserInfo)) - metadata_area_size;
    uint32_t total_blocks = remaining_size / block_size;
    uint64_t free_space_area_size = (total_blocks + 7) / 8;
    
    std::cout << "[Format] Total blocks: " << total_blocks << std::endl;
    std::cout << "[Format] Free space map size: " << free_space_area_size << " bytes" << std::endl;
    
    // Write free space bitmap (mark block 1 as used for root directory)
    for (uint64_t i = 0; i < free_space_area_size; i++) {
        uint8_t byte_val = 0x00;
        if (i == 0) {
            byte_val = 0x01;  // Mark block 1 as used (bit 0 = 1)
        }
        file.write(reinterpret_cast<char*>(&byte_val), 1);
    }
    std::cout << "[Format] Free space bitmap written (block 1 marked as used)" << std::endl;
    
    // Write Block 1 (root directory block) - NO ENCODING for initialization!
    struct BlockHeader {
        uint32_t next_block;
        uint8_t data[65532];
    };
    
    BlockHeader root_block;
    root_block.next_block = 0;
    std::memset(root_block.data, 0, 65532);
    
    // Encode the block
    uint8_t encoded_block[65536];
    std::memcpy(encoded_block, &root_block.next_block, 4);
    std::memcpy(encoded_block + 4, root_block.data, 65532);
    security.encode(encoded_block + 4, 65532);
    
    file.write(reinterpret_cast<char*>(encoded_block), block_size);
    std::cout << "[Format] Root directory block 1 written and encoded" << std::endl;
    
    // Write remaining empty blocks
    BlockHeader empty_block;
    empty_block.next_block = 0;
    std::memset(empty_block.data, 0, 65532);
    
    uint8_t empty_encoded[65536];
    std::memcpy(empty_encoded, &empty_block.next_block, 4);
    std::memcpy(empty_encoded + 4, empty_block.data, 65532);
    security.encode(empty_encoded + 4, 65532);
    
    uint64_t content_area_size = remaining_size - free_space_area_size;
    uint64_t blocks_to_write = (content_area_size / block_size) - 1;  // -1 because we already wrote block 1
    
    for (uint64_t i = 0; i < blocks_to_write; i++) {
        file.write(reinterpret_cast<char*>(empty_encoded), block_size);
    }
    
    file.close();
    
    std::cout << "========================================" << std::endl;
    std::cout << "   OMNI File System Created Successfully" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "File: " << omni_path << std::endl;
    std::cout << "Total Size: " << total_size << " bytes" << std::endl;
    std::cout << "Block Size: " << block_size << " bytes" << std::endl;
    std::cout << "Max Users: " << max_users << std::endl;
    std::cout << "Max Files: " << max_files << std::endl;
    std::cout << "Total Blocks: " << total_blocks << std::endl;
    std::cout << "Admin User: " << admin_username << std::endl;
    std::cout << "Admin Password: " << admin_password << std::endl;
    std::cout << "Student ID: bsai24007" << std::endl;
    std::cout << "========================================" << std::endl;
    
    return true;
}

int main(int argc, char* argv[]) {
    if (argc < 3) {
        std::cerr << "Usage: " << argv[0] << " <omni_file> <config_file>" << std::endl;
        return 1;
    }
    
    std::string omni_path = argv[1];
    std::string config_path = argv[2];
    
    Config config;
    if (!config.load(config_path)) {
        std::cerr << "Failed to load configuration file: " << config_path << std::endl;
        return 1;
    }
    
    Security security;
    
    if (!create_omni_file(omni_path, config, security)) {
        return 1;
    }
    
    return 0;
}
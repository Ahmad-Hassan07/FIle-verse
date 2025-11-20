#ifndef REQUEST_HANDLER_H
#define REQUEST_HANDLER_H

#include <string>
#include <sstream>
#include <vector>
#include "../include/FileSystem.h"
#include "../include/Session.h"

class RequestHandler {
private:
    FileSystemInstance* fs_instance;
    SessionManager* session_manager;
    Security* security;
    
    std::string json_escape(const std::string& str) {
        std::string result;
        for (char c : str) {
            if (c == '"') result += "\\\"";
            else if (c == '\\') result += "\\\\";
            else if (c == '\n') result += "\\n";
            else if (c == '\r') result += "\\r";
            else if (c == '\t') result += "\\t";
            else result += c;
        }
        return result;
    }
    
    std::string parse_json_string(const std::string& json, const std::string& key) {
        std::string search = "\"" + key + "\"";
        size_t pos = json.find(search);
        if (pos == std::string::npos) return "";
        
        pos = json.find(":", pos);
        if (pos == std::string::npos) return "";
        
        pos = json.find("\"", pos);
        if (pos == std::string::npos) return "";
        pos++;
        
        size_t end_pos = pos;
        while (end_pos < json.length()) {
            if (json[end_pos] == '"' && (end_pos == 0 || json[end_pos - 1] != '\\')) {
                break;
            }
            end_pos++;
        }
        
        return json.substr(pos, end_pos - pos);
    }
    
    int parse_json_int(const std::string& json, const std::string& key) {
        std::string search = "\"" + key + "\"";
        size_t pos = json.find(search);
        if (pos == std::string::npos) return 0;
        
        pos = json.find(":", pos);
        if (pos == std::string::npos) return 0;
        pos++;
        
        while (pos < json.length() && (json[pos] == ' ' || json[pos] == '\t')) pos++;
        
        size_t end_pos = pos;
        while (end_pos < json.length() && (isdigit(json[end_pos]) || json[end_pos] == '-')) {
            end_pos++;
        }
        
        if (end_pos == pos) return 0;
        
        return std::stoi(json.substr(pos, end_pos - pos));
    }
    
    std::string create_error_response(const std::string& operation, const std::string& request_id, int error_code, const std::string& message) {
        std::stringstream ss;
        ss << "{";
        ss << "\"status\":\"error\",";
        ss << "\"operation\":\"" << operation << "\",";
        ss << "\"request_id\":\"" << json_escape(request_id) << "\",";
        ss << "\"error_code\":" << error_code << ",";
        ss << "\"error_message\":\"" << json_escape(message) << "\"";
        ss << "}";
        return ss.str();
    }
    
    std::string create_success_response(const std::string& operation, const std::string& request_id, const std::string& data) {
        std::stringstream ss;
        ss << "{";
        ss << "\"status\":\"success\",";
        ss << "\"operation\":\"" << operation << "\",";
        ss << "\"request_id\":\"" << json_escape(request_id) << "\"";
        if (!data.empty()) {
            ss << ",\"data\":" << data;
        }
        ss << "}";
        return ss.str();
    }
    
    std::string handle_user_login(const std::string& json, const std::string& request_id) {
        std::string username = parse_json_string(json, "username");
        std::string password = parse_json_string(json, "password");
        
        if (username.empty() || password.empty()) {
            return create_error_response("user_login", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_OPERATION), "Username and password required");
        }
        
        UserInfo user;
        if (!fs_instance->get_user(username, user)) {
            return create_error_response("user_login", request_id, static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND), "User not found");
        }
        
        if (!user.is_active) {
            return create_error_response("user_login", request_id, static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND), "User account inactive");
        }
        
        if (std::strcmp(user.password_hash, password.c_str()) != 0) {
            return create_error_response("user_login", request_id, static_cast<int>(OFSErrorCodes::ERROR_PERMISSION_DENIED), "Invalid password");
        }
        
        std::string session_id = session_manager->create_session(user);
        
        std::stringstream data;
        data << "{";
        data << "\"session_id\":\"" << json_escape(session_id) << "\",";
        data << "\"username\":\"" << json_escape(std::string(user.username)) << "\",";
        data << "\"role\":\"" << (user.role == UserRole::ADMIN ? "admin" : "normal") << "\"";
        data << "}";
        
        return create_success_response("user_login", request_id, data.str());
    }
    
    std::string handle_user_logout(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        
        if (session_id.empty()) {
            return create_error_response("user_logout", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Session ID required");
        }
        
        session_manager->end_session(session_id);
        
        return create_success_response("user_logout", request_id, "{}");
    }
    
    std::string handle_user_create(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        std::string username = parse_json_string(json, "username");
        std::string password = parse_json_string(json, "password");
        std::string role_str = parse_json_string(json, "role");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("user_create", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        if (session_user.role != UserRole::ADMIN) {
            return create_error_response("user_create", request_id, static_cast<int>(OFSErrorCodes::ERROR_PERMISSION_DENIED), "Admin access required");
        }
        
        UserInfo existing;
        if (fs_instance->get_user(username, existing)) {
            return create_error_response("user_create", request_id, static_cast<int>(OFSErrorCodes::ERROR_FILE_EXISTS), "User already exists");
        }
        
        UserRole role = (role_str == "admin") ? UserRole::ADMIN : UserRole::NORMAL;
        
        UserInfo new_user(username, password, role, std::time(nullptr));
        
        if (!fs_instance->add_user(new_user)) {
            return create_error_response("user_create", request_id, static_cast<int>(OFSErrorCodes::ERROR_IO_ERROR), "Failed to create user");
        }
        
        return create_success_response("user_create", request_id, "{}");
    }
    
    std::string handle_user_delete(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        std::string username = parse_json_string(json, "username");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("user_delete", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        if (session_user.role != UserRole::ADMIN) {
            return create_error_response("user_delete", request_id, static_cast<int>(OFSErrorCodes::ERROR_PERMISSION_DENIED), "Admin access required");
        }
        
        if (!fs_instance->remove_user(username)) {
            return create_error_response("user_delete", request_id, static_cast<int>(OFSErrorCodes::ERROR_NOT_FOUND), "User not found");
        }
        
        return create_success_response("user_delete", request_id, "{}");
    }
    
    std::string handle_user_list(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("user_list", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        if (session_user.role != UserRole::ADMIN) {
            return create_error_response("user_list", request_id, static_cast<int>(OFSErrorCodes::ERROR_PERMISSION_DENIED), "Admin access required");
        }
        
        std::vector<UserInfo> users = fs_instance->get_all_users();
        
        std::stringstream data;
        data << "{\"users\":[";
        for (size_t i = 0; i < users.size(); i++) {
            if (i > 0) data << ",";
            data << "{";
            data << "\"username\":\"" << json_escape(std::string(users[i].username)) << "\",";
            data << "\"role\":\"" << (users[i].role == UserRole::ADMIN ? "admin" : "normal") << "\",";
            data << "\"created_time\":" << users[i].created_time << ",";
            data << "\"last_login\":" << users[i].last_login;
            data << "}";
        }
        data << "]}";
        
        return create_success_response("user_list", request_id, data.str());
    }
    
    std::string handle_file_create(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        std::string path = parse_json_string(json, "path");
        std::string content = parse_json_string(json, "content");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("file_create", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        int result = fs_instance->create_file(std::string(session_user.username), path, content.c_str(), content.length());
        
        if (result != static_cast<int>(OFSErrorCodes::SUCCESS)) {
            return create_error_response("file_create", request_id, result, "Failed to create file");
        }
        
        return create_success_response("file_create", request_id, "{}");
    }
    
    std::string handle_file_read(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        std::string path = parse_json_string(json, "path");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("file_read", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        char* buffer = nullptr;
        size_t size = 0;
        
        int result = fs_instance->read_file(std::string(session_user.username), path, &buffer, &size);
        
        if (result != static_cast<int>(OFSErrorCodes::SUCCESS)) {
            return create_error_response("file_read", request_id, result, "Failed to read file");
        }
        
        std::string content(buffer, size);
        delete[] buffer;
        
        std::stringstream data;
        data << "{";
        data << "\"content\":\"" << json_escape(content) << "\",";
        data << "\"size\":" << size;
        data << "}";
        
        return create_success_response("file_read", request_id, data.str());
    }
    
    std::string handle_file_edit(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        std::string path = parse_json_string(json, "path");
        std::string content = parse_json_string(json, "content");
        int index = parse_json_int(json, "index");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("file_edit", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        int result = fs_instance->edit_file(std::string(session_user.username), path, content.c_str(), content.length(), index);
        
        if (result != static_cast<int>(OFSErrorCodes::SUCCESS)) {
            return create_error_response("file_edit", request_id, result, "Failed to edit file");
        }
        
        return create_success_response("file_edit", request_id, "{}");
    }
    
    std::string handle_file_delete(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        std::string path = parse_json_string(json, "path");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("file_delete", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        int result = fs_instance->delete_file(std::string(session_user.username), path);
        
        if (result != static_cast<int>(OFSErrorCodes::SUCCESS)) {
            return create_error_response("file_delete", request_id, result, "Failed to delete file");
        }
        
        return create_success_response("file_delete", request_id, "{}");
    }
    
    std::string handle_file_truncate(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        std::string path = parse_json_string(json, "path");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("file_truncate", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        int result = fs_instance->truncate_file(std::string(session_user.username), path);
        
        if (result != static_cast<int>(OFSErrorCodes::SUCCESS)) {
            return create_error_response("file_truncate", request_id, result, "Failed to truncate file");
        }
        
        return create_success_response("file_truncate", request_id, "{}");
    }
    
    std::string handle_file_rename(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        std::string old_path = parse_json_string(json, "old_path");
        std::string new_path = parse_json_string(json, "new_path");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("file_rename", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        int result = fs_instance->rename_file(std::string(session_user.username), old_path, new_path);
        
        if (result != static_cast<int>(OFSErrorCodes::SUCCESS)) {
            return create_error_response("file_rename", request_id, result, "Failed to rename file");
        }
        
        return create_success_response("file_rename", request_id, "{}");
    }
    
    std::string handle_file_exists(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        std::string path = parse_json_string(json, "path");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("file_exists", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        int result = fs_instance->file_exists(path);
        
        std::stringstream data;
        data << "{\"exists\":" << (result == static_cast<int>(OFSErrorCodes::SUCCESS) ? "true" : "false") << "}";
        
        return create_success_response("file_exists", request_id, data.str());
    }
    
    std::string handle_dir_create(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        std::string path = parse_json_string(json, "path");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("dir_create", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        int result = fs_instance->create_directory(std::string(session_user.username), path);
        
        if (result != static_cast<int>(OFSErrorCodes::SUCCESS)) {
            return create_error_response("dir_create", request_id, result, "Failed to create directory");
        }
        
        return create_success_response("dir_create", request_id, "{}");
    }
    
    std::string handle_dir_list(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        std::string path = parse_json_string(json, "path");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("dir_list", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        FileEntry* entries = nullptr;
        int count = 0;
        
        int result = fs_instance->list_directory(std::string(session_user.username), path, &entries, &count);
        
        if (result != static_cast<int>(OFSErrorCodes::SUCCESS)) {
            return create_error_response("dir_list", request_id, result, "Failed to list directory");
        }
        
        std::stringstream data;
        data << "{\"entries\":[";
        for (int i = 0; i < count; i++) {
            if (i > 0) data << ",";
            data << "{";
            data << "\"name\":\"" << json_escape(std::string(entries[i].name)) << "\",";
            data << "\"type\":\"" << (entries[i].type == 0 ? "file" : "directory") << "\",";
            data << "\"size\":" << entries[i].size << ",";
            data << "\"permissions\":" << entries[i].permissions << ",";
            data << "\"owner\":\"" << json_escape(std::string(entries[i].owner)) << "\",";
            data << "\"created_time\":" << entries[i].created_time << ",";
            data << "\"modified_time\":" << entries[i].modified_time;
            data << "}";
        }
        data << "]}";
        
        if (entries) {
            delete[] entries;
        }
        
        return create_success_response("dir_list", request_id, data.str());
    }
    
    std::string handle_dir_delete(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        std::string path = parse_json_string(json, "path");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("dir_delete", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        int result = fs_instance->delete_directory(std::string(session_user.username), path);
        
        if (result != static_cast<int>(OFSErrorCodes::SUCCESS)) {
            return create_error_response("dir_delete", request_id, result, "Failed to delete directory");
        }
        
        return create_success_response("dir_delete", request_id, "{}");
    }
    
    std::string handle_dir_exists(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        std::string path = parse_json_string(json, "path");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("dir_exists", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        int result = fs_instance->directory_exists(path);
        
        std::stringstream data;
        data << "{\"exists\":" << (result == static_cast<int>(OFSErrorCodes::SUCCESS) ? "true" : "false") << "}";
        
        return create_success_response("dir_exists", request_id, data.str());
    }
    
    std::string handle_get_metadata(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        std::string path = parse_json_string(json, "path");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("get_metadata", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        FileMetadata meta;
        int result = fs_instance->get_metadata(std::string(session_user.username), path, &meta);
        
        if (result != static_cast<int>(OFSErrorCodes::SUCCESS)) {
            return create_error_response("get_metadata", request_id, result, "Failed to get metadata");
        }
        
        std::stringstream data;
        data << "{";
        data << "\"path\":\"" << json_escape(std::string(meta.path)) << "\",";
        data << "\"name\":\"" << json_escape(std::string(meta.entry.name)) << "\",";
        data << "\"type\":\"" << (meta.entry.type == 0 ? "file" : "directory") << "\",";
        data << "\"size\":" << meta.entry.size << ",";
        data << "\"permissions\":" << meta.entry.permissions << ",";
        data << "\"owner\":\"" << json_escape(std::string(meta.entry.owner)) << "\",";
        data << "\"created_time\":" << meta.entry.created_time << ",";
        data << "\"modified_time\":" << meta.entry.modified_time << ",";
        data << "\"blocks_used\":" << meta.blocks_used << ",";
        data << "\"actual_size\":" << meta.actual_size;
        data << "}";
        
        return create_success_response("get_metadata", request_id, data.str());
    }
    
    std::string handle_set_permissions(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        std::string path = parse_json_string(json, "path");
        int permissions = parse_json_int(json, "permissions");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("set_permissions", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        int result = fs_instance->set_permissions(std::string(session_user.username), path, permissions);
        
        if (result != static_cast<int>(OFSErrorCodes::SUCCESS)) {
            return create_error_response("set_permissions", request_id, result, "Failed to set permissions");
        }
        
        return create_success_response("set_permissions", request_id, "{}");
    }
    
    std::string handle_get_stats(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        
        UserInfo session_user;
        if (!session_manager->validate_session(session_id, session_user)) {
            return create_error_response("get_stats", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        FSStats stats;
        int result = fs_instance->get_stats(&stats);
        
        if (result != static_cast<int>(OFSErrorCodes::SUCCESS)) {
            return create_error_response("get_stats", request_id, result, "Failed to get stats");
        }
        
        std::stringstream data;
        data << "{";
        data << "\"total_size\":" << stats.total_size << ",";
        data << "\"used_space\":" << stats.used_space << ",";
        data << "\"free_space\":" << stats.free_space << ",";
        data << "\"total_files\":" << stats.total_files << ",";
        data << "\"total_directories\":" << stats.total_directories << ",";
        data << "\"total_users\":" << stats.total_users << ",";
        data << "\"active_sessions\":" << session_manager->get_active_sessions() << ",";
        data << "\"fragmentation\":" << stats.fragmentation;
        data << "}";
        
        return create_success_response("get_stats", request_id, data.str());
    }
    
    std::string handle_get_session_info(const std::string& json, const std::string& request_id) {
        std::string session_id = parse_json_string(json, "session_id");
        
        SessionInfo info;
        if (!session_manager->get_session_info(session_id, info)) {
            return create_error_response("get_session_info", request_id, static_cast<int>(OFSErrorCodes::ERROR_INVALID_SESSION), "Invalid session");
        }
        
        std::stringstream data;
        data << "{";
        data << "\"session_id\":\"" << json_escape(std::string(info.session_id)) << "\",";
        data << "\"username\":\"" << json_escape(std::string(info.user.username)) << "\",";
        data << "\"role\":\"" << (info.user.role == UserRole::ADMIN ? "admin" : "normal") << "\",";
        data << "\"login_time\":" << info.login_time << ",";
        data << "\"last_activity\":" << info.last_activity << ",";
        data << "\"operations_count\":" << info.operations_count;
        data << "}";
        
        return create_success_response("get_session_info", request_id, data.str());
    }
    
public:
    RequestHandler(FileSystemInstance* fs, SessionManager* sm, Security* sec) 
        : fs_instance(fs), session_manager(sm), security(sec) {}
    
    std::string handle_request(const std::string& request) {
        std::string operation = parse_json_string(request, "operation");
        std::string request_id = parse_json_string(request, "request_id");
        
        if (operation == "user_login") return handle_user_login(request, request_id);
        if (operation == "user_logout") return handle_user_logout(request, request_id);
        if (operation == "user_create") return handle_user_create(request, request_id);
        if (operation == "user_delete") return handle_user_delete(request, request_id);
        if (operation == "user_list") return handle_user_list(request, request_id);
        if (operation == "file_create") return handle_file_create(request, request_id);
        if (operation == "file_read") return handle_file_read(request, request_id);
        if (operation == "file_edit") return handle_file_edit(request, request_id);
        if (operation == "file_delete") return handle_file_delete(request, request_id);
        if (operation == "file_truncate") return handle_file_truncate(request, request_id);
        if (operation == "file_rename") return handle_file_rename(request, request_id);
        if (operation == "file_exists") return handle_file_exists(request, request_id);
        if (operation == "dir_create") return handle_dir_create(request, request_id);
        if (operation == "dir_list") return handle_dir_list(request, request_id);
        if (operation == "dir_delete") return handle_dir_delete(request, request_id);
        if (operation == "dir_exists") return handle_dir_exists(request, request_id);
        if (operation == "get_metadata") return handle_get_metadata(request, request_id);
        if (operation == "set_permissions") return handle_set_permissions(request, request_id);
        if (operation == "get_stats") return handle_get_stats(request, request_id);
        if (operation == "get_session_info") return handle_get_session_info(request, request_id);
        
        return create_error_response(operation, request_id, static_cast<int>(OFSErrorCodes::ERROR_NOT_IMPLEMENTED), "Unknown operation");
    }
};

#endif
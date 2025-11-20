#ifndef SESSION_H
#define SESSION_H

#include "odf_types.hpp"
#include <string>
#include <ctime>
#include <random>
#include <sstream>
#include <iomanip>
#include "../../data_structures/HashTable.h"

class SessionManager {
private:
    struct Session {
        std::string session_id;
        UserInfo user;
        uint64_t login_time;
        uint64_t last_activity;
        uint32_t operations_count;
        
        Session() : login_time(0), last_activity(0), operations_count(0) {}
    };
    
    HashTable<std::vector<unsigned char>, Session> sessions;
    
    std::vector<unsigned char> str_to_vec(const std::string& s) {
        return std::vector<unsigned char>(s.begin(), s.end());
    }
    
    std::string generate_session_id(const std::string& username) {
        std::random_device rd;
        std::mt19937_64 gen(rd());
        std::uniform_int_distribution<uint64_t> dis;
        
        uint64_t rand_val = dis(gen);
        uint64_t time_val = static_cast<uint64_t>(std::time(nullptr));
        
        std::stringstream ss;
        ss << username << "_" << std::hex << time_val << "_" << std::hex << rand_val;
        
        return ss.str();
    }
    
public:
    SessionManager() {}
    
    std::string create_session(const UserInfo& user) {
        Session session;
        session.session_id = generate_session_id(std::string(user.username));
        session.user = user;
        session.login_time = std::time(nullptr);
        session.last_activity = session.login_time;
        session.operations_count = 0;
        
        sessions.put(str_to_vec(session.session_id), session);
        
        return session.session_id;
    }
    
    bool validate_session(const std::string& session_id, UserInfo& user) {
        Session session;
        if (!sessions.get(str_to_vec(session_id), session)) {
            return false;
        }
        
        user = session.user;
        session.last_activity = std::time(nullptr);
        session.operations_count++;
        sessions.put(str_to_vec(session_id), session);
        
        return true;
    }
    
    bool end_session(const std::string& session_id) {
        return sessions.erase(str_to_vec(session_id));
    }
    
    bool get_session_info(const std::string& session_id, SessionInfo& info) {
        Session session;
        if (!sessions.get(str_to_vec(session_id), session)) {
            return false;
        }
        
        std::strncpy(info.session_id, session.session_id.c_str(), 63);
        info.session_id[63] = '\0';
        info.user = session.user;
        info.login_time = session.login_time;
        info.last_activity = session.last_activity;
        info.operations_count = session.operations_count;
        std::memset(info.reserved, 0, sizeof(info.reserved));
        
        return true;
    }
    
    int get_active_sessions() const {
        return sessions.size();
    }
};

#endif
#ifndef CONFIG_H
#define CONFIG_H

#include <string>
#include <fstream>
#include <sstream>
#include <map>

class Config {
private:
    std::map<std::string, std::string> values;
    
    std::string trim(const std::string& str) {
        size_t first = str.find_first_not_of(" \t\r\n");
        if (first == std::string::npos) return "";
        size_t last = str.find_last_not_of(" \t\r\n");
        return str.substr(first, last - first + 1);
    }
    
public:
    bool load(const std::string& path) {
        std::ifstream file(path);
        if (!file.is_open()) return false;
        
        std::string line;
        while (std::getline(file, line)) {
            line = trim(line);
            if (line.empty() || line[0] == '#' || line[0] == '[') continue;
            
            size_t eq_pos = line.find('=');
            if (eq_pos != std::string::npos) {
                std::string key = trim(line.substr(0, eq_pos));
                std::string value = trim(line.substr(eq_pos + 1));
                
                if (!value.empty() && value[0] == '"') {
                    value = value.substr(1, value.length() - 2);
                }
                
                values[key] = value;
            }
        }
        
        file.close();
        return true;
    }
    
    std::string get(const std::string& key, const std::string& default_value = "") const {
        auto it = values.find(key);
        return (it != values.end()) ? it->second : default_value;
    }
    
    int get_int(const std::string& key, int default_value = 0) const {
        auto it = values.find(key);
        if (it != values.end()) {
            return std::stoi(it->second);
        }
        return default_value;
    }
    
    uint64_t get_uint64(const std::string& key, uint64_t default_value = 0) const {
        auto it = values.find(key);
        if (it != values.end()) {
            return std::stoull(it->second);
        }
        return default_value;
    }
    
    bool get_bool(const std::string& key, bool default_value = false) const {
        auto it = values.find(key);
        if (it != values.end()) {
            std::string val = it->second;
            return (val == "true" || val == "True" || val == "TRUE" || val == "1");
        }
        return default_value;
    }
};

#endif
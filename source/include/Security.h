#ifndef SECURITY_H
#define SECURITY_H

#include <cstdint>
#include <cstring>
#include <random>
#include <vector>

class Security {
private:
    uint8_t encode_table[256];
    uint8_t decode_table[256];
    std::vector<unsigned char> private_key;
    
public:
    Security() {
        for (int i = 0; i < 256; i++) {
            encode_table[i] = static_cast<uint8_t>(i);
            decode_table[i] = static_cast<uint8_t>(i);
        }
        
        std::random_device rd;
        std::mt19937 gen(rd());
        
        for (int i = 255; i > 0; i--) {
            std::uniform_int_distribution<> dis(0, i);
            int j = dis(gen);
            std::swap(encode_table[i], encode_table[j]);
        }
        
        for (int i = 0; i < 256; i++) {
            decode_table[encode_table[i]] = static_cast<uint8_t>(i);
        }
        
        std::uniform_int_distribution<> key_dis(0, 255);
        for (int i = 0; i < 64; i++) {
            private_key.push_back(static_cast<unsigned char>(key_dis(gen)));
        }
    }
    
    void encode(uint8_t* data, size_t size) {
        for (size_t i = 0; i < size; i++) {
            data[i] = encode_table[data[i]];
        }
    }
    
    void decode(uint8_t* data, size_t size) {
        for (size_t i = 0; i < size; i++) {
            data[i] = decode_table[data[i]];
        }
    }
    
    bool check_key(const std::vector<unsigned char>& key) const {
        if (key.size() != private_key.size()) return false;
        return std::memcmp(key.data(), private_key.data(), key.size()) == 0;
    }
    
    std::vector<unsigned char> get_key() const {
        return private_key;
    }
    
    void set_key(const std::vector<unsigned char>& key) {
        private_key = key;
    }
    
    void get_encode_table(uint8_t* table) const {
        std::memcpy(table, encode_table, 256);
    }
    
    void set_encode_table(const uint8_t* table) {
        std::memcpy(encode_table, table, 256);
        for (int i = 0; i < 256; i++) {
            decode_table[encode_table[i]] = static_cast<uint8_t>(i);
        }
    }
};

#endif
#include <iostream>
#include <fstream>
#include <cstring>
#include "../include/odf_types.hpp"
#include "../include/Config.h"
#include "../include/Security.h"
#include "../include/FileSystem.h"
#include "../include/Session.h"
#include "../server/server.h"
#include "../server/RequestHandler.h"

int main(int argc, char* argv[]) {
    if (argc < 3) {
        std::cerr << "Usage: " << argv[0] << " <omni_file> <config_file>" << std::endl;
        return 1;
    }
    
    std::string omni_path = argv[1];
    std::string config_path = argv[2];
    
    std::cout << "[Main] Loading configuration..." << std::endl;
    Config config;
    if (!config.load(config_path)) {
        std::cerr << "Failed to load configuration file: " << config_path << std::endl;
        return 1;
    }
    std::cout << "[Main] Configuration loaded" << std::endl;
    
    std::cout << "[Main] Checking .omni file..." << std::endl;
    std::ifstream omni_check(omni_path, std::ios::binary);
    if (!omni_check.good()) {
        std::cerr << "Error: .omni file does not exist: " << omni_path << std::endl;
        std::cerr << "Please create it first using: ./format " << omni_path << " " << config_path << std::endl;
        return 1;
    }
    omni_check.close();
    std::cout << "[Main] .omni file exists" << std::endl;
    
    std::cout << "[Main] Creating security instance..." << std::endl;
    Security security;
    std::cout << "[Main] Security instance created" << std::endl;
    
    std::cout << "[Main] Creating filesystem instance..." << std::endl;
    FileSystemInstance fs_instance(omni_path, &security);
    std::cout << "[Main] Filesystem instance created" << std::endl;
    
    std::cout << "[Main] Initializing filesystem..." << std::endl;
    if (!fs_instance.initialize()) {
        std::cerr << "Failed to initialize file system from: " << omni_path << std::endl;
        return 1;
    }
    std::cout << "[Main] Filesystem initialized successfully" << std::endl;
    
    std::cout << "[Main] Creating session manager..." << std::endl;
    SessionManager session_manager;
    std::cout << "[Main] Session manager created" << std::endl;
    
    std::cout << "[Main] Creating request handler..." << std::endl;
    RequestHandler handler(&fs_instance, &session_manager, &security);
    std::cout << "[Main] Request handler created" << std::endl;
    
    int port = config.get_int("port", 8080);
    
    std::cout << "========================================" << std::endl;
    std::cout << "    OFS Server Starting" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "OMNI File: " << omni_path << std::endl;
    std::cout << "Config: " << config_path << std::endl;
    std::cout << "Port: " << port << std::endl;
    std::cout << "Student ID: bsai24007" << std::endl;
    std::cout << "========================================" << std::endl;
    
    std::cout << "[Main] Creating server..." << std::endl;
    Server server(port, &handler);
    std::cout << "[Main] Server created" << std::endl;
    
    std::cout << "[Main] Starting server..." << std::endl;
    if (!server.start()) {
        std::cerr << "Failed to start server on port " << port << std::endl;
        return 1;
    }
    std::cout << "[Main] Server start() called successfully" << std::endl;
    
    std::cout << "Server is running on port " << port << std::endl;
    std::cout << "Press Ctrl+C to stop the server" << std::endl;
    std::cout << "========================================" << std::endl;
    
    server.wait();
    
    return 0;
}
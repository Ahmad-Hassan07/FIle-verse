#ifndef SERVER_H
#define SERVER_H

#include <string>
#include <cstring>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <thread>
#include <atomic>
#include <sstream>
#include <iostream>
#include <chrono>
#include "../../data_structures/Queue.h"
#include "RequestHandler.h"

struct ClientRequest {
    int client_socket;
    std::string request_data;
    
    ClientRequest() : client_socket(-1) {}
    ClientRequest(int sock, const std::string& data) : client_socket(sock), request_data(data) {}
};

class Server {
private:
    int server_socket;
    int port;
    std::atomic<bool> running;
    Queue<ClientRequest> request_queue;
    RequestHandler* handler;
    std::thread acceptor_thread;
    std::thread processor_thread;
    
    void accept_connections() {
        std::cout << "[Server] Accept thread started" << std::endl;
        while (running) {
            struct sockaddr_in client_addr;
            socklen_t client_len = sizeof(client_addr);
            
            int client_socket = accept(server_socket, (struct sockaddr*)&client_addr, &client_len);
            
            if (client_socket < 0) {
                if (running) {
                    std::cerr << "[Server] Accept error" << std::endl;
                    continue;
                }
                break;
            }
            
            std::cout << "[Server] Client connected: " << client_socket << std::endl;
            
            std::thread client_thread(&Server::handle_client, this, client_socket);
            client_thread.detach();
        }
        std::cout << "[Server] Accept thread stopped" << std::endl;
    }
    
    void handle_client(int client_socket) {
    try {
        char buffer[65536];
        std::memset(buffer, 0, sizeof(buffer));
        
        ssize_t bytes_read = recv(client_socket, buffer, sizeof(buffer) - 1, 0);
        
        std::cout << "[Server] Received " << bytes_read << " bytes from client " << client_socket << std::endl;
        
        if (bytes_read <= 0) {
            std::cerr << "[Server] No data received" << std::endl;
            close(client_socket);
            return;
        }
        
        buffer[bytes_read] = '\0';
        std::string raw_request(buffer);
        
        std::cout << "[Server] Raw request first line: " << raw_request.substr(0, raw_request.find('\n')) << std::endl;
        
        if (raw_request.find("OPTIONS") == 0) {
            std::cout << "[Server] Handling OPTIONS preflight request" << std::endl;
            
            std::string response = "HTTP/1.1 200 OK\r\n"
                                 "Access-Control-Allow-Origin: *\r\n"
                                 "Access-Control-Allow-Methods: POST, GET, OPTIONS\r\n"
                                 "Access-Control-Allow-Headers: Content-Type\r\n"
                                 "Access-Control-Max-Age: 86400\r\n"
                                 "Content-Length: 0\r\n"
                                 "Connection: close\r\n\r\n";
            
            send(client_socket, response.c_str(), response.length(), 0);
            close(client_socket);
            std::cout << "[Server] OPTIONS response sent" << std::endl;
            return;
        }
        
        std::string request_data;
        size_t body_start = raw_request.find("\r\n\r\n");
        if (body_start != std::string::npos) {
            request_data = raw_request.substr(body_start + 4);
        } else {
            request_data = raw_request;
        }
        
        if (request_data.empty() || request_data.find("{") == std::string::npos) {
            std::cerr << "[Server] Invalid request data" << std::endl;
            
            std::string response = "HTTP/1.1 400 Bad Request\r\n"
                                 "Content-Type: text/plain\r\n"
                                 "Access-Control-Allow-Origin: *\r\n"
                                 "Content-Length: 15\r\n"
                                 "Connection: close\r\n\r\n"
                                 "Invalid Request";
            send(client_socket, response.c_str(), response.length(), 0);
            close(client_socket);
            return;
        }
        
        std::cout << "[Server] Request data: " << request_data << std::endl;
        
        ClientRequest req(client_socket, request_data);
        request_queue.enqueue(req);
        
    } catch (const std::exception& e) {
        std::cerr << "[Server] Exception in handle_client: " << e.what() << std::endl;
        close(client_socket);
    }
}
    void process_requests() {
        std::cout << "[Server] Process thread started" << std::endl;
        while (running) {
            ClientRequest req;
            if (request_queue.dequeue(req)) {
                try {
                    std::cout << "[Server] Processing request for client " << req.client_socket << std::endl;
                    
                    std::string json_response = handler->handle_request(req.request_data);
                    
                    std::cout << "[Server] Response: " << json_response << std::endl;
                    
                    std::stringstream http_response;
                    http_response << "HTTP/1.1 200 OK\r\n";
                    http_response << "Content-Type: application/json\r\n";
                    http_response << "Access-Control-Allow-Origin: *\r\n";
                    http_response << "Access-Control-Allow-Methods: POST, GET, OPTIONS\r\n";
                    http_response << "Access-Control-Allow-Headers: Content-Type\r\n";
                    http_response << "Content-Length: " << json_response.length() << "\r\n";
                    http_response << "Connection: close\r\n";
                    http_response << "\r\n";
                    http_response << json_response;
                    
                    std::string response = http_response.str();
                    
                    ssize_t sent = send(req.client_socket, response.c_str(), response.length(), 0);
                    std::cout << "[Server] Sent " << sent << " bytes to client " << req.client_socket << std::endl;
                    
                    close(req.client_socket);
                    std::cout << "[Server] Client " << req.client_socket << " closed" << std::endl;
                    
                } catch (const std::exception& e) {
                    std::cerr << "[Server] Exception in process_requests: " << e.what() << std::endl;
                    close(req.client_socket);
                }
            } else {
                std::this_thread::sleep_for(std::chrono::milliseconds(10));
            }
        }
        std::cout << "[Server] Process thread stopped" << std::endl;
    }
    
public:
    Server(int p, RequestHandler* h) : server_socket(-1), port(p), running(false), handler(h) {}
    
    ~Server() {
        stop();
    }
    
    bool start() {
        server_socket = socket(AF_INET, SOCK_STREAM, 0);
        if (server_socket < 0) {
            std::cerr << "[Server] Failed to create socket" << std::endl;
            return false;
        }
        
        int opt = 1;
        if (setsockopt(server_socket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt)) < 0) {
            std::cerr << "[Server] Failed to set socket options" << std::endl;
            close(server_socket);
            return false;
        }
        
        struct sockaddr_in server_addr;
        std::memset(&server_addr, 0, sizeof(server_addr));
        server_addr.sin_family = AF_INET;
        server_addr.sin_addr.s_addr = INADDR_ANY;
        server_addr.sin_port = htons(port);
        
        if (bind(server_socket, (struct sockaddr*)&server_addr, sizeof(server_addr)) < 0) {
            std::cerr << "[Server] Failed to bind to port " << port << std::endl;
            close(server_socket);
            return false;
        }
        
        if (listen(server_socket, 20) < 0) {
            std::cerr << "[Server] Failed to listen" << std::endl;
            close(server_socket);
            return false;
        }
        
        running = true;
        
        acceptor_thread = std::thread(&Server::accept_connections, this);
        processor_thread = std::thread(&Server::process_requests, this);
        
        return true;
    }
    
    void stop() {
        running = false;
        
        if (server_socket >= 0) {
            shutdown(server_socket, SHUT_RDWR);
            close(server_socket);
            server_socket = -1;
        }
        
        if (acceptor_thread.joinable()) {
            acceptor_thread.join();
        }
        
        if (processor_thread.joinable()) {
            processor_thread.join();
        }
    }
    
    void wait() {
        if (acceptor_thread.joinable()) {
            acceptor_thread.join();
        }
        if (processor_thread.joinable()) {
            processor_thread.join();
        }
    }
};

#endif
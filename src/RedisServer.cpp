#include "RedisServer.h"

#include <chrono>
#include <csignal>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <vector>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
using SocketLength = int;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using SocketLength = socklen_t;
#endif

namespace tinyredis {

namespace {

std::atomic<RedisServer*> activeServer{nullptr};

void closeSocket(int socket) {
#ifdef _WIN32
    closesocket(static_cast<SOCKET>(socket));
#else
    close(socket);
#endif
}

bool sendAll(int socket, const std::string& data) {
    std::size_t sent = 0;
    while (sent < data.size()) {
#ifdef _WIN32
        int n = send(static_cast<SOCKET>(socket), data.data() + sent, static_cast<int>(data.size() - sent), 0);
#else
        ssize_t n = send(socket, data.data() + sent, data.size() - sent, 0);
#endif
        if (n <= 0) {
            return false;
        }
        sent += static_cast<std::size_t>(n);
    }
    return true;
}

void signalHandler(int) {
    if (auto* server = activeServer.load()) {
        server->stop();
    }
}

struct SocketRuntime {
    SocketRuntime() {
#ifdef _WIN32
        WSADATA data{};
        if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
            throw std::runtime_error("WSAStartup failed");
        }
#endif
    }

    ~SocketRuntime() {
#ifdef _WIN32
        WSACleanup();
#endif
    }
};

} // namespace

RedisServer::RedisServer(uint16_t port, std::string dumpPath)
    : port_(port), dumpPath_(std::move(dumpPath)) {}

RedisServer::~RedisServer() {
    stop();
    if (persistenceThread_.joinable()) {
        persistenceThread_.join();
    }
}

void RedisServer::stop() {
    running_.store(false);
}

int RedisServer::run() {
    SocketRuntime socketRuntime;
    database_.load(dumpPath_);

    int serverSocket = static_cast<int>(socket(AF_INET, SOCK_STREAM, 0));
    if (serverSocket < 0) {
        std::cerr << "Failed to create socket\n";
        return 1;
    }

    int opt = 1;
#ifdef _WIN32
    setsockopt(static_cast<SOCKET>(serverSocket), SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));
#else
    setsockopt(serverSocket, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#endif

    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_ANY);
    address.sin_port = htons(port_);

    if (bind(serverSocket, reinterpret_cast<sockaddr*>(&address), sizeof(address)) < 0) {
        std::cerr << "Failed to bind to port " << port_ << "\n";
        closeSocket(serverSocket);
        return 1;
    }

    if (listen(serverSocket, SOMAXCONN) < 0) {
        std::cerr << "Failed to listen on port " << port_ << "\n";
        closeSocket(serverSocket);
        return 1;
    }

    running_.store(true);
    activeServer.store(this);
    std::signal(SIGINT, signalHandler);
    std::signal(SIGTERM, signalHandler);
    persistenceThread_ = std::thread(&RedisServer::persistenceLoop, this);

    std::cout << "tinyredis listening on 0.0.0.0:" << port_ << "\n";
    acceptLoop(serverSocket);

    closeSocket(serverSocket);
    database_.save(dumpPath_);
    activeServer.store(nullptr);
    std::cout << "tinyredis stopped\n";
    return 0;
}

void RedisServer::acceptLoop(int serverSocket) {
    while (running_.load()) {
        sockaddr_in clientAddress{};
        SocketLength len = sizeof(clientAddress);
        int clientSocket = static_cast<int>(accept(serverSocket, reinterpret_cast<sockaddr*>(&clientAddress), &len));
        if (clientSocket < 0) {
            if (running_.load()) {
                std::cerr << "accept failed\n";
            }
            continue;
        }
        std::thread(&RedisServer::handleClient, this, clientSocket).detach();
    }
}

void RedisServer::handleClient(int clientSocket) {
    RedisCommandHandler handler(database_);
    RespParser parser;
    std::vector<char> buffer(4096);

    while (running_.load()) {
#ifdef _WIN32
        int received = recv(static_cast<SOCKET>(clientSocket), buffer.data(), static_cast<int>(buffer.size()), 0);
#else
        ssize_t received = recv(clientSocket, buffer.data(), buffer.size(), 0);
#endif
        if (received <= 0) {
            break;
        }

        try {
            parser.append(buffer.data(), static_cast<std::size_t>(received));
            while (auto request = parser.next()) {
                bool quit = false;
                try {
                    auto parts = commandParts(*request);
                    quit = !parts.empty() && toUpper(parts[0]) == "QUIT";
                } catch (...) {
                }
                RespValue response = handler.execute(*request);
                if (!sendAll(clientSocket, serializeResp(response))) {
                    closeSocket(clientSocket);
                    return;
                }
                if (quit) {
                    closeSocket(clientSocket);
                    return;
                }
            }
        } catch (const std::exception& ex) {
            sendAll(clientSocket, serializeResp(RespValue::error(std::string("ERR ") + ex.what())));
            break;
        }
    }

    closeSocket(clientSocket);
}

void RedisServer::persistenceLoop() {
    while (running_.load()) {
        for (int i = 0; i < 300 && running_.load(); ++i) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
        if (running_.load()) {
            database_.save(dumpPath_);
        }
    }
}

} // namespace tinyredis

#pragma once

#include "RedisCommandHandler.h"
#include "RedisDatabase.h"

#include <atomic>
#include <cstdint>
#include <string>
#include <thread>

namespace tinyredis {

class RedisServer {
public:
    explicit RedisServer(uint16_t port, std::string dumpPath = "dump.my_rdb");
    ~RedisServer();

    RedisServer(const RedisServer&) = delete;
    RedisServer& operator=(const RedisServer&) = delete;

    int run();
    void stop();

private:
    uint16_t port_;
    std::string dumpPath_;
    RedisDatabase database_;
    std::atomic<bool> running_{false};
    std::thread persistenceThread_;

    void acceptLoop(int serverSocket);
    void handleClient(int clientSocket);
    void persistenceLoop();
};

} // namespace tinyredis

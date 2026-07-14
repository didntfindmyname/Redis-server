#include "RedisServer.h"

#include <cstdint>
#include <iostream>
#include <string>

int main(int argc, char** argv) {
    uint16_t port = 6379;
    if (argc > 1) {
        try {
            int parsed = std::stoi(argv[1]);
            if (parsed <= 0 || parsed > 65535) {
                throw std::out_of_range("port out of range");
            }
            port = static_cast<uint16_t>(parsed);
        } catch (const std::exception&) {
            std::cerr << "Usage: tinyredis [port]\n";
            return 1;
        }
    }

    tinyredis::RedisServer server(port);
    return server.run();
}

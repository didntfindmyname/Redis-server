$ErrorActionPreference = "Stop"

New-Item -ItemType Directory -Force build | Out-Null

g++ -std=c++17 -Wall -Wextra -pedantic -Iinclude `
    src/Resp.cpp src/RedisDatabase.cpp src/RedisCommandHandler.cpp tests/test_core.cpp `
    -o build/tinyredis_tests.exe

g++ -std=c++17 -Wall -Wextra -pedantic -Iinclude `
    src/Resp.cpp src/RedisDatabase.cpp src/RedisCommandHandler.cpp src/RedisServer.cpp src/main.cpp `
    -lws2_32 -o build/tinyredis.exe

./build/tinyredis_tests.exe

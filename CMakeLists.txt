cmake_minimum_required(VERSION 3.15)
project(tinyredis LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

add_library(tinyredis_core
    src/RedisCommandHandler.cpp
    src/RedisDatabase.cpp
    src/Resp.cpp
)

target_include_directories(tinyredis_core PUBLIC include)

add_executable(tinyredis
    src/RedisServer.cpp
    src/main.cpp
)

target_link_libraries(tinyredis PRIVATE tinyredis_core)

if(WIN32)
    target_link_libraries(tinyredis PRIVATE ws2_32)
endif()

enable_testing()
add_executable(tinyredis_tests tests/test_core.cpp)
target_link_libraries(tinyredis_tests PRIVATE tinyredis_core)
add_test(NAME tinyredis_core_tests COMMAND tinyredis_tests)

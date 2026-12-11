cmake_minimum_required(VERSION 3.16)
project(BugHive LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

find_package(Threads REQUIRED)

add_executable(bughive
    src/main.cpp
    src/storage_engine.cpp
)

target_include_directories(bughive PRIVATE include)
target_link_libraries(bughive PRIVATE Threads::Threads)

if(WIN32)
    target_link_libraries(bughive PRIVATE ws2_32)
endif()
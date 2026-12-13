cmake_minimum_required(VERSION 3.20)
project(antifraud_system LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(PostgreSQL REQUIRED)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)

set(SOURCES
    src/gui/MainWindow.cpp
    src/gui/MainWindow.h
    src/auth/Auth.cpp
    src/storage/Database.cpp
    src/storage/TransactionStore.cpp
    src/record/RecordUtils.cpp
    src/structures/History.cpp
    src/structures/array.cpp
    src/structures/hash_table.cpp
)

add_executable(antifraud_system src/gui/main.cpp ${SOURCES})
add_executable(integration EXCLUDE_FROM_ALL tests/integration.cpp ${SOURCES})
foreach(target antifraud_system integration)
    target_include_directories(${target} PRIVATE src)
    target_link_libraries(${target} PRIVATE Qt6::Widgets PostgreSQL::PostgreSQL OpenSSL::Crypto)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
endforeach()

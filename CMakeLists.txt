cmake_minimum_required(VERSION 3.20)
project(antifraud_system LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

find_package(Qt6 REQUIRED COMPONENTS Widgets)
find_package(PostgreSQL REQUIRED)
find_package(OpenSSL 3 REQUIRED COMPONENTS Crypto)

file(GLOB_RECURSE SQL_FILES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/sql/*.sql")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${SQL_FILES}
    "${CMAKE_CURRENT_SOURCE_DIR}/packaging/embed-sql.sh")
set(SQL_HEADERS "${CMAKE_CURRENT_BINARY_DIR}/generated")
execute_process(
    COMMAND bash "${CMAKE_CURRENT_SOURCE_DIR}/packaging/embed-sql.sh"
        "${CMAKE_CURRENT_SOURCE_DIR}/sql" "${SQL_HEADERS}"
    COMMAND_ERROR_IS_FATAL ANY
)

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
    target_include_directories(${target} PRIVATE src "${SQL_HEADERS}")
    target_link_libraries(${target} PRIVATE Qt6::Widgets PostgreSQL::PostgreSQL OpenSSL::Crypto)
    target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
endforeach()

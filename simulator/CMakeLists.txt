cmake_minimum_required(VERSION 3.15)
project(riscv-simulator)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

if(WIN32)
    add_definitions(-DWIN32_LEAN_AND_MEAN)
    add_definitions(-D_CRT_SECURE_NO_WARNINGS)
endif()

set(SOURCES
    src/main.cpp
    src/riscv_simulator.cpp
    src/gdb_server.cpp
)

set(HEADERS
    src/riscv_simulator.h
    src/gdb_server.h
)

add_executable(riscv-simulator ${SOURCES} ${HEADERS})

if(WIN32)
    target_link_libraries(riscv-simulator ws2_32)
endif()

set_target_properties(riscv-simulator PROPERTIES RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR})

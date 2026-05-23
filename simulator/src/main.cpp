#include <iostream>
#include <cstdint>
#include <cstring>
#include <chrono>
#include <thread>
#include <csignal>
#include "riscv_simulator.h"
#include "gdb_server.h"

static volatile bool g_running = true;

void signal_handler(int) {
    g_running = false;
}

void load_test_program(RISCV32Simulator& sim) {
    uint32_t program[] = {
        0x00002197,
        0x80018193,
        0x00000593,
        0x00a00613,
        0x00c58663,
        0x00158593,
        0xff9ff06f,
        0x0000006f,
        0x00000013,
        0x00000013,
        0x00000013,
        0x00000013,
    };
    
    sim.load_program(reinterpret_cast<uint8_t*>(program), sizeof(program), 0x80000000);
    sim.set_pc(0x80000000);
}

int main(int argc, char* argv[]) {
    uint16_t port = 3333;
    bool debug_mode = false;
    
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--port") == 0 && i + 1 < argc) {
            port = static_cast<uint16_t>(atoi(argv[++i]));
        } else if (strcmp(argv[i], "--debug") == 0) {
            debug_mode = true;
        }
    }
    
    signal(SIGINT, signal_handler);
    
    std::cout << "RISC-V 32-bit Simulator" << std::endl;
    std::cout << "========================" << std::endl;
    
    RISCV32Simulator sim;
    load_test_program(sim);
    
    if (debug_mode) {
        std::cout << "Test program loaded:" << std::endl;
        for (uint32_t addr = 0x80000000; addr < 0x80000020; addr += 4) {
            uint8_t data[4];
            sim.read_memory(addr, data, 4);
            uint32_t inst = data[0] | (data[1] << 8) | (data[2] << 16) | (data[3] << 24);
            std::cout << "  0x" << std::hex << addr << ": 0x" << inst << std::endl;
        }
    }
    
    GDBServer gdb(sim, port);
    if (!gdb.start()) {
        std::cerr << "Failed to start GDB server" << std::endl;
        return 1;
    }
    
    std::cout << "GDB server started on port " << port << std::endl;
    std::cout << "Waiting for debugger connection..." << std::endl;
    
    while (g_running) {
        gdb.run_once();
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    
    std::cout << "Shutting down..." << std::endl;
    gdb.stop();
    
    return 0;
}

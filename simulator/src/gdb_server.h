#ifndef GDB_SERVER_H
#define GDB_SERVER_H

#include "riscv_simulator.h"
#include <string>
#include <cstdint>

#ifdef _WIN32
#include <winsock2.h>
#else
#include <sys/socket.h>
#include <netinet/in.h>
#include <unistd.h>
using SOCKET = int;
constexpr SOCKET INVALID_SOCKET = -1;
#endif

class GDBServer {
public:
    GDBServer(RISCV32Simulator& sim, uint16_t port = 3333);
    ~GDBServer();

    bool start();
    void stop();
    void run_once();
    bool is_connected() const { return client_socket_ != INVALID_SOCKET; }
    bool has_data() const;

private:
    RISCV32Simulator& simulator_;
    uint16_t port_;
    SOCKET server_socket_;
    SOCKET client_socket_;
    bool initialized_;

    std::string receive_packet();
    void send_packet(const std::string& data);
    void send_ack();
    void send_nack();
    
    uint8_t calculate_checksum(const std::string& data);
    std::string hex_encode(const uint8_t* data, size_t length);
    void hex_decode(const std::string& hex, uint8_t* out, size_t out_len);
    
    std::string handle_command(const std::string& cmd);
    std::string handle_read_registers();
    std::string handle_write_registers(const std::string& data);
    std::string handle_read_memory(const std::string& cmd);
    std::string handle_write_memory(const std::string& cmd);
    std::string handle_step();
    std::string handle_continue();
    std::string handle_insert_breakpoint(const std::string& cmd);
    std::string handle_remove_breakpoint(const std::string& cmd);
    std::string handle_query(const std::string& cmd);
    std::string handle_v_command(const std::string& cmd);
    std::string handle_read_register(const std::string& cmd);
    std::string handle_write_register(const std::string& cmd);
    
    uint32_t parse_hex(const std::string& hex_str);
};

#endif

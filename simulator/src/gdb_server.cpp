#include "gdb_server.h"
#include <cstdio>
#include <cstring>
#include <sstream>
#include <iostream>
#include <chrono>
#include <thread>

GDBServer::GDBServer(RISCV32Simulator& sim, uint16_t port)
    : simulator_(sim), port_(port), server_socket_(INVALID_SOCKET),
      client_socket_(INVALID_SOCKET), initialized_(false) {
}

GDBServer::~GDBServer() {
    stop();
}

bool GDBServer::start() {
#ifdef _WIN32
    WSADATA wsa_data;
    if (WSAStartup(MAKEWORD(2, 2), &wsa_data) != 0) {
        std::cerr << "WSAStartup failed" << std::endl;
        return false;
    }
#endif

    server_socket_ = socket(AF_INET, SOCK_STREAM, 0);
    if (server_socket_ == INVALID_SOCKET) {
        std::cerr << "Failed to create socket" << std::endl;
        return false;
    }

    int opt = 1;
#ifdef _WIN32
    setsockopt(server_socket_, SOL_SOCKET, SO_REUSEADDR, (const char*)&opt, sizeof(opt));
#else
    setsockopt(server_socket_, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
#endif

    sockaddr_in addr;
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port_);

    if (bind(server_socket_, (sockaddr*)&addr, sizeof(addr)) < 0) {
        std::cerr << "Bind failed on port " << port_ << std::endl;
#ifdef _WIN32
        closesocket(server_socket_);
#else
        close(server_socket_);
#endif
        return false;
    }

    if (listen(server_socket_, 1) < 0) {
        std::cerr << "Listen failed" << std::endl;
#ifdef _WIN32
        closesocket(server_socket_);
#else
        close(server_socket_);
#endif
        return false;
    }

    initialized_ = true;
    std::cout << "GDB server listening on port " << port_ << std::endl;
    
    u_long mode = 1;
#ifdef _WIN32
    ioctlsocket(server_socket_, FIONBIO, &mode);
#else
    fcntl(server_socket_, F_SETFL, O_NONBLOCK);
#endif

    return true;
}

void GDBServer::stop() {
    if (client_socket_ != INVALID_SOCKET) {
#ifdef _WIN32
        closesocket(client_socket_);
#else
        close(client_socket_);
#endif
        client_socket_ = INVALID_SOCKET;
    }
    if (server_socket_ != INVALID_SOCKET) {
#ifdef _WIN32
        closesocket(server_socket_);
        WSACleanup();
#else
        close(server_socket_);
#endif
        server_socket_ = INVALID_SOCKET;
    }
    initialized_ = false;
}

bool GDBServer::has_data() const {
    if (client_socket_ == INVALID_SOCKET) {
        return false;
    }
    
    fd_set readfds;
    FD_ZERO(&readfds);
    FD_SET(client_socket_, &readfds);
    
    timeval tv;
    tv.tv_sec = 0;
    tv.tv_usec = 0;
    
    return select(0, &readfds, nullptr, nullptr, &tv) > 0;
}

void GDBServer::run_once() {
    if (!initialized_) {
        return;
    }

    if (client_socket_ == INVALID_SOCKET) {
        sockaddr_in client_addr;
        socklen_t client_len = sizeof(client_addr);
        client_socket_ = accept(server_socket_, (sockaddr*)&client_addr, &client_len);
        
        if (client_socket_ != INVALID_SOCKET) {
            std::cout << "GDB client connected" << std::endl;
            u_long mode = 1;
#ifdef _WIN32
            ioctlsocket(client_socket_, FIONBIO, &mode);
#else
            fcntl(client_socket_, F_SETFL, O_NONBLOCK);
#endif
            send_ack();
        }
        return;
    }

    std::string packet = receive_packet();
    if (!packet.empty()) {
        std::string response = handle_command(packet);
        if (!response.empty()) {
            send_packet(response);
        }
    }
}

std::string GDBServer::receive_packet() {
    static std::string buffer;
    char recv_buf[1024];
    
    while (true) {
        int n = recv(client_socket_, recv_buf, sizeof(recv_buf) - 1, 0);
        if (n <= 0) {
            break;
        }
        recv_buf[n] = '\0';
        buffer += recv_buf;
    }

    if (buffer.empty()) {
        return "";
    }

    if (buffer[0] == '\x03') {
        buffer = buffer.substr(1);
        simulator_.halt();
        return "Ctrl+C";
    }

    if (buffer[0] == '+' || buffer[0] == '-') {
        buffer = buffer.substr(1);
        if (buffer.empty()) {
            return "";
        }
    }

    size_t dollar_pos = buffer.find('$');
    if (dollar_pos == std::string::npos) {
        buffer.clear();
        return "";
    }

    size_t hash_pos = buffer.find('#', dollar_pos);
    if (hash_pos == std::string::npos || hash_pos + 2 > buffer.size()) {
        return "";
    }

    std::string packet = buffer.substr(dollar_pos + 1, hash_pos - dollar_pos - 1);
    buffer = buffer.substr(hash_pos + 2);

    send_ack();
    return packet;
}

void GDBServer::send_packet(const std::string& data) {
    uint8_t checksum = calculate_checksum(data);
    char checksum_str[3];
    snprintf(checksum_str, sizeof(checksum_str), "%02x", checksum);
    
    std::string packet = "$" + data + "#" + checksum_str;
    send(client_socket_, packet.c_str(), (int)packet.size(), 0);
    
    char ack;
    int retries = 0;
    while (retries < 10) {
        int n = recv(client_socket_, &ack, 1, 0);
        if (n > 0 && ack == '+') {
            break;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(10));
        retries++;
    }
}

void GDBServer::send_ack() {
    char ack = '+';
    send(client_socket_, &ack, 1, 0);
}

void GDBServer::send_nack() {
    char nack = '-';
    send(client_socket_, &nack, 1, 0);
}

uint8_t GDBServer::calculate_checksum(const std::string& data) {
    uint8_t checksum = 0;
    for (char c : data) {
        checksum += (uint8_t)c;
    }
    return checksum;
}

std::string GDBServer::hex_encode(const uint8_t* data, size_t length) {
    static const char hex_digits[] = "0123456789abcdef";
    std::string result;
    result.reserve(length * 2);
    for (size_t i = 0; i < length; i++) {
        uint8_t lo = data[i] & 0x0F;
        uint8_t hi = (data[i] >> 4) & 0x0F;
        result += hex_digits[hi];
        result += hex_digits[lo];
    }
    return result;
}

void GDBServer::hex_decode(const std::string& hex, uint8_t* out, size_t out_len) {
    for (size_t i = 0; i < out_len && i * 2 + 1 < hex.size(); i++) {
        char hi = hex[i * 2];
        char lo = hex[i * 2 + 1];
        out[i] = (uint8_t)((hi >= 'a' ? hi - 'a' + 10 : hi - '0') << 4) |
                 (uint8_t)(lo >= 'a' ? lo - 'a' + 10 : lo - '0');
    }
}

uint32_t GDBServer::parse_hex(const std::string& hex_str) {
    uint32_t value = 0;
    for (char c : hex_str) {
        value = value * 16 + (c >= 'a' ? c - 'a' + 10 : c - '0');
    }
    return value;
}

std::string GDBServer::handle_command(const std::string& cmd) {
    if (cmd.empty()) {
        return "";
    }

    switch (cmd[0]) {
        case 'g':
            return handle_read_registers();
        case 'G':
            return handle_write_registers(cmd.substr(1));
        case 'p':
            return handle_read_register(cmd.substr(1));
        case 'P':
            return handle_write_register(cmd.substr(1));
        case 'm':
            return handle_read_memory(cmd.substr(1));
        case 'M':
            return handle_write_memory(cmd.substr(1));
        case 's':
            return handle_step();
        case 'c':
            return handle_continue();
        case 'Z':
            return handle_insert_breakpoint(cmd.substr(1));
        case 'z':
            return handle_remove_breakpoint(cmd.substr(1));
        case '?':
            return "S05";
        case 'q':
            return handle_query(cmd.substr(1));
        case 'v':
            return handle_v_command(cmd.substr(1));
        case 'k':
            stop();
            exit(0);
            return "";
        case 'H':
            return "OK";
        default:
            return "";
    }
}

std::string GDBServer::handle_read_registers() {
    uint8_t reg_data[33 * 4];
    
    for (int i = 0; i < 32; i++) {
        uint32_t val = simulator_.read_register(i);
        reg_data[i * 4] = val & 0xFF;
        reg_data[i * 4 + 1] = (val >> 8) & 0xFF;
        reg_data[i * 4 + 2] = (val >> 16) & 0xFF;
        reg_data[i * 4 + 3] = (val >> 24) & 0xFF;
    }
    
    uint32_t pc = simulator_.get_pc();
    reg_data[32 * 4] = pc & 0xFF;
    reg_data[32 * 4 + 1] = (pc >> 8) & 0xFF;
    reg_data[32 * 4 + 2] = (pc >> 16) & 0xFF;
    reg_data[32 * 4 + 3] = (pc >> 24) & 0xFF;
    
    return hex_encode(reg_data, sizeof(reg_data));
}

std::string GDBServer::handle_write_registers(const std::string& data) {
    uint8_t reg_data[33 * 4];
    hex_decode(data, reg_data, sizeof(reg_data));
    
    for (int i = 0; i < 32; i++) {
        uint32_t val = reg_data[i * 4] |
                       ((uint32_t)reg_data[i * 4 + 1] << 8) |
                       ((uint32_t)reg_data[i * 4 + 2] << 16) |
                       ((uint32_t)reg_data[i * 4 + 3] << 24);
        simulator_.write_register(i, val);
    }
    
    uint32_t pc = reg_data[32 * 4] |
                  ((uint32_t)reg_data[32 * 4 + 1] << 8) |
                  ((uint32_t)reg_data[32 * 4 + 2] << 16) |
                  ((uint32_t)reg_data[32 * 4 + 3] << 24);
    simulator_.set_pc(pc);
    
    return "OK";
}

std::string GDBServer::handle_read_register(const std::string& cmd) {
    uint32_t reg_num = parse_hex(cmd);
    uint32_t val;
    
    if (reg_num < 32) {
        val = simulator_.read_register((uint8_t)reg_num);
    } else if (reg_num == 32) {
        val = simulator_.get_pc();
    } else {
        val = simulator_.read_csr(reg_num);
    }
    
    uint8_t bytes[4];
    bytes[0] = val & 0xFF;
    bytes[1] = (val >> 8) & 0xFF;
    bytes[2] = (val >> 16) & 0xFF;
    bytes[3] = (val >> 24) & 0xFF;
    
    return hex_encode(bytes, 4);
}

std::string GDBServer::handle_write_register(const std::string& cmd) {
    size_t eq_pos = cmd.find('=');
    if (eq_pos == std::string::npos) {
        return "E00";
    }
    
    uint32_t reg_num = parse_hex(cmd.substr(0, eq_pos));
    std::string val_hex = cmd.substr(eq_pos + 1);
    
    uint8_t bytes[4];
    hex_decode(val_hex, bytes, 4);
    
    uint32_t val = bytes[0] |
                   ((uint32_t)bytes[1] << 8) |
                   ((uint32_t)bytes[2] << 16) |
                   ((uint32_t)bytes[3] << 24);
    
    if (reg_num < 32) {
        simulator_.write_register((uint8_t)reg_num, val);
    } else if (reg_num == 32) {
        simulator_.set_pc(val);
    } else {
        simulator_.write_csr(reg_num, val);
    }
    
    return "OK";
}

std::string GDBServer::handle_read_memory(const std::string& cmd) {
    size_t comma_pos = cmd.find(',');
    if (comma_pos == std::string::npos) {
        return "E00";
    }
    
    uint32_t addr = parse_hex(cmd.substr(0, comma_pos));
    uint32_t length = parse_hex(cmd.substr(comma_pos + 1));
    
    std::vector<uint8_t> data(length);
    if (!simulator_.read_memory(addr, data.data(), length)) {
        return "E01";
    }
    
    return hex_encode(data.data(), length);
}

std::string GDBServer::handle_write_memory(const std::string& cmd) {
    size_t comma_pos = cmd.find(',');
    size_t colon_pos = cmd.find(':');
    if (comma_pos == std::string::npos || colon_pos == std::string::npos) {
        return "E00";
    }
    
    uint32_t addr = parse_hex(cmd.substr(0, comma_pos));
    uint32_t length = parse_hex(cmd.substr(comma_pos + 1, colon_pos - comma_pos - 1));
    std::string data_hex = cmd.substr(colon_pos + 1);
    
    std::vector<uint8_t> data(length);
    hex_decode(data_hex, data.data(), length);
    
    if (!simulator_.write_memory(addr, data.data(), length)) {
        return "E01";
    }
    
    return "OK";
}

std::string GDBServer::handle_step() {
    simulator_.step();
    simulator_.set_state(RISCV32Simulator::RunState::STOPPED);
    return "S05";
}

std::string GDBServer::handle_continue() {
    simulator_.set_state(RISCV32Simulator::RunState::RUNNING);
    
    uint32_t current_pc = simulator_.get_pc();
    
    if (simulator_.has_breakpoint(current_pc)) {
        printf("Stepping over breakpoint at 0x%08X\n", current_pc);
        simulator_.step();
        if (simulator_.get_state() == RISCV32Simulator::RunState::HALTED) {
            return "S05";
        }
    }
    
    while (simulator_.get_state() == RISCV32Simulator::RunState::RUNNING) {
        if (simulator_.has_breakpoint(simulator_.get_pc())) {
            printf("Hit breakpoint at 0x%08X\n", simulator_.get_pc());
            break;
        }
        if (!simulator_.step()) {
            printf("Program halted at 0x%08X\n", simulator_.get_pc());
            break;
        }
        run_once();
    }
    
    simulator_.set_state(RISCV32Simulator::RunState::STOPPED);
    return "S05";
}

std::string GDBServer::handle_insert_breakpoint(const std::string& cmd) {
    size_t comma1 = cmd.find(',');
    size_t comma2 = cmd.find(',', comma1 + 1);
    if (comma1 == std::string::npos || comma2 == std::string::npos) {
        return "E00";
    }
    
    uint32_t type = parse_hex(cmd.substr(0, comma1));
    uint32_t addr = parse_hex(cmd.substr(comma1 + 1, comma2 - comma1 - 1));
    
    if (type == 0 || type == 1) {
        simulator_.add_breakpoint(addr);
        return "OK";
    }
    
    return "";
}

std::string GDBServer::handle_remove_breakpoint(const std::string& cmd) {
    size_t comma1 = cmd.find(',');
    size_t comma2 = cmd.find(',', comma1 + 1);
    if (comma1 == std::string::npos || comma2 == std::string::npos) {
        return "E00";
    }
    
    uint32_t type = parse_hex(cmd.substr(0, comma1));
    uint32_t addr = parse_hex(cmd.substr(comma1 + 1, comma2 - comma1 - 1));
    
    if (type == 0 || type == 1) {
        simulator_.remove_breakpoint(addr);
        return "OK";
    }
    
    return "";
}

std::string GDBServer::handle_query(const std::string& cmd) {
    if (cmd.substr(0, 10) == "Supported") {
        return "PacketSize=4096;qXfer:memory-map:read-;qXfer:features:read-";
    }
    if (cmd.substr(0, 6) == "fThread") {
        return "1";
    }
    if (cmd.substr(0, 6) == "sThread") {
        return "1";
    }
    if (cmd.substr(0, 7) == "C") {
        return "QC1";
    }
    if (cmd.substr(0, 8) == "Attached") {
        return "1";
    }
    return "";
}

std::string GDBServer::handle_v_command(const std::string& cmd) {
    if (cmd.substr(0, 7) == "Cont?") {
        return "vCont;c;s";
    }
    if (cmd.substr(0, 5) == "Cont") {
        if (cmd[5] == ';') {
            if (cmd[6] == 'c') {
                return handle_continue();
            } else if (cmd[6] == 's') {
                return handle_step();
            }
        }
    }
    if (cmd.substr(0, 8) == "MustReply") {
        return "";
    }
    return "";
}

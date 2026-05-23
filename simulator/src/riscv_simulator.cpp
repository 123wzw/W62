#include "riscv_simulator.h"
#include <cstring>
#include <cstdio>
#include <sstream>
#include <iomanip>

RISCV32Simulator::RISCV32Simulator() {
    memory_ = new uint8_t[MEMORY_SIZE];
    reset();
}

RISCV32Simulator::~RISCV32Simulator() {
    delete[] memory_;
}

void RISCV32Simulator::reset() {
    memset(x_, 0, sizeof(x_));
    pc_ = MEMORY_BASE;
    memset(memory_, 0, MEMORY_SIZE);
    csr_registers_.clear();
    breakpoints_.clear();
    state_ = RunState::STOPPED;
    exit_flag_ = false;
    
    x_[2] = MEMORY_BASE + MEMORY_SIZE - 16;
}

void RISCV32Simulator::load_program(const uint8_t* program, size_t size, uint32_t entry_point) {
    if (size > MEMORY_SIZE) {
        size = MEMORY_SIZE;
    }
    memcpy(memory_, program, size);
    pc_ = entry_point;
}

uint32_t RISCV32Simulator::read_register(uint8_t reg) const {
    if (reg == 0) return 0;
    return x_[reg];
}

void RISCV32Simulator::write_register(uint8_t reg, uint32_t value) {
    if (reg != 0 && reg < 32) {
        x_[reg] = value;
    }
}

uint32_t RISCV32Simulator::read_csr(uint32_t csr_addr) const {
    auto it = csr_registers_.find(csr_addr);
    if (it != csr_registers_.end()) {
        return it->second;
    }
    return 0;
}

void RISCV32Simulator::write_csr(uint32_t csr_addr, uint32_t value) {
    csr_registers_[csr_addr] = value;
}

bool RISCV32Simulator::read_memory(uint32_t address, uint8_t* data, size_t length) const {
    if (address < MEMORY_BASE || address + length > MEMORY_BASE + MEMORY_SIZE) {
        return false;
    }
    uint32_t offset = address - MEMORY_BASE;
    memcpy(data, memory_ + offset, length);
    return true;
}

bool RISCV32Simulator::write_memory(uint32_t address, const uint8_t* data, size_t length) {
    if (address < MEMORY_BASE || address + length > MEMORY_BASE + MEMORY_SIZE) {
        return false;
    }
    uint32_t offset = address - MEMORY_BASE;
    memcpy(memory_ + offset, data, length);
    return true;
}

void RISCV32Simulator::add_breakpoint(uint32_t address) {
    breakpoints_[address] = true;
}

void RISCV32Simulator::remove_breakpoint(uint32_t address) {
    breakpoints_.erase(address);
}

bool RISCV32Simulator::has_breakpoint(uint32_t address) const {
    return breakpoints_.find(address) != breakpoints_.end();
}

void RISCV32Simulator::clear_breakpoints() {
    breakpoints_.clear();
}

uint32_t RISCV32Simulator::fetch_instruction(uint32_t address) {
    uint32_t inst = 0;
    read_memory(address, reinterpret_cast<uint8_t*>(&inst), 4);
    return inst;
}

uint32_t RISCV32Simulator::sign_extend(uint32_t value, int bits) const {
    uint32_t m = 1u << (bits - 1);
    return (value ^ m) - m;
}

bool RISCV32Simulator::step() {
    if (pc_ < MEMORY_BASE || pc_ >= MEMORY_BASE + MEMORY_SIZE) {
        state_ = RunState::HALTED;
        return false;
    }

    uint32_t inst = fetch_instruction(pc_);
    uint32_t next_pc = pc_ + 4;

    if (inst == 0) {
        state_ = RunState::HALTED;
        return false;
    }

    bool result = execute_instruction(inst);
    
    if (x_[0] != 0) x_[0] = 0;
    
    if (pc_ == next_pc - 4) {
        pc_ = next_pc;
    }

    return result;
}

void RISCV32Simulator::run() {
    state_ = RunState::RUNNING;
    while (state_ == RunState::RUNNING && !exit_flag_) {
        if (has_breakpoint(pc_)) {
            state_ = RunState::STOPPED;
            break;
        }
        if (!step()) {
            break;
        }
    }
}

void RISCV32Simulator::halt() {
    exit_flag_ = true;
    state_ = RunState::STOPPED;
}

bool RISCV32Simulator::execute_instruction(uint32_t inst) {
    uint32_t opcode = inst & 0x7F;
    uint32_t rd = (inst >> 7) & 0x1F;
    uint32_t funct3 = (inst >> 12) & 0x7;
    uint32_t rs1 = (inst >> 15) & 0x1F;
    uint32_t rs2 = (inst >> 20) & 0x1F;
    uint32_t funct7 = (inst >> 25) & 0x7F;

    int32_t imm_i = sign_extend((inst >> 20) & 0xFFF, 12);
    int32_t imm_s = sign_extend(((inst >> 7) & 0x1F) | ((inst >> 20) & 0xFE0), 12);
    int32_t imm_b = sign_extend(((inst >> 8) & 0xF) | ((inst >> 20) & 0x7E0) | 
                                ((inst << 4) & 0x800) | ((inst >> 19) & 0x1000), 13);
    int32_t imm_u = inst & 0xFFFFF000;
    int32_t imm_j = sign_extend(((inst >> 21) & 0x3FF) | ((inst >> 9) & 0x800) | 
                                ((inst) & 0xFF000) | ((inst >> 11) & 0x100000), 21);

    switch (opcode) {
        case 0x37:
            x_[rd] = imm_u;
            break;
            
        case 0x17:
            x_[rd] = pc_ + imm_u;
            break;
            
        case 0x6F:
            x_[rd] = pc_ + 4;
            pc_ = pc_ + imm_j;
            break;
            
        case 0x67:
            x_[rd] = pc_ + 4;
            pc_ = (x_[rs1] + imm_i) & ~1;
            break;
            
        case 0x63: {
            bool taken = false;
            switch (funct3) {
                case 0x0: taken = (int32_t)x_[rs1] == (int32_t)x_[rs2]; break;
                case 0x1: taken = (int32_t)x_[rs1] != (int32_t)x_[rs2]; break;
                case 0x4: taken = (int32_t)x_[rs1] < (int32_t)x_[rs2]; break;
                case 0x5: taken = (int32_t)x_[rs1] >= (int32_t)x_[rs2]; break;
                case 0x6: taken = x_[rs1] < x_[rs2]; break;
                case 0x7: taken = x_[rs1] >= x_[rs2]; break;
            }
            if (taken) {
                pc_ = pc_ + imm_b;
            }
            break;
        }
            
        case 0x03: {
            uint32_t addr = x_[rs1] + imm_i;
            uint8_t data8;
            uint16_t data16;
            uint32_t data32;
            switch (funct3) {
                case 0x0:
                    read_memory(addr, &data8, 1);
                    x_[rd] = sign_extend(data8, 8);
                    break;
                case 0x1:
                    read_memory(addr, reinterpret_cast<uint8_t*>(&data16), 2);
                    x_[rd] = sign_extend(data16, 16);
                    break;
                case 0x2:
                    read_memory(addr, reinterpret_cast<uint8_t*>(&data32), 4);
                    x_[rd] = data32;
                    break;
                case 0x4:
                    read_memory(addr, &data8, 1);
                    x_[rd] = data8;
                    break;
                case 0x5:
                    read_memory(addr, reinterpret_cast<uint8_t*>(&data16), 2);
                    x_[rd] = data16;
                    break;
            }
            break;
        }
            
        case 0x23: {
            uint32_t addr = x_[rs1] + imm_s;
            switch (funct3) {
                case 0x0:
                    write_memory(addr, reinterpret_cast<const uint8_t*>(&x_[rs2]), 1);
                    break;
                case 0x1:
                    write_memory(addr, reinterpret_cast<const uint8_t*>(&x_[rs2]), 2);
                    break;
                case 0x2:
                    write_memory(addr, reinterpret_cast<const uint8_t*>(&x_[rs2]), 4);
                    break;
            }
            break;
        }
            
        case 0x13:
            switch (funct3) {
                case 0x0: x_[rd] = x_[rs1] + imm_i; break;
                case 0x1: x_[rd] = x_[rs1] << (imm_i & 0x1F); break;
                case 0x2: x_[rd] = ((int32_t)x_[rs1] < imm_i) ? 1 : 0; break;
                case 0x3: x_[rd] = (x_[rs1] < (uint32_t)imm_i) ? 1 : 0; break;
                case 0x4: x_[rd] = x_[rs1] ^ imm_i; break;
                case 0x5:
                    if (funct7 & 0x20) {
                        x_[rd] = (int32_t)x_[rs1] >> (imm_i & 0x1F);
                    } else {
                        x_[rd] = x_[rs1] >> (imm_i & 0x1F);
                    }
                    break;
                case 0x6: x_[rd] = x_[rs1] | imm_i; break;
                case 0x7: x_[rd] = x_[rs1] & imm_i; break;
            }
            break;
            
        case 0x33:
            switch (funct3) {
                case 0x0:
                    if (funct7 & 0x20) {
                        x_[rd] = x_[rs1] - x_[rs2];
                    } else {
                        x_[rd] = x_[rs1] + x_[rs2];
                    }
                    break;
                case 0x1: x_[rd] = x_[rs1] << (x_[rs2] & 0x1F); break;
                case 0x2: x_[rd] = ((int32_t)x_[rs1] < (int32_t)x_[rs2]) ? 1 : 0; break;
                case 0x3: x_[rd] = (x_[rs1] < x_[rs2]) ? 1 : 0; break;
                case 0x4: x_[rd] = x_[rs1] ^ x_[rs2]; break;
                case 0x5:
                    if (funct7 & 0x20) {
                        x_[rd] = (int32_t)x_[rs1] >> (x_[rs2] & 0x1F);
                    } else {
                        x_[rd] = x_[rs1] >> (x_[rs2] & 0x1F);
                    }
                    break;
                case 0x6: x_[rd] = x_[rs1] | x_[rs2]; break;
                case 0x7: x_[rd] = x_[rs1] & x_[rs2]; break;
            }
            break;
            
        case 0x73:
            break;
            
        default:
            printf("Unknown instruction: 0x%08X at PC=0x%08X\n", inst, pc_);
            return false;
    }

    return true;
}

std::string RISCV32Simulator::disassemble(uint32_t address, uint32_t inst) const {
    std::ostringstream oss;
    oss << std::hex << std::setfill('0') << std::setw(8) << inst;
    return oss.str();
}

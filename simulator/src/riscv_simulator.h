#ifndef RISCV_SIMULATOR_H
#define RISCV_SIMULATOR_H

#include <cstdint>
#include <cstddef>
#include <vector>
#include <unordered_map>
#include <string>

class RISCV32Simulator {
public:
    static constexpr uint32_t MEMORY_BASE = 0x80000000;
    static constexpr size_t MEMORY_SIZE = 16 * 1024 * 1024;

    enum class RunState {
        STOPPED,
        RUNNING,
        STEPPING,
        HALTED
    };

    RISCV32Simulator();
    ~RISCV32Simulator();

    void reset();
    void load_program(const uint8_t* program, size_t size, uint32_t entry_point = MEMORY_BASE);
    
    bool step();
    void run();
    void halt();
    
    uint32_t read_register(uint8_t reg) const;
    void write_register(uint8_t reg, uint32_t value);
    
    uint32_t read_csr(uint32_t csr_addr) const;
    void write_csr(uint32_t csr_addr, uint32_t value);
    
    bool read_memory(uint32_t address, uint8_t* data, size_t length) const;
    bool write_memory(uint32_t address, const uint8_t* data, size_t length);
    
    uint32_t get_pc() const { return pc_; }
    void set_pc(uint32_t value) { pc_ = value; }
    
    RunState get_state() const { return state_; }
    void set_state(RunState state) { state_ = state; }
    
    const uint8_t* get_memory() const { return memory_; }
    size_t get_memory_size() const { return MEMORY_SIZE; }

    void add_breakpoint(uint32_t address);
    void remove_breakpoint(uint32_t address);
    bool has_breakpoint(uint32_t address) const;
    void clear_breakpoints();

    std::string disassemble(uint32_t address, uint32_t instruction) const;

private:
    uint32_t x_[32];
    uint32_t pc_;
    uint8_t* memory_;
    
    std::unordered_map<uint32_t, uint32_t> csr_registers_;
    std::unordered_map<uint32_t, bool> breakpoints_;
    
    RunState state_;
    bool exit_flag_;

    uint32_t fetch_instruction(uint32_t address);
    bool execute_instruction(uint32_t inst);
    
    uint32_t sign_extend(uint32_t value, int bits) const;
};

#endif

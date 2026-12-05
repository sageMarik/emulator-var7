#include "CPU.h"
#include <bitset>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <sstream>

cpu::cpu(HarvardMemory& mem) : memory(mem)
{
    reset();
}

void cpu::reset()
{
    std::memset(R, 0, sizeof(R));
    RF = 0;
    PC = 0;
    IR = 0;

    opcode = OPCODE::NOP;
    mode   = ADDR_MODE::REG;
    op1    = 0;
    op2    = 0;
    op3    = 0;
    imm18  = 0;

    in1        = 0;
    in2        = 0;
    result     = 0;
    low_res    = 0;
    high_res   = 0;
    next_rf    = 0;
    jump_taken = false;
    halted     = false;
}

int32_t cpu::signExtend18(uint32_t raw18)
{
    if (raw18 & (1U << 17)) {
        return static_cast<int32_t>(raw18 | 0xFFFC0000U);
    }
    return static_cast<int32_t>(raw18);
}

void cpu::updateArithFlags(uint32_t a, uint32_t b, uint32_t res, bool isSub, bool carryIn)
{
    uint8_t flags = 0;
    if (!isSub) {
        uint64_t sum = static_cast<uint64_t>(a) + static_cast<uint64_t>(b) + (carryIn ? 1ULL : 0ULL);
        if ((sum >> 32) != 0) {
            flags |= (1U << 0); // CF
        }
        if (((~(a ^ b) & (a ^ res)) & 0x80000000U) != 0) {
            flags |= (1U << 1); // OF
        }
    } else {
        if (a < b) {
            flags |= (1U << 0); // CF (borrow)
        }
        if ((((a ^ b) & (a ^ res)) & 0x80000000U) != 0) {
            flags |= (1U << 1); // OF
        }
    }
    if (res == 0) {
        flags |= (1U << 2); // ZF
    }
    if ((res & 0x80000000U) != 0) {
        flags |= (1U << 3); // SF
    }
    next_rf = flags;
}

void cpu::fetch()
{
    IR = memory.readInstruction(PC);
}

void cpu::decode()
{
    opcode = static_cast<OPCODE>((IR >> 28) & 0xFU);
    mode   = static_cast<ADDR_MODE>((IR >> 26) & 0x3U);
    op1    = static_cast<uint8_t>((IR >> 22) & 0xFU);
    op2    = static_cast<uint8_t>((IR >> 18) & 0xFU);
    op3    = IR & 0x3FFFFU;
    imm18  = signExtend18(op3);

    in1 = (op2 < 8) ? R[op2] : 0;
    if (mode == ADDR_MODE::REG) {
        uint8_t r3 = static_cast<uint8_t>(op3 & 0xFU);
        in2 = (r3 < 8) ? R[r3] : 0;
    } else {
        in2 = static_cast<uint32_t>(imm18);
    }
}

void cpu::execute()
{
    next_rf    = RF;
    jump_taken = false;

    switch (opcode) {
        case OPCODE::NOP:
            break;

        case OPCODE::LOAD:
            if (mode == ADDR_MODE::DIRECT) {
                result = memory.readData(static_cast<uint16_t>(op3 & 0x3FFU));
            } else if (mode == ADDR_MODE::INDIRECT) {
                result = memory.readData(static_cast<uint16_t>(R[op2] & 0x3FFU));
            }
            break;

        case OPCODE::STORE:
            if (mode == ADDR_MODE::DIRECT) {
                memory.writeData(static_cast<uint16_t>(op3 & 0x3FFU), R[op1]);
            } else if (mode == ADDR_MODE::INDIRECT) {
                memory.writeData(static_cast<uint16_t>(R[op2] & 0x3FFU), R[op1]);
            }
            break;

        case OPCODE::MOV:
            if (mode == ADDR_MODE::REG) {
                result = R[op2];
            } else {
                result = static_cast<uint32_t>(imm18);
            }
            break;

        case OPCODE::ADD:
            result = in1 + in2;
            updateArithFlags(in1, in2, result, false, false);
            break;

        case OPCODE::SUB:
            result = in1 - in2;
            updateArithFlags(in1, in2, result, true, false);
            break;

        case OPCODE::ADC: {
            bool carryIn = (RF & 0x1U) != 0;
            result = in1 + in2 + (carryIn ? 1U : 0U);
            updateArithFlags(in1, in2, result, false, carryIn);
            break;
        }

        case OPCODE::MUL: {
            int64_t a = static_cast<int32_t>(in1);
            int64_t b = static_cast<int32_t>(in2);
            int64_t prod = a * b;
            uint64_t uprod = static_cast<uint64_t>(prod);
            low_res  = static_cast<uint32_t>(uprod & 0xFFFFFFFFULL);
            high_res = static_cast<uint32_t>((uprod >> 32) & 0xFFFFFFFFULL);

            uint8_t flags = 0;
            if (prod == 0) flags |= (1U << 2); // ZF
            if (prod < 0)  flags |= (1U << 3); // SF
            next_rf = flags;
            break;
        }

        case OPCODE::CMP: {
            uint32_t diff = in1 - in2;
            updateArithFlags(in1, in2, diff, true, false);
            break;
        }

        case OPCODE::JMP:
            jump_taken = true;
            break;

        case OPCODE::JZ:
            jump_taken = ((RF >> 2) & 1U) != 0;
            break;

        case OPCODE::JNZ:
            jump_taken = ((RF >> 2) & 1U) == 0;
            break;

        case OPCODE::JS:
            jump_taken = ((RF >> 3) & 1U) != 0;
            break;

        case OPCODE::JNS:
            jump_taken = ((RF >> 3) & 1U) == 0;
            break;

        case OPCODE::HALT:
            halted = true;
            break;
    }
}

void cpu::writeback()
{
    switch (opcode) {
        case OPCODE::LOAD:
        case OPCODE::MOV:
        case OPCODE::ADD:
        case OPCODE::SUB:
        case OPCODE::ADC:
            if (op1 < 8) {
                R[op1] = result;
            }
            PC += 1;
            break;

        case OPCODE::MUL:
            if (op1 < 8) {
                R[op1] = low_res;
            }
            if (op1 + 1 < 8) {
                R[op1 + 1] = high_res;
            }
            PC += 1;
            break;

        case OPCODE::JMP:
        case OPCODE::JZ:
        case OPCODE::JNZ:
        case OPCODE::JS:
        case OPCODE::JNS:
            if (jump_taken) {
                PC = static_cast<uint16_t>(op3 & 0x3FFU);
            } else {
                PC += 1;
            }
            break;

        case OPCODE::HALT:
            break;

        default:
            PC += 1;
            break;
    }

    RF = next_rf;
}

void cpu::step()
{
    if (halted) return;
    fetch();
    decode();
    execute();
    writeback();
}

void cpu::run(size_t max_steps)
{
    size_t step_num = 0;
    while (!halted && step_num < max_steps) {
        step_num++;
        step();
        printState(static_cast<int>(step_num));
    }
    if (!halted) {
        std::cout << "\n[WARNING] Достигнут лимит шагов (" << max_steps << "), выполнение прервано.\n";
    }
}

std::string cpu::disassembleWord(uint32_t word)
{
    OPCODE    op  = static_cast<OPCODE>((word >> 28) & 0xFU);
    ADDR_MODE md  = static_cast<ADDR_MODE>((word >> 26) & 0x3U);
    uint8_t   o1  = static_cast<uint8_t>((word >> 22) & 0xFU);
    uint8_t   o2  = static_cast<uint8_t>((word >> 18) & 0xFU);
    uint32_t  o3  = word & 0x3FFFFU;
    int32_t   imm = signExtend18(o3);

    std::ostringstream oss;
    auto regName = [](uint8_t idx) -> std::string {
        return "R" + std::to_string(static_cast<int>(idx) + 1);
    };

    switch (op) {
        case OPCODE::NOP:   return "NOP";
        case OPCODE::HALT:  return "HALT";
        case OPCODE::LOAD:
            if (md == ADDR_MODE::DIRECT) {
                oss << "LOAD " << regName(o1) << ", [" << (o3 & 0x3FFU) << "]";
            } else {
                oss << "LOAD " << regName(o1) << ", [" << regName(o2) << "]";
            }
            return oss.str();
        case OPCODE::STORE:
            if (md == ADDR_MODE::DIRECT) {
                oss << "STORE [" << (o3 & 0x3FFU) << "], " << regName(o1);
            } else {
                oss << "STORE [" << regName(o2) << "], " << regName(o1);
            }
            return oss.str();
        case OPCODE::MOV:
            if (md == ADDR_MODE::REG) {
                oss << "MOV " << regName(o1) << ", " << regName(o2);
            } else {
                oss << "MOV " << regName(o1) << ", " << imm;
            }
            return oss.str();
        case OPCODE::ADD:
        case OPCODE::SUB:
        case OPCODE::ADC: {
            const char* name = (op == OPCODE::ADD) ? "ADD" : (op == OPCODE::SUB ? "SUB" : "ADC");
            oss << name << " " << regName(o1) << ", " << regName(o2) << ", ";
            if (md == ADDR_MODE::REG) {
                oss << regName(static_cast<uint8_t>(o3 & 0xFU));
            } else {
                oss << imm;
            }
            return oss.str();
        }
        case OPCODE::MUL:
            oss << "MUL " << regName(o1) << ", " << regName(o2) << ", "
                << regName(static_cast<uint8_t>(o3 & 0xFU));
            return oss.str();
        case OPCODE::CMP:
            oss << "CMP " << regName(o2) << ", ";
            if (md == ADDR_MODE::REG) {
                oss << regName(static_cast<uint8_t>(o3 & 0xFU));
            } else {
                oss << imm;
            }
            return oss.str();
        case OPCODE::JMP:   oss << "JMP " << (o3 & 0x3FFU); return oss.str();
        case OPCODE::JZ:    oss << "JZ "  << (o3 & 0x3FFU); return oss.str();
        case OPCODE::JNZ:   oss << "JNZ " << (o3 & 0x3FFU); return oss.str();
        case OPCODE::JS:    oss << "JS "  << (o3 & 0x3FFU); return oss.str();
        case OPCODE::JNS:   oss << "JNS " << (o3 & 0x3FFU); return oss.str();
        default:            return "UNKNOWN";
    }
}

std::string cpu::disassembleIR() const
{
    return disassembleWord(IR);
}

void cpu::printState(int step_num) const
{
    std::cout << "\n========== Шаг " << std::dec << step_num << " ==========\n";
    std::cout << "PC: " << PC << '\n';

    std::cout << "IR: 0x" << std::hex << std::uppercase << std::setw(8) << std::setfill('0') << IR
              << std::dec << std::setfill(' ')
              << " | ASM: " << disassembleIR() << '\n';

    std::cout << "   Поля IR: "
              << "opcode=" << std::bitset<4>(static_cast<unsigned>(opcode))
              << " (" << static_cast<unsigned>(opcode) << "), "
              << "mode=" << std::bitset<2>(static_cast<unsigned>(mode))
              << " (" << static_cast<unsigned>(mode) << "), "
              << "op1=" << std::bitset<4>(op1)
              << " (R" << static_cast<unsigned>(op1) + 1 << "), "
              << "op2=" << std::bitset<4>(op2)
              << " (R" << static_cast<unsigned>(op2) + 1 << "), "
              << "op3/imm18=" << std::bitset<18>(op3)
              << " (" << imm18 << ")\n";

    std::cout << "Регистры (РОН):\n";
    for (int j = 0; j < 8; j++) {
        std::cout << "  R" << (j + 1) << ": "
                  << std::setw(12) << static_cast<int32_t>(R[j])
                  << " (0x" << std::hex << std::uppercase << std::setw(8) << std::setfill('0') << R[j]
                  << std::dec << std::setfill(' ') << ")\n";
    }

    std::cout << "RF: 0b" << std::bitset<4>(RF)
              << " [SF=" << ((RF >> 3) & 1)
              << " ZF=" << ((RF >> 2) & 1)
              << " OF=" << ((RF >> 1) & 1)
              << " CF=" << (RF & 1) << "]\n";

    std::cout << "HALTED: " << (halted ? "true" : "false") << '\n';
    std::cout << "============================\n";
}

#ifndef CPU_H
#define CPU_H

#include "mem.h"
#include <cstdint>
#include <string>

/**
 * Система команд (3-адресная RISC, фиксированная длина 32 бита):
 * [31:28] opcode (4 бита)
 * [27:26] mode   (2 бита): 00=REG, 01=IMMEDIATE, 10=DIRECT, 11=INDIRECT
 * [25:22] op1    (4 бита): регистр назначения / первый операнд (0..7 -> R1..R8)
 * [21:18] op2    (4 бита): первый исходный регистр / базовый регистр
 * [17:0]  op3    (18 бит): второй исходный регистр (младшие 4 бита) или знаковое imm18 / адрес
 */
enum class OPCODE : uint8_t {
    NOP   = 0,
    LOAD  = 1,
    STORE = 2,
    MOV   = 3,
    ADD   = 4,
    SUB   = 5,
    ADC   = 6,
    MUL   = 7,
    CMP   = 8,
    JMP   = 9,
    JZ    = 10,
    JNZ   = 11,
    JS    = 12,
    JNS   = 13,
    HALT  = 14
};

enum class ADDR_MODE : uint8_t {
    REG       = 0,
    IMMEDIATE = 1,
    DIRECT    = 2,
    INDIRECT  = 3
};

class cpu
{
private:
    uint32_t R[8] = {}; // Регистры общего назначения R1..R8 (32 бита)
    uint8_t  RF = 0;    // Регистр флагов: bit0=CF, bit1=OF, bit2=ZF, bit3=SF
    uint16_t PC = 0;    // Счётчик команд (адрес ячейки в IMEM)
    uint32_t IR = 0;    // Регистр команд (32-битная машинная инструкция)

    // Декодированные поля текущей команды
    OPCODE    opcode = OPCODE::NOP;
    ADDR_MODE mode   = ADDR_MODE::REG;
    uint8_t   op1    = 0;
    uint8_t   op2    = 0;
    uint32_t  op3    = 0;
    int32_t   imm18  = 0; // Знаково-расширенное 18-битное значение

    // Внутренние шины / промежуточные значения АЛУ
    uint32_t in1      = 0;
    uint32_t in2      = 0;
    uint32_t result   = 0;
    uint32_t low_res  = 0;
    uint32_t high_res = 0;
    uint8_t  next_rf  = 0;
    bool     jump_taken = false;
    bool     halted     = false;

    HarvardMemory& memory;

    void fetch();
    void decode();
    void execute();
    void writeback();

    static int32_t signExtend18(uint32_t raw18);
    void updateArithFlags(uint32_t a, uint32_t b, uint32_t res, bool isSub, bool carryIn = false);

public:
    explicit cpu(HarvardMemory& mem);

    void reset();
    void step();
    void run(size_t max_steps = 100000);

    std::string disassembleIR() const;
    void printState(int step_num) const;

    bool isHalted() const { return halted; }
    uint32_t getReg(size_t idx) const { return idx < 8 ? R[idx] : 0; }
    void setReg(size_t idx, uint32_t val) { if (idx < 8) R[idx] = val; }
    uint16_t getPC() const { return PC; }
    void setPC(uint16_t val) { PC = val; }
    uint32_t getIR() const { return IR; }
    uint8_t  getRF() const { return RF; }
    void setRF(uint8_t val) { RF = val & 0xFU; }
    void setHalted(bool val) { halted = val; }

    // Геттеры декодированных полей и внутренних шин АЛУ для визуализации и отладки
    OPCODE    getOpcode() const { return opcode; }
    ADDR_MODE getMode() const { return mode; }
    uint8_t   getOp1() const { return op1; }
    uint8_t   getOp2() const { return op2; }
    uint32_t  getOp3() const { return op3; }
    int32_t   getImm18() const { return imm18; }
    uint32_t  getALUIn1() const { return in1; }
    uint32_t  getALUIn2() const { return in2; }
    uint32_t  getALUResult() const { return result; }
    uint32_t  getMulLow() const { return low_res; }
    uint32_t  getMulHigh() const { return high_res; }
    bool      isJumpTaken() const { return jump_taken; }

    // Дизассемблирование произвольного 32-битного машинного слова без изменения состояния CPU
    static std::string disassembleWord(uint32_t word);

    struct Snapshot {
        uint32_t  R[8];
        uint8_t   RF;
        uint16_t  PC;
        uint32_t  IR;
        OPCODE    opcode;
        ADDR_MODE mode;
        uint8_t   op1;
        uint8_t   op2;
        uint32_t  op3;
        int32_t   imm18;
        uint32_t  in1;
        uint32_t  in2;
        uint32_t  result;
        uint32_t  low_res;
        uint32_t  high_res;
        uint8_t   next_rf;
        bool      jump_taken;
        bool      halted;
    };

    Snapshot saveSnapshot() const {
        Snapshot s{};
        for (int i = 0; i < 8; ++i) s.R[i] = R[i];
        s.RF = RF; s.PC = PC; s.IR = IR;
        s.opcode = opcode; s.mode = mode;
        s.op1 = op1; s.op2 = op2; s.op3 = op3; s.imm18 = imm18;
        s.in1 = in1; s.in2 = in2; s.result = result;
        s.low_res = low_res; s.high_res = high_res;
        s.next_rf = next_rf; s.jump_taken = jump_taken; s.halted = halted;
        return s;
    }

    void loadSnapshot(const Snapshot& s) {
        for (int i = 0; i < 8; ++i) R[i] = s.R[i];
        RF = s.RF; PC = s.PC; IR = s.IR;
        opcode = s.opcode; mode = s.mode;
        op1 = s.op1; op2 = s.op2; op3 = s.op3; imm18 = s.imm18;
        in1 = s.in1; in2 = s.in2; result = s.result;
        low_res = s.low_res; high_res = s.high_res;
        next_rf = s.next_rf; jump_taken = s.jump_taken; halted = s.halted;
    }
};

#endif // CPU_H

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
    uint16_t getPC() const { return PC; }
    uint32_t getIR() const { return IR; }
    uint8_t  getRF() const { return RF; }
};

#endif // CPU_H

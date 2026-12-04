#ifndef MEM_H
#define MEM_H

#include <cstddef>
#include <cstdint>

/**
 * Гарвардская архитектура:
 * Раздельная память команд (IMEM) и память данных (DMEM).
 * Размер каждой памяти — 1024 ячейки по 32 бита (4096 байт).
 */
class HarvardMemory
{
public:
    static constexpr size_t IMEM_WORDS = 1024;
    static constexpr size_t DMEM_WORDS = 1024;

private:
    uint32_t imem[IMEM_WORDS] = {};
    uint32_t dmem[DMEM_WORDS] = {};

public:
    HarvardMemory();

    void clear();

    uint32_t readInstruction(uint16_t addr) const;
    void writeInstruction(uint16_t addr, uint32_t instr);

    uint32_t readData(uint16_t addr) const;
    void writeData(uint16_t addr, uint32_t value);
};

#endif // MEM_H

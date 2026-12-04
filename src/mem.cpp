#include "mem.h"
#include <algorithm>
#include <stdexcept>

HarvardMemory::HarvardMemory()
{
    clear();
}

void HarvardMemory::clear()
{
    std::fill(std::begin(imem), std::end(imem), 0U);
    std::fill(std::begin(dmem), std::end(dmem), 0U);
}

uint32_t HarvardMemory::readInstruction(uint16_t addr) const
{
    if (addr >= IMEM_WORDS) {
        throw std::out_of_range("Instruction memory read out of range");
    }
    return imem[addr];
}

void HarvardMemory::writeInstruction(uint16_t addr, uint32_t instr)
{
    if (addr >= IMEM_WORDS) {
        throw std::out_of_range("Instruction memory write out of range");
    }
    imem[addr] = instr;
}

uint32_t HarvardMemory::readData(uint16_t addr) const
{
    if (addr >= DMEM_WORDS) {
        throw std::out_of_range("Data memory read out of range");
    }
    return dmem[addr];
}

void HarvardMemory::writeData(uint16_t addr, uint32_t value)
{
    if (addr >= DMEM_WORDS) {
        throw std::out_of_range("Data memory write out of range");
    }
    dmem[addr] = value;
}

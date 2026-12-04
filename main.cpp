#include <fstream>
#include <iomanip>
#include <iostream>
#include <string>

#include "CPU.h"
#include "mem.h"
#include "parser.h"

namespace {

void printListingAndMemory(std::ostream& out, const parser& asm_parser, const HarvardMemory& mem)
{
    out << "=== Память команд (IMEM, Гарвардская архитектура) ===\n";
    for (const auto& item : asm_parser.getListing()) {
        out << "  [" << std::setw(3) << item.address << "] 0x"
            << std::hex << std::uppercase << std::setw(8) << std::setfill('0') << item.machine_code
            << std::dec << std::setfill(' ')
            << "  | " << item.source << '\n';
    }

    out << "\n=== Память данных (DMEM, Гарвардская архитектура) ===\n";
    uint16_t dsize = asm_parser.getDataSize();
    for (uint16_t addr = 0; addr < dsize; ++addr) {
        uint32_t val = mem.readData(addr);
        out << "  [" << std::setw(3) << addr << "] "
            << std::setw(12) << static_cast<int32_t>(val)
            << " (0x" << std::hex << std::uppercase << std::setw(8) << std::setfill('0') << val
            << std::dec << std::setfill(' ') << ")\n";
    }
}

bool runProgram(const std::string& path, int log_number, HarvardMemory& mem, parser& asm_parser, cpu& processor)
{
    std::string log_name = "log" + std::to_string(log_number) + ".txt";
    std::ofstream log(log_name);
    if (!log.is_open()) {
        std::cout << "Cannot create log file: " << log_name << '\n';
        return false;
    }

    processor.reset();
    mem.clear();

    std::cout << "Assembling " << path << "...\n";
    if (!asm_parser.assemble(path)) {
        std::cout << "Assembly error!\n";
        return false;
    }
    std::cout << "Assembly completed! ("
              << asm_parser.getTextSize() << " instructions, "
              << asm_parser.getDataSize() << " data words)\n";

    printListingAndMemory(log, asm_parser, mem);

    std::streambuf* old_buf = std::cout.rdbuf();
    std::cout.rdbuf(log.rdbuf());
    processor.run();
    std::cout.rdbuf(old_buf);
    log.close();

    std::cout << "Execution finished. Log saved to " << log_name << '\n';
    std::cout << "Final registers:\n";
    for (int i = 0; i < 8; ++i) {
        std::cout << "  R" << (i + 1) << " = "
                  << static_cast<int32_t>(processor.getReg(static_cast<size_t>(i))) << '\n';
    }
    return true;
}

} // namespace

int main(int argc, char* argv[])
{
    HarvardMemory mem;
    parser asm_parser(mem);
    cpu processor(mem);

    if (argc > 1) {
        int log_num = 1;
        for (int i = 1; i < argc; ++i) {
            runProgram(argv[i], log_num++, mem, asm_parser, processor);
        }
        return 0;
    }

    std::string path;
    int log_number = 1;

    while (true) {
        std::cout << "\nEnter path to assembly code (or 'exit'): ";
        if (!std::getline(std::cin, path)) {
            break;
        }
        if (path == "exit") {
            break;
        }
        if (path.empty()) {
            continue;
        }
        if (runProgram(path, log_number, mem, asm_parser, processor)) {
            log_number++;
        }
    }

    std::cout << "Emulator terminated.\n";
    return 0;
}

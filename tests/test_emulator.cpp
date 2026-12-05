#include "CPU.h"
#include "mem.h"
#include "parser.h"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace {

int g_passed = 0;
int g_failed = 0;

#define ASSERT_TRUE(cond)                                                              \
    do {                                                                               \
        if (!(cond)) {                                                                 \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__                      \
                      << " — expected true: " << #cond << '\n';                        \
            return false;                                                              \
        }                                                                              \
    } while (false)

#define ASSERT_EQ(actual, expected)                                                    \
    do {                                                                               \
        auto _a = (actual);                                                            \
        auto _e = (expected);                                                          \
        if (_a != _e) {                                                                \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__                      \
                      << " — " << #actual << " == " << _a                              \
                      << ", expected " << _e << '\n';                                  \
            return false;                                                              \
        }                                                                              \
    } while (false)

struct TempAsmFile {
    std::filesystem::path path;
    explicit TempAsmFile(const std::string& name, const std::string& content)
        : path(std::filesystem::temp_directory_path() / name)
    {
        std::ofstream out(path);
        out << content;
    }
    ~TempAsmFile()
    {
        std::error_code ec;
        std::filesystem::remove(path, ec);
    }
};

bool runAsmString(const std::string& name, const std::string& code, HarvardMemory& mem, cpu& proc, parser& p)
{
    TempAsmFile tmp(name, code);
    mem.clear();
    proc.reset();
    if (!p.assemble(tmp.path.string())) {
        return false;
    }
    // Redirect stdout during cpu::run() to keep test output clean
    std::ostringstream sink;
    std::streambuf* old = std::cout.rdbuf(sink.rdbuf());
    proc.run();
    std::cout.rdbuf(old);
    return true;
}

bool test_harvard_memory_isolation_and_bounds()
{
    HarvardMemory mem;
    mem.writeInstruction(0, 0x12345678U);
    mem.writeData(0, 0xDEADBEEFU);

    ASSERT_EQ(mem.readInstruction(0), 0x12345678U);
    ASSERT_EQ(mem.readData(0), 0xDEADBEEFU);

    mem.writeInstruction(1023, 0xCAFEBABEU);
    mem.writeData(1023, 0x00000042U);
    ASSERT_EQ(mem.readInstruction(1023), 0xCAFEBABEU);
    ASSERT_EQ(mem.readData(1023), 0x00000042U);

    bool threw_imem = false;
    try {
        (void)mem.readInstruction(1024);
    } catch (const std::out_of_range&) {
        threw_imem = true;
    }
    ASSERT_TRUE(threw_imem);

    bool threw_dmem = false;
    try {
        mem.writeData(1024, 1);
    } catch (const std::out_of_range&) {
        threw_dmem = true;
    }
    ASSERT_TRUE(threw_dmem);

    mem.clear();
    ASSERT_EQ(mem.readInstruction(0), 0U);
    ASSERT_EQ(mem.readData(0), 0U);
    return true;
}

bool test_mov_and_addressing_modes()
{
    HarvardMemory mem;
    parser p(mem);
    cpu proc(mem);

    const std::string asm_code = R"(
.data
val: 42, -15, 0x7F

.text
NOP
MOV R1, -100
MOV R2, R1
LOAD R3, [val]
MOV R4, val
ADD R4, R4, 1
LOAD R5, [R4]
ADD R4, R4, 1
LOAD R6, [R4]
HALT
)";
    ASSERT_TRUE(runAsmString("test_addr.asm", asm_code, mem, proc, p));
    ASSERT_TRUE(proc.isHalted());
    ASSERT_EQ(static_cast<int32_t>(proc.getReg(0)), -100); // R1
    ASSERT_EQ(static_cast<int32_t>(proc.getReg(1)), -100); // R2
    ASSERT_EQ(static_cast<int32_t>(proc.getReg(2)), 42);   // R3
    ASSERT_EQ(static_cast<int32_t>(proc.getReg(4)), -15);  // R5
    ASSERT_EQ(static_cast<int32_t>(proc.getReg(5)), 0x7F); // R6
    return true;
}

bool test_store_direct_and_indirect()
{
    HarvardMemory mem;
    parser p(mem);
    cpu proc(mem);

    const std::string asm_code = R"(
.data
buf: 0, 0, 0

.text
MOV R1, 123
MOV R2, -456
STORE [buf], R1
MOV R3, buf
ADD R3, R3, 2
STORE [R3], R2
LOAD R4, [buf]
LOAD R5, [R3]
HALT
)";
    ASSERT_TRUE(runAsmString("test_store.asm", asm_code, mem, proc, p));
    ASSERT_EQ(static_cast<int32_t>(mem.readData(0)), 123);
    ASSERT_EQ(static_cast<int32_t>(mem.readData(1)), 0);
    ASSERT_EQ(static_cast<int32_t>(mem.readData(2)), -456);
    ASSERT_EQ(static_cast<int32_t>(proc.getReg(3)), 123);
    ASSERT_EQ(static_cast<int32_t>(proc.getReg(4)), -456);
    return true;
}

bool test_arithmetic_flags_and_adc()
{
    HarvardMemory mem;
    parser p(mem);
    cpu proc(mem);

    // 0xFFFFFFFF + 1 = 0 with CF=1, ZF=1; then ADC R3, R3, 0 => R3 = 1
    const std::string asm_code = R"(
.data
big: -1, 1

.text
LOAD R1, [big]
MOV R2, big
ADD R2, R2, 1
LOAD R2, [R2]
ADD R4, R1, R2
MOV R3, 10
ADC R3, R3, 5
HALT
)";
    ASSERT_TRUE(runAsmString("test_adc.asm", asm_code, mem, proc, p));
    ASSERT_EQ(proc.getReg(3), 0U);  // R4 = 0xFFFFFFFF + 1 = 0
    ASSERT_EQ(proc.getReg(2), 16U); // R3 = 10 + 5 + CF(1) = 16
    return true;
}

bool test_signed_mul_64bit_and_adc_dot_product()
{
    HarvardMemory mem;
    parser p(mem);
    cpu proc(mem);

    // 100000 * 100000 = 10,000,000,000 = 0x00000002_540BE400
    // + (-100000) * 50000 = -5,000,000,000
    // Total = 5,000,000,000 = 0x00000001_2A05F200 (high=1, low=0x2A05F200)
    const std::string asm_code = R"(
.data
A: 2, 100000, -100000
B: 2, 100000, 50000

.text
LOAD R1, [A]
MOV R2, A
MOV R3, B
MOV R7, 0
MOV R8, 0

LOOP:
ADD R2, R2, 1
ADD R3, R3, 1
LOAD R4, [R2]
LOAD R6, [R3]
MUL R4, R4, R6
ADD R7, R7, R4
ADC R8, R8, R5
SUB R1, R1, 1
JNZ LOOP

HALT
)";
    ASSERT_TRUE(runAsmString("test_mul64.asm", asm_code, mem, proc, p));
    uint64_t combined = (static_cast<uint64_t>(proc.getReg(7)) << 32) | proc.getReg(6);
    ASSERT_EQ(static_cast<int64_t>(combined), 5000000000LL);
    return true;
}

bool test_cmp_and_all_jumps()
{
    HarvardMemory mem;
    parser p(mem);
    cpu proc(mem);

    const std::string asm_code = R"(
.data
dummy: 0

.text
MOV R1, 5
CMP R1, 5
JZ EQ_OK
MOV R2, 999
JMP DONE

EQ_OK:
MOV R2, 1
CMP R1, 10
JS NEG_OK
MOV R3, 999
JMP DONE

NEG_OK:
MOV R3, 1
CMP R1, 2
JNS POS_OK
MOV R4, 999
JMP DONE

POS_OK:
MOV R4, 1
JMP SKIP_BAD
MOV R5, 999

SKIP_BAD:
MOV R5, 1

DONE:
HALT
)";
    ASSERT_TRUE(runAsmString("test_jumps.asm", asm_code, mem, proc, p));
    ASSERT_EQ(proc.getReg(1), 1U); // R2
    ASSERT_EQ(proc.getReg(2), 1U); // R3
    ASSERT_EQ(proc.getReg(3), 1U); // R4
    ASSERT_EQ(proc.getReg(4), 1U); // R5
    return true;
}

bool test_disassemble_ir()
{
    HarvardMemory mem;
    parser p(mem);
    cpu proc(mem);

    const std::string asm_code = R"(
.data
x: 7

.text
ADD R4, R2, R3
HALT
)";
    TempAsmFile tmp("test_disasm.asm", asm_code);
    ASSERT_TRUE(p.assemble(tmp.path.string()));
    proc.step();
    ASSERT_EQ(proc.disassembleIR(), std::string("ADD R4, R2, R3"));
    proc.step();
    ASSERT_EQ(proc.disassembleIR(), std::string("HALT"));
    ASSERT_TRUE(proc.isHalted());
    return true;
}

bool test_parser_rejects_invalid_programs()
{
    HarvardMemory mem;
    parser p(mem);

    {
        TempAsmFile tmp("bad_cmd.asm", ".data\nx: 1\n.text\nFOOBAR R1, R2\n");
        ASSERT_TRUE(!p.assemble(tmp.path.string()));
    }
    {
        TempAsmFile tmp("bad_reg.asm", ".data\nx: 1\n.text\nMOV R9, 1\n");
        ASSERT_TRUE(!p.assemble(tmp.path.string()));
    }
    {
        TempAsmFile tmp("bad_label.asm", ".data\nx: 1\n.text\nJMP NO_SUCH_LABEL\n");
        ASSERT_TRUE(!p.assemble(tmp.path.string()));
    }
    {
        ASSERT_TRUE(!p.assemble("nonexistent_file_12345.asm"));
    }
    return true;
}

bool test_official_variant7_programs()
{
    HarvardMemory mem;
    parser p(mem);
    cpu proc(mem);

    // Program 1: sum_arr.asm -> R4 == 44
    ASSERT_TRUE(p.assemble("Asm_code/sum_arr.asm"));
    {
        std::ostringstream sink;
        std::streambuf* old = std::cout.rdbuf(sink.rdbuf());
        proc.run();
        std::cout.rdbuf(old);
    }
    ASSERT_TRUE(proc.isHalted());
    ASSERT_EQ(static_cast<int32_t>(proc.getReg(3)), 44); // R4

    // Program 2: sum_mul_arr.asm -> R8:R7 == 3275
    mem.clear();
    proc.reset();
    ASSERT_TRUE(p.assemble("Asm_code/sum_mul_arr.asm"));
    {
        std::ostringstream sink;
        std::streambuf* old = std::cout.rdbuf(sink.rdbuf());
        proc.run();
        std::cout.rdbuf(old);
    }
    ASSERT_TRUE(proc.isHalted());
    ASSERT_EQ(static_cast<int32_t>(proc.getReg(6)), 3275); // R7
    ASSERT_EQ(static_cast<int32_t>(proc.getReg(7)), 0);    // R8
    return true;
}

bool test_assemble_string_and_cpu_snapshots()
{
    HarvardMemory mem;
    parser p(mem);
    cpu proc(mem);

    const std::string src =
        ".data\n"
        "arr: 2, 10, 20\n"
        ".text\n"
        "LOAD R1, [arr]\n"
        "MOV R2, arr\n"
        "ADD R2, R2, 1\n"
        "LOAD R3, [R2]\n"
        "HALT\n";

    ASSERT_TRUE(p.assembleString(src));
    ASSERT_EQ(p.getDataSize(), static_cast<uint16_t>(3));
    ASSERT_EQ(p.getTextSize(), static_cast<uint16_t>(5));

    proc.step(); // LOAD R1, [arr] -> R1 = 2
    auto snap = proc.saveSnapshot();
    ASSERT_EQ(proc.getReg(0), 2U);

    proc.step(); // MOV R2, arr
    proc.step(); // ADD R2, R2, 1 -> R2 = 1
    ASSERT_EQ(proc.getReg(1), 1U);

    proc.loadSnapshot(snap);
    ASSERT_EQ(proc.getPC(), static_cast<uint16_t>(1));
    ASSERT_EQ(proc.getReg(0), 2U);
    ASSERT_EQ(proc.getReg(1), 0U);
    return true;
}

} // namespace

int main()
{
    struct TestCase {
        const char* name;
        bool (*fn)();
    };

    const std::vector<TestCase> tests = {
        { "harvard_memory_isolation_and_bounds", test_harvard_memory_isolation_and_bounds },
        { "mov_and_addressing_modes",            test_mov_and_addressing_modes },
        { "store_direct_and_indirect",           test_store_direct_and_indirect },
        { "arithmetic_flags_and_adc",            test_arithmetic_flags_and_adc },
        { "signed_mul_64bit_and_adc_dot_product",test_signed_mul_64bit_and_adc_dot_product },
        { "cmp_and_all_jumps",                   test_cmp_and_all_jumps },
        { "disassemble_ir",                      test_disassemble_ir },
        { "parser_rejects_invalid_programs",     test_parser_rejects_invalid_programs },
        { "official_variant7_programs",          test_official_variant7_programs },
        { "assemble_string_and_cpu_snapshots",   test_assemble_string_and_cpu_snapshots }
    };

    for (const auto& t : tests) {
        if (t.fn()) {
            std::cout << "[PASS] " << t.name << '\n';
            g_passed++;
        } else {
            std::cout << "[FAIL] " << t.name << '\n';
            g_failed++;
        }
    }

    std::cout << "\nTotal: " << (g_passed + g_failed)
              << ", Passed: " << g_passed
              << ", Failed: " << g_failed << '\n';

    return g_failed == 0 ? 0 : 1;
}

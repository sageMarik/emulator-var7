#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
using socket_t = SOCKET;
static constexpr socket_t INVALID_SOCK = INVALID_SOCKET;
static void closeSocket(socket_t s) { closesocket(s); }
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using socket_t = int;
static constexpr socket_t INVALID_SOCK = -1;
static void closeSocket(socket_t s) { close(s); }
#endif

#include "CPU.h"
#include "mem.h"
#include "parser.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

// ---------- Утилиты JSON ----------

std::string jsonEscape(const std::string& s)
{
    std::ostringstream oss;
    for (unsigned char c : s) {
        switch (c) {
            case '"':  oss << "\\\""; break;
            case '\\': oss << "\\\\"; break;
            case '\b': oss << "\\b";  break;
            case '\f': oss << "\\f";  break;
            case '\n': oss << "\\n";  break;
            case '\r': oss << "\\r";  break;
            case '\t': oss << "\\t";  break;
            default:
                if (c < 0x20) {
                    oss << "\\u" << std::hex << std::setw(4) << std::setfill('0') << static_cast<int>(c) << std::dec;
                } else {
                    oss << static_cast<char>(c);
                }
        }
    }
    return oss.str();
}

bool extractJsonString(const std::string& json, const std::string& key, std::string& out)
{
    std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    pos = json.find('"', pos + 1);
    if (pos == std::string::npos) return false;

    std::string result;
    for (size_t i = pos + 1; i < json.size(); ++i) {
        char c = json[i];
        if (c == '"') {
            out = result;
            return true;
        }
        if (c == '\\' && i + 1 < json.size()) {
            char esc = json[++i];
            switch (esc) {
                case '"':  result.push_back('"');  break;
                case '\\': result.push_back('\\'); break;
                case '/':  result.push_back('/');  break;
                case 'b':  result.push_back('\b'); break;
                case 'f':  result.push_back('\f'); break;
                case 'n':  result.push_back('\n'); break;
                case 'r':  result.push_back('\r'); break;
                case 't':  result.push_back('\t'); break;
                case 'u':
                    if (i + 4 < json.size()) {
                        unsigned code = std::stoul(json.substr(i + 1, 4), nullptr, 16);
                        if (code < 0x80) {
                            result.push_back(static_cast<char>(code));
                        } else if (code < 0x800) {
                            result.push_back(static_cast<char>(0xC0 | (code >> 6)));
                            result.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                        } else {
                            result.push_back(static_cast<char>(0xE0 | (code >> 12)));
                            result.push_back(static_cast<char>(0x80 | ((code >> 6) & 0x3F)));
                            result.push_back(static_cast<char>(0x80 | (code & 0x3F)));
                        }
                        i += 4;
                    }
                    break;
                default:
                    result.push_back(esc);
                    break;
            }
        } else {
            result.push_back(c);
        }
    }
    return false;
}

bool extractJsonInt(const std::string& json, const std::string& key, int64_t& out)
{
    std::string needle = "\"" + key + "\"";
    size_t pos = json.find(needle);
    if (pos == std::string::npos) return false;
    pos = json.find(':', pos + needle.size());
    if (pos == std::string::npos) return false;
    ++pos;
    while (pos < json.size() && std::isspace(static_cast<unsigned char>(json[pos]))) ++pos;
    if (pos >= json.size()) return false;
    try {
        size_t idx = 0;
        out = std::stoll(json.substr(pos), &idx, 10);
        return idx > 0;
    } catch (...) {
        return false;
    }
}

std::string hex32(uint32_t v)
{
    std::ostringstream oss;
    oss << "0x" << std::hex << std::uppercase << std::setw(8) << std::setfill('0') << v;
    return oss.str();
}

std::string hex64(uint64_t v)
{
    std::ostringstream oss;
    oss << "0x" << std::hex << std::uppercase << std::setw(16) << std::setfill('0') << v;
    return oss.str();
}

const char* opcodeName(OPCODE op)
{
    switch (op) {
        case OPCODE::NOP:   return "NOP";
        case OPCODE::LOAD:  return "LOAD";
        case OPCODE::STORE: return "STORE";
        case OPCODE::MOV:   return "MOV";
        case OPCODE::ADD:   return "ADD";
        case OPCODE::SUB:   return "SUB";
        case OPCODE::ADC:   return "ADC";
        case OPCODE::MUL:   return "MUL";
        case OPCODE::CMP:   return "CMP";
        case OPCODE::JMP:   return "JMP";
        case OPCODE::JZ:    return "JZ";
        case OPCODE::JNZ:   return "JNZ";
        case OPCODE::JS:    return "JS";
        case OPCODE::JNS:   return "JNS";
        case OPCODE::HALT:  return "HALT";
        default:            return "UNKNOWN";
    }
}

const char* modeName(ADDR_MODE m)
{
    switch (m) {
        case ADDR_MODE::REG:       return "REG";
        case ADDR_MODE::IMMEDIATE: return "IMMEDIATE";
        case ADDR_MODE::DIRECT:    return "DIRECT";
        case ADDR_MODE::INDIRECT:  return "INDIRECT";
        default:                   return "UNKNOWN";
    }
}

// ---------- Сессия отладчика поверх C++ ядра ----------

struct HistoryEntry {
    cpu::Snapshot cpu_snap;
    std::array<uint32_t, HarvardMemory::DMEM_WORDS> dmem;
    int step_count = 0;
    int last_mem_read = -1;
    int last_mem_write = -1;
    std::vector<int> changed_regs;
    std::string step_log;
};

class DebuggerSession {
public:
    HarvardMemory mem;
    parser asm_parser;
    cpu processor;

    std::string current_source;
    bool assembled = false;
    std::string error_msg;
    int step_count = 0;
    int last_mem_read = -1;
    int last_mem_write = -1;
    std::vector<int> changed_regs;
    std::string initial_listing_log;
    std::string last_step_log;

    std::set<uint16_t> breakpoints;
    std::vector<HistoryEntry> history;
    std::vector<std::string> all_step_logs;

    static constexpr size_t MAX_HISTORY = 3000;

    DebuggerSession() : asm_parser(mem), processor(mem) {}

    void buildInitialListingLog()
    {
        std::ostringstream out;
        out << "=== Память команд (IMEM, Гарвардская архитектура) ===\n";
        for (const auto& item : asm_parser.getListing()) {
            out << "  [" << std::setw(3) << item.address << "] " << hex32(item.machine_code)
                << "  | " << item.source << '\n';
        }
        out << "\n=== Память данных (DMEM, Гарвардская архитектура) ===\n";
        uint16_t dsize = asm_parser.getDataSize();
        for (uint16_t addr = 0; addr < dsize; ++addr) {
            uint32_t val = mem.readData(addr);
            out << "  [" << std::setw(3) << addr << "] "
                << std::setw(12) << static_cast<int32_t>(val)
                << " (" << hex32(val) << ")\n";
        }
        initial_listing_log = out.str();
    }

    bool assembleSource(const std::string& src)
    {
        current_source = src;
        mem.clear();
        processor.reset();
        history.clear();
        all_step_logs.clear();
        step_count = 0;
        last_mem_read = -1;
        last_mem_write = -1;
        changed_regs.clear();
        last_step_log.clear();

        // Подавляем вывод ошибок ассемблера в консоль сервера
        std::ostringstream sink;
        std::streambuf* old = std::cout.rdbuf(sink.rdbuf());
        bool ok = asm_parser.assembleString(src);
        std::cout.rdbuf(old);

        if (!ok) {
            assembled = false;
            error_msg = asm_parser.getLastError();
            if (error_msg.empty()) error_msg = "Ошибка синтаксиса ассемблера";
            return false;
        }

        assembled = true;
        error_msg.clear();
        buildInitialListingLog();
        return true;
    }

    bool reset()
    {
        if (current_source.empty()) {
            mem.clear();
            processor.reset();
            history.clear();
            all_step_logs.clear();
            step_count = 0;
            return true;
        }
        return assembleSource(current_source);
    }

    void stepOnce()
    {
        if (!assembled || processor.isHalted()) return;

        // Сохраняем снимок до такта
        HistoryEntry snap;
        snap.cpu_snap = processor.saveSnapshot();
        for (size_t i = 0; i < HarvardMemory::DMEM_WORDS; ++i) {
            snap.dmem[i] = mem.readData(static_cast<uint16_t>(i));
        }
        snap.step_count = step_count;
        snap.last_mem_read = last_mem_read;
        snap.last_mem_write = last_mem_write;
        snap.changed_regs = changed_regs;
        snap.step_log = last_step_log;

        if (history.size() >= MAX_HISTORY) {
            history.erase(history.begin());
        }
        history.push_back(std::move(snap));

        // Определяем обращение к памяти данных в предстоящем такте
        uint16_t cur_pc = processor.getPC();
        uint32_t next_word = (cur_pc < HarvardMemory::IMEM_WORDS) ? mem.readInstruction(cur_pc) : 0;
        OPCODE next_op = static_cast<OPCODE>((next_word >> 28) & 0xFU);
        ADDR_MODE next_mode = static_cast<ADDR_MODE>((next_word >> 26) & 0x3U);
        uint8_t next_op2 = static_cast<uint8_t>((next_word >> 18) & 0xFU);
        uint32_t next_op3 = next_word & 0x3FFFFU;

        last_mem_read = -1;
        last_mem_write = -1;
        if (next_op == OPCODE::LOAD) {
            if (next_mode == ADDR_MODE::DIRECT) {
                last_mem_read = static_cast<int>(next_op3 & 0x3FFU);
            } else if (next_mode == ADDR_MODE::INDIRECT && next_op2 < 8) {
                last_mem_read = static_cast<int>(processor.getReg(next_op2) & 0x3FFU);
            }
        } else if (next_op == OPCODE::STORE) {
            if (next_mode == ADDR_MODE::DIRECT) {
                last_mem_write = static_cast<int>(next_op3 & 0x3FFU);
            } else if (next_mode == ADDR_MODE::INDIRECT && next_op2 < 8) {
                last_mem_write = static_cast<int>(processor.getReg(next_op2) & 0x3FFU);
            }
        }

        uint32_t prev_regs[8];
        for (int i = 0; i < 8; ++i) prev_regs[i] = processor.getReg(static_cast<size_t>(i));

        // Выполняем реальный такт C++ процессора
        processor.step();
        step_count++;

        changed_regs.clear();
        for (int i = 0; i < 8; ++i) {
            if (processor.getReg(static_cast<size_t>(i)) != prev_regs[i]) {
                changed_regs.push_back(i);
            }
        }

        // Захватываем оригинальный вывод cpu::printState
        std::ostringstream step_out;
        std::streambuf* old = std::cout.rdbuf(step_out.rdbuf());
        processor.printState(step_count);
        std::cout.rdbuf(old);

        last_step_log = step_out.str();
        all_step_logs.push_back(last_step_log);
    }

    bool stepBack()
    {
        if (history.empty()) return false;
        HistoryEntry snap = std::move(history.back());
        history.pop_back();

        processor.loadSnapshot(snap.cpu_snap);
        for (size_t i = 0; i < HarvardMemory::DMEM_WORDS; ++i) {
            mem.writeData(static_cast<uint16_t>(i), snap.dmem[i]);
        }
        step_count = snap.step_count;
        last_mem_read = snap.last_mem_read;
        last_mem_write = snap.last_mem_write;
        changed_regs = snap.changed_regs;
        last_step_log = snap.step_log;

        if (!all_step_logs.empty()) {
            all_step_logs.pop_back();
        }
        return true;
    }

    void runToEndOrBreakpoint(bool& stoppedAtBp, bool& hitLimit, size_t maxSteps = 20000)
    {
        stoppedAtBp = false;
        hitLimit = false;
        if (!assembled || processor.isHalted()) return;

        size_t executed = 0;
        while (!processor.isHalted() && executed < maxSteps) {
            // Пропускаем точку останова на стартовой инструкции, но останавливаемся на следующих
            if (executed > 0 && breakpoints.count(processor.getPC()) > 0) {
                stoppedAtBp = true;
                return;
            }
            stepOnce();
            executed++;
            if (!processor.isHalted() && breakpoints.count(processor.getPC()) > 0) {
                stoppedAtBp = true;
                return;
            }
        }
        if (!processor.isHalted()) {
            hitLimit = true;
        }
    }

    std::string buildFullLog() const
    {
        std::ostringstream oss;
        oss << initial_listing_log;
        for (const auto& s : all_step_logs) {
            oss << s;
        }
        return oss.str();
    }

    std::string toJsonState() const
    {
        std::ostringstream j;
        uint16_t pc = processor.getPC();
        uint32_t next_word = (pc < HarvardMemory::IMEM_WORDS) ? mem.readInstruction(pc) : 0;

        // Если шаг 0, показываем декодирование предстоящей инструкции в полях для наглядности
        OPCODE    disp_op   = (step_count == 0) ? static_cast<OPCODE>((next_word >> 28) & 0xFU) : processor.getOpcode();
        ADDR_MODE disp_mode = (step_count == 0) ? static_cast<ADDR_MODE>((next_word >> 26) & 0x3U) : processor.getMode();
        uint8_t   disp_op1  = (step_count == 0) ? static_cast<uint8_t>((next_word >> 22) & 0xFU) : processor.getOp1();
        uint8_t   disp_op2  = (step_count == 0) ? static_cast<uint8_t>((next_word >> 18) & 0xFU) : processor.getOp2();
        uint32_t  disp_op3  = (step_count == 0) ? (next_word & 0x3FFFFU) : processor.getOp3();
        int32_t   disp_imm  = (disp_op3 & (1U << 17)) ? static_cast<int32_t>(disp_op3 | 0xFFFC0000U) : static_cast<int32_t>(disp_op3);

        j << "{";
        j << "\"assembled\":" << (assembled ? "true" : "false") << ",";
        j << "\"error\":\"" << jsonEscape(error_msg) << "\",";
        j << "\"stepCount\":" << step_count << ",";
        j << "\"canStepBack\":" << (!history.empty() ? "true" : "false") << ",";
        j << "\"halted\":" << (processor.isHalted() ? "true" : "false") << ",";
        j << "\"pc\":" << pc << ",";
        j << "\"ir\":" << processor.getIR() << ",";
        j << "\"irHex\":\"" << hex32(processor.getIR()) << "\",";
        j << "\"irDisasm\":\"" << jsonEscape(processor.disassembleIR()) << "\",";
        j << "\"nextWord\":" << next_word << ",";
        j << "\"nextHex\":\"" << hex32(next_word) << "\",";
        j << "\"nextDisasm\":\"" << jsonEscape(cpu::disassembleWord(next_word)) << "\",";

        j << "\"irFields\":{";
        j << "\"opcode\":" << static_cast<unsigned>(disp_op) << ",";
        j << "\"opcodeName\":\"" << opcodeName(disp_op) << "\",";
        j << "\"mode\":" << static_cast<unsigned>(disp_mode) << ",";
        j << "\"modeName\":\"" << modeName(disp_mode) << "\",";
        j << "\"op1\":" << static_cast<unsigned>(disp_op1) << ",";
        j << "\"op2\":" << static_cast<unsigned>(disp_op2) << ",";
        j << "\"op3\":" << disp_op3 << ",";
        j << "\"imm18\":" << disp_imm;
        j << "},";

        j << "\"alu\":{";
        j << "\"in1\":" << static_cast<int32_t>(processor.getALUIn1()) << ",";
        j << "\"in2\":" << static_cast<int32_t>(processor.getALUIn2()) << ",";
        j << "\"result\":" << processor.getALUResult() << ",";
        j << "\"mulLow\":" << processor.getMulLow() << ",";
        j << "\"mulHigh\":" << processor.getMulHigh() << ",";
        j << "\"jumpTaken\":" << (processor.isJumpTaken() ? "true" : "false");
        j << "},";

        uint8_t rf = processor.getRF();
        j << "\"rf\":{";
        j << "\"raw\":" << static_cast<unsigned>(rf) << ",";
        j << "\"sf\":" << ((rf >> 3) & 1U) << ",";
        j << "\"zf\":" << ((rf >> 2) & 1U) << ",";
        j << "\"of\":" << ((rf >> 1) & 1U) << ",";
        j << "\"cf\":" << (rf & 1U);
        j << "},";

        j << "\"regs\":[";
        for (size_t i = 0; i < 8; ++i) {
            if (i > 0) j << ",";
            uint32_t u = processor.getReg(i);
            int32_t s = static_cast<int32_t>(u);
            j << "{\"idx\":" << i
              << ",\"name\":\"R" << (i + 1) << "\""
              << ",\"uval\":" << u
              << ",\"sval\":" << s
              << ",\"hex\":\"" << hex32(u) << "\"}";
        }
        j << "],";

        // 64-битные знаковые пары R8:R7 и R5:R4
        uint64_t uR8R7 = (static_cast<uint64_t>(processor.getReg(7)) << 32) | processor.getReg(6);
        uint64_t uR5R4 = (static_cast<uint64_t>(processor.getReg(4)) << 32) | processor.getReg(3);
        j << "\"pairR8R7\":\"" << static_cast<int64_t>(uR8R7) << "\",";
        j << "\"pairR8R7Hex\":\"" << hex64(uR8R7) << "\",";
        j << "\"pairR5R4\":\"" << static_cast<int64_t>(uR5R4) << "\",";
        j << "\"pairR5R4Hex\":\"" << hex64(uR5R4) << "\",";

        j << "\"changedRegs\":[";
        for (size_t i = 0; i < changed_regs.size(); ++i) {
            if (i > 0) j << ",";
            j << changed_regs[i];
        }
        j << "],";

        j << "\"lastMemRead\":" << last_mem_read << ",";
        j << "\"lastMemWrite\":" << last_mem_write << ",";
        j << "\"textSize\":" << asm_parser.getTextSize() << ",";
        j << "\"dataSize\":" << asm_parser.getDataSize() << ",";

        j << "\"listing\":[";
        const auto& listing = asm_parser.getListing();
        for (size_t i = 0; i < listing.size(); ++i) {
            if (i > 0) j << ",";
            j << "{\"addr\":" << listing[i].address
              << ",\"word\":" << listing[i].machine_code
              << ",\"hex\":\"" << hex32(listing[i].machine_code) << "\""
              << ",\"source\":\"" << jsonEscape(listing[i].source) << "\""
              << ",\"disasm\":\"" << jsonEscape(cpu::disassembleWord(listing[i].machine_code)) << "\"}";
        }
        j << "],";

        j << "\"imemWords\":[";
        for (size_t i = 0; i < HarvardMemory::IMEM_WORDS; ++i) {
            if (i > 0) j << ",";
            j << mem.readInstruction(static_cast<uint16_t>(i));
        }
        j << "],";

        j << "\"dmemWords\":[";
        for (size_t i = 0; i < HarvardMemory::DMEM_WORDS; ++i) {
            if (i > 0) j << ",";
            j << static_cast<int32_t>(mem.readData(static_cast<uint16_t>(i)));
        }
        j << "],";

        // Группировка меток .text по адресам
        std::map<uint16_t, std::vector<std::string>> tmap;
        for (const auto& kv : asm_parser.getTextLabels()) {
            tmap[kv.second].push_back(kv.first);
        }
        j << "\"textLabels\":{";
        bool first = true;
        for (const auto& kv : tmap) {
            if (!first) j << ",";
            first = false;
            j << "\"" << kv.first << "\":[";
            for (size_t k = 0; k < kv.second.size(); ++k) {
                if (k > 0) j << ",";
                j << "\"" << jsonEscape(kv.second[k]) << "\"";
            }
            j << "]";
        }
        j << "},";

        // Группировка меток .data по адресам
        std::map<uint16_t, std::vector<std::string>> dmap;
        for (const auto& kv : asm_parser.getDataLabels()) {
            dmap[kv.second].push_back(kv.first);
        }
        j << "\"dataLabels\":{";
        first = true;
        for (const auto& kv : dmap) {
            if (!first) j << ",";
            first = false;
            j << "\"" << kv.first << "\":[";
            for (size_t k = 0; k < kv.second.size(); ++k) {
                if (k > 0) j << ",";
                j << "\"" << jsonEscape(kv.second[k]) << "\"";
            }
            j << "]";
        }
        j << "},";

        j << "\"breakpoints\":[";
        first = true;
        for (uint16_t bp : breakpoints) {
            if (!first) j << ",";
            first = false;
            j << bp;
        }
        j << "],";

        j << "\"lastStepLog\":\"" << jsonEscape(last_step_log) << "\"";
        j << "}";
        return j.str();
    }
};

// ---------- Пресеты и чтение файлов ----------

std::string readFileText(const std::filesystem::path& p)
{
    std::ifstream f(p, std::ios::binary);
    if (!f.is_open()) return "";
    std::ostringstream ss;
    ss << f.rdbuf();
    return ss.str();
}

std::filesystem::path findProjectRoot(const char* argv0)
{
    std::error_code ec;
    std::vector<std::filesystem::path> candidates;
    auto cwd = std::filesystem::current_path(ec);
    if (!ec && !cwd.empty()) {
        candidates.push_back(cwd);
    }
#ifdef _WIN32
    (void)argv0;
    wchar_t wbuf[4096] = {};
    DWORD len = GetModuleFileNameW(nullptr, wbuf, 4096);
    if (len > 0) {
        auto exeDir = std::filesystem::path(wbuf).parent_path();
        if (!exeDir.empty()) {
            candidates.push_back(exeDir);
            candidates.push_back(exeDir.parent_path());
            candidates.push_back(exeDir.parent_path().parent_path());
        }
    }
#else
    if (argv0 && argv0[0] != '\0') {
        auto exeDir = std::filesystem::weakly_canonical(std::filesystem::path(argv0), ec).parent_path();
        if (!exeDir.empty()) {
            candidates.push_back(exeDir);
            candidates.push_back(exeDir.parent_path());
            candidates.push_back(exeDir.parent_path().parent_path());
        }
    }
#endif
    for (const auto& c : candidates) {
        if (std::filesystem::exists(c / "web" / "index.html", ec)) {
            return c;
        }
    }
    return cwd;
}

std::string buildPresetsJson(const std::filesystem::path& root)
{
    std::string p1 = readFileText(root / "Asm_code" / "sum_arr.asm");
    if (p1.empty()) {
        p1 = ".data\narray: 10, 5, 12, -3, 8, 15, -7, 2, 10, -4, 6\n\n.text\nLOAD R1, [array]\nMOV R2, array\nMOV R4, 0\nM1:\nADD R2, R2, 1\nLOAD R3, [R2]\nADD R4, R4, R3\nSUB R1, R1, 1\nJNZ M1\nHALT\n";
    }

    std::string p2 = readFileText(root / "Asm_code" / "sum_mul_arr.asm");
    if (p2.empty()) {
        p2 = ".data\nA: 10, 5, 12, -3, 8, 15, -7, 2, 10, -4, 6\nB: 10, 52, 122, -31, 111, 5, -45, 4, 15, -4, 1\n\n.text\nLOAD R1, [A]\nMOV R2, A\nMOV R3, B\nMOV R7, 0\nMOV R8, 0\nM1:\nADD R2, R2, 1\nADD R3, R3, 1\nLOAD R4, [R2]\nLOAD R6, [R3]\nMUL R4, R4, R6\nADD R7, R7, R4\nADC R8, R8, R5\nSUB R1, R1, 1\nJNZ M1\nHALT\n";
    }

    std::string p3 =
        ".data\n"
        "; Демонстрация выхода за пределы 32 бит при 64-битной свёртке (MUL + ADD + ADC) и записи STORE\n"
        "A: 3, 100000, 100000, -50000\n"
        "B: 3, 100000, 80000, 40000\n"
        "res_lo: 0\n"
        "res_hi: 0\n\n"
        ".text\n"
        "LOAD R1, [A]         ; N = 3 элемента\n"
        "MOV R2, A            ; адрес массива A\n"
        "MOV R3, B            ; адрес массива B\n"
        "MOV R7, 0            ; младшие 32 бита суммы\n"
        "MOV R8, 0            ; старшие 32 бита суммы\n\n"
        "LOOP:\n"
        "ADD R2, R2, 1\n"
        "ADD R3, R3, 1\n"
        "LOAD R4, [R2]        ; A[i]\n"
        "LOAD R6, [R3]        ; B[i]\n"
        "MUL R4, R4, R6       ; R5:R4 = A[i] * B[i] (64 бита)\n"
        "ADD R7, R7, R4       ; младшие биты + перенос CF\n"
        "ADC R8, R8, R5       ; старшие биты с учётом CF\n"
        "SUB R1, R1, 1\n"
        "JNZ LOOP\n\n"
        "STORE [res_lo], R7   ; сохраняем младшее слово результата в DMEM\n"
        "STORE [res_hi], R8   ; сохраняем старшее слово результата в DMEM\n"
        "HALT                 ; Ожидается 64-бит R8:R7 = 16 000 000 000 (R8 = 3, R7 = -1179869184)\n";

    std::ostringstream j;
    j << "{\"presets\":[";
    j << "{\"id\":\"sum_arr\",\"name\":\"Задание 1: Сумма массива (sum_arr.asm -> R4 = 44)\",\"source\":\"" << jsonEscape(p1) << "\"},";
    j << "{\"id\":\"sum_mul_arr\",\"name\":\"Задание 2: Свёртка массивов 64-бит (sum_mul_arr.asm -> 3275)\",\"source\":\"" << jsonEscape(p2) << "\"},";
    j << "{\"id\":\"overflow64\",\"name\":\"Демо 64-бит: Переполнение 32-бит + ADC + STORE\",\"source\":\"" << jsonEscape(p3) << "\"}";
    j << "]}";
    return j.str();
}

// ---------- HTTP обработка ----------

void sendHttpResponse(socket_t client, int status, const char* statusText,
                      const std::string& contentType, const std::string& body,
                      const std::string& extraHeaders = "")
{
    std::ostringstream hdr;
    hdr << "HTTP/1.1 " << status << " " << statusText << "\r\n"
        << "Content-Type: " << contentType << "\r\n"
        << "Content-Length: " << body.size() << "\r\n"
        << "Cache-Control: no-store\r\n"
        << "Connection: close\r\n"
        << extraHeaders
        << "\r\n";

    std::string full = hdr.str() + body;
    size_t sent = 0;
    while (sent < full.size()) {
        int n = send(client, full.data() + sent, static_cast<int>(full.size() - sent), 0);
        if (n <= 0) break;
        sent += static_cast<size_t>(n);
    }
}

void handleClient(socket_t client, DebuggerSession& session, const std::filesystem::path& root)
{
    std::string req;
    char buf[8192];
    size_t headerEnd = std::string::npos;
    size_t contentLength = 0;

    while (true) {
        int n = recv(client, buf, sizeof(buf), 0);
        if (n <= 0) break;
        req.append(buf, static_cast<size_t>(n));

        if (headerEnd == std::string::npos) {
            headerEnd = req.find("\r\n\r\n");
            if (headerEnd != std::string::npos) {
                std::string headersLower = req.substr(0, headerEnd);
                for (char& c : headersLower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
                size_t clPos = headersLower.find("content-length:");
                if (clPos != std::string::npos) {
                    size_t valStart = clPos + 15;
                    while (valStart < headersLower.size() && headersLower[valStart] == ' ') ++valStart;
                    contentLength = static_cast<size_t>(std::stoul(headersLower.substr(valStart)));
                }
            }
        }

        if (headerEnd != std::string::npos && req.size() >= headerEnd + 4 + contentLength) {
            break;
        }
    }

    if (headerEnd == std::string::npos) {
        closeSocket(client);
        return;
    }

    std::istringstream firstLine(req.substr(0, req.find("\r\n")));
    std::string method, path;
    firstLine >> method >> path;
    size_t qpos = path.find('?');
    if (qpos != std::string::npos) path = path.substr(0, qpos);

    std::string body = req.substr(headerEnd + 4, contentLength);

    // Статические файлы веб-интерфейса
    if (method == "GET" && (path == "/" || path == "/index.html")) {
        std::string html = readFileText(root / "web" / "index.html");
        sendHttpResponse(client, 200, "OK", "text/html; charset=utf-8", html);
    } else if (method == "GET" && path == "/styles.css") {
        std::string css = readFileText(root / "web" / "styles.css");
        sendHttpResponse(client, 200, "OK", "text/css; charset=utf-8", css);
    } else if (method == "GET" && path == "/app.js") {
        std::string js = readFileText(root / "web" / "app.js");
        sendHttpResponse(client, 200, "OK", "application/javascript; charset=utf-8", js);
    }
    // API эндпоинты
    else if (method == "GET" && path == "/api/presets") {
        sendHttpResponse(client, 200, "OK", "application/json; charset=utf-8", buildPresetsJson(root));
    } else if (method == "GET" && path == "/api/state") {
        sendHttpResponse(client, 200, "OK", "application/json; charset=utf-8", session.toJsonState());
    } else if (method == "GET" && path == "/api/log") {
        std::string logText = session.buildFullLog();
        sendHttpResponse(client, 200, "OK", "text/plain; charset=utf-8", logText,
                         "Content-Disposition: inline; filename=\"log_var7.txt\"\r\n");
    } else if (method == "POST" && path == "/api/assemble") {
        std::string src;
        extractJsonString(body, "source", src);
        bool ok = session.assembleSource(src);
        std::string resp = std::string("{\"ok\":") + (ok ? "true" : "false") +
                           ",\"error\":\"" + jsonEscape(session.error_msg) + "\"" +
                           ",\"state\":" + session.toJsonState() + "}";
        sendHttpResponse(client, 200, "OK", "application/json; charset=utf-8", resp);
    } else if (method == "POST" && path == "/api/step") {
        session.stepOnce();
        std::string resp = "{\"ok\":true,\"state\":" + session.toJsonState() + "}";
        sendHttpResponse(client, 200, "OK", "application/json; charset=utf-8", resp);
    } else if (method == "POST" && path == "/api/step_back") {
        bool ok = session.stepBack();
        std::string resp = std::string("{\"ok\":") + (ok ? "true" : "false") +
                           ",\"state\":" + session.toJsonState() + "}";
        sendHttpResponse(client, 200, "OK", "application/json; charset=utf-8", resp);
    } else if (method == "POST" && path == "/api/run") {
        bool stoppedBp = false, hitLim = false;
        session.runToEndOrBreakpoint(stoppedBp, hitLim);
        std::string resp = std::string("{\"ok\":true") +
                           ",\"stoppedAtBreakpoint\":" + (stoppedBp ? "true" : "false") +
                           ",\"hitStepLimit\":" + (hitLim ? "true" : "false") +
                           ",\"state\":" + session.toJsonState() + "}";
        sendHttpResponse(client, 200, "OK", "application/json; charset=utf-8", resp);
    } else if (method == "POST" && path == "/api/reset") {
        session.reset();
        std::string resp = "{\"ok\":true,\"state\":" + session.toJsonState() + "}";
        sendHttpResponse(client, 200, "OK", "application/json; charset=utf-8", resp);
    } else if (method == "POST" && path == "/api/breakpoint") {
        int64_t addr = 0;
        if (extractJsonInt(body, "address", addr) && addr >= 0 && addr < static_cast<int64_t>(HarvardMemory::IMEM_WORDS)) {
            uint16_t uaddr = static_cast<uint16_t>(addr);
            if (session.breakpoints.count(uaddr)) session.breakpoints.erase(uaddr);
            else session.breakpoints.insert(uaddr);
        }
        std::string resp = "{\"ok\":true,\"state\":" + session.toJsonState() + "}";
        sendHttpResponse(client, 200, "OK", "application/json; charset=utf-8", resp);
    } else if (method == "POST" && path == "/api/clear_breakpoints") {
        session.breakpoints.clear();
        std::string resp = "{\"ok\":true,\"state\":" + session.toJsonState() + "}";
        sendHttpResponse(client, 200, "OK", "application/json; charset=utf-8", resp);
    } else if (method == "POST" && path == "/api/edit_dmem") {
        int64_t addr = 0, val = 0;
        if (extractJsonInt(body, "address", addr) && extractJsonInt(body, "value", val) &&
            addr >= 0 && addr < static_cast<int64_t>(HarvardMemory::DMEM_WORDS)) {
            session.mem.writeData(static_cast<uint16_t>(addr), static_cast<uint32_t>(static_cast<int32_t>(val)));
            session.last_mem_write = static_cast<int>(addr);
        }
        std::string resp = "{\"ok\":true,\"state\":" + session.toJsonState() + "}";
        sendHttpResponse(client, 200, "OK", "application/json; charset=utf-8", resp);
    } else if (method == "POST" && path == "/api/edit_reg") {
        int64_t reg = 0, val = 0;
        if (extractJsonInt(body, "reg", reg) && extractJsonInt(body, "value", val) && reg >= 0 && reg < 8) {
            session.processor.setReg(static_cast<size_t>(reg), static_cast<uint32_t>(static_cast<int32_t>(val)));
            session.changed_regs = { static_cast<int>(reg) };
        }
        std::string resp = "{\"ok\":true,\"state\":" + session.toJsonState() + "}";
        sendHttpResponse(client, 200, "OK", "application/json; charset=utf-8", resp);
    } else {
        sendHttpResponse(client, 404, "Not Found", "application/json; charset=utf-8", "{\"error\":\"Not found\"}");
    }

    closeSocket(client);
}

} // namespace

int main(int argc, char* argv[])
{
#ifdef _WIN32
    SetConsoleOutputCP(CP_UTF8);
    WSADATA wsa;
    if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) {
        std::cerr << "WSAStartup failed\n";
        return 1;
    }
#endif

    uint16_t port = 8080;
    bool openBrowser = false;
    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--port" && i + 1 < argc) {
            port = static_cast<uint16_t>(std::stoi(argv[++i]));
        } else if (arg == "--open") {
            openBrowser = true;
        }
    }

    std::filesystem::path root = findProjectRoot(argc > 0 ? argv[0] : nullptr);
    DebuggerSession session;

    // Предзагружаем первую контрольную программу
    std::string initialAsm = readFileText(root / "Asm_code" / "sum_arr.asm");
    if (!initialAsm.empty()) {
        session.assembleSource(initialAsm);
    }

    socket_t serverSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (serverSock == INVALID_SOCK) {
        std::cerr << "Failed to create socket\n";
        return 1;
    }

    int opt = 1;
    setsockopt(serverSock, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons(port);

    if (bind(serverSock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0) {
        std::cerr << "Port " << port << " is busy, trying next available port...\n";
        for (uint16_t p = static_cast<uint16_t>(port + 1); p < port + 20; ++p) {
            addr.sin_port = htons(p);
            if (bind(serverSock, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) == 0) {
                port = p;
                break;
            }
        }
    }

    if (listen(serverSock, 16) != 0) {
        std::cerr << "listen() failed\n";
        closeSocket(serverSock);
        return 1;
    }

    std::string url = "http://127.0.0.1:" + std::to_string(port);
    std::cout << "=========================================================\n";
    std::cout << "  CPU Emulator (Вариант 7) — Веб-интерфейс отладчика\n";
    std::cout << "  Корень проекта: " << root.u8string() << "\n";
    std::cout << "  Адрес интерфейса: " << url << "\n";
    std::cout << "  Нажмите Ctrl+C для остановки сервера.\n";
    std::cout << "=========================================================\n" << std::flush;

#ifdef _WIN32
    if (openBrowser) {
        ShellExecuteA(nullptr, "open", url.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
#endif

    while (true) {
        sockaddr_in clientAddr{};
#ifdef _WIN32
        int clientLen = sizeof(clientAddr);
#else
        socklen_t clientLen = sizeof(clientAddr);
#endif
        socket_t client = accept(serverSock, reinterpret_cast<sockaddr*>(&clientAddr), &clientLen);
        if (client == INVALID_SOCK) continue;
        handleClient(client, session, root);
    }

    closeSocket(serverSock);
#ifdef _WIN32
    WSACleanup();
#endif
    return 0;
}

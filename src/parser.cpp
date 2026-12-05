#include "parser.h"
#include "CPU.h"
#include "mem.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iostream>
#include <sstream>
#include <stdexcept>

parser::parser(HarvardMemory& mem) : memory(mem)
{
}

std::string parser::trim(const std::string& s)
{
    size_t start = s.find_first_not_of(" \t\r\n");
    if (start == std::string::npos) return "";
    size_t end = s.find_last_not_of(" \t\r\n");
    return s.substr(start, end - start + 1);
}

std::string parser::toUpper(std::string s)
{
    for (char& c : s) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return s;
}

std::vector<std::string> parser::splitOperands(const std::string& s)
{
    std::vector<std::string> result;
    std::stringstream ss(s);
    std::string item;
    while (std::getline(ss, item, ',')) {
        item = trim(item);
        if (!item.empty()) {
            result.push_back(item);
        }
    }
    return result;
}

int parser::parseRegister(const std::string& token)
{
    std::string u = toUpper(trim(token));
    if (u.size() < 2 || u[0] != 'R') {
        return -1;
    }
    for (size_t i = 1; i < u.size(); ++i) {
        if (!std::isdigit(static_cast<unsigned char>(u[i]))) return -1;
    }
    int idx = std::stoi(u.substr(1)) - 1;
    if (idx < 0 || idx >= 8) return -1;
    return idx;
}

int32_t parser::parseImmediateOrDataLabel(const std::string& token) const
{
    std::string t = trim(token);
    auto it = data_labels.find(t);
    if (it != data_labels.end()) {
        return static_cast<int32_t>(it->second);
    }
    size_t pos = 0;
    int32_t val = std::stoi(t, &pos, 0);
    if (pos != t.size()) {
        throw std::runtime_error("Invalid immediate or label: " + t);
    }
    return val;
}

uint16_t parser::parseTextLabel(const std::string& token) const
{
    std::string t = trim(token);
    auto it = text_labels.find(t);
    if (it != text_labels.end()) {
        return it->second;
    }
    throw std::runtime_error("Unknown jump label: " + t);
}

bool parser::parseDataLine(const std::string& line)
{
    size_t colon = line.find(':');
    if (colon == std::string::npos) {
        last_error = "Data syntax error (expected ':'): " + line;
        std::cout << last_error << '\n';
        return false;
    }
    std::string name = trim(line.substr(0, colon));
    if (name.empty()) {
        last_error = "Empty data label in line: " + line;
        std::cout << last_error << '\n';
        return false;
    }
    data_labels[name] = data_address;

    std::string rest = trim(line.substr(colon + 1));
    std::vector<std::string> vals = splitOperands(rest);
    for (const auto& v : vals) {
        size_t pos = 0;
        int32_t num = std::stoi(v, &pos, 0);
        if (pos != v.size()) {
            last_error = "Invalid number in .data: " + v;
            std::cout << last_error << '\n';
            return false;
        }
        memory.writeData(data_address, static_cast<uint32_t>(num));
        data_address++;
    }
    return true;
}

bool parser::encodeInstruction(const std::string& line)
{
    std::stringstream ss(line);
    std::string mnemonic;
    ss >> mnemonic;
    mnemonic = toUpper(mnemonic);

    std::string rest;
    std::getline(ss, rest);
    std::vector<std::string> ops = splitOperands(rest);

    OPCODE opcode = OPCODE::NOP;
    ADDR_MODE mode = ADDR_MODE::REG;
    uint8_t op1 = 0;
    uint8_t op2 = 0;
    uint32_t op3 = 0;

    auto requireOps = [&](size_t expected) {
        if (ops.size() != expected) {
            throw std::runtime_error(mnemonic + ": expected " + std::to_string(expected) +
                                     " operands, got " + std::to_string(ops.size()));
        }
    };

    if (mnemonic == "NOP") {
        requireOps(0);
        opcode = OPCODE::NOP;
    } else if (mnemonic == "HALT") {
        requireOps(0);
        opcode = OPCODE::HALT;
    } else if (mnemonic == "LOAD") {
        requireOps(2);
        opcode = OPCODE::LOAD;
        int rd = parseRegister(ops[0]);
        if (rd < 0) throw std::runtime_error("LOAD: invalid destination register " + ops[0]);
        op1 = static_cast<uint8_t>(rd);

        std::string memOp = trim(ops[1]);
        if (memOp.size() < 3 || memOp.front() != '[' || memOp.back() != ']') {
            throw std::runtime_error("LOAD: memory operand must be in [...]: " + memOp);
        }
        std::string inner = trim(memOp.substr(1, memOp.size() - 2));
        int rs = parseRegister(inner);
        if (rs >= 0) {
            mode = ADDR_MODE::INDIRECT;
            op2 = static_cast<uint8_t>(rs);
        } else {
            mode = ADDR_MODE::DIRECT;
            op3 = static_cast<uint32_t>(parseImmediateOrDataLabel(inner)) & 0x3FFFFU;
        }
    } else if (mnemonic == "STORE") {
        requireOps(2);
        opcode = OPCODE::STORE;
        std::string memOp = trim(ops[0]);
        if (memOp.size() < 3 || memOp.front() != '[' || memOp.back() != ']') {
            throw std::runtime_error("STORE: memory operand must be in [...]: " + memOp);
        }
        int rs = parseRegister(ops[1]);
        if (rs < 0) throw std::runtime_error("STORE: invalid source register " + ops[1]);
        op1 = static_cast<uint8_t>(rs);

        std::string inner = trim(memOp.substr(1, memOp.size() - 2));
        int rbase = parseRegister(inner);
        if (rbase >= 0) {
            mode = ADDR_MODE::INDIRECT;
            op2 = static_cast<uint8_t>(rbase);
        } else {
            mode = ADDR_MODE::DIRECT;
            op3 = static_cast<uint32_t>(parseImmediateOrDataLabel(inner)) & 0x3FFFFU;
        }
    } else if (mnemonic == "MOV") {
        requireOps(2);
        opcode = OPCODE::MOV;
        int rd = parseRegister(ops[0]);
        if (rd < 0) throw std::runtime_error("MOV: invalid destination register " + ops[0]);
        op1 = static_cast<uint8_t>(rd);

        int rs = parseRegister(ops[1]);
        if (rs >= 0) {
            mode = ADDR_MODE::REG;
            op2 = static_cast<uint8_t>(rs);
        } else {
            mode = ADDR_MODE::IMMEDIATE;
            int32_t val = parseImmediateOrDataLabel(ops[1]);
            op3 = static_cast<uint32_t>(val) & 0x3FFFFU;
        }
    } else if (mnemonic == "ADD" || mnemonic == "SUB" || mnemonic == "ADC") {
        requireOps(3);
        opcode = (mnemonic == "ADD") ? OPCODE::ADD : (mnemonic == "SUB" ? OPCODE::SUB : OPCODE::ADC);
        int rd = parseRegister(ops[0]);
        int rs1 = parseRegister(ops[1]);
        if (rd < 0 || rs1 < 0) {
            throw std::runtime_error(mnemonic + ": invalid register operand");
        }
        op1 = static_cast<uint8_t>(rd);
        op2 = static_cast<uint8_t>(rs1);

        int rs2 = parseRegister(ops[2]);
        if (rs2 >= 0) {
            mode = ADDR_MODE::REG;
            op3 = static_cast<uint32_t>(rs2);
        } else {
            mode = ADDR_MODE::IMMEDIATE;
            int32_t val = parseImmediateOrDataLabel(ops[2]);
            op3 = static_cast<uint32_t>(val) & 0x3FFFFU;
        }
    } else if (mnemonic == "MUL") {
        requireOps(3);
        opcode = OPCODE::MUL;
        mode = ADDR_MODE::REG;
        int rd  = parseRegister(ops[0]);
        int rs1 = parseRegister(ops[1]);
        int rs2 = parseRegister(ops[2]);
        if (rd < 0 || rs1 < 0 || rs2 < 0) {
            throw std::runtime_error("MUL: all 3 operands must be registers");
        }
        op1 = static_cast<uint8_t>(rd);
        op2 = static_cast<uint8_t>(rs1);
        op3 = static_cast<uint32_t>(rs2);
    } else if (mnemonic == "CMP") {
        requireOps(2);
        opcode = OPCODE::CMP;
        int rs1 = parseRegister(ops[0]);
        if (rs1 < 0) throw std::runtime_error("CMP: invalid first register " + ops[0]);
        op2 = static_cast<uint8_t>(rs1);

        int rs2 = parseRegister(ops[1]);
        if (rs2 >= 0) {
            mode = ADDR_MODE::REG;
            op3 = static_cast<uint32_t>(rs2);
        } else {
            mode = ADDR_MODE::IMMEDIATE;
            op3 = static_cast<uint32_t>(parseImmediateOrDataLabel(ops[1])) & 0x3FFFFU;
        }
    } else if (mnemonic == "JMP" || mnemonic == "JZ" || mnemonic == "JNZ" || mnemonic == "JS" || mnemonic == "JNS") {
        requireOps(1);
        if (mnemonic == "JMP")      opcode = OPCODE::JMP;
        else if (mnemonic == "JZ")  opcode = OPCODE::JZ;
        else if (mnemonic == "JNZ") opcode = OPCODE::JNZ;
        else if (mnemonic == "JS")  opcode = OPCODE::JS;
        else                        opcode = OPCODE::JNS;
        mode = ADDR_MODE::IMMEDIATE;
        op3 = static_cast<uint32_t>(parseTextLabel(ops[0])) & 0x3FFFFU;
    } else {
        throw std::runtime_error("Unknown command: " + mnemonic);
    }

    uint32_t instruction =
        (static_cast<uint32_t>(opcode) << 28) |
        (static_cast<uint32_t>(mode)   << 26) |
        (static_cast<uint32_t>(op1)    << 22) |
        (static_cast<uint32_t>(op2)    << 18) |
        (op3 & 0x3FFFFU);

    memory.writeInstruction(text_address, instruction);
    listing.push_back({text_address, instruction, line});
    text_address++;
    return true;
}

bool parser::assembleStream(std::istream& file)
{
    data_labels.clear();
    text_labels.clear();
    listing.clear();
    last_error.clear();
    data_address = 0;
    text_address = 0;

    enum class Section { NONE, DATA, TEXT };
    Section sec = Section::NONE;

    std::vector<std::string> text_lines;
    std::string raw;

    try {
        // Проход 1: разбор .data и сбор меток в .text
        while (std::getline(file, raw)) {
            size_t comment = raw.find(';');
            if (comment != std::string::npos) {
                raw.erase(comment);
            }
            std::string line = trim(raw);
            if (line.empty()) continue;

            std::string upper = toUpper(line);
            if (upper == ".DATA") {
                sec = Section::DATA;
                continue;
            }
            if (upper == ".TEXT") {
                sec = Section::TEXT;
                continue;
            }

            if (sec == Section::DATA) {
                if (!parseDataLine(line)) return false;
            } else if (sec == Section::TEXT) {
                size_t colon = line.find(':');
                if (colon != std::string::npos) {
                    std::string label = trim(line.substr(0, colon));
                    text_labels[label] = static_cast<uint16_t>(text_lines.size());
                    std::string after = trim(line.substr(colon + 1));
                    if (!after.empty()) {
                        text_lines.push_back(after);
                    }
                } else {
                    text_lines.push_back(line);
                }
            } else {
                last_error = "Statement outside .data or .text section: " + line;
                std::cout << last_error << '\n';
                return false;
            }
        }

        // Проход 2: кодирование инструкций в память команд (IMEM)
        for (const auto& tline : text_lines) {
            if (!encodeInstruction(tline)) return false;
        }
    } catch (const std::exception& ex) {
        last_error = ex.what();
        std::cout << "Assembly error: " << ex.what() << '\n';
        return false;
    }

    return true;
}

bool parser::assemble(const std::string& path)
{
    std::ifstream file(path);
    if (!file.is_open()) {
        last_error = "Cannot open file: " + path;
        std::cout << last_error << '\n';
        return false;
    }
    return assembleStream(file);
}

bool parser::assembleString(const std::string& source)
{
    std::istringstream iss(source);
    return assembleStream(iss);
}

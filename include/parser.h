#ifndef PARSER_H
#define PARSER_H

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

class HarvardMemory;

struct AsmLineInfo {
    uint16_t address;
    uint32_t machine_code;
    std::string source;
};

class parser
{
private:
    std::unordered_map<std::string, uint16_t> data_labels;
    std::unordered_map<std::string, uint16_t> text_labels;
    uint16_t data_address = 0;
    uint16_t text_address = 0;

    HarvardMemory& memory;
    std::vector<AsmLineInfo> listing;
    std::string last_error;

    static std::string trim(const std::string& s);
    static std::string toUpper(std::string s);
    static std::vector<std::string> splitOperands(const std::string& s);
    static int parseRegister(const std::string& token);
    int32_t parseImmediateOrDataLabel(const std::string& token) const;
    uint16_t parseTextLabel(const std::string& token) const;

    bool parseDataLine(const std::string& line);
    bool encodeInstruction(const std::string& line);
    bool assembleStream(std::istream& in);

public:
    explicit parser(HarvardMemory& mem);

    bool assemble(const std::string& path);
    bool assembleString(const std::string& source);

    const std::vector<AsmLineInfo>& getListing() const { return listing; }
    const std::unordered_map<std::string, uint16_t>& getDataLabels() const { return data_labels; }
    const std::unordered_map<std::string, uint16_t>& getTextLabels() const { return text_labels; }
    const std::string& getLastError() const { return last_error; }
    uint16_t getDataSize() const { return data_address; }
    uint16_t getTextSize() const { return text_address; }
};

#endif // PARSER_H

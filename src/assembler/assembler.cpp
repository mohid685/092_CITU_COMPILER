#include "assembler.hpp"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <limits>
#include <set>
#include <sstream>

namespace citu::assembler {
namespace {

std::string trim(const std::string& value) {
    const auto first = std::find_if_not(value.begin(), value.end(),
        [](unsigned char ch) { return std::isspace(ch) != 0; });
    if (first == value.end()) {
        return {};
    }

    const auto last = std::find_if_not(value.rbegin(), value.rend(),
        [](unsigned char ch) { return std::isspace(ch) != 0; }).base();
    return std::string(first, last);
}

std::string lowercase(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return value;
}

bool isIdentifier(const std::string& value) {
    if (value.empty() ||
        !(std::isalpha(static_cast<unsigned char>(value[0])) != 0 ||
          value[0] == '_' || value[0] == '.' || value[0] == '$')) {
        return false;
    }

    return std::all_of(value.begin() + 1, value.end(), [](unsigned char ch) {
        return std::isalnum(ch) != 0 || ch == '_' || ch == '.' || ch == '$' || ch == '?';
    });
}

bool isRegister(const std::string& value) {
    static const std::set<std::string> registers = {
        "rax", "rbx", "rcx", "rdx", "rsi", "rdi", "rsp", "rbp",
        "eax", "ebx", "ecx", "edx", "esi", "edi", "esp", "ebp",
        "ax", "bx", "cx", "dx", "si", "di", "sp", "bp",
        "al", "bl", "cl", "dl", "ah", "bh", "ch", "dh",
        "sil", "dil", "spl", "bpl",
        "r8", "r9", "r10", "r11", "r12", "r13", "r14", "r15",
        "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d",
        "r8w", "r9w", "r10w", "r11w", "r12w", "r13w", "r14w", "r15w",
        "r8b", "r9b", "r10b", "r11b", "r12b", "r13b", "r14b", "r15b",
        "xmm0", "xmm1", "xmm2", "xmm3", "xmm4", "xmm5", "xmm6", "xmm7",
        "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15"
    };
    return registers.find(lowercase(value)) != registers.end();
}

bool parseInteger(const std::string& text, long long& value) {
    if (text.empty()) {
        return false;
    }

    errno = 0;
    char* end = nullptr;
    const long long parsed = std::strtoll(text.c_str(), &end, 0);
    if (errno == ERANGE || end == text.c_str() || *end != '\0') {
        return false;
    }
    value = parsed;
    return true;
}

bool splitTopLevel(const std::string& text, char delimiter,
    std::vector<std::string>& parts, std::string& error) {
    parts.clear();
    std::size_t start = 0;
    int bracketDepth = 0;
    char quote = '\0';
    bool escaped = false;

    for (std::size_t i = 0; i < text.size(); ++i) {
        const char ch = text[i];
        if (quote != '\0') {
            if (escaped) {
                escaped = false;
            }
            else if (ch == '\\') {
                escaped = true;
            }
            else if (ch == quote) {
                quote = '\0';
            }
            continue;
        }

        if (ch == '"' || ch == '\'') {
            quote = ch;
        }
        else if (ch == '[') {
            ++bracketDepth;
        }
        else if (ch == ']') {
            if (--bracketDepth < 0) {
                error = "unexpected closing bracket";
                return false;
            }
        }
        else if (ch == delimiter && bracketDepth == 0) {
            const std::string part = trim(text.substr(start, i - start));
            if (part.empty()) {
                error = "empty item between delimiters";
                return false;
            }
            parts.push_back(part);
            start = i + 1;
        }
    }

    if (quote != '\0') {
        error = "unterminated quoted string";
        return false;
    }
    if (bracketDepth != 0) {
        error = "unterminated memory operand";
        return false;
    }

    const std::string last = trim(text.substr(start));
    if (last.empty()) {
        if (!parts.empty() || !trim(text).empty()) {
            error = "trailing delimiter";
            return false;
        }
        return true;
    }
    parts.push_back(last);
    return true;
}

std::string removeComment(const std::string& line) {
    char quote = '\0';
    bool escaped = false;
    for (std::size_t i = 0; i < line.size(); ++i) {
        const char ch = line[i];
        if (quote != '\0') {
            if (escaped) {
                escaped = false;
            }
            else if (ch == '\\') {
                escaped = true;
            }
            else if (ch == quote) {
                quote = '\0';
            }
        }
        else if (ch == '"' || ch == '\'') {
            quote = ch;
        }
        else if (ch == ';') {
            return line.substr(0, i);
        }
    }
    return line;
}

bool parseMemory(const std::string& text, Operand& operand, std::string& error) {
    std::string value = trim(text);
    const std::size_t space = value.find_first_of(" \t");
    if (space != std::string::npos) {
        const std::string size = lowercase(value.substr(0, space));
        if (size == "byte" || size == "word" || size == "dword" || size == "qword") {
            operand.width = size == "byte" ? 1 : size == "word" ? 2 : size == "dword" ? 4 : 8;
            value = trim(value.substr(space + 1));
        }
    }

    if (value.size() < 2 || value.front() != '[' || value.back() != ']') {
        error = "malformed memory operand";
        return false;
    }

    std::string expression = trim(value.substr(1, value.size() - 2));
    if (expression.rfind("rel ", 0) == 0) {
        expression = trim(expression.substr(4));
    }
    if (expression.empty()) {
        error = "empty memory expression";
        return false;
    }

    std::size_t split = std::string::npos;
    for (std::size_t i = 1; i < expression.size(); ++i) {
        if (expression[i] == '+' || expression[i] == '-') {
            split = i;
            break;
        }
    }
    const std::string first = trim(expression.substr(0, split));
    if (isRegister(first)) {
        operand.kind = OperandKind::Memory;
        operand.base = lowercase(first);
        if (split != std::string::npos) {
            std::string offset = trim(expression.substr(split + 1));
            if (offset.empty()) {
                error = "memory displacement is missing";
                return false;
            }
            if (expression[split] == '-') {
                offset.insert(offset.begin(), '-');
            }
            else if (offset[0] == '-') {
                error = "invalid memory displacement";
                return false;
            }
            if (!parseInteger(offset, operand.displacement)) {
                error = "memory operand must use a supported base register and constant displacement";
                return false;
            }
        }
        return true;
    }

    if (split == std::string::npos && isIdentifier(first)) {
        operand.kind = OperandKind::Memory;
        operand.symbol = first;
        return true;
    }

    error = "memory operand must use a supported base register or symbol";
    return false;
}

bool parseOperand(const std::string& text, Operand& operand, std::string& error) {
    operand.text = trim(text);
    if (operand.text.empty()) {
        error = "empty operand";
        return false;
    }

    std::string value = operand.text;
    if (value.front() == '[' ||
        lowercase(value).rfind("byte [", 0) == 0 ||
        lowercase(value).rfind("word [", 0) == 0 ||
        lowercase(value).rfind("dword [", 0) == 0 ||
        lowercase(value).rfind("qword [", 0) == 0) {
        return parseMemory(value, operand, error);
    }

    if (isRegister(value)) {
        operand.kind = OperandKind::Register;
        operand.text = lowercase(value);
        return true;
    }

    long long immediate = 0;
    if (parseInteger(value, immediate)) {
        operand.kind = OperandKind::Immediate;
        operand.immediate = immediate;
        return true;
    }

    if (isIdentifier(value)) {
        operand.kind = OperandKind::Symbol;
        operand.symbol = value;
        return true;
    }

    error = "unsupported operand syntax '" + value + "'";
    return false;
}

bool parseDataValue(const std::string& text, DataValue& value, std::string& error) {
    const std::string token = trim(text);
    if (token.size() >= 2 &&
        ((token.front() == '"' && token.back() == '"') ||
         (token.front() == '\'' && token.back() == '\''))) {
        value.kind = DataValue::Kind::String;
        value.sourceText = token;
        return true;
    }

    long long integer = 0;
    if (parseInteger(token, integer)) {
        value.kind = DataValue::Kind::Integer;
        value.sourceText = token;
        return true;
    }

    char* end = nullptr;
    errno = 0;
    std::strtod(token.c_str(), &end);
    if (!token.empty() && errno != ERANGE && end != token.c_str() && *end == '\0') {
        value.kind = DataValue::Kind::FloatingPoint;
        value.sourceText = token;
        return true;
    }

    error = "unsupported data initializer '" + token + "'";
    return false;
}

bool setError(ParseError& error, std::size_t line, const std::string& message) {
    error.line = line;
    error.column = 1;
    error.message = message;
    return false;
}

std::size_t labelColon(const std::string& line) {
    const std::size_t first = line.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return std::string::npos;
    }
    const std::size_t separator = line.find_first_of(" \t\r\n", first);
    const std::size_t colon = line.find(':', first);
    return colon != std::string::npos &&
        (separator == std::string::npos || colon < separator)
        ? colon : std::string::npos;
}

bool parseLine(const std::string& sourceLine, std::size_t lineNumber,
    AssemblyUnit& unit, Section& section, std::set<std::string>& definitions,
    ParseError& error) {
    std::string line = trim(removeComment(sourceLine));
    if (line.empty()) {
        return true;
    }

    const std::size_t colon = labelColon(line);
    if (colon != std::string::npos) {
        const std::string label = trim(line.substr(0, colon));
        if (!isIdentifier(label)) {
            return setError(error, lineNumber, "invalid label '" + label + "'");
        }
        if (!definitions.insert(label).second) {
            return setError(error, lineNumber, "duplicate label definition '" + label + "'");
        }

        Statement statement;
        statement.kind = Statement::Kind::Label;
        statement.section = section;
        statement.line = lineNumber;
        statement.name = label;
        unit.statements.push_back(statement);
        line = trim(line.substr(colon + 1));
        if (line.empty()) {
            return true;
        }
    }

    const std::size_t separator = line.find_first_of(" \t");
    const std::string head = separator == std::string::npos
        ? line : line.substr(0, separator);
    const std::string tail = separator == std::string::npos
        ? std::string() : trim(line.substr(separator + 1));
    const std::string directive = lowercase(head);

    if (directive == "default") {
        if (lowercase(tail) != "rel") {
            return setError(error, lineNumber, "only 'default rel' is supported");
        }
        unit.defaultRelativeAddressing = true;
        return true;
    }

    if (directive == "section") {
        const std::string name = lowercase(tail);
        if (name == ".data") section = Section::Data;
        else if (name == ".bss") section = Section::Bss;
        else if (name == ".rdata") section = Section::ReadOnlyData;
        else if (name == ".text") section = Section::Text;
        else return setError(error, lineNumber, "unsupported section '" + tail + "'");
        return true;
    }

    if (directive == "extern" || directive == "global") {
        std::vector<std::string> names;
        std::string splitError;
        if (!splitTopLevel(tail, ',', names, splitError) || names.empty()) {
            return setError(error, lineNumber,
                splitError.empty() ? directive + " requires at least one symbol" : splitError);
        }
        for (const std::string& name : names) {
            if (!isIdentifier(name)) {
                return setError(error, lineNumber, "invalid " + directive + " symbol '" + name + "'");
            }
            (directive == "extern" ? unit.externals : unit.globals).push_back(name);
        }
        return true;
    }

    if (directive == "db" || directive == "dd" || directive == "resb") {
        if (section == Section::None || section == Section::Text) {
            return setError(error, lineNumber, directive + " is not valid in the current section");
        }

        Statement statement;
        statement.kind = Statement::Kind::DataDeclaration;
        statement.section = section;
        statement.line = lineNumber;
        statement.mnemonic = directive;

        if (directive == "resb") {
            long long count = 0;
            if (!parseInteger(tail, count) || count < 0) {
                return setError(error, lineNumber, "resb requires a non-negative integer size");
            }
            statement.reserveBytes = static_cast<std::size_t>(count);
        }
        else {
            std::vector<std::string> values;
            std::string splitError;
            if (!splitTopLevel(tail, ',', values, splitError) || values.empty()) {
                return setError(error, lineNumber,
                    splitError.empty() ? directive + " requires at least one initializer" : splitError);
            }
            for (const std::string& token : values) {
                DataValue value;
                std::string valueError;
                if (!parseDataValue(token, value, valueError)) {
                    return setError(error, lineNumber, valueError);
                }
                statement.data.push_back(value);
            }
        }
        unit.statements.push_back(statement);
        return true;
    }

    if (section != Section::Text) {
        return setError(error, lineNumber, "instruction outside the .text section");
    }
    if (!isIdentifier(head)) {
        return setError(error, lineNumber, "invalid instruction mnemonic '" + head + "'");
    }

    Statement statement;
    statement.kind = Statement::Kind::Instruction;
    statement.section = section;
    statement.line = lineNumber;
    statement.mnemonic = lowercase(head);
    if (!tail.empty()) {
        std::vector<std::string> operands;
        std::string splitError;
        if (!splitTopLevel(tail, ',', operands, splitError)) {
            return setError(error, lineNumber, splitError);
        }
        for (const std::string& token : operands) {
            Operand operand;
            std::string operandError;
            if (!parseOperand(token, operand, operandError)) {
                return setError(error, lineNumber, operandError);
            }
            statement.operands.push_back(operand);
        }
    }
    unit.statements.push_back(statement);
    return true;
}

} // namespace

const char* sectionName(Section section) {
    switch (section) {
        case Section::Data: return ".data";
        case Section::Bss: return ".bss";
        case Section::ReadOnlyData: return ".rdata";
        case Section::Text: return ".text";
        case Section::None: return "(none)";
    }
    return "(unknown)";
}

bool parse(std::istream& input, AssemblyUnit& unit, ParseError& error) {
    unit = AssemblyUnit();
    error = ParseError();
    Section section = Section::None;
    std::set<std::string> definitions;
    std::string line;
    std::size_t lineNumber = 0;

    while (std::getline(input, line)) {
        ++lineNumber;
        if (!parseLine(line, lineNumber, unit, section, definitions, error)) {
            return false;
        }
    }

    if (input.bad()) {
        return setError(error, lineNumber + 1, "failed while reading assembly input");
    }
    return true;
}

bool parseFile(const std::string& path, AssemblyUnit& unit, ParseError& error) {
    std::ifstream input(path);
    if (!input.is_open()) {
        error.line = 0;
        error.column = 0;
        error.message = "could not open assembly file '" + path + "'";
        return false;
    }
    return parse(input, unit, error);
}

} // namespace citu::assembler

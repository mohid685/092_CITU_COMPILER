#ifndef CITU_ASSEMBLER_HPP
#define CITU_ASSEMBLER_HPP

#include <cstddef>
#include <istream>
#include <string>
#include <vector>

namespace citu::assembler {

enum class Section {
    None,
    Data,
    Bss,
    ReadOnlyData,
    Text
};

enum class OperandKind {
    Register,
    Memory,
    Immediate,
    Symbol
};

struct Operand {
    OperandKind kind = OperandKind::Symbol;
    std::string text;
    std::string base;
    std::string symbol;
    long long displacement = 0;
    long long immediate = 0;
    int width = 0;
};

struct DataValue {
    enum class Kind {
        String,
        Integer,
        FloatingPoint
    };

    Kind kind = Kind::Integer;
    std::string sourceText;
};

struct Statement {
    enum class Kind {
        Label,
        Instruction,
        DataDeclaration
    };

    Kind kind = Kind::Label;
    Section section = Section::None;
    std::size_t line = 0;
    std::string name;
    std::string mnemonic;
    std::vector<Operand> operands;
    std::vector<DataValue> data;
    std::size_t reserveBytes = 0;
};

struct AssemblyUnit {
    bool defaultRelativeAddressing = false;
    std::vector<std::string> externals;
    std::vector<std::string> globals;
    std::vector<Statement> statements;
};

struct ParseError {
    std::size_t line = 0;
    std::size_t column = 0;
    std::string message;
};

bool parse(std::istream& input, AssemblyUnit& unit, ParseError& error);
bool parseFile(const std::string& path, AssemblyUnit& unit, ParseError& error);
const char* sectionName(Section section);

} // namespace citu::assembler

#endif

#include "coff_writer.hpp"

#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <sstream>

namespace citu::assembler {
namespace {

constexpr std::uint16_t IMAGE_FILE_MACHINE_AMD64 = 0x8664;
constexpr std::uint16_t IMAGE_REL_AMD64_REL32 = 0x0004;
constexpr std::uint32_t IMAGE_SCN_CNT_CODE = 0x00000020;
constexpr std::uint32_t IMAGE_SCN_CNT_INITIALIZED_DATA = 0x00000040;
constexpr std::uint32_t IMAGE_SCN_CNT_UNINITIALIZED_DATA = 0x00000080;
constexpr std::uint32_t IMAGE_SCN_MEM_EXECUTE = 0x20000000;
constexpr std::uint32_t IMAGE_SCN_MEM_READ = 0x40000000;
constexpr std::uint32_t IMAGE_SCN_MEM_WRITE = 0x80000000;

struct Register {
    int number = -1;
    int width = 0;
    bool xmm = false;
    bool highByte = false;
    bool requiresRex = false;
};

struct Definition {
    Section section = Section::None;
    std::uint32_t offset = 0;
    std::size_t line = 0;
};

struct Relocation {
    std::uint32_t offset = 0;
    std::string symbol;
    std::uint16_t type = IMAGE_REL_AMD64_REL32;
};

struct SectionData {
    Section id = Section::None;
    std::string name;
    std::vector<std::uint8_t> bytes;
    std::uint32_t bssSize = 0;
    std::vector<Relocation> relocations;
    std::uint32_t rawPointer = 0;
    std::uint32_t relocationPointer = 0;
    std::uint32_t characteristics = 0;

    std::uint32_t size() const {
        return id == Section::Bss ? bssSize : static_cast<std::uint32_t>(bytes.size());
    }
};

struct CoffSymbol {
    std::string name;
    std::uint32_t value = 0;
    std::int16_t sectionNumber = 0;
    std::uint8_t storageClass = 0;
};

std::size_t sectionIndex(Section section) {
    switch (section) {
        case Section::Data: return 0;
        case Section::Bss: return 1;
        case Section::ReadOnlyData: return 2;
        case Section::Text: return 3;
        case Section::None: break;
    }
    return std::numeric_limits<std::size_t>::max();
}

bool fail(ParseError& error, std::size_t line, const std::string& message) {
    error.line = line;
    error.column = 1;
    error.message = message;
    return false;
}

void append8(std::vector<std::uint8_t>& bytes, std::uint8_t value) {
    bytes.push_back(value);
}

void append16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xff));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xff));
}

void append32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xff));
    }
}

void append64(std::vector<std::uint8_t>& bytes, std::uint64_t value) {
    for (unsigned shift = 0; shift < 64; shift += 8) {
        bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xff));
    }
}

void write16(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint16_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value & 0xff);
    bytes[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xff);
}

void write32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        bytes[offset + shift / 8] = static_cast<std::uint8_t>((value >> shift) & 0xff);
    }
}

bool signedFits(long long value, unsigned bits) {
    const long long minimum = -(1LL << (bits - 1));
    const long long maximum = (1LL << (bits - 1)) - 1;
    return value >= minimum && value <= maximum;
}

bool regWidthNeedsRex(const std::string& name) {
    return name == "spl" || name == "bpl" || name == "sil" || name == "dil";
}

bool decodeRegister(const std::string& name, Register& reg) {
    if (name.size() >= 4 && name.rfind("xmm", 0) == 0) {
        char* end = nullptr;
        const long number = std::strtol(name.c_str() + 3, &end, 10);
        if (end != name.c_str() + name.size() || number < 0 || number > 15) {
            return false;
        }
        reg = Register{ static_cast<int>(number), 16, true, false, false };
        return true;
    }

    static const std::map<std::string, std::pair<int, int>> fixed = {
        { "rax", {0, 8} }, { "eax", {0, 4} }, { "ax", {0, 2} }, { "al", {0, 1} }, { "ah", {0, 1} },
        { "rcx", {1, 8} }, { "ecx", {1, 4} }, { "cx", {1, 2} }, { "cl", {1, 1} }, { "ch", {1, 1} },
        { "rdx", {2, 8} }, { "edx", {2, 4} }, { "dx", {2, 2} }, { "dl", {2, 1} }, { "dh", {2, 1} },
        { "rbx", {3, 8} }, { "ebx", {3, 4} }, { "bx", {3, 2} }, { "bl", {3, 1} }, { "bh", {3, 1} },
        { "rsp", {4, 8} }, { "esp", {4, 4} }, { "sp", {4, 2} }, { "spl", {4, 1} },
        { "rbp", {5, 8} }, { "ebp", {5, 4} }, { "bp", {5, 2} }, { "bpl", {5, 1} },
        { "rsi", {6, 8} }, { "esi", {6, 4} }, { "si", {6, 2} }, { "sil", {6, 1} },
        { "rdi", {7, 8} }, { "edi", {7, 4} }, { "di", {7, 2} }, { "dil", {7, 1} }
    };
    const auto fixedIt = fixed.find(name);
    if (fixedIt != fixed.end()) {
        const bool highByte = name == "ah" || name == "bh" || name == "ch" || name == "dh";
        const bool requiresRex = !highByte && regWidthNeedsRex(name);
        reg = Register{ fixedIt->second.first, fixedIt->second.second, false, highByte, requiresRex };
        return true;
    }

    if (name.size() >= 2 && name[0] == 'r') {
        std::size_t digitsEnd = 1;
        while (digitsEnd < name.size() && name[digitsEnd] >= '0' && name[digitsEnd] <= '9') {
            ++digitsEnd;
        }
        if (digitsEnd == 1) {
            return false;
        }
        char* end = nullptr;
        const long number = std::strtol(name.substr(1, digitsEnd - 1).c_str(), &end, 10);
        if (number < 8 || number > 15) {
            return false;
        }
        const std::string suffix = name.substr(digitsEnd);
        const int width = suffix.empty() ? 8 :
            suffix == "d" ? 4 : suffix == "w" ? 2 : suffix == "b" ? 1 : 0;
        if (width == 0) {
            return false;
        }
        reg = Register{ static_cast<int>(number), width, false, false, width == 1 };
        return true;
    }
    return false;
}

int operandWidth(const Operand& operand) {
    if (operand.kind == OperandKind::Register) {
        Register reg;
        return decodeRegister(operand.text, reg) ? reg.width : 0;
    }
    return operand.width;
}

bool isMemory(const Operand& operand) {
    return operand.kind == OperandKind::Memory;
}

int memoryBaseNumber(const Operand& operand) {
    if (operand.base.empty()) {
        return -1;
    }
    Register base;
    if (!decodeRegister(operand.base, base) || base.xmm || base.width != 8) {
        return -1;
    }
    return base.number;
}

void emitRex(std::vector<std::uint8_t>& bytes, bool width64, int regField,
    const Operand& rm, bool force = false) {
    int rmNumber = -1;
    bool byteRequiresRex = false;
    if (rm.kind == OperandKind::Register) {
        Register reg;
        if (decodeRegister(rm.text, reg)) {
            rmNumber = reg.number;
            byteRequiresRex = reg.requiresRex;
        }
    }
    else if (rm.kind == OperandKind::Memory) {
        rmNumber = memoryBaseNumber(rm);
    }

    const std::uint8_t rex = static_cast<std::uint8_t>(
        0x40 |
        (width64 ? 0x08 : 0) |
        (regField >= 8 ? 0x04 : 0) |
        (rmNumber >= 8 ? 0x01 : 0));
    if (force || rex != 0x40 || byteRequiresRex) {
        bytes.push_back(rex);
    }
}

bool appendRel32(std::vector<std::uint8_t>& bytes, std::vector<Relocation>& relocations,
    const std::string& symbol, std::size_t line, ParseError& error) {
    if (bytes.size() > std::numeric_limits<std::uint32_t>::max() - 4) {
        return fail(error, line, "section exceeds the COFF 32-bit address limit");
    }
    const auto offset = static_cast<std::uint32_t>(bytes.size());
    append32(bytes, 0);
    relocations.push_back({ offset, symbol, IMAGE_REL_AMD64_REL32 });
    return true;
}

bool appendMemory(std::vector<std::uint8_t>& bytes, std::vector<Relocation>& relocations,
    const Operand& operand, int regField, std::size_t line, ParseError& error) {
    if (operand.kind == OperandKind::Register) {
        Register reg;
        if (!decodeRegister(operand.text, reg)) {
            return fail(error, line, "expected a supported register in instruction encoding");
        }
        append8(bytes, static_cast<std::uint8_t>(0xc0 | ((regField & 7) << 3) | (reg.number & 7)));
        return true;
    }
    if (!isMemory(operand)) {
        return fail(error, line, "expected a register or memory operand");
    }

    if (!operand.symbol.empty()) {
        append8(bytes, static_cast<std::uint8_t>(((regField & 7) << 3) | 5));
        return appendRel32(bytes, relocations, operand.symbol, line, error);
    }

    const int base = memoryBaseNumber(operand);
    if (base < 0) {
        return fail(error, line, "unsupported memory base register");
    }
    const int lowBase = base & 7;
    const long long displacement = operand.displacement;
    int mode = 0;
    if (displacement == 0 && lowBase != 5) {
        mode = 0;
    }
    else if (signedFits(displacement, 8)) {
        mode = 1;
    }
    else if (signedFits(displacement, 32)) {
        mode = 2;
    }
    else {
        return fail(error, line, "memory displacement is outside the supported signed 32-bit range");
    }

    const bool needsSib = lowBase == 4;
    const int rm = needsSib ? 4 : lowBase;
    append8(bytes, static_cast<std::uint8_t>((mode << 6) | ((regField & 7) << 3) | rm));
    if (needsSib) {
        append8(bytes, static_cast<std::uint8_t>((0 << 6) | (4 << 3) | lowBase));
    }
    if (mode == 1) {
        append8(bytes, static_cast<std::uint8_t>(displacement & 0xff));
    }
    else if (mode == 2) {
        append32(bytes, static_cast<std::uint32_t>(displacement));
    }
    else if (lowBase == 5) {
        append8(bytes, 0);
    }
    return true;
}

bool emitRexForPair(std::vector<std::uint8_t>& bytes, bool width64,
    int regField, const Operand& rm, bool force = false) {
    if (rm.kind == OperandKind::Register) {
        Register reg;
        if (!decodeRegister(rm.text, reg)) {
            return false;
        }
        force = force || reg.requiresRex;
    }
    emitRex(bytes, width64, regField, rm, force);
    return true;
}

bool sameWidth(const Operand& left, const Operand& right, int& width) {
    const int leftWidth = operandWidth(left);
    const int rightWidth = operandWidth(right);
    if (leftWidth != 0 && rightWidth != 0 && leftWidth != rightWidth) {
        return false;
    }
    width = leftWidth != 0 ? leftWidth : rightWidth;
    return width == 1 || width == 2 || width == 4 || width == 8;
}

bool expectOperands(const Statement& statement, std::size_t count, ParseError& error) {
    if (statement.operands.size() != count) {
        return fail(error, statement.line, statement.mnemonic + " expects " +
            std::to_string(count) + " operand(s), got " +
            std::to_string(statement.operands.size()));
    }
    return true;
}

bool immediateFor32BitMove(const Operand& operand, std::uint32_t& result) {
    if (operand.kind != OperandKind::Immediate ||
        operand.immediate < std::numeric_limits<std::int32_t>::min() ||
        operand.immediate > static_cast<long long>(std::numeric_limits<std::uint32_t>::max())) {
        return false;
    }
    result = static_cast<std::uint32_t>(operand.immediate);
    return true;
}

bool encodeMove(SectionData& section, const Statement& statement, ParseError& error) {
    if (!expectOperands(statement, 2, error)) return false;
    const Operand& destination = statement.operands[0];
    const Operand& source = statement.operands[1];

    if (destination.kind == OperandKind::Register) {
        Register dst;
        if (!decodeRegister(destination.text, dst) || dst.xmm) {
            return fail(error, statement.line, "mov destination must be a supported general-purpose register");
        }
        if (source.kind == OperandKind::Immediate) {
            if (dst.width == 8) {
                emitRex(section.bytes, true, 0, destination);
                append8(section.bytes, static_cast<std::uint8_t>(0xb8 + (dst.number & 7)));
                append64(section.bytes, static_cast<std::uint64_t>(source.immediate));
            }
            else if (dst.width == 4) {
                std::uint32_t value = 0;
                if (!immediateFor32BitMove(source, value)) {
                    return fail(error, statement.line, "32-bit mov immediate is out of range");
                }
                if (dst.number >= 8) emitRex(section.bytes, false, 0, destination);
                append8(section.bytes, static_cast<std::uint8_t>(0xb8 + (dst.number & 7)));
                append32(section.bytes, value);
            }
            else {
                return fail(error, statement.line, "immediate mov is supported only for 32-bit or 64-bit registers");
            }
            return true;
        }
        if (source.kind == OperandKind::Register) {
            Register src;
            if (!decodeRegister(source.text, src) || src.xmm || src.width != dst.width) {
                return fail(error, statement.line, "mov register operands must have the same supported width");
            }
            if ((dst.highByte || src.highByte) &&
                (dst.number >= 8 || src.number >= 8 || dst.requiresRex || src.requiresRex)) {
                return fail(error, statement.line, "high-byte registers cannot be encoded with a REX prefix");
            }
            if (dst.width == 2) append8(section.bytes, 0x66);
            emitRex(section.bytes, dst.width == 8, src.number, destination,
                src.requiresRex || dst.requiresRex);
            append8(section.bytes, dst.width == 1 ? 0x88 : 0x89);
            return appendMemory(section.bytes, section.relocations, destination,
                src.number, statement.line, error);
        }
        if (source.kind == OperandKind::Memory) {
            const int sourceWidth = source.width == 0 ? dst.width : source.width;
            if (sourceWidth != dst.width) {
                return fail(error, statement.line, "mov register and memory widths do not match");
            }
            if (dst.width == 2) append8(section.bytes, 0x66);
            emitRexForPair(section.bytes, dst.width == 8, dst.number, source,
                dst.requiresRex);
            append8(section.bytes, dst.width == 1 ? 0x8a : 0x8b);
            return appendMemory(section.bytes, section.relocations, source,
                dst.number, statement.line, error);
        }
        return fail(error, statement.line, "unsupported mov source operand");
    }

    if (destination.kind == OperandKind::Memory && source.kind == OperandKind::Register) {
        Register src;
        if (!decodeRegister(source.text, src) || src.xmm) {
            return fail(error, statement.line, "mov memory source must be a general-purpose register");
        }
        const int width = destination.width == 0 ? src.width : destination.width;
        if (width != src.width) {
            return fail(error, statement.line, "mov memory and register widths do not match");
        }
        if (src.highByte && memoryBaseNumber(destination) >= 8) {
            return fail(error, statement.line, "high-byte registers cannot be encoded with a REX prefix");
        }
        if (width == 2) append8(section.bytes, 0x66);
        emitRexForPair(section.bytes, width == 8, src.number, destination,
            src.requiresRex);
        append8(section.bytes, width == 1 ? 0x88 : 0x89);
        return appendMemory(section.bytes, section.relocations, destination,
            src.number, statement.line, error);
    }

    if (destination.kind == OperandKind::Memory && source.kind == OperandKind::Immediate) {
        const int width = destination.width;
        if (width != 1 && width != 2 && width != 4 && width != 8) {
            return fail(error, statement.line,
                "memory immediate mov requires an explicit byte, word, dword, or qword size");
        }
        if ((width == 1 && !signedFits(source.immediate, 8)) ||
            (width == 2 && !signedFits(source.immediate, 16)) ||
            ((width == 4 || width == 8) && !signedFits(source.immediate, 32))) {
            return fail(error, statement.line, "memory mov immediate is out of range");
        }
        if (width == 2) append8(section.bytes, 0x66);
        emitRexForPair(section.bytes, width == 8, 0, destination);
        append8(section.bytes, width == 1 ? 0xc6 : 0xc7);
        if (!appendMemory(section.bytes, section.relocations, destination, 0,
            statement.line, error)) return false;
        if (width == 1) append8(section.bytes, static_cast<std::uint8_t>(source.immediate));
        else if (width == 2) append16(section.bytes, static_cast<std::uint16_t>(source.immediate));
        else append32(section.bytes, static_cast<std::uint32_t>(source.immediate));
        return true;
    }

    return fail(error, statement.line, "unsupported mov operand combination");
}

bool encodeMovss(SectionData& section, const Statement& statement, ParseError& error) {
    if (!expectOperands(statement, 2, error)) return false;
    const Operand& destination = statement.operands[0];
    const Operand& source = statement.operands[1];
    Register dst;
    Register src;

    if (destination.kind == OperandKind::Register && decodeRegister(destination.text, dst) && dst.xmm) {
        if (source.kind == OperandKind::Register) {
            if (!decodeRegister(source.text, src) || !src.xmm) {
                return fail(error, statement.line, "movss register operands must be XMM registers");
            }
        }
        else if (source.kind == OperandKind::Memory) {
            if (source.width != 0 && source.width != 4) {
                return fail(error, statement.line, "movss memory operand must be 32 bits");
            }
        }
        else {
            return fail(error, statement.line, "unsupported movss source operand");
        }
        section.bytes.push_back(0xf3);
        const int field = dst.number;
        emitRexForPair(section.bytes, false, field, source, field >= 8);
        section.bytes.push_back(0x0f);
        section.bytes.push_back(0x10);
        return appendMemory(section.bytes, section.relocations, source, field, statement.line, error);
    }

    if (destination.kind == OperandKind::Memory &&
        source.kind == OperandKind::Register &&
        decodeRegister(source.text, src) && src.xmm) {
        if (destination.width != 0 && destination.width != 4) {
            return fail(error, statement.line, "movss memory operand must be 32 bits");
        }
        section.bytes.push_back(0xf3);
        emitRexForPair(section.bytes, false, src.number, destination, src.number >= 8);
        section.bytes.push_back(0x0f);
        section.bytes.push_back(0x11);
        return appendMemory(section.bytes, section.relocations, destination, src.number,
            statement.line, error);
    }
    return fail(error, statement.line, "unsupported movss operand combination");
}

bool encodeSseBinary(SectionData& section, const Statement& statement,
    std::uint8_t mandatoryPrefix, std::uint8_t opcode, ParseError& error) {
    if (!expectOperands(statement, 2, error)) return false;
    const Operand& destination = statement.operands[0];
    const Operand& source = statement.operands[1];
    Register dst;
    if (destination.kind != OperandKind::Register ||
        !decodeRegister(destination.text, dst) || !dst.xmm) {
        return fail(error, statement.line,
            statement.mnemonic + " destination must be an XMM register");
    }

    if (source.kind == OperandKind::Register) {
        Register src;
        if (!decodeRegister(source.text, src) || !src.xmm) {
            return fail(error, statement.line,
                statement.mnemonic + " source register must be an XMM register");
        }
    }
    else if (source.kind == OperandKind::Memory) {
        if (source.width != 0 && source.width != 4) {
            return fail(error, statement.line,
                statement.mnemonic + " source memory operand must be 32 bits");
        }
    }
    else {
        return fail(error, statement.line,
            statement.mnemonic + " source must be an XMM register or memory operand");
    }

    if (mandatoryPrefix != 0) append8(section.bytes, mandatoryPrefix);
    emitRexForPair(section.bytes, false, dst.number, source, dst.number >= 8);
    append8(section.bytes, 0x0f);
    append8(section.bytes, opcode);
    return appendMemory(section.bytes, section.relocations, source, dst.number,
        statement.line, error);
}

bool encodePxor(SectionData& section, const Statement& statement, ParseError& error) {
    if (!expectOperands(statement, 2, error)) return false;
    const Operand& destination = statement.operands[0];
    const Operand& source = statement.operands[1];
    Register dst;
    Register src;
    if (destination.kind != OperandKind::Register ||
        !decodeRegister(destination.text, dst) || !dst.xmm ||
        source.kind != OperandKind::Register ||
        !decodeRegister(source.text, src) || !src.xmm) {
        return fail(error, statement.line, "pxor currently requires two XMM registers");
    }
    append8(section.bytes, 0x66);
    emitRexForPair(section.bytes, false, dst.number, source,
        dst.number >= 8 || src.number >= 8);
    append8(section.bytes, 0x0f);
    append8(section.bytes, 0xef);
    return appendMemory(section.bytes, section.relocations, source, dst.number,
        statement.line, error);
}

bool encodeCvtsi2ss(SectionData& section, const Statement& statement, ParseError& error) {
    if (!expectOperands(statement, 2, error)) return false;
    const Operand& destination = statement.operands[0];
    const Operand& source = statement.operands[1];
    Register dst;
    if (destination.kind != OperandKind::Register ||
        !decodeRegister(destination.text, dst) || !dst.xmm) {
        return fail(error, statement.line, "cvtsi2ss destination must be an XMM register");
    }
    if (source.kind == OperandKind::Register) {
        Register src;
        if (!decodeRegister(source.text, src) || src.xmm ||
            (src.width != 4 && src.width != 8)) {
            return fail(error, statement.line,
                "cvtsi2ss source must be a 32-bit or 64-bit integer register");
        }
    }
    else if (source.kind == OperandKind::Memory) {
        if (source.width != 0 && source.width != 4 && source.width != 8) {
            return fail(error, statement.line,
                "cvtsi2ss memory source must be 32 bits or 64 bits");
        }
    }
    else {
        return fail(error, statement.line, "unsupported cvtsi2ss source operand");
    }

    append8(section.bytes, 0xf3);
    emitRexForPair(section.bytes,
        source.kind == OperandKind::Register && operandWidth(source) == 8,
        dst.number, source, dst.number >= 8);
    append8(section.bytes, 0x0f);
    append8(section.bytes, 0x2a);
    return appendMemory(section.bytes, section.relocations, source, dst.number,
        statement.line, error);
}

bool encodeCvtss2sd(SectionData& section, const Statement& statement, ParseError& error) {
    if (!expectOperands(statement, 2, error)) return false;
    const Operand& destination = statement.operands[0];
    const Operand& source = statement.operands[1];
    Register dst;
    if (destination.kind != OperandKind::Register ||
        !decodeRegister(destination.text, dst) || !dst.xmm) {
        return fail(error, statement.line, "cvtss2sd destination must be an XMM register");
    }
    if (source.kind == OperandKind::Register) {
        Register src;
        if (!decodeRegister(source.text, src) || !src.xmm) {
            return fail(error, statement.line, "cvtss2sd source register must be an XMM register");
        }
    }
    else if (source.kind == OperandKind::Memory) {
        if (source.width != 0 && source.width != 4) {
            return fail(error, statement.line, "cvtss2sd source memory operand must be 32 bits");
        }
    }
    else {
        return fail(error, statement.line, "unsupported cvtss2sd source operand");
    }
    append8(section.bytes, 0xf3);
    emitRexForPair(section.bytes, false, dst.number, source, dst.number >= 8);
    append8(section.bytes, 0x0f);
    append8(section.bytes, 0x5a);
    return appendMemory(section.bytes, section.relocations, source, dst.number,
        statement.line, error);
}

bool encodeMovq(SectionData& section, const Statement& statement, ParseError& error) {
    if (!expectOperands(statement, 2, error)) return false;
    const Operand& destination = statement.operands[0];
    const Operand& source = statement.operands[1];
    Register dst;
    Register src;
    if (destination.kind == OperandKind::Register &&
        decodeRegister(destination.text, dst) && !dst.xmm && dst.width == 8 &&
        source.kind == OperandKind::Register &&
        decodeRegister(source.text, src) && src.xmm) {
        append8(section.bytes, 0x66);
        emitRexForPair(section.bytes, true, src.number, destination,
            src.number >= 8);
        append8(section.bytes, 0x0f);
        append8(section.bytes, 0x7e);
        return appendMemory(section.bytes, section.relocations, destination,
            src.number, statement.line, error);
    }
    if (destination.kind == OperandKind::Register &&
        decodeRegister(destination.text, dst) && dst.xmm &&
        source.kind == OperandKind::Register &&
        decodeRegister(source.text, src) && !src.xmm && src.width == 8) {
        append8(section.bytes, 0x66);
        emitRexForPair(section.bytes, true, dst.number, source,
            dst.number >= 8);
        append8(section.bytes, 0x0f);
        append8(section.bytes, 0x6e);
        return appendMemory(section.bytes, section.relocations, source,
            dst.number, statement.line, error);
    }
    return fail(error, statement.line,
        "movq requires an XMM register and a 64-bit register operand");
}

bool encodeLea(SectionData& section, const Statement& statement, ParseError& error) {
    if (!expectOperands(statement, 2, error)) return false;
    const Operand& destination = statement.operands[0];
    const Operand& source = statement.operands[1];
    Register dst;
    if (destination.kind != OperandKind::Register ||
        !decodeRegister(destination.text, dst) || dst.xmm || dst.width != 8 ||
        (source.kind != OperandKind::Memory && source.kind != OperandKind::Symbol)) {
        return fail(error, statement.line, "lea requires a 64-bit register and a memory or symbol operand");
    }
    Operand address = source;
    if (address.kind == OperandKind::Symbol) {
        address.kind = OperandKind::Memory;
        address.symbol = source.symbol.empty() ? source.text : source.symbol;
    }
    emitRexForPair(section.bytes, true, dst.number, address);
    append8(section.bytes, 0x8d);
    return appendMemory(section.bytes, section.relocations, address, dst.number,
        statement.line, error);
}

bool encodeBinary(SectionData& section, const Statement& statement, ParseError& error) {
    if (!expectOperands(statement, 2, error)) return false;
    const Operand& destination = statement.operands[0];
    const Operand& source = statement.operands[1];
    const std::string& mnemonic = statement.mnemonic;

    int width = 0;
    if (destination.kind == OperandKind::Immediate ||
        (destination.kind != OperandKind::Register && destination.kind != OperandKind::Memory)) {
        return fail(error, statement.line, mnemonic + " has an invalid destination operand");
    }

    if (source.kind == OperandKind::Immediate) {
        width = operandWidth(destination);
        if (width == 0) {
            return fail(error, statement.line, mnemonic + " immediate operation needs a known destination width");
        }
        if ((mnemonic == "add" || mnemonic == "sub" || mnemonic == "cmp" ||
             mnemonic == "xor" || mnemonic == "and" || mnemonic == "or") &&
            (width == 1 || width == 2 || width == 4 || width == 8)) {
            int extension = mnemonic == "add" ? 0 : mnemonic == "sub" ? 5 :
                mnemonic == "cmp" ? 7 : mnemonic == "and" ? 4 :
                mnemonic == "or" ? 1 : 6;
            const bool useByte = signedFits(source.immediate, 8);
            const bool immediateOutOfRange =
                (width == 1 && (source.immediate < -128 || source.immediate > 255)) ||
                (width == 2 && (source.immediate < -32768 || source.immediate > 65535)) ||
                (width == 4 &&
                    (source.immediate < std::numeric_limits<std::int32_t>::min() ||
                     source.immediate > static_cast<long long>(std::numeric_limits<std::uint32_t>::max()))) ||
                (width == 8 && !signedFits(source.immediate, 32));
            if (immediateOutOfRange) {
                return fail(error, statement.line, "arithmetic immediate is outside the supported range");
            }
            if (width == 2) append8(section.bytes, 0x66);
            emitRexForPair(section.bytes, width == 8, extension, destination);
            append8(section.bytes, width == 1 ? 0x80 : useByte ? 0x83 : 0x81);
            if (!appendMemory(section.bytes, section.relocations, destination, extension,
                statement.line, error)) return false;
            if (width == 1 || useByte) append8(section.bytes, static_cast<std::uint8_t>(source.immediate));
            else if (width == 2) append16(section.bytes, static_cast<std::uint16_t>(source.immediate));
            else append32(section.bytes, static_cast<std::uint32_t>(source.immediate));
            return true;
        }
        return fail(error, statement.line, "unsupported immediate form for " + mnemonic);
    }

    if (!sameWidth(destination, source, width)) {
        return fail(error, statement.line, mnemonic + " operands must have matching widths");
    }
    if (destination.kind == OperandKind::Memory && source.kind != OperandKind::Register) {
        return fail(error, statement.line, mnemonic + " memory destination requires a register source");
    }
    if (source.kind != OperandKind::Register && source.kind != OperandKind::Memory) {
        return fail(error, statement.line, "unsupported " + mnemonic + " source operand");
    }
    if (destination.kind == OperandKind::Memory && source.kind == OperandKind::Memory) {
        return fail(error, statement.line, mnemonic + " does not support memory-to-memory operands");
    }

    Register dstReg;
    Register srcReg;
    const bool destinationIsRegister =
        destination.kind == OperandKind::Register && decodeRegister(destination.text, dstReg);
    const bool sourceIsRegister =
        source.kind == OperandKind::Register && decodeRegister(source.text, srcReg);
    if ((destination.kind == OperandKind::Register && !destinationIsRegister) ||
        (source.kind == OperandKind::Register && !sourceIsRegister) ||
        (destinationIsRegister && dstReg.xmm) || (sourceIsRegister && srcReg.xmm)) {
        return fail(error, statement.line, mnemonic + " requires general-purpose registers");
    }
    const bool needsRex = (destinationIsRegister && (dstReg.requiresRex || dstReg.number >= 8)) ||
        (sourceIsRegister && (srcReg.requiresRex || srcReg.number >= 8)) ||
        (destination.kind == OperandKind::Memory && memoryBaseNumber(destination) >= 8) ||
        (source.kind == OperandKind::Memory && memoryBaseNumber(source) >= 8);
    if (((destinationIsRegister && dstReg.highByte) ||
         (sourceIsRegister && srcReg.highByte)) && needsRex) {
        return fail(error, statement.line, "high-byte registers cannot be encoded with a REX prefix");
    }

    std::uint8_t opcode = 0;
    bool destinationInRegField = destinationIsRegister;
    if (mnemonic == "add") opcode = width == 1
        ? (destinationIsRegister ? 0x02 : 0x00)
        : (destinationIsRegister ? 0x03 : 0x01);
    else if (mnemonic == "sub") opcode = width == 1
        ? (destinationIsRegister ? 0x2a : 0x28)
        : (destinationIsRegister ? 0x2b : 0x29);
    else if (mnemonic == "cmp") opcode = width == 1
        ? (destinationIsRegister ? 0x3a : 0x38)
        : (destinationIsRegister ? 0x3b : 0x39);
    else if (mnemonic == "xor") opcode = width == 1
        ? (destinationIsRegister ? 0x32 : 0x30)
        : (destinationIsRegister ? 0x33 : 0x31);
    else if (mnemonic == "and") opcode = width == 1
        ? (destinationIsRegister ? 0x22 : 0x20)
        : (destinationIsRegister ? 0x23 : 0x21);
    else if (mnemonic == "or") opcode = width == 1
        ? (destinationIsRegister ? 0x0a : 0x08)
        : (destinationIsRegister ? 0x0b : 0x09);
    else return fail(error, statement.line, "unsupported binary instruction '" + mnemonic + "'");

    const Operand& rm = destinationInRegField ? source : destination;
    const int regField = destinationInRegField ? dstReg.number : srcReg.number;
    if (width == 2) append8(section.bytes, 0x66);
    emitRexForPair(section.bytes, width == 8, regField, rm,
        (destinationIsRegister && dstReg.requiresRex) ||
        (sourceIsRegister && srcReg.requiresRex));
    append8(section.bytes, opcode);
    return appendMemory(section.bytes, section.relocations, rm, regField,
        statement.line, error);
}

bool encodeImul(SectionData& section, const Statement& statement, ParseError& error) {
    const auto& operands = statement.operands;
    if (operands.size() != 2 && operands.size() != 3) {
        return fail(error, statement.line, "imul expects two or three operands");
    }
    const Operand& destination = operands[0];
    Register dst;
    if (destination.kind != OperandKind::Register ||
        !decodeRegister(destination.text, dst) || dst.xmm) {
        return fail(error, statement.line, "imul destination must be a general-purpose register");
    }

    if (dst.width == 1) {
        return fail(error, statement.line, "imul does not support 8-bit operands");
    }

    if (operands.size() == 2) {
        const Operand& source = operands[1];
        int width = 0;
        if (!sameWidth(destination, source, width) || width != dst.width ||
            (source.kind != OperandKind::Register && source.kind != OperandKind::Memory)) {
            return fail(error, statement.line, "two-operand imul requires matching register/memory widths");
        }
        if (width == 2) append8(section.bytes, 0x66);
        emitRexForPair(section.bytes, width == 8, dst.number, source, dst.requiresRex);
        append8(section.bytes, 0x0f);
        append8(section.bytes, 0xaf);
        return appendMemory(section.bytes, section.relocations, source, dst.number,
            statement.line, error);
    }

    const Operand& source = operands[1];
    const Operand& immediate = operands[2];
    int width = 0;
    if ((source.kind != OperandKind::Register && source.kind != OperandKind::Memory) ||
        !sameWidth(destination, source, width) || width != dst.width ||
        immediate.kind != OperandKind::Immediate) {
        return fail(error, statement.line, "three-operand imul requires register, register/memory, immediate");
    }
    const bool useByte = signedFits(immediate.immediate, 8);
    const bool immediateOutOfRange =
        (width == 2 && (immediate.immediate < -32768 || immediate.immediate > 65535)) ||
        (width == 4 &&
            (immediate.immediate < std::numeric_limits<std::int32_t>::min() ||
             immediate.immediate > static_cast<long long>(std::numeric_limits<std::uint32_t>::max()))) ||
        (width == 8 && !signedFits(immediate.immediate, 32));
    if (!useByte && immediateOutOfRange) {
        return fail(error, statement.line, "imul immediate is outside the supported operand range");
    }
    Register src;
    if (source.kind == OperandKind::Register &&
        (!decodeRegister(source.text, src) || src.xmm || src.width != width)) {
        return fail(error, statement.line, "imul source register width does not match destination");
    }
    if (width == 2) append8(section.bytes, 0x66);
    emitRexForPair(section.bytes, width == 8, dst.number, source, dst.requiresRex);
    append8(section.bytes, useByte ? 0x6b : 0x69);
    if (!appendMemory(section.bytes, section.relocations, source, dst.number,
        statement.line, error)) return false;
    if (useByte) append8(section.bytes, static_cast<std::uint8_t>(immediate.immediate));
    else if (width == 2) append16(section.bytes, static_cast<std::uint16_t>(immediate.immediate));
    else append32(section.bytes, static_cast<std::uint32_t>(immediate.immediate));
    return true;
}

bool encodeUnaryGroup(SectionData& section, const Statement& statement, int extension,
    std::uint8_t opcode, ParseError& error) {
    if (!expectOperands(statement, 1, error)) return false;
    const Operand& operand = statement.operands[0];
    const int width = operandWidth(operand);
    if ((operand.kind != OperandKind::Register && operand.kind != OperandKind::Memory) ||
        (width != 1 && width != 2 && width != 4 && width != 8)) {
        return fail(error, statement.line, statement.mnemonic +
            " requires a supported register or sized memory operand");
    }
    if (operand.kind == OperandKind::Register) {
        Register reg;
        if (!decodeRegister(operand.text, reg) || reg.xmm || reg.width != width) {
            return fail(error, statement.line, "unsupported register for " + statement.mnemonic);
        }
    }
    if (width == 2) append8(section.bytes, 0x66);
    emitRexForPair(section.bytes, width == 8, extension, operand);
    if (statement.mnemonic == "inc") {
        append8(section.bytes, width == 1 ? 0xfe : 0xff);
    }
    else {
        append8(section.bytes, width == 1 ? 0xf6 : opcode);
    }
    return appendMemory(section.bytes, section.relocations, operand, extension,
        statement.line, error);
}

int conditionCode(const std::string& suffix) {
    static const std::map<std::string, int> conditions = {
        { "o", 0 }, { "no", 1 }, { "b", 2 }, { "c", 2 }, { "nae", 2 },
        { "ae", 3 }, { "nb", 3 }, { "nc", 3 }, { "e", 4 }, { "z", 4 },
        { "ne", 5 }, { "nz", 5 }, { "be", 6 }, { "na", 6 }, { "a", 7 },
        { "nbe", 7 }, { "s", 8 }, { "ns", 9 }, { "p", 10 }, { "pe", 10 },
        { "np", 11 }, { "po", 11 }, { "l", 12 }, { "nge", 12 }, { "ge", 13 },
        { "nl", 13 }, { "le", 14 }, { "ng", 14 }, { "g", 15 }, { "nle", 15 }
    };
    const auto found = conditions.find(suffix);
    return found == conditions.end() ? -1 : found->second;
}

bool emitBranchRelocation(SectionData& section, const Operand& target,
    std::size_t line, ParseError& error) {
    if (target.kind != OperandKind::Symbol || target.symbol.empty()) {
        return fail(error, line, "direct branch/call target must be a symbol");
    }
    return appendRel32(section.bytes, section.relocations, target.symbol, line, error);
}

bool encodeInstruction(SectionData& section, const Statement& statement, ParseError& error) {
    const std::string& mnemonic = statement.mnemonic;
    if (mnemonic == "mov") return encodeMove(section, statement, error);
    if (mnemonic == "movss") return encodeMovss(section, statement, error);
    if (mnemonic == "movq") return encodeMovq(section, statement, error);
    if (mnemonic == "lea") return encodeLea(section, statement, error);
    if (mnemonic == "add" || mnemonic == "sub" ||
        mnemonic == "cmp" || mnemonic == "xor" ||
        mnemonic == "and" || mnemonic == "or") {
        return encodeBinary(section, statement, error);
    }
    if (mnemonic == "imul") return encodeImul(section, statement, error);
    if (mnemonic == "addss") return encodeSseBinary(section, statement, 0xf3, 0x58, error);
    if (mnemonic == "subss") return encodeSseBinary(section, statement, 0xf3, 0x5c, error);
    if (mnemonic == "mulss") return encodeSseBinary(section, statement, 0xf3, 0x59, error);
    if (mnemonic == "divss") return encodeSseBinary(section, statement, 0xf3, 0x5e, error);
    if (mnemonic == "comiss") return encodeSseBinary(section, statement, 0, 0x2f, error);
    if (mnemonic == "pxor") return encodePxor(section, statement, error);
    if (mnemonic == "cvtsi2ss") return encodeCvtsi2ss(section, statement, error);
    if (mnemonic == "cvtss2sd") return encodeCvtss2sd(section, statement, error);
    if (mnemonic == "neg") return encodeUnaryGroup(section, statement, 3, 0xf7, error);
    if (mnemonic == "idiv") return encodeUnaryGroup(section, statement, 7, 0xf7, error);
    if (mnemonic == "inc") return encodeUnaryGroup(section, statement, 0, 0xff, error);

    if (mnemonic == "movsxd") {
        if (!expectOperands(statement, 2, error)) return false;
        Register destination;
        Register source;
        if (statement.operands[0].kind != OperandKind::Register ||
            !decodeRegister(statement.operands[0].text, destination) ||
            destination.xmm || destination.width != 8 ||
            statement.operands[1].kind != OperandKind::Register ||
            !decodeRegister(statement.operands[1].text, source) ||
            source.xmm || source.width != 4) {
            return fail(error, statement.line, "movsxd requires a 64-bit destination and 32-bit source register");
        }
        emitRexForPair(section.bytes, true, destination.number, statement.operands[1]);
        append8(section.bytes, 0x63);
        return appendMemory(section.bytes, section.relocations, statement.operands[1],
            destination.number, statement.line, error);
    }

    if (mnemonic == "movzx") {
        if (!expectOperands(statement, 2, error)) return false;
        Register destination;
        if (statement.operands[0].kind != OperandKind::Register ||
            !decodeRegister(statement.operands[0].text, destination) ||
            destination.xmm || (destination.width != 4 && destination.width != 8)) {
            return fail(error, statement.line, "movzx destination must be a 32-bit or 64-bit register");
        }
        const Operand& sourceOperand = statement.operands[1];
        int sourceWidth = operandWidth(sourceOperand);
        if (sourceWidth == 0 && sourceOperand.kind == OperandKind::Memory) {
            sourceWidth = sourceOperand.width;
        }
        if (sourceWidth != 1 && sourceWidth != 2) {
            return fail(error, statement.line, "movzx source must be an 8-bit or 16-bit operand");
        }
        if (sourceOperand.kind == OperandKind::Register) {
            Register source;
            if (!decodeRegister(sourceOperand.text, source) || source.xmm ||
                source.width != sourceWidth || (source.highByte && destination.number >= 8)) {
                return fail(error, statement.line, "unsupported movzx source register");
            }
        }
        else if (sourceOperand.kind != OperandKind::Memory) {
            return fail(error, statement.line, "unsupported movzx source operand");
        }
        emitRexForPair(section.bytes, destination.width == 8, destination.number,
            sourceOperand, destination.requiresRex);
        append8(section.bytes, 0x0f);
        append8(section.bytes, sourceWidth == 1 ? 0xb6 : 0xb7);
        return appendMemory(section.bytes, section.relocations, sourceOperand,
            destination.number, statement.line, error);
    }

    if (mnemonic == "cdq") {
        if (!expectOperands(statement, 0, error)) return false;
        append8(section.bytes, 0x99);
        return true;
    }
    if (mnemonic == "cqo") {
        if (!expectOperands(statement, 0, error)) return false;
        append8(section.bytes, 0x48);
        append8(section.bytes, 0x99);
        return true;
    }

    if (mnemonic == "push" || mnemonic == "pop") {
        if (!expectOperands(statement, 1, error)) return false;
        Register reg;
        const Operand& operand = statement.operands[0];
        if (operand.kind != OperandKind::Register ||
            !decodeRegister(operand.text, reg) || reg.xmm ||
            (reg.width != 8 && reg.width != 2)) {
            return fail(error, statement.line, mnemonic + " requires a 64-bit or 16-bit register");
        }
        if (reg.width == 2) append8(section.bytes, 0x66);
        if (reg.number >= 8) append8(section.bytes, 0x41);
        append8(section.bytes, static_cast<std::uint8_t>(
            (mnemonic == "push" ? 0x50 : 0x58) + (reg.number & 7)));
        return true;
    }

    if (mnemonic == "ret") {
        if (!statement.operands.empty()) {
            return fail(error, statement.line, "ret with an immediate operand is not supported");
        }
        append8(section.bytes, 0xc3);
        return true;
    }

    if (mnemonic == "call" || mnemonic == "jmp") {
        if (!expectOperands(statement, 1, error)) return false;
        append8(section.bytes, mnemonic == "call" ? 0xe8 : 0xe9);
        return emitBranchRelocation(section, statement.operands[0], statement.line, error);
    }

    if (mnemonic.size() > 1 && mnemonic[0] == 'j') {
        if (!expectOperands(statement, 1, error)) return false;
        const int condition = conditionCode(mnemonic.substr(1));
        if (condition < 0) {
            return fail(error, statement.line, "unsupported conditional branch '" + mnemonic + "'");
        }
        append8(section.bytes, 0x0f);
        append8(section.bytes, static_cast<std::uint8_t>(0x80 + condition));
        return emitBranchRelocation(section, statement.operands[0], statement.line, error);
    }

    if (mnemonic.size() > 3 && mnemonic.rfind("set", 0) == 0) {
        if (!expectOperands(statement, 1, error)) return false;
        const int condition = conditionCode(mnemonic.substr(3));
        const Operand& destination = statement.operands[0];
        const int width = operandWidth(destination);
        if (condition < 0 || (width != 0 && width != 1) ||
            (destination.kind != OperandKind::Register && destination.kind != OperandKind::Memory)) {
            return fail(error, statement.line, "unsupported setcc condition or destination");
        }
        if (destination.kind == OperandKind::Register) {
            Register reg;
            if (!decodeRegister(destination.text, reg) || reg.xmm || reg.width != 1) {
                return fail(error, statement.line, "setcc requires a supported 8-bit destination");
            }
        }
        emitRexForPair(section.bytes, false, 0, destination);
        append8(section.bytes, 0x0f);
        append8(section.bytes, static_cast<std::uint8_t>(0x90 + condition));
        return appendMemory(section.bytes, section.relocations, destination, 0,
            statement.line, error);
    }

    return fail(error, statement.line, "unsupported instruction '" + mnemonic + "'");
}

bool parseDataString(const std::string& source, std::vector<std::uint8_t>& bytes,
    std::size_t line, ParseError& error) {
    if (source.size() < 2 ||
        !((source.front() == '"' && source.back() == '"') ||
          (source.front() == '\'' && source.back() == '\''))) {
        return fail(error, line, "malformed string data initializer");
    }
    const char quote = source.front();
    for (std::size_t i = 1; i + 1 < source.size(); ++i) {
        unsigned char value = static_cast<unsigned char>(source[i]);
        if (source[i] == '\\' && i + 2 < source.size()) {
            const char escaped = source[++i];
            switch (escaped) {
                case 'n': value = '\n'; break;
                case 'r': value = '\r'; break;
                case 't': value = '\t'; break;
                case '0': value = 0; break;
                case '\\': value = '\\'; break;
                case '"': value = '"'; break;
                case '\'': value = '\''; break;
                default: value = static_cast<unsigned char>(escaped); break;
            }
        }
        else if (source[i] == quote && i + 2 < source.size() && source[i + 1] == quote) {
            value = static_cast<unsigned char>(quote);
            ++i;
        }
        bytes.push_back(value);
    }
    return true;
}

bool appendData(SectionData& section, const Statement& statement, ParseError& error) {
    if (section.id == Section::Bss) {
        if (statement.mnemonic != "resb") {
            return fail(error, statement.line, "initialized data cannot be emitted into .bss");
        }
        if (statement.reserveBytes > std::numeric_limits<std::uint32_t>::max() - section.bssSize) {
            return fail(error, statement.line, ".bss exceeds the COFF 32-bit section limit");
        }
        section.bssSize += static_cast<std::uint32_t>(statement.reserveBytes);
        return true;
    }

    if (statement.mnemonic == "resb") {
        return fail(error, statement.line, "resb is only supported in .bss");
    }
    for (const DataValue& value : statement.data) {
        if (statement.mnemonic == "db") {
            if (value.kind == DataValue::Kind::String) {
                if (!parseDataString(value.sourceText, section.bytes, statement.line, error)) {
                    return false;
                }
            }
            else if (value.kind == DataValue::Kind::Integer) {
                char* end = nullptr;
                errno = 0;
                const long long integer = std::strtoll(value.sourceText.c_str(), &end, 0);
                if (errno == ERANGE || end == value.sourceText.c_str() || *end != '\0' ||
                    integer < -128 || integer > 255) {
                    return fail(error, statement.line, "db integer initializer is outside -128..255");
                }
                append8(section.bytes, static_cast<std::uint8_t>(integer));
            }
            else {
                return fail(error, statement.line, "floating-point values are not supported by db");
            }
        }
        else if (statement.mnemonic == "dd") {
            if (value.kind == DataValue::Kind::FloatingPoint) {
                char* end = nullptr;
                errno = 0;
                const float number = std::strtof(value.sourceText.c_str(), &end);
                if (errno == ERANGE || end == value.sourceText.c_str() || *end != '\0') {
                    return fail(error, statement.line, "invalid dd floating-point initializer");
                }
                std::uint32_t bits = 0;
                static_assert(sizeof(bits) == sizeof(number), "32-bit float required");
                std::memcpy(&bits, &number, sizeof(bits));
                append32(section.bytes, bits);
            }
            else if (value.kind == DataValue::Kind::Integer) {
                char* end = nullptr;
                errno = 0;
                const long long integer = std::strtoll(value.sourceText.c_str(), &end, 0);
                if (errno == ERANGE || end == value.sourceText.c_str() || *end != '\0' ||
                    integer < std::numeric_limits<std::int32_t>::min() ||
                    integer > static_cast<long long>(std::numeric_limits<std::uint32_t>::max())) {
                    return fail(error, statement.line, "dd integer initializer is outside 32-bit range");
                }
                append32(section.bytes, static_cast<std::uint32_t>(integer));
            }
            else {
                return fail(error, statement.line, "string values are not supported by dd");
            }
        }
        else {
            return fail(error, statement.line, "unsupported data directive '" +
                statement.mnemonic + "'");
        }
    }
    return true;
}

std::uint32_t sectionCharacteristics(Section section) {
    switch (section) {
        case Section::Text:
            return IMAGE_SCN_CNT_CODE | IMAGE_SCN_MEM_EXECUTE | IMAGE_SCN_MEM_READ | 0x00500000;
        case Section::Data:
            return IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE | 0x00300000;
        case Section::ReadOnlyData:
            return IMAGE_SCN_CNT_INITIALIZED_DATA | IMAGE_SCN_MEM_READ | 0x00400000;
        case Section::Bss:
            return IMAGE_SCN_CNT_UNINITIALIZED_DATA | IMAGE_SCN_MEM_READ | IMAGE_SCN_MEM_WRITE | 0x00300000;
        case Section::None:
            break;
    }
    return 0;
}

void align4(std::vector<std::uint8_t>& bytes) {
    while ((bytes.size() & 3) != 0) {
        bytes.push_back(0);
    }
}

void appendFixedName(std::vector<std::uint8_t>& bytes, const std::string& name, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) {
        bytes.push_back(i < name.size() ? static_cast<std::uint8_t>(name[i]) : 0);
    }
}

void writeFixedName(std::vector<std::uint8_t>& bytes, std::size_t offset,
    const std::string& name, std::size_t size) {
    for (std::size_t i = 0; i < size; ++i) {
        bytes[offset + i] = i < name.size() ? static_cast<std::uint8_t>(name[i]) : 0;
    }
}

bool buildObject(const AssemblyUnit& unit, std::vector<std::uint8_t>& object,
    ParseError& error) {
    std::vector<SectionData> sections(4);
    sections[0].id = Section::Data;
    sections[1].id = Section::Bss;
    sections[2].id = Section::ReadOnlyData;
    sections[3].id = Section::Text;
    for (SectionData& section : sections) {
        section.name = section.id == Section::Data ? ".data" :
            section.id == Section::Bss ? ".bss" :
            section.id == Section::ReadOnlyData ? ".rdata" : ".text";
        section.characteristics = sectionCharacteristics(section.id);
    }

    std::map<std::string, Definition> definitions;
    std::set<std::string> globals(unit.globals.begin(), unit.globals.end());
    std::set<std::string> externals(unit.externals.begin(), unit.externals.end());

    for (const Statement& statement : unit.statements) {
        const std::size_t index = sectionIndex(statement.section);
        if (index >= sections.size()) {
            return fail(error, statement.line, "label or statement is outside a supported section");
        }
        SectionData& section = sections[index];
        if (statement.kind == Statement::Kind::Label) {
            const std::uint32_t offset = section.size();
            if (!definitions.emplace(statement.name,
                Definition{ statement.section, offset, statement.line }).second) {
                return fail(error, statement.line, "duplicate symbol definition '" + statement.name + "'");
            }
        }
        else if (statement.kind == Statement::Kind::DataDeclaration) {
            if (!appendData(section, statement, error)) {
                return false;
            }
            if (section.id != Section::Bss &&
                section.bytes.size() > std::numeric_limits<std::uint32_t>::max()) {
                return fail(error, statement.line, section.name +
                    " exceeds the COFF 32-bit section limit");
            }
        }
        else if (statement.kind == Statement::Kind::Instruction) {
            if (statement.section != Section::Text) {
                return fail(error, statement.line, "instructions are only supported in .text");
            }
            if (!encodeInstruction(section, statement, error)) {
                return false;
            }
            if (section.bytes.size() > std::numeric_limits<std::uint32_t>::max()) {
                return fail(error, statement.line, ".text exceeds the COFF 32-bit section limit");
            }
        }
    }

    for (const std::string& name : globals) {
        if (definitions.find(name) == definitions.end()) {
            return fail(error, 0, "global symbol '" + name + "' has no definition in this file");
        }
        if (externals.find(name) != externals.end()) {
            return fail(error, 0, "symbol '" + name + "' is declared both global and external");
        }
    }
    for (const std::string& name : externals) {
        if (definitions.find(name) != definitions.end()) {
            return fail(error, 0, "symbol '" + name + "' is both defined and declared external");
        }
    }

    std::set<std::string> symbolNames = globals;
    symbolNames.insert(externals.begin(), externals.end());
    for (const auto& definition : definitions) {
        symbolNames.insert(definition.first);
    }
    for (const SectionData& section : sections) {
        for (const Relocation& relocation : section.relocations) {
            symbolNames.insert(relocation.symbol);
        }
    }

    for (const std::string& name : symbolNames) {
        if (definitions.find(name) == definitions.end() && externals.find(name) == externals.end()) {
            return fail(error, 0, "undefined symbol '" + name + "'; declare it with extern");
        }
    }

    for (SectionData& section : sections) {
        std::vector<Relocation> unresolved;
        for (const Relocation& relocation : section.relocations) {
            const auto target = definitions.find(relocation.symbol);
            if (target != definitions.end() && target->second.section == section.id) {
                const std::int64_t relative =
                    static_cast<std::int64_t>(target->second.offset) -
                    static_cast<std::int64_t>(relocation.offset) - 4;
                if (!signedFits(relative, 32)) {
                    return fail(error, target->second.line,
                        "relative reference to '" + relocation.symbol + "' is out of range");
                }
                write32(section.bytes, relocation.offset,
                    static_cast<std::uint32_t>(static_cast<std::int32_t>(relative)));
            }
            else {
                unresolved.push_back(relocation);
            }
        }
        section.relocations.swap(unresolved);
    }

    if (symbolNames.size() > std::numeric_limits<std::uint32_t>::max()) {
        return fail(error, 0, "COFF symbol table exceeds the supported size");
    }

    std::vector<CoffSymbol> symbols;
    std::map<std::string, std::uint32_t> symbolIndices;
    for (const std::string& name : symbolNames) {
        CoffSymbol symbol;
        symbol.name = name;
        const auto definition = definitions.find(name);
        if (definition != definitions.end()) {
            symbol.value = definition->second.offset;
            symbol.sectionNumber = static_cast<std::int16_t>(sectionIndex(definition->second.section) + 1);
            symbol.storageClass = globals.find(name) != globals.end() ? 2 : 3;
        }
        else {
            symbol.sectionNumber = 0;
            symbol.storageClass = 2;
        }
        symbolIndices[name] = static_cast<std::uint32_t>(symbols.size());
        symbols.push_back(symbol);
    }

    constexpr std::size_t fileHeaderSize = 20;
    constexpr std::size_t sectionHeaderSize = 40;
    constexpr std::size_t sectionCount = 4;
    object.assign(fileHeaderSize + sectionHeaderSize * sectionCount, 0);

    for (SectionData& section : sections) {
        if (section.id != Section::Bss && !section.bytes.empty()) {
            align4(object);
            if (object.size() > std::numeric_limits<std::uint32_t>::max()) {
                return fail(error, 0, "COFF object exceeds the 32-bit file offset limit");
            }
            section.rawPointer = static_cast<std::uint32_t>(object.size());
            object.insert(object.end(), section.bytes.begin(), section.bytes.end());
        }
        if (!section.relocations.empty()) {
            align4(object);
            if (object.size() > std::numeric_limits<std::uint32_t>::max()) {
                return fail(error, 0, "COFF relocation table exceeds the 32-bit file offset limit");
            }
            section.relocationPointer = static_cast<std::uint32_t>(object.size());
            for (const Relocation& relocation : section.relocations) {
                const auto symbol = symbolIndices.find(relocation.symbol);
                if (symbol == symbolIndices.end()) {
                    return fail(error, 0, "internal error: relocation symbol is missing");
                }
                append32(object, relocation.offset);
                append32(object, symbol->second);
                append16(object, relocation.type);
            }
        }
        if (section.relocations.size() > std::numeric_limits<std::uint16_t>::max()) {
            return fail(error, 0, "section has too many COFF relocations");
        }
    }

    align4(object);
    if (object.size() > std::numeric_limits<std::uint32_t>::max()) {
        return fail(error, 0, "COFF symbol table offset exceeds the 32-bit file limit");
    }
    const std::uint32_t symbolTablePointer = static_cast<std::uint32_t>(object.size());
    std::vector<std::uint8_t> strings(4, 0);
    std::map<std::string, std::uint32_t> longNameOffsets;
    for (const CoffSymbol& symbol : symbols) {
        if (symbol.name.size() > 8) {
            longNameOffsets[symbol.name] = static_cast<std::uint32_t>(strings.size());
            strings.insert(strings.end(), symbol.name.begin(), symbol.name.end());
            strings.push_back(0);
        }
    }
    write32(strings, 0, static_cast<std::uint32_t>(strings.size()));

    for (const CoffSymbol& symbol : symbols) {
        if (symbol.name.size() <= 8) {
            appendFixedName(object, symbol.name, 8);
        }
        else {
            append32(object, 0);
            append32(object, longNameOffsets[symbol.name]);
        }
        append32(object, symbol.value);
        append16(object, static_cast<std::uint16_t>(symbol.sectionNumber));
        append16(object, 0);
        append8(object, symbol.storageClass);
        append8(object, 0);
    }
    object.insert(object.end(), strings.begin(), strings.end());

    write16(object, 0, IMAGE_FILE_MACHINE_AMD64);
    write16(object, 2, static_cast<std::uint16_t>(sectionCount));
    write32(object, 4, 0);
    write32(object, 8, symbolTablePointer);
    write32(object, 12, static_cast<std::uint32_t>(symbols.size()));
    write16(object, 16, 0);
    write16(object, 18, 0);

    for (std::size_t i = 0; i < sections.size(); ++i) {
        const SectionData& section = sections[i];
        const std::size_t header = fileHeaderSize + i * sectionHeaderSize;
        writeFixedName(object, header, section.name, 8);
        write32(object, header + 8, 0);
        write32(object, header + 12, 0);
        write32(object, header + 16, section.size());
        write32(object, header + 20, section.rawPointer);
        write32(object, header + 24, section.relocationPointer);
        write32(object, header + 28, 0);
        write16(object, header + 32, static_cast<std::uint16_t>(section.relocations.size()));
        write16(object, header + 34, 0);
        write32(object, header + 36, section.characteristics);
    }

    return true;
}

} // namespace

bool assembleCoff(const AssemblyUnit& unit, std::vector<std::uint8_t>& object,
    ParseError& error) {
    object.clear();
    error = ParseError();
    return buildObject(unit, object, error);
}

bool assembleFile(const std::string& inputPath, const std::string& outputPath,
    ParseError& error) {
    AssemblyUnit unit;
    if (!parseFile(inputPath, unit, error)) {
        return false;
    }

    std::vector<std::uint8_t> object;
    if (!assembleCoff(unit, object, error)) {
        return false;
    }

    std::ofstream output(outputPath, std::ios::binary);
    if (!output.is_open()) {
        error.line = 0;
        error.column = 0;
        error.message = "could not open output object file '" + outputPath + "'";
        return false;
    }
    output.write(reinterpret_cast<const char*>(object.data()),
        static_cast<std::streamsize>(object.size()));
    if (!output) {
        error.line = 0;
        error.column = 0;
        error.message = "failed while writing output object file '" + outputPath + "'";
        return false;
    }
    return true;
}

} // namespace citu::assembler

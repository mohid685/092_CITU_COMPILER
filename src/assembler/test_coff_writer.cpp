#include "coff_writer.hpp"

#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>
#include <vector>

namespace {

int failures = 0;
std::size_t assembledFiles = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << "\n";
    }
}

void testObjectHeader() {
    const std::string source =
        "default rel\n"
        "extern printf\n"
        "global main\n"
        "section .rdata\n"
        "fmt: db \"%d\", 10, 0\n"
        "section .text\n"
        "main:\n"
        "    mov eax, 7\n"
        "    lea rcx, fmt\n"
        "    call printf\n"
        "    ret\n";
    std::istringstream input(source);
    citu::assembler::AssemblyUnit unit;
    citu::assembler::ParseError error;
    check(citu::assembler::parse(input, unit, error),
        "sample assembly parses before encoding: " + error.message);

    std::vector<std::uint8_t> object;
    check(citu::assembler::assembleCoff(unit, object, error),
        "sample assembly encodes as COFF: " + error.message);
    check(object.size() > 180, "COFF object includes headers, code, and symbols");
    if (object.size() >= 4) {
        check(object[0] == 0x64 && object[1] == 0x86,
            "COFF machine field identifies AMD64");
        check(object[2] == 4 && object[3] == 0,
            "COFF object contains the four expected sections");
    }
}

void testGeneratedObjects() {
    const std::filesystem::path directory("src/codegen/output");
    if (!std::filesystem::exists(directory)) {
        return;
    }

    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".asm") {
            continue;
        }
        citu::assembler::AssemblyUnit unit;
        citu::assembler::ParseError error;
        const std::string path = entry.path().string();
        if (!citu::assembler::parseFile(path, unit, error)) {
            check(false, path + ":" + std::to_string(error.line) + ": " + error.message);
            continue;
        }
        std::vector<std::uint8_t> object;
        if (!citu::assembler::assembleCoff(unit, object, error)) {
            check(false, path + ":" + std::to_string(error.line) + ": " + error.message);
            continue;
        }
        ++assembledFiles;
    }
    check(assembledFiles != 0, "at least one compiler-generated assembly file was encoded");
}

void testFloatFixture() {
    citu::assembler::AssemblyUnit unit;
    citu::assembler::ParseError error;
    const std::string path = "src/assembler/testdata/float_roundtrip.asm";
    if (!citu::assembler::parseFile(path, unit, error)) {
        check(false, "float instruction fixture parses: " + error.message);
        return;
    }
    std::vector<std::uint8_t> object;
    check(citu::assembler::assembleCoff(unit, object, error),
        "float instruction fixture encodes: " + error.message);
    check(object.size() > 200, "float fixture produces a complete COFF object");
}

void testUnsupportedInstructionIsRejected() {
    const std::string source =
        "section .text\n"
        "main:\n"
        "    unsupported eax\n";
    std::istringstream input(source);
    citu::assembler::AssemblyUnit unit;
    citu::assembler::ParseError error;
    check(citu::assembler::parse(input, unit, error),
        "unknown instruction remains syntactically parseable");
    std::vector<std::uint8_t> object;
    check(!citu::assembler::assembleCoff(unit, object, error),
        "unsupported machine instruction is rejected during encoding");
    check(error.line == 3, "encoding error points to the source instruction");
}

} // namespace

int main() {
    testObjectHeader();
    testGeneratedObjects();
    testFloatFixture();
    testUnsupportedInstructionIsRejected();
    if (failures != 0) {
        std::cerr << failures << " assembler test(s) failed\n";
        return 1;
    }
    std::cout << "Assembler COFF tests passed for " << assembledFiles
              << " generated assembly file(s)\n";
    return 0;
}

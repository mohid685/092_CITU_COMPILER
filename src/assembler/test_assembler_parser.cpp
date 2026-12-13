#include "assembler.hpp"

#include <filesystem>
#include <iostream>
#include <sstream>
#include <string>

namespace {

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << "\n";
    }
}

void testRepresentativeSyntax() {
    const std::string source =
        "default rel\n"
        "extern printf\n"
        "global main\n"
        "section .rdata\n"
        "format: db \"%d\", 10, \"\", 0\n"
        "section .bss\n"
        "buffer: resb 16\n"
        "section .text\n"
        "main:\n"
        "    mov eax, -12\n"
        "    mov dword [rbp-24], eax\n"
        "    lea rcx, format\n"
        "    imul r10, r10, 4\n"
        "    call printf\n"
        "    ret\n";

    std::istringstream input(source);
    citu::assembler::AssemblyUnit unit;
    citu::assembler::ParseError error;
    check(citu::assembler::parse(input, unit, error),
        "representative emitted syntax parses: " + error.message);
    check(unit.defaultRelativeAddressing, "default rel is recorded");
    check(unit.externals.size() == 1 && unit.externals[0] == "printf",
        "external symbol is recorded");
    check(unit.globals.size() == 1 && unit.globals[0] == "main",
        "global symbol is recorded");
    check(unit.statements.size() == 11, "all labels, data and instructions are represented");
    if (unit.statements.size() >= 7) {
        const auto& memoryStore = unit.statements[6];
        check(memoryStore.kind == citu::assembler::Statement::Kind::Instruction &&
            memoryStore.operands.size() == 2 &&
            memoryStore.operands[0].kind == citu::assembler::OperandKind::Memory &&
            memoryStore.operands[0].base == "rbp" &&
            memoryStore.operands[0].displacement == -24 &&
            memoryStore.operands[0].width == 4,
            "sized frame-relative memory operand is structured");
    }
}

void testErrorsIncludeLine() {
    const std::string source =
        "section .text\n"
        "main:\n"
        "    mov eax, [rbp+\n";
    std::istringstream input(source);
    citu::assembler::AssemblyUnit unit;
    citu::assembler::ParseError error;
    check(!citu::assembler::parse(input, unit, error),
        "malformed memory syntax is rejected");
    check(error.line == 3 && !error.message.empty(),
        "syntax error identifies its source line");
}

void testColonAndCommentInsideString() {
    const std::string source =
        "section .rdata\n"
        "message: db \"key:value; text\", 0\n"
        "section .text\n"
        "main:\n"
        "    ret\n";
    std::istringstream input(source);
    citu::assembler::AssemblyUnit unit;
    citu::assembler::ParseError error;
    check(citu::assembler::parse(input, unit, error),
        "colon and semicolon inside quoted data do not start labels/comments");
    check(unit.statements.size() == 4 &&
        unit.statements[0].kind == citu::assembler::Statement::Kind::Label &&
        unit.statements[0].name == "message",
        "quoted punctuation remains part of the data declaration");
}

void testGeneratedAssemblyFiles() {
    const std::filesystem::path directory("src/codegen/output");
    if (!std::filesystem::exists(directory)) {
        return;
    }

    std::size_t parsedFiles = 0;
    for (const auto& entry : std::filesystem::directory_iterator(directory)) {
        if (!entry.is_regular_file() || entry.path().extension() != ".asm") {
            continue;
        }
        citu::assembler::AssemblyUnit unit;
        citu::assembler::ParseError error;
        const std::string path = entry.path().string();
        if (!citu::assembler::parseFile(path, unit, error)) {
            check(false, path + ":" + std::to_string(error.line) + ": " + error.message);
        }
        else {
            ++parsedFiles;
        }
    }
    check(parsedFiles != 0, "at least one generated assembly file was parsed");
}

} // namespace

int main() {
    testRepresentativeSyntax();
    testErrorsIncludeLine();
    testColonAndCommentInsideString();
    testGeneratedAssemblyFiles();
    if (failures != 0) {
        std::cerr << failures << " assembler parser test(s) failed\n";
        return 1;
    }
    std::cout << "Assembler parser tests passed\n";
    return 0;
}

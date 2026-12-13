#include "coff_writer.hpp"

#include <iostream>
#include <string>

namespace {

void printUsage() {
    std::cout << "Usage: citu_assembler <input.asm> -o <output.obj>\n";
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc == 2 && std::string(argv[1]) == "--help") {
        printUsage();
        return 0;
    }
    if (argc != 4 || std::string(argv[2]) != "-o") {
        printUsage();
        return 2;
    }

    citu::assembler::ParseError error;
    if (!citu::assembler::assembleFile(argv[1], argv[3], error)) {
        if (error.line != 0) {
            std::cerr << argv[1] << ":" << error.line << ": " << error.message << "\n";
        }
        else {
            std::cerr << "Assembler error: " << error.message << "\n";
        }
        return 1;
    }

    std::cout << "COFF object written to: " << argv[3] << "\n";
    return 0;
}

#include "coff_linker.hpp"

#include <algorithm>
#include <cctype>
#include <iostream>
#include <string>
#include <vector>

namespace {

void printUsage() {
    std::cout << "Usage: citu_linker <input1.obj> [input2.obj ...] -o <output.obj|output.exe>\n"
              << "Use an .exe output path to link a native Windows executable.\n";
}

} // namespace

int main(int argc, char* argv[]) {
    if (argc == 2 && std::string(argv[1]) == "--help") {
        printUsage();
        return 0;
    }

    std::vector<std::string> inputs;
    std::string output;
    for (int i = 1; i < argc; ++i) {
        if (std::string(argv[i]) == "-o") {
            if (i + 1 >= argc || !output.empty()) {
                printUsage();
                return 2;
            }
            output = argv[++i];
        }
        else {
            inputs.push_back(argv[i]);
        }
    }
    if (inputs.empty() || output.empty()) {
        printUsage();
        return 2;
    }

    std::string extension = output.substr(output.find_last_of('.') == std::string::npos
        ? output.size() : output.find_last_of('.'));
    std::transform(extension.begin(), extension.end(), extension.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });

    citu::assembler::ParseError error;
    const bool success = extension == ".exe"
        ? citu::linker::linkPeFiles(inputs, output, error)
        : citu::linker::linkCoffFiles(inputs, output, error);
    if (!success) {
        std::cerr << "Linker error: " << error.message << "\n";
        return 1;
    }
    std::cout << (extension == ".exe" ? "Native PE executable written to: "
        : "Linked COFF object written to: ") << output << "\n";
    return 0;
}

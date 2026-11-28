#include "ast.hpp"
#include "codegenerator.hpp"
#include <iostream>
#include <fstream>

int main(int argc, char** argv) {
    if (argc < 2) {
        cout << "usage: " << argv[0] << " <typed_ast.citu.txt> [output.asm]\n";
        return 1;
    }

    string outPath = (argc >= 3) ? argv[2] : "out.asm";

    unique_ptr<Node> root;
    try {
        root = loadASTText(argv[1]);
    } catch (const exception& e) {
        cerr << "Failed to load AST: " << e.what() << "\n";
        return 1;
    }

    CodeGenerator cg;
    string asmText = cg.generate(root.get());

    ofstream out(outPath);
    out << asmText;
    out.close();

    cout << "NASM output written to " << outPath << "\n";
    return 0;
}
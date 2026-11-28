#include "ast.hpp"
#include "codegenerator.hpp"
#include <iostream>
#include <fstream>

#ifdef _WIN32
#include <direct.h>
#define MAKE_DIR(d) _mkdir(d)
#else
#include <sys/stat.h>
#define MAKE_DIR(d) mkdir(d, 0777)
#endif

static const string OUT_DIR = "src/codegen/output";

int main(int argc, char** argv) {
    if (argc < 2) {
        cout << "usage: " << argv[0] << " <typed_ast.citu> [base_name]\n";
        cout << "  writes " << OUT_DIR << "/<base_name>.asm\n";
        cout << "  (base_name defaults to 'out' if omitted)\n";
        return 1;
    }

    MAKE_DIR(OUT_DIR.c_str());

    string baseName = (argc >= 3) ? argv[2] : "out";
    string outPath = OUT_DIR + "/" + baseName + ".asm";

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
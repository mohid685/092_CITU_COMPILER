#include "lexer.hpp"
#include "common.h"
#include "slr_parser.hpp"
#include <fstream>
#include <sstream>
#include <iostream>

#ifdef _WIN32
#include <direct.h>
#define MAKE_DIR(d) _mkdir(d)
#else
#include <sys/stat.h>
#define MAKE_DIR(d) mkdir(d, 0777)
#endif

static const string DEBUG_OUT_DIR = "docs/outputs";

int main(int argc, char** argv) {
    if (argc < 3) {
        cout << "usage: " << argv[0] << " <source.citu> <grammar.txt>\n";

        return 1;
    }

    MAKE_DIR(DEBUG_OUT_DIR.c_str());

    ifstream in(argv[1]);

    if (!in.is_open()) {
        cerr << "Error: could not open input file " << argv[1] << "\n";

        return 1;
    }

    stringstream buffer;
    buffer << in.rdbuf();
    string sourceCode = buffer.str();
    in.close();

    Lexer lexer(sourceCode);
    lexer.tokenize();

    if (lexer.hasErrors()) {
        cout << "Tokenization stopped due to an error.\n";

        return 1;
    }

    string tokPath = DEBUG_OUT_DIR + "/slr_tokens.citu.txt";
    lexer.dumpTokenStream(tokPath);
    cout << "Tokenization successful.\n";

    if (!loadGrammar(argv[2])) {
        return 1;
    }

    cout << "Grammar loaded correctly from " << argv[2] << "\n";

    computeFirstFollow();

    int recursive = checkLeftRecursion();

    if (recursive > 0) {
        cout << "Grammar has left recursion in " << recursive << " non-terminal(s).\n";

        return 1;
    }

    cout << "No left recursion found\n";

    int conflicts = buildSLRTable();

    writeSLRStatesTXT(DEBUG_OUT_DIR + "/slr_states.txt");
    writeSLRTableTXT(DEBUG_OUT_DIR + "/slr_table.txt");

    if (conflicts > 0) {
        cout << "\nGrammar is NOT SLR(1): " << conflicts << " conflict(s):\n";
        printSLRConflicts(cout);

        return 1;
    }

    cout << "No conflicts found in SLR(1) ACTION/GOTO table\n";

    if (!readTokens(tokPath) || !classifyAll()) {
        cout << "\nRESULT: REJECTED (0)\n";

        return 1;
    }

    int ok = parseSLR(DEBUG_OUT_DIR + "/slr_parse_trace.txt");

    if (ok) {
        cout << "\nRESULT: ACCEPTED (1)\n";
    }
    else {
        cout << "\nRESULT: REJECTED (0)\n";
    }

    if (ok) {
        return 0;
    }
    else {
        return 1;
    }
}
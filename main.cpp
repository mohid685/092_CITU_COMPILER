#include "lexer.hpp"
#include "common.h"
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

static const string OUT_DIR = "outputs";

struct PipelineContext {
    string sourcePath;
    string grammarPath;
    string lexDumpPath;
};

static bool stageLex(PipelineContext& ctx) {
    bool success = false;

    ifstream in(ctx.sourcePath);

    if (!in.is_open()) {
        cerr << "Error: could not open input file " << ctx.sourcePath << "\n";
        success = false;
    } else {
        stringstream buffer;
        buffer << in.rdbuf();
        string sourceCode = buffer.str();
        in.close();

        Lexer lexer(sourceCode);
        lexer.tokenize();

        ctx.lexDumpPath = OUT_DIR + "/lex_dump_output.txt";
        lexer.dumpToFile(ctx.lexDumpPath);

        if (lexer.hasErrors()) {
            cout << "Tokenization stopped due to an error. See "
                 << ctx.lexDumpPath << " for details.\n";
            success = false;
        } else {
            cout << "Tokenization successful. Output written to "
                 << ctx.lexDumpPath << "\n";
            success = true;
        }
    }

    return success;
}

static bool stageParse(PipelineContext& ctx) {
    bool success = false;

    if (!loadGrammar(ctx.grammarPath)) {
        success = false;
    } else {
        cout << "Grammar loaded correctly from " << ctx.grammarPath << "\n";

        computeFirstFollow();

        string ffPath = OUT_DIR + "/first_follow.txt";
        ofstream ff(ffPath.c_str());

        if (ff) {
            printFirstFollow(ff);
            ff.close();
            cout << "FIRST and FOLLOW sets saved to: " << ffPath << "\n";
        } else {
            cout << "warning: cannot write " << ffPath << "\n";
        }

        int recursive = checkLeftRecursion();

        if (recursive > 0) {
            cout << "\nGrammar has left recursion in " << recursive
                 << " non-terminal(s). Fix grammar.txt.\n";
            success = false;
        } else {
            cout << "No left recursion found\n";

            int conflicts = buildTable();

            if (conflicts > 0) {
                cout << "\nGrammar is NOT LL(1): " << conflicts
                     << " conflict(s). Fix grammar.txt.\n";
                success = false;
            } else {
                cout << "No conflicts found in parsing table\n";

                writeTableTXT(OUT_DIR + "/parsing_table.txt");

                if (!readTokens(ctx.lexDumpPath) || !classifyAll()) {
                    cout << "\nRESULT: REJECTED (0)\n";
                    success = false;
                } else {
                    int ok = parse(OUT_DIR + "/parse_trace.txt");

                    if (ok) {
                        cout << "\nRESULT: ACCEPTED (1)\n";
                        success = true;
                    } else {
                        cout << "\nRESULT: REJECTED (0)\n";
                        success = false;
                    }
                }
            }
        }
    }

    return success;
}

static bool runPipeline(PipelineContext& ctx) {
    bool success = true;

    if (!stageLex(ctx)) {
        success = false;
    } else if (!stageParse(ctx)) {
        success = false;
    }

    return success;
}

int main(int argc, char** argv) {
    int result = 1;

    if (argc < 3) {
        cout << "usage: " << argv[0] << " <source.citu> <grammar.txt>\n";
        result = 1;
    } else {
        MAKE_DIR(OUT_DIR.c_str());

        PipelineContext ctx;
        ctx.sourcePath  = argv[1];
        ctx.grammarPath = argv[2];

        bool ok = runPipeline(ctx);

        if (ok) {
            result = 0;
        } else {
            result = 1;
        }
    }

    return result;
}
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

// ======================================================================
// CITU Compiler Driver
//
// This file owns the overall pipeline. Each phase is a self-contained
// stage function; later phases (semantic analysis, 3AC/assembly
// generation, optimization, linking) get added as new stage functions
// and wired into runPipeline() without disturbing earlier stages.
// ======================================================================

static const string OUT_DIR = "outputs";

struct PipelineContext {
    string sourcePath;
    string grammarPath;
    string lexDumpPath;
    // Future phases attach their own intermediate artifacts here, e.g.:
    // vector<ASTNode*> ast;
    // SymbolTable symtab;
    // vector<ThreeACInstr> tac;
};

// ---------------------- Stage 1: Lexical Analysis ----------------------
static bool stageLex(PipelineContext& ctx) {
    ifstream in(ctx.sourcePath);
    if (!in.is_open()) {
        cerr << "Error: could not open input file " << ctx.sourcePath << "\n";
        return false;
    }

    stringstream buffer;
    buffer << in.rdbuf();
    string sourceCode = buffer.str();
    in.close();

    Lexer lexer(sourceCode);
    lexer.tokenize();

    ctx.lexDumpPath = OUT_DIR + "/lex_dump_output.txt";
    lexer.dumpToFile(ctx.lexDumpPath);

    if (lexer.hasErrors()) {
        cout << "Tokenization stopped due to an error. See " << ctx.lexDumpPath << " for details.\n";
        return false;
    }

    cout << "Tokenization successful. Output written to " << ctx.lexDumpPath << "\n";
    return true;
}

// ------------------------ Stage 2: Parsing ------------------------
static bool stageParse(PipelineContext& ctx) {
    if (!loadGrammar(ctx.grammarPath))
        return false;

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
        cout << "\nGrammar has left recursion in " << recursive << " non-terminal(s). Fix grammar.txt.\n";
        return false;
    }
    cout << "No left recursion found\n";

    int conflicts = buildTable();
    if (conflicts > 0) {
        cout << "\nGrammar is NOT LL(1): " << conflicts << " conflict(s). Fix grammar.txt.\n";
        return false;
    }
    cout << "No conflicts found in parsing table\n";

    writeTableTXT(OUT_DIR + "/parsing_table.txt");

    if (!readTokens(ctx.lexDumpPath) || !classifyAll()) {
        cout << "\nRESULT: REJECTED (0)\n";
        return false;
    }

    int ok = parse(OUT_DIR + "/parse_trace.txt");

    if (ok)
        cout << "\nRESULT: ACCEPTED (1)\n";
    else
        cout << "\nRESULT: REJECTED (0)\n";

    return ok != 0;
}

// ------------------- Stage 3: Semantic Analysis (TODO) -------------------
// static bool stageSemanticAnalysis(PipelineContext& ctx) {
//     // symbol table construction, type checking, scope resolution...
//     return true;
// }

// ----------------- Stage 4: 3AC / Assembly Generation (TODO) -----------------
// static bool stageCodeGen(PipelineContext& ctx) {
//     // walk the AST/3AC, emit NASM x86
//     return true;
// }

// -------------------- Stage 5: Optimization (TODO) --------------------
// static bool stageOptimize(PipelineContext& ctx) {
//     return true;
// }

// ----------------------- Stage 6: Link / Emit .exe (TODO) -----------------------
// static bool stageLink(PipelineContext& ctx) {
//     return true;
// }

static bool runPipeline(PipelineContext& ctx) {
    if (!stageLex(ctx))   return false;
    if (!stageParse(ctx)) return false;

    // Future stages chain the same way:
    // if (!stageSemanticAnalysis(ctx)) return false;
    // if (!stageCodeGen(ctx))          return false;
    // if (!stageOptimize(ctx))         return false;
    // if (!stageLink(ctx))             return false;

    return true;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        cout << "usage: " << argv[0] << " <source.citu> <grammar.txt>\n";
        return 1;
    }

    MAKE_DIR(OUT_DIR.c_str());

    PipelineContext ctx;
    ctx.sourcePath  = argv[1];
    ctx.grammarPath = argv[2];

    bool ok = runPipeline(ctx);

    return ok ? 0 : 1;
}
#include "lexer.hpp"
#include "common.h"
#include "astbuilder.hpp"
#include "semantic.hpp"
#include <fstream>
#include <sstream>
#include <iostream>
#include <memory>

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
// Each phase is a self-contained stage function; later phases
// (3AC/assembly generation, optimization, linking) get added as new
// stage functions and wired into runPipeline() without disturbing
// earlier stages.
// ======================================================================

static const string OUT_DIR = "outputs";

struct PipelineContext {
    string sourcePath;
    string grammarPath;
    string lexDumpPath;
    unique_ptr<Node> astRoot;
    // Future phases attach their own intermediate artifacts here, e.g.:
    // SymbolTable finalSymtab;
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

// --------------------- Stage 3: Semantic Analysis ---------------------
static void printAnnotatedAST(const Node* n, int depth, ostream& os) {
    os << string(depth * 2, ' ') << n->kind;

    for (const auto& kv : n->attrs)
        os << " " << kv.first << "=" << kv.second;

    os << "   [line " << n->line << "]";
    os << "   : " << (n->type.empty() ? "-" : n->type);

    if (!n->note.empty())
        os << "   // " << n->note;

    os << "\n";

    for (const auto& c : n->children)
        printAnnotatedAST(c.get(), depth + 1, os);
}

static bool stageSemantic(PipelineContext& ctx) {
    try {
        ctx.astRoot = buildAST();
    } catch (const exception& e) {
        cout << "\nAST construction failed: " << e.what() << "\n";
        return false;
    }

    SemanticAnalyzer sa;
    sa.analyze(ctx.astRoot.get());

    string reportPath = OUT_DIR + "/semantic_report.txt";
    ofstream rep(reportPath.c_str());

    if (rep) {
        rep << "--- Annotated AST ---\n";
        printAnnotatedAST(ctx.astRoot.get(), 0, rep);
        rep << "\n--- Result ---\n";

        if (sa.hasErrors())
            sa.printErrors(rep);
        else
            rep << "no semantic errors\n";

        cout << "Semantic analysis report saved to: " << reportPath << "\n";
    } else {
        cout << "warning: cannot write " << reportPath << "\n";
    }

    if (sa.hasErrors()) {
        cout << "\nSemantic errors found:\n";
        sa.printErrors(cout);
        cout << "\nRESULT: SEMANTIC REJECTED\n";
        return false;
    }

    cout << "No semantic errors found\n";
    return true;
}

// ----------------- Stage 4: 3AC / Assembly Generation (TODO) -----------------
// static bool stageCodeGen(PipelineContext& ctx) {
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
    if (!stageLex(ctx))      return false;
    if (!stageParse(ctx))    return false;
    if (!stageSemantic(ctx)) return false;

    // Future stages chain the same way:
    // if (!stageCodeGen(ctx))  return false;
    // if (!stageOptimize(ctx)) return false;
    // if (!stageLink(ctx))     return false;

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
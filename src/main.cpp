#include "lexer.hpp"
#include "common.h"
#include "astbuilder.hpp"
#include "slr_parser.hpp"
#include "semantic.hpp"
#include "codegenerator.hpp"
#include "optimizer.hpp"
#include "ctp2.hpp"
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

static const string LEXER_OUT_DIR    = "src/lexer/output";
static const string PARSER_OUT_DIR   = "src/parser/output";
static const string SEMANTIC_OUT_DIR = "src/semantic/output";
static const string CODEGEN_OUT_DIR  = "src/codegen/output";
static const string DEBUG_OUT_DIR    = "docs/outputs";

enum class ParserMode { LL1, SLR };

static string baseNameNoExt(const string& path) {
    size_t slash = path.find_last_of("/\\");
    string name = (slash == string::npos) ? path : path.substr(slash + 1);

    size_t dot = name.find_last_of('.');
    if (dot != string::npos) {
        name = name.substr(0, dot);
    }

    return name;
}

struct PipelineContext {
    string sourcePath;
    string grammarPath;
    string tokenStreamPath;
    string astPath;
    string typedAstPath;
    string asmPath;
    bool emitExe = false;
    int optimizationLevel = 1;
    ParserMode parserMode = ParserMode::LL1;
};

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

    lexer.dumpToFile(DEBUG_OUT_DIR + "/lex_dump_debug.txt");

    if (lexer.hasErrors()) {
        cout << "Tokenization stopped due to an error. See " << DEBUG_OUT_DIR << "/lex_dump_debug.txt for details.\n";
        return false;
    }

    ctx.tokenStreamPath = LEXER_OUT_DIR + "/tokens.citu";
    lexer.dumpTokenStream(ctx.tokenStreamPath);

    cout << "Tokenization successful. Token stream written to " << ctx.tokenStreamPath << "\n";
    return true;
}

static bool stageParse(PipelineContext& ctx) {
    if (!loadGrammar(ctx.grammarPath)) {
        return false;
    }

    cout << "Grammar loaded correctly from " << ctx.grammarPath << "\n";

    computeFirstFollow();

    string ffPath = DEBUG_OUT_DIR + "/first_follow.txt";
    ofstream ff(ffPath.c_str());

    if (ff) {
        printFirstFollow(ff);
        ff.close();
        cout << "FIRST and FOLLOW sets saved to: " << ffPath << "\n";
    }
    else {
        cout << "warning: cannot write " << ffPath << "\n";
    }

    if (!readTokens(ctx.tokenStreamPath) || !classifyAll()) {
        cout << "\nRESULT: REJECTED (0)\n";
        return false;
    }

    int ok = 0;

    if (ctx.parserMode == ParserMode::LL1) {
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

        cout << "No conflicts found in LL(1) parsing table\n";
        writeTableTXT(DEBUG_OUT_DIR + "/parsing_table.txt");
        ok = parse(DEBUG_OUT_DIR + "/parse_trace.txt");
    }
    else {
        int conflicts = buildSLRTable();
        writeSLRStatesTXT(DEBUG_OUT_DIR + "/slr_states.txt");
        writeSLRTableTXT(DEBUG_OUT_DIR + "/slr_table.txt");

        if (conflicts > 0) {
            cout << "\nGrammar is NOT SLR(1): " << conflicts << " conflict(s):\n";
            printSLRConflicts(cout);
            return false;
        }

        cout << "No conflicts found in SLR(1) ACTION/GOTO table\n";
        ok = parseSLR(DEBUG_OUT_DIR + "/slr_parse_trace.txt");
    }

    if (!ok) {
        cout << "\nRESULT: REJECTED (0)\n";
        return false;
    }

    cout << "\nRESULT: ACCEPTED (1)\n";

    unique_ptr<Node> root;

    try {
        root = buildAST();
    }
    catch (const exception& e) {
        cout << "\nAST construction failed: " << e.what() << "\n";
        return false;
    }

    ctx.astPath = PARSER_OUT_DIR + "/ast.citu";

    try {
        dumpASTText(ctx.astPath, root.get());
    }
    catch (const exception& e) {
        cout << "\nFailed to write AST file: " << e.what() << "\n";
        return false;
    }

    cout << "AST written to: " << ctx.astPath << "\n";
    return true;
}

static void printAnnotatedAST(const Node* n, int depth, ostream& os) {
    os << string(depth * 2, ' ') << n->kind;

    for (const auto& kv : n->attrs) {
        os << " " << kv.first << "=" << kv.second;
    }

    os << "   [line " << n->line << "]";
    os << "   : " << (n->type.empty() ? "-" : n->type);

    if (!n->note.empty()) {
        os << "   // " << n->note;
    }

    os << "\n";

    for (const auto& c : n->children) {
        printAnnotatedAST(c.get(), depth + 1, os);
    }
}

static bool stageSemantic(PipelineContext& ctx) {
    unique_ptr<Node> root;

    try {
        root = loadASTText(ctx.astPath);
    }
    catch (const exception& e) {
        cout << "\nFailed to load AST file: " << e.what() << "\n";
        return false;
    }

    SemanticAnalyzer sa;
    sa.analyze(root.get());

    string reportPath = DEBUG_OUT_DIR + "/semantic_report.txt";
    ofstream rep(reportPath.c_str());

    if (rep) {
        rep << "--- Annotated AST ---\n";
        printAnnotatedAST(root.get(), 0, rep);
        rep << "\n--- Result ---\n";

        if (sa.hasErrors()) {
            sa.printErrors(rep);
        }
        else {
            rep << "no semantic errors\n";
        }

        cout << "Semantic analysis report saved to: " << reportPath << "\n";
    }
    else {
        cout << "warning: cannot write " << reportPath << "\n";
    }

    ctx.typedAstPath = SEMANTIC_OUT_DIR + "/typed_ast.citu";

    try {
        dumpASTText(ctx.typedAstPath, root.get());
        cout << "Typed AST written to: " << ctx.typedAstPath << "\n";
    }
    catch (const exception& e) {
        cout << "warning: failed to write typed AST: " << e.what() << "\n";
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

static bool stageCodeGen(PipelineContext& ctx) {
    unique_ptr<Node> root;

    try {
        root = loadASTText(ctx.typedAstPath);
    }
    catch (const exception& e) {
        cout << "\nFailed to load typed AST for code generation: " << e.what() << "\n";
        return false;
    }

    CodeGenerator cg;
    OptimizationReport ctp1Report;
    CTP2AnalysisReport ctp2Report;
    string asmText;
    try {
        asmText = cg.generate(root.get(), ctx.optimizationLevel, &ctp1Report, &ctp2Report);
    }
    catch (const exception& e) {
        cout << "\nCode generation/optimization failed: " << e.what() << "\n";
        return false;
    }
    if (ctx.optimizationLevel >= 1) {
        cout << "\nCTP-1 optimization report\n";
        cout << "Instructions before: " << ctp1Report.instructionsBefore << "\n";
        cout << "Instructions after: " << ctp1Report.instructionsAfter << "\n";
        cout << "Instructions removed: " << ctp1Report.instructionsRemoved << "\n";
        cout << "Instructions rewritten: " << ctp1Report.instructionsRewritten << "\n";
        cout << "Instruction reduction: " << ctp1Report.reductionPercent() << "%\n";
        for (const auto& rule : ctp1Report.ruleApplications) {
            cout << rule.first << ": " << rule.second << "\n";
        }
    }
    if (ctx.optimizationLevel >= 2) {
        cout << "\nCTP-2 optimization report\n";
        cout << "Functions: " << ctp2Report.functionCount << "\n";
        cout << "Basic blocks: " << ctp2Report.basicBlockCount << "\n";
        cout << "Control-flow edges: " << ctp2Report.controlFlowEdgeCount << "\n";
        cout << "Indirect jumps (conservatively unanalyzed): "
             << ctp2Report.indirectJumpCount << "\n";
        cout << "Dataflow block visits: " << ctp2Report.dataflowIterations << "\n";
        cout << "Known register constants at block exits: "
             << ctp2Report.knownConstantsAtBlockExit << "\n";
        cout << "Constant operands propagated: "
             << ctp2Report.constantOperandPropagations << "\n";
        cout << "Constant branches folded: "
             << ctp2Report.constantBranchesFolded << "\n";
        cout << "Unreachable blocks removed: "
             << ctp2Report.unreachableBlocksRemoved << "\n";
        cout << "Instructions removed from unreachable blocks: "
             << ctp2Report.unreachableInstructionsRemoved << "\n";
    }

    string base = baseNameNoExt(ctx.sourcePath);
    ctx.asmPath = CODEGEN_OUT_DIR + "/" + base + ".asm";

    ofstream out(ctx.asmPath);

    if (!out.is_open()) {
        cout << "\nwarning: cannot write " << ctx.asmPath << "\n";
        return false;
    }

    out << asmText;
    out.close();

    cout << "Assembly written to: " << ctx.asmPath << "\n";

    if (ctx.emitExe) {
        string objPath = CODEGEN_OUT_DIR + "/" + base + ".obj";
        string exePath = CODEGEN_OUT_DIR + "/" + base + ".exe";

        string asmCmd = "nasm -f win64 \"" + ctx.asmPath + "\" -o \"" + objPath + "\"";
        string linkCmd = "gcc \"" + objPath + "\" -o \"" + exePath + "\"";

        cout << "Assembling: " << asmCmd << "\n";

        if (system(asmCmd.c_str()) != 0) {
            cout << "\nnasm assembly failed.\n";
            return false;
        }

        cout << "Linking: " << linkCmd << "\n";

        if (system(linkCmd.c_str()) != 0) {
            cout << "\nlinking failed.\n";
            return false;
        }

        cout << "Executable written to: " << exePath << "\n";
    }

    return true;
}

static bool runPipeline(PipelineContext& ctx) {
    if (!stageLex(ctx)) {
        return false;
    }
    if (!stageParse(ctx)) {
        return false;
    }
    if (!stageSemantic(ctx)) {
        return false;
    }
    if (!stageCodeGen(ctx)) {
        return false;
    }

    return true;
}

int main(int argc, char** argv) {
    if (argc < 3) {
        cout << "usage: " << argv[0] << " <source.citu> <grammar.txt> "
             << "[--parser=ll1|--parser=slr] [--opt=0|--opt=1|--opt=2 (default: 1)] [--emit-exe]\n";
        return 1;
    }

    MAKE_DIR(LEXER_OUT_DIR.c_str());
    MAKE_DIR(PARSER_OUT_DIR.c_str());
    MAKE_DIR(SEMANTIC_OUT_DIR.c_str());
    MAKE_DIR(CODEGEN_OUT_DIR.c_str());
    MAKE_DIR(DEBUG_OUT_DIR.c_str());

    PipelineContext ctx;
    ctx.sourcePath = argv[1];
    ctx.grammarPath = argv[2];

    for (int i = 3; i < argc; i++) {
        string option = argv[i];

        if (option == "--parser=ll1") {
            ctx.parserMode = ParserMode::LL1;
        }
        else if (option == "--parser=slr") {
            ctx.parserMode = ParserMode::SLR;
        }
        else if (option == "--emit-exe") {
            ctx.emitExe = true;
        }
        else if (option == "--opt=0") {
            ctx.optimizationLevel = 0;
        }
        else if (option == "--opt=1") {
            ctx.optimizationLevel = 1;
        }
        else if (option == "--opt=2") {
            ctx.optimizationLevel = 2;
        }
        else {
            cout << "Unknown option '" << option
                 << "'. Use --parser=ll1, --parser=slr, --opt=0, --opt=1, --opt=2, and/or --emit-exe.\n";
            return 1;
        }
    }

    cout << "Parser mode: " << (ctx.parserMode == ParserMode::LL1 ? "LL(1)" : "SLR(1)") << "\n";

    bool ok = runPipeline(ctx);

    if (ok) {
        return 0;
    }
    else {
        return 1;
    }
}
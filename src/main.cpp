#include "lexer.hpp"
#include "common.h"
#include "astbuilder.hpp"
#include "slr_parser.hpp"
#include "semantic.hpp"
#include "codegenerator.hpp"
#include "optimizer.hpp"
#include "ctp2.hpp"
#include "assembler.hpp"
#include "coff_writer.hpp"
#include "coff_linker.hpp"
#include <fstream>
#include <sstream>
#include <iostream>
#include <memory>
#include <iomanip>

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
    bool emitExe = true;
    bool emitExeExplicit = false;
    bool emitAsmExplicit = false;
    bool libraryOnly = false;
    vector<string> linkObjectPaths;
    vector<string> linkSourcePaths;
    int optimizationLevel = 2;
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
        asmText = cg.generate(root.get(), ctx.optimizationLevel, &ctp1Report,
            &ctp2Report, !ctx.libraryOnly);
    }
    catch (const exception& e) {
        cout << "\nCode generation/optimization failed: " << e.what() << "\n";
        return false;
    }
    if (ctx.optimizationLevel >= 1) {
        const auto ruleApplications = [&ctp1Report](const string& name) {
            const auto found = ctp1Report.ruleApplications.find(name);
            return found == ctp1Report.ruleApplications.end()
                ? size_t(0) : found->second;
        };
        const size_t instructionsBefore = ctp1Report.instructionsBefore;
        const size_t instructionsAfter = ctx.optimizationLevel >= 2
            ? ctp2Report.instructionsAfter
            : ctp1Report.instructionsAfter;
        const size_t instructionsRewritten = ctp1Report.instructionsRewritten +
            (ctx.optimizationLevel >= 2 ? ctp2Report.instructionsRewritten : 0);
        const size_t valueSimplifications =
            ruleApplications("CONSTANT_ARITHMETIC_FOLDING") +
            ruleApplications("IDENTITY_ARITHMETIC") +
            ruleApplications("LOCAL_REGISTER_COPY_PROPAGATION") +
            ruleApplications("REDUNDANT_SELF_MOVE") +
            (ctx.optimizationLevel >= 2
                ? ctp2Report.constantOperandPropagations +
                    ctp2Report.deadStoresRemoved +
                    ctp2Report.commonSubexpressionsEliminated
                : 0);
        const size_t controlFlowSimplifications =
            ruleApplications("DUPLICATE_JUMP") +
            ruleApplications("JUMP_TO_NEXT_LABEL") +
            ruleApplications("UNREACHABLE_INSTRUCTIONS") +
            ruleApplications("UNREFERENCED_LABEL") +
            (ctx.optimizationLevel >= 2
                ? ctp2Report.constantBranchesFolded +
                    ctp2Report.unreachableBlocksRemoved
                : 0);
        const double reductionPercent = instructionsBefore == 0 ? 0.0 :
            (static_cast<double>(instructionsBefore) -
                static_cast<double>(instructionsAfter)) * 100.0 /
                static_cast<double>(instructionsBefore);

        cout << "\nOptimization report\n";
        cout << "Assembly instructions: " << instructionsBefore << " -> "
             << instructionsAfter << " (" << fixed << setprecision(2)
             << reductionPercent << "% reduction)" << defaultfloat << "\n";
        if (instructionsRewritten != 0) {
            cout << "Instructions rewritten: " << instructionsRewritten << "\n";
        }
        if (valueSimplifications != 0) {
            cout << "Value/data-flow simplifications: "
                 << valueSimplifications << "\n";
        }
        if (controlFlowSimplifications != 0) {
            cout << "Control-flow simplifications: "
                 << controlFlowSimplifications << "\n";
        }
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

    string objPath = CODEGEN_OUT_DIR + "/" + base + ".obj";
    if (ctx.libraryOnly) {
        citu::assembler::ParseError toolchainError;
        cout << "Assembling library object with CITU assembler: " << ctx.asmPath << "\n";
        if (!citu::assembler::assembleFile(ctx.asmPath, objPath, toolchainError)) {
            cout << "\nCITU assembler failed: " << toolchainError.message << "\n";
            return false;
        }
        cout << "Library object written to: " << objPath << "\n";
        return true;
    }

    if (ctx.emitExe) {
        string exePath = CODEGEN_OUT_DIR + "/" + base + ".exe";
        citu::assembler::ParseError toolchainError;

        cout << "Assembling with CITU assembler: " << ctx.asmPath << "\n";
        if (!citu::assembler::assembleFile(ctx.asmPath, objPath, toolchainError)) {
            cout << "\nCITU assembler failed: " << toolchainError.message << "\n";
            return false;
        }

        cout << "Linking and generating PE executable with CITU linker\n";
        vector<string> linkInputs = { objPath };
        linkInputs.insert(linkInputs.end(), ctx.linkObjectPaths.begin(),
            ctx.linkObjectPaths.end());
        if (!citu::linker::linkPeFiles(linkInputs, exePath, toolchainError)) {
            cout << "\nCITU linker failed: " << toolchainError.message << "\n";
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
    if (argc < 2) {
        cout << "usage: " << argv[0] << " <source.citu> [grammar.txt] "
             << "[--parser=ll1|--parser=slr] [--opt=0|--opt=1|--opt=2 (default: 2)] "
             << "[--link-source=<file.citu>] [--link-object=<file.obj>] "
             << "[--emit-exe|--emit-asm] [--library]\n";
        return 1;
    }

    MAKE_DIR(LEXER_OUT_DIR.c_str());
    MAKE_DIR(PARSER_OUT_DIR.c_str());
    MAKE_DIR(SEMANTIC_OUT_DIR.c_str());
    MAKE_DIR(CODEGEN_OUT_DIR.c_str());
    MAKE_DIR(DEBUG_OUT_DIR.c_str());

    PipelineContext ctx;
    ctx.sourcePath = argv[1];
    ctx.grammarPath = "docs/grammar/grammar.txt";
    int firstOption = 2;
    if (argc > 2 && string(argv[2]).rfind("--", 0) != 0) {
        ctx.grammarPath = argv[2];
        firstOption = 3;
    }

    for (int i = firstOption; i < argc; i++) {
        string option = argv[i];

        if (option == "--parser=ll1") {
            ctx.parserMode = ParserMode::LL1;
        }
        else if (option == "--parser=slr") {
            ctx.parserMode = ParserMode::SLR;
        }
        else if (option == "--emit-exe") {
            ctx.emitExe = true;
            ctx.emitExeExplicit = true;
        }
        else if (option == "--emit-asm") {
            ctx.emitExe = false;
            ctx.emitAsmExplicit = true;
        }
        else if (option == "--library") {
            ctx.libraryOnly = true;
        }
        else if (option.rfind("--link-object=", 0) == 0) {
            const string path = option.substr(string("--link-object=").size());
            if (path.empty()) {
                cout << "Option --link-object requires an object-file path.\n";
                return 1;
            }
            ctx.linkObjectPaths.push_back(path);
        }
        else if (option.rfind("--link-source=", 0) == 0) {
            const string path = option.substr(string("--link-source=").size());
            if (path.empty()) {
                cout << "Option --link-source requires a CITU source path.\n";
                return 1;
            }
            ctx.linkSourcePaths.push_back(path);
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
                 << "'. Use parser/optimization flags, --link-source, --link-object, "
                 << "--emit-exe, --emit-asm, or --library.\n";
            return 1;
        }
    }

    if (ctx.emitExeExplicit && ctx.emitAsmExplicit) {
        cout << "--emit-exe and --emit-asm cannot be used together.\n";
        return 1;
    }
    if (ctx.libraryOnly && (ctx.emitExeExplicit || ctx.emitAsmExplicit ||
        !ctx.linkObjectPaths.empty() ||
        !ctx.linkSourcePaths.empty())) {
        cout << "--library cannot be combined with executable generation or linked inputs.\n";
        return 1;
    }
    if (!ctx.libraryOnly && !ctx.emitExe &&
        (!ctx.linkObjectPaths.empty() || !ctx.linkSourcePaths.empty())) {
        cout << "Linked inputs require executable generation; remove --emit-asm.\n";
        return 1;
    }

    cout << "Parser mode: " << (ctx.parserMode == ParserMode::LL1 ? "LL(1)" : "SLR(1)") << "\n";

    bool ok = true;
    for (const string& librarySource : ctx.linkSourcePaths) {
        PipelineContext library;
        library.sourcePath = librarySource;
        library.grammarPath = ctx.grammarPath;
        library.parserMode = ctx.parserMode;
        library.optimizationLevel = ctx.optimizationLevel;
        library.libraryOnly = true;
        library.emitExe = false;
        cout << "\nCompiling linked CITU source: " << librarySource << "\n";
        if (!runPipeline(library)) {
            ok = false;
            break;
        }
        ctx.linkObjectPaths.push_back(
            CODEGEN_OUT_DIR + "/" + baseNameNoExt(librarySource) + ".obj");
    }
    if (ok) ok = runPipeline(ctx);

    if (ok) {
        return 0;
    }
    else {
        return 1;
    }
}
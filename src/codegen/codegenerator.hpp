#ifndef CODEGENERATOR_HPP
#define CODEGENERATOR_HPP

#include "ast.hpp"
#include "operand.hpp"
#include "asmemitter.hpp"
#include "codegensymboltable.hpp"
#include <string>
#include <vector>
#include <map>

using namespace std;

struct OptimizationReport;
struct CTP2AnalysisReport;

struct FuncSig {
    vector<CGType> paramTypes;
    CGType retType = CGType::Void;
};

class CodeGenerator {
public:
    string generate(Node* root, int optimizationLevel = 2,
        OptimizationReport* ctp1Report = nullptr,
        CTP2AnalysisReport* ctp2Report = nullptr,
        bool emitMain = true);

private:
    AsmEmitter emitter_;
    CodeGenSymbolTable symtab_;
    map<string, StructLayout> structLayouts_;
    map<string, FuncSig> funcSigs_;
    map<string, string> fmtLabels_;

    int labelCounter_ = 0;
    int stringCounter_ = 0;
    int stackDepth_ = 0;
    string currentRetLabel_;
    vector<pair<string, string>> loopLabels_;

    string newLabel(const string& prefix);
    string newStringLabel();
    string roundUp8(int n) const;
    int roundUp8i(int n) const;

    CGType cgTypeFromStr(const string& s) const;
    int sizeOfType(CGType t, const string& structName) const;
    int sizeOfVarDecl(const Node* n) const;
    int sumLocalDecls(const Node* n) const;

    void layoutStruct(Node* structDecl);
    void registerFuncSig(Node* funcDecl);

    void declareGlobalSymbol(Node* varDecl);
    Node* findInitExpr(Node* varDecl, bool isArray) const;

    void genFunction(Node* funcDecl);
    void genMain(const vector<Node*>& topLevelItems);
    void genTopLevelInitsAndStmts(const vector<Node*>& items, int& frameCursor);

    void genStmt(Node* n, int& frameCursor);
    void genBlock(Node* n, int& frameCursor);
    void genVarDecl(Node* n, int& frameCursor);
    void genIf(Node* n, int& frameCursor);
    void genWhile(Node* n, int& frameCursor);
    void genFor(Node* n, int& frameCursor);
    void genReturn(Node* n);
    void genBreakContinue(Node* n);
    void genPrint(Node* n);
    void genRead(Node* n);

    void genExpr(Node* n);
    void genLiteral(Node* n);
    void genIdentifierValue(Node* n);
    void genAssign(Node* n);
    void genBinaryOp(Node* n);
    void genUnaryOp(Node* n);
    void genCall(Node* n);
    void genIncDec(Node* n);
    bool mayClobberRbx(const Node* n) const;

    Operand computeAddress(Node* target);

    void pushResult(bool isFloat);
    void popLeftInto(bool isFloat);

    string fmtLabelFor(const string& text);
    string stripOuterQuotes(const string& s) const;
    int charLiteralToAscii(const string& raw) const;

    void alignedCallBegin(bool& padded);
    void alignedCallEnd(bool padded);
};

#endif
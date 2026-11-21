#ifndef SEMANTIC_HPP
#define SEMANTIC_HPP

#include <iostream>
#include <map>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "ast.hpp"

using namespace std;

enum class Type{

    Int, 
    Float,
    Bool,
    Char,
    String,
    Void,
    Struct,
    Error
};

enum class SymbolKind{

    Variable,
    Parameter,
    Function
};

struct SemSymbol{

    string name;
    SymbolKind kind = SymbolKind::Variable;
    Type type = Type::Error;
    int decLine = 0;
    int scopeLvl = 0;
    vector<Type> paramTypes;

    bool isArray = false;     // CITU: `TYPE id [ num ] ;`
    string structName;        // set when type == Type::Struct

    int arraySize = -1;
};

struct StructInfo{

    int decLine = 0;
    vector<pair<string, Type>> fields;
};

class SymbolTable{

public:

    SymbolTable();

    void enterScope();
    void exitScope();
    int depth() const;

    bool declare(const SemSymbol& sym);
    const SemSymbol* lookup(const string& name) const;
    const SemSymbol* lookupCurrent(const string& name) const;


private:

    vector<unordered_map<string,SemSymbol>> scopes_;
};

struct SemanticError{
    int line;
    string msg;
};


class SemanticAnalyzer{

public:

    void analyze(Node* root);

    bool hasErrors() const;
    const vector<SemanticError>& errors() const;
    void printErrors(ostream& os) const;

private:

    SymbolTable symbols_;
    map<string, StructInfo> structs_;
    vector<SemanticError> errors_;
    Type currentReturnType_ = Type::Void;
    bool insideFunc_ = false;
    int loopDepth_ = 0;

    void error(const Node* n, const std::string& msg);  
    void annotate(Node* n, Type t, const std::string& note = "");

    void visitProgram(Node* n);
    void registerFunction(Node* n);       
    void visitFuncDecl(Node* n);           
    void visitVarDecl(Node* n);
    void visitStructDecl(Node* n);         // CITU: dhacha id shuru FIELDS khatam ;

    void visitStmt(Node* n);               
    void visitBlock(Node* n, bool newScope = true);
    void visitIf(Node* n);
    void visitWhile(Node* n);
    // void visitDoWhile(Node* n);            // CITU: karo BLOCK jabtak ( CON ) ;
    void visitFor(Node* n);
    void visitReturn(Node* n);
    void visitBreakContinue(Node* n);
    void visitExprStmt(Node* n);
    void visitPrint(Node* n);              // CITU: likho EXP ;
    void visitRead(Node* n);               // CITU: padho id ;

    Type visitExpr(Node* n);               
    Type visitLiteral(Node* n);
    Type visitIdentifier(Node* n);
    Type visitAssign(Node* n);
    Type visitBinaryOp(Node* n);
    Type visitUnaryOp(Node* n);
    Type visitCall(Node* n);
    Type visitIndex(Node* n);              // CITU: id [ EXP ]
    Type visitIncDec(Node* n);             // CITU: id ++ | id --
    Type visitMember(Node* n);             // CITU: id . id

    void checkCondition(Node* cond, const std::string& what);

    void annotateStruct(Node* n, const string& structName, const string& note = "");
    string structNameOf(const Node* t) const;


};

string typeToString(Type t);
Type stringToType(const string& s);
bool isNumeric(Type t);
bool isAssignable(Type target, Type src);
bool isLogicalOp(const string& op);
bool isLogicalNot(const string& op);


#endif
#include "semantic.hpp"
#include <cstdlib>

string typeToString(Type t) {
    string result;

    if (t == Type::Int) {
        result = "int";
    }
    else if (t == Type::Float) {
        result = "float";
    }
    else if (t == Type::Bool) {
        result = "bool";
    }
    else if (t == Type::Char) {
        result = "char";
    }
    else if (t == Type::String) {
        result = "string";
    }
    else if (t == Type::Void) {
        result = "void";
    }
    else if (t == Type::Struct) {
        result = "struct";
    }
    else {
        result = "<error>";
    }

    return result;
}

Type stringToType(const string& s) {
    Type result;

    if (s == "int") {
        result = Type::Int;
    }
    else if (s == "float") {
        result = Type::Float;
    }
    else if (s == "bool") {
        result = Type::Bool;
    }
    else if (s == "char") {
        result = Type::Char;
    }
    else if (s == "string") {
        result = Type::String;
    }
    else if (s == "void") {
        result = Type::Void;
    }
    else {
        result = Type::Error;
    }

    return result;
}

bool isNumeric(Type t) {
    return t == Type::Int || t == Type::Float;
}

bool isAssignable(Type target, Type src) {
    bool result;

    if (target == Type::Error || src == Type::Error) {
        result = true;
    }
    else if (target == src) {
        result = true;
    }
    else if (target == Type::Float && src == Type::Int) {
        result = true;
    }
    else {
        result = false;
    }

    return result;
}

bool isLogicalOp(const string& op) {
    return op == "aur" || op == "&&" || op == "ya" || op == "||";
}

bool isLogicalNot(const string& op) {
    return op == "nahi" || op == "!";
}

SymbolTable::SymbolTable() {
    scopes_.emplace_back();
}

void SymbolTable::enterScope() {
    scopes_.emplace_back();
}

void SymbolTable::exitScope() {
    if (scopes_.size() > 1) {
        scopes_.pop_back();
    }
}

int SymbolTable::depth() const {
    return static_cast<int>(scopes_.size()) - 1;
}

bool SymbolTable::declare(const SemSymbol& sym) {
    bool result;
    auto& current = scopes_.back();

    if (current.find(sym.name) != current.end()) {
        result = false;
    }
    else {
        SemSymbol copy = sym;
        copy.scopeLvl = depth();
        current[copy.name] = copy;
        result = true;
    }

    return result;
}

const SemSymbol* SymbolTable::lookup(const string& name) const {
    const SemSymbol* result = nullptr;

    for (int i = static_cast<int>(scopes_.size()) - 1; i >= 0; i--) {
        auto it = scopes_[i].find(name);

        if (it != scopes_[i].end()) {
            result = &it->second;
            break;
        }
    }

    return result;
}

const SemSymbol* SymbolTable::lookupCurrent(const string& name) const {
    const SemSymbol* result = nullptr;
    auto it = scopes_.back().find(name);

    if (it != scopes_.back().end()) {
        result = &it->second;
    }

    return result;
}

static bool alwaysReturns(const Node* n) {
    bool result;

    if (n == nullptr) {
        result = false;
    }
    else if (n->kind == "Return") {
        result = true;
    }
    else if (n->kind == "Block") {
        result = false;

        for (const auto& c : n->children) {
            if (alwaysReturns(c.get())) {
                result = true;
                break;
            }
        }
    }
    else if (n->kind == "If") {
        if (n->children.size() == 3) {
            result = alwaysReturns(n->child(1)) && alwaysReturns(n->child(2));
        } else {
            result = false;
        }
    }
    else {
        result = false;
    }

    return result;
}

// Printable name of an assignment target: "x", or "p.x" for a member access.
static string targetName(const Node* t) {
    string result;

    if (t == nullptr) {
        result = "";
    }
    else if (t->kind == "Member" && t->child(0) != nullptr) {
        result = t->child(0)->attr("name") + "." + t->attr("field");
    }
    else {
        result = t->attr("name");
    }

    return result;
}

bool SemanticAnalyzer::hasErrors() const {
    return !errors_.empty();
}

const vector<SemanticError>& SemanticAnalyzer::errors() const {
    return errors_;
}

void SemanticAnalyzer::printErrors(ostream& os) const {
    for (const auto& e : errors_) {
        os << "Semantic error (line " << e.line << "): " << e.msg << "\n";
    }
    os << errors_.size() << " error(s) found.\n";
}

void SemanticAnalyzer::error(const Node* n, const string& msg) {
    errors_.push_back({n->line, msg});
}

void SemanticAnalyzer::annotate(Node* n, Type t, const string& note) {
    n->type = typeToString(t);

    if (!note.empty()) {
        n->note = note;
    }
}

// Same as annotate(), but also stamps the concrete struct type name as a
// first-class, machine-readable attribute (n->attrs["structType"]) rather
// than leaving it recoverable only from free-text `note` prose. This is
// what a later stage (codegen, or any other tool reading the serialized
// typed AST) should read to resolve "which struct" -- not n->type, which
// for every struct-typed node is just the generic literal word "struct".
void SemanticAnalyzer::annotateStruct(Node* n, const string& structName, const string& note) {
    annotate(n, Type::Struct, note);
    n->attrs["structType"] = structName;
}

// Resolves the concrete struct type name of an assignment target/value,
// when it's a bare struct-typed identifier. Returns "" for anything else
// (Index/Member targets can never be struct-typed, since the grammar does
// not allow struct-typed array elements or struct fields). Used only as
// defensive hardening in visitAssign() -- see the comment there.
string SemanticAnalyzer::structNameOf(const Node* t) const {
    string result;

    if (t != nullptr && t->kind == "Identifier") {
        const SemSymbol* sym = symbols_.lookup(t->attr("name"));

        if (sym != nullptr) {
            result = sym->structName;
        }
    }

    return result;
}

void SemanticAnalyzer::analyze(Node* root) {
    errors_.clear();
    structs_.clear();
    currentReturnType_ = Type::Void;
    insideFunc_ = false;
    loopDepth_ = 0;

    if (root != nullptr) {
        if (root->kind != "Program") {
            error(root, "root node must be 'Program', found '" + root->kind + "'");
            annotate(root, Type::Error, "ERROR: bad root");
        }
        else {
            visitProgram(root);
        }
    }
}

void SemanticAnalyzer::visitProgram(Node* n) {
    annotate(n, Type::Void, "program");

    for (auto& c : n->children) {
        if (c->kind == "FuncDecl") {
            registerFunction(c.get());
        }
    }

    for (auto& c : n->children) {
        if (c->kind == "FuncDecl") {
            visitFuncDecl(c.get());
        }
        else {
            visitStmt(c.get());
        }
    }
}

void SemanticAnalyzer::registerFunction(Node* n) {
    string name = n->attr("name");
    Type ret = stringToType(n->attr("type"));

    if (name.empty()) {
        error(n, "function declaration without a name");
        annotate(n, Type::Error, "ERROR: unnamed function");
    }
    else {
        if (ret == Type::Error) {
            error(n, "unknown return type '" + n->attr("type") + "' for function '" + name + "'");
        }

        SemSymbol sym;
        sym.name = name;
        sym.kind = SymbolKind::Function;
        sym.type = ret;
        sym.decLine = n->line;

        string sig = "(";
        bool first = true;

        for (const auto& c : n->children) {
            if (c->kind == "Param") {
                Type pt = stringToType(c->attr("type"));
                sym.paramTypes.push_back(pt);

                if (!first) {
                    sig += ", ";
                }
                first = false;
                sig += typeToString(pt);
            }
        }

        sig += ")";

        if (!symbols_.declare(sym)) {
            const SemSymbol* prev = symbols_.lookupCurrent(name);
            error(n, "redeclaration of '" + name + "' (first declared at line " + to_string(prev->decLine) + ")");
            annotate(n, ret, "ERROR: redeclaration");
        }
        else {
            annotate(n, ret, "function " + sig + " -> " + typeToString(ret));
        }
    }
}

void SemanticAnalyzer::visitFuncDecl(Node* n) {
    string name = n->attr("name");
    Type ret = stringToType(n->attr("type"));

    currentReturnType_ = ret;
    insideFunc_ = true;
    loopDepth_ = 0;

    symbols_.enterScope();

    for (auto& c : n->children) {
        if (c->kind == "Param") {
            Type pt = stringToType(c->attr("type"));

            if (pt == Type::Error) {
                error(c.get(), "unknown type '" + c->attr("type") + "' for parameter '" + c->attr("name") + "'");
            }
            else if (pt == Type::Void) {
                error(c.get(), "parameter '" + c->attr("name") + "' cannot be void");
                pt = Type::Error;
            }

            SemSymbol p;
            p.name = c->attr("name");
            p.kind = SymbolKind::Parameter;
            p.type = pt;
            p.decLine = c->line;

            if (!symbols_.declare(p)) {
                error(c.get(), "duplicate parameter '" + p.name + "'");
                annotate(c.get(), pt, "ERROR: duplicate parameter");
            }
            else {
                annotate(c.get(), pt, "parameter");
            }
        }
    }

    Node* body = nullptr;

    for (auto& c : n->children) {
        if (c->kind == "Block") {
            body = c.get();
        }
    }

    if (body == nullptr) {
        if (n->attr("prototype") != "yes") {
            error(n, "function '" + name + "' has no body");
        }
    }
    else {
        visitBlock(body, false);

        if (ret != Type::Void && ret != Type::Error && !alwaysReturns(body)) {
            error(n, "function '" + name + "' may reach the end without returning a value");
        }
    }

    symbols_.exitScope();
    insideFunc_ = false;
}

void SemanticAnalyzer::visitStructDecl(Node* n) {
    string name = n->attr("name");
    StructInfo info;
    info.decLine = n->line;

    bool dup = false;

    if (name.empty()) {
        error(n, "struct declaration without a name");
        annotate(n, Type::Error, "ERROR: unnamed struct");
        dup = true;     // do not register
    }
    else if (structs_.find(name) != structs_.end()) {
        error(n, "redeclaration of struct '" + name + "' (first declared at line " + to_string(structs_[name].decLine) + ")");
        annotate(n, Type::Error, "ERROR: redeclaration");
        dup = true;
    }
    else {
        annotateStruct(n, name, "struct '" + name + "' (" + to_string(n->children.size()) + " field(s))");
    }

    for (auto& c : n->children) {
        string fname = c->attr("name");
        Type ft = stringToType(c->attr("type"));

        if (ft == Type::Error) {
            error(c.get(), "unknown type '" + c->attr("type") + "' for field '" + fname + "'");
        }
        else if (ft == Type::Void) {
            error(c.get(), "field '" + fname + "' cannot have type void");
            ft = Type::Error;
        }

        bool dupField = false;

        for (const auto& f : info.fields) {
            if (f.first == fname) {
                dupField = true;
                break;
            }
        }

        if (dupField) {
            error(c.get(), "duplicate field '" + fname + "' in struct '" + name + "'");
            annotate(c.get(), ft, "ERROR: duplicate field");
        }
        else {
            info.fields.push_back({fname, ft});
            annotate(c.get(), ft, "field of struct '" + name + "'");
        }
    }

    if (!dup) {
        structs_[name] = info;
    }
}

void SemanticAnalyzer::visitVarDecl(Node* n) {
    string name = n->attr("name");
    bool isStruct = (n->attr("type") == "struct");
    string structName = n->attr("struct");
    Type declared = isStruct ? Type::Struct : stringToType(n->attr("type"));
    bool isArray = (n->attr("array") == "yes" || n->attr("array") == "true");
    int arraySize = -1;

    if (name.empty()) {
        error(n, "variable declaration without a name");
    }

    if (isStruct) {
        if (structs_.find(structName) == structs_.end()) {
            error(n, "unknown struct type '" + structName + "' for variable '" + name + "'");
            declared = Type::Error;
        }

        if (isArray) {
            error(n, "arrays of structs are not supported ('" + name + "')");
            isArray = false;
        }
    }
    else if (declared == Type::Error) {
        error(n, "unknown type '" + n->attr("type") + "' for variable '" + name + "'");
    }
    else if (declared == Type::Void) {
        error(n, "variable '" + name + "' cannot have type void");
        declared = Type::Error;
    }

    if (isArray) {
        if (n->child(0) != nullptr) {
            if (n->child(0)->kind != "IntLit") {
                error(n->child(0), "array size must be an integer literal");
            }
            else {
                // Recorded for later stages (codegen) so the declared
                // element count doesn't have to be re-parsed out of the
                // AST a second time; -1 (unset) if absent or invalid.
                arraySize = atoi(n->child(0)->attr("value").c_str());
            }
        }
    }
    else if (n->child(0) != nullptr) {
        Type init = visitExpr(n->child(0));

        if (isStruct) {
            error(n, "struct variable '" + name + "' cannot have an initializer");
        }
        else if (!isAssignable(declared, init)) {
            error(n, "cannot initialize '" + name + "' of type " + typeToString(declared) + " with a value of type " + typeToString(init));
        }
    }

    SemSymbol sym;
    sym.name = name;
    sym.kind = SymbolKind::Variable;
    sym.type = declared;
    sym.decLine = n->line;
    sym.isArray = isArray;
    sym.arraySize = arraySize;
    sym.structName = structName;

    if (!symbols_.declare(sym)) {
        const SemSymbol* prev = symbols_.lookupCurrent(name);
        error(n, "redeclaration of '" + name + "' (first declared at line " + to_string(prev->decLine) + ")");
        annotate(n, declared, "ERROR: redeclaration");
    }
    else {
        string scopeNote;

        if (symbols_.depth() == 0) {
            scopeNote = "global variable";
        }
        else {
            scopeNote = "local variable (scope level " + to_string(symbols_.depth()) + ")";
        }

        if (isArray) {
            scopeNote += " (array)";
        }

        if (isStruct) {
            scopeNote += " (struct " + structName + ")";
        }

        if (declared == Type::Struct) {
            annotateStruct(n, structName, scopeNote);
        }
        else {
            annotate(n, declared, scopeNote);
        }
    }
}

void SemanticAnalyzer::visitStmt(Node* n) {
    if (n != nullptr) {
        const string& k = n->kind;

        if (k == "VarDecl") {
            visitVarDecl(n);
        }
        else if (k == "StructDecl") {
            visitStructDecl(n);
        }
        else if (k == "Block") {
            visitBlock(n, true);
        }
        else if (k == "If") {
            visitIf(n);
        }
        else if (k == "While") {
            visitWhile(n);
        }
        // else if (k == "DoWhile") {
        //     visitDoWhile(n);
        // }
        else if (k == "For") {
            visitFor(n);
        }
        else if (k == "Return") {
            visitReturn(n);
        }
        else if (k == "Break" || k == "Continue") {
            visitBreakContinue(n);
        }
        else if (k == "ExprStmt") {
            visitExprStmt(n);
        }
        else if (k == "Print") {
            visitPrint(n);
        }
        else if (k == "Read") {
            visitRead(n);
        }
        else if (k == "Assign" || k == "Call" || k == "IncDec") {
            visitExpr(n);
        }
        else if (k == "Empty") {
            annotate(n, Type::Void, "empty statement");
        }
        else {
            error(n, "unknown or misplaced statement '" + k + "'");
            annotate(n, Type::Error, "ERROR: unknown statement");
        }
    }
}

void SemanticAnalyzer::visitBlock(Node* n, bool newScope) {
    annotate(n, Type::Void, "block");

    if (newScope) {
        symbols_.enterScope();
    }

    for (auto& c : n->children) {
        visitStmt(c.get());
    }

    if (newScope) {
        symbols_.exitScope();
    }
}

void SemanticAnalyzer::checkCondition(Node* cond, const string& what) {
    if (cond != nullptr) {
        Type t = visitExpr(cond);

        if (t != Type::Bool && t != Type::Error) {
            error(cond, what + " condition must be bool, found " + typeToString(t));
        }
    }
}

void SemanticAnalyzer::visitIf(Node* n) {
    annotate(n, Type::Void, "if statement");

    if (n->children.size() < 2 || n->children.size() > 3) {
        error(n, "'If' needs a condition, a then-branch and an optional else-branch");
    }
    else {
        checkCondition(n->child(0), "if");
        visitStmt(n->child(1));

        if (n->child(2) != nullptr) {
            visitStmt(n->child(2));
        }
    }
}

void SemanticAnalyzer::visitWhile(Node* n) {
    annotate(n, Type::Void, "while loop");

    if (n->children.size() != 2) {
        error(n, "'While' needs a condition and a body");
    }
    else {
        checkCondition(n->child(0), "while");

        loopDepth_++;
        visitStmt(n->child(1));
        loopDepth_--;
    }
}

// void SemanticAnalyzer::visitDoWhile(Node* n) {
//     annotate(n, Type::Void, "do-while loop");

//     if (n->children.size() != 2) {
//         error(n, "'DoWhile' needs a body and a condition");
//     }
//     else {
//         loopDepth_++;
//         visitStmt(n->child(0));
//         loopDepth_--;

//         checkCondition(n->child(1), "do-while");
//     }
// }

void SemanticAnalyzer::visitFor(Node* n) {
    annotate(n, Type::Void, "for loop");

    if (n->children.size() != 4) {
        error(n, "'For' needs init, condition, update and body");
    }
    else {
        symbols_.enterScope();

        Node* init = n->child(0);

        if (init->kind == "VarDecl") {
            visitVarDecl(init);
        }
        else if (init->kind == "Empty") {
            annotate(init, Type::Void, "empty");
        }
        else {
            visitExpr(init);
        }

        checkCondition(n->child(1), "for");

        Node* update = n->child(2);

        if (update->kind == "Empty") {
            annotate(update, Type::Void, "empty");
        }
        else {
            visitExpr(update);
        }

        loopDepth_++;
        visitStmt(n->child(3));
        loopDepth_--;

        symbols_.exitScope();
    }
}

void SemanticAnalyzer::visitReturn(Node* n) {
    if (!insideFunc_) {
        error(n, "'return' outside of a function");
        annotate(n, Type::Error, "ERROR: return outside function");
    }
    else {
        Node* value = n->child(0);

        if (value == nullptr) {
            annotate(n, Type::Void, "return");

            if (currentReturnType_ != Type::Void && currentReturnType_ != Type::Error) {
                error(n, "non-void function must return a value of type " + typeToString(currentReturnType_));
            }
        }
        else {
            Type t = visitExpr(value);
            annotate(n, t, "return");

            if (currentReturnType_ == Type::Void) {
                error(n, "void function cannot return a value");
            }
            else if (!isAssignable(currentReturnType_, t)) {
                error(n, "return type mismatch: expected " + typeToString(currentReturnType_) + ", found " + typeToString(t));
            }
        }
    }
}

void SemanticAnalyzer::visitBreakContinue(Node* n) {
    string note;

    if (n->kind == "Break") {
        note = "break";
    }
    else {
        note = "continue";
    }

    annotate(n, Type::Void, note);

    if (loopDepth_ == 0) {
        error(n, "'" + n->kind + "' used outside of a loop");
    }
}

void SemanticAnalyzer::visitExprStmt(Node* n) {
    annotate(n, Type::Void, "expression statement");

    if (n->child(0) == nullptr) {
        error(n, "'ExprStmt' needs an expression");
    }
    else {
        visitExpr(n->child(0));
    }
}

void SemanticAnalyzer::visitPrint(Node* n) {
    annotate(n, Type::Void, "print statement");

    if (n->child(0) == nullptr) {
        error(n, "'Print' needs an expression");
    }
    else {
        Type t = visitExpr(n->child(0));

        if (t == Type::Void) {
            error(n->child(0), "cannot print a value of type void");
        }
    }
}

void SemanticAnalyzer::visitRead(Node* n) {
    annotate(n, Type::Void, "read statement");

    Node* target = n->child(0);

    if (target == nullptr || target->kind != "Identifier") {
        error(n, "'padho' requires a variable as its target");
    }
    else {
        string name = target->attr("name");
        const SemSymbol* sym = symbols_.lookup(name);

        if (sym == nullptr) {
            error(target, "use of undeclared identifier '" + name + "'");
            annotate(target, Type::Error, "ERROR: undeclared");
        }
        else if (sym->kind == SymbolKind::Function) {
            error(target, "'" + name + "' is a function, not a readable variable");
            annotate(target, Type::Error, "ERROR: function used as read target");
        }
        else if (sym->type == Type::Struct) {
            error(target, "cannot read into struct variable '" + name + "' as a whole; read into a field instead");
            annotate(target, Type::Error, "ERROR: struct used as read target");
        }
        else {
            annotate(target, sym->type, "read target (declared line " + to_string(sym->decLine) + ")");
        }
    }
}

Type SemanticAnalyzer::visitExpr(Node* n) {
    Type result;

    if (n == nullptr) {
        result = Type::Error;
    }
    else {
        const string& k = n->kind;

        if (k == "IntLit" || k == "FloatLit" || k == "BoolLit" || k == "CharLit" || k == "StringLit") {
            result = visitLiteral(n);
        }
        else if (k == "Identifier") {
            result = visitIdentifier(n);
        }
        else if (k == "Assign") {
            result = visitAssign(n);
        }
        else if (k == "BinaryOp") {
            result = visitBinaryOp(n);
        }
        else if (k == "UnaryOp") {
            result = visitUnaryOp(n);
        }
        else if (k == "Call") {
            result = visitCall(n);
        }
        else if (k == "Index") {
            result = visitIndex(n);
        }
        else if (k == "Member") {
            result = visitMember(n);
        }
        else if (k == "IncDec") {
            result = visitIncDec(n);
        }
        else {
            error(n, "'" + k + "' is not a valid expression");
            annotate(n, Type::Error, "ERROR: not an expression");
            result = Type::Error;
        }
    }

    return result;
}

Type SemanticAnalyzer::visitLiteral(Node* n) {
    const string& k = n->kind;
    Type t;

    if (k == "IntLit") {
        t = Type::Int;
    }
    else if (k == "FloatLit") {
        t = Type::Float;
    }
    else if (k == "BoolLit") {
        t = Type::Bool;
    }
    else if (k == "CharLit") {
        t = Type::Char;
    }
    else if (k == "StringLit") {
        t = Type::String;
    }
    else {
        t = Type::Error;
    }

    annotate(n, t, "literal");
    return t;
}

Type SemanticAnalyzer::visitIdentifier(Node* n) {
    string name = n->attr("name");
    const SemSymbol* sym = symbols_.lookup(name);
    Type result;

    if (sym == nullptr) {
        error(n, "use of undeclared identifier '" + name + "'");
        annotate(n, Type::Error, "ERROR: undeclared");
        result = Type::Error;
    }
    else if (sym->kind == SymbolKind::Function) {
        error(n, "function '" + name + "' cannot be used as a value");
        annotate(n, Type::Error, "ERROR: function used as value");
        result = Type::Error;
    }
    else if (sym->type == Type::Struct) {
        error(n, "struct variable '" + name + "' must be accessed through a field (e.g. " + name + ".field)");
        annotate(n, Type::Error, "ERROR: struct used as value");
        result = Type::Error;
    }
    else if (sym->isArray) {
        error(n, "array '" + name + "' must be indexed with '[...]' to be used as a value");
        annotate(n, Type::Error, "ERROR: array used without index");
        result = Type::Error;
    }
    else {
        string kindStr;

        if (sym->kind == SymbolKind::Parameter) {
            kindStr = "parameter";
        }
        else {
            kindStr = "variable";
        }

        annotate(n, sym->type, kindStr + " '" + name + "' (declared line " + to_string(sym->decLine) + ", scope level " + to_string(sym->scopeLvl) + ")");
        result = sym->type;
    }

    return result;
}

Type SemanticAnalyzer::visitIndex(Node* n) {
    Type result;

    if (n->children.size() != 2) {
        error(n, "'Index' needs a target and an index expression");
        annotate(n, Type::Error, "ERROR: malformed index");
        result = Type::Error;
    }
    else {
        Node* target = n->child(0);
        Node* idx = n->child(1);

        if (target->kind != "Identifier") {
            error(target, "only an array variable can be indexed");
            visitExpr(idx);
            annotate(n, Type::Error, "ERROR: bad index target");
            result = Type::Error;
        }
        else {
            string name = target->attr("name");
            const SemSymbol* sym = symbols_.lookup(name);
            Type idxType = visitExpr(idx);

            if (idxType != Type::Int && idxType != Type::Error) {
                error(idx, "array index must be int, found " + typeToString(idxType));
            }

            if (sym == nullptr) {
                error(target, "use of undeclared identifier '" + name + "'");
                annotate(target, Type::Error, "ERROR: undeclared");
                annotate(n, Type::Error, "ERROR: undeclared array");
                result = Type::Error;
            }
            else if (!sym->isArray) {
                error(target, "'" + name + "' is not an array");
                annotate(target, sym->type, "non-array indexed");
                annotate(n, Type::Error, "ERROR: indexing a non-array");
                result = Type::Error;
            }
            else {
                annotate(target, sym->type, "array '" + name + "' (declared line " + to_string(sym->decLine) + ")");
                annotate(n, sym->type, "array index");
                result = sym->type;
            }
        }
    }

    return result;
}

Type SemanticAnalyzer::visitMember(Node* n) {
    Type result = Type::Error;
    Node* target = n->child(0);
    string field = n->attr("field");

    if (target == nullptr || target->kind != "Identifier") {
        error(n, "'.' can only be applied to a struct variable");
        annotate(n, Type::Error, "ERROR: bad member target");
    }
    else {
        string name = target->attr("name");
        const SemSymbol* sym = symbols_.lookup(name);

        if (sym == nullptr) {
            error(target, "use of undeclared identifier '" + name + "'");
            annotate(target, Type::Error, "ERROR: undeclared");
            annotate(n, Type::Error, "ERROR: undeclared struct variable");
        }
        else if (sym->kind == SymbolKind::Function) {
            error(target, "'" + name + "' is a function, not a struct variable");
            annotate(target, Type::Error, "ERROR: function used as struct");
            annotate(n, Type::Error, "ERROR: member access on function");
        }
        else if (sym->type != Type::Struct) {
            error(target, "'" + name + "' is not a struct");
            annotate(target, sym->type, "non-struct accessed with '.'");
            annotate(n, Type::Error, "ERROR: member access on non-struct");
        }
        else {
            annotateStruct(target, sym->structName, "struct variable '" + name + "' (struct " + sym->structName + ", declared line " + to_string(sym->decLine) + ")");

            auto it = structs_.find(sym->structName);

            if (it == structs_.end()) {
                annotate(n, Type::Error, "ERROR: unknown struct");
            }
            else {
                bool found = false;

                for (const auto& f : it->second.fields) {
                    if (f.first == field) {
                        result = f.second;
                        found = true;
                        break;
                    }
                }

                if (!found) {
                    error(n, "struct '" + sym->structName + "' has no field '" + field + "'");
                    annotate(n, Type::Error, "ERROR: no such field");
                }
                else {
                    annotate(n, result, "member '" + field + "' of struct '" + sym->structName + "'");
                }
            }
        }
    }

    return result;
}

Type SemanticAnalyzer::visitIncDec(Node* n) {
    string op = n->attr("op");
    Node* target = n->child(0);
    Type result;

    if (target == nullptr || target->kind != "Identifier") {
        error(n, "'" + op + "' can only be applied to a variable");
        annotate(n, Type::Error, "ERROR: bad increment/decrement target");
        result = Type::Error;
    }
    else {
        Type t = visitIdentifier(target);

        if (t == Type::Error) {
            annotate(n, Type::Error, "operator " + op);
            result = Type::Error;
        }
        else if (!isNumeric(t)) {
            error(n, "operator '" + op + "' cannot be applied to " + typeToString(t));
            annotate(n, Type::Error, "ERROR: invalid operand type");
            result = Type::Error;
        }
        else {
            annotate(n, t, "operator " + op);
            result = t;
        }
    }

    return result;
}

Type SemanticAnalyzer::visitAssign(Node* n) {
    Type result;

    if (n->children.size() != 2) {
        error(n, "'Assign' needs a target and a value");
        annotate(n, Type::Error, "ERROR: malformed assignment");
        result = Type::Error;
    }
    else {
        string op = n->attr("op", "=");
        Node* target = n->child(0);
        Node* value = n->child(1);

        Type tt;
        bool targetOk = true;

        if (target->kind == "Identifier") {
            tt = visitIdentifier(target);
        }
        else if (target->kind == "Index") {
            tt = visitIndex(target);
        }
        else if (target->kind == "Member") {
            tt = visitMember(target);
        }
        else {
            error(target, "left side of assignment must be a variable, an array element or a struct field");
            visitExpr(target);
            visitExpr(value);
            annotate(n, Type::Error, "ERROR: bad assignment target");
            tt = Type::Error;
            targetOk = false;
        }

        if (!targetOk) {
            result = Type::Error;
        }
        else {
            Type vt = visitExpr(value);
            string tname = targetName(target);

            if (tt == Type::Error || vt == Type::Error) {
                annotate(n, Type::Error, "assignment");
                result = Type::Error;
            }
            else if (op == "+=" || op == "-=") {
                if (!isNumeric(tt) || !isNumeric(vt)) {
                    error(n, "operator '" + op + "' cannot be applied to " + typeToString(tt) + " and " + typeToString(vt));
                    annotate(n, Type::Error, "ERROR: invalid operand types for compound assignment");
                    result = Type::Error;
                }
                else {
                    Type combined;

                    if (tt == Type::Float || vt == Type::Float) {
                        combined = Type::Float;
                    }
                    else {
                        combined = Type::Int;
                    }

                    if (!isAssignable(tt, combined)) {
                        error(n, "cannot assign result of '" + op + "' (" + typeToString(combined) + ") to '" + tname + "' of type " + typeToString(tt));
                        annotate(n, Type::Error, "ERROR: type mismatch in compound assignment");
                        result = Type::Error;
                    }
                    else {
                        annotate(n, tt, "compound assignment (" + op + ")");
                        result = tt;
                    }
                }
            }
            else if (op != "=") {
                error(n, "unknown assignment operator '" + op + "'");
                annotate(n, Type::Error, "ERROR: unknown assignment operator");
                result = Type::Error;
            }
            // Defensive hardening, not a currently-reachable case: every
            // bare struct-typed Identifier is already rejected outright by
            // visitIdentifier() ("must be accessed through a field"), in
            // both the target and value position, so tt/vt would already
            // be Type::Error by this point for any struct variable used
            // here today. This guard only matters if a later change ever
            // introduces a legitimate whole-struct-copy path that bypasses
            // that blanket rejection -- it ensures struct identity (not
            // just "both are Type::Struct") would still be enforced.
            else if (tt == Type::Struct && vt == Type::Struct &&
                     structNameOf(target) != structNameOf(value)) {
                error(n, "cannot assign '" + structNameOf(value) + "' to '" + tname +
                         "' of struct type '" + structNameOf(target) + "'");
                annotate(n, Type::Error, "ERROR: struct type mismatch in assignment");
                result = Type::Error;
            }
            else if (!isAssignable(tt, vt)) {
                error(n, "cannot assign " + typeToString(vt) + " to '" + tname + "' of type " + typeToString(tt));
                annotate(n, Type::Error, "ERROR: type mismatch in assignment");
                result = Type::Error;
            }
            else {
                if (tt == Type::Float && vt == Type::Int) {
                    annotate(n, tt, "assignment (implicit int -> float)");
                }
                else {
                    annotate(n, tt, "assignment");
                }
                result = tt;
            }
        }
    }

    return result;
}

Type SemanticAnalyzer::visitBinaryOp(Node* n) {
    string op = n->attr("op");
    Type result;

    if (n->children.size() != 2) {
        error(n, "'BinaryOp' needs two operands");
        annotate(n, Type::Error, "ERROR: malformed binary op");
        result = Type::Error;
    }
    else {
        Type l = visitExpr(n->child(0));
        Type r = visitExpr(n->child(1));

        if (l == Type::Error || r == Type::Error) {
            annotate(n, Type::Error, "operator " + op);
            result = Type::Error;
        }
        else {
            Type computed;
            bool ok = false;
            bool unknownOp = false;
            string note = "operator " + op;

            if (op == "+" || op == "-" || op == "*" || op == "/") {
                if (isNumeric(l) && isNumeric(r)) {
                    if (l == Type::Float || r == Type::Float) {
                        computed = Type::Float;
                    }
                    else {
                        computed = Type::Int;
                    }
                    ok = true;

                    if (l != r) {
                        note += " (implicit int -> float)";
                    }
                }
                else if (op == "+" && l == Type::String && r == Type::String) {
                    computed = Type::String;
                    ok = true;
                    note += " (string concatenation)";
                }
            }
            else if (op == "%") {
                if (l == Type::Int && r == Type::Int) {
                    computed = Type::Int;
                    ok = true;
                }
            }
            else if (op == "<" || op == ">" || op == "<=" || op == ">=") {
                if (isNumeric(l) && isNumeric(r)) {
                    computed = Type::Bool;
                    ok = true;
                }
            }
            else if (op == "==" || op == "!=") {
                if (l == r || (isNumeric(l) && isNumeric(r))) {
                    computed = Type::Bool;
                    ok = true;
                }
            }
            else if (isLogicalOp(op)) {
                if (l == Type::Bool && r == Type::Bool) {
                    computed = Type::Bool;
                    ok = true;
                }
            }
            else {
                error(n, "unknown binary operator '" + op + "'");
                annotate(n, Type::Error, "ERROR: unknown operator");
                unknownOp = true;
            }

            if (unknownOp) {
                result = Type::Error;
            }
            else if (!ok) {
                error(n, "operator '" + op + "' cannot be applied to " + typeToString(l) + " and " + typeToString(r));
                annotate(n, Type::Error, "ERROR: invalid operand types");
                result = Type::Error;
            }
            else {
                annotate(n, computed, note);
                result = computed;
            }
        }
    }

    return result;
}

Type SemanticAnalyzer::visitUnaryOp(Node* n) {
    string op = n->attr("op");
    Type result;

    if (n->children.size() != 1) {
        error(n, "'UnaryOp' needs exactly one operand");
        annotate(n, Type::Error, "ERROR: malformed unary op");
        result = Type::Error;
    }
    else {
        Type t = visitExpr(n->child(0));

        if (t == Type::Error) {
            annotate(n, Type::Error, "operator " + op);
            result = Type::Error;
        }
        else if (op == "-") {
            if (isNumeric(t)) {
                annotate(n, t, "operator -");
                result = t;
            }
            else {
                error(n, "operator '" + op + "' cannot be applied to " + typeToString(t));
                annotate(n, Type::Error, "ERROR: invalid operand type");
                result = Type::Error;
            }
        }
        else if (isLogicalNot(op)) {
            if (t == Type::Bool) {
                annotate(n, Type::Bool, "operator " + op);
                result = Type::Bool;
            }
            else {
                error(n, "operator '" + op + "' cannot be applied to " + typeToString(t));
                annotate(n, Type::Error, "ERROR: invalid operand type");
                result = Type::Error;
            }
        }
        else {
            error(n, "unknown unary operator '" + op + "'");
            annotate(n, Type::Error, "ERROR: unknown operator");
            result = Type::Error;
        }
    }

    return result;
}

Type SemanticAnalyzer::visitCall(Node* n) {
    string name = n->attr("name");

    vector<Type> argTypes;

    for (auto& c : n->children) {
        argTypes.push_back(visitExpr(c.get()));
    }

    const SemSymbol* sym = symbols_.lookup(name);
    Type result;

    if (sym == nullptr) {
        error(n, "call to undeclared function '" + name + "'");
        annotate(n, Type::Error, "ERROR: undeclared function");
        result = Type::Error;
    }
    else if (sym->kind != SymbolKind::Function) {
        error(n, "'" + name + "' is not a function");
        annotate(n, Type::Error, "ERROR: not a function");
        result = Type::Error;
    }
    else if (argTypes.size() != sym->paramTypes.size()) {
        error(n, "function '" + name + "' expects " + to_string(sym->paramTypes.size()) + " argument(s), got " + to_string(argTypes.size()));
        annotate(n, sym->type, "ERROR: wrong argument count");
        result = sym->type;
    }
    else {
        bool bad = false;

        for (size_t i = 0; i < argTypes.size(); i++) {
            if (!isAssignable(sym->paramTypes[i], argTypes[i])) {
                error(n->child(i), "argument " + to_string(i + 1) + " of '" + name + "': expected " + typeToString(sym->paramTypes[i]) + ", found " + typeToString(argTypes[i]));
                bad = true;
            }
        }

        if (bad) {
            annotate(n, sym->type, "ERROR: argument type mismatch");
        }
        else {
            annotate(n, sym->type, "call to '" + name + "' (declared line " + to_string(sym->decLine) + ")");
        }

        result = sym->type;
    }

    return result;
}
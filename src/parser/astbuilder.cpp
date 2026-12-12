#include "common.h"
#include "astbuilder.hpp"
#include <stdexcept>

namespace {

size_t pos = 0;

const Token& curTok() {
    static Token eofTok;
    if (pos < tokens.size()) return tokens[pos];
    eofTok.type = "EOF";
    eofTok.lexeme = "$";
    eofTok.line = tokens.empty() ? 0 : tokens.back().line;
    eofTok.term = dollarSym;
    return eofTok;
}

string curName() {
    const Token& t = curTok();
    if (t.term < 0 || t.term >= (int)symbols.size()) return t.lexeme;
    return symbols[t.term].name;
}

int curLine()       { return curTok().line; }
string curLexeme()  { return curTok().lexeme; }
bool at(const string& termName) { return curName() == termName; }
void advance()      { if (pos < tokens.size()) pos++; }

[[noreturn]] void astFail(const string& msg) {
    throw runtime_error("AST build error at token #" + to_string(pos + 1) +
                         " ('" + curLexeme() + "', line " + to_string(curLine()) + "): " + msg);
}

string expectTerm(const string& termName) {
    if (!at(termName))
        astFail("expected '" + termName + "' but found '" + curLexeme() + "'");
    string lex = curLexeme();
    advance();
    return lex;
}

unique_ptr<Node> makeNode(const string& kind, int line) {
    auto n = make_unique<Node>();
    n->kind = kind;
    n->line = line;
    return n;
}

unique_ptr<Node> makeMember(const string& name, int line, const string& field) {
    auto id = makeNode("Identifier", line);
    id->attrs["name"] = name;
    auto m = makeNode("Member", line);
    m->attrs["field"] = field;
    m->children.push_back(std::move(id));
    return m;
}

bool isTypeStart() {
    return at("int") || at("float") || at("char") || at("bool") || at("void");
}

bool isStmtStart() {
    return at("id") || isTypeStart() || at("shuru") || at("nikalo") || at("jari") ||
           at("wapas") || at("likho") || at("padho") || at("agar") || at("jabtak") ||
           at("karo") || at("liye") || at("dhacha");
}

bool isExprStart() {
    return at("id") || at("(") || at("num") || at("-") || at("str") ||
           at("chr") || at("sach") || at("jhoot");
}

bool isOprStart() {
    return at("<") || at(">") || at("<=") || at(">=") || at("==") || at("!=");
}

unique_ptr<Node> parseBlock();
unique_ptr<Node> parseStmt();
unique_ptr<Node> parseIf();
unique_ptr<Node> parseExp();

string parseType() {
    if (at("int"))   { advance(); return "int"; }
    if (at("float")) { advance(); return "float"; }
    if (at("char"))  { advance(); return "char"; }
    if (at("bool"))  { advance(); return "bool"; }
    if (at("void"))  { advance(); return "void"; }
    astFail("expected a type keyword (int/float/char/bool/void)");
}

vector<unique_ptr<Node>> parseArgs() {
    vector<unique_ptr<Node>> args;
    if (!isExprStart()) return args;
    args.push_back(parseExp());
    while (at(",")) { advance(); args.push_back(parseExp()); }
    return args;
}

// F -> id F' | num | str | chr | sach | jhoot | ( EXP ) | - F
unique_ptr<Node> parseF() {
    int line = curLine();

    if (at("id")) {
        string name = curLexeme();
        advance();

        if (at(".")) {
            advance();
            string field = expectTerm("id");
            return makeMember(name, line, field);
        }

        if (at("(")) {
            advance();
            auto args = parseArgs();
            expectTerm(")");
            auto call = makeNode("Call", line);
            call->attrs["name"] = name;
            for (auto& a : args) call->children.push_back(std::move(a));
            return call;
        }
        if (at("[")) {
            advance();
            auto idxExpr = parseExp();
            expectTerm("]");
            auto idNode = makeNode("Identifier", line);
            idNode->attrs["name"] = name;
            auto idxNode = makeNode("Index", line);
            idxNode->children.push_back(std::move(idNode));
            idxNode->children.push_back(std::move(idxExpr));
            return idxNode;
        }
        auto idNode = makeNode("Identifier", line);
        idNode->attrs["name"] = name;
        return idNode;
    }

    if (at("num")) {
        string lex = curLexeme();
        advance();
        bool isFloat = lex.find('.') != string::npos;
        auto lit = makeNode(isFloat ? "FloatLit" : "IntLit", line);
        lit->attrs["value"] = lex;
        return lit;
    }

    if (at("str")) {
        string lex = curLexeme();
        advance();
        auto lit = makeNode("StringLit", line);
        lit->attrs["value"] = lex;
        return lit;
    }

    if (at("chr")) {
        string lex = curLexeme();
        advance();
        auto lit = makeNode("CharLit", line);
        lit->attrs["value"] = lex;
        return lit;
    }

    if (at("sach")) { advance(); auto lit = makeNode("BoolLit", line); lit->attrs["value"] = "sach"; return lit; }
    if (at("jhoot")) { advance(); auto lit = makeNode("BoolLit", line); lit->attrs["value"] = "jhoot"; return lit; }

    if (at("(")) {
        advance();
        auto e = parseExp();
        expectTerm(")");
        return e;
    }

    if (at("-")) {
        advance();
        auto inner = parseF();
        auto u = makeNode("UnaryOp", line);
        u->attrs["op"] = "-";
        u->children.push_back(std::move(inner));
        return u;
    }

    astFail("expected an expression (identifier, number, string, char, sach/jhoot, '(' or '-')");
}

// T -> F T' ; T' -> * F T' | / F T' | % F T' | eps
unique_ptr<Node> parseT() {
    auto left = parseF();
    while (at("*") || at("/") || at("%")) {
        string op = curLexeme();
        int line = curLine();
        advance();
        auto right = parseF();
        auto bin = makeNode("BinaryOp", line);
        bin->attrs["op"] = op;
        bin->children.push_back(std::move(left));
        bin->children.push_back(std::move(right));
        left = std::move(bin);
    }
    return left;
}

// EXP -> T EXP' ; EXP' -> + T EXP' | - T EXP' | eps
unique_ptr<Node> parseExp() {
    auto left = parseT();
    while (at("+") || at("-")) {
        string op = curLexeme();
        int line = curLine();
        advance();
        auto right = parseT();
        auto bin = makeNode("BinaryOp", line);
        bin->attrs["op"] = op;
        bin->children.push_back(std::move(left));
        bin->children.push_back(std::move(right));
        left = std::move(bin);
    }
    return left;
}

string parseOpr() {
    if (at("<"))  { advance(); return "<"; }
    if (at(">"))  { advance(); return ">"; }
    if (at("<=")) { advance(); return "<="; }
    if (at(">=")) { advance(); return ">="; }
    if (at("==")) { advance(); return "=="; }
    if (at("!=")) { advance(); return "!="; }
    astFail("expected a relational operator");
}

// CMP -> nahi CMP | EXP CMP' ; CMP' -> OPR EXP | eps
unique_ptr<Node> parseCmp() {
    int line = curLine();

    if (at("nahi")) {
        advance();
        auto inner = parseCmp();
        auto u = makeNode("UnaryOp", line);
        u->attrs["op"] = "nahi";
        u->children.push_back(std::move(inner));
        return u;
    }

    auto lhs = parseExp();

    if (isOprStart()) {
        int opLine = curLine();
        string op = parseOpr();
        auto rhs = parseExp();
        auto bin = makeNode("BinaryOp", opLine);
        bin->attrs["op"] = op;
        bin->children.push_back(std::move(lhs));
        bin->children.push_back(std::move(rhs));
        return bin;
    }
    return lhs;
}

// CON -> CMP CON' ; CON' -> aur CMP CON' | ya CMP CON' | eps
unique_ptr<Node> parseCon() {
    auto left = parseCmp();
    while (at("aur") || at("ya")) {
        string op = curLexeme();
        int line = curLine();
        advance();
        auto right = parseCmp();
        auto bin = makeNode("BinaryOp", line);
        bin->attrs["op"] = op;
        bin->children.push_back(std::move(left));
        bin->children.push_back(std::move(right));
        left = std::move(bin);
    }
    return left;
}

string parseAop() {
    if (at("="))  { advance(); return "="; }
    if (at("+=")) { advance(); return "+="; }
    if (at("-=")) { advance(); return "-="; }
    astFail("expected an assignment operator ('=', '+=' or '-=')");
}

// DECL -> [ num ] | = EXP | eps
void parseDecl(bool& isArray, unique_ptr<Node>& outArraySize, unique_ptr<Node>& outInit) {
    isArray = false;

    if (at("[")) {
        int line = curLine();
        advance();
        string lex = expectTerm("num");
        expectTerm("]");
        isArray = true;
        auto sizeLit = makeNode("IntLit", line);
        sizeLit->attrs["value"] = lex;
        outArraySize = std::move(sizeLit);
        return;
    }

    if (at("=")) {
        advance();
        outInit = parseExp();
        return;
    }
    // eps: nothing to do
}

// IDREST -> AOP EXP | [ EXP ] = EXP | ( ARGS ) | ++ | --
unique_ptr<Node> parseIdRest(const string& name, int line) {

    if (at(".")) {
        advance();
        string field = expectTerm("id");
        string op = parseAop();
        auto value = parseExp();
        auto assign = makeNode("Assign", line);
        assign->attrs["op"] = op;
        assign->children.push_back(makeMember(name, line, field));
        assign->children.push_back(std::move(value));
        return assign;
    }

    if (at("[")) {
        advance();
        auto idxExpr = parseExp();
        expectTerm("]");
        expectTerm("=");
        auto value = parseExp();

        auto idNode = makeNode("Identifier", line);
        idNode->attrs["name"] = name;
        auto indexNode = makeNode("Index", line);
        indexNode->children.push_back(std::move(idNode));
        indexNode->children.push_back(std::move(idxExpr));

        auto assign = makeNode("Assign", line);
        assign->attrs["op"] = "=";
        assign->children.push_back(std::move(indexNode));
        assign->children.push_back(std::move(value));
        return assign;
    }

    if (at("(")) {
        advance();
        auto args = parseArgs();
        expectTerm(")");
        auto call = makeNode("Call", line);
        call->attrs["name"] = name;
        for (auto& a : args) call->children.push_back(std::move(a));
        return call;
    }

    if (at("++") || at("--")) {
        string op = curLexeme();
        advance();
        auto idNode = makeNode("Identifier", line);
        idNode->attrs["name"] = name;
        auto inc = makeNode("IncDec", line);
        inc->attrs["op"] = op;
        inc->children.push_back(std::move(idNode));
        return inc;
    }

    string op = parseAop();
    auto value = parseExp();
    auto idNode = makeNode("Identifier", line);
    idNode->attrs["name"] = name;
    auto assign = makeNode("Assign", line);
    assign->attrs["op"] = op;
    assign->children.push_back(std::move(idNode));
    assign->children.push_back(std::move(value));
    return assign;
}

// STEP -> ++ | -- | AOP EXP   (for-loop update, target `name`)
unique_ptr<Node> parseStep(const string& name, int line) {
    if (at("++") || at("--")) {
        string op = curLexeme();
        advance();
        auto idNode = makeNode("Identifier", line);
        idNode->attrs["name"] = name;
        auto inc = makeNode("IncDec", line);
        inc->attrs["op"] = op;
        inc->children.push_back(std::move(idNode));
        return inc;
    }

    string op = parseAop();
    auto value = parseExp();
    auto idNode = makeNode("Identifier", line);
    idNode->attrs["name"] = name;
    auto assign = makeNode("Assign", line);
    assign->attrs["op"] = op;
    assign->children.push_back(std::move(idNode));
    assign->children.push_back(std::move(value));
    return assign;
}

// IF -> agar ( CON ) BLOCK ELSE ; ELSE -> warna ELSEBODY | eps ; ELSEBODY -> BLOCK | IF
unique_ptr<Node> parseIf() {
    int line = curLine();
    expectTerm("agar");
    expectTerm("(");
    auto cond = parseCon();
    expectTerm(")");
    auto thenBlock = parseBlock();

    auto ifNode = makeNode("If", line);
    ifNode->children.push_back(std::move(cond));
    ifNode->children.push_back(std::move(thenBlock));

    if (at("warna")) {
        advance();
        if (at("agar")) ifNode->children.push_back(parseIf());
        else            ifNode->children.push_back(parseBlock());
    }
    return ifNode;
}

// WHILE -> jabtak ( CON ) BLOCK
unique_ptr<Node> parseWhile() {
    int line = curLine();
    expectTerm("jabtak");
    expectTerm("(");
    auto cond = parseCon();
    expectTerm(")");
    auto body = parseBlock();

    auto n = makeNode("While", line);
    n->children.push_back(std::move(cond));
    n->children.push_back(std::move(body));
    return n;
}

// DO -> karo BLOCK jabtak ( CON ) ;
// unique_ptr<Node> parseDo() {
//     int line = curLine();
//     expectTerm("karo");
//     auto body = parseBlock();
//     expectTerm("jabtak");
//     expectTerm("(");
//     auto cond = parseCon();
//     expectTerm(")");
//     expectTerm(";");

//     auto n = makeNode("DoWhile", line);
//     n->children.push_back(std::move(body));
//     n->children.push_back(std::move(cond));
//     return n;
// }

// FOR -> liye ( id = EXP ; CON ; id STEP ) BLOCK
unique_ptr<Node> parseFor() {
    int line = curLine();
    expectTerm("liye");
    expectTerm("(");

    string initName = expectTerm("id");
    int initLine = curLine();
    expectTerm("=");
    auto initVal = parseExp();
    auto initId = makeNode("Identifier", initLine);
    initId->attrs["name"] = initName;
    auto initAssign = makeNode("Assign", initLine);
    initAssign->attrs["op"] = "=";
    initAssign->children.push_back(std::move(initId));
    initAssign->children.push_back(std::move(initVal));

    expectTerm(";");
    auto cond = parseCon();
    expectTerm(";");

    string stepName = expectTerm("id");
    int stepLine = curLine();
    auto step = parseStep(stepName, stepLine);

    expectTerm(")");
    auto body = parseBlock();

    auto n = makeNode("For", line);
    n->children.push_back(std::move(initAssign));
    n->children.push_back(std::move(cond));
    n->children.push_back(std::move(step));
    n->children.push_back(std::move(body));
    return n;
}

// STRUCTSTMT -> dhacha id STRUCTREST
unique_ptr<Node> parseStructStmt() {

    int line = curLine();
    expectTerm("dhacha");
    string name = expectTerm("id");

    if (at("shuru")) {
        advance();
        auto decl = makeNode("StructDecl", line);
        decl->attrs["name"] = name;
        while (isTypeStart()) {
            int fl = curLine();
            string ft = parseType();
            string fn = expectTerm("id");
            expectTerm(";");
            auto f = makeNode("Field", fl);
            f->attrs["name"] = fn;
            f->attrs["type"] = ft;
            decl->children.push_back(std::move(f));
        }
        expectTerm("khatam");
        expectTerm(";");
        return decl;
    }

    string var = expectTerm("id");
    expectTerm(";");
    auto v = makeNode("VarDecl", line);
    v->attrs["name"] = var;
    v->attrs["type"] = "struct";
    v->attrs["struct"] = name;
    return v;

}

// STMT -> TYPE id DECL ; | id IDREST ; | IF | WHILE | DO | FOR
//       | nikalo ; | jari ; | wapas VAL ; | likho EXP ; | padho id ; | BLOCK
unique_ptr<Node> parseStmt() {
    int line = curLine();

    if (isTypeStart()) {
        string type = parseType();
        string name = expectTerm("id");

        bool isArray;
        unique_ptr<Node> arraySize, init;
        parseDecl(isArray, arraySize, init);
        expectTerm(";");

        auto decl = makeNode("VarDecl", line);
        decl->attrs["name"] = name;
        decl->attrs["type"] = type;
        if (isArray) {
            decl->attrs["array"] = "yes";
            if (arraySize) decl->children.push_back(std::move(arraySize));
        } else if (init) {
            decl->children.push_back(std::move(init));
        }
        return decl;
    }

    if (at("id")) {
        string name = curLexeme();
        advance();
        auto stmt = parseIdRest(name, line);
        expectTerm(";");
        return stmt;
    }

    if (at("dhacha")) return parseStructStmt();

    if (at("agar"))   return parseIf();
    if (at("jabtak")) return parseWhile();
    // if (at("karo"))   return parseDo();
    if (at("liye"))   return parseFor();

    if (at("nikalo")) { advance(); expectTerm(";"); return makeNode("Break", line); }
    if (at("jari"))   { advance(); expectTerm(";"); return makeNode("Continue", line); }

    if (at("wapas")) {
        advance();
        auto ret = makeNode("Return", line);
        if (isExprStart()) ret->children.push_back(parseExp());
        expectTerm(";");
        return ret;
    }

    if (at("likho")) {
        advance();
        auto p = makeNode("Print", line);
        p->children.push_back(parseExp());
        expectTerm(";");
        return p;
    }

    if (at("padho")) {
        advance();
        string name = expectTerm("id");
        expectTerm(";");
        auto idNode = makeNode("Identifier", line);
        idNode->attrs["name"] = name;
        auto r = makeNode("Read", line);
        r->children.push_back(std::move(idNode));
        return r;
    }

    if (at("shuru")) return parseBlock();

    astFail("expected a statement");
}

// BLOCK -> shuru STMTS khatam ; STMTS -> STMT STMTS | eps
unique_ptr<Node> parseBlock() {
    int line = curLine();
    expectTerm("shuru");

    auto block = makeNode("Block", line);
    while (isStmtStart()) block->children.push_back(parseStmt());
    expectTerm("khatam");
    return block;
}

// PARAMS -> TYPE id PARAMS' | eps ; PARAMS' -> , TYPE id PARAMS' | eps
void parseParams(vector<unique_ptr<Node>>& out) {
    if (!isTypeStart()) return;

    while (true) {
        int line = curLine();
        string type = parseType();
        string name = expectTerm("id");
        auto p = makeNode("Param", line);
        p->attrs["name"] = name;
        p->attrs["type"] = type;
        out.push_back(std::move(p));

        if (at(",")) { advance(); continue; }
        break;
    }
}

// FUNC -> kaam TYPE id ( PARAMS ) FUNC_BODY
unique_ptr<Node> parseFunc() {
    int line = curLine();
    expectTerm("kaam");
    string type = parseType();
    string name = expectTerm("id");
    expectTerm("(");

    vector<unique_ptr<Node>> params;
    parseParams(params);
    expectTerm(")");

    auto fn = makeNode("FuncDecl", line);
    fn->attrs["name"] = name;
    fn->attrs["type"] = type;
    for (auto& p : params) fn->children.push_back(std::move(p));

    if (at(";")) {
        advance();
        fn->attrs["prototype"] = "yes";
    }
    else {
        fn->children.push_back(parseBlock());
    }
    return fn;
}

// ITEM -> FUNC | STMT
unique_ptr<Node> parseItem() {
    if (at("kaam")) return parseFunc();
    return parseStmt();
}

} // namespace

// PRG -> ITEM PRG | eps
unique_ptr<Node> buildAST() {
    pos = 0;

    auto program = make_unique<Node>();
    program->kind = "Program";
    program->line = tokens.empty() ? 0 : tokens.front().line;

    while (pos < tokens.size())
        program->children.push_back(parseItem());

    return program;
}
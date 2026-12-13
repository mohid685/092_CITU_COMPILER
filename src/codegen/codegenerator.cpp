#include "codegenerator.hpp"
#include "optimizer.hpp"
#include "ctp2.hpp"
#include <cstdlib>
#include <stdexcept>

string CodeGenerator::newLabel(const string& prefix) {
    return prefix + "_" + to_string(++labelCounter_);
}

string CodeGenerator::newStringLabel() {
    return "str_" + to_string(++stringCounter_);
}

int CodeGenerator::roundUp8i(int n) const {
    return ((n + 7) / 8) * 8;
}

CGType CodeGenerator::cgTypeFromStr(const string& s) const {
    if (s == "int") {
        return CGType::Int;
    }
    if (s == "float") {
        return CGType::Float;
    }
    if (s == "bool") {
        return CGType::Bool;
    }
    if (s == "char") {
        return CGType::Char;
    }
    if (s == "string") {
        return CGType::StringT;
    }
    if (s == "void") {
        return CGType::Void;
    }
    if (s == "struct") {
        return CGType::StructT;
    }
    return CGType::Error;
}

int CodeGenerator::sizeOfType(CGType t, const string& structName) const {
    if (t == CGType::StringT) {
        return 8;
    }

    if (t == CGType::StructT) {
        auto it = structLayouts_.find(structName);
        return (it != structLayouts_.end()) ? it->second.totalSize : 4;
    }

    return 4;
}

int CodeGenerator::sizeOfVarDecl(const Node* n) const {
    bool isArray = (n->attr("array") == "yes" || n->attr("array") == "true");
    bool isStruct = (n->attr("type") == "struct");
    CGType t = isStruct ? CGType::StructT : cgTypeFromStr(n->attr("type"));
    string structName = n->attr("struct");

    int elemSize = sizeOfType(t, structName);

    if (isArray) {
        int count = 1;
        if (n->child(0) != nullptr) {
            count = atoi(n->child(0)->attr("value").c_str());
        }
        return elemSize * (count > 0 ? count : 1);
    }

    return elemSize;
}

int CodeGenerator::sumLocalDecls(const Node* n) const {
    if (n == nullptr) {
        return 0;
    }

    if (n->kind == "VarDecl") {
        return roundUp8i(sizeOfVarDecl(n));
    }

    int total = 0;
    for (const auto& c : n->children) {
        total += sumLocalDecls(c.get());
    }
    return total;
}

string CodeGenerator::stripOuterQuotes(const string& s) const {
    if (s.size() >= 2 && (s.front() == '"' || s.front() == '\'')) {
        return s.substr(1, s.size() - 2);
    }
    return s;
}

int CodeGenerator::charLiteralToAscii(const string& raw) const {
    string inner = stripOuterQuotes(raw);

    if (inner.empty()) {
        return 0;
    }

    if (inner[0] == '\\' && inner.size() > 1) {
        switch (inner[1]) {
            case 'n':  return '\n';
            case 't':  return '\t';
            case '0':  return 0;
            case '\\': return '\\';
            case '\'': return '\'';
            default:   return inner[1];
        }
    }

    return (unsigned char)inner[0];
}

string CodeGenerator::fmtLabelFor(const string& text) {
    auto it = fmtLabels_.find(text);

    if (it != fmtLabels_.end()) {
        return it->second;
    }

    string label = "fmt_" + to_string(fmtLabels_.size() + 1);
    fmtLabels_[text] = label;

    string escaped;
    for (char c : text) {
        if (c == '\n') {
            escaped += "\", 10, \"";
        }
        else {
            escaped += c;
        }
    }

    emitter_.rdataLine(label + ": db \"" + escaped + "\", 0");
    return label;
}

void CodeGenerator::layoutStruct(Node* n) {
    StructLayout layout;
    layout.name = n->attr("name");
    int offset = 0;

    for (auto& c : n->children) {
        CGType ft = cgTypeFromStr(c->attr("type"));
        int sz = sizeOfType(ft, "");
        layout.fields.push_back({ c->attr("name"), ft, offset, sz });
        offset += sz;
    }

    layout.totalSize = roundUp8i(offset > 0 ? offset : 4);
    structLayouts_[layout.name] = layout;
}

void CodeGenerator::registerFuncSig(Node* n) {
    FuncSig sig;
    sig.retType = cgTypeFromStr(n->attr("type"));

    for (auto& c : n->children) {
        if (c->kind == "Param") {
            sig.paramTypes.push_back(cgTypeFromStr(c->attr("type")));
        }
    }

    funcSigs_[n->attr("name")] = sig;
}

Node* CodeGenerator::findInitExpr(Node* varDecl, bool isArray) const {
    if (isArray) {
        return nullptr;
    }
    return varDecl->child(0);
}

void CodeGenerator::declareGlobalSymbol(Node* n) {
    string name = n->attr("name");
    bool isStruct = (n->attr("type") == "struct");
    bool isArray = (n->attr("array") == "yes" || n->attr("array") == "true");
    CGType t = isStruct ? CGType::StructT : cgTypeFromStr(n->attr("type"));
    string structName = n->attr("struct");
    int elemSize = sizeOfType(t, structName);

    int count = 1;
    if (isArray && n->child(0) != nullptr) {
        count = atoi(n->child(0)->attr("value").c_str());
    }

    CGSymbol sym;
    sym.name = name;
    sym.type = t;
    sym.structName = structName;
    sym.isArray = isArray;
    sym.arraySize = count;
    sym.elemSize = elemSize;
    sym.isGlobal = true;
    sym.label = "g_" + name;

    symtab_.declare(sym);

    Node* init = findInitExpr(n, isArray);
    int totalBytes = isArray ? elemSize * count : elemSize;

    bool isLiteralConst = (init != nullptr &&
        (init->kind == "IntLit" || init->kind == "FloatLit" ||
         init->kind == "BoolLit" || init->kind == "CharLit"));

    if (isLiteralConst) {
        if (t == CGType::Float) {
            emitter_.dataLine(sym.label + ": dd " + init->attr("value"));
        }
        else if (init->kind == "BoolLit") {
            emitter_.dataLine(sym.label + ": dd " + string(init->attr("value") == "sach" ? "1" : "0"));
        }
        else if (init->kind == "CharLit") {
            emitter_.dataLine(sym.label + ": dd " + to_string(charLiteralToAscii(init->attr("value"))));
        }
        else {
            emitter_.dataLine(sym.label + ": dd " + init->attr("value"));
        }
    }
    else {
        emitter_.bssLine(sym.label + ": resb " + to_string(totalBytes > 0 ? totalBytes : 4));
    }
}

string CodeGenerator::generate(Node* root, int optimizationLevel,
    OptimizationReport* ctp1Report, CTP2AnalysisReport* ctp2Report,
    bool emitMain) {
    if (optimizationLevel < 0 || optimizationLevel > 2) {
        throw invalid_argument("optimization level must be between 0 and 2");
    }

    emitter_.externSym("printf");
    emitter_.externSym("scanf");

    vector<Node*> funcDecls, topLevel;

    for (auto& c : root->children) {
        if (c->kind == "StructDecl") {
            layoutStruct(c.get());
        }
    }

    for (auto& c : root->children) {
        if (c->kind == "FuncDecl") {
            registerFuncSig(c.get());
            if (c->attr("prototype") == "yes") {
                emitter_.externSym(c->attr("name"));
            }
            else {
                funcDecls.push_back(c.get());
            }
        }
        else if (c->kind == "VarDecl") {
            declareGlobalSymbol(c.get());
            topLevel.push_back(c.get());
        }
        else if (c->kind != "StructDecl") {
            topLevel.push_back(c.get());
        }
    }

    for (Node* fn : funcDecls) {
        genFunction(fn);
    }

    if (emitMain) {
        genMain(topLevel);
    }
    else {
        for (Node* item : topLevel) {
            if (item->kind != "VarDecl") {
                throw invalid_argument(
                    "library mode does not support top-level executable statements");
            }
            const bool isArray = item->attr("array") == "yes" ||
                item->attr("array") == "true";
            Node* initializer = findInitExpr(item, isArray);
            if (initializer != nullptr &&
                initializer->kind != "IntLit" &&
                initializer->kind != "FloatLit" &&
                initializer->kind != "BoolLit" &&
                initializer->kind != "CharLit") {
                throw invalid_argument(
                    "library mode requires global initializers to be literals");
            }
        }
    }

    if (ctp1Report != nullptr) {
        *ctp1Report = OptimizationReport();
    }
    if (optimizationLevel >= 1) {
        OptimizationReport result = optimizeCTP1(emitter_.text());
        if (ctp1Report != nullptr) {
            *ctp1Report = result;
        }
    }
    if (ctp2Report != nullptr) {
        *ctp2Report = CTP2AnalysisReport();
    }
    if (optimizationLevel >= 2) {
        CTP2AnalysisReport result = optimizeCTP2(emitter_.text());
        if (ctp2Report != nullptr) {
            *ctp2Report = result;
        }
    }

    return emitter_.assemble();
}

void CodeGenerator::genFunction(Node* n) {
    string name = n->attr("name");
    vector<Node*> params;
    Node* body = nullptr;

    for (auto& c : n->children) {
        if (c->kind == "Param") {
            params.push_back(c.get());
        }
        else if (c->kind == "Block") {
            body = c.get();
        }
    }

    if (params.size() > 4) {
        emitter_.comment("ERROR: function '" + name + "' has more than 4 parameters -- not supported yet");
        return;
    }

    symtab_.enterScope();

    int frameCursor = 0;
    static const char* intRegs[4] = { "rcx", "rdx", "r8", "r9" };
    static const char* fltRegs[4] = { "xmm0", "xmm1", "xmm2", "xmm3" };

    vector<pair<CGSymbol, int>> paramHoming;

    for (size_t i = 0; i < params.size(); i++) {
        Node* p = params[i];
        CGType pt = cgTypeFromStr(p->attr("type"));

        frameCursor -= roundUp8i(sizeOfType(pt, ""));
        CGSymbol sym;
        sym.name = p->attr("name");
        sym.type = pt;
        sym.isGlobal = false;
        sym.offset = frameCursor;
        symtab_.declare(sym);
        paramHoming.push_back({ sym, (int)i });
    }

    int localBytes = body ? sumLocalDecls(body) : 0;
    int saveOff = -frameCursor + localBytes + 8;      // rbx save slot, below all locals
    int frameSize = ((saveOff + 15) / 16) * 16;       // multiple of 16 keeps rsp aligned

    frameCursor -= localBytes;

    currentRetLabel_ = newLabel("ret_" + name);

    emitter_.functionLabel(name);
    emitter_.instr("push", Operand::reg("rbp"));
    emitter_.instr("mov", Operand::reg("rbp"), Operand::reg("rsp"));
    emitter_.instr("sub", Operand::reg("rsp"), Operand::imm(frameSize));
    emitter_.instr("mov", Operand::mem("rbp", -saveOff), Operand::reg("rbx"));

    for (auto& ph : paramHoming) {
        const CGSymbol& sym = ph.first;
        int idx = ph.second;
        Operand dst = Operand::mem("rbp", sym.offset);

        if (sym.type == CGType::Float) {
            emitter_.instr("movss", dst, Operand::reg(fltRegs[idx]));
        }
        else {
            emitter_.instr("mov", dst, Operand::reg(intRegs[idx]));
        }
    }

    int cursor = (int)paramHoming.size() * -8;
    if (body) {
        genBlock(body, cursor);
    }

    emitter_.label(currentRetLabel_);
    emitter_.instr("mov", Operand::reg("rbx"), Operand::mem("rbp", -saveOff));
    emitter_.instr("mov", Operand::reg("rsp"), Operand::reg("rbp"));
    emitter_.instr("pop", Operand::reg("rbp"));
    emitter_.instr("ret");
    emitter_.blank();

    symtab_.exitScope();
}

void CodeGenerator::genMain(const vector<Node*>& items) {
    int localBytes = 0;
    for (Node* it : items) {
        if (it->kind != "VarDecl") {
            localBytes += sumLocalDecls(it);
        }
    }

    int saveOff = roundUp8i(localBytes) + 8;
    int frameSize = ((saveOff + 15) / 16) * 16;

    currentRetLabel_ = "ret_main";

    emitter_.functionLabel("main");
    emitter_.instr("push", Operand::reg("rbp"));
    emitter_.instr("mov", Operand::reg("rbp"), Operand::reg("rsp"));
    emitter_.instr("sub", Operand::reg("rsp"), Operand::imm(frameSize));
    emitter_.instr("mov", Operand::mem("rbp", -saveOff), Operand::reg("rbx"));

    int cursor = 0;
    genTopLevelInitsAndStmts(items, cursor);

    emitter_.label("ret_main");
    emitter_.instr("mov", Operand::reg("rbx"), Operand::mem("rbp", -saveOff));
    emitter_.instr("mov", Operand::reg("rsp"), Operand::reg("rbp"));
    emitter_.instr("pop", Operand::reg("rbp"));
    emitter_.instr("xor", Operand::reg("eax"), Operand::reg("eax"));
    emitter_.instr("ret");
}

void CodeGenerator::genTopLevelInitsAndStmts(const vector<Node*>& items, int& frameCursor) {
    for (Node* n : items) {
        if (n->kind == "VarDecl") {
            const CGSymbol* sym = symtab_.lookup(n->attr("name"));
            bool isArray = (n->attr("array") == "yes" || n->attr("array") == "true");
            Node* init = findInitExpr(n, isArray);

            bool isLiteralConst = (init != nullptr &&
                (init->kind == "IntLit" || init->kind == "FloatLit" ||
                 init->kind == "BoolLit" || init->kind == "CharLit"));

            if (init != nullptr && !isLiteralConst && sym != nullptr) {
                genExpr(init);
                Operand dst = Operand::memLabel(sym->label);

                if (sym->type == CGType::Float) {
                    emitter_.instr("movss", dst, Operand::reg("xmm0"));
                }
                else if (sym->type == CGType::StringT) {
                    emitter_.instr("mov", dst, Operand::reg("rax"));
                }
                else {
                    emitter_.instr("mov", dst, Operand::reg("eax"));
                }
            }
        }
        else {
            genStmt(n, frameCursor);
        }
    }
}

void CodeGenerator::genStmt(Node* n, int& frameCursor) {
    const string& k = n->kind;

    if (k == "VarDecl") {
        genVarDecl(n, frameCursor);
    }
    else if (k == "Block") {
        genBlock(n, frameCursor);
    }
    else if (k == "If") {
        genIf(n, frameCursor);
    }
    else if (k == "While") {
        genWhile(n, frameCursor);
    }
    else if (k == "For") {
        genFor(n, frameCursor);
    }
    else if (k == "Return") {
        genReturn(n);
    }
    else if (k == "Break" || k == "Continue") {
        genBreakContinue(n);
    }
    else if (k == "Print") {
        genPrint(n);
    }
    else if (k == "Read") {
        genRead(n);
    }
    else if (k == "Assign" || k == "Call" || k == "IncDec") {
        genExpr(n);
    }
    else if (k == "Empty") {
    }
    else {
        emitter_.comment("ERROR: codegen has no handler for statement kind '" + k + "'");
    }
}

void CodeGenerator::genBlock(Node* n, int& frameCursor) {
    symtab_.enterScope();

    for (auto& c : n->children) {
        genStmt(c.get(), frameCursor);
    }

    symtab_.exitScope();
}

void CodeGenerator::genVarDecl(Node* n, int& frameCursor) {
    string name = n->attr("name");
    bool isStruct = (n->attr("type") == "struct");
    bool isArray = (n->attr("array") == "yes" || n->attr("array") == "true");
    CGType t = isStruct ? CGType::StructT : cgTypeFromStr(n->attr("type"));
    string structName = n->attr("struct");

    int sz = sizeOfVarDecl(n);
    frameCursor -= roundUp8i(sz);

    CGSymbol sym;
    sym.name = name;
    sym.type = t;
    sym.structName = structName;
    sym.isArray = isArray;
    sym.arraySize = isArray && n->child(0) ? atoi(n->child(0)->attr("value").c_str()) : 1;
    sym.elemSize = sizeOfType(t, structName);
    sym.isGlobal = false;
    sym.offset = frameCursor;

    symtab_.declare(sym);

    Node* init = findInitExpr(n, isArray);
    if (init != nullptr) {
        genExpr(init);
        Operand dst = Operand::mem("rbp", sym.offset);

        if (t == CGType::Float) {
            emitter_.instr("movss", dst, Operand::reg("xmm0"));
        }
        else if (t == CGType::StringT) {
            emitter_.instr("mov", dst, Operand::reg("rax"));
        }
        else {
            emitter_.instr("mov", dst, Operand::reg("eax"));
        }
    }
}

void CodeGenerator::genIf(Node* n, int& frameCursor) {
    string elseLbl = newLabel("else");
    string endLbl = newLabel("endif");

    genExpr(n->child(0));
    emitter_.instr("cmp", Operand::reg("eax"), Operand::imm(0));
    emitter_.instr("je", Operand::label(n->child(2) ? elseLbl : endLbl));

    genStmt(n->child(1), frameCursor);
    if (n->child(2)) {
        emitter_.instr("jmp", Operand::label(endLbl));
    }

    if (n->child(2)) {
        emitter_.label(elseLbl);
        genStmt(n->child(2), frameCursor);
    }

    emitter_.label(endLbl);
}

void CodeGenerator::genWhile(Node* n, int& frameCursor) {
    string startLbl = newLabel("wstart");
    string endLbl = newLabel("wend");

    loopLabels_.push_back({ startLbl, endLbl });
    emitter_.label(startLbl);
    genExpr(n->child(0));
    emitter_.instr("cmp", Operand::reg("eax"), Operand::imm(0));
    emitter_.instr("je", Operand::label(endLbl));
    genStmt(n->child(1), frameCursor);
    emitter_.instr("jmp", Operand::label(startLbl));
    emitter_.label(endLbl);
    loopLabels_.pop_back();
}

void CodeGenerator::genFor(Node* n, int& frameCursor) {
    symtab_.enterScope();

    string startLbl = newLabel("fstart");
    string contLbl = newLabel("fcont");
    string endLbl = newLabel("fend");

    genExpr(n->child(0));
    emitter_.label(startLbl);
    genExpr(n->child(1));
    emitter_.instr("cmp", Operand::reg("eax"), Operand::imm(0));
    emitter_.instr("je", Operand::label(endLbl));

    loopLabels_.push_back({ contLbl, endLbl });
    genStmt(n->child(3), frameCursor);
    emitter_.label(contLbl);
    genExpr(n->child(2));
    emitter_.instr("jmp", Operand::label(startLbl));
    emitter_.label(endLbl);
    loopLabels_.pop_back();

    symtab_.exitScope();
}

void CodeGenerator::genReturn(Node* n) {
    if (n->child(0) != nullptr) {
        genExpr(n->child(0));
    }
    emitter_.instr("jmp", Operand::label(currentRetLabel_));
}

void CodeGenerator::genBreakContinue(Node* n) {
    if (loopLabels_.empty()) {
        emitter_.comment("ERROR: break/continue outside a loop (should have been caught by semantic analysis)");
        return;
    }

    const auto& top = loopLabels_.back();
    emitter_.instr("jmp", Operand::label(n->kind == "Break" ? top.second : top.first));
}

void CodeGenerator::genPrint(Node* n) {
    Node* expr = n->child(0);
    genExpr(expr);
    const string& t = expr->type;

    bool padded;
    alignedCallBegin(padded);

    if (t == "float") {
        emitter_.instr("cvtss2sd", Operand::reg("xmm1"), Operand::reg("xmm0"));
        emitter_.instr("movq", Operand::reg("rdx"), Operand::reg("xmm1"));
        emitter_.instr("lea", Operand::reg("rcx"), Operand::label(fmtLabelFor("%f\n")));
    }
    else if (t == "string") {
        emitter_.instr("mov", Operand::reg("rdx"), Operand::reg("rax"));
        emitter_.instr("lea", Operand::reg("rcx"), Operand::label(fmtLabelFor("%s\n")));
    }
    else if (t == "char") {
        emitter_.instr("mov", Operand::reg("edx"), Operand::reg("eax"));
        emitter_.instr("lea", Operand::reg("rcx"), Operand::label(fmtLabelFor("%c\n")));
    }
    else {
        emitter_.instr("mov", Operand::reg("edx"), Operand::reg("eax"));
        emitter_.instr("lea", Operand::reg("rcx"), Operand::label(fmtLabelFor("%d\n")));
    }

    emitter_.instr("call", Operand::label("printf"));
    alignedCallEnd(padded);
}

void CodeGenerator::genRead(Node* n) {
    Node* target = n->child(0);
    Operand addr = computeAddress(target);
    const string& t = target->type;

    bool padded;
    alignedCallBegin(padded);

    emitter_.instr("lea", Operand::reg("rdx"), addr);
    string fmt = (t == "float") ? "%f" : (t == "char") ? "%c" : "%d";
    emitter_.instr("lea", Operand::reg("rcx"), Operand::label(fmtLabelFor(fmt)));
    emitter_.instr("call", Operand::label("scanf"));

    alignedCallEnd(padded);
}

void CodeGenerator::pushResult(bool isFloat) {
    if (isFloat) {
        emitter_.instr("sub", Operand::reg("rsp"), Operand::imm(8));
        emitter_.instr("movss", Operand::mem("rsp", 0), Operand::reg("xmm0"));
    }
    else {
        emitter_.instr("push", Operand::reg("rax"));
    }
    stackDepth_++;
}

void CodeGenerator::popLeftInto(bool isFloat) {
    if (isFloat) {
        emitter_.instr("movss", Operand::reg("xmm1"), Operand::mem("rsp", 0));
        emitter_.instr("add", Operand::reg("rsp"), Operand::imm(8));
    }
    else {
        emitter_.instr("pop", Operand::reg("rcx"));
    }
    stackDepth_--;
}

void CodeGenerator::alignedCallBegin(bool& padded) {
    padded = (stackDepth_ % 2) != 0;

    if (padded) {
        emitter_.instr("sub", Operand::reg("rsp"), Operand::imm(8));
    }

    emitter_.instr("sub", Operand::reg("rsp"), Operand::imm(32));
}

void CodeGenerator::alignedCallEnd(bool padded) {
    emitter_.instr("add", Operand::reg("rsp"), Operand::imm(32));

    if (padded) {
        emitter_.instr("add", Operand::reg("rsp"), Operand::imm(8));
    }
}

void CodeGenerator::genExpr(Node* n) {
    const string& k = n->kind;

    if (k == "IntLit" || k == "FloatLit" || k == "BoolLit" || k == "CharLit" || k == "StringLit") {
        genLiteral(n);
    }
    else if (k == "Identifier") {
        genIdentifierValue(n);
    }
    else if (k == "Assign") {
        genAssign(n);
    }
    else if (k == "BinaryOp") {
        genBinaryOp(n);
    }
    else if (k == "UnaryOp") {
        genUnaryOp(n);
    }
    else if (k == "Call") {
        genCall(n);
    }
    else if (k == "Index" || k == "Member") {
        Operand addr = computeAddress(n);

        if (n->type == "float") {
            emitter_.instr("movss", Operand::reg("xmm0"), addr);
        }
        else if (n->type == "string") {
            emitter_.instr("mov", Operand::reg("rax"), addr);
        }
        else {
            emitter_.instr("mov", Operand::reg("eax"), addr);
        }
    }
    else if (k == "IncDec") {
        genIncDec(n);
    }
    else {
        emitter_.comment("ERROR: codegen has no handler for expression kind '" + k + "'");
    }
}

void CodeGenerator::genLiteral(Node* n) {
    if (n->kind == "IntLit") {
        emitter_.instr("mov", Operand::reg("eax"), Operand::imm(atoll(n->attr("value").c_str())));
    }
    else if (n->kind == "FloatLit") {
        string lbl = newLabel("flt");
        emitter_.rdataLine(lbl + ": dd " + n->attr("value"));
        emitter_.instr("movss", Operand::reg("xmm0"), Operand::memLabel(lbl));
    }
    else if (n->kind == "BoolLit") {
        emitter_.instr("mov", Operand::reg("eax"), Operand::imm(n->attr("value") == "sach" ? 1 : 0));
    }
    else if (n->kind == "CharLit") {
        emitter_.instr("mov", Operand::reg("eax"), Operand::imm(charLiteralToAscii(n->attr("value"))));
    }
    else if (n->kind == "StringLit") {
        string lbl = newStringLabel();
        emitter_.rdataLine(lbl + ": db \"" + stripOuterQuotes(n->attr("value")) + "\", 0");
        emitter_.instr("lea", Operand::reg("rax"), Operand::label(lbl));
    }
}

void CodeGenerator::genIdentifierValue(Node* n) {
    const CGSymbol* sym = symtab_.lookup(n->attr("name"));

    if (sym == nullptr) {
        emitter_.comment("ERROR: codegen could not resolve identifier '" + n->attr("name") + "'");
        return;
    }

    Operand addr = sym->isGlobal ? Operand::memLabel(sym->label) : Operand::mem("rbp", sym->offset);

    if (sym->type == CGType::Float) {
        emitter_.instr("movss", Operand::reg("xmm0"), addr);
    }
    else if (sym->type == CGType::StringT) {
        emitter_.instr("mov", Operand::reg("rax"), addr);
    }
    else {
        emitter_.instr("mov", Operand::reg("eax"), addr);
    }
}

Operand CodeGenerator::computeAddress(Node* target) {
    if (target->kind == "Identifier") {
        const CGSymbol* sym = symtab_.lookup(target->attr("name"));

        if (sym == nullptr) {
            emitter_.comment("ERROR: codegen could not resolve identifier '" + target->attr("name") + "'");
            return Operand::mem("rbp", 0);
        }

        return sym->isGlobal ? Operand::memLabel(sym->label) : Operand::mem("rbp", sym->offset);
    }

    if (target->kind == "Index") {
        Node* arrIdent = target->child(0);
        Node* idxExpr = target->child(1);
        const CGSymbol* sym = symtab_.lookup(arrIdent->attr("name"));

        if (sym == nullptr) {
            emitter_.comment("ERROR: codegen could not resolve array '" + arrIdent->attr("name") + "'");
            return Operand::mem("rbp", 0);
        }

        genExpr(idxExpr);
        emitter_.instr("movsxd", Operand::reg("r10"), Operand::reg("eax"));
        emitter_.instr("imul", Operand::reg("r10"), Operand::reg("r10"), Operand::imm(sym->elemSize));

        if (sym->isGlobal) {
            emitter_.instr("lea", Operand::reg("rbx"), Operand::label(sym->label));
        }
        else {
            emitter_.instr("lea", Operand::reg("rbx"), Operand::mem("rbp", sym->offset));
        }

        emitter_.instr("add", Operand::reg("rbx"), Operand::reg("r10"));
        return Operand::mem("rbx", 0);
    }

    if (target->kind == "Member") {
        Node* ident = target->child(0);
        string field = target->attr("field");
        const CGSymbol* sym = symtab_.lookup(ident->attr("name"));

        if (sym == nullptr) {
            emitter_.comment("ERROR: codegen could not resolve struct variable '" + ident->attr("name") + "'");
            return Operand::mem("rbp", 0);
        }

        auto layoutIt = structLayouts_.find(sym->structName);
        int off = 0;

        if (layoutIt != structLayouts_.end()) {
            const auto* f = layoutIt->second.find(field);
            if (f != nullptr) {
                off = f->offset;
            }
        }

        if (sym->isGlobal) {
            emitter_.instr("lea", Operand::reg("rbx"), Operand::label(sym->label));
        }
        else {
            emitter_.instr("lea", Operand::reg("rbx"), Operand::mem("rbp", sym->offset));
        }

        return Operand::mem("rbx", off);
    }

    emitter_.comment("ERROR: codegen cannot compute an address for node kind '" + target->kind + "'");
    return Operand::mem("rbp", 0);
}

void CodeGenerator::genAssign(Node* n) {
    Node* target = n->child(0);
    Node* value = n->child(1);
    string op = n->attr("op", "=");

    Operand addr = computeAddress(target);
    bool isFloat = (target->type == "float");
    bool isString = (target->type == "string");

    bool saveAddr = (addr.base == "rbx") && mayClobberRbx(value);

    if (saveAddr) {
        emitter_.instr("push", Operand::reg("rbx"));
        stackDepth_++;
    }

    genExpr(value);

    if (op == "=" && isFloat && value->type != "float") {
        emitter_.instr("cvtsi2ss", Operand::reg("xmm0"), Operand::reg("eax"));
    }

    if (saveAddr) {
        emitter_.instr("pop", Operand::reg("rbx"));
        stackDepth_--;
    }

    if (op == "=") {
        if (isFloat) {
            emitter_.instr("movss", addr, Operand::reg("xmm0"));
        }
        else if (isString) {
            emitter_.instr("mov", addr, Operand::reg("rax"));
        }
        else {
            emitter_.instr("mov", addr, Operand::reg("eax"));
        }
    }
    else {
        if (isFloat) {
            emitter_.instr("movss", Operand::reg("xmm1"), addr);

            if (op == "+=") {
                emitter_.instr("addss", Operand::reg("xmm1"), Operand::reg("xmm0"));
            }
            else {
                emitter_.instr("subss", Operand::reg("xmm1"), Operand::reg("xmm0"));
            }

            emitter_.instr("movss", addr, Operand::reg("xmm1"));
        }
        else {
            emitter_.instr("mov", Operand::reg("ecx"), addr);

            if (op == "+=") {
                emitter_.instr("add", Operand::reg("ecx"), Operand::reg("eax"));
            }
            else {
                emitter_.instr("sub", Operand::reg("ecx"), Operand::reg("eax"));
            }

            emitter_.instr("mov", addr, Operand::reg("ecx"));
        }
    }
}

void CodeGenerator::genBinaryOp(Node* n) {
    string op = n->attr("op");
    Node* left = n->child(0);
    Node* right = n->child(1);
    bool resultIsFloat = (n->type == "float");
    bool leftIsFloat = (left->type == "float");
    bool rightIsFloat = (right->type == "float");

    if (op == "+" && n->type == "string") {
        emitter_.comment("ERROR: string concatenation codegen not yet implemented");
        emitter_.instr("xor", Operand::reg("eax"), Operand::reg("eax"));
        return;
    }

    genExpr(left);
    if (resultIsFloat && !leftIsFloat) {
        emitter_.instr("cvtsi2ss", Operand::reg("xmm0"), Operand::reg("eax"));
    }
    pushResult(resultIsFloat);

    genExpr(right);
    if (resultIsFloat && !rightIsFloat) {
        emitter_.instr("cvtsi2ss", Operand::reg("xmm0"), Operand::reg("eax"));
    }

    popLeftInto(resultIsFloat);

    if (resultIsFloat) {
        if (op == "+") {
            emitter_.instr("addss", Operand::reg("xmm1"), Operand::reg("xmm0"));
        }
        else if (op == "-") {
            emitter_.instr("subss", Operand::reg("xmm1"), Operand::reg("xmm0"));
        }
        else if (op == "*") {
            emitter_.instr("mulss", Operand::reg("xmm1"), Operand::reg("xmm0"));
        }
        else if (op == "/") {
            emitter_.instr("divss", Operand::reg("xmm1"), Operand::reg("xmm0"));
        }
        else if (op == "<" || op == ">" || op == "<=" || op == ">=" || op == "==" || op == "!=") {
            emitter_.instr("comiss", Operand::reg("xmm1"), Operand::reg("xmm0"));
            string setcc = (op == "<") ? "setb" : (op == ">") ? "seta" : (op == "<=") ? "setbe" :
                           (op == ">=") ? "setae" : (op == "==") ? "sete" : "setne";
            emitter_.instr(setcc, Operand::reg("al"));
            emitter_.instr("movzx", Operand::reg("eax"), Operand::reg("al"));
            return;
        }

        emitter_.instr("movss", Operand::reg("xmm0"), Operand::reg("xmm1"));
        return;
    }

    if (op == "+") {
        emitter_.instr("add", Operand::reg("eax"), Operand::reg("ecx"));
    }
    else if (op == "-") {
        emitter_.instr("sub", Operand::reg("ecx"), Operand::reg("eax"));
        emitter_.instr("mov", Operand::reg("eax"), Operand::reg("ecx"));
    }
    else if (op == "*") {
        emitter_.instr("imul", Operand::reg("eax"), Operand::reg("ecx"));
    }
    else if (op == "/") {
        emitter_.instr("mov", Operand::reg("ebx"), Operand::reg("eax"));
        emitter_.instr("mov", Operand::reg("eax"), Operand::reg("ecx"));
        emitter_.instr("cdq");
        emitter_.instr("idiv", Operand::reg("ebx"));
    }
    else if (op == "%") {
        emitter_.instr("mov", Operand::reg("ebx"), Operand::reg("eax"));
        emitter_.instr("mov", Operand::reg("eax"), Operand::reg("ecx"));
        emitter_.instr("cdq");
        emitter_.instr("idiv", Operand::reg("ebx"));
        emitter_.instr("mov", Operand::reg("eax"), Operand::reg("edx"));
    }
    else if (op == "<" || op == ">" || op == "<=" || op == ">=" || op == "==" || op == "!=") {
        emitter_.instr("cmp", Operand::reg("ecx"), Operand::reg("eax"));
        string setcc = (op == "<") ? "setl" : (op == ">") ? "setg" : (op == "<=") ? "setle" :
                       (op == ">=") ? "setge" : (op == "==") ? "sete" : "setne";
        emitter_.instr(setcc, Operand::reg("al"));
        emitter_.instr("movzx", Operand::reg("eax"), Operand::reg("al"));
    }
    else if (op == "aur" || op == "&&") {
        emitter_.instr("and", Operand::reg("eax"), Operand::reg("ecx"));
    }
    else if (op == "ya" || op == "||") {
        emitter_.instr("or", Operand::reg("eax"), Operand::reg("ecx"));
    }
    else {
        emitter_.comment("ERROR: codegen has no handler for binary operator '" + op + "'");
    }
}

void CodeGenerator::genUnaryOp(Node* n) {
    string op = n->attr("op");
    genExpr(n->child(0));

    if (op == "-") {
        if (n->type == "float") {
            emitter_.instr("pxor", Operand::reg("xmm1"), Operand::reg("xmm1"));
            emitter_.instr("subss", Operand::reg("xmm1"), Operand::reg("xmm0"));
            emitter_.instr("movss", Operand::reg("xmm0"), Operand::reg("xmm1"));
        }
        else {
            emitter_.instr("neg", Operand::reg("eax"));
        }
    }
    else if (op == "nahi" || op == "!") {
        emitter_.instr("xor", Operand::reg("eax"), Operand::imm(1));
    }
    else {
        emitter_.comment("ERROR: codegen has no handler for unary operator '" + op + "'");
    }
}

void CodeGenerator::genIncDec(Node* n) {
    Node* target = n->child(0);
    Operand addr = computeAddress(target);
    string mnemonic = (n->attr("op") == "++") ? "inc" : "dec";

    if (target->type == "float") {
        emitter_.instr("movss", Operand::reg("xmm0"), addr);
        string lbl = newLabel("one");
        emitter_.rdataLine(lbl + ": dd 1.0");
        emitter_.instr("movss", Operand::reg("xmm1"), Operand::memLabel(lbl));

        if (mnemonic == "inc") {
            emitter_.instr("addss", Operand::reg("xmm0"), Operand::reg("xmm1"));
        }
        else {
            emitter_.instr("subss", Operand::reg("xmm0"), Operand::reg("xmm1"));
        }

        emitter_.instr("movss", addr, Operand::reg("xmm0"));
    }
    else {
        emitter_.instr(mnemonic, Operand::sized(addr, 4));
        emitter_.instr("mov", Operand::reg("eax"), addr);
    }
}

void CodeGenerator::genCall(Node* n) {
    string name = n->attr("name");
    auto sigIt = funcSigs_.find(name);

    if (sigIt == funcSigs_.end()) {
        emitter_.comment("ERROR: codegen could not resolve function '" + name + "'");
        return;
    }

    if (n->children.size() > 4) {
        emitter_.comment("ERROR: call to '" + name + "' has more than 4 arguments -- not supported yet");
        return;
    }

    static const char* intRegs[4] = { "rcx", "rdx", "r8", "r9" };
    static const char* fltRegs[4] = { "xmm0", "xmm1", "xmm2", "xmm3" };

    vector<bool> argIsFloat;
    for (size_t i = 0; i < n->children.size(); i++) {
        Node* arg = n->child(i);
        genExpr(arg);
        bool f = (arg->type == "float");
        argIsFloat.push_back(f);
        pushResult(f);
    }

    for (int i = (int)n->children.size() - 1; i >= 0; i--) {
        if (argIsFloat[i]) {
            emitter_.instr("movss", Operand::reg(fltRegs[i]), Operand::mem("rsp", 0));
            emitter_.instr("add", Operand::reg("rsp"), Operand::imm(8));
        }
        else {
            emitter_.instr("pop", Operand::reg(intRegs[i]));
        }
        stackDepth_--;
    }

    bool padded;
    alignedCallBegin(padded);

    emitter_.instr("call", Operand::label(name));
    alignedCallEnd(padded);
}

bool CodeGenerator::mayClobberRbx(const Node* n) const {
    const string& k = n->kind;
    return !(k == "IntLit" || k == "FloatLit" || k == "BoolLit" ||
             k == "CharLit" || k == "StringLit" || k == "Identifier");
}
#include "asmemitter.hpp"
#include <sstream>

void AsmEmitter::externSym(const string& name) {
    externs_.push_back(name);
}

void AsmEmitter::globalSym(const string& name) {
    globals_.push_back(name);
}

void AsmEmitter::instr(const string& m) {
    text_.push_back(AsmItem::instr(m));
}

void AsmEmitter::instr(const string& m, const Operand& a) {
    text_.push_back(AsmItem::instr(m, { a }));
}

void AsmEmitter::instr(const string& m, const Operand& a, const Operand& b) {
    text_.push_back(AsmItem::instr(m, { a, b }));
}

void AsmEmitter::instr(const string& m, const Operand& a, const Operand& b, const Operand& c) {
    text_.push_back(AsmItem::instr(m, { a, b, c }));
}

void AsmEmitter::label(const string& name) {
    text_.push_back(AsmItem::label(name));
}

void AsmEmitter::functionLabel(const string& name) {
    globalSym(name);
    text_.push_back(AsmItem::label(name, true));
}

void AsmEmitter::comment(const string& c) {
    text_.push_back(AsmItem::comment(c));
}

void AsmEmitter::blank() {
    text_.push_back(AsmItem::blank());
}

void AsmEmitter::dataLine(const string& line) {
    data_.push_back(line);
}

void AsmEmitter::bssLine(const string& line) {
    bss_.push_back(line);
}

void AsmEmitter::rdataLine(const string& line) {
    rdata_.push_back(line);
}

string AsmEmitter::assemble() const {
    ostringstream out;

    out << "default rel\n";

    for (const auto& e : externs_) {
        out << "extern " << e << "\n";
    }

    for (const auto& g : globals_) {
        out << "global " << g << "\n";
    }

    out << "\nsection .data\n";
    for (const auto& l : data_) {
        out << l << "\n";
    }

    out << "\nsection .bss\n";
    for (const auto& l : bss_) {
        out << l << "\n";
    }

    out << "\nsection .rdata\n";
    for (const auto& l : rdata_) {
        out << l << "\n";
    }

    out << "\nsection .text\n";
    for (const auto& it : text_) {
        out << it.toText() << "\n";
    }

    return out.str();
}

void AsmEmitter::writeToFile(const string& path) const {
    ofstream out(path);

    if (out.is_open()) {
        out << assemble();
    }
}
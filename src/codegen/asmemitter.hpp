#ifndef CG_ASMEMITTER_HPP
#define CG_ASMEMITTER_HPP

#include "operand.hpp"
#include "asmitem.hpp"
#include <string>
#include <vector>
#include <fstream>

using namespace std;

class AsmEmitter {
public:
    void externSym(const string& name);
    void globalSym(const string& name);

    void instr(const string& mnemonic);
    void instr(const string& mnemonic, const Operand& a);
    void instr(const string& mnemonic, const Operand& a, const Operand& b);
    void instr(const string& mnemonic, const Operand& a, const Operand& b, const Operand& c);

    void label(const string& name);
    void functionLabel(const string& name);
    void comment(const string& text);
    void blank();

    void dataLine(const string& line);
    void bssLine(const string& line);
    void rdataLine(const string& line);

    vector<AsmItem>& text() { return text_; }
    const vector<AsmItem>& text() const { return text_; }

    string assemble() const;
    void writeToFile(const string& path) const;

private:
    vector<string> externs_, globals_;
    vector<AsmItem> text_;
    vector<string> data_, bss_, rdata_;
};

#endif
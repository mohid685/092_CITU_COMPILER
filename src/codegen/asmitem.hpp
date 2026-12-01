#ifndef CG_ASMITEM_HPP
#define CG_ASMITEM_HPP

#include "operand.hpp"
#include <string>
#include <vector>
using namespace std;

struct AsmItem {
    enum class Kind { Instr, Label, Comment, Blank };

    Kind kind = Kind::Blank;
    string mnemonic;
    vector<Operand> ops;
    string text;
    bool isFunc = false;

    static AsmItem instr(const string& m, vector<Operand> o = {}) {
        AsmItem a;
        a.kind = Kind::Instr;
        a.mnemonic = m;
        a.ops = std::move(o);
        return a;
    }

    static AsmItem label(const string& name, bool func = false) {
        AsmItem a;
        a.kind = Kind::Label;
        a.text = name;
        a.isFunc = func;
        return a;
    }

    static AsmItem comment(const string& t) {
        AsmItem a;
        a.kind = Kind::Comment;
        a.text = t;
        return a;
    }

    static AsmItem blank() {
        return AsmItem();
    }

    string toText() const {
        switch (kind) {
            case Kind::Label:
                return text + ":";

            case Kind::Comment:
                return "    ; " + text;

            case Kind::Blank:
                return "";

            case Kind::Instr: {
                string s = "    " + mnemonic;

                for (size_t i = 0; i < ops.size(); i++) {
                    s += (i == 0 ? " " : ", ") + ops[i].str();
                }

                return s;
            }
        }

        return "";
    }
};

#endif
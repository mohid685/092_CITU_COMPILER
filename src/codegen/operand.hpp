#ifndef CG_OPERAND_HPP
#define CG_OPERAND_HPP

#include <string>
using namespace std;

enum class OperandKind { Register, Memory, Immediate, Label };

struct Operand {
    OperandKind kind = OperandKind::Register;
    string text;
    string base;
    string symbol;
    long long disp = 0;
    long long immVal = 0;
    int width = 0;

    static Operand reg(const string& r) {
        Operand o;
        o.kind = OperandKind::Register;
        o.text = r;
        return o;
    }

    static Operand mem(const string& baseReg, int disp) {
        string s = "[" + baseReg;

        if (disp > 0) {
            s += "+" + to_string(disp);
        }
        else if (disp < 0) {
            s += to_string(disp);
        }

        s += "]";

        Operand o;
        o.kind = OperandKind::Memory;
        o.text = s;
        o.base = baseReg;
        o.disp = disp;
        return o;
    }

    static Operand memLabel(const string& label) {
        Operand o;
        o.kind = OperandKind::Memory;
        o.text = "[" + label + "]";
        o.symbol = label;
        return o;
    }

    static Operand imm(long long v) {
        Operand o;
        o.kind = OperandKind::Immediate;
        o.text = to_string(v);
        o.immVal = v;
        return o;
    }

    static Operand label(const string& l) {
        Operand o;
        o.kind = OperandKind::Label;
        o.text = l;
        return o;
    }

    static Operand sized(const Operand& m, int bytes) {
        Operand o = m;
        o.width = bytes;
        const char* p = (bytes == 1) ? "byte" : (bytes == 2) ? "word" : (bytes == 8) ? "qword" : "dword";
        o.text = string(p) + " " + m.text;
        return o;
    }

    const string& str() const {
        return text;
    }
};

#endif
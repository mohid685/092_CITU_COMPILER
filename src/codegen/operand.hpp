#ifndef CG_OPERAND_HPP
#define CG_OPERAND_HPP

#include <string>
using namespace std;

enum class OperandKind { Register, Memory, Immediate, Label };

struct Operand {
    OperandKind kind;
    string text;

    static Operand reg(const string& r) {
        return Operand{ OperandKind::Register, r };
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
        return Operand{ OperandKind::Memory, s };
    }

    static Operand memLabel(const string& label) {
        return Operand{ OperandKind::Memory, "[" + label + "]" };
    }

    static Operand imm(long long v) {
        return Operand{ OperandKind::Immediate, to_string(v) };
    }

    static Operand label(const string& l) {
        return Operand{ OperandKind::Label, l };
    }

    const string& str() const {
        return text;
    }
};

#endif
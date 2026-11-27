#ifndef CG_SYMTAB_HPP
#define CG_SYMTAB_HPP

#include <string>
#include <vector>
#include <unordered_map>

using namespace std;

enum class CGType { Int, Float, Bool, Char, StringT, StructT, Void, Error };

struct StructFieldLayout {
    string name;
    CGType type = CGType::Int;
    int offset = 0;
    int size = 4;
};

struct StructLayout {
    string name;
    vector<StructFieldLayout> fields;
    int totalSize = 0;

    const StructFieldLayout* find(const string& fieldName) const {
        for (const auto& f : fields) {
            if (f.name == fieldName) {
                return &f;
            }
        }
        return nullptr;
    }
};

struct CGSymbol {
    string name;
    CGType type = CGType::Int;
    string structName;

    bool isArray = false;
    int arraySize = 0;
    int elemSize = 4;

    bool isGlobal = false;
    string label;
    int offset = 0;
};

class CodeGenSymbolTable {
public:
    void enterScope();
    void exitScope();
    bool declare(const CGSymbol& sym);
    const CGSymbol* lookup(const string& name) const;

private:
    vector<unordered_map<string, CGSymbol>> scopes_{ {} };
};

#endif
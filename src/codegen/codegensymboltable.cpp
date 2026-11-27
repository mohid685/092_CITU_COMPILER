#include "codegensymboltable.hpp"

void CodeGenSymbolTable::enterScope() {
    scopes_.emplace_back();
}

void CodeGenSymbolTable::exitScope() {
    if (scopes_.size() > 1) {
        scopes_.pop_back();
    }
}

bool CodeGenSymbolTable::declare(const CGSymbol& sym) {
    auto& current = scopes_.back();

    if (current.find(sym.name) != current.end()) {
        return false;
    }

    current[sym.name] = sym;
    return true;
}

const CGSymbol* CodeGenSymbolTable::lookup(const string& name) const {
    for (int i = (int)scopes_.size() - 1; i >= 0; i--) {
        auto it = scopes_[i].find(name);

        if (it != scopes_[i].end()) {
            return &it->second;
        }
    }

    return nullptr;
}
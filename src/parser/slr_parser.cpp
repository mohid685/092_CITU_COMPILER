#include "common.h"
#include "slr_parser.hpp"

int fail(const string& type, const string& message) {
    cout << "\nERROR [" << type << "]: " << message << "\n";
    return 0;
}

namespace {

struct Item {
    int prod;
    int dot;

   bool operator<(const Item& o) const {

        return prod < o.prod || (prod == o.prod && dot < o.dot);
    }

    bool operator==(const Item& o) const {

        return prod == o.prod && dot == o.dot;
    }
};

using ItemSet = set<Item>;

vector<Production> aprods;
int augSym = -1;
int augProdIdx = -1;

vector<ItemSet> states;
map<pair<int,int>, int> trans;
map<pair<int,int>, pair<char,int>> action;
vector<string> conflicts;

string symName(int sym) {
    if (sym == augSym) {
        return "S'";
    }

    return symbols[sym].name;
}

string itemToStr(const Item& it) {
    const Production& p = aprods[it.prod];
    string lhsName;

    if (p.lhs == augSym) {
        lhsName = "S'";
    } else {
        lhsName = symbols[p.lhs].name;
    }

    string s = lhsName + " -> ";

    for (int i = 0; i < (int)p.rhs.size(); i++) {
        if (i == it.dot) {
            s += ". ";
        }

        s += symName(p.rhs[i]) + " ";
    }

    if (it.dot == (int)p.rhs.size()) {
        s += ".";
    }

    return s;
}

ItemSet closure(ItemSet I) {
    bool changed = true;

    while (changed) {
        changed = false;
        vector<Item> toAdd;

        for (const Item& it : I) {
            const Production& p = aprods[it.prod];

            if (it.dot >= (int)p.rhs.size()) {
                continue;
            }

            int sym = p.rhs[it.dot];

            if (sym >= (int)symbols.size() || !symbols[sym].isNT) {
                continue;
            }

            for (int pi = 0; pi < (int)aprods.size(); pi++) {
                if (aprods[pi].lhs == sym) {
                    Item ni{pi, 0};

                    if (I.find(ni) == I.end()) {
                        toAdd.push_back(ni);
                    }
                }
            }
        }

        for (auto& ni : toAdd) {
            if (I.insert(ni).second) {
                changed = true;
            }
        }
    }

    return I;
}

ItemSet gotoSet(const ItemSet& I, int X) {
    ItemSet J;

    for (const Item& it : I) {
        const Production& p = aprods[it.prod];

        if (it.dot < (int)p.rhs.size() && p.rhs[it.dot] == X) {
            J.insert(Item{it.prod, it.dot + 1});
        }
    }

    if (J.empty()) {
        return J;
    }

    return closure(J);
}

int recordAction(int state, int sym, pair<char,int> newAction) {
    auto key = make_pair(state, sym);
    auto existing = action.find(key);

    if (existing == action.end()) {
        action[key] = newAction;

        return 0;
    }

    if (existing->second == newAction) {
        return 0;
    }

    auto describe = [](pair<char,int> a) {
        if (a.first == 's') {
            return "shift " + to_string(a.second);
        }

        if (a.first == 'a') {
            return string("accept");
        }

        return "reduce by (" + prodToStr(a.second) + ")";
    };

    conflicts.push_back("state " + to_string(state) + ", symbol '" + symName(sym) +
                         "': " + describe(existing->second) + "  vs  " + describe(newAction) +
                         "  (keeping the first)");

    return 1;
}

} // namespace

int buildSLRTable() {
    aprods = prods;
    augSym = (int)symbols.size();

    Production augProd;
    augProd.lhs = augSym;
    augProd.rhs = { startSym };
    aprods.push_back(augProd);
    augProdIdx = (int)aprods.size() - 1;

    states.clear();
    trans.clear();
    action.clear();
    conflicts.clear();

    ItemSet start = closure(ItemSet{ Item{augProdIdx, 0} });
    states.push_back(start);

    for (size_t i = 0; i < states.size(); i++) {
        set<int> seen;

        for (const Item& it : states[i]) {
            const Production& p = aprods[it.prod];

            if (it.dot < (int)p.rhs.size()) {
                seen.insert(p.rhs[it.dot]);
            }
        }

        for (int X : seen) {
            ItemSet J = gotoSet(states[i], X);

            if (J.empty()) {
                continue;
            }

            int target = -1;

            for (size_t j = 0; j < states.size(); j++) {
                if (states[j] == J) {
                    target = (int)j;
                    break;
                }
            }

            if (target == -1) {
                states.push_back(J);
                target = (int)states.size() - 1;
            }

            trans[{(int)i, X}] = target;
        }
    }

    int conflictCount = 0;

    for (size_t i = 0; i < states.size(); i++) {
        for (const Item& it : states[i]) {
            const Production& p = aprods[it.prod];

            if (it.dot < (int)p.rhs.size()) {
                int sym = p.rhs[it.dot];

                if (symbols[sym].isNT) {
                    continue;
                }

                auto t = trans.find({(int)i, sym});

                if (t == trans.end()) {
                    continue;
                }

                conflictCount += recordAction((int)i, sym, {'s', t->second});
            }
            else if (it.prod == augProdIdx) {
                conflictCount += recordAction((int)i, dollarSym, {'a', 0});
            }
            else {
                for (int a : follow[p.lhs]) {
                    conflictCount += recordAction((int)i, a, {'r', it.prod});
                }
            }
        }
    }

    return conflictCount;
}

void writeSLRStatesTXT(const string& path) {
    ofstream out(path);

    if (!out.is_open()) {
        return;
    }

    out << "SLR(1) CANONICAL LR(0) ITEM SETS\n";
    out << "=================================\n\n";

    for (size_t i = 0; i < states.size(); i++) {
        out << "State " << i << ":\n";

        for (const Item& it : states[i]) {
            out << "  " << itemToStr(it) << "\n";
        }

        out << "\n";
    }
}

void writeSLRTableTXT(const string& path) {
    ofstream out(path);

    if (!out.is_open()) {
        return;
    }

    out << "SLR(1) ACTION / GOTO TABLE\n";
    out << "==========================\n\n";

    vector<int> terms, nonterms;

    for (int i = 0; i < (int)symbols.size(); i++) {
        if (symbols[i].isNT) {
            nonterms.push_back(i);
        }
        else {
            terms.push_back(i);
        }
    }

    out << "State";

    for (int t : terms) {
        out << "\t" << symbols[t].name;
    }

    out << "\t||";

    for (int nt : nonterms) {
        out << "\t" << symbols[nt].name;
    }

    out << "\n";

    for (size_t s = 0; s < states.size(); s++) {
        out << s;

        for (int t : terms) {
            auto it = action.find({(int)s, t});
            out << "\t";

            if (it != action.end()) {
                if (it->second.first == 's') {
                    out << "s" << it->second.second;
                }
                else if (it->second.first == 'r') {
                    out << "r" << it->second.second;
                }
                else {
                    out << "acc";
                }
            }
            else {
                out << "-";
            }
        }

        out << "\t||";

        for (int nt : nonterms) {
            auto g = trans.find({(int)s, nt});
            out << "\t";

            if (g != trans.end()) {
                out << to_string(g->second);
            }
            else {
                out << "-";
            }
        }

        out << "\n";
    }

    out << "\nLEGEND (production index : rule) -- same numbering as the LL(1) table\n";
    out << "---------------------------------------------------------------------\n";

    for (int p = 0; p < (int)prods.size(); p++) {
        out << p << "   : " << prodToStr(p) << "\n";
    }
}

void printSLRConflicts(ostream& out) {
    for (const auto& c : conflicts) {
        out << "  " << c << "\n";
    }
}

int parseSLR(const string& tracePath) {
    ofstream trace(tracePath);
    trace << "SLR(1) PARSE TRACE (state stack, symbol stack, input, action)\n";
    trace << string(80, '-') << "\n";

    vector<int> stateStack = { 0 };
    vector<int> symStack;
    size_t ip = 0;
    int step = 0;

    auto remainingInput = [&]() {
        string s;

        for (size_t k = ip; k < input.size(); k++) {
            s += symbols[input[k]].name + " ";
        }

        return s;
    };

    auto stackStr = [&]() {
        string s = "0";

        for (size_t k = 0; k < symStack.size(); k++) {
            s += " " + symbols[symStack[k]].name + " " + to_string(stateStack[k + 1]);
        }

        return s;
    };

    while (true) {
        int s = stateStack.back();
        int a;

        if (ip < input.size()) {
            a = input[ip];
        }
        else {
            a = dollarSym;
        }

        auto it = action.find({s, a});

        step++;
        trace << step << " | " << stackStr() << " | " << remainingInput() << " | ";

        if (it == action.end()) {
            string tokLex;

            if (ip < tokens.size()) {
                tokLex = tokens[ip].lexeme;
            }
            else {
                tokLex = "$";
            }

            int tokLine;

            if (ip < tokens.size()) {
                tokLine = tokens[ip].line;
            }
            else {
                if (tokens.empty()) {
                    tokLine = 0;
                }
                else {
                    tokLine = tokens.back().line;
                }
            }

            trace << "ERROR: no action for state " << s << " on '" << symbols[a].name << "'\n";

            fail("SYNTAX ERROR", "line " + to_string(tokLine) + " (token #" + to_string(ip + 1) +
                                  " '" + tokLex + "'): no SLR action for state " +
                                  to_string(s) + " on '" + symbols[a].name + "'");

            return 0;
        }

        char kind = it->second.first;
        int val = it->second.second;

        if (kind == 's') {
            trace << "shift " << val << "\n";
            symStack.push_back(a);
            stateStack.push_back(val);
            ip++;
        }
        else if (kind == 'r') {
            trace << "reduce by (" << prodToStr(val) << ")\n";
            const Production& p = prods[val];
            int n = (int)p.rhs.size();

            for (int k = 0; k < n; k++) {
                stateStack.pop_back();
                symStack.pop_back();
            }

            int top = stateStack.back();
            auto g = trans.find({top, p.lhs});

            if (g == trans.end()) {
                trace << "ERROR: no GOTO from state " << top << " on '" << symbols[p.lhs].name << "'\n";

                fail("SYNTAX ERROR", "internal: no GOTO from state " + to_string(top) +
                                      " on '" + symbols[p.lhs].name + "'");

                return 0;
            }

            symStack.push_back(p.lhs);
            stateStack.push_back(g->second);
        }
        else {
            trace << "ACCEPT\n";

            return 1;
        }
    }
}
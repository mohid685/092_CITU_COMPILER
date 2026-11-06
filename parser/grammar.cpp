#include "common.h"

vector<Symbol> symbols;
map<string, int> symbolIndex;
vector<Production> prods;

int startSym  = -1;
int dollarSym = -1;

int findSym(const string& name) {
    map<string, int>::iterator it = symbolIndex.find(name);

    if (it == symbolIndex.end())
        return -1;

    return it->second;
}

static int addSym(const string& name, bool isNT) {
    Symbol s;

    s.name = name;
    s.isNT = isNT;

    symbols.push_back(s);

    int id = (int)symbols.size() - 1;

    symbolIndex[name] = id;

    return id;
}

string prodToStr(int p) {
    string s = symbols[prods[p].lhs].name + " ->";

    if (prods[p].rhs.empty())
        s += " eps";

    for (int i = 0; i < prods[p].rhs.size(); i++)
        s += " " + symbols[prods[p].rhs[i]].name;

    return s;
}

static vector<string> splitWords(string line) {
    
    int hash = line.find('#');
    
    if (hash != -1)
        line = line.substr(0, hash);

    vector<string> words;
    istringstream in(line);
    string w;

    while (in >> w)
        words.push_back(w);

    return words;
}

int loadGrammar(const string& path) {
    ifstream file(path.c_str());

    if (!file)
        return fail("FILE", "cannot open grammar file '" + path + "'");

    vector<vector<string> > lines;
    string text;

    while (getline(file, text))
        lines.push_back(splitWords(text));

    symbols.clear();
    symbolIndex.clear();
    prods.clear();

    startSym  = -1;
    dollarSym = addSym("$", false);

    for (int i = 0; i < lines.size(); i++) {
        vector<string>& w = lines[i];

        if (w.empty() || w[0] == "|")
            continue;

        if (w.size() < 2 || w[1] != "->")
            return fail("GRAMMAR", "line " + to_string(i + 1) + ": expected 'NonTerminal -> ...'");

        int s = findSym(w[0]);

        if (s < 0) {
            s = addSym(w[0], true);

            if (startSym < 0)
                startSym = s;
        }
    }

    if (startSym < 0)
        return fail("GRAMMAR", "grammar file has no rules");

    int lhs = -1;

    for (int i = 0; i < lines.size(); i++) {
        vector<string>& w = lines[i];

        if (w.empty())
            continue;

        int start;

        if (w[0] == "|") {
            if (lhs < 0)
                return fail("GRAMMAR", "line " + to_string(i + 1) + ": '|' before any rule");

            start = 1;
        } else {
            lhs   = findSym(w[0]);
            start = 2;
        }

        Production p;

        p.lhs = lhs;

        prods.push_back(p);

        for (int k = start; k < w.size(); k++) {
            if (w[k] == "|") {
                Production q;

                q.lhs = lhs;

                prods.push_back(q);
            } else if (w[k] != "eps") {
                int s = findSym(w[k]);

                if (s < 0)
                    s = addSym(w[k], false);

                prods.back().rhs.push_back(s);
            }
        }
    }

    return 1;
}

// void printGrammar() {
//     cout << "\n=== PRODUCTIONS (" << prods.size() << ") ===\n";

//     for (int p = 0; p < prods.size(); p++)
//         cout << setw(3) << p << ": " << prodToStr(p) << "\n";

//     cout << "\n=== TERMINALS (check for typos in non-terminal names!) ===\n";

//     int count = 0;

//     for (int s = 0; s < symbols.size(); s++)
//         if (!symbols[s].isNT) {
//             cout << symbols[s].name << " ";
//             count++;
//         }

//     cout << "\n(" << count << " terminals)\n";
// }
#include "common.h"
#include <algorithm>

vector<vector<int> > table;
static int conflicts = 0;

static void setCell(int A, int t, int p) {
    if (table[A][t] == -1) {
        table[A][t] = p;
        return;
    }

    if (table[A][t] == p)
        return;

    cout << "CONFLICT in M[" << symbols[A].name << ", " << symbols[t].name << "]:\n"
         << "   " << table[A][t] << ": " << prodToStr(table[A][t]) << "\n"
         << "   " << p           << ": " << prodToStr(p)           << "\n";

    conflicts++;
}

int buildTable() {
    int n = symbols.size();

    table.assign(n, vector<int>(n, -1));

    conflicts = 0;

    for (int p = 0; p < prods.size(); p++) {
        int A = prods[p].lhs;
        set<int> f;
        bool canBeEmpty = firstOfSeq(prods[p].rhs, f);

        for (set<int>::iterator it = f.begin(); it != f.end(); ++it)
            setCell(A, *it, p);

        if (canBeEmpty)
            for (set<int>::iterator it = follow[A].begin(); it != follow[A].end(); ++it)
                setCell(A, *it, p);
    }

    return conflicts;
}

// void printTable() {
//     cout << "\n=== PARSING TABLE  M[NonTerminal, Terminal] = production ===\n";

//     for (int A = 0; A < symbols.size(); A++) {
//         if (!symbols[A].isNT)
//             continue;

//         cout << "\n-- row " << symbols[A].name << " --\n";

//         for (int t = 0; t < symbols.size(); t++) {
//             if (symbols[t].isNT || table[A][t] < 0)
//                 continue;

//             cout << "  M[" << symbols[A].name << ", " << symbols[t].name << "] = "
//                  << table[A][t] << " : " << prodToStr(table[A][t]) << "\n";
//         }
//     }
// }

void writeTableTXT(const string& path) {
    ofstream out(path.c_str());

    if (!out) {
        cout << "warning: cannot write " << path << "\n";
        return;
    }

    vector<int> nts, ts;

    for (int s = 0; s < (int)symbols.size(); s++) {
        if (symbols[s].isNT)
            nts.push_back(s);
        else
            ts.push_back(s);
    }

    int rowLabelW = 4;

    for (int i = 0; i < (int)nts.size(); i++)
        rowLabelW = max(rowLabelW, (int)symbols[nts[i]].name.size() + 2);

    int colW = 4;

    for (int i = 0; i < (int)ts.size(); i++)
        colW = max(colW, (int)symbols[ts[i]].name.size() + 2);

    out << "PARSING TABLE  M[NonTerminal, Terminal] = production index\n";
    out << string(rowLabelW + colW * (int)ts.size(), '=') << "\n\n";

    out << left << setw(rowLabelW) << "";

    for (int j = 0; j < (int)ts.size(); j++)
        out << left << setw(colW) << symbols[ts[j]].name;

    out << "\n";

    for (int i = 0; i < (int)nts.size(); i++) {
        int A = nts[i];

        out << left << setw(rowLabelW) << symbols[A].name;

        for (int j = 0; j < (int)ts.size(); j++) {
            int t = ts[j];

            if (table[A][t] < 0)
                out << left << setw(colW) << "-";
            else
                out << left << setw(colW) << table[A][t];
        }

        out << "\n";
    }

    out << "\n\nLEGEND (production index : rule)\n";
    out << "---------------------------------\n";

    for (int p = 0; p < (int)prods.size(); p++)
        out << setw(3) << p << " : " << prodToStr(p) << "\n";

    cout << "Parsing table saved to: " << path << "\n";
}
#include "common.h"

vector<set<int>> first;
vector<set<int>> follow;
vector<bool> nullable;

int checkLeftRecursion() {
    int n = symbols.size();
    vector<vector<bool> > reach(n, vector<bool>(n, false));

    for (int p = 0; p < prods.size(); p++) {
        int A = prods[p].lhs;

        for (int i = 0; i < prods[p].rhs.size(); i++) {
            int X = prods[p].rhs[i];

            if (!symbols[X].isNT)
                break;                     

            reach[A][X] = true;

            if (!nullable[X])
                break;
        }
    }

    for (int k = 0; k < n; k++)
        for (int i = 0; i < n; i++)
            if (reach[i][k])
                for (int j = 0; j < n; j++)
                    if (reach[k][j])
                        reach[i][j] = true;

    int count = 0;

    for (int A = 0; A < n; A++) {
        if (symbols[A].isNT && reach[A][A]) {
            cout << "LEFT RECURSION: " << symbols[A].name << " can derive "
                 << symbols[A].name << " ... (fix with A -> beta A', A' -> alpha A' | eps)\n";
            count++;
        }
    }

    return count;
}

static bool addAll(set<int>& dst, const set<int>& src) {
    int before = dst.size();

    dst.insert(src.begin(), src.end());

    return dst.size() != before;
}

bool firstOfSeq(const vector<int>& seq, set<int>& out) {
    out.clear();

    for (int i = 0; i < seq.size(); i++) {
        addAll(out, first[seq[i]]);

        if (!nullable[seq[i]])
            return false;
    }

    return true;
}

void computeFirstFollow() {
    int n = symbols.size();

    first.assign(n, set<int>());
    follow.assign(n, set<int>());
    nullable.assign(n, false);

    for (int s = 0; s < n; s++)
        if (!symbols[s].isNT)
            first[s].insert(s);

    bool changed = true;

    while (changed) {
        changed = false;

        for (int p = 0; p < prods.size(); p++) {
            int A = prods[p].lhs;
            bool allEmpty = true;

            for (int i = 0; i < prods[p].rhs.size(); i++) {
                int X = prods[p].rhs[i];

                if (addAll(first[A], first[X]))
                    changed = true;

                if (!nullable[X]) {
                    allEmpty = false;
                    break;
                }
            }

            if (allEmpty && !nullable[A]) {
                nullable[A] = true;
                changed = true;
            }
        }
    }

    follow[startSym].insert(dollarSym);

    changed = true;

    while (changed) {
        changed = false;

        for (int p = 0; p < prods.size(); p++) {
            int A = prods[p].lhs;

            for (int i = 0; i < prods[p].rhs.size(); i++) {
                int B = prods[p].rhs[i];

                if (!symbols[B].isNT)
                    continue;

                bool restEmpty = true;

                for (int j = i + 1; j < prods[p].rhs.size(); j++) {
                    int X = prods[p].rhs[j];

                    if (addAll(follow[B], first[X]))
                        changed = true;

                    if (!nullable[X]) {
                        restEmpty = false;
                        break;
                    }
                }

                if (restEmpty && addAll(follow[B], follow[A]))
                    changed = true;
            }
        }
    }
}

void printFirstFollow(ostream& out) {
    out << "\n=== FIRST SETS ===\n";

    for (int s = 0; s < symbols.size(); s++) {
        if (!symbols[s].isNT)
            continue;

        out << "FIRST(" << symbols[s].name << ") = {";

        for (set<int>::iterator it = first[s].begin(); it != first[s].end(); ++it)
            out << " " << symbols[*it].name;

        if (nullable[s])
            out << " eps";

        out << " }\n";
    }

    out << "\n=== FOLLOW SETS ===\n";

    for (int s = 0; s < symbols.size(); s++) {
        if (!symbols[s].isNT)
            continue;

        out << "FOLLOW(" << symbols[s].name << ") = {";

        for (set<int>::iterator it = follow[s].begin(); it != follow[s].end(); ++it)
            out << " " << symbols[*it].name;

        out << " }\n";
    }
}
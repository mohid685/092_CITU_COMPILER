#include "common.h"
#include <stack>
#include <algorithm>

static stack<int> pstack;
static int ip = 0;

static vector<string> logStack;
static vector<string> logInput;
static vector<string> logAction;
static string         lastError;

int fail(const string& type, const string& message) {
    lastError = "ERROR [" + type + "]: " + message;

    cout << "\n" << lastError << "\n";

    return 0;
}

static string stackStr() {
    string s;

    stack<int> temp = pstack;
    vector<int> items;

    while (!temp.empty()) {
        items.push_back(temp.top());
        temp.pop();
    }

    reverse(items.begin(), items.end());

    for (int i = 0; i < (int)items.size(); i++) {
        s += symbols[items[i]].name;

        if (i + 1 < (int)items.size())
            s += " ";
    }

    return s;
}

static string inputStr() {
    string s;

    for (int i = ip; i < (int)input.size(); i++) {
        s += symbols[input[i]].name;

        if (i + 1 < (int)input.size())
            s += " ";
    }

    return s;
}

static void addRow(const string& action) {
    logStack.push_back(stackStr());
    logInput.push_back(inputStr());
    logAction.push_back(action);
}

static string where() {
    if (ip >= (int)tokens.size())
        return "end of input";

    string num = to_string(ip + 1);

    if (tokens[ip].line > 0)
        return "line " + to_string(tokens[ip].line) +
               " (token #" + num + " '" + tokens[ip].lexeme + "')";

    return "token #" + num + " '" + tokens[ip].lexeme + "'";
}

static string expectedStr(int A) {
    string s;

    for (int t = 0; t < (int)symbols.size(); t++) {
        if (!symbols[t].isNT && table[A][t] >= 0)
            s += symbols[t].name + " ";
    }

    return s;
}

static void writeTraceTXT(const string& path, int ok) {
    ofstream out(path.c_str());

    if (!out) {
        cout << "warning: cannot write " << path << "\n";
        return;
    }

    int wStep  = 4;
    int wStack = 20;
    int wInput = 5;

    wStep = max(wStep, (int)to_string(logStack.size()).size());

    for (int i = 0; i < (int)logStack.size(); i++) {
        wStack = max(wStack, (int)logStack[i].size());
        wInput = max(wInput, (int)logInput[i].size());
    }

    int total = wStep + wStack + wInput + 40;

    out << "PARSE TRACE (stack, input, action)\n";
    out << string(total, '=') << "\n";

    out << left << setw(wStep) << "Step" << " | "
        << setw(wStack) << "Stack (top at right)" << " | "
        << setw(wInput) << "Input" << " | "
        << "Action" << "\n";

    out << string(total, '-') << "\n";

    for (int i = 0; i < (int)logStack.size(); i++) {
        out << left << setw(wStep) << (i + 1) << " | "
            << setw(wStack) << logStack[i] << " | "
            << setw(wInput) << logInput[i] << " | "
            << logAction[i] << "\n";
    }

    out << string(total, '-') << "\n";

    if (ok)
        out << "RESULT: ACCEPTED (1)\n";
    else
        out << lastError << "\nRESULT: REJECTED (0)\n";

    cout << "Parse trace (stack, input, action) saved to: " << path << "\n";
}

static int runParse() {
    while (!pstack.empty())
        pstack.pop();

    pstack.push(dollarSym);
    pstack.push(startSym);

    ip = 0;

    while (true) {
        int X = pstack.top();
        int a = input[ip];

        if (X == dollarSym) {
            if (a == dollarSym) {
                addRow("ACCEPT");
                return 1;
            }

            addRow("ERROR");

            return fail(
                "TRAILING TOKENS",
                "stack is empty but input remains at " + where()
            );
        }

        if (!symbols[X].isNT) {

            if (X == a) {
                addRow("match " + symbols[X].name);

                pstack.pop();
                ip++;

                continue;
            }

            addRow("ERROR");

            if (a == dollarSym) {
                return fail(
                    "UNEXPECTED EOF",
                    "input ended but '" + symbols[X].name + "' was expected"
                );
            }

            return fail(
                "MISMATCH",
                where() + ": expected '" + symbols[X].name +
                "' but found '" + symbols[a].name + "'"
            );
        }

        int p = table[X][a];

        if (p < 0) {
            addRow("ERROR");

            if (a == dollarSym) {
                return fail(
                    "UNEXPECTED EOF",
                    "input ended while parsing " + symbols[X].name +
                    "; expected one of: " + expectedStr(X)
                );
            }

            return fail(
                "SYNTAX ERROR",
                where() + ": unexpected '" + symbols[a].name +
                "' while parsing " + symbols[X].name +
                "; expected one of: " + expectedStr(X)
            );
        }

        addRow("M[" + symbols[X].name + ", " + symbols[a].name + "]: " + prodToStr(p));

        pstack.pop();

        for (int i = (int)prods[p].rhs.size() - 1; i >= 0; i--)
            pstack.push(prods[p].rhs[i]);
    }
}

int parse(const string& tracePath) {
    logStack.clear();
    logInput.clear();
    logAction.clear();
    lastError = "";

    int ok = runParse();

    writeTraceTXT(tracePath, ok);

    return ok;
}
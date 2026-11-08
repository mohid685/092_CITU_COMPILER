#include "common.h"

vector<Token> tokens;
vector<int> input;

int readTokens(const string& path) {
    ifstream file(path.c_str());

    if (!file)
        return fail("FILE", "cannot open token file '" + path + "'");

    tokens.clear();

    string type, lexeme, lineStr;

    while (file >> type) {
        if (type.compare(0, 3, "---") == 0)
            continue;

        if (type == "TOKEN_TYPE") {
            file >> lexeme >> lineStr;   // consume header's "LEXEME" and "LINE" words
            continue;
        }

        if (!(file >> lexeme))
            return fail("FILE", "token type '" + type + "' at position " + to_string(tokens.size() + 1) + " has no lexeme");

        if (!(file >> lineStr))
            return fail("FILE", "token '" + lexeme + "' at position " + to_string(tokens.size() + 1) + " has no line number");

        Token t;

        t.type   = type;
        t.lexeme = lexeme;
        t.line   = stoi(lineStr);
        t.term   = -1;

        tokens.push_back(t);
    }

    return 1;
}

static bool contains(const string& s, const string& part) {
    return s.find(part) != string::npos;
}

static bool isClassName(const string& s) {
    return s == "id" || s == "num" || s == "str" || s == "chr";
}

static int findTerminal(const string& name) {
    int s = findSym(name);

    if (s >= 0 && !symbols[s].isNT)
        return s;

    return -1;
}

static int classify(const Token& t) {
    if (contains(t.type, "NUM") || contains(t.type, "INT") ||
        contains(t.type, "FLOAT") || contains(t.type, "CONST"))
        return findTerminal("num");

    if (contains(t.type, "STR"))
        return findTerminal("str");

    if (contains(t.type, "CHAR"))
        return findTerminal("chr");

    int s = findTerminal(t.lexeme);

    if (s >= 0 && s != dollarSym && !isClassName(t.lexeme))
        return s;

    if (contains(t.type, "IDENT"))
        return findTerminal("id");

    return -1;
}

int classifyAll() {
    input.clear();

    for (int i = 0; i < tokens.size(); i++) {
        tokens[i].term = classify(tokens[i]);

        if (tokens[i].term < 0)
            return fail("LEXICAL", "token #" + to_string(i + 1) + ": cannot map " +
                                   tokens[i].type + " '" + tokens[i].lexeme +
                                   "' to any grammar terminal");

        input.push_back(tokens[i].term);
    }

    input.push_back(dollarSym);

    return 1;
}
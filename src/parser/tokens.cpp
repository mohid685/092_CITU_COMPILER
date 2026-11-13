#include "common.h"
#include <iomanip>

vector<Token> tokens;
vector<int> input;

static const char* TYPE_NAMES[9] = {
    "KEYWORD", "IDENTIFIER", "OPERATOR", "CONSTANT", "STRING_LITERAL",
    "CHAR_LITERAL", "PUNCTUATOR", "PREPROCESSOR", "ERROR"
};

int readTokens(const string& path) {
    ifstream file(path.c_str());

    if (!file)
        return fail("FILE", "cannot open token stream '" + path + "'");

    string magic;
    int version = 0;
    file >> magic >> version;
    if (!file || magic != "CITU-TOKENS" || version != 1)
        return fail("FILE", "'" + path + "' is not a valid CITU-TOKENS v1 stream");

    string countLabel;
    size_t count = 0;
    file >> countLabel >> count;
    if (!file || countLabel != "COUNT")
        return fail("FILE", "'" + path + "' is missing its COUNT record");

    tokens.clear();

    for (size_t i = 0; i < count; i++) {
        string record, type, lexeme;
        int line = 0;
        int sourceOffset = 0;
        size_t byteCount = 0;
        file >> record >> type >> line >> sourceOffset >> byteCount >> quoted(lexeme);

        if (!file || record != "TOKEN")
            return fail("FILE", "CITU-TOKENS stream '" + path + "' is malformed at token #" + to_string(i + 1));
        if (byteCount != lexeme.size())
            return fail("FILE", "CITU-TOKENS stream '" + path + "' has an invalid byte count at token #" + to_string(i + 1));

        Token t;
        t.type   = type;
        t.lexeme = lexeme;
        t.line   = line;
        t.term   = -1;

        tokens.push_back(t);
    }

    string end;
    file >> end;
    if (!file || end != "END")
        return fail("FILE", "CITU-TOKENS stream '" + path + "' is missing END");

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

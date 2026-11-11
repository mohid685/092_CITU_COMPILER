#include "common.h"
#include <cstdint>

vector<Token> tokens;
vector<int> input;

static const char* TYPE_NAMES[9] = {
    "KEYWORD", "IDENTIFIER", "OPERATOR", "CONSTANT", "STRING_LITERAL",
    "CHAR_LITERAL", "PUNCTUATOR", "PREPROCESSOR", "ERROR"
};

int readTokens(const string& path) {
    ifstream file(path.c_str(), ios::binary);

    if (!file)
        return fail("FILE", "cannot open token stream '" + path + "'");

    char magic[4];
    file.read(magic, 4);

    if (!file || string(magic, 4) != "CTOK")
        return fail("FILE", "'" + path + "' is not a valid CTOK token stream");

    uint16_t version = 0;
    file.read(reinterpret_cast<char*>(&version), sizeof(version));

    uint32_t count = 0;
    file.read(reinterpret_cast<char*>(&count), sizeof(count));

    tokens.clear();

    for (uint32_t i = 0; i < count; i++) {
        uint8_t code = 0;
        file.read(reinterpret_cast<char*>(&code), sizeof(code));

        uint32_t line = 0;
        file.read(reinterpret_cast<char*>(&line), sizeof(line));

        uint16_t len = 0;
        file.read(reinterpret_cast<char*>(&len), sizeof(len));

        string lexeme(len, '\0');
        if (len > 0) file.read(&lexeme[0], len);

        if (!file)
            return fail("FILE", "CTOK stream '" + path + "' truncated at token #" + to_string(i + 1));

        Token t;
        t.type   = (code < 9) ? TYPE_NAMES[code] : "UNKNOWN";
        t.lexeme = lexeme;
        t.line   = static_cast<int>(line);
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
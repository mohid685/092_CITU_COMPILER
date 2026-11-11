#include "lexer.hpp"
#include <fstream>
#include <iostream>
#include <cctype>
#include <cstdint>

regex Lexer::identifierShapeRegex("^[A-Za-z_][A-Za-z0-9_]*$");
regex Lexer::keywordRegex(
    "^(shuru|khatam|agar|warna|jabtak|liye|nikalo|jari|wapas|likho|padho|"
    "kaam|aur|ya|nahi|sach|jhoot|int|float|char|bool|void|dhacha)$"
);
regex Lexer::hexRegex("^0[xX][0-9A-Fa-f]+$");
regex Lexer::octalRegex("^0[0-7]+$");
regex Lexer::floatRegex("^[0-9]+\\.[0-9]+$|^\\.[0-9]+$");
regex Lexer::decimalRegex("^[0-9]+$");
regex Lexer::operatorRegex(
    "^(<<=|>>=|\\+=|-=|<=|>=|==|!=|&&|\\|\\||<<|>>|\\+\\+|--|->|[+\\-*/%=<>!&|^~?])$"
);
regex Lexer::punctuatorRegex("^[(){}\\[\\];,.:]$");

string tokenTypeToString(TokenType type) {
    
    switch (type) {

        case TokenType::KEYWORD:
            return "KEYWORD";

        case TokenType::IDENTIFIER:
            return "IDENTIFIER";

        case TokenType::OPERATOR:
            return "OPERATOR";

        case TokenType::CONSTANT:
            return "CONSTANT";

        case TokenType::STRING_LITERAL:
            return "STRING_LITERAL";

        case TokenType::CHAR_LITERAL:
            return "CHAR_LITERAL";

        case TokenType::PUNCTUATOR:
            return "PUNCTUATOR";

        case TokenType::PREPROCESSOR:
            return "PREPROCESSOR";

        case TokenType::ERROR_TOKEN:
            return "ERROR";

        default:
            return "UNKNOWN";
    }
}

Lexer::Lexer(const string& sourceCode)
    : source(sourceCode), pos(0), line(1) {}


bool Lexer::isAtEnd() {
    return pos >= (int)source.size();
}

char Lexer::currentChar() {

    if (isAtEnd()) {

        return '\0';
    }
    return source[pos];
}

char Lexer::peekChar(int offset) {

    int idx = pos + offset;

    if (idx >= (int)source.size()) {

        return '\0';
    }
    return source[idx];
}

void Lexer::advance() {

    if (isAtEnd()) {
        return;
    }

    if (source[pos] == '\n') {
        line++;
    }
    pos++;
}

void Lexer::skipWhitespaceAndComments() {

    while (!isAtEnd()) {
        char c = currentChar();

        if (isspace((unsigned char)c)) {
            advance();
            continue;
        }

        if (c == '/' && peekChar() == '/') {
            while (!isAtEnd() && currentChar() != '\n') {
                advance();
            }
            continue;
        }

        if (c == '/' && peekChar() == '*') {
            int startIndex = pos;
            int startLine = line;
            advance();
            advance();
            while (!isAtEnd() && !(currentChar() == '*' && peekChar() == '/')) {
                advance();
            }
            if (isAtEnd()) {
                tokens.push_back(makeError("Unterminated multi-line comment (EOF reached)", startIndex, startLine));
                return;
            }
            advance();
            advance();
            continue;
        }

        break;
    }
}


LexToken Lexer::makeError(const string& message, int startIndex, int atLine) {
    return LexToken(TokenType::ERROR_TOKEN, message, atLine, startIndex);
}

LexToken Lexer::scanIdentifierOrKeyword() {

    int startIndex = pos;
    int startLine = line;
    string lexeme;

    lexeme += currentChar();
    advance();

    while (!isAtEnd() && (isalnum((unsigned char)currentChar()) || currentChar() == '_')) {

        lexeme += currentChar();
        advance();
    }

    if (!regex_match(lexeme, identifierShapeRegex)) {

        return makeError("Malformed identifier '" + lexeme + "'", startIndex, startLine);
    }

    if (regex_match(lexeme, keywordRegex)) {

        return LexToken(TokenType::KEYWORD, lexeme, startLine, startIndex);
    }

    return LexToken(TokenType::IDENTIFIER, lexeme, startLine, startIndex);
}

LexToken Lexer::scanLeadingDotFloat(int startIndex, int startLine) {

    string lexeme;
    lexeme += currentChar();

    advance();

    while (!isAtEnd() && isdigit((unsigned char)currentChar())) {
        lexeme += currentChar();
        advance();
    }

    if (regex_match(lexeme, floatRegex)) {
        return LexToken(TokenType::CONSTANT, lexeme, startLine, startIndex);
    }
    return makeError("Malformed float constant '" + lexeme + "'", startIndex, startLine);
}

LexToken Lexer::scanHexNumber(int startIndex, int startLine) {

    string lexeme;
    lexeme += currentChar();

    advance();

    lexeme += currentChar();
    advance();


    while (!isAtEnd() && isxdigit((unsigned char)currentChar())) {
        lexeme += currentChar();
        advance();
    }


    if (regex_match(lexeme, hexRegex)) {
        return LexToken(TokenType::CONSTANT, lexeme, startLine, startIndex);
    }
    return makeError("Malformed hex constant '" + lexeme + "'", startIndex, startLine);
}

LexToken Lexer::scanOctalNumber(int startIndex, int startLine) {

    string lexeme;
    lexeme += currentChar();

    advance();

    while (!isAtEnd() && currentChar() >= '0' && currentChar() <= '7') {
        lexeme += currentChar();
        advance();
    }

    if (!isAtEnd() && (isdigit((unsigned char)currentChar()) || currentChar() == '.')) {

        while (!isAtEnd() && isdigit((unsigned char)currentChar())) {
            lexeme += currentChar();
            advance();
        }

        if (!isAtEnd() && currentChar() == '.') {
            lexeme += currentChar();

            advance();

            while (!isAtEnd() && isdigit((unsigned char)currentChar())) {
                lexeme += currentChar();
                advance();
            }
            if (regex_match(lexeme, floatRegex)) {
                return LexToken(TokenType::CONSTANT, lexeme, startLine, startIndex);
            }
            return makeError("Malformed float constant '" + lexeme + "'", startIndex, startLine);
        }
        return makeError("Malformed numeric constant '" + lexeme + "'", startIndex, startLine);
    }


    if (regex_match(lexeme, octalRegex)) {
        return LexToken(TokenType::CONSTANT, lexeme, startLine, startIndex);
    }
    return makeError("Malformed octal constant '" + lexeme + "'", startIndex, startLine);
}

LexToken Lexer::scanDecimalNumber(int startIndex, int startLine) {

    string lexeme;

    while (!isAtEnd() && isdigit((unsigned char)currentChar())) {
        lexeme += currentChar();
        advance();
    }

    bool isFloat = false;
    if (!isAtEnd() && currentChar() == '.' && isdigit((unsigned char)peekChar())) {

        isFloat = true;
        lexeme += currentChar();

        advance();

        while (!isAtEnd() && isdigit((unsigned char)currentChar())) {
            lexeme += currentChar();
            advance();
        }
    }

    if (isFloat) {

        if (regex_match(lexeme, floatRegex)) {
            return LexToken(TokenType::CONSTANT, lexeme, startLine, startIndex);
        }
        return makeError("Malformed float constant '" + lexeme + "'", startIndex, startLine);
    }

    if (regex_match(lexeme, decimalRegex)) {
        return LexToken(TokenType::CONSTANT, lexeme, startLine, startIndex);
    }
    return makeError("Malformed numeric constant '" + lexeme + "'", startIndex, startLine);
}


LexToken Lexer::scanNumber() {

    int startIndex = pos;
    int startLine = line;

    if (currentChar() == '.' && isdigit((unsigned char)peekChar())) {
        return scanLeadingDotFloat(startIndex, startLine);
    }

    if (currentChar() == '0' && (peekChar() == 'x' || peekChar() == 'X')) {
        return scanHexNumber(startIndex, startLine);
    }

    if (currentChar() == '0' && isdigit((unsigned char)peekChar())) {
        return scanOctalNumber(startIndex, startLine);
    }

    return scanDecimalNumber(startIndex, startLine);
}

LexToken Lexer::scanStringLiteral() {

    int startIndex = pos;
    int startLine = line;
    string lexeme;

    lexeme += currentChar();
    advance();

    while (!isAtEnd() && currentChar() != '"') {

        if (currentChar() == '\\' && !isAtEnd()) {

            lexeme += currentChar();
            advance();
            if (!isAtEnd()) {

                lexeme += currentChar();
                advance();
            }
            continue;
        }
        if (currentChar() == '\n') {

            return makeError("Unterminated string literal", startIndex, startLine);
        }

        lexeme += currentChar();
        advance();
    }

    if (isAtEnd()) {
        return makeError("Unterminated string literal (EOF reached)", startIndex, startLine);
    }

    lexeme += currentChar();
    advance();

    return LexToken(TokenType::STRING_LITERAL, lexeme, startLine, startIndex);
}

LexToken Lexer::scanCharLiteral() {

    int startIndex = pos;
    int startLine = line;
    string lexeme;

    lexeme += currentChar();
    advance();

    while (!isAtEnd() && currentChar() != '\'') {

        if (currentChar() == '\\' && !isAtEnd()) {

            lexeme += currentChar();
            advance();
            if (!isAtEnd()) {

                lexeme += currentChar();
                advance();
            }
            continue;
        }

        if (currentChar() == '\n') {
            return makeError("Unterminated char literal", startIndex, startLine);
        }

        lexeme += currentChar();
        advance();
    }

    if (isAtEnd()) {

        return makeError("Unterminated char literal (EOF reached)", startIndex, startLine);
    }

    lexeme += currentChar();
    advance();

    return LexToken(TokenType::CHAR_LITERAL, lexeme, startLine, startIndex);
}

LexToken Lexer::scanOperatorOrPunctuator() {

    int startIndex = pos;
    int startLine = line;
    char c = currentChar();
    char c1 = peekChar(1);
    char c2 = peekChar(2);

    string lexeme;

    if ((c == '<' && c1 == '<' && c2 == '=') ||
        (c == '>' && c1 == '>' && c2 == '=')) {

        lexeme = string(1, c) + c1 + c2;
        advance();
        advance();
        advance();
    }
        else if ((c == '<' && c1 == '=') || (c == '>' && c1 == '=') ||
             (c == '=' && c1 == '=') || (c == '!' && c1 == '=') ||
             (c == '&' && c1 == '&') || (c == '|' && c1 == '|') ||
             (c == '<' && c1 == '<') || (c == '>' && c1 == '>') ||
             (c == '+' && c1 == '+') || (c == '-' && c1 == '-') ||
             (c == '-' && c1 == '>') ||
             (c == '+' && c1 == '=') || (c == '-' && c1 == '=')) {

        lexeme = string(1, c) + c1;
        advance();
        advance();
    }
    else if (string("(){}[];,.:").find(c) != string::npos) {

        lexeme = string(1, c);
        advance();
        if (regex_match(lexeme, punctuatorRegex)) {

            return LexToken(TokenType::PUNCTUATOR, lexeme, startLine, startIndex);
        }

        return makeError("Malformed punctuator '" + lexeme + "'", startIndex, startLine);
    }

    else if (string("+-*/%=<>!&|^~?").find(c) != string::npos) {
        lexeme = string(1, c);
        advance();
    }

    else {

        lexeme = string(1, c);
        advance();
        return makeError("Unrecognized operator character '" + lexeme + "'", startIndex, startLine);
    }

    if (regex_match(lexeme, operatorRegex)) {
        return LexToken(TokenType::OPERATOR, lexeme, startLine, startIndex);
    }
    return makeError("Malformed operator '" + lexeme + "'", startIndex, startLine);
}

LexToken Lexer::scanPreprocessor() {

    int startIndex = pos;
    int startLine = line;
    string lexeme;

    lexeme += currentChar(); 
    advance();

    while (!isAtEnd() && currentChar() != '\n') {

        if (currentChar() == '\\' && peekChar() == '\n') {

            lexeme += currentChar(); advance(); 
            lexeme += currentChar(); advance();
            continue;
        }
        lexeme += currentChar();
        advance();
    }

    return LexToken(TokenType::PREPROCESSOR, lexeme, startLine, startIndex);
}

LexToken Lexer::scanUnknownError() {

    int startIndex = pos;
    int startLine = line;
    string bad(1, currentChar());
    advance();
    return makeError("Unrecognized character '" + bad + "'", startIndex, startLine);
}

void Lexer::tokenize() {

    while (true) {
        
        skipWhitespaceAndComments();
        
        if (!tokens.empty() && tokens.back().type == TokenType::ERROR_TOKEN) {
            return;
        }

        if (isAtEnd()) break;

        char c = currentChar();

        if (isalpha((unsigned char)c) || c == '_') {
            tokens.push_back(scanIdentifierOrKeyword());
        }
        else if (isdigit((unsigned char)c)) {
            tokens.push_back(scanNumber());
        }
        else if (c == '.' && isdigit((unsigned char)peekChar())) {
            tokens.push_back(scanNumber());
        }
        else if (c == '"') {
            tokens.push_back(scanStringLiteral());
        }
        else if (c == '\'') {
            tokens.push_back(scanCharLiteral());
        }
        else if (c == '#') {
            tokens.push_back(scanPreprocessor());
        }
        else if (string("(){}[];,.:").find(c) != string::npos ||
                 string("+-*/%=<>!&|^~?").find(c) != string::npos) {
            tokens.push_back(scanOperatorOrPunctuator());
        }
        else {
            tokens.push_back(scanUnknownError());
        }

        if (tokens.back().type == TokenType::ERROR_TOKEN) {
            return;
        }
    }
}

void Lexer::dumpToFile(const string& outputFilename) const {

    ofstream out(outputFilename);
    if (!out.is_open()) {
        cerr << "Error: could not open output file " << outputFilename << "\n";
        return;
    }

    out << "TOKEN_TYPE          LEXEME              LINE\n";
    out << "--------------------------------\n";

    for (const auto& tok : tokens) {
        if (tok.type == TokenType::ERROR_TOKEN) {
            out << "ERROR                " << tok.lexeme
                << "  (line " << tok.line << ", char " << tok.charIndex << ")\n";
        } else {
            out << tokenTypeToString(tok.type) << "\t\t" << tok.lexeme << "\t" << tok.line << "\n";
        }
    }

    out.close();
}

void Lexer::dumpBinary(const string& outputFilename) const {

    ofstream out(outputFilename, ios::binary);
    if (!out.is_open()) {
        cerr << "Error: could not open binary output file " << outputFilename << "\n";
        return;
    }

    out.write("CTOK", 4);

    uint16_t version = 1;
    out.write(reinterpret_cast<const char*>(&version), sizeof(version));

    uint32_t count = static_cast<uint32_t>(tokens.size());
    out.write(reinterpret_cast<const char*>(&count), sizeof(count));

    for (const auto& tok : tokens) {
        uint8_t code = static_cast<uint8_t>(tok.type);
        out.write(reinterpret_cast<const char*>(&code), sizeof(code));

        uint32_t line = static_cast<uint32_t>(tok.line);
        out.write(reinterpret_cast<const char*>(&line), sizeof(line));

        uint16_t len = static_cast<uint16_t>(tok.lexeme.size());
        out.write(reinterpret_cast<const char*>(&len), sizeof(len));
        out.write(tok.lexeme.data(), len);
    }

    out.close();
}

bool Lexer::hasErrors() const {

    for (const auto& tok : tokens) {
        if (tok.type == TokenType::ERROR_TOKEN) return true;
    }
    return false;
}
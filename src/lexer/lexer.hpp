#ifndef LEXER_HPP
#define LEXER_HPP

#include <string>
#include <vector>
#include <regex>

using namespace std;

enum class TokenType {
    KEYWORD,
    IDENTIFIER,
    OPERATOR,
    CONSTANT,        
    STRING_LITERAL,
    CHAR_LITERAL,
    PUNCTUATOR,
    PREPROCESSOR,
    ERROR_TOKEN      
};

string tokenTypeToString(TokenType type);

struct LexToken {
    TokenType type;
    string lexeme;
    int line;
    int charIndex;   

    LexToken(TokenType t, const string& lex, int ln, int idx)
        : type(t), lexeme(lex), line(ln), charIndex(idx) {}
};

class Lexer {
public:

    Lexer(const string& sourceCode);

    void tokenize();

    void dumpToFile(const string& outputFilename) const;
    
    // Canonical lexer -> parser handoff.  It is deliberately text based so
    // that it can be inspected during a demonstration and parsed reliably by
    // the next compiler stage.
    void dumpTokenStream(const string& outputFilename) const;


    bool hasErrors() const;

    const vector<LexToken>& getTokens() const { return tokens; }

private:
    string source;
    int pos;          
    int line;          

    vector<LexToken> tokens;

    static regex identifierShapeRegex;
    static regex keywordRegex;
    static regex hexRegex;
    static regex octalRegex;
    static regex floatRegex;
    static regex decimalRegex;
    static regex operatorRegex;
    static regex punctuatorRegex;

    bool isAtEnd();
    char currentChar();
    char peekChar(int offset = 1);  
    void advance();                       

    void skipWhitespaceAndComments();

    LexToken scanIdentifierOrKeyword();                            
    LexToken scanNumber();
    LexToken scanLeadingDotFloat(int startIndex, int startLine);
    LexToken scanHexNumber(int startIndex, int startLine);
    LexToken scanOctalNumber(int startIndex, int startLine);
    LexToken scanDecimalNumber(int startIndex, int startLine);
    LexToken scanStringLiteral();
    LexToken scanCharLiteral();
    LexToken scanOperatorOrPunctuator();
    LexToken scanPreprocessor();
    LexToken scanUnknownError();  

    LexToken makeError(const string& message, int startIndex, int atLine);
};

#endif

#ifndef COMMON_H
#define COMMON_H

#include <iostream>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <string>
#include <vector>
#include <map>
#include <set>

using namespace std;

struct Symbol {
    string name;
    bool isNT;
};

struct Production {
    int lhs;
    vector<int> rhs;
};

struct Token {
    string type;
    string lexeme;
    int line;
    int term;
};

extern int startSym;
extern int dollarSym;

extern vector<Symbol> symbols;
extern map<string, int> symbolIndex;
extern vector<Production> prods;
extern vector<set<int>> first;
extern vector<set<int>> follow;
extern vector<bool> nullable;
extern vector<vector<int>> table;
extern vector<Token> tokens;
extern vector<int> input;

string prodToStr(int p);
int    fail(const string& type, const string& message);
int    findSym(const string& name);
int    loadGrammar(const string& path);
bool   firstOfSeq(const vector<int>& seq, set<int>& out);
void   computeFirstFollow();
void   printFirstFollow(ostream& out);
int    checkLeftRecursion();
int    buildTable();
void   writeTableTXT(const string& path);
int    readTokens(const string& path);
int    classifyAll();
int    parse(const string& tracePath);

#endif
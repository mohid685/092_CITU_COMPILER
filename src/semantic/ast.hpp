#ifndef AST_HPP
#define AST_HPP

#include <cctype>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <stdexcept>
#include <cstdint>

using namespace std;


struct Node{

    string kind;
    map<string,string> attrs;
    vector<unique_ptr<Node>> children;

    Node* parent_ptr = nullptr;
    int line = 0;

    string type;
    string note;

    bool hasAttr(const string& key) const{
        return attrs.find(key)!=attrs.end();
    }

    string attr(const string& key , const string& def="") const{

        auto it = attrs.find(key);

        if(it == attrs.end()){
            return def;
        }
        else{
            return it->second;
        }
    }

    Node* child(size_t i) const{

        if(i<children.size()){

            return children[i].get();
        }
        else{
            return nullptr;
        }
    }
};

inline vector<string> splitTokens(const string& str, int lineNo){

    vector<string> tokens;
    string curr;

    bool isInQuotes = false;
    bool hasToken = false;

    for(char ch : str){

        if(ch == '"'){

            isInQuotes = !isInQuotes;
            curr += ch;
            hasToken = true;

        }

        else if(isspace(static_cast<unsigned char>(ch)) && !isInQuotes){

            if(hasToken){

                tokens.push_back(curr);
                curr.clear();
                hasToken = false;
            }
        }
        else{
            curr+=ch;
            hasToken = true;
        }
    }

    if(isInQuotes){
        throw runtime_error("line: " + to_string(lineNo) + " has an unterminated quote! \n");
    }

    if(hasToken){
        tokens.push_back(curr);
    }

    return tokens;
}

inline unique_ptr<Node> loadAST(const string& path){

    ifstream rdr(path);

    if(!rdr){
        
        throw runtime_error("cannot open file at: " + path + "\n");
    }

    unique_ptr<Node> root;
    vector<Node*> stk;
    string raw;
    int lineNo=0;

    while (getline(rdr,raw)){

        lineNo++;

        if(!raw.empty() && raw.back() == '\r'){

            raw.pop_back();
        }

        size_t spaces=0;

        while (spaces<raw.size() && raw[spaces]== ' '){

            spaces++;

        }

        if(spaces == raw.size()){
            continue;
        }

        if(raw[spaces]=='#'){
            continue;
        }

        if(raw[spaces] == '\t'){
            throw runtime_error("line: " + to_string(lineNo) + " tabs not allowed! \n");
        }

        if( spaces % 2 != 0){
            throw runtime_error("line: " + to_string(lineNo) + " tabs must be a multiple of 2! \n");   
        }

        size_t depth = spaces / 2;

        vector<string> tokens = splitTokens(raw.substr(spaces), lineNo);

        auto node = make_unique<Node>();
        node->kind = tokens[0];
        node->line = lineNo;

        for(size_t i=1;i<tokens.size();i++){

            size_t eq = tokens[i].find('=');

            if(eq == string::npos || eq ==0){
                throw std::runtime_error("line " + to_string(lineNo) +": bad attribute '" + tokens[i] +"', expected key=value");
            }

            string key = tokens[i].substr(0,eq);
            string val = tokens[i].substr(eq + 1);

            if(val.size() >= 2 && val.front()=='"' && val.back() == '"'){
                val = val.substr(1,val.size()-2);
            }
            node->attrs[key] = val;
        }

        if (!root) {
            if (depth != 0)
                throw std::runtime_error("line " + to_string(lineNo) +
                                         ": first node must be at depth 0");
            root = std::move(node);
            stk.push_back(root.get());
        } 
        
        else {

            if (depth == 0){
                throw std::runtime_error("line " + to_string(lineNo) +": only one root node is allowed");
            }

            if (depth > stk.size()){
                throw std::runtime_error("line " + to_string(lineNo) +": indentation jumps more than one level");
            }

            stk.resize(depth);           
            Node* parent = stk.back();    
            node->parent_ptr = parent;
            Node* raw_ptr = node.get();
            parent->children.push_back(std::move(node));
            stk.push_back(raw_ptr);
        }
    }

    if (!root) {
         throw std::runtime_error("input file is empty");
    }

    return root;

}

inline void printRaw(const Node* n, int depth = 0, ostream& os = cout) {

    os << std::string(depth * 2, ' ') << n->kind;

    for (const auto& kv : n->attrs){
        os << " " << kv.first << "=" << kv.second;
    }
    os << "   [line " << n->line << "]\n";

    for (const auto& c : n->children){
        printRaw(c.get(), depth + 1, os);
    }
}

// CITU-AST v1 is the parser -> semantic (and semantic -> later stages)
// contract.  Each node stores its depth, quoted strings, and an explicit
// attribute count, so spaces and punctuation in literals are unambiguous.
inline void writeASTTextNode(ostream& out, const Node* n, int depth) {
    for (int i = 0; i < depth; ++i) out << "|   ";
    out << "|-- " << quoted(n->kind) << " " << n->line << " " << n->attrs.size();
    for (const auto& kv : n->attrs)
        out << " " << quoted(kv.first) << " " << quoted(kv.second);
    out << " " << quoted(n->type) << " " << quoted(n->note) << "\n";

    for (const auto& child : n->children)
        writeASTTextNode(out, child.get(), depth + 1);
}

inline void dumpASTText(const string& path, const Node* root) {
    ofstream out(path);
    if (!out.is_open())
        throw runtime_error("cannot open CITU-AST output file: " + path);
    if (root == nullptr)
        throw runtime_error("cannot write a null AST root");

    out << "CITU-AST 1\n";
    // Directory-style tree line:
    // |   |-- <quoted-kind> <source-line> <attribute-count>
    //          <quoted-key> <quoted-value> ... <quoted-type> <quoted-note>
    writeASTTextNode(out, root, 0);
    out << "END\n";
}

inline unique_ptr<Node> loadASTText(const string& path) {
    ifstream in(path);
    if (!in.is_open())
        throw runtime_error("cannot open CITU-AST input file: " + path);

    string header;
    getline(in, header);
    if (header != "CITU-AST 1")
        throw runtime_error("'" + path + "' is not a valid CITU-AST v1 file");

    unique_ptr<Node> root;
    vector<Node*> ancestors;
    string raw;
    bool sawEnd = false;

    while (getline(in, raw)) {
        if (raw == "END") { sawEnd = true; break; }

        size_t offset = 0;
        int depth = 0;
        while (raw.compare(offset, 4, "|   ") == 0) {
            offset += 4;
            ++depth;
        }
        if (raw.compare(offset, 4, "|-- ") != 0)
            throw runtime_error("malformed CITU-AST record in '" + path + "'");
        offset += 4;

        string kind, type, note;
        size_t attrCount = 0;
        int sourceLine = 0;
        istringstream row(raw.substr(offset));
        row >> quoted(kind) >> sourceLine >> attrCount;
        if (!row)
            throw runtime_error("malformed CITU-AST node header in '" + path + "'");

        auto node = make_unique<Node>();
        node->kind = kind;
        node->line = sourceLine;
        for (size_t i = 0; i < attrCount; ++i) {
            string key, value;
            row >> quoted(key) >> quoted(value);
            if (!row) throw runtime_error("malformed CITU-AST attribute in '" + path + "'");
            node->attrs[key] = value;
        }
        row >> quoted(type) >> quoted(note);
        if (!row) throw runtime_error("malformed CITU-AST annotation in '" + path + "'");
        node->type = type;
        node->note = note;

        if (!root) {
            if (depth != 0)
                throw runtime_error("first CITU-AST node must have depth 0");
            root = std::move(node);
            ancestors.assign(1, root.get());
            continue;
        }

        if (depth == 0 || static_cast<size_t>(depth) > ancestors.size())
            throw runtime_error("invalid CITU-AST node depth in '" + path + "'");

        ancestors.resize(static_cast<size_t>(depth));
        Node* parent = ancestors.back();
        node->parent_ptr = parent;
        Node* raw = node.get();
        parent->children.push_back(std::move(node));
        ancestors.push_back(raw);
    }

    if (!sawEnd)
        throw runtime_error("CITU-AST file '" + path + "' is missing END");
    if (!root)
        throw runtime_error("CITU-AST file '" + path + "' contains no root node");
    return root;
}

namespace ast_bin {

inline void writeU16(ostream& out, uint16_t v) { out.write(reinterpret_cast<const char*>(&v), sizeof(v)); }
inline void writeU32(ostream& out, uint32_t v) { out.write(reinterpret_cast<const char*>(&v), sizeof(v)); }
inline void writeI32(ostream& out, int32_t v)  { out.write(reinterpret_cast<const char*>(&v), sizeof(v)); }

inline void writeStr(ostream& out, const string& s) {
    writeU16(out, static_cast<uint16_t>(s.size()));
    out.write(s.data(), s.size());
}

inline uint16_t readU16(istream& in) { uint16_t v = 0; in.read(reinterpret_cast<char*>(&v), sizeof(v)); return v; }
inline uint32_t readU32(istream& in) { uint32_t v = 0; in.read(reinterpret_cast<char*>(&v), sizeof(v)); return v; }
inline int32_t  readI32(istream& in) { int32_t v = 0; in.read(reinterpret_cast<char*>(&v), sizeof(v)); return v; }

inline string readStr(istream& in) {
    uint16_t len = readU16(in);
    string s(len, '\0');
    if (len > 0) in.read(&s[0], len);
    return s;
}

inline void writeNode(ostream& out, const Node* n) {
    writeStr(out, n->kind);

    writeU16(out, static_cast<uint16_t>(n->attrs.size()));
    for (const auto& kv : n->attrs) {
        writeStr(out, kv.first);
        writeStr(out, kv.second);
    }

    writeI32(out, n->line);
    writeStr(out, n->type);
    writeStr(out, n->note);

    writeU32(out, static_cast<uint32_t>(n->children.size()));
    for (const auto& c : n->children)
        writeNode(out, c.get());
}

inline unique_ptr<Node> readNode(istream& in) {
    auto n = make_unique<Node>();

    n->kind = readStr(in);

    uint16_t attrCount = readU16(in);
    for (uint16_t i = 0; i < attrCount; i++) {
        string key = readStr(in);
        string val = readStr(in);
        n->attrs[key] = val;
    }

    n->line = readI32(in);
    n->type = readStr(in);
    n->note = readStr(in);

    uint32_t childCount = readU32(in);
    for (uint32_t i = 0; i < childCount; i++) {
        auto child = readNode(in);
        child->parent_ptr = n.get();
        n->children.push_back(std::move(child));
    }

    return n;
}

} // namespace ast_bin

inline void dumpASTBinary(const string& path, const Node* root) {
    ofstream out(path, ios::binary);
    if (!out.is_open())
        throw runtime_error("cannot open CAST output file: " + path);

    out.write("CAST", 4);
    uint16_t version = 1;
    out.write(reinterpret_cast<const char*>(&version), sizeof(version));

    ast_bin::writeNode(out, root);
    out.close();
}

inline unique_ptr<Node> loadASTBinary(const string& path) {
    ifstream in(path, ios::binary);
    if (!in.is_open())
        throw runtime_error("cannot open CAST input file: " + path);

    char magic[4];
    in.read(magic, 4);
    if (!in || string(magic, 4) != "CAST")
        throw runtime_error("'" + path + "' is not a valid CAST AST file");

    uint16_t version = 0;
    in.read(reinterpret_cast<char*>(&version), sizeof(version));

    return ast_bin::readNode(in);
}

#endif

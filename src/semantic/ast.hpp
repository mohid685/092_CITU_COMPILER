#ifndef AST_HPP
#define AST_HPP

#include <cctype>
#include <fstream>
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
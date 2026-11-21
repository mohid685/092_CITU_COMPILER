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

// CITU-AST v2  (parser -> semantic -> later stages)
namespace ast_txt {

inline string esc(const string& s) {
    string o;
    for (char c : s) {
        if (c == '"') o += "\\\"";
        else if (c == '\\') o += "\\\\";
        else if (c == '\n') o += "\\n";
        else if (c == '\t') o += "\\t";
        else o += c;
    }
    return o;
}

// number of Unicode code points (the tree glyphs are multi-byte UTF-8)
inline size_t cps(const string& s) {
    size_t n = 0;
    for (unsigned char c : s) if ((c & 0xC0) != 0x80) n++;
    return n;
}

inline string padTo(const string& s, size_t w) {
    size_t n = cps(s);
    return n >= w ? s : s + string(w - n, ' ');
}

struct Row { string tree, line, attrs, type, note; };

inline int countNodes(const Node* n) {
    int c = 1;
    for (const auto& ch : n->children) c += countNodes(ch.get());
    return c;
}

inline void collect(const Node* n, const string& prefix, bool isRoot, bool isLast,
                    vector<Row>& rows, int depth, int& maxDepth) {
    Row r;
    r.tree = isRoot ? n->kind : prefix + (isLast ? "\xE2\x94\x94\xE2\x94\x80\xE2\x94\x80 "   // └──
                                                 : "\xE2\x94\x9C\xE2\x94\x80\xE2\x94\x80 ") // ├──
                                + n->kind;
    r.line = "line " + to_string(n->line);
    for (const auto& kv : n->attrs) {
        if (!r.attrs.empty()) r.attrs += "  ";
        r.attrs += kv.first + "=\"" + esc(kv.second) + "\"";
    }
    r.type = n->type;
    r.note = n->note;
    rows.push_back(r);
    if (depth + 1 > maxDepth) maxDepth = depth + 1;

    string childPrefix = isRoot ? "" : prefix + (isLast ? "    " : "\xE2\x94\x82   "); // │
    for (size_t i = 0; i < n->children.size(); i++)
        collect(n->children[i].get(), childPrefix, false, i + 1 == n->children.size(),
                rows, depth + 1, maxDepth);
}

} // namespace ast_txt

inline void dumpASTText(const string& path, const Node* root) {
    using namespace ast_txt;
    ofstream out(path);
    if (!out.is_open())
        throw runtime_error("cannot open CITU-AST output file: " + path);
    if (root == nullptr)
        throw runtime_error("cannot write a null AST root");

    vector<Row> rows;
    int maxDepth = 0;
    collect(root, "", true, true, rows, 0, maxDepth);

    bool typed = false;
    size_t wTree = 4, wLine = 0, wAttr = 0, wType = 0;
    for (const auto& r : rows) {
        if (!r.type.empty()) typed = true;
        wTree = max(wTree, cps(r.tree));
        wLine = max(wLine, r.line.size());
        wAttr = max(wAttr, cps(r.attrs));
        wType = max(wType, cps(r.type));
    }

    string rule(wTree + wLine + wAttr + (typed ? wType + 40 : 0) + 6, '=');

    out << "CITU-AST 2\n";
    out << "# " << rule << "\n";
    out << "# " << (typed ? "TYPED AST   (semantic analyzer output)"
                          : "AST   (parser output)")
        << "   |   nodes: " << countNodes(root) << "   |   depth: " << maxDepth << "\n";
    out << "# " << rule << "\n";
    out << "# " << padTo("TREE", wTree) << "  " << padTo("LINE", wLine) << "  "
        << padTo("ATTRIBUTES", wAttr);
    if (typed) out << "  " << padTo("TYPE", wType + 2) << "  NOTE";
    out << "\n";
    out << "# " << string(rule.size(), '-') << "\n";

    for (const auto& r : rows) {
        string l = padTo(r.tree, wTree) + "  " + padTo(r.line, wLine) + "  " + padTo(r.attrs, wAttr);
        if (typed) {
            l += "  " + padTo(r.type.empty() ? "" : ": " + r.type, wType + 2);
            if (!r.note.empty()) l += "  // \"" + esc(r.note) + "\"";
        }
        while (!l.empty() && l.back() == ' ') l.pop_back();
        out << l << "\n";
    }

    out << "# " << rule << "\n";
    out << "END\n";
}

inline unique_ptr<Node> loadASTText(const string& path) {
    ifstream in(path);
    if (!in.is_open())
        throw runtime_error("cannot open CITU-AST input file: " + path);

    string raw;
    int lineNo = 1;
    getline(in, raw);
    if (!raw.empty() && raw.back() == '\r') raw.pop_back();
    if (raw != "CITU-AST 2")
        throw runtime_error("'" + path + "' is not a valid CITU-AST v2 file (re-run the earlier stage)");

    unique_ptr<Node> root;
    vector<Node*> ancestors;
    bool sawEnd = false;

    auto bad = [&](const string& m) {
        throw runtime_error(path + " line " + to_string(lineNo) + ": " + m);
    };

    while (getline(in, raw)) {
        lineNo++;
        if (!raw.empty() && raw.back() == '\r') raw.pop_back();
        if (raw.empty() || raw[0] == '#') continue;
        if (raw == "END") { sawEnd = true; break; }

        // tree prefix = everything before the first ASCII letter (the node kind);
        // every nesting level is exactly 4 code points wide.
        size_t i = 0, cp = 0;
        while (i < raw.size() && !isalpha((unsigned char)raw[i])) {
            if (((unsigned char)raw[i] & 0xC0) != 0x80) cp++;
            i++;
        }
        if (cp % 4 != 0) bad("bad tree indentation");
        size_t depth = cp / 4;

        auto node = make_unique<Node>();
        size_t ks = i;
        while (i < raw.size() && raw[i] != ' ') i++;
        node->kind = raw.substr(ks, i - ks);
        if (node->kind.empty()) bad("missing node kind");

        auto skip = [&]() { while (i < raw.size() && raw[i] == ' ') i++; };

        skip();
        if (raw.compare(i, 5, "line ") != 0) bad("expected 'line <n>'");
        i += 5;
        size_t ns = i;
        while (i < raw.size() && isdigit((unsigned char)raw[i])) i++;
        if (ns == i) bad("missing line number");
        node->line = stoi(raw.substr(ns, i - ns));

        // attributes:  key="value"  key="value" ...
        while (true) {
            skip();
            if (i >= raw.size() || raw[i] == ':' || raw[i] == '/') break;
            size_t as = i;
            while (i < raw.size() && raw[i] != '=' && raw[i] != ' ') i++;
            if (i >= raw.size() || raw[i] != '=') bad("expected key=\"value\"");
            string key = raw.substr(as, i - as);
            i++;
            if (i >= raw.size() || raw[i] != '"') bad("attribute value must be quoted");
            i++;
            string val;
            while (i < raw.size() && raw[i] != '"') {
                if (raw[i] == '\\' && i + 1 < raw.size()) {
                    i++;
                    val += raw[i] == 'n' ? '\n' : raw[i] == 't' ? '\t' : raw[i];
                } else val += raw[i];
                i++;
            }
            if (i >= raw.size()) bad("unterminated attribute value");
            i++;
            node->attrs[key] = val;
        }

        // optional  : type
        if (i < raw.size() && raw[i] == ':') {
            i++;
            skip();
            size_t ts = i;
            while (i < raw.size() && raw[i] != ' ') i++;
            node->type = raw.substr(ts, i - ts);
            skip();
        }

        // optional  // "note"
        if (raw.compare(i, 4, "// \"") == 0) {
            i += 4;
            string note;
            while (i < raw.size() && raw[i] != '"') {
                if (raw[i] == '\\' && i + 1 < raw.size()) {
                    i++;
                    note += raw[i] == 'n' ? '\n' : raw[i] == 't' ? '\t' : raw[i];
                } else note += raw[i];
                i++;
            }
            if (i >= raw.size()) bad("unterminated note");
            node->note = note;
        }

        if (!root) {
            if (depth != 0) bad("first node must be at depth 0");
            root = std::move(node);
            ancestors.assign(1, root.get());
            continue;
        }
        if (depth == 0 || depth > ancestors.size()) bad("invalid node depth");

        ancestors.resize(depth);
        Node* parent = ancestors.back();
        node->parent_ptr = parent;
        Node* rawPtr = node.get();
        parent->children.push_back(std::move(node));
        ancestors.push_back(rawPtr);
    }

    if (!sawEnd) throw runtime_error("CITU-AST file '" + path + "' is missing END");
    if (!root)   throw runtime_error("CITU-AST file '" + path + "' contains no root node");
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

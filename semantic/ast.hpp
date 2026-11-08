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

#endif
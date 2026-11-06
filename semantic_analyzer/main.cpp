#include <fstream>
#include <iostream>

#include "ast.hpp"
#include "semantic.hpp"

using namespace std;


void printAnnotated(const Node* n, int depth, ostream& os){

    os << string(depth * 2, ' ') << n->kind;

    for(const auto& kv : n->attrs){
        os << " " << kv.first << "=" << kv.second;
    }

    os << "   [line " << n->line << "]";
    os << "   : " << (n->type.empty() ? "-" : n->type);

    if(!n->note.empty()){
        os << "   // " << n->note;
    }

    os << "\n";

    for(const auto& c : n->children){
        printAnnotated(c.get(), depth + 1, os);
    }
}

void writeReport(const Node* root, const SemanticAnalyzer& sa,const string& inputPath, ostream& os){

    os << "=== Semantic Analysis Report ===\n";
    os << "Input file: " << inputPath << "\n\n";

    os << "--- Annotated AST ---\n";
    printAnnotated(root, 0, os);

    os << "\n--- Result ---\n";

    if(sa.hasErrors()){
        sa.printErrors(os);
    }
    else{
        os << "no semantic errors\n";
    }
}

int main(int argc, char* argv[]){

    if(argc < 2){
        cerr << "usage: " << argv[0] << " input.txt [output.txt]\n";
        return 1;
    }

    string inputPath  = argv[1];
    string outputPath = (argc >= 3) ? argv[2] : "output.txt";

    try{
        auto root = loadAST(inputPath);

        SemanticAnalyzer sa;
        sa.analyze(root.get());

        
        writeReport(root.get(), sa, inputPath, cout);

        
        ofstream out(outputPath);

        if(!out){
            cerr << "cannot open output file: " << outputPath << "\n";
            return 1;
        }

        writeReport(root.get(), sa, inputPath, out);
        cout << "\nreport written to " << outputPath << "\n";

        return sa.hasErrors() ? 2 : 0;
    }
    catch(const exception& e){
        cerr << "Load error: " << e.what() << "\n";
        return 1;
    }
}
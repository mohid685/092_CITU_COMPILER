#ifndef ASTBUILDER_HPP
#define ASTBUILDER_HPP

#include "ast.hpp"

// Walks the global `tokens` vector (populated by readTokens()+classifyAll())
// and reconstructs a CITU-grammar-shaped AST using the exact kind/attr
// vocabulary the semantic analyzer expects. Must only be called after
// stageParse()'s LL(1) table-driven parse has already ACCEPTED the same
// token stream -- this is a hand-mirrored recursive descent over
// grammar.txt, not an independent validator, so it assumes the input is
// already syntactically valid and throws std::runtime_error if it isn't
// (defensive only; should never trigger on an accepted stream).
unique_ptr<Node> buildAST();

#endif
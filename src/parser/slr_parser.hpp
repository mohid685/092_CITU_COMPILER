#ifndef SLR_PARSER_HPP
#define SLR_PARSER_HPP

#include "common.h"


int buildSLRTable();

void writeSLRStatesTXT(const string& path);

void writeSLRTableTXT(const string& path);

void printSLRConflicts(ostream& out);

int parseSLR(const string& tracePath);

#endif
#ifndef CG_CTP2_HPP
#define CG_CTP2_HPP

#include "asmitem.hpp"
#include <cstddef>
#include <map>
#include <string>
#include <vector>

struct CTP2BasicBlock {
    std::size_t id = 0;
    std::size_t firstItem = 0;
    std::size_t endItem = 0;
    std::vector<std::size_t> successors;
    std::vector<std::size_t> predecessors;
};

struct CTP2FunctionCFG {
    std::string name;
    std::size_t firstItem = 0;
    std::size_t endItem = 0;
    std::vector<CTP2BasicBlock> blocks;
    std::map<std::string, std::size_t> labelToBlock;
    std::vector<std::size_t> itemToBlock;
    bool hasIndirectJump = false;
};

struct CTP2ControlFlowGraph {
    std::vector<CTP2FunctionCFG> functions;
    std::size_t indirectJumpCount = 0;
};

struct CTP2AnalysisReport {
    std::size_t instructionsBefore = 0;
    std::size_t instructionsAfter = 0;
    std::size_t instructionsRewritten = 0;
    std::size_t functionCount = 0;
    std::size_t basicBlockCount = 0;
    std::size_t controlFlowEdgeCount = 0;
    std::size_t indirectJumpCount = 0;
    std::size_t dataflowIterations = 0;
    std::size_t knownConstantsAtBlockExit = 0;
    std::size_t constantOperandPropagations = 0;
    std::size_t constantBranchesFolded = 0;
    std::size_t unreachableBlocksRemoved = 0;
    std::size_t unreachableInstructionsRemoved = 0;
    std::size_t deadStoresRemoved = 0;
    std::size_t commonSubexpressionsEliminated = 0;
    std::size_t cseSetupInstructionsRemoved = 0;
};

bool buildCTP2ControlFlowGraph(
    const std::vector<AsmItem>& items,
    CTP2ControlFlowGraph& graph,
    std::string& error);

CTP2AnalysisReport optimizeCTP2(std::vector<AsmItem>& items);

#endif

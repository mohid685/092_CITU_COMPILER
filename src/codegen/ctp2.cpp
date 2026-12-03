#include "ctp2.hpp"
#include <algorithm>
#include <cctype>
#include <set>
#include <stdexcept>

namespace {

struct FunctionRange {
    std::string name;
    std::size_t firstItem;
    std::size_t endItem;
};

struct LabelLocation {
    std::size_t functionIndex;
};

std::string lowercase(const std::string& value) {
    std::string result = value;
    std::transform(result.begin(), result.end(), result.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return result;
}

bool isConditionalBranch(const std::string& mnemonic) {
    return (mnemonic.size() > 1 && mnemonic[0] == 'j' && mnemonic != "jmp") ||
        mnemonic.compare(0, 4, "loop") == 0;
}

bool isReturn(const std::string& mnemonic) {
    return mnemonic == "ret" || mnemonic == "retf" ||
        mnemonic == "iret" || mnemonic == "iretd" || mnemonic == "iretq";
}

bool isTerminator(const AsmItem& item) {
    if (item.kind != AsmItem::Kind::Instr) {
        return false;
    }

    const std::string mnemonic = lowercase(item.mnemonic);
    return mnemonic == "jmp" || isConditionalBranch(mnemonic) || isReturn(mnemonic);
}

bool getDirectBranchTarget(const AsmItem& item, std::string& target) {
    if (item.kind != AsmItem::Kind::Instr || item.ops.size() != 1 ||
        item.ops[0].kind != OperandKind::Label) {
        return false;
    }

    target = item.ops[0].text;
    return true;
}

void addEdge(CTP2FunctionCFG& function, std::size_t from, std::size_t to) {
    std::vector<std::size_t>& successors = function.blocks[from].successors;
    if (std::find(successors.begin(), successors.end(), to) != successors.end()) {
        return;
    }

    successors.push_back(to);
    function.blocks[to].predecessors.push_back(from);
}

bool findLastInstruction(const std::vector<AsmItem>& items,
    const CTP2BasicBlock& block, std::size_t& instructionIndex) {
    for (std::size_t i = block.endItem; i > block.firstItem; --i) {
        const std::size_t candidate = i - 1;
        if (items[candidate].kind == AsmItem::Kind::Instr) {
            instructionIndex = candidate;
            return true;
        }
    }

    return false;
}

} // namespace

bool buildCTP2ControlFlowGraph(const std::vector<AsmItem>& items,
    CTP2ControlFlowGraph& graph, std::string& error) {
    graph = CTP2ControlFlowGraph();
    error.clear();

    std::vector<FunctionRange> ranges;
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].isFunc && items[i].kind != AsmItem::Kind::Label) {
            error = "function boundary marker is not attached to an assembly label";
            return false;
        }
        if (items[i].kind == AsmItem::Kind::Label && items[i].isFunc) {
            if (!ranges.empty()) {
                ranges.back().endItem = i;
            }
            ranges.push_back({ items[i].text, i, items.size() });
        }
    }

    bool hasInstructions = false;
    for (const AsmItem& item : items) {
        hasInstructions = hasInstructions || item.kind == AsmItem::Kind::Instr;
    }
    if (ranges.empty() && hasInstructions) {
        error = "instruction stream contains code but no function entry labels";
        return false;
    }
    if (!ranges.empty()) {
        for (std::size_t i = 0; i < ranges.front().firstItem; ++i) {
            if (items[i].kind == AsmItem::Kind::Instr) {
                error = "instruction appears before the first function entry";
                return false;
            }
        }
    }

    std::map<std::string, LabelLocation> labels;
    for (std::size_t functionIndex = 0; functionIndex < ranges.size(); ++functionIndex) {
        const FunctionRange& range = ranges[functionIndex];
        for (std::size_t i = range.firstItem; i < range.endItem; ++i) {
            if (items[i].kind != AsmItem::Kind::Label) {
                continue;
            }

            if (!labels.insert({ items[i].text, { functionIndex } }).second) {
                error = "duplicate assembly label '" + items[i].text + "'";
                return false;
            }
        }
    }

    graph.functions.reserve(ranges.size());
    for (const FunctionRange& range : ranges) {
        CTP2FunctionCFG function;
        function.name = range.name;
        function.firstItem = range.firstItem;
        function.endItem = range.endItem;
        function.itemToBlock.assign(range.endItem - range.firstItem, items.size());

        std::set<std::size_t> leaders;
        leaders.insert(range.firstItem);
        for (std::size_t i = range.firstItem; i < range.endItem; ++i) {
            if (items[i].kind == AsmItem::Kind::Label) {
                leaders.insert(i);
            }
            if (isTerminator(items[i]) && i + 1 < range.endItem) {
                leaders.insert(i + 1);
            }
        }

        std::vector<std::size_t> orderedLeaders(leaders.begin(), leaders.end());
        function.blocks.reserve(orderedLeaders.size());
        for (std::size_t blockIndex = 0; blockIndex < orderedLeaders.size(); ++blockIndex) {
            CTP2BasicBlock block;
            block.id = blockIndex;
            block.firstItem = orderedLeaders[blockIndex];
            block.endItem = blockIndex + 1 < orderedLeaders.size()
                ? orderedLeaders[blockIndex + 1]
                : range.endItem;
            for (std::size_t i = block.firstItem; i < block.endItem; ++i) {
                function.itemToBlock[i - range.firstItem] = blockIndex;
                if (items[i].kind == AsmItem::Kind::Label) {
                    function.labelToBlock[items[i].text] = blockIndex;
                }
            }
            function.blocks.push_back(block);
        }

        graph.functions.push_back(function);
    }

    for (std::size_t functionIndex = 0; functionIndex < graph.functions.size(); ++functionIndex) {
        CTP2FunctionCFG& function = graph.functions[functionIndex];
        for (CTP2BasicBlock& block : function.blocks) {
            std::size_t instructionIndex = 0;
            if (!findLastInstruction(items, block, instructionIndex)) {
                if (block.id + 1 < function.blocks.size()) {
                    addEdge(function, block.id, block.id + 1);
                }
                continue;
            }

            const AsmItem& instruction = items[instructionIndex];
            const std::string mnemonic = lowercase(instruction.mnemonic);
            if (isReturn(mnemonic)) {
                continue;
            }

            if (mnemonic == "jmp" || isConditionalBranch(mnemonic)) {
                std::string target;
                if (!getDirectBranchTarget(instruction, target)) {
                    if (mnemonic != "jmp") {
                        error = "conditional branch in function '" + function.name +
                            "' does not have a direct label target";
                        return false;
                    }
                    function.hasIndirectJump = true;
                    ++graph.indirectJumpCount;
                }
                else {
                    const auto label = labels.find(target);
                    if (label == labels.end()) {
                        error = "branch in function '" + function.name +
                            "' targets missing label '" + target + "'";
                        return false;
                    }
                    if (label->second.functionIndex != functionIndex) {
                        error = "branch in function '" + function.name +
                            "' crosses a function boundary to '" + target + "'";
                        return false;
                    }

                    const auto targetBlock = function.labelToBlock.find(target);
                    if (targetBlock == function.labelToBlock.end()) {
                        error = "branch target '" + target + "' has no basic block";
                        return false;
                    }
                    addEdge(function, block.id, targetBlock->second);
                }

                if (isConditionalBranch(mnemonic) &&
                    block.id + 1 < function.blocks.size()) {
                    addEdge(function, block.id, block.id + 1);
                }
                continue;
            }

            if (block.id + 1 < function.blocks.size()) {
                addEdge(function, block.id, block.id + 1);
            }
        }
    }

    return true;
}

CTP2AnalysisReport analyzeCTP2(const std::vector<AsmItem>& items) {
    CTP2ControlFlowGraph graph;
    std::string error;
    if (!buildCTP2ControlFlowGraph(items, graph, error)) {
        throw std::runtime_error("CTP-2 CFG construction failed: " + error);
    }

    CTP2AnalysisReport report;
    report.functionCount = graph.functions.size();
    report.indirectJumpCount = graph.indirectJumpCount;
    for (const CTP2FunctionCFG& function : graph.functions) {
        report.basicBlockCount += function.blocks.size();
        for (const CTP2BasicBlock& block : function.blocks) {
            report.controlFlowEdgeCount += block.successors.size();
        }
    }
    return report;
}

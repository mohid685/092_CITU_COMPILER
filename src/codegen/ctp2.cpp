#include "ctp2.hpp"
#include <algorithm>
#include <cctype>
#include <cstdint>
#include <deque>
#include <limits>
#include <map>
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
                    for (const CTP2BasicBlock& possibleTarget : function.blocks) {
                        addEdge(function, block.id, possibleTarget.id);
                    }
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

namespace {

struct RegisterInfo {
    std::string family;
    unsigned int width;
    unsigned int bitOffset;
};

using ConstantState = std::map<std::string, std::uint64_t>;

std::string lowercaseRegister(const std::string& value) {
    std::string result = value;
    std::transform(result.begin(), result.end(), result.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return result;
}

bool getRegisterInfo(const std::string& rawName, RegisterInfo& info) {
    static const char* const registers[][5] = {
        { "rax", "eax", "ax", "al", "ah" },
        { "rbx", "ebx", "bx", "bl", "bh" },
        { "rcx", "ecx", "cx", "cl", "ch" },
        { "rdx", "edx", "dx", "dl", "dh" },
        { "rsi", "esi", "si", "sil", nullptr },
        { "rdi", "edi", "di", "dil", nullptr },
        { "rbp", "ebp", "bp", "bpl", nullptr },
        { "rsp", "esp", "sp", "spl", nullptr },
        { "r8", "r8d", "r8w", "r8b", nullptr },
        { "r9", "r9d", "r9w", "r9b", nullptr },
        { "r10", "r10d", "r10w", "r10b", nullptr },
        { "r11", "r11d", "r11w", "r11b", nullptr },
        { "r12", "r12d", "r12w", "r12b", nullptr },
        { "r13", "r13d", "r13w", "r13b", nullptr },
        { "r14", "r14d", "r14w", "r14b", nullptr },
        { "r15", "r15d", "r15w", "r15b", nullptr }
    };

    const std::string name = lowercaseRegister(rawName);
    for (const auto& family : registers) {
        if (name == family[0]) {
            info = { family[0], 64, 0 };
            return true;
        }
        if (name == family[1]) {
            info = { family[0], 32, 0 };
            return true;
        }
        if (name == family[2]) {
            info = { family[0], 16, 0 };
            return true;
        }
        if (name == family[3]) {
            info = { family[0], 8, 0 };
            return true;
        }
        if (family[4] != nullptr && name == family[4]) {
            info = { family[0], 8, 8 };
            return true;
        }
    }

    return false;
}

std::uint64_t widthMask(unsigned int width) {
    if (width >= 64) {
        return std::numeric_limits<std::uint64_t>::max();
    }
    return (std::uint64_t(1) << width) - 1;
}

unsigned int immediateWidthBits(const Operand& operand) {
    if (operand.width == 1 || operand.width == 2 ||
        operand.width == 4 || operand.width == 8) {
        return static_cast<unsigned int>(operand.width) * 8;
    }
    return 32;
}

bool knownRegisterValue(const ConstantState& state, const Operand& operand,
    std::uint64_t& value) {
    RegisterInfo info;
    if (operand.kind != OperandKind::Register ||
        !getRegisterInfo(operand.text, info)) {
        return false;
    }

    const auto found = state.find(info.family);
    if (found == state.end()) {
        return false;
    }

    value = (found->second >> info.bitOffset) & widthMask(info.width);
    return true;
}

bool knownOperandValue(const ConstantState& state, const Operand& operand,
    unsigned int width, std::uint64_t& value) {
    if (operand.kind == OperandKind::Immediate) {
        value = static_cast<std::uint64_t>(operand.immVal) & widthMask(width);
        return true;
    }

    if (operand.kind != OperandKind::Register) {
        return false;
    }

    RegisterInfo info;
    if (!getRegisterInfo(operand.text, info) || info.width < width ||
        !knownRegisterValue(state, operand, value)) {
        return false;
    }
    value &= widthMask(width);
    return true;
}

void writeRegisterValue(ConstantState& state, const Operand& destination,
    bool isKnown, std::uint64_t value) {
    RegisterInfo info;
    if (destination.kind != OperandKind::Register ||
        !getRegisterInfo(destination.text, info)) {
        return;
    }

    if (!isKnown) {
        state.erase(info.family);
        return;
    }

    const std::uint64_t mask = widthMask(info.width);
    value &= mask;
    if (info.width == 64) {
        state[info.family] = value;
    }
    else if (info.width == 32) {
        state[info.family] = value;
    }
    else {
        const auto previous = state.find(info.family);
        if (previous == state.end()) {
            return;
        }
        const std::uint64_t shiftedMask = mask << info.bitOffset;
        state[info.family] = (previous->second & ~shiftedMask) |
            (value << info.bitOffset);
    }
}

void killRegister(ConstantState& state, const Operand& operand) {
    writeRegisterValue(state, operand, false, 0);
}

std::uint64_t arithmeticResult(const std::string& mnemonic,
    std::uint64_t left, std::uint64_t right, unsigned int width) {
    if (mnemonic == "add") {
        return (left + right) & widthMask(width);
    }
    if (mnemonic == "sub") {
        return (left - right) & widthMask(width);
    }
    if (mnemonic == "imul") {
        return (left * right) & widthMask(width);
    }
    if (mnemonic == "and") {
        return left & right & widthMask(width);
    }
    if (mnemonic == "or") {
        return (left | right) & widthMask(width);
    }
    return (left ^ right) & widthMask(width);
}

bool supportedBinaryArithmetic(const std::string& mnemonic) {
    return mnemonic == "add" || mnemonic == "sub" || mnemonic == "imul" ||
        mnemonic == "and" || mnemonic == "or" || mnemonic == "xor";
}

void killAllConstants(ConstantState& state) {
    state.clear();
}

void transferInstruction(const AsmItem& item, ConstantState& state) {
    const std::string mnemonic = lowercase(item.mnemonic);
    if (mnemonic == "call" || mnemonic == "syscall" || mnemonic == "int") {
        killAllConstants(state);
        return;
    }

    if (mnemonic == "mov" && item.ops.size() == 2) {
        if (item.ops[0].kind != OperandKind::Register) {
            return;
        }
        RegisterInfo destinationInfo;
        if (!getRegisterInfo(item.ops[0].text, destinationInfo)) {
            return;
        }
        std::uint64_t value = 0;
        const bool known = knownOperandValue(state, item.ops[1],
            destinationInfo.width, value);
        writeRegisterValue(state, item.ops[0], known, value);
        return;
    }

    if (supportedBinaryArithmetic(mnemonic) &&
        item.ops.size() == 2 && item.ops[0].kind == OperandKind::Register) {
        RegisterInfo destinationInfo;
        if (!getRegisterInfo(item.ops[0].text, destinationInfo)) {
            return;
        }

        std::uint64_t left = 0;
        std::uint64_t right = 0;
        const bool leftKnown = knownRegisterValue(state, item.ops[0], left);
        const bool rightKnown = knownOperandValue(state, item.ops[1],
            destinationInfo.width, right);
        if (mnemonic == "xor" && item.ops[1].kind == OperandKind::Register &&
            lowercaseRegister(item.ops[0].text) ==
                lowercaseRegister(item.ops[1].text)) {
            writeRegisterValue(state, item.ops[0], true, 0);
        }
        else {
            writeRegisterValue(state, item.ops[0], leftKnown && rightKnown,
                arithmeticResult(mnemonic, left, right, destinationInfo.width));
        }
        return;
    }

    if (mnemonic == "imul" && item.ops.size() == 3 &&
        item.ops[0].kind == OperandKind::Register) {
        RegisterInfo destinationInfo;
        if (!getRegisterInfo(item.ops[0].text, destinationInfo)) {
            return;
        }
        std::uint64_t left = 0;
        std::uint64_t right = 0;
        const bool leftKnown = knownOperandValue(state, item.ops[1],
            destinationInfo.width, left);
        const bool rightKnown = knownOperandValue(state, item.ops[2],
            destinationInfo.width, right);
        writeRegisterValue(state, item.ops[0], leftKnown && rightKnown,
            arithmeticResult("imul", left, right, destinationInfo.width));
        return;
    }

    if ((mnemonic == "inc" || mnemonic == "dec" || mnemonic == "neg" ||
            mnemonic == "not") &&
        item.ops.size() == 1 && item.ops[0].kind == OperandKind::Register) {
        RegisterInfo destinationInfo;
        if (!getRegisterInfo(item.ops[0].text, destinationInfo)) {
            return;
        }

        std::uint64_t value = 0;
        const bool known = knownRegisterValue(state, item.ops[0], value);
        if (known && mnemonic == "inc") {
            ++value;
        }
        else if (known && mnemonic == "dec") {
            --value;
        }
        else if (known && mnemonic == "neg") {
            value = std::uint64_t(0) - value;
        }
        else if (known && mnemonic == "not") {
            value = ~value;
        }
        writeRegisterValue(state, item.ops[0], known, value);
        return;
    }

    if (mnemonic == "lea" && !item.ops.empty()) {
        killRegister(state, item.ops[0]);
        return;
    }

    if ((mnemonic == "movzx" || mnemonic == "movsx" ||
            mnemonic == "movsxd") && !item.ops.empty()) {
        killRegister(state, item.ops[0]);
        return;
    }

    if (mnemonic == "push") {
        state.erase("rsp");
        return;
    }
    if (mnemonic == "pop") {
        if (!item.ops.empty()) {
            killRegister(state, item.ops[0]);
        }
        state.erase("rsp");
        return;
    }
    if (mnemonic == "cdq" || mnemonic == "cqo" || mnemonic == "cwd") {
        state.erase("rdx");
        return;
    }
    if (mnemonic == "cbw" || mnemonic == "cwde" || mnemonic == "cdqe") {
        state.erase("rax");
        return;
    }
    if (mnemonic == "idiv" || mnemonic == "div" ||
        mnemonic == "mul") {
        state.erase("rax");
        state.erase("rdx");
        return;
    }
    if (mnemonic == "imul") {
        state.erase("rax");
        state.erase("rdx");
        return;
    }
    if (mnemonic == "ret" || mnemonic == "retf" ||
        mnemonic == "iret" || mnemonic == "iretd" || mnemonic == "iretq" ||
        mnemonic == "jmp" || isConditionalBranch(mnemonic) ||
        mnemonic == "cmp" || mnemonic == "test" ||
        mnemonic == "nop" || mnemonic == "clc" ||
        mnemonic == "stc" || mnemonic == "cmc" ||
        mnemonic == "comiss" || mnemonic == "ucomiss" ||
        mnemonic == "movss" || mnemonic == "addss" ||
        mnemonic == "subss" || mnemonic == "mulss" ||
        mnemonic == "divss" || mnemonic == "cvtsi2ss" ||
        mnemonic == "cvtss2sd" ||
        (mnemonic.size() > 3 && mnemonic.compare(0, 3, "set") == 0)) {
        if (mnemonic.compare(0, 4, "loop") == 0) {
            state.erase("rcx");
        }
        if (mnemonic.size() > 3 && mnemonic.compare(0, 3, "set") == 0 &&
            !item.ops.empty()) {
            killRegister(state, item.ops[0]);
        }
        return;
    }

    if (mnemonic.size() > 4 && mnemonic.compare(0, 4, "cmov") == 0) {
        if (!item.ops.empty()) {
            killRegister(state, item.ops[0]);
        }
        return;
    }

    if (mnemonic == "add" || mnemonic == "sub" ||
        mnemonic == "and" || mnemonic == "or" ||
        mnemonic == "xor" || mnemonic == "imul") {
        if (!item.ops.empty()) {
            killRegister(state, item.ops[0]);
        }
        return;
    }

    killAllConstants(state);
}

std::map<std::string, std::uint64_t> mergePredecessors(
    const CTP2FunctionCFG& function, std::size_t blockId,
    const std::vector<ConstantState>& outgoing,
    const std::vector<bool>& reachable) {
    ConstantState merged;
    bool firstPredecessor = true;
    for (std::size_t predecessor : function.blocks[blockId].predecessors) {
        if (!reachable[predecessor]) {
            continue;
        }
        if (firstPredecessor) {
            merged = outgoing[predecessor];
            firstPredecessor = false;
            continue;
        }

        for (auto it = merged.begin(); it != merged.end();) {
            const auto other = outgoing[predecessor].find(it->first);
            if (other == outgoing[predecessor].end() || other->second != it->second) {
                it = merged.erase(it);
            }
            else {
                ++it;
            }
        }
    }
    return merged;
}

bool immediateFitsInstructionWidth(std::uint64_t value, unsigned int width) {
    if (width <= 32) {
        return true;
    }

    const std::uint32_t low = static_cast<std::uint32_t>(value);
    const std::uint64_t signExtended = (low & 0x80000000u) != 0
        ? (std::uint64_t(0xffffffff) << 32) | low
        : low;
    return value == signExtended;
}

long long immediateForInstruction(std::uint64_t value, unsigned int width) {
    value &= widthMask(width);
    if (width <= 32) {
        const std::uint32_t low = static_cast<std::uint32_t>(value);
        if (low <= static_cast<std::uint32_t>(
                std::numeric_limits<std::int32_t>::max())) {
            return static_cast<long long>(low);
        }
        return static_cast<long long>(std::numeric_limits<std::int32_t>::min()) +
            static_cast<long long>(low - 0x80000000u);
    }
    if (value <= static_cast<std::uint64_t>(std::numeric_limits<long long>::max())) {
        return static_cast<long long>(value);
    }
    const std::uint64_t offset = value - (std::uint64_t(1) << 63);
    return std::numeric_limits<long long>::min() + static_cast<long long>(offset);
}

bool replaceRegisterWithConstant(AsmItem& item, std::size_t operandIndex,
    const ConstantState& state, unsigned int requiredWidth,
    std::size_t& propagated) {
    if (operandIndex >= item.ops.size() ||
        item.ops[operandIndex].kind != OperandKind::Register) {
        return false;
    }
    RegisterInfo sourceInfo;
    if (!getRegisterInfo(item.ops[operandIndex].text, sourceInfo) ||
        sourceInfo.width != requiredWidth) {
        return false;
    }

    std::uint64_t value = 0;
    if (!knownRegisterValue(state, item.ops[operandIndex], value) ||
        !immediateFitsInstructionWidth(value, requiredWidth)) {
        return false;
    }

    item.ops[operandIndex] = Operand::imm(immediateForInstruction(value, requiredWidth));
    item.ops[operandIndex].width = static_cast<int>(requiredWidth / 8);
    ++propagated;
    return true;
}

void propagateInstructionOperands(AsmItem& item, const ConstantState& state,
    std::size_t& propagated) {
    if (item.kind != AsmItem::Kind::Instr || item.ops.size() < 2) {
        return;
    }

    const std::string mnemonic = lowercase(item.mnemonic);
    RegisterInfo destinationInfo;
    if (item.ops[0].kind != OperandKind::Register ||
        !getRegisterInfo(item.ops[0].text, destinationInfo)) {
        return;
    }

    if (mnemonic == "mov" && item.ops.size() == 2) {
        if (item.ops[1].kind == OperandKind::Register) {
            RegisterInfo sourceInfo;
            if (getRegisterInfo(item.ops[1].text, sourceInfo) &&
                sourceInfo.width == destinationInfo.width) {
                replaceRegisterWithConstant(item, 1, state,
                    destinationInfo.width, propagated);
            }
        }
        return;
    }

    if (mnemonic == "cmp" || mnemonic == "test") {
        replaceRegisterWithConstant(item, 1, state, destinationInfo.width, propagated);
        return;
    }

    if ((mnemonic == "add" || mnemonic == "sub" ||
            mnemonic == "and" || mnemonic == "or" ||
            mnemonic == "xor" || mnemonic == "imul") &&
        item.ops.size() == 2) {
        replaceRegisterWithConstant(item, 1, state, destinationInfo.width, propagated);
        return;
    }

    if (mnemonic == "imul" && item.ops.size() == 3) {
        replaceRegisterWithConstant(item, 2, state, destinationInfo.width, propagated);
    }
}

struct FunctionDataflow {
    std::vector<ConstantState> incoming;
    std::vector<ConstantState> outgoing;
    std::vector<bool> reachable;
};

FunctionDataflow solveConstants(const std::vector<AsmItem>& items,
    const CTP2FunctionCFG& function, std::size_t& iterations) {
    FunctionDataflow dataflow;
    const std::size_t blockCount = function.blocks.size();
    dataflow.incoming.resize(blockCount);
    dataflow.outgoing.resize(blockCount);
    dataflow.reachable.assign(blockCount, false);
    if (blockCount == 0) {
        return dataflow;
    }

    std::deque<std::size_t> worklist;
    std::vector<bool> queued(blockCount, false);
    worklist.push_back(0);
    queued[0] = true;

    while (!worklist.empty()) {
        const std::size_t blockId = worklist.front();
        worklist.pop_front();
        queued[blockId] = false;
        ++iterations;

        ConstantState incoming;
        if (blockId != 0) {
            bool hasReachablePredecessor = false;
            for (std::size_t predecessor : function.blocks[blockId].predecessors) {
                hasReachablePredecessor =
                    hasReachablePredecessor || dataflow.reachable[predecessor];
            }
            if (!hasReachablePredecessor) {
                continue;
            }
            incoming = mergePredecessors(function, blockId,
                dataflow.outgoing, dataflow.reachable);
        }

        const bool firstVisit = !dataflow.reachable[blockId];
        const bool inputChanged = dataflow.incoming[blockId] != incoming;
        dataflow.incoming[blockId] = incoming;
        dataflow.reachable[blockId] = true;

        ConstantState outgoing = incoming;
        const CTP2BasicBlock& block = function.blocks[blockId];
        for (std::size_t i = block.firstItem; i < block.endItem; ++i) {
            if (items[i].kind == AsmItem::Kind::Instr) {
                transferInstruction(items[i], outgoing);
            }
        }

        const bool outputChanged = dataflow.outgoing[blockId] != outgoing;
        dataflow.outgoing[blockId] = outgoing;
        if (firstVisit || inputChanged || outputChanged) {
            for (std::size_t successor : block.successors) {
                if (!queued[successor]) {
                    worklist.push_back(successor);
                    queued[successor] = true;
                }
            }
        }
    }

    return dataflow;
}

bool evenParity(std::uint8_t value) {
    bool parity = true;
    while (value != 0) {
        parity = !parity;
        value = static_cast<std::uint8_t>(value & (value - 1));
    }
    return parity;
}

bool evaluateConditionalBranch(const std::string& rawMnemonic,
    std::uint64_t left, std::uint64_t right, unsigned int width,
    bool& result) {
    const std::string mnemonic = lowercase(rawMnemonic);
    const std::uint64_t mask = widthMask(width);
    left &= mask;
    right &= mask;
    const std::uint64_t difference = (left - right) & mask;
    const std::uint64_t sign = std::uint64_t(1) << (width - 1);
    const bool carry = left < right;
    const bool zero = left == right;
    const bool signFlag = (difference & sign) != 0;
    const bool overflow = (((left ^ right) & (left ^ difference) & sign) != 0);
    const bool parity = evenParity(static_cast<std::uint8_t>(difference));

    if (mnemonic == "je" || mnemonic == "jz") result = zero;
    else if (mnemonic == "jne" || mnemonic == "jnz") result = !zero;
    else if (mnemonic == "jb" || mnemonic == "jc" || mnemonic == "jnae") result = carry;
    else if (mnemonic == "jae" || mnemonic == "jnb" || mnemonic == "jnc") result = !carry;
    else if (mnemonic == "jbe" || mnemonic == "jna") result = carry || zero;
    else if (mnemonic == "ja" || mnemonic == "jnbe") result = !carry && !zero;
    else if (mnemonic == "jl" || mnemonic == "jnge") result = signFlag != overflow;
    else if (mnemonic == "jge" || mnemonic == "jnl") result = signFlag == overflow;
    else if (mnemonic == "jle" || mnemonic == "jng") result = zero || (signFlag != overflow);
    else if (mnemonic == "jg" || mnemonic == "jnle") result = !zero && (signFlag == overflow);
    else if (mnemonic == "jo") result = overflow;
    else if (mnemonic == "jno") result = !overflow;
    else if (mnemonic == "js") result = signFlag;
    else if (mnemonic == "jns") result = !signFlag;
    else if (mnemonic == "jp" || mnemonic == "jpe") result = parity;
    else if (mnemonic == "jnp" || mnemonic == "jpo") result = !parity;
    else return false;
    return true;
}

bool foldConstantConditionalBranches(std::vector<AsmItem>& items,
    const CTP2ControlFlowGraph& graph, CTP2AnalysisReport& report) {
    std::vector<std::pair<std::size_t, AsmItem>> replacements;
    std::set<std::size_t> removals;

    for (const CTP2FunctionCFG& function : graph.functions) {
        FunctionDataflow dataflow =
            solveConstants(items, function, report.dataflowIterations);
        for (const CTP2BasicBlock& block : function.blocks) {
            if (!dataflow.reachable[block.id]) {
                continue;
            }
            ConstantState state = dataflow.incoming[block.id];
            for (std::size_t i = block.firstItem; i < block.endItem; ++i) {
                if (items[i].kind != AsmItem::Kind::Instr) {
                    continue;
                }
                AsmItem& item = items[i];
                if (lowercase(item.mnemonic) == "cmp" && item.ops.size() == 2) {
                    std::size_t branchIndex = i + 1;
                    while (branchIndex < block.endItem &&
                        (items[branchIndex].kind == AsmItem::Kind::Blank ||
                         items[branchIndex].kind == AsmItem::Kind::Comment)) {
                        ++branchIndex;
                    }
                    if (branchIndex < block.endItem &&
                        items[branchIndex].kind == AsmItem::Kind::Instr &&
                        isConditionalBranch(lowercase(items[branchIndex].mnemonic)) &&
                        items[branchIndex].ops.size() == 1 &&
                        items[branchIndex].ops[0].kind == OperandKind::Label) {
                        RegisterInfo compareRegister;
                        unsigned int width = 0;
                        if (item.ops[0].kind == OperandKind::Register &&
                            getRegisterInfo(item.ops[0].text, compareRegister)) {
                            width = compareRegister.width;
                        }
                        else if (item.ops[0].kind == OperandKind::Immediate) {
                            width = immediateWidthBits(item.ops[0]);
                        }

                        std::uint64_t left = 0;
                        std::uint64_t right = 0;
                        if ((width == 8 || width == 16 || width == 32 || width == 64) &&
                            knownOperandValue(state, item.ops[0], width, left) &&
                            knownOperandValue(state, item.ops[1], width, right)) {
                            bool branchTaken = false;
                            if (evaluateConditionalBranch(items[branchIndex].mnemonic,
                                    left, right, width, branchTaken)) {
                                ++report.constantBranchesFolded;
                                if (branchTaken) {
                                    replacements.push_back({ branchIndex,
                                        AsmItem::instr("jmp",
                                            { items[branchIndex].ops[0] }) });
                                }
                                else {
                                    removals.insert(branchIndex);
                                }
                            }
                        }
                    }
                }
                transferInstruction(item, state);
            }
        }
    }

    if (replacements.empty() && removals.empty()) {
        return false;
    }

    std::map<std::size_t, AsmItem> replacementByIndex;
    for (const auto& replacement : replacements) {
        replacementByIndex.insert(replacement);
    }
    std::vector<AsmItem> rewritten;
    rewritten.reserve(items.size() - removals.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (removals.find(i) != removals.end()) {
            continue;
        }
        const auto replacement = replacementByIndex.find(i);
        rewritten.push_back(replacement == replacementByIndex.end()
            ? items[i]
            : replacement->second);
    }
    items.swap(rewritten);
    return true;
}

std::size_t removeUnreachableBasicBlocks(std::vector<AsmItem>& items,
    const CTP2ControlFlowGraph& graph, CTP2AnalysisReport& report) {
    std::vector<bool> removeItem(items.size(), false);
    std::size_t removedBlocks = 0;
    std::size_t removedInstructions = 0;

    for (const CTP2FunctionCFG& function : graph.functions) {
        if (function.blocks.empty()) {
            continue;
        }

        std::vector<bool> reachable(function.blocks.size(), false);
        std::deque<std::size_t> worklist;
        const auto markReachable = [](std::size_t blockId,
            std::vector<bool>& seen, std::deque<std::size_t>& pending) {
            if (!seen[blockId]) {
                seen[blockId] = true;
                pending.push_back(blockId);
            }
        };
        markReachable(0, reachable, worklist);

        for (const CTP2BasicBlock& block : function.blocks) {
            for (std::size_t i = block.firstItem; i < block.endItem; ++i) {
                const AsmItem& item = items[i];
                if (item.kind != AsmItem::Kind::Instr) {
                    continue;
                }
                const std::string mnemonic = lowercase(item.mnemonic);
                if (mnemonic == "jmp" || isConditionalBranch(mnemonic)) {
                    continue;
                }
                for (const Operand& operand : item.ops) {
                    std::string labelName;
                    if (operand.kind == OperandKind::Label) {
                        labelName = operand.text;
                    }
                    else if (!operand.symbol.empty()) {
                        labelName = operand.symbol;
                    }
                    const auto addressTaken = function.labelToBlock.find(labelName);
                    if (!labelName.empty() && addressTaken != function.labelToBlock.end()) {
                        markReachable(addressTaken->second, reachable, worklist);
                    }
                }
            }
        }

        while (!worklist.empty()) {
            const std::size_t blockId = worklist.front();
            worklist.pop_front();
            for (std::size_t successor : function.blocks[blockId].successors) {
                markReachable(successor, reachable, worklist);
            }
        }

        for (const CTP2BasicBlock& block : function.blocks) {
            if (reachable[block.id]) {
                continue;
            }
            ++removedBlocks;
            for (std::size_t i = block.firstItem; i < block.endItem; ++i) {
                removeItem[i] = true;
                if (items[i].kind == AsmItem::Kind::Instr) {
                    ++removedInstructions;
                }
            }
        }
    }

    if (removedBlocks == 0) {
        return 0;
    }

    const std::size_t removedItems =
        static_cast<std::size_t>(std::count(removeItem.begin(), removeItem.end(), true));
    std::vector<AsmItem> retained;
    retained.reserve(items.size() - removedItems);
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (!removeItem[i]) {
            retained.push_back(items[i]);
        }
    }
    items.swap(retained);
    report.unreachableBlocksRemoved += removedBlocks;
    report.unreachableInstructionsRemoved += removedInstructions;
    return removedBlocks;
}

} // namespace

CTP2AnalysisReport optimizeCTP2(std::vector<AsmItem>& items) {
    CTP2AnalysisReport report;
    const std::size_t maximumIterations = items.size() + 1;
    for (std::size_t iteration = 0; iteration < maximumIterations; ++iteration) {
        CTP2ControlFlowGraph graph;
        std::string error;
        if (!buildCTP2ControlFlowGraph(items, graph, error)) {
            throw std::runtime_error("CTP-2 CFG construction failed: " + error);
        }

        bool changed = false;
        for (const CTP2FunctionCFG& function : graph.functions) {
            FunctionDataflow dataflow =
                solveConstants(items, function, report.dataflowIterations);
            for (std::size_t blockId = 0; blockId < function.blocks.size(); ++blockId) {
                if (!dataflow.reachable[blockId]) {
                    continue;
                }
                ConstantState state = dataflow.incoming[blockId];
                const CTP2BasicBlock& block = function.blocks[blockId];
                for (std::size_t i = block.firstItem; i < block.endItem; ++i) {
                    if (items[i].kind != AsmItem::Kind::Instr) {
                        continue;
                    }
                    const std::size_t propagationsBefore =
                        report.constantOperandPropagations;
                    propagateInstructionOperands(items[i], state,
                        report.constantOperandPropagations);
                    changed = changed ||
                        propagationsBefore != report.constantOperandPropagations;
                    transferInstruction(items[i], state);
                }
            }
        }

        changed = foldConstantConditionalBranches(items, graph, report) || changed;

        CTP2ControlFlowGraph updatedGraph;
        if (!buildCTP2ControlFlowGraph(items, updatedGraph, error)) {
            throw std::runtime_error("CTP-2 CFG rebuild failed: " + error);
        }
        changed = removeUnreachableBasicBlocks(items, updatedGraph, report) != 0 || changed;
        if (changed) {
            continue;
        }

        report.functionCount = updatedGraph.functions.size();
        report.indirectJumpCount = updatedGraph.indirectJumpCount;
        for (const CTP2FunctionCFG& function : updatedGraph.functions) {
            report.basicBlockCount += function.blocks.size();
            for (const CTP2BasicBlock& block : function.blocks) {
                report.controlFlowEdgeCount += block.successors.size();
            }

            FunctionDataflow dataflow =
                solveConstants(items, function, report.dataflowIterations);
            for (std::size_t blockId = 0; blockId < function.blocks.size(); ++blockId) {
                if (dataflow.reachable[blockId]) {
                    report.knownConstantsAtBlockExit +=
                        dataflow.outgoing[blockId].size();
                }
            }
        }
        break;
    }
    return report;
}

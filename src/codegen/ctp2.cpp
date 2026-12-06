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
                                    ++report.instructionsRewritten;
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

struct StackSlot {
    long long displacement;
    int width;
};

bool operator<(const StackSlot& left, const StackSlot& right) {
    if (left.displacement != right.displacement) {
        return left.displacement < right.displacement;
    }
    return left.width < right.width;
}

bool stackSlotsOverlap(const StackSlot& left, const StackSlot& right) {
    const long long leftEnd = left.displacement + left.width;
    const long long rightEnd = right.displacement + right.width;
    return left.displacement < rightEnd && right.displacement < leftEnd;
}

bool getFrameSlot(const Operand& operand, int width, StackSlot& slot) {
    if (operand.kind != OperandKind::Memory || !operand.symbol.empty() ||
        lowercase(operand.base) != "rbp" || width <= 0 || width > 8) {
        return false;
    }
    slot = { operand.disp, width };
    return true;
}

int memoryOperandWidth(const AsmItem& item, std::size_t operandIndex) {
    const Operand& operand = item.ops[operandIndex];
    if (operand.width > 0) {
        return operand.width;
    }

    for (const Operand& other : item.ops) {
        RegisterInfo info;
        if (other.kind == OperandKind::Register &&
            getRegisterInfo(other.text, info)) {
            return static_cast<int>(info.width / 8);
        }
    }

    const std::string mnemonic = lowercase(item.mnemonic);
    if (mnemonic.size() >= 2 && mnemonic.compare(mnemonic.size() - 2, 2, "ss") == 0) {
        return 4;
    }
    if (mnemonic.size() >= 2 && mnemonic.compare(mnemonic.size() - 2, 2, "sd") == 0) {
        return 8;
    }
    return 0;
}

bool functionTakesFrameAddress(const std::vector<AsmItem>& items,
    const CTP2FunctionCFG& function) {
    for (std::size_t i = function.firstItem; i < function.endItem; ++i) {
        const AsmItem& item = items[i];
        if (item.kind != AsmItem::Kind::Instr ||
            lowercase(item.mnemonic) != "lea" || item.ops.size() < 2) {
            continue;
        }
        StackSlot slot;
        if (getFrameSlot(item.ops[1], memoryOperandWidth(item, 1), slot)) {
            return true;
        }
    }
    return false;
}

bool isMoveMnemonic(const std::string& mnemonic) {
    return mnemonic == "mov" || mnemonic == "movss" || mnemonic == "movsd";
}

std::size_t eliminateDeadStoresInBlock(std::vector<AsmItem>& items,
    const CTP2BasicBlock& block) {
    struct PendingStore {
        std::size_t itemIndex;
        StackSlot slot;
    };

    std::vector<PendingStore> pending;
    std::set<std::size_t> removed;

    for (std::size_t i = block.firstItem; i < block.endItem; ++i) {
        const AsmItem& item = items[i];
        if (item.kind != AsmItem::Kind::Instr) {
            continue;
        }

        const std::string mnemonic = lowercase(item.mnemonic);
        if (mnemonic == "call") {
            pending.clear();
            continue;
        }

        struct MemoryAccess {
            StackSlot slot;
            bool reads;
            bool writes;
        };
        std::vector<MemoryAccess> memoryAccesses;
        bool unknownMemoryAccess = false;
        for (std::size_t operandIndex = 0; operandIndex < item.ops.size(); ++operandIndex) {
            const Operand& operand = item.ops[operandIndex];
            if (operand.kind != OperandKind::Memory) {
                continue;
            }
            if (mnemonic == "lea" && operandIndex == 1) {
                continue;
            }

            StackSlot slot;
            const int width = memoryOperandWidth(item, operandIndex);
            if (!getFrameSlot(operand, width, slot)) {
                unknownMemoryAccess = true;
                break;
            }

            const bool writes = operandIndex == 0;
            const bool reads = !isMoveMnemonic(mnemonic) || operandIndex != 0;
            memoryAccesses.push_back({ slot, reads, writes });
        }

        if (unknownMemoryAccess) {
            pending.clear();
            continue;
        }

        bool hasRead = false;
        bool hasWrite = false;
        for (const MemoryAccess& access : memoryAccesses) {
            hasRead = hasRead || access.reads;
            hasWrite = hasWrite || access.writes;
        }

        if (hasRead) {
            for (const MemoryAccess& access : memoryAccesses) {
                if (!access.reads) {
                    continue;
                }
                pending.erase(std::remove_if(pending.begin(), pending.end(),
                    [&access](const PendingStore& store) {
                        return stackSlotsOverlap(store.slot, access.slot);
                    }), pending.end());
            }
        }

        if (!hasWrite || item.ops.empty() ||
            item.ops[0].kind != OperandKind::Memory) {
            continue;
        }

        StackSlot destination;
        if (memoryAccesses.size() != 1 ||
            !getFrameSlot(item.ops[0], memoryOperandWidth(item, 0), destination) ||
            !isMoveMnemonic(mnemonic) || hasRead) {
            pending.clear();
            continue;
        }

        for (auto store = pending.begin(); store != pending.end();) {
            const long long oldEnd = store->slot.displacement + store->slot.width;
            const long long newEnd = destination.displacement + destination.width;
            const bool fullyOverwritten =
                destination.displacement <= store->slot.displacement &&
                newEnd >= oldEnd;
            if (fullyOverwritten) {
                removed.insert(store->itemIndex);
                store = pending.erase(store);
            }
            else {
                ++store;
            }
        }
        pending.push_back({ i, destination });
    }

    if (removed.empty()) {
        return 0;
    }

    std::vector<AsmItem> retained;
    retained.reserve(items.size() - removed.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (removed.find(i) == removed.end()) {
            retained.push_back(items[i]);
        }
    }
    items.swap(retained);
    return removed.size();
}

std::size_t eliminateDeadStores(std::vector<AsmItem>& items,
    const CTP2ControlFlowGraph& graph) {
    struct BlockRange {
        std::size_t first;
        std::size_t end;
        bool frameAddressTaken;
    };
    std::vector<BlockRange> blockRanges;
    for (const CTP2FunctionCFG& function : graph.functions) {
        const bool frameAddressTaken = functionTakesFrameAddress(items, function);
        for (const CTP2BasicBlock& block : function.blocks) {
            blockRanges.push_back({
                block.firstItem, block.endItem, frameAddressTaken
            });
        }
    }

    std::sort(blockRanges.begin(), blockRanges.end(),
        [](const BlockRange& left, const BlockRange& right) {
            return left.first > right.first;
        });

    std::size_t removed = 0;
    for (const BlockRange& range : blockRanges) {
        if (range.frameAddressTaken) {
            continue;
        }
        CTP2BasicBlock block;
        block.firstItem = range.first;
        block.endItem = range.end;
        removed += eliminateDeadStoresInBlock(items, block);
    }
    return removed;
}

const unsigned int CTP2StatusFlags =
    (1u << 0) | (1u << 1) | (1u << 2) | (1u << 3) | (1u << 4) | (1u << 5);

unsigned int flagsReadByCTP2(const std::string& mnemonic) {
    if (mnemonic == "je" || mnemonic == "jz" ||
        mnemonic == "jne" || mnemonic == "jnz") return 1u << 3;
    if (mnemonic == "jb" || mnemonic == "jc" || mnemonic == "jnae" ||
        mnemonic == "jae" || mnemonic == "jnb" || mnemonic == "jnc") return 1u;
    if (mnemonic == "jbe" || mnemonic == "jna" ||
        mnemonic == "ja" || mnemonic == "jnbe") return 1u | (1u << 3);
    if (mnemonic == "jl" || mnemonic == "jnge" ||
        mnemonic == "jge" || mnemonic == "jnl") return (1u << 4) | (1u << 5);
    if (mnemonic == "jle" || mnemonic == "jng" ||
        mnemonic == "jg" || mnemonic == "jnle") {
        return (1u << 3) | (1u << 4) | (1u << 5);
    }
    if (mnemonic == "jo" || mnemonic == "jno") return 1u << 5;
    if (mnemonic == "js" || mnemonic == "jns") return 1u << 4;
    if (mnemonic == "jp" || mnemonic == "jpe" ||
        mnemonic == "jnp" || mnemonic == "jpo") return 1u << 1;
    if (mnemonic == "adc" || mnemonic == "sbb") return 1u;
    if ((mnemonic.size() > 3 && mnemonic.compare(0, 3, "set") == 0) ||
        (mnemonic.size() > 4 && mnemonic.compare(0, 4, "cmov") == 0) ||
        mnemonic == "lahf" || mnemonic == "pushf" || mnemonic == "pushfq") {
        return CTP2StatusFlags;
    }
    if (isConditionalBranch(mnemonic)) {
        return CTP2StatusFlags;
    }
    return 0;
}

unsigned int flagsWrittenByCTP2(const std::string& mnemonic) {
    if (mnemonic == "inc" || mnemonic == "dec") {
        return CTP2StatusFlags & ~1u;
    }
    if (mnemonic == "imul") {
        return CTP2StatusFlags;
    }
    if (mnemonic == "add" || mnemonic == "sub" || mnemonic == "cmp" ||
        mnemonic == "and" || mnemonic == "or" || mnemonic == "xor" ||
        mnemonic == "test" || mnemonic == "neg") {
        return CTP2StatusFlags;
    }
    return 0;
}

bool flagsDeadAfterInBlock(const std::vector<AsmItem>& items,
    std::size_t instructionIndex, std::size_t blockEnd) {
    unsigned int pendingFlags = CTP2StatusFlags;
    for (std::size_t i = instructionIndex + 1; i < blockEnd; ++i) {
        const AsmItem& item = items[i];
        if (item.kind == AsmItem::Kind::Blank || item.kind == AsmItem::Kind::Comment) {
            continue;
        }
        if (item.kind == AsmItem::Kind::Label) {
            return false;
        }
        if (item.kind != AsmItem::Kind::Instr) {
            return false;
        }

        const std::string mnemonic = lowercase(item.mnemonic);
        if (isReturn(mnemonic)) {
            return true;
        }
        if (mnemonic == "jmp" && item.ops.size() == 1 &&
            item.ops[0].kind == OperandKind::Label) {
            std::size_t targetIndex = items.size();
            for (std::size_t target = 0; target < items.size(); ++target) {
                if (items[target].kind == AsmItem::Kind::Label &&
                    items[target].text == item.ops[0].text) {
                    targetIndex = target;
                    break;
                }
            }
            if (targetIndex == items.size()) {
                return false;
            }
            for (std::size_t target = targetIndex + 1; target < items.size(); ++target) {
                const AsmItem& targetItem = items[target];
                if (targetItem.kind == AsmItem::Kind::Blank ||
                    targetItem.kind == AsmItem::Kind::Comment ||
                    targetItem.kind == AsmItem::Kind::Label) {
                    continue;
                }
                if (targetItem.kind != AsmItem::Kind::Instr) {
                    return false;
                }
                const std::string targetMnemonic = lowercase(targetItem.mnemonic);
                if (isReturn(targetMnemonic)) {
                    return true;
                }
                if ((flagsReadByCTP2(targetMnemonic) & pendingFlags) != 0) {
                    return false;
                }
                pendingFlags &= ~flagsWrittenByCTP2(targetMnemonic);
                if (pendingFlags == 0) {
                    return true;
                }
                if (targetMnemonic == "call" || targetMnemonic == "jmp" ||
                    isConditionalBranch(targetMnemonic) ||
                    (flagsWrittenByCTP2(targetMnemonic) == 0 &&
                     targetMnemonic != "mov" && targetMnemonic != "movss" &&
                     targetMnemonic != "movsd" && targetMnemonic != "movzx" &&
                     targetMnemonic != "movsx" && targetMnemonic != "movsxd" &&
                     targetMnemonic != "lea" && targetMnemonic != "push" &&
                     targetMnemonic != "pop" && targetMnemonic != "nop" &&
                     targetMnemonic != "cdq" && targetMnemonic != "cqo" &&
                     targetMnemonic != "cwd" && targetMnemonic != "idiv" &&
                     targetMnemonic != "div" && targetMnemonic != "mul" &&
                     !(targetMnemonic.size() > 3 &&
                       targetMnemonic.compare(0, 3, "set") == 0) &&
                     !(targetMnemonic.size() > 4 &&
                       targetMnemonic.compare(0, 4, "cmov") == 0))) {
                    return false;
                }
            }
            return false;
        }
        if ((flagsReadByCTP2(mnemonic) & pendingFlags) != 0) {
            return false;
        }
        pendingFlags &= ~flagsWrittenByCTP2(mnemonic);
        if (pendingFlags == 0) {
            return true;
        }
        if (mnemonic == "call" || mnemonic == "jmp" ||
            (flagsWrittenByCTP2(mnemonic) == 0 &&
             mnemonic != "mov" && mnemonic != "movss" && mnemonic != "movsd" &&
             mnemonic != "movzx" && mnemonic != "movsx" && mnemonic != "movsxd" &&
             mnemonic != "lea" && mnemonic != "push" && mnemonic != "pop" &&
             mnemonic != "nop" && mnemonic != "cdq" && mnemonic != "cqo" &&
             mnemonic != "cwd" && mnemonic != "idiv" && mnemonic != "div" &&
             mnemonic != "mul" && mnemonic != "ret" &&
             !(mnemonic.size() > 3 && mnemonic.compare(0, 3, "set") == 0) &&
             !(mnemonic.size() > 4 && mnemonic.compare(0, 4, "cmov") == 0))) {
            return false;
        }
    }
    return false;
}

struct CSELocation {
    bool isMemory = false;
    std::string registerFamily;
    Operand operand;
    StackSlot slot = { 0, 0 };
};

struct CSEExpression {
    std::uint64_t value = 0;
    unsigned int width = 0;
    std::vector<CSELocation> locations;
};

class LocalCSE {
public:
    LocalCSE(std::vector<AsmItem>& items, const CTP2BasicBlock& block,
        bool trackFrameMemory)
        : items_(items), block_(block), trackFrameMemory_(trackFrameMemory) {}

    std::size_t run() {
        for (std::size_t i = block_.firstItem; i < block_.endItem; ++i) {
            AsmItem& item = items_[i];
            if (item.kind != AsmItem::Kind::Instr) {
                continue;
            }
            currentIndex_ = i;
            process(item, i);
        }
        return eliminated_;
    }

    std::size_t setupInstructionsRemoved() const {
        return setupInstructionsRemoved_;
    }

private:
    struct StackValue {
        std::uint64_t value;
        std::set<std::size_t> origins;
    };

    std::vector<AsmItem>& items_;
    const CTP2BasicBlock& block_;
    bool trackFrameMemory_;
    std::uint64_t nextValue_ = 1;
    std::size_t eliminated_ = 0;
    std::size_t setupInstructionsRemoved_ = 0;
    std::size_t currentIndex_ = 0;
    std::map<std::string, std::uint64_t> registerValues_;
    std::map<std::string, std::set<std::size_t>> registerOrigins_;
    std::map<StackSlot, std::uint64_t> memoryValues_;
    std::map<std::string, std::uint64_t> immediateValues_;
    std::map<std::string, CSEExpression> expressions_;
    std::vector<StackValue> pushedValues_;

    std::uint64_t freshValue() {
        return nextValue_++;
    }

    std::string registerFamily(const Operand& operand) const {
        RegisterInfo info;
        return operand.kind == OperandKind::Register &&
            getRegisterInfo(operand.text, info) ? info.family : std::string();
    }

    std::uint64_t valueForRegister(const Operand& operand) {
        const std::string family = registerFamily(operand);
        if (family.empty()) {
            return freshValue();
        }
        const auto found = registerValues_.find(family);
        if (found != registerValues_.end()) {
            return found->second;
        }
        const std::uint64_t value = freshValue();
        registerValues_[family] = value;
        return value;
    }

    std::uint64_t valueForOperand(const Operand& operand, int width) {
        if (operand.kind == OperandKind::Register) {
            return valueForRegister(operand);
        }
        if (operand.kind == OperandKind::Immediate) {
            const unsigned int bitWidth = width > 0 && width <= 8
                ? static_cast<unsigned int>(width * 8)
                : static_cast<unsigned int>(width);
            const std::uint64_t mask = bitWidth > 0 && bitWidth <= 64
                ? widthMask(bitWidth)
                : std::numeric_limits<std::uint64_t>::max();
            const std::uint64_t value =
                static_cast<std::uint64_t>(operand.immVal) & mask;
            const std::string key =
                std::to_string(bitWidth) + ":" + std::to_string(value);
            const auto found = immediateValues_.find(key);
            if (found != immediateValues_.end()) {
                return found->second;
            }
            const std::uint64_t id = freshValue();
            immediateValues_[key] = id;
            return id;
        }
        if (operand.kind == OperandKind::Memory && trackFrameMemory_) {
            StackSlot slot;
            if (getFrameSlot(operand, width, slot)) {
                const auto found = memoryValues_.find(slot);
                if (found != memoryValues_.end()) {
                    return found->second;
                }
                const std::uint64_t id = freshValue();
                memoryValues_[slot] = id;
                return id;
            }
        }
        return freshValue();
    }

    void removeLocationFromExpressions(const CSELocation& location) {
        for (auto expression = expressions_.begin(); expression != expressions_.end();) {
            auto& locations = expression->second.locations;
            locations.erase(std::remove_if(locations.begin(), locations.end(),
                [&location](const CSELocation& candidate) {
                    if (candidate.isMemory != location.isMemory) {
                        return false;
                    }
                    if (location.isMemory) {
                        return stackSlotsOverlap(candidate.slot, location.slot);
                    }
                    return candidate.registerFamily == location.registerFamily;
                }), locations.end());
            ++expression;
        }
    }

    void writeRegister(const Operand& operand, std::uint64_t value,
        const std::set<std::size_t>& origins = {}) {
        const std::string family = registerFamily(operand);
        if (family.empty()) {
            return;
        }
        CSELocation location;
        location.registerFamily = family;
        removeLocationFromExpressions(location);
        registerValues_[family] = value;
        registerOrigins_[family] = origins;
    }

    void writeMemory(const StackSlot& slot, std::uint64_t value) {
        CSELocation location;
        location.isMemory = true;
        location.slot = slot;
        removeLocationFromExpressions(location);
        for (auto it = memoryValues_.begin(); it != memoryValues_.end();) {
            if (stackSlotsOverlap(it->first, slot)) {
                it = memoryValues_.erase(it);
            }
            else {
                ++it;
            }
        }
        memoryValues_[slot] = value;
        for (auto& expression : expressions_) {
            if (expression.second.value == value &&
                expression.second.width == static_cast<unsigned int>(slot.width * 8)) {
                CSELocation available;
                available.isMemory = true;
                available.slot = slot;
                available.operand = Operand::mem("rbp",
                    static_cast<int>(slot.displacement));
                available.operand.width = slot.width;
                expression.second.locations.push_back(available);
            }
        }
    }

    void clearRegisterState() {
        registerValues_.clear();
        registerOrigins_.clear();
        for (auto expression = expressions_.begin(); expression != expressions_.end();) {
            auto& locations = expression->second.locations;
            locations.erase(std::remove_if(locations.begin(), locations.end(),
                [](const CSELocation& location) { return !location.isMemory; }),
                locations.end());
            ++expression;
        }
    }

    void clearMemoryState() {
        memoryValues_.clear();
        for (auto expression = expressions_.begin(); expression != expressions_.end();) {
            auto& locations = expression->second.locations;
            locations.erase(std::remove_if(locations.begin(), locations.end(),
                [](const CSELocation& location) { return location.isMemory; }),
                locations.end());
            ++expression;
        }
    }

    bool getArithmeticExpression(const AsmItem& item,
        std::string& key, Operand& destination, unsigned int& resultWidth) {
        const std::string mnemonic = lowercase(item.mnemonic);
        const bool binary = mnemonic == "add" || mnemonic == "sub" ||
            mnemonic == "imul" || mnemonic == "and" ||
            mnemonic == "or" || mnemonic == "xor";
        if (!binary || item.ops.size() != 2 ||
            item.ops[0].kind != OperandKind::Register ||
            item.ops[1].kind != OperandKind::Register) {
            return false;
        }

        RegisterInfo destinationInfo, sourceInfo;
        if (!getRegisterInfo(item.ops[0].text, destinationInfo) ||
            !getRegisterInfo(item.ops[1].text, sourceInfo) ||
            destinationInfo.width != sourceInfo.width) {
            return false;
        }

        destination = item.ops[0];
        resultWidth = destinationInfo.width;
        std::uint64_t left = valueForRegister(item.ops[0]);
        std::uint64_t right = valueForRegister(item.ops[1]);
        if (mnemonic != "sub" && right < left) {
            std::swap(left, right);
        }
        key = mnemonic + ":" + std::to_string(destinationInfo.width) + ":" +
            std::to_string(left) + ":" + std::to_string(right);
        return true;
    }

    std::set<std::size_t> expressionInputOrigins(const AsmItem& item) const {
        std::set<std::size_t> origins;
        for (const Operand& operand : item.ops) {
            const std::string family = registerFamily(operand);
            const auto found = registerOrigins_.find(family);
            if (!family.empty() && found != registerOrigins_.end()) {
                origins.insert(found->second.begin(), found->second.end());
            }
        }
        return origins;
    }

    bool canRemoveExpressionSetup(const std::set<std::size_t>& origins,
        std::size_t instructionIndex) const {
        if (origins.empty()) {
            return false;
        }

        std::size_t firstOrigin = instructionIndex;
        std::size_t pushes = 0;
        std::size_t pops = 0;
        for (std::size_t origin : origins) {
            if (origin >= instructionIndex) {
                return false;
            }
            firstOrigin = std::min(firstOrigin, origin);
            const AsmItem& item = items_[origin];
            if (item.kind != AsmItem::Kind::Instr) {
                return false;
            }
            const std::string mnemonic = lowercase(item.mnemonic);
            if (mnemonic == "mov" && item.ops.size() == 2 &&
                item.ops[0].kind == OperandKind::Register &&
                item.ops[1].kind == OperandKind::Memory) {
                StackSlot slot;
                if (!trackFrameMemory_ ||
                    !getFrameSlot(item.ops[1], memoryOperandWidth(item, 1), slot)) {
                    return false;
                }
            }
            else if (mnemonic == "push" && item.ops.size() == 1 &&
                item.ops[0].kind == OperandKind::Register) {
                ++pushes;
            }
            else if (mnemonic == "pop" && item.ops.size() == 1 &&
                item.ops[0].kind == OperandKind::Register) {
                ++pops;
            }
            else {
                return false;
            }
        }
        if (pushes != pops) {
            return false;
        }

        std::vector<unsigned int> stackWidths;
        for (std::size_t i = firstOrigin; i < instructionIndex; ++i) {
            if (items_[i].kind == AsmItem::Kind::Blank ||
                items_[i].kind == AsmItem::Kind::Comment) {
                continue;
            }
            if (items_[i].kind != AsmItem::Kind::Instr ||
                origins.find(i) == origins.end()) {
                return false;
            }
            const AsmItem& item = items_[i];
            const std::string mnemonic = lowercase(item.mnemonic);
            if (mnemonic == "push" || mnemonic == "pop") {
                RegisterInfo info;
                if (item.ops.size() != 1 ||
                    !getRegisterInfo(item.ops[0].text, info)) {
                    return false;
                }
                if (mnemonic == "push") {
                    stackWidths.push_back(info.width);
                }
                else if (stackWidths.empty() ||
                    stackWidths.back() != info.width) {
                    return false;
                }
                else {
                    stackWidths.pop_back();
                }
            }
        }
        return stackWidths.empty();
    }

    void processMove(AsmItem& item) {
        if (item.ops.size() != 2) {
            clearRegisterState();
            clearMemoryState();
            return;
        }
        const Operand& destination = item.ops[0];
        const Operand& source = item.ops[1];
        if (destination.kind == OperandKind::Register) {
            RegisterInfo info;
            if (!getRegisterInfo(destination.text, info)) {
                clearRegisterState();
                return;
            }
            const std::uint64_t value =
                valueForOperand(source, static_cast<int>(info.width / 8));
            std::set<std::size_t> origins;
            if (source.kind == OperandKind::Memory && trackFrameMemory_) {
                StackSlot slot;
                if (getFrameSlot(source, static_cast<int>(info.width / 8), slot)) {
                    origins.insert(currentIndex_);
                }
            }
            else if (source.kind == OperandKind::Register) {
                const std::string sourceFamily = registerFamily(source);
                const auto sourceOrigins = registerOrigins_.find(sourceFamily);
                if (sourceOrigins != registerOrigins_.end()) {
                    origins = sourceOrigins->second;
                }
            }
            writeRegister(destination, value, origins);
            for (auto& expression : expressions_) {
                if (expression.second.value == value) {
                    CSELocation location;
                    location.registerFamily = info.family;
                    location.operand = destination;
                    expression.second.locations.push_back(location);
                }
            }
            return;
        }
        if (destination.kind == OperandKind::Memory && trackFrameMemory_) {
            const int width = memoryOperandWidth(item, 0);
            StackSlot slot;
            if (getFrameSlot(destination, width, slot) &&
                source.kind == OperandKind::Register) {
                writeMemory(slot, valueForRegister(source));
                return;
            }
        }
        clearMemoryState();
    }

    void process(AsmItem& item, std::size_t index) {
        const std::string mnemonic = lowercase(item.mnemonic);

        if (mnemonic == "call") {
            clearRegisterState();
            return;
        }
        if (mnemonic == "mov" || mnemonic == "movss" || mnemonic == "movsd") {
            processMove(item);
            return;
        }
        if (mnemonic == "push" && item.ops.size() == 1 &&
            item.ops[0].kind == OperandKind::Register) {
            StackValue pushed = {
                valueForRegister(item.ops[0]),
                expressionInputOrigins(item)
            };
            if (!pushed.origins.empty()) {
                pushed.origins.insert(index);
            }
            pushedValues_.push_back(pushed);
            return;
        }
        if (mnemonic == "pop" && item.ops.size() == 1 &&
            item.ops[0].kind == OperandKind::Register) {
            const std::uint64_t value = pushedValues_.empty()
                ? freshValue() : pushedValues_.back().value;
            std::set<std::size_t> origins;
            if (!pushedValues_.empty()) {
                origins = pushedValues_.back().origins;
                pushedValues_.pop_back();
            }
            if (!origins.empty()) {
                origins.insert(index);
            }
            writeRegister(item.ops[0], value, origins);
            return;
        }

        std::string expressionKey;
        Operand destination;
        unsigned int resultWidth = 0;
        if (getArithmeticExpression(item, expressionKey, destination, resultWidth)) {
            const std::string destinationFamily = registerFamily(destination);
            auto expression = expressions_.find(expressionKey);
            if (expression != expressions_.end() &&
                flagsDeadAfterInBlock(items_, index, block_.endItem)) {
                const auto available = std::find_if(
                    expression->second.locations.begin(),
                    expression->second.locations.end(),
                    [this, &destinationFamily, &item, index](
                        const CSELocation& location) {
                        if (!location.isMemory &&
                            location.registerFamily == destinationFamily) {
                            return false;
                        }
                        if (location.isMemory) {
                            return canRemoveExpressionSetup(
                                expressionInputOrigins(item), index);
                        }
                        return true;
                    });
                if (available != expression->second.locations.end()) {
                    const std::uint64_t value = expression->second.value;
                    const bool usesMemory = available->isMemory;
                    const Operand source = available->operand;
                    const std::set<std::size_t> setupOrigins = usesMemory
                        ? expressionInputOrigins(item)
                        : std::set<std::size_t>();
                    item = AsmItem::instr("mov", { destination, source });
                    writeRegister(destination, value);
                    if (usesMemory) {
                        std::set<std::string> overwrittenFamilies;
                        for (std::size_t origin : setupOrigins) {
                            const AsmItem& setup = items_[origin];
                            if ((lowercase(setup.mnemonic) == "mov" ||
                                    lowercase(setup.mnemonic) == "pop") &&
                                !setup.ops.empty()) {
                                const std::string family =
                                    registerFamily(setup.ops[0]);
                                if (!family.empty()) {
                                    overwrittenFamilies.insert(family);
                                }
                            }
                            items_[origin] = AsmItem::blank();
                        }
                        for (const std::string& family : overwrittenFamilies) {
                            if (family != destinationFamily) {
                                writeRegister(Operand::reg(family), freshValue());
                            }
                        }
                        setupInstructionsRemoved_ += setupOrigins.size();
                    }
                    CSELocation result;
                    result.registerFamily = destinationFamily;
                    result.operand = destination;
                    CSEExpression& cached = expressions_[expressionKey];
                    cached.value = value;
                    cached.width = resultWidth;
                    cached.locations.push_back(result);
                    ++eliminated_;
                    return;
                }
            }

            const std::uint64_t value = expression == expressions_.end()
                ? freshValue() : expression->second.value;
            writeRegister(destination, value);
            CSEExpression& cached = expressions_[expressionKey];
            cached.value = value;
            cached.width = resultWidth;
            CSELocation result;
            result.registerFamily = destinationFamily;
            result.operand = destination;
            cached.locations.push_back(result);
            return;
        }

        if (mnemonic == "cmp" || mnemonic == "test" || mnemonic == "jmp" ||
            isConditionalBranch(mnemonic) || isReturn(mnemonic) ||
            mnemonic == "nop" || mnemonic == "cdq" || mnemonic == "cqo" ||
            mnemonic == "cwd") {
            if (mnemonic == "cdq" || mnemonic == "cqo" || mnemonic == "cwd") {
                writeRegister(Operand::reg("rdx"), freshValue());
            }
            if (std::any_of(item.ops.begin(), item.ops.end(),
                    [](const Operand& operand) {
                        return operand.kind == OperandKind::Memory;
                    }) && trackFrameMemory_) {
                clearMemoryState();
            }
            return;
        }

        if (mnemonic == "lea" || mnemonic == "movzx" ||
            mnemonic == "movsx" || mnemonic == "movsxd" ||
            (mnemonic.size() > 3 && mnemonic.compare(0, 3, "set") == 0)) {
            if (!item.ops.empty() && item.ops[0].kind == OperandKind::Register) {
                writeRegister(item.ops[0], freshValue());
            }
            return;
        }

        if ((mnemonic == "inc" || mnemonic == "dec" || mnemonic == "neg" ||
                mnemonic == "not") && !item.ops.empty() &&
            item.ops[0].kind == OperandKind::Register) {
            writeRegister(item.ops[0], freshValue());
            return;
        }

        if (mnemonic == "idiv" || mnemonic == "div" || mnemonic == "mul") {
            writeRegister(Operand::reg("rax"), freshValue());
            writeRegister(Operand::reg("rdx"), freshValue());
            return;
        }

        if (std::any_of(item.ops.begin(), item.ops.end(),
                [](const Operand& operand) {
                    return operand.kind == OperandKind::Memory;
                })) {
            clearMemoryState();
        }
        clearRegisterState();
    }
};

std::size_t eliminateCommonSubexpressions(std::vector<AsmItem>& items,
    const CTP2ControlFlowGraph& graph, std::size_t& setupInstructionsRemoved) {
    std::size_t eliminated = 0;
    for (const CTP2FunctionCFG& function : graph.functions) {
        const bool trackFrameMemory = !functionTakesFrameAddress(items, function);
        for (const CTP2BasicBlock& block : function.blocks) {
            LocalCSE cse(items, block, trackFrameMemory);
            eliminated += cse.run();
            setupInstructionsRemoved += cse.setupInstructionsRemoved();
        }
    }
    return eliminated;
}

} // namespace

CTP2AnalysisReport optimizeCTP2(std::vector<AsmItem>& items) {
    CTP2AnalysisReport report;
    for (const AsmItem& item : items) {
        if (item.kind == AsmItem::Kind::Instr) {
            ++report.instructionsBefore;
        }
    }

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
                    if (propagationsBefore != report.constantOperandPropagations) {
                        ++report.instructionsRewritten;
                        changed = true;
                    }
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

        const std::size_t cseRewrites = eliminateCommonSubexpressions(items,
            updatedGraph, report.cseSetupInstructionsRemoved);
        report.commonSubexpressionsEliminated += cseRewrites;
        report.instructionsRewritten += cseRewrites;
        report.deadStoresRemoved += eliminateDeadStores(items, updatedGraph);
        if (report.deadStoresRemoved != 0) {
            if (!buildCTP2ControlFlowGraph(items, updatedGraph, error)) {
                throw std::runtime_error(
                    "CTP-2 CFG rebuild after dead-store elimination failed: " + error);
            }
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
    for (const AsmItem& item : items) {
        if (item.kind == AsmItem::Kind::Instr) {
            ++report.instructionsAfter;
        }
    }
    return report;
}

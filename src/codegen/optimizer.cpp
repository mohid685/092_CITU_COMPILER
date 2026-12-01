#include "optimizer.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <limits>
#include <map>
#include <set>

namespace {

using FlagMask = unsigned int;

const FlagMask CarryFlag = 1u << 0;
const FlagMask ParityFlag = 1u << 1;
const FlagMask AuxiliaryFlag = 1u << 2;
const FlagMask ZeroFlag = 1u << 3;
const FlagMask SignFlag = 1u << 4;
const FlagMask OverflowFlag = 1u << 5;
const FlagMask AllStatusFlags = CarryFlag | ParityFlag | AuxiliaryFlag |
    ZeroFlag | SignFlag | OverflowFlag;

struct RuleOutcome {
    std::size_t applications = 0;
    std::size_t instructionsRewritten = 0;
};

using RuleFunction = RuleOutcome (*)(std::vector<AsmItem>&);

struct OptimizationRule {
    const char* name;
    RuleFunction apply;
};

struct RegisterFamily {
    const char* full;
    const char* dword;
    const char* word;
    const char* lowByte;
    const char* highByte;
};

struct RegisterInfo {
    std::string base;
    unsigned int width = 0;
};

std::string lowercase(const std::string& value) {
    std::string result = value;
    std::transform(result.begin(), result.end(), result.begin(),
        [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return result;
}

bool startsWith(const std::string& value, const char* prefix) {
    const std::string prefixText(prefix);
    return value.size() >= prefixText.size() &&
        value.compare(0, prefixText.size(), prefixText) == 0;
}

bool getRegisterInfo(const std::string& rawName, RegisterInfo& info) {
    static const std::array<RegisterFamily, 16> families = {{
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
    }};

    const std::string name = lowercase(rawName);
    for (const RegisterFamily& family : families) {
        if (name == family.full) {
            info = { family.full, 64 };
            return true;
        }
        if (name == family.dword) {
            info = { family.full, 32 };
            return true;
        }
        if (name == family.word) {
            info = { family.full, 16 };
            return true;
        }
        if (name == family.lowByte) {
            info = { family.full, 8 };
            return true;
        }
        if (family.highByte != nullptr && name == family.highByte) {
            info = { family.full, 8 };
            return true;
        }
    }

    return false;
}

bool isFullWidthGeneralRegister(const Operand& operand) {
    RegisterInfo info;
    return operand.kind == OperandKind::Register &&
        operand.width == 0 &&
        getRegisterInfo(operand.text, info) &&
        info.width == 64;
}

bool isKnownNoFlagInstruction(const std::string& mnemonic) {
    if (startsWith(mnemonic, "mov")) {
        return true;
    }

    return mnemonic == "lea" || mnemonic == "push" || mnemonic == "pop" ||
        mnemonic == "cdq" || mnemonic == "cqo" ||
        mnemonic == "cvtsi2ss" || mnemonic == "cvtss2sd" ||
        mnemonic == "pxor" || mnemonic == "nop" ||
        (startsWith(mnemonic, "set") && mnemonic.size() > 3) ||
        (startsWith(mnemonic, "cmov") && mnemonic.size() > 4);
}

bool isConditionalBranch(const std::string& mnemonic) {
    return (mnemonic.size() > 1 && mnemonic[0] == 'j' && mnemonic != "jmp") ||
        startsWith(mnemonic, "loop");
}

FlagMask conditionFlagReads(const std::string& condition) {
    if (condition == "e" || condition == "z" ||
        condition == "ne" || condition == "nz") {
        return ZeroFlag;
    }
    if (condition == "a" || condition == "nbe" ||
        condition == "be" || condition == "na") {
        return CarryFlag | ZeroFlag;
    }
    if (condition == "ae" || condition == "nb" ||
        condition == "nc" || condition == "b" ||
        condition == "c" || condition == "nae") {
        return CarryFlag;
    }
    if (condition == "g" || condition == "nle" ||
        condition == "le" || condition == "ng") {
        return ZeroFlag | SignFlag | OverflowFlag;
    }
    if (condition == "ge" || condition == "nl" ||
        condition == "l" || condition == "nge") {
        return SignFlag | OverflowFlag;
    }
    if (condition == "o" || condition == "no") {
        return OverflowFlag;
    }
    if (condition == "p" || condition == "pe" ||
        condition == "np" || condition == "po") {
        return ParityFlag;
    }
    if (condition == "s" || condition == "ns") {
        return SignFlag;
    }
    return AllStatusFlags;
}

FlagMask flagsReadBy(const std::string& mnemonic) {
    if (mnemonic == "adc" || mnemonic == "sbb") {
        return CarryFlag;
    }
    if (mnemonic == "lahf" || mnemonic == "pushf" || mnemonic == "pushfq") {
        return AllStatusFlags;
    }
    if (mnemonic == "jmp" || mnemonic == "jcxz" ||
        mnemonic == "jecxz" || mnemonic == "jrcxz") {
        return 0;
    }
    if (mnemonic.size() > 1 && mnemonic[0] == 'j') {
        return conditionFlagReads(mnemonic.substr(1));
    }
    if (startsWith(mnemonic, "set") && mnemonic.size() > 3) {
        return conditionFlagReads(mnemonic.substr(3));
    }
    if (startsWith(mnemonic, "cmov") && mnemonic.size() > 4) {
        return conditionFlagReads(mnemonic.substr(4));
    }

    if (mnemonic == "add" || mnemonic == "sub" || mnemonic == "cmp" ||
        mnemonic == "and" || mnemonic == "or" || mnemonic == "xor" ||
        mnemonic == "test" || mnemonic == "imul" || mnemonic == "mul" ||
        mnemonic == "neg" || mnemonic == "inc" || mnemonic == "dec" ||
        mnemonic == "comiss" || mnemonic == "ucomiss" ||
        mnemonic == "clc" || mnemonic == "stc" || mnemonic == "cmc" ||
        mnemonic == "popf" || mnemonic == "popfq" ||
        isKnownNoFlagInstruction(mnemonic)) {
        return 0;
    }

    return AllStatusFlags;
}

FlagMask flagsWrittenBy(const std::string& mnemonic) {
    if (mnemonic == "inc" || mnemonic == "dec") {
        return AllStatusFlags & ~CarryFlag;
    }
    if (mnemonic == "clc" || mnemonic == "stc" || mnemonic == "cmc") {
        return CarryFlag;
    }
    if (mnemonic == "add" || mnemonic == "sub" || mnemonic == "cmp" ||
        mnemonic == "adc" || mnemonic == "sbb" ||
        mnemonic == "and" || mnemonic == "or" || mnemonic == "xor" ||
        mnemonic == "test" || mnemonic == "imul" || mnemonic == "mul" ||
        mnemonic == "neg" || mnemonic == "comiss" || mnemonic == "ucomiss" ||
        mnemonic == "popf" || mnemonic == "popfq") {
        return AllStatusFlags;
    }
    return 0;
}

bool flagsAreDeadAfter(const std::vector<AsmItem>& items, std::size_t index, FlagMask flags) {
    for (std::size_t i = index + 1; i < items.size(); ++i) {
        const AsmItem& item = items[i];
        if (item.kind == AsmItem::Kind::Label) {
            return false;
        }
        if (item.kind == AsmItem::Kind::Blank || item.kind == AsmItem::Kind::Comment) {
            continue;
        }
        if (item.kind != AsmItem::Kind::Instr) {
            return false;
        }

        const std::string mnemonic = lowercase(item.mnemonic);
        if (mnemonic == "ret") {
            return true;
        }
        if (mnemonic == "call" || mnemonic == "jmp" ||
            isConditionalBranch(mnemonic)) {
            return false;
        }
        if ((flagsReadBy(mnemonic) & flags) != 0) {
            return false;
        }

        flags &= ~flagsWrittenBy(mnemonic);
        if (flags == 0) {
            return true;
        }
        if (flagsWrittenBy(mnemonic) == 0 && !isKnownNoFlagInstruction(mnemonic)) {
            return false;
        }
    }

    return true;
}

RuleOutcome removeRedundantSelfMoves(std::vector<AsmItem>& items) {
    RuleOutcome outcome;
    const auto isRedundantSelfMove = [](const AsmItem& item) {
        if (item.kind != AsmItem::Kind::Instr ||
            lowercase(item.mnemonic) != "mov" ||
            item.ops.size() != 2) {
            return false;
        }

        const Operand& destination = item.ops[0];
        const Operand& source = item.ops[1];
        return isFullWidthGeneralRegister(destination) &&
            isFullWidthGeneralRegister(source) &&
            lowercase(destination.text) == lowercase(source.text);
    };

    const std::size_t oldSize = items.size();
    items.erase(std::remove_if(items.begin(), items.end(), isRedundantSelfMove), items.end());
    outcome.applications = oldSize - items.size();
    return outcome;
}

std::vector<std::size_t> nextMeaningfulItems(const std::vector<AsmItem>& items);

bool foldIntegerOperation(unsigned int width, long long left, long long right,
    const std::string& operation, long long& result) {
    if (width == 0 || width > 64) {
        return false;
    }

    const std::uint64_t mask = width == 64
        ? std::numeric_limits<std::uint64_t>::max()
        : (std::uint64_t(1) << width) - 1;
    const std::uint64_t lhs = static_cast<std::uint64_t>(left) & mask;
    const std::uint64_t rhs = static_cast<std::uint64_t>(right) & mask;
    std::uint64_t value = 0;

    if (operation == "add") {
        value = lhs + rhs;
    }
    else if (operation == "sub") {
        value = lhs - rhs;
    }
    else if (operation == "imul") {
        value = lhs * rhs;
    }
    else {
        return false;
    }

    value &= mask;
    if (width == 64 && value > static_cast<std::uint64_t>(
            std::numeric_limits<long long>::max())) {
        const std::uint64_t offset = value - (std::uint64_t(1) << 63);
        result = std::numeric_limits<long long>::min() +
            static_cast<long long>(offset);
    }
    else {
        result = static_cast<long long>(value);
    }
    return true;
}

RuleOutcome foldAdjacentConstantArithmetic(std::vector<AsmItem>& items) {
    RuleOutcome outcome;

    for (std::size_t i = 0; i < items.size(); ++i) {
        if (items[i].kind != AsmItem::Kind::Instr ||
            lowercase(items[i].mnemonic) != "mov" ||
            items[i].ops.size() != 2 ||
            items[i].ops[0].kind != OperandKind::Register ||
            items[i].ops[1].kind != OperandKind::Immediate ||
            items[i].ops[0].width != 0) {
            continue;
        }

        RegisterInfo destinationInfo;
        if (!getRegisterInfo(items[i].ops[0].text, destinationInfo)) {
            continue;
        }

        bool folded = true;
        while (folded) {
            folded = false;
            const std::vector<std::size_t> nextMeaningful = nextMeaningfulItems(items);
            const std::size_t operationIndex = nextMeaningful[i];
            if (operationIndex >= items.size()) {
                break;
            }

            const AsmItem& operation = items[operationIndex];
            if (operation.kind != AsmItem::Kind::Instr ||
                operation.ops.size() != 2 ||
                operation.ops[0].kind != OperandKind::Register ||
                operation.ops[1].kind != OperandKind::Immediate ||
                operation.ops[0].width != 0 ||
                lowercase(operation.ops[0].text) != lowercase(items[i].ops[0].text)) {
                break;
            }

            const std::string mnemonic = lowercase(operation.mnemonic);
            if ((mnemonic != "add" && mnemonic != "sub" && mnemonic != "imul") ||
                !flagsAreDeadAfter(items, operationIndex, AllStatusFlags)) {
                break;
            }

            long long foldedValue = 0;
            if (!foldIntegerOperation(destinationInfo.width,
                    items[i].ops[1].immVal,
                    operation.ops[1].immVal,
                    mnemonic,
                    foldedValue)) {
                break;
            }

            items[i].ops[1] = Operand::imm(foldedValue);
            items.erase(items.begin() + operationIndex);
            ++outcome.applications;
            ++outcome.instructionsRewritten;
            folded = true;
        }
    }

    return outcome;
}

RuleOutcome simplifyIdentityArithmetic(std::vector<AsmItem>& items) {
    RuleOutcome outcome;
    std::vector<AsmItem> optimized;
    optimized.reserve(items.size());

    for (std::size_t i = 0; i < items.size(); ++i) {
        const AsmItem& item = items[i];
        if (item.kind != AsmItem::Kind::Instr) {
            optimized.push_back(item);
            continue;
        }

        const std::string mnemonic = lowercase(item.mnemonic);
        RegisterInfo destinationInfo;
        bool recognized = false;
        bool removeInstruction = false;
        bool rewriteAsMove = false;
        Operand moveSource;

        if ((mnemonic == "add" || mnemonic == "sub") &&
            item.ops.size() == 2 &&
            item.ops[1].kind == OperandKind::Immediate &&
            item.ops[1].immVal == 0 &&
            item.ops[0].kind == OperandKind::Register &&
            item.ops[0].width == 0 &&
            getRegisterInfo(item.ops[0].text, destinationInfo) &&
            flagsAreDeadAfter(items, i, AllStatusFlags)) {
            recognized = true;
            removeInstruction = destinationInfo.width == 64;
            rewriteAsMove = !removeInstruction;
            moveSource = item.ops[0];
        }
        else if (mnemonic == "imul" &&
            flagsAreDeadAfter(items, i, AllStatusFlags)) {
            if (item.ops.size() == 2 &&
                item.ops[1].kind == OperandKind::Immediate &&
                item.ops[1].immVal == 1 &&
                item.ops[0].kind == OperandKind::Register &&
                item.ops[0].width == 0 &&
                getRegisterInfo(item.ops[0].text, destinationInfo)) {
                recognized = true;
                removeInstruction = destinationInfo.width == 64;
                rewriteAsMove = !removeInstruction;
                moveSource = item.ops[0];
            }
            else if (item.ops.size() == 3 &&
                item.ops[2].kind == OperandKind::Immediate &&
                item.ops[2].immVal == 1 &&
                item.ops[0].kind == OperandKind::Register &&
                item.ops[1].kind == OperandKind::Register &&
                item.ops[0].width == 0 &&
                item.ops[1].width == 0) {
                RegisterInfo sourceInfo;
                if (getRegisterInfo(item.ops[0].text, destinationInfo) &&
                    getRegisterInfo(item.ops[1].text, sourceInfo) &&
                    destinationInfo.width == sourceInfo.width) {
                    recognized = true;
                    removeInstruction = destinationInfo.width == 64 &&
                        lowercase(item.ops[0].text) == lowercase(item.ops[1].text);
                    rewriteAsMove = !removeInstruction;
                    moveSource = item.ops[1];
                }
            }
        }

        if (!recognized) {
            optimized.push_back(item);
            continue;
        }

        ++outcome.applications;
        if (removeInstruction) {
            continue;
        }
        if (rewriteAsMove) {
            optimized.push_back(AsmItem::instr("mov", { item.ops[0], moveSource }));
            ++outcome.instructionsRewritten;
        }
    }

    items.swap(optimized);
    return outcome;
}

void invalidateCopiesForRegister(std::map<std::string, std::string>& copies,
    const std::string& base) {
    for (auto it = copies.begin(); it != copies.end();) {
        RegisterInfo keyInfo, valueInfo;
        const bool keyMatches = getRegisterInfo(it->first, keyInfo) && keyInfo.base == base;
        const bool valueMatches = getRegisterInfo(it->second, valueInfo) && valueInfo.base == base;
        if (keyMatches || valueMatches) {
            it = copies.erase(it);
        }
        else {
            ++it;
        }
    }
}

std::string resolveRegisterCopy(const std::map<std::string, std::string>& copies,
    const std::string& source) {
    std::string result = source;
    for (std::size_t i = 0; i <= copies.size(); ++i) {
        const auto copy = copies.find(result);
        if (copy == copies.end() || copy->second == result) {
            break;
        }
        result = copy->second;
    }
    return result;
}

RuleOutcome propagateLocalRegisterCopies(std::vector<AsmItem>& items) {
    RuleOutcome outcome;
    std::map<std::string, std::string> copies;

    for (AsmItem& item : items) {
        if (item.kind == AsmItem::Kind::Label) {
            copies.clear();
            continue;
        }
        if (item.kind != AsmItem::Kind::Instr) {
            continue;
        }

        if (lowercase(item.mnemonic) != "mov" ||
            item.ops.size() != 2 ||
            item.ops[0].kind != OperandKind::Register ||
            item.ops[1].kind != OperandKind::Register ||
            item.ops[0].width != 0 ||
            item.ops[1].width != 0) {
            copies.clear();
            continue;
        }

        RegisterInfo destinationInfo, sourceInfo;
        if (!getRegisterInfo(item.ops[0].text, destinationInfo) ||
            !getRegisterInfo(item.ops[1].text, sourceInfo) ||
            destinationInfo.width != sourceInfo.width) {
            copies.clear();
            continue;
        }

        const std::string destination = lowercase(item.ops[0].text);
        const std::string source = lowercase(item.ops[1].text);
        const std::string resolvedSource = resolveRegisterCopy(copies, source);
        RegisterInfo resolvedInfo;
        if (resolvedSource != source &&
            getRegisterInfo(resolvedSource, resolvedInfo) &&
            resolvedInfo.width == sourceInfo.width) {
            item.ops[1] = Operand::reg(resolvedSource);
            ++outcome.applications;
            ++outcome.instructionsRewritten;
        }

        invalidateCopiesForRegister(copies, destinationInfo.base);
        if (destination != resolvedSource) {
            copies[destination] = resolvedSource;
        }
    }

    return outcome;
}

std::vector<std::size_t> nextMeaningfulItems(const std::vector<AsmItem>& items) {
    std::vector<std::size_t> nextMeaningful(items.size(), items.size());
    std::size_t next = items.size();

    for (std::size_t i = items.size(); i > 0; --i) {
        const std::size_t index = i - 1;
        nextMeaningful[index] = next;
        if (items[index].kind != AsmItem::Kind::Blank &&
            items[index].kind != AsmItem::Kind::Comment) {
            next = index;
        }
    }

    return nextMeaningful;
}

bool directJumpTarget(const AsmItem& item, std::string& target) {
    if (item.kind != AsmItem::Kind::Instr ||
        lowercase(item.mnemonic) != "jmp" ||
        item.ops.size() != 1 ||
        item.ops[0].kind != OperandKind::Label) {
        return false;
    }

    target = item.ops[0].text;
    return true;
}

std::set<std::string> referencedLabels(const std::vector<AsmItem>& items);

RuleOutcome removeDuplicateJumps(std::vector<AsmItem>& items) {
    RuleOutcome outcome;
    const std::vector<std::size_t> nextMeaningful = nextMeaningfulItems(items);
    std::vector<bool> remove(items.size(), false);

    for (std::size_t i = 0; i < items.size(); ++i) {
        std::string target;
        if (!directJumpTarget(items[i], target)) {
            continue;
        }

        const std::size_t next = nextMeaningful[i];
        std::string nextTarget;
        if (next < items.size() &&
            directJumpTarget(items[next], nextTarget) &&
            target == nextTarget) {
            remove[next] = true;
        }
    }

    std::vector<AsmItem> optimized;
    optimized.reserve(items.size());
    for (std::size_t i = 0; i < items.size(); ++i) {
        if (remove[i]) {
            ++outcome.applications;
        }
        else {
            optimized.push_back(items[i]);
        }
    }

    items.swap(optimized);
    return outcome;
}

RuleOutcome removeUnreachableInstructions(std::vector<AsmItem>& items) {
    RuleOutcome outcome;
    for (;;) {
        const std::set<std::string> references = referencedLabels(items);
        std::vector<AsmItem> optimized;
        optimized.reserve(items.size());
        bool unreachable = false;
        bool changed = false;

        for (const AsmItem& item : items) {
            if (item.kind == AsmItem::Kind::Label) {
                if (unreachable &&
                    (item.isFunc || references.find(item.text) != references.end())) {
                    unreachable = false;
                }
                else if (unreachable) {
                    ++outcome.applications;
                    changed = true;
                    continue;
                }

                optimized.push_back(item);
                continue;
            }

            if (unreachable) {
                if (item.kind == AsmItem::Kind::Instr) {
                    ++outcome.applications;
                    changed = true;
                }
                else {
                    optimized.push_back(item);
                }
                continue;
            }

            optimized.push_back(item);
            if (item.kind == AsmItem::Kind::Instr) {
                const std::string mnemonic = lowercase(item.mnemonic);
                std::string target;
                if (mnemonic == "ret" || directJumpTarget(item, target)) {
                    unreachable = true;
                }
            }
        }

        items.swap(optimized);
        if (!changed) {
            break;
        }
    }

    return outcome;
}

RuleOutcome removeJumpsToNextLabel(std::vector<AsmItem>& items) {
    RuleOutcome outcome;
    const std::vector<std::size_t> nextMeaningful = nextMeaningfulItems(items);
    std::vector<AsmItem> optimized;
    optimized.reserve(items.size());

    for (std::size_t i = 0; i < items.size(); ++i) {
        const AsmItem& item = items[i];
        std::string targetName;
        const std::size_t next = nextMeaningful[i];
        if (directJumpTarget(item, targetName) &&
            next < items.size() &&
            items[next].kind == AsmItem::Kind::Label &&
            !items[next].isFunc &&
            items[next].text == targetName) {
            ++outcome.applications;
        }
        else {
            optimized.push_back(item);
        }
    }

    items.swap(optimized);
    return outcome;
}

std::set<std::string> referencedLabels(const std::vector<AsmItem>& items) {
    std::set<std::string> references;
    bool hasIndirectJump = false;

    for (const AsmItem& item : items) {
        if (item.kind != AsmItem::Kind::Instr) {
            continue;
        }

        if (lowercase(item.mnemonic) == "jmp" &&
            (item.ops.size() != 1 || item.ops[0].kind != OperandKind::Label)) {
            hasIndirectJump = true;
        }

        for (const Operand& operand : item.ops) {
            if (operand.kind == OperandKind::Label) {
                references.insert(operand.text);
            }
            if (!operand.symbol.empty()) {
                references.insert(operand.symbol);
            }
        }
    }

    if (hasIndirectJump) {
        for (const AsmItem& item : items) {
            if (item.kind == AsmItem::Kind::Label) {
                references.insert(item.text);
            }
        }
    }

    return references;
}

RuleOutcome removeUnreferencedLabels(std::vector<AsmItem>& items) {
    RuleOutcome outcome;
    const std::set<std::string> references = referencedLabels(items);
    std::vector<AsmItem> optimized;
    optimized.reserve(items.size());

    for (const AsmItem& item : items) {
        if (item.kind == AsmItem::Kind::Label &&
            !item.isFunc &&
            references.find(item.text) == references.end()) {
            ++outcome.applications;
        }
        else {
            optimized.push_back(item);
        }
    }

    items.swap(optimized);
    return outcome;
}

} // namespace

double OptimizationReport::reductionPercent() const {
    if (instructionsBefore == 0) {
        return 0.0;
    }

    const double before = static_cast<double>(instructionsBefore);
    const double after = static_cast<double>(instructionsAfter);
    return (before - after) / before * 100.0;
}

OptimizationReport optimizeCTP1(std::vector<AsmItem>& items) {
    static const OptimizationRule localRules[] = {
        { "CONSTANT_ARITHMETIC_FOLDING", foldAdjacentConstantArithmetic },
        { "IDENTITY_ARITHMETIC", simplifyIdentityArithmetic },
        { "LOCAL_REGISTER_COPY_PROPAGATION", propagateLocalRegisterCopies },
        { "REDUNDANT_SELF_MOVE", removeRedundantSelfMoves }
    };
    static const OptimizationRule controlFlowRules[] = {
        { "DUPLICATE_JUMP", removeDuplicateJumps },
        { "UNREACHABLE_INSTRUCTIONS", removeUnreachableInstructions },
        { "JUMP_TO_NEXT_LABEL", removeJumpsToNextLabel },
        { "UNREFERENCED_LABEL", removeUnreferencedLabels }
    };

    OptimizationReport report;
    for (const AsmItem& item : items) {
        if (item.kind == AsmItem::Kind::Instr) {
            ++report.instructionsBefore;
        }
    }

    for (const OptimizationRule& rule : localRules) {
        report.ruleApplications[rule.name] = 0;
    }
    for (const OptimizationRule& rule : controlFlowRules) {
        report.ruleApplications[rule.name] = 0;
    }

    for (const OptimizationRule& rule : localRules) {
        const RuleOutcome outcome = rule.apply(items);
        report.ruleApplications[rule.name] += outcome.applications;
        report.instructionsRewritten += outcome.instructionsRewritten;
    }

    const std::size_t maximumControlIterations = items.size() + 1;
    for (std::size_t iteration = 0; iteration < maximumControlIterations; ++iteration) {
        const std::size_t itemCountBefore = items.size();
        for (const OptimizationRule& rule : controlFlowRules) {
            const RuleOutcome outcome = rule.apply(items);
            report.ruleApplications[rule.name] += outcome.applications;
            report.instructionsRewritten += outcome.instructionsRewritten;
        }
        if (items.size() == itemCountBefore) {
            break;
        }
    }

    for (const AsmItem& item : items) {
        if (item.kind == AsmItem::Kind::Instr) {
            ++report.instructionsAfter;
        }
    }

    report.instructionsRemoved = report.instructionsBefore - report.instructionsAfter;
    return report;
}

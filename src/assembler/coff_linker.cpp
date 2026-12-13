#include "coff_linker.hpp"
#include "coff_writer.hpp"
#include "pe_writer.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <sstream>

namespace citu::linker {
namespace {

constexpr std::uint16_t IMAGE_FILE_MACHINE_AMD64 = 0x8664;
constexpr std::uint16_t IMAGE_REL_AMD64_REL32 = 0x0004;
constexpr std::uint8_t IMAGE_SYM_CLASS_EXTERNAL = 2;
constexpr std::uint8_t IMAGE_SYM_CLASS_STATIC = 3;
constexpr std::uint32_t IMAGE_SCN_CNT_CODE = 0x00000020;
constexpr std::uint32_t IMAGE_SCN_CNT_INITIALIZED_DATA = 0x00000040;
constexpr std::uint32_t IMAGE_SCN_CNT_UNINITIALIZED_DATA = 0x00000080;
constexpr std::uint32_t IMAGE_SCN_MEM_EXECUTE = 0x20000000;
constexpr std::uint32_t IMAGE_SCN_MEM_READ = 0x40000000;
constexpr std::uint32_t IMAGE_SCN_MEM_WRITE = 0x80000000;
constexpr std::uint32_t IMAGE_SCN_ALIGN_MASK = 0x00f00000;

struct InputSection {
    std::string name;
    std::uint32_t virtualSize = 0;
    std::uint32_t characteristics = 0;
    std::vector<std::uint8_t> bytes;
    std::uint32_t bssSize = 0;
    std::uint32_t outputOffset = 0;
};

struct InputSymbol {
    std::string name;
    std::uint32_t value = 0;
    std::int16_t sectionNumber = 0;
    std::uint8_t storageClass = 0;
    std::uint8_t auxiliaryCount = 0;
    bool sectionSymbol = false;
};

struct InputRelocation {
    std::uint32_t offset = 0;
    std::uint32_t symbolTableIndex = 0;
    std::uint16_t type = 0;
    std::size_t sectionIndex = 0;
    std::size_t objectIndex = 0;
    std::string symbolName;
};

struct CoffInput {
    std::string path;
    std::vector<std::uint8_t> file;
    std::vector<InputSection> sections;
    std::map<std::uint32_t, InputSymbol> symbolsByIndex;
    std::vector<InputRelocation> relocations;
};

struct OutputSection {
    std::string name;
    std::vector<std::uint8_t> bytes;
    std::uint32_t bssSize = 0;
    std::uint32_t characteristics = 0;
    std::uint32_t rawPointer = 0;
    std::uint32_t relocationPointer = 0;
    std::vector<InputRelocation> relocations;

    bool isBss() const {
        return name == ".bss";
    }

    std::uint32_t size() const {
        return isBss() ? bssSize : static_cast<std::uint32_t>(bytes.size());
    }
};

struct Definition {
    std::size_t section = 0;
    std::uint32_t value = 0;
    std::size_t objectIndex = 0;
};

struct OutputSymbol {
    std::string name;
    std::uint32_t value = 0;
    std::int16_t sectionNumber = 0;
    std::uint8_t storageClass = IMAGE_SYM_CLASS_STATIC;
};

bool fail(citu::assembler::ParseError& error, const std::string& message) {
    error.line = 0;
    error.column = 0;
    error.message = message;
    return false;
}

bool hasRange(const std::vector<std::uint8_t>& bytes, std::uint64_t offset,
    std::uint64_t length) {
    return offset <= bytes.size() && length <= bytes.size() - offset;
}

bool read16(const std::vector<std::uint8_t>& bytes, std::uint64_t offset,
    std::uint16_t& value) {
    if (!hasRange(bytes, offset, 2)) return false;
    value = static_cast<std::uint16_t>(bytes[offset]) |
        static_cast<std::uint16_t>(bytes[offset + 1] << 8);
    return true;
}

bool read32(const std::vector<std::uint8_t>& bytes, std::uint64_t offset,
    std::uint32_t& value) {
    if (!hasRange(bytes, offset, 4)) return false;
    value = static_cast<std::uint32_t>(bytes[offset]) |
        (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
        (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
        (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
    return true;
}

void append16(std::vector<std::uint8_t>& bytes, std::uint16_t value) {
    bytes.push_back(static_cast<std::uint8_t>(value & 0xff));
    bytes.push_back(static_cast<std::uint8_t>((value >> 8) & 0xff));
}

void append32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xff));
    }
}

void write16(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint16_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value & 0xff);
    bytes[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xff);
}

void write32(std::vector<std::uint8_t>& bytes, std::size_t offset, std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        bytes[offset + shift / 8] = static_cast<std::uint8_t>((value >> shift) & 0xff);
    }
}

std::string fixedString(const std::vector<std::uint8_t>& bytes,
    std::size_t offset, std::size_t length) {
    std::size_t end = offset;
    while (end < offset + length && bytes[end] != 0) ++end;
    return std::string(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
        bytes.begin() + static_cast<std::ptrdiff_t>(end));
}

bool readCString(const std::vector<std::uint8_t>& bytes, std::uint32_t offset,
    std::string& value) {
    if (offset >= bytes.size()) return false;
    std::size_t end = offset;
    while (end < bytes.size() && bytes[end] != 0) ++end;
    if (end == bytes.size()) return false;
    value.assign(bytes.begin() + offset, bytes.begin() + static_cast<std::ptrdiff_t>(end));
    return true;
}

bool readSymbolName(const std::vector<std::uint8_t>& file,
    const std::vector<std::uint8_t>& stringTable, std::size_t offset,
    std::string& name) {
    if (!hasRange(file, offset, 8)) return false;
    std::uint32_t zeroes = 0;
    read32(file, offset, zeroes);
    if (zeroes == 0) {
        std::uint32_t stringOffset = 0;
        if (!read32(file, offset + 4, stringOffset) || stringOffset < 4 ||
            !readCString(stringTable, stringOffset, name)) {
            return false;
        }
        return true;
    }
    name = fixedString(file, offset, 8);
    return !name.empty();
}

std::uint32_t alignmentFromCharacteristics(std::uint32_t characteristics) {
    const std::uint32_t encoding = (characteristics & IMAGE_SCN_ALIGN_MASK) >> 20;
    if (encoding == 0) return 1;
    return 1u << (encoding - 1);
}

std::uint32_t encodeAlignment(std::uint32_t alignment) {
    std::uint32_t encoding = 1;
    while ((1u << (encoding - 1)) < alignment && encoding < 15) ++encoding;
    return encoding << 20;
}

bool alignUp(std::uint32_t value, std::uint32_t alignment, std::uint32_t& result) {
    if (alignment == 0 || (alignment & (alignment - 1)) != 0) return false;
    const std::uint64_t aligned =
        (static_cast<std::uint64_t>(value) + alignment - 1) & ~(static_cast<std::uint64_t>(alignment) - 1);
    if (aligned > std::numeric_limits<std::uint32_t>::max()) return false;
    result = static_cast<std::uint32_t>(aligned);
    return true;
}

std::size_t outputSectionIndex(const std::string& name) {
    if (name == ".data") return 0;
    if (name == ".bss") return 1;
    if (name == ".rdata") return 2;
    if (name == ".text") return 3;
    return std::numeric_limits<std::size_t>::max();
}

bool parseInputBytes(const std::string& path,
    const std::vector<std::uint8_t>& file, CoffInput& input,
    citu::assembler::ParseError& error) {
    input.path = path;
    input.file = file;

    std::uint16_t machine = 0, sectionCount = 0, optionalHeaderSize = 0;
    std::uint32_t symbolTablePointer = 0, symbolCount = 0;
    if (!read16(input.file, 0, machine) ||
        !read16(input.file, 2, sectionCount) ||
        !read32(input.file, 8, symbolTablePointer) ||
        !read32(input.file, 12, symbolCount) ||
        !read16(input.file, 16, optionalHeaderSize)) {
        return fail(error, "truncated COFF file header in '" + path + "'");
    }
    if (machine != IMAGE_FILE_MACHINE_AMD64) {
        return fail(error, "COFF input '" + path + "' is not AMD64");
    }
    if (sectionCount == 0 || sectionCount > 96 || optionalHeaderSize != 0) {
        return fail(error, "unsupported COFF header in '" + path + "'");
    }
    const std::uint64_t sectionHeadersEnd = 20ull + 40ull * sectionCount;
    if (!hasRange(input.file, 20, 40ull * sectionCount)) {
        return fail(error, "truncated COFF section table in '" + path + "'");
    }

    std::vector<std::uint32_t> relocationPointers(sectionCount);
    std::vector<std::uint16_t> relocationCounts(sectionCount);
    std::vector<std::uint32_t> rawPointers(sectionCount);
    std::vector<std::uint32_t> rawSizes(sectionCount);
    for (std::size_t i = 0; i < sectionCount; ++i) {
        const std::size_t header = 20 + i * 40;
        InputSection section;
        section.name = fixedString(input.file, header, 8);
        std::uint32_t rawSize = 0;
        std::uint32_t rawPointer = 0;
        std::uint32_t relocationPointer = 0;
        std::uint16_t relocationCount = 0;
        if (section.name.empty() ||
            !read32(input.file, header + 8, section.virtualSize) ||
            !read32(input.file, header + 16, rawSize) ||
            !read32(input.file, header + 20, rawPointer) ||
            !read32(input.file, header + 24, relocationPointer) ||
            !read16(input.file, header + 32, relocationCount) ||
            !read32(input.file, header + 36, section.characteristics)) {
            return fail(error, "invalid COFF section header in '" + path + "'");
        }
        if (outputSectionIndex(section.name) == std::numeric_limits<std::size_t>::max()) {
            return fail(error, "unsupported COFF section '" + section.name + "' in '" + path + "'");
        }
        if ((section.characteristics & IMAGE_SCN_CNT_UNINITIALIZED_DATA) != 0) {
            section.bssSize = section.virtualSize != 0 ? section.virtualSize : rawSize;
        }
        else if (rawSize != 0) {
            if (!hasRange(input.file, rawPointer, rawSize)) {
                return fail(error, "section data is out of bounds in '" + path + "'");
            }
            section.bytes.assign(input.file.begin() + rawPointer,
                input.file.begin() + static_cast<std::ptrdiff_t>(rawPointer + rawSize));
        }
        if (relocationCount != 0 &&
            !hasRange(input.file, relocationPointer, 10ull * relocationCount)) {
            return fail(error, "section relocation table is out of bounds in '" + path + "'");
        }
        input.sections.push_back(std::move(section));
        relocationPointers[i] = relocationPointer;
        relocationCounts[i] = relocationCount;
        rawPointers[i] = rawPointer;
        rawSizes[i] = rawSize;
    }

    if (symbolCount == 0) {
        if (symbolTablePointer != 0) {
            return fail(error, "invalid empty symbol table in '" + path + "'");
        }
    }
    else {
        const std::uint64_t stringTableOffset =
            static_cast<std::uint64_t>(symbolTablePointer) + 18ull * symbolCount;
        std::uint32_t stringTableSize = 0;
        if (!hasRange(input.file, symbolTablePointer, 18ull * symbolCount + 4) ||
            !read32(input.file, stringTableOffset, stringTableSize) ||
            stringTableSize < 4 || !hasRange(input.file, stringTableOffset, stringTableSize)) {
            return fail(error, "truncated COFF symbol/string table in '" + path + "'");
        }
        std::vector<std::uint8_t> stringTable(
            input.file.begin() + static_cast<std::ptrdiff_t>(stringTableOffset),
            input.file.begin() + static_cast<std::ptrdiff_t>(stringTableOffset + stringTableSize));

        for (std::uint32_t index = 0; index < symbolCount;) {
            const std::size_t offset = symbolTablePointer + static_cast<std::size_t>(index) * 18;
            InputSymbol symbol;
            if (!readSymbolName(input.file, stringTable, offset, symbol.name) ||
                !read32(input.file, offset + 8, symbol.value)) {
                return fail(error, "invalid COFF symbol entry in '" + path + "'");
            }
            std::uint16_t sectionNumber = 0;
            if (!read16(input.file, offset + 12, sectionNumber)) {
                return fail(error, "truncated COFF symbol entry in '" + path + "'");
            }
            symbol.sectionNumber = static_cast<std::int16_t>(sectionNumber);
            symbol.storageClass = input.file[offset + 16];
            symbol.auxiliaryCount = input.file[offset + 17];
            if (index + symbol.auxiliaryCount >= symbolCount) {
                return fail(error, "invalid auxiliary symbol count in '" + path + "'");
            }
            if (symbol.sectionNumber > 0) {
                if (static_cast<std::size_t>(symbol.sectionNumber) > input.sections.size()) {
                    return fail(error, "symbol refers to an invalid section in '" + path + "'");
                }
                const InputSection& definedSection =
                    input.sections[static_cast<std::size_t>(symbol.sectionNumber - 1)];
                symbol.sectionSymbol = symbol.storageClass == IMAGE_SYM_CLASS_STATIC &&
                    symbol.value == 0 && symbol.name == definedSection.name;
            }
            input.symbolsByIndex.emplace(index, symbol);
            index += 1 + symbol.auxiliaryCount;
        }
    }

    for (std::size_t sectionIndex = 0; sectionIndex < input.sections.size(); ++sectionIndex) {
        for (std::uint16_t i = 0; i < relocationCounts[sectionIndex]; ++i) {
            const std::size_t offset = relocationPointers[sectionIndex] + i * 10;
            InputRelocation relocation;
            relocation.sectionIndex = sectionIndex;
            if (!read32(input.file, offset, relocation.offset) ||
                !read32(input.file, offset + 4, relocation.symbolTableIndex) ||
                !read16(input.file, offset + 8, relocation.type)) {
                return fail(error, "truncated COFF relocation in '" + path + "'");
            }
            const auto symbol = input.symbolsByIndex.find(relocation.symbolTableIndex);
            if (symbol == input.symbolsByIndex.end()) {
                return fail(error, "relocation references an invalid symbol-table entry in '" + path + "'");
            }
            relocation.symbolName = symbol->second.name;
            if (relocation.type != IMAGE_REL_AMD64_REL32) {
                return fail(error, "unsupported AMD64 relocation type " +
                    std::to_string(relocation.type) + " in '" + path + "'");
            }
            if (relocation.offset > rawSizes[sectionIndex] ||
                4 > rawSizes[sectionIndex] - relocation.offset) {
                return fail(error, "relocation site is outside its section in '" + path + "'");
            }
            if (input.sections[sectionIndex].name == ".bss") {
                return fail(error, "relocations in .bss are unsupported in '" + path + "'");
            }
            input.relocations.push_back(std::move(relocation));
        }
    }
    (void)sectionHeadersEnd;
    (void)rawPointers;
    return true;
}

bool parseInput(const std::string& path, CoffInput& input,
    citu::assembler::ParseError& error) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream.is_open()) {
        return fail(error, "could not open COFF input '" + path + "'");
    }
    std::vector<std::uint8_t> file;
    file.assign(std::istreambuf_iterator<char>(stream),
        std::istreambuf_iterator<char>());
    if (!stream.eof() && stream.fail()) {
        return fail(error, "failed while reading COFF input '" + path + "'");
    }
    return parseInputBytes(path, file, input, error);
}

bool writeLinkedObject(std::vector<CoffInput>& inputs,
    citu::assembler::ParseError& error, std::vector<std::uint8_t>& output) {
    std::vector<OutputSection> sections(4);
    sections[0].name = ".data";
    sections[1].name = ".bss";
    sections[2].name = ".rdata";
    sections[3].name = ".text";
    std::uint32_t outputAlignment[] = { 4, 4, 8, 16 };
    std::map<std::string, Definition> globalDefinitions;
    std::vector<std::map<std::string, std::string>> namesByObject(inputs.size());

    for (std::size_t objectIndex = 0; objectIndex < inputs.size(); ++objectIndex) {
        CoffInput& input = inputs[objectIndex];
        for (const InputSection& section : input.sections) {
            const std::size_t outIndex = outputSectionIndex(section.name);
            const std::uint32_t alignment = alignmentFromCharacteristics(section.characteristics);
            outputAlignment[outIndex] = std::max(outputAlignment[outIndex], alignment);
            sections[outIndex].characteristics |=
                section.characteristics & ~(IMAGE_SCN_ALIGN_MASK | 0x00000001);
        }

        for (const auto& indexedSymbol : input.symbolsByIndex) {
            const InputSymbol& symbol = indexedSymbol.second;
            if (symbol.sectionSymbol || symbol.name.empty()) continue;
            if (symbol.sectionNumber > 0) {
                const InputSection& inSection =
                    input.sections[static_cast<std::size_t>(symbol.sectionNumber - 1)];
                const std::size_t outSection = outputSectionIndex(inSection.name);
                Definition definition{ outSection, symbol.value, objectIndex };
                const bool external = symbol.storageClass == IMAGE_SYM_CLASS_EXTERNAL;
                if (external) {
                    if (!globalDefinitions.emplace(symbol.name, definition).second) {
                        return fail(error, "duplicate global definition of '" + symbol.name + "'");
                    }
                    namesByObject[objectIndex][symbol.name] = symbol.name;
                }
                else {
                    const std::string renamed = "$citu$" +
                        std::to_string(objectIndex) + "$" + symbol.name;
                    namesByObject[objectIndex][symbol.name] = renamed;
                }
            }
            else if (symbol.sectionNumber == 0 && symbol.storageClass == IMAGE_SYM_CLASS_EXTERNAL) {
                namesByObject[objectIndex][symbol.name] = symbol.name;
            }
        }
    }

    for (std::size_t objectIndex = 0; objectIndex < inputs.size(); ++objectIndex) {
        CoffInput& input = inputs[objectIndex];
        for (InputSection& inputSection : input.sections) {
            const std::size_t outIndex = outputSectionIndex(inputSection.name);
            OutputSection& outputSection = sections[outIndex];
            std::uint32_t base = 0;
            if (!alignUp(outputSection.size(),
                alignmentFromCharacteristics(inputSection.characteristics), base)) {
                return fail(error, "section size overflow while merging '" +
                    inputSection.name + "' from '" + input.path + "'");
            }
            inputSection.outputOffset = base;
            const std::uint32_t inSize = inputSection.name == ".bss"
                ? inputSection.bssSize : static_cast<std::uint32_t>(inputSection.bytes.size());
            if (base > std::numeric_limits<std::uint32_t>::max() - inSize) {
                return fail(error, "merged section '" + inputSection.name + "' exceeds COFF limits");
            }
            if (inputSection.name == ".bss") {
                outputSection.bssSize = base + inSize;
            }
            else {
                if (base > outputSection.bytes.size()) {
                    outputSection.bytes.resize(base, 0);
                }
                outputSection.bytes.insert(outputSection.bytes.end(),
                    inputSection.bytes.begin(), inputSection.bytes.end());
            }
        }

        for (const InputRelocation& original : input.relocations) {
            InputRelocation relocation = original;
            relocation.objectIndex = objectIndex;
            InputSection& sourceSection = input.sections[relocation.sectionIndex];
            const std::size_t outIndex = outputSectionIndex(sourceSection.name);
            if (relocation.offset > std::numeric_limits<std::uint32_t>::max() -
                sourceSection.outputOffset) {
                return fail(error, "relocation offset overflow in '" + input.path + "'");
            }
            relocation.offset += sourceSection.outputOffset;
            relocation.sectionIndex = outIndex;
            sections[outIndex].relocations.push_back(relocation);
        }
    }

    std::map<std::string, OutputSymbol> outputSymbols;
    for (std::size_t objectIndex = 0; objectIndex < inputs.size(); ++objectIndex) {
        const CoffInput& input = inputs[objectIndex];
        for (const auto& indexedSymbol : input.symbolsByIndex) {
            const InputSymbol& symbol = indexedSymbol.second;
            if (symbol.sectionSymbol || symbol.name.empty()) continue;
            if (symbol.sectionNumber > 0) {
                const InputSection& inSection =
                    input.sections[static_cast<std::size_t>(symbol.sectionNumber - 1)];
                const std::size_t outIndex = outputSectionIndex(inSection.name);
                if (symbol.value > (inSection.name == ".bss"
                    ? inSection.bssSize : inSection.bytes.size())) {
                    return fail(error, "symbol '" + symbol.name +
                        "' lies outside its input section in '" + input.path + "'");
                }
                const std::uint64_t outputValue =
                    static_cast<std::uint64_t>(inSection.outputOffset) + symbol.value;
                if (outputValue > std::numeric_limits<std::uint32_t>::max()) {
                    return fail(error, "symbol address overflow for '" + symbol.name + "'");
                }
                const std::string outputName = namesByObject[objectIndex][symbol.name];
                OutputSymbol result {
                    outputName,
                    static_cast<std::uint32_t>(outputValue),
                    static_cast<std::int16_t>(outIndex + 1),
                    symbol.storageClass == IMAGE_SYM_CLASS_EXTERNAL
                        ? IMAGE_SYM_CLASS_EXTERNAL : IMAGE_SYM_CLASS_STATIC
                };
                const auto existing = outputSymbols.find(outputName);
                if (existing == outputSymbols.end()) {
                    outputSymbols.emplace(outputName, result);
                }
                else if (existing->second.sectionNumber == 0 &&
                    result.sectionNumber > 0) {
                    existing->second = result;
                }
                else {
                    return fail(error, "duplicate output symbol '" + outputName + "'");
                }
            }
            else if (symbol.sectionNumber == 0 &&
                symbol.storageClass == IMAGE_SYM_CLASS_EXTERNAL) {
                OutputSymbol undefined { symbol.name, 0, 0, IMAGE_SYM_CLASS_EXTERNAL };
                outputSymbols.emplace(symbol.name, undefined);
            }
        }
    }

    for (std::size_t i = 0; i < sections.size(); ++i) {
        OutputSymbol sectionSymbol {
            sections[i].name, 0, static_cast<std::int16_t>(i + 1), IMAGE_SYM_CLASS_STATIC
        };
        if (!outputSymbols.emplace(sectionSymbol.name, sectionSymbol).second) {
            return fail(error, "input symbol conflicts with output section symbol '" +
                sectionSymbol.name + "'");
        }
        sections[i].characteristics =
            (sections[i].characteristics & ~IMAGE_SCN_ALIGN_MASK) |
            encodeAlignment(outputAlignment[i]);
    }

    for (OutputSection& section : sections) {
        std::vector<InputRelocation> unresolved;
        for (InputRelocation relocation : section.relocations) {
            const CoffInput& sourceInput = inputs[relocation.objectIndex];
            const auto sourceSymbolIt =
                sourceInput.symbolsByIndex.find(relocation.symbolTableIndex);
            if (sourceSymbolIt == sourceInput.symbolsByIndex.end()) {
                return fail(error, "relocation references a missing input symbol");
            }
            const InputSymbol& sourceSymbol = sourceSymbolIt->second;
            std::size_t targetSectionIndex = std::numeric_limits<std::size_t>::max();
            std::uint64_t targetOffset = 0;
            std::string outputTargetName;

            if (sourceSymbol.sectionSymbol) {
                const InputSection& targetInputSection =
                    sourceInput.sections[static_cast<std::size_t>(sourceSymbol.sectionNumber - 1)];
                targetSectionIndex = outputSectionIndex(targetInputSection.name);
                targetOffset = targetInputSection.outputOffset;
                outputTargetName = targetInputSection.name;
            }
            else if (sourceSymbol.sectionNumber > 0 &&
                sourceSymbol.storageClass != IMAGE_SYM_CLASS_EXTERNAL) {
                const InputSection& targetInputSection =
                    sourceInput.sections[static_cast<std::size_t>(sourceSymbol.sectionNumber - 1)];
                targetSectionIndex = outputSectionIndex(targetInputSection.name);
                targetOffset = static_cast<std::uint64_t>(targetInputSection.outputOffset) +
                    sourceSymbol.value;
                outputTargetName = namesByObject[relocation.objectIndex][sourceSymbol.name];
            }
            else {
                const auto global = globalDefinitions.find(sourceSymbol.name);
                if (global != globalDefinitions.end()) {
                    const Definition& definition = global->second;
                    const InputSection* targetInputSection = nullptr;
                    for (const InputSection& candidate :
                        inputs[definition.objectIndex].sections) {
                        if (outputSectionIndex(candidate.name) == definition.section) {
                            targetInputSection = &candidate;
                            break;
                        }
                    }
                    if (targetInputSection == nullptr) {
                        return fail(error, "global symbol '" + sourceSymbol.name +
                            "' refers to an invalid section");
                    }
                    targetSectionIndex = definition.section;
                    targetOffset = static_cast<std::uint64_t>(targetInputSection->outputOffset) +
                        definition.value;
                    outputTargetName = sourceSymbol.name;
                }
                else {
                    outputTargetName = sourceSymbol.name;
                }
            }

            if (targetSectionIndex == relocation.sectionIndex) {
                const std::uint32_t addendBits =
                    static_cast<std::uint32_t>(section.bytes[relocation.offset]) |
                    (static_cast<std::uint32_t>(section.bytes[relocation.offset + 1]) << 8) |
                    (static_cast<std::uint32_t>(section.bytes[relocation.offset + 2]) << 16) |
                    (static_cast<std::uint32_t>(section.bytes[relocation.offset + 3]) << 24);
                const std::int32_t addend = static_cast<std::int32_t>(addendBits);
                const std::int64_t value = static_cast<std::int64_t>(targetOffset) +
                    addend - static_cast<std::int64_t>(relocation.offset) - 4;
                if (value < std::numeric_limits<std::int32_t>::min() ||
                    value > std::numeric_limits<std::int32_t>::max()) {
                    return fail(error, "REL32 relocation to '" + relocation.symbolName +
                        "' is out of range");
                }
                write32(section.bytes, relocation.offset,
                    static_cast<std::uint32_t>(static_cast<std::int32_t>(value)));
            }
            else {
                auto outputTarget = outputSymbols.find(outputTargetName);
                if (outputTarget == outputSymbols.end()) {
                    OutputSymbol undefined {
                        outputTargetName, 0, 0, IMAGE_SYM_CLASS_EXTERNAL
                    };
                    outputTarget = outputSymbols.emplace(outputTargetName, undefined).first;
                }
                relocation.symbolName = outputTargetName;
                unresolved.push_back(relocation);
            }
        }
        section.relocations.swap(unresolved);
    }

    std::map<std::string, std::uint32_t> outputSymbolIndices;
    std::uint32_t nextSymbolIndex = 0;
    for (const auto& symbol : outputSymbols) {
        outputSymbolIndices.emplace(symbol.first, nextSymbolIndex++);
    }
    for (const OutputSection& section : sections) {
        if (section.relocations.size() > std::numeric_limits<std::uint16_t>::max()) {
            return fail(error, "output section '" + section.name + "' has too many relocations");
        }
    }

    constexpr std::size_t headerSize = 20;
    constexpr std::size_t sectionHeaderSize = 40;
    output.assign(headerSize + sectionHeaderSize * sections.size(), 0);
    for (OutputSection& section : sections) {
        if (!section.isBss() && !section.bytes.empty()) {
            while ((output.size() & 3) != 0) output.push_back(0);
            if (output.size() > std::numeric_limits<std::uint32_t>::max()) {
                return fail(error, "output object exceeds COFF file size limit");
            }
            section.rawPointer = static_cast<std::uint32_t>(output.size());
            output.insert(output.end(), section.bytes.begin(), section.bytes.end());
        }
        if (!section.relocations.empty()) {
            while ((output.size() & 3) != 0) output.push_back(0);
            if (output.size() > std::numeric_limits<std::uint32_t>::max()) {
                return fail(error, "output relocation table exceeds COFF file size limit");
            }
            section.relocationPointer = static_cast<std::uint32_t>(output.size());
            for (const InputRelocation& relocation : section.relocations) {
                const auto symbol = outputSymbolIndices.find(relocation.symbolName);
                if (symbol == outputSymbolIndices.end()) {
                    return fail(error, "internal error: output relocation symbol not found");
                }
                append32(output, relocation.offset);
                append32(output, symbol->second);
                append16(output, IMAGE_REL_AMD64_REL32);
            }
        }
    }

    while ((output.size() & 3) != 0) output.push_back(0);
    if (output.size() > std::numeric_limits<std::uint32_t>::max()) {
        return fail(error, "output symbol table offset exceeds COFF limit");
    }
    const std::uint32_t symbolTablePointer = static_cast<std::uint32_t>(output.size());
    std::vector<std::uint8_t> strings(4, 0);
    std::map<std::string, std::uint32_t> longNameOffsets;
    for (const auto& pair : outputSymbols) {
        if (pair.first.size() > 8) {
            longNameOffsets[pair.first] = static_cast<std::uint32_t>(strings.size());
            strings.insert(strings.end(), pair.first.begin(), pair.first.end());
            strings.push_back(0);
        }
    }
    const std::uint64_t stringTableSize = strings.size();
    if (stringTableSize > std::numeric_limits<std::uint32_t>::max()) {
        return fail(error, "COFF string table exceeds the supported size");
    }
    write32(strings, 0, static_cast<std::uint32_t>(stringTableSize));

    for (const auto& pair : outputSymbols) {
        const OutputSymbol& symbol = pair.second;
        if (symbol.name.size() <= 8) {
            for (std::size_t i = 0; i < 8; ++i) {
                output.push_back(i < symbol.name.size()
                    ? static_cast<std::uint8_t>(symbol.name[i]) : 0);
            }
        }
        else {
            append32(output, 0);
            append32(output, longNameOffsets[symbol.name]);
        }
        append32(output, symbol.value);
        append16(output, static_cast<std::uint16_t>(symbol.sectionNumber));
        append16(output, 0);
        output.push_back(symbol.storageClass);
        output.push_back(0);
    }
    output.insert(output.end(), strings.begin(), strings.end());

    write16(output, 0, IMAGE_FILE_MACHINE_AMD64);
    write16(output, 2, static_cast<std::uint16_t>(sections.size()));
    write32(output, 4, 0);
    write32(output, 8, symbolTablePointer);
    write32(output, 12, static_cast<std::uint32_t>(outputSymbols.size()));
    write16(output, 16, 0);
    write16(output, 18, 0);

    for (std::size_t i = 0; i < sections.size(); ++i) {
        const OutputSection& section = sections[i];
        const std::size_t header = headerSize + i * sectionHeaderSize;
        for (std::size_t j = 0; j < 8; ++j) {
            output[header + j] = j < section.name.size()
                ? static_cast<std::uint8_t>(section.name[j]) : 0;
        }
        write32(output, header + 8, section.size());
        write32(output, header + 12, 0);
        write32(output, header + 16, section.size());
        write32(output, header + 20, section.rawPointer);
        write32(output, header + 24, section.relocationPointer);
        write32(output, header + 28, 0);
        write16(output, header + 32, static_cast<std::uint16_t>(section.relocations.size()));
        write16(output, header + 34, 0);
        write32(output, header + 36, section.characteristics);
    }
    return true;
}

} // namespace

bool linkCoffFiles(const std::vector<std::string>& inputPaths,
    const std::string& outputPath, citu::assembler::ParseError& error) {
    error = citu::assembler::ParseError();
    if (inputPaths.empty()) {
        return fail(error, "at least one COFF input object is required");
    }
    std::vector<CoffInput> inputs(inputPaths.size());
    for (std::size_t i = 0; i < inputPaths.size(); ++i) {
        if (!parseInput(inputPaths[i], inputs[i], error)) return false;
    }
    std::vector<std::uint8_t> output;
    if (!writeLinkedObject(inputs, error, output)) return false;
    std::ofstream stream(outputPath, std::ios::binary);
    if (!stream.is_open()) return fail(error, "could not open output object '" + outputPath + "'");
    stream.write(reinterpret_cast<const char*>(output.data()),
        static_cast<std::streamsize>(output.size()));
    if (!stream) return fail(error, "failed while writing output object '" + outputPath + "'");
    return true;
}

bool linkPeFiles(const std::vector<std::string>& inputPaths,
    const std::string& outputPath, citu::assembler::ParseError& error) {
    error = citu::assembler::ParseError();
    if (inputPaths.empty()) {
        return fail(error, "at least one COFF input is required");
    }

    std::vector<CoffInput> inputs(inputPaths.size() + 1);
    for (std::size_t i = 0; i < inputPaths.size(); ++i) {
        if (!parseInput(inputPaths[i], inputs[i], error)) return false;
    }

    static const char startupAssembly[] =
        "default rel\n"
        "extern main\n"
        "extern ExitProcess\n"
        "global __citu_start\n"
        "section .text\n"
        "__citu_start:\n"
        "    and rsp, -16\n"
        "    sub rsp, 32\n"
        "    call main\n"
        "    mov ecx, eax\n"
        "    call ExitProcess\n";

    std::istringstream assemblyStream(startupAssembly);
    citu::assembler::AssemblyUnit startupUnit;
    if (!citu::assembler::parse(assemblyStream, startupUnit, error)) {
        const std::string detail = error.message;
        return fail(error, "could not parse built-in Windows startup routine: " + detail);
    }
    std::vector<std::uint8_t> startupObject;
    if (!citu::assembler::assembleCoff(startupUnit, startupObject, error)) {
        const std::string detail = error.message;
        return fail(error, "could not assemble built-in Windows startup routine: " + detail);
    }
    if (!parseInputBytes("<CITU Windows startup>", startupObject,
        inputs.back(), error)) {
        return false;
    }

    std::vector<std::uint8_t> linkedCoff;
    if (!writeLinkedObject(inputs, error, linkedCoff)) return false;
    return writePeExecutable(linkedCoff, outputPath, error);
}

} // namespace citu::linker

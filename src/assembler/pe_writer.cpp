#include "pe_writer.hpp"

#include <algorithm>
#include <cstdint>
#include <fstream>
#include <limits>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace citu::linker {
namespace {

constexpr std::uint32_t kFileAlignment = 0x200;
constexpr std::uint32_t kSectionAlignment = 0x1000;
constexpr std::uint64_t kImageBase = 0x140000000ull;
constexpr std::uint16_t kMachineAmd64 = 0x8664;
constexpr std::uint16_t kRelocationRel32 = 0x0004;

struct Section {
    std::string name;
    std::vector<std::uint8_t> bytes;
    std::uint32_t virtualSize = 0;
    std::uint32_t virtualAddress = 0;
    std::uint32_t rawSize = 0;
    std::uint32_t rawPointer = 0;
    std::uint32_t characteristics = 0;
};

struct Symbol {
    std::string name;
    std::uint32_t value = 0;
    std::int16_t section = 0;
    std::uint8_t storageClass = 0;
};

struct Relocation {
    std::uint32_t offset = 0;
    std::uint32_t symbolIndex = 0;
    std::uint16_t type = 0;
    std::size_t sectionIndex = 0;
};

struct CoffObject {
    std::vector<std::uint8_t> bytes;
    std::vector<Section> sections;
    std::map<std::uint32_t, Symbol> symbols;
    std::vector<Relocation> relocations;
};

struct Import {
    std::string name;
    std::uint32_t lookupOffset = 0;
    std::uint32_t iatOffset = 0;
    std::uint32_t hintNameOffset = 0;
    std::uint32_t thunkOffset = 0;
};

struct ImportModule {
    std::string dllName;
    std::vector<Import> imports;
    std::uint32_t lookupOffset = 0;
    std::uint32_t iatOffset = 0;
    std::uint32_t dllNameOffset = 0;
};

bool fail(citu::assembler::ParseError& error, const std::string& message) {
    error.line = 0;
    error.column = 0;
    error.message = message;
    return false;
}

bool rangeIsValid(const std::vector<std::uint8_t>& bytes,
    std::uint64_t offset, std::uint64_t length) {
    return offset <= bytes.size() && length <= bytes.size() - offset;
}

bool read16(const std::vector<std::uint8_t>& bytes,
    std::uint64_t offset, std::uint16_t& value) {
    if (!rangeIsValid(bytes, offset, 2)) return false;
    value = static_cast<std::uint16_t>(bytes[offset]) |
        static_cast<std::uint16_t>(static_cast<std::uint16_t>(bytes[offset + 1]) << 8);
    return true;
}

bool read32(const std::vector<std::uint8_t>& bytes,
    std::uint64_t offset, std::uint32_t& value) {
    if (!rangeIsValid(bytes, offset, 4)) return false;
    value = static_cast<std::uint32_t>(bytes[offset]) |
        (static_cast<std::uint32_t>(bytes[offset + 1]) << 8) |
        (static_cast<std::uint32_t>(bytes[offset + 2]) << 16) |
        (static_cast<std::uint32_t>(bytes[offset + 3]) << 24);
    return true;
}

void write16(std::vector<std::uint8_t>& bytes, std::size_t offset,
    std::uint16_t value) {
    bytes[offset] = static_cast<std::uint8_t>(value & 0xff);
    bytes[offset + 1] = static_cast<std::uint8_t>((value >> 8) & 0xff);
}

void write32(std::vector<std::uint8_t>& bytes, std::size_t offset,
    std::uint32_t value) {
    for (unsigned shift = 0; shift < 32; shift += 8) {
        bytes[offset + shift / 8] =
            static_cast<std::uint8_t>((value >> shift) & 0xff);
    }
}

void write64(std::vector<std::uint8_t>& bytes, std::size_t offset,
    std::uint64_t value) {
    for (unsigned shift = 0; shift < 64; shift += 8) {
        bytes[offset + shift / 8] =
            static_cast<std::uint8_t>((value >> shift) & 0xff);
    }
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

void append64(std::vector<std::uint8_t>& bytes, std::uint64_t value) {
    for (unsigned shift = 0; shift < 64; shift += 8) {
        bytes.push_back(static_cast<std::uint8_t>((value >> shift) & 0xff));
    }
}

bool alignUp(std::uint32_t value, std::uint32_t alignment,
    std::uint32_t& result) {
    const std::uint64_t aligned =
        (static_cast<std::uint64_t>(value) + alignment - 1) &
        ~(static_cast<std::uint64_t>(alignment) - 1);
    if (aligned > std::numeric_limits<std::uint32_t>::max()) return false;
    result = static_cast<std::uint32_t>(aligned);
    return true;
}

std::string fixedString(const std::vector<std::uint8_t>& bytes,
    std::size_t offset, std::size_t length) {
    std::size_t end = offset;
    while (end < offset + length && bytes[end] != 0) ++end;
    return std::string(bytes.begin() + static_cast<std::ptrdiff_t>(offset),
        bytes.begin() + static_cast<std::ptrdiff_t>(end));
}

bool readString(const std::vector<std::uint8_t>& bytes,
    std::uint32_t offset, std::string& value) {
    if (offset >= bytes.size()) return false;
    std::size_t end = offset;
    while (end < bytes.size() && bytes[end] != 0) ++end;
    if (end == bytes.size()) return false;
    value.assign(bytes.begin() + offset,
        bytes.begin() + static_cast<std::ptrdiff_t>(end));
    return true;
}

bool readSymbolName(const std::vector<std::uint8_t>& file,
    const std::vector<std::uint8_t>& strings, std::size_t offset,
    std::string& name) {
    if (!rangeIsValid(file, offset, 8)) return false;
    std::uint32_t zeroes = 0;
    if (!read32(file, offset, zeroes)) return false;
    if (zeroes == 0) {
        std::uint32_t stringOffset = 0;
        if (!read32(file, offset + 4, stringOffset) || stringOffset < 4 ||
            !readString(strings, stringOffset, name)) {
            return false;
        }
        return true;
    }
    name = fixedString(file, offset, 8);
    return !name.empty();
}

bool parseCoff(const std::vector<std::uint8_t>& bytes, CoffObject& object,
    citu::assembler::ParseError& error) {
    object.bytes = bytes;
    std::uint16_t machine = 0;
    std::uint16_t sectionCount = 0;
    std::uint16_t optionalHeaderSize = 0;
    std::uint32_t symbolTableOffset = 0;
    std::uint32_t symbolCount = 0;
    if (!read16(bytes, 0, machine) || !read16(bytes, 2, sectionCount) ||
        !read32(bytes, 8, symbolTableOffset) ||
        !read32(bytes, 12, symbolCount) ||
        !read16(bytes, 16, optionalHeaderSize)) {
        return fail(error, "truncated linked COFF header");
    }
    if (machine != kMachineAmd64 || sectionCount == 0 ||
        sectionCount > 96 || optionalHeaderSize != 0 ||
        !rangeIsValid(bytes, 20, 40ull * sectionCount)) {
        return fail(error, "unsupported or malformed linked AMD64 COFF object");
    }

    std::vector<std::uint16_t> relocationCounts(sectionCount);
    std::vector<std::uint32_t> relocationPointers(sectionCount);
    std::vector<std::uint32_t> rawSizes(sectionCount);
    for (std::size_t i = 0; i < sectionCount; ++i) {
        const std::size_t header = 20 + i * 40;
        Section section;
        section.name = fixedString(bytes, header, 8);
        std::uint32_t rawPointer = 0;
        if (section.name.empty() ||
            !read32(bytes, header + 8, section.virtualSize) ||
            !read32(bytes, header + 16, rawSizes[i]) ||
            !read32(bytes, header + 20, rawPointer) ||
            !read32(bytes, header + 24, relocationPointers[i]) ||
            !read16(bytes, header + 32, relocationCounts[i]) ||
            !read32(bytes, header + 36, section.characteristics)) {
            return fail(error, "invalid COFF section header in linked object");
        }
        if (section.name != ".text" && section.name != ".data" &&
            section.name != ".rdata" && section.name != ".bss") {
            return fail(error, "unsupported linked COFF section '" + section.name + "'");
        }
        if ((section.characteristics & 0x00000080) == 0 &&
            rawSizes[i] != 0) {
            if (!rangeIsValid(bytes, rawPointer, rawSizes[i])) {
                return fail(error, "COFF section data is outside the linked object");
            }
            section.bytes.assign(bytes.begin() + rawPointer,
                bytes.begin() + static_cast<std::ptrdiff_t>(rawPointer + rawSizes[i]));
            section.virtualSize = static_cast<std::uint32_t>(section.bytes.size());
        }
        object.sections.push_back(std::move(section));
    }

    std::vector<std::uint8_t> strings;
    if (symbolCount != 0) {
        const std::uint64_t stringsOffset =
            static_cast<std::uint64_t>(symbolTableOffset) + 18ull * symbolCount;
        std::uint32_t stringsSize = 0;
        if (!rangeIsValid(bytes, symbolTableOffset, 18ull * symbolCount + 4) ||
            !read32(bytes, stringsOffset, stringsSize) ||
            stringsSize < 4 || !rangeIsValid(bytes, stringsOffset, stringsSize)) {
            return fail(error, "truncated linked COFF symbol/string table");
        }
        strings.assign(bytes.begin() + static_cast<std::ptrdiff_t>(stringsOffset),
            bytes.begin() + static_cast<std::ptrdiff_t>(stringsOffset + stringsSize));
        for (std::uint32_t i = 0; i < symbolCount;) {
            const std::size_t offset =
                symbolTableOffset + static_cast<std::size_t>(i) * 18;
            Symbol symbol;
            std::uint16_t sectionNumber = 0;
            std::uint8_t auxCount = bytes[offset + 17];
            if (!readSymbolName(bytes, strings, offset, symbol.name) ||
                !read32(bytes, offset + 8, symbol.value) ||
                !read16(bytes, offset + 12, sectionNumber) ||
                i + auxCount >= symbolCount) {
                return fail(error, "invalid symbol in linked COFF object");
            }
            symbol.section = static_cast<std::int16_t>(sectionNumber);
            symbol.storageClass = bytes[offset + 16];
            object.symbols.emplace(i, std::move(symbol));
            i += 1 + auxCount;
        }
    }

    for (std::size_t sectionIndex = 0; sectionIndex < sectionCount; ++sectionIndex) {
        for (std::uint16_t i = 0; i < relocationCounts[sectionIndex]; ++i) {
            const std::uint64_t offset =
                static_cast<std::uint64_t>(relocationPointers[sectionIndex]) + i * 10ull;
            Relocation relocation;
            relocation.sectionIndex = sectionIndex;
            if (!read32(bytes, offset, relocation.offset) ||
                !read32(bytes, offset + 4, relocation.symbolIndex) ||
                !read16(bytes, offset + 8, relocation.type) ||
                object.symbols.find(relocation.symbolIndex) == object.symbols.end()) {
                return fail(error, "invalid relocation in linked COFF object");
            }
            if (relocation.type != kRelocationRel32) {
                return fail(error, "unsupported linked COFF relocation type");
            }
            const Section& section = object.sections[sectionIndex];
            if (section.name == ".bss" ||
                relocation.offset > section.bytes.size() ||
                4 > section.bytes.size() - relocation.offset) {
                return fail(error, "relocation is outside initialized section data");
            }
            object.relocations.push_back(relocation);
        }
    }
    return true;
}

void appendString(std::vector<std::uint8_t>& bytes, const std::string& value) {
    bytes.insert(bytes.end(), value.begin(), value.end());
    bytes.push_back(0);
}

bool buildImports(const std::set<std::string>& names,
    std::vector<ImportModule>& modules, citu::assembler::ParseError& error) {
    for (const std::string& name : names) {
        std::string dll;
        if (name == "printf" || name == "scanf") {
            dll = "msvcrt.dll";
        }
        else if (name == "ExitProcess") {
            dll = "KERNEL32.dll";
        }
        else {
            return fail(error, "unresolved external symbol '" + name +
                "' is not supported by the native Windows runtime");
        }
        auto module = std::find_if(modules.begin(), modules.end(),
            [&dll](const ImportModule& item) { return item.dllName == dll; });
        if (module == modules.end()) {
            modules.push_back(ImportModule{});
            modules.back().dllName = dll;
            module = modules.end() - 1;
        }
        module->imports.push_back(Import{});
        module->imports.back().name = name;
    }
    std::sort(modules.begin(), modules.end(),
        [](const ImportModule& a, const ImportModule& b) {
            return a.dllName < b.dllName;
        });
    for (ImportModule& module : modules) {
        std::sort(module.imports.begin(), module.imports.end(),
            [](const Import& a, const Import& b) { return a.name < b.name; });
    }
    return true;
}

bool buildImportSection(std::vector<ImportModule>& modules,
    std::vector<std::uint8_t>& bytes, std::uint32_t& importDirectorySize,
    std::uint32_t& iatOffset, std::uint32_t& iatSize) {
    const std::uint64_t descriptorSize = 20ull * (modules.size() + 1);
    if (descriptorSize > std::numeric_limits<std::uint32_t>::max()) return false;
    bytes.assign(static_cast<std::size_t>(descriptorSize), 0);

    for (ImportModule& module : modules) {
        while ((bytes.size() & 7) != 0) bytes.push_back(0);
        module.lookupOffset = static_cast<std::uint32_t>(bytes.size());
        for (std::size_t i = 0; i <= module.imports.size(); ++i) append64(bytes, 0);
    }
    for (ImportModule& module : modules) {
        while ((bytes.size() & 7) != 0) bytes.push_back(0);
        module.iatOffset = static_cast<std::uint32_t>(bytes.size());
        for (std::size_t i = 0; i <= module.imports.size(); ++i) append64(bytes, 0);
    }
    if (!modules.empty()) {
        iatOffset = modules.front().iatOffset;
        const std::uint32_t end =
            modules.back().iatOffset +
            static_cast<std::uint32_t>((modules.back().imports.size() + 1) * 8);
        iatSize = end - iatOffset;
    }
    else {
        iatOffset = 0;
        iatSize = 0;
    }

    if ((bytes.size() & 1) != 0) bytes.push_back(0);
    for (ImportModule& module : modules) {
        for (Import& import : module.imports) {
            import.hintNameOffset = static_cast<std::uint32_t>(bytes.size());
            append16(bytes, 0);
            appendString(bytes, import.name);
        }
    }
    for (ImportModule& module : modules) {
        module.dllNameOffset = static_cast<std::uint32_t>(bytes.size());
        appendString(bytes, module.dllName);
    }

    for (ImportModule& module : modules) {
        for (std::size_t i = 0; i < module.imports.size(); ++i) {
            const std::uint32_t value = module.imports[i].hintNameOffset;
            write64(bytes, module.lookupOffset + i * 8, value);
            write64(bytes, module.iatOffset + i * 8, value);
        }
    }
    for (std::size_t i = 0; i < modules.size(); ++i) {
        const std::size_t descriptor = i * 20;
        write32(bytes, descriptor, modules[i].lookupOffset);
        write32(bytes, descriptor + 12, modules[i].dllNameOffset);
        write32(bytes, descriptor + 16, modules[i].iatOffset);
    }
    importDirectorySize = static_cast<std::uint32_t>(descriptorSize);
    return true;
}

std::size_t findSection(const std::vector<Section>& sections,
    const std::string& name) {
    for (std::size_t i = 0; i < sections.size(); ++i) {
        if (sections[i].name == name) return i;
    }
    return sections.size();
}

bool preparePeImage(CoffObject& object, std::vector<ImportModule>& imports,
    std::vector<std::uint8_t>& image, citu::assembler::ParseError& error) {
    const std::string orderedNames[] = { ".text", ".rdata", ".data", ".bss" };
    std::vector<std::size_t> oldToNew(object.sections.size());
    std::vector<Section> orderedSections;
    for (std::size_t newIndex = 0; newIndex < 4; ++newIndex) {
        const std::size_t oldIndex = findSection(object.sections, orderedNames[newIndex]);
        if (oldIndex == object.sections.size()) {
            return fail(error, "linked object is missing required section '" +
                orderedNames[newIndex] + "'");
        }
        oldToNew[oldIndex] = newIndex;
        orderedSections.push_back(std::move(object.sections[oldIndex]));
    }
    if (object.sections.size() != 4) {
        return fail(error, "linked COFF object contains unsupported extra sections");
    }
    object.sections.swap(orderedSections);
    for (auto& pair : object.symbols) {
        if (pair.second.section > 0) {
            const std::size_t oldIndex =
                static_cast<std::size_t>(pair.second.section - 1);
            if (oldIndex >= oldToNew.size()) {
                return fail(error, "COFF symbol references an invalid section");
            }
            pair.second.section =
                static_cast<std::int16_t>(oldToNew[oldIndex] + 1);
        }
    }
    for (Relocation& relocation : object.relocations) {
        if (relocation.sectionIndex >= oldToNew.size()) {
            return fail(error, "COFF relocation references an invalid section");
        }
        relocation.sectionIndex = oldToNew[relocation.sectionIndex];
    }

    const std::size_t textIndex = 0;
    const std::size_t bssIndex = 3;

    std::set<std::string> importNames;
    std::map<std::string, std::uint32_t> symbolRvas;
    std::string entryName;
    for (const auto& pair : object.symbols) {
        const Symbol& symbol = pair.second;
        if (symbol.section > 0) {
            const std::size_t sectionIndex =
                static_cast<std::size_t>(symbol.section - 1);
            if (sectionIndex >= object.sections.size()) {
                return fail(error, "symbol '" + symbol.name +
                    "' references an invalid section");
            }
            if (symbol.name == "__citu_start") entryName = symbol.name;
        }
    }
    if (entryName.empty()) {
        return fail(error, "linked object has no CITU executable entry point");
    }

    for (const Relocation& relocation : object.relocations) {
        const Symbol& target = object.symbols.at(relocation.symbolIndex);
        if (target.section == 0) importNames.insert(target.name);
    }
    if (!buildImports(importNames, imports, error)) return false;

    Section& text = object.sections[textIndex];
    for (ImportModule& module : imports) {
        for (Import& import : module.imports) {
            while ((text.bytes.size() & 15) != 0) text.bytes.push_back(0x90);
            if (text.bytes.size() >
                std::numeric_limits<std::uint32_t>::max() - 6ull) {
                return fail(error, "PE text section exceeds address limits");
            }
            import.thunkOffset = static_cast<std::uint32_t>(text.bytes.size());
            text.bytes.push_back(0xff);
            text.bytes.push_back(0x25);
            append32(text.bytes, 0);
        }
    }
    if (text.bytes.size() > std::numeric_limits<std::uint32_t>::max()) {
        return fail(error, "PE text section exceeds address limits");
    }
    text.virtualSize = static_cast<std::uint32_t>(text.bytes.size());
    for (std::size_t i = 1; i < 3; ++i) {
        if (object.sections[i].bytes.empty()) {
            object.sections[i].bytes.push_back(0);
        }
    }
    object.sections[bssIndex].virtualSize =
        std::max(object.sections[bssIndex].virtualSize, 1u);

    std::vector<std::uint8_t> importBytes;
    std::uint32_t importDirectorySize = 0;
    std::uint32_t iatOffset = 0;
    std::uint32_t iatSize = 0;
    if (!buildImportSection(imports, importBytes, importDirectorySize,
        iatOffset, iatSize)) {
        return fail(error, "import table exceeds PE format limits");
    }

    const std::size_t importIndex = object.sections.size();
    Section importSection;
    importSection.name = ".idata";
    importSection.bytes = std::move(importBytes);
    importSection.virtualSize = static_cast<std::uint32_t>(importSection.bytes.size());
    importSection.characteristics = 0xc0000040;
    object.sections.push_back(std::move(importSection));

    const std::uint32_t sectionCharacteristics[] = {
        0x60000020, 0x40000040, 0xc0000040, 0xc0000080
    };
    for (std::size_t i = 0; i < 4; ++i) {
        Section& section = object.sections[i];
        section.characteristics = sectionCharacteristics[i];
    }

    std::uint32_t nextRva = kSectionAlignment;
    for (Section& section : object.sections) {
        section.virtualSize = std::max<std::uint32_t>(
            section.virtualSize, static_cast<std::uint32_t>(section.bytes.size()));
        section.virtualAddress = nextRva;
        std::uint32_t next = 0;
        const std::uint32_t span = std::max(section.virtualSize, 1u);
        if (span > std::numeric_limits<std::uint32_t>::max() - nextRva ||
            !alignUp(nextRva + span, kSectionAlignment, next)) {
            return fail(error, "PE virtual section layout exceeds address limits");
        }
        nextRva = next;
    }

    const std::uint32_t importRva =
        object.sections[importIndex].virtualAddress;
    Section& executableText = object.sections[textIndex];
    for (std::size_t i = 0; i < imports.size(); ++i) {
        const ImportModule& module = imports[i];
        const std::size_t descriptor = i * 20;
        write32(object.sections[importIndex].bytes, descriptor,
            importRva + module.lookupOffset);
        write32(object.sections[importIndex].bytes, descriptor + 12,
            importRva + module.dllNameOffset);
        write32(object.sections[importIndex].bytes, descriptor + 16,
            importRva + module.iatOffset);
        for (std::size_t j = 0; j < module.imports.size(); ++j) {
            const std::uint32_t hintNameRva =
                importRva + module.imports[j].hintNameOffset;
            write64(object.sections[importIndex].bytes,
                module.lookupOffset + j * 8, hintNameRva);
            write64(object.sections[importIndex].bytes,
                module.iatOffset + j * 8, hintNameRva);
        }
    }
    for (ImportModule& module : imports) {
        for (Import& import : module.imports) {
            const std::uint32_t iatRva = importRva + module.iatOffset +
                static_cast<std::uint32_t>(&import - module.imports.data()) * 8;
            const std::int64_t displacement =
                static_cast<std::int64_t>(iatRva) -
                (static_cast<std::int64_t>(executableText.virtualAddress) +
                 import.thunkOffset + 6);
            if (displacement < std::numeric_limits<std::int32_t>::min() ||
                displacement > std::numeric_limits<std::int32_t>::max()) {
                return fail(error, "import thunk is out of relative-jump range");
            }
            write32(executableText.bytes, import.thunkOffset + 2,
                static_cast<std::uint32_t>(static_cast<std::int32_t>(displacement)));
            symbolRvas[import.name] =
                executableText.virtualAddress + import.thunkOffset;
        }
    }

    const Symbol* entrySymbol = nullptr;
    for (const auto& pair : object.symbols) {
        if (pair.second.name == entryName) {
            entrySymbol = &pair.second;
            break;
        }
    }
    if (entrySymbol == nullptr || entrySymbol->section <= 0) {
        return fail(error, "invalid CITU executable entry point");
    }
    const std::size_t entrySection =
        static_cast<std::size_t>(entrySymbol->section - 1);
    if (entrySection != textIndex || entrySymbol->value >=
        object.sections[textIndex].bytes.size()) {
        return fail(error, "invalid CITU executable entry section");
    }
    const std::uint32_t actualEntryRva =
        object.sections[entrySection].virtualAddress + entrySymbol->value;

    for (const Relocation& relocation : object.relocations) {
        Section& source = object.sections[relocation.sectionIndex];
        const Symbol& target = object.symbols.at(relocation.symbolIndex);
        std::uint32_t targetRva = 0;
        if (target.section > 0) {
            const std::size_t targetSection =
                static_cast<std::size_t>(target.section - 1);
            if (targetSection >= object.sections.size()) {
                return fail(error, "relocation target has an invalid section");
            }
            targetRva = object.sections[targetSection].virtualAddress + target.value;
        }
        else {
            const auto imported = symbolRvas.find(target.name);
            if (imported == symbolRvas.end()) {
                return fail(error, "unresolved external symbol '" + target.name + "'");
            }
            targetRva = imported->second;
        }
        const std::size_t patchOffset = relocation.offset;
        const std::uint32_t addendBits =
            static_cast<std::uint32_t>(source.bytes[patchOffset]) |
            (static_cast<std::uint32_t>(source.bytes[patchOffset + 1]) << 8) |
            (static_cast<std::uint32_t>(source.bytes[patchOffset + 2]) << 16) |
            (static_cast<std::uint32_t>(source.bytes[patchOffset + 3]) << 24);
        const std::int32_t addend = static_cast<std::int32_t>(addendBits);
        const std::int64_t displacement =
            static_cast<std::int64_t>(targetRva) + addend -
            (static_cast<std::int64_t>(source.virtualAddress) +
             relocation.offset + 4);
        if (displacement < std::numeric_limits<std::int32_t>::min() ||
            displacement > std::numeric_limits<std::int32_t>::max()) {
            return fail(error, "PE relative relocation is out of range");
        }
        write32(source.bytes, patchOffset,
            static_cast<std::uint32_t>(static_cast<std::int32_t>(displacement)));
    }

    const std::uint32_t headersUnaligned = 128 + 4 + 20 + 240 +
        static_cast<std::uint32_t>(object.sections.size()) * 40;
    std::uint32_t headersSize = 0;
    if (!alignUp(headersUnaligned, kFileAlignment, headersSize)) {
        return fail(error, "PE headers exceed file format limits");
    }
    std::uint32_t rawPointer = headersSize;
    for (Section& section : object.sections) {
        if (section.name == ".bss") {
            section.rawPointer = 0;
            section.rawSize = 0;
            continue;
        }
        if (section.bytes.size() > std::numeric_limits<std::uint32_t>::max()) {
            return fail(error, "PE section file size exceeds address limits");
        }
        if (!alignUp(static_cast<std::uint32_t>(section.bytes.size()),
            kFileAlignment, section.rawSize)) {
            return fail(error, "PE section file size exceeds address limits");
        }
        section.rawPointer = section.rawSize == 0 ? 0 : rawPointer;
        if (section.rawSize > std::numeric_limits<std::uint32_t>::max() - rawPointer) {
            return fail(error, "PE file layout exceeds address limits");
        }
        rawPointer += section.rawSize;
    }

    std::uint32_t sizeOfImage = 0;
    const Section& lastSection = object.sections.back();
    const std::uint32_t lastSpan = std::max(lastSection.virtualSize, 1u);
    if (!alignUp(lastSection.virtualAddress + lastSpan,
        kSectionAlignment, sizeOfImage)) {
        return fail(error, "PE image size exceeds address limits");
    }
    image.assign(rawPointer, 0);
    image[0] = 'M';
    image[1] = 'Z';
    write32(image, 0x3c, 0x80);
    const std::size_t peOffset = 0x80;
    image[peOffset] = 'P';
    image[peOffset + 1] = 'E';
    image[peOffset + 2] = 0;
    image[peOffset + 3] = 0;
    const std::size_t coffHeader = peOffset + 4;
    write16(image, coffHeader, kMachineAmd64);
    write16(image, coffHeader + 2,
        static_cast<std::uint16_t>(object.sections.size()));
    write32(image, coffHeader + 4, 0);
    write32(image, coffHeader + 8, 0);
    write32(image, coffHeader + 12, 0);
    write16(image, coffHeader + 16, 240);
    write16(image, coffHeader + 18, 0x0022);

    const std::size_t optional = coffHeader + 20;
    write16(image, optional, 0x020b);
    image[optional + 2] = 1;
    image[optional + 3] = 0;
    std::uint32_t codeSize = 0;
    std::uint32_t initializedDataSize = 0;
    std::uint32_t uninitializedDataSize = 0;
    for (const Section& section : object.sections) {
        if (section.name == ".text") codeSize += section.rawSize;
        else if (section.name == ".bss") uninitializedDataSize += section.virtualSize;
        else initializedDataSize += section.rawSize;
    }
    write32(image, optional + 4, codeSize);
    write32(image, optional + 8, initializedDataSize);
    write32(image, optional + 12, uninitializedDataSize);
    write32(image, optional + 16, actualEntryRva);
    write32(image, optional + 20, executableText.virtualAddress);
    write64(image, optional + 24, kImageBase);
    write32(image, optional + 32, kSectionAlignment);
    write32(image, optional + 36, kFileAlignment);
    write16(image, optional + 40, 6);
    write16(image, optional + 42, 0);
    write16(image, optional + 48, 6);
    write16(image, optional + 50, 0);
    write32(image, optional + 56, sizeOfImage);
    write32(image, optional + 60, headersSize);
    write16(image, optional + 68, 3);
    write16(image, optional + 70, 0x0100);
    write64(image, optional + 72, 0x100000);
    write64(image, optional + 80, 0x1000);
    write64(image, optional + 88, 0x100000);
    write64(image, optional + 96, 0x1000);
    write32(image, optional + 108, 16);
    if (!imports.empty()) {
        write32(image, optional + 120,
            object.sections[importIndex].virtualAddress);
        write32(image, optional + 124, importDirectorySize);
        write32(image, optional + 208,
            object.sections[importIndex].virtualAddress + iatOffset);
        write32(image, optional + 212, iatSize);
    }

    const std::size_t sectionHeaders = optional + 240;
    for (std::size_t i = 0; i < object.sections.size(); ++i) {
        const Section& section = object.sections[i];
        const std::size_t header = sectionHeaders + i * 40;
        for (std::size_t j = 0; j < 8; ++j) {
            image[header + j] = j < section.name.size()
                ? static_cast<std::uint8_t>(section.name[j]) : 0;
        }
        write32(image, header + 8, section.virtualSize);
        write32(image, header + 12, section.virtualAddress);
        write32(image, header + 16, section.rawSize);
        write32(image, header + 20, section.rawPointer);
        write32(image, header + 24, 0);
        write32(image, header + 28, 0);
        write16(image, header + 32, 0);
        write16(image, header + 34, 0);
        write32(image, header + 36, section.characteristics);
        if (section.rawSize != 0) {
            std::copy(section.bytes.begin(), section.bytes.end(),
                image.begin() + section.rawPointer);
        }
    }
    return true;
}

} // namespace

bool writePeExecutable(const std::vector<std::uint8_t>& linkedCoff,
    const std::string& outputPath, citu::assembler::ParseError& error) {
    error = citu::assembler::ParseError();
    CoffObject object;
    if (!parseCoff(linkedCoff, object, error)) return false;

    std::vector<ImportModule> imports;
    std::vector<std::uint8_t> image;
    if (!preparePeImage(object, imports, image, error)) return false;

    std::ofstream output(outputPath, std::ios::binary);
    if (!output.is_open()) {
        return fail(error, "could not open PE output '" + outputPath + "'");
    }
    output.write(reinterpret_cast<const char*>(image.data()),
        static_cast<std::streamsize>(image.size()));
    if (!output) return fail(error, "failed while writing PE output '" + outputPath + "'");
    return true;
}

} // namespace citu::linker

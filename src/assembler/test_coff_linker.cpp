#include "coff_linker.hpp"
#include "coff_writer.hpp"

#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const std::string& message) {
    if (!condition) {
        ++failures;
        std::cerr << "FAIL: " << message << "\n";
    }
}

std::string temporaryObject(const std::string& name) {
    return "bin/" + name;
}

bool assembleFixture(const std::string& input, const std::string& output,
    std::string& errorText) {
    citu::assembler::ParseError error;
    if (!citu::assembler::assembleFile(input, output, error)) {
        errorText = error.message;
        return false;
    }
    return true;
}

void testCrossObjectLink() {
    const std::string mainObject = temporaryObject("link_test_main.obj");
    const std::string helperObject = temporaryObject("link_test_helper.obj");
    const std::string linkedObject = temporaryObject("link_test_combined.obj");
    const std::string executable = temporaryObject("link_test_native.exe");
    std::string errorText;
    check(assembleFixture("src/assembler/testdata/link_main.asm",
        mainObject, errorText), "assemble linker main fixture: " + errorText);
    check(assembleFixture("src/assembler/testdata/link_helper.asm",
        helperObject, errorText), "assemble linker helper fixture: " + errorText);

    citu::assembler::ParseError error;
    const bool linked = citu::linker::linkCoffFiles(
        { mainObject, helperObject }, linkedObject, error);
    check(linked, "link two objects with cross-file call/data: " + error.message);
    if (std::filesystem::exists(linkedObject)) {
        std::ifstream input(linkedObject, std::ios::binary);
        std::vector<unsigned char> bytes{
            std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        check(bytes.size() > 200, "linked object contains combined sections and symbols");
        check(bytes.size() >= 4 && bytes[0] == 0x64 && bytes[1] == 0x86,
            "linked object retains AMD64 COFF format");
    }
    const bool emitted = citu::linker::linkPeFiles(
        { mainObject, helperObject }, executable, error);
    check(emitted, "write native PE from cross-object inputs: " + error.message);
    if (emitted) {
        std::ifstream input(executable, std::ios::binary);
        std::vector<unsigned char> bytes{
            std::istreambuf_iterator<char>(input), std::istreambuf_iterator<char>()};
        check(bytes.size() > 512 && bytes[0] == 'M' && bytes[1] == 'Z',
            "native executable has a DOS/PE signature");
        if (bytes.size() > 0x84) {
            const std::uint32_t peOffset =
                static_cast<std::uint32_t>(bytes[0x3c]) |
                (static_cast<std::uint32_t>(bytes[0x3d]) << 8) |
                (static_cast<std::uint32_t>(bytes[0x3e]) << 16) |
                (static_cast<std::uint32_t>(bytes[0x3f]) << 24);
            check(peOffset + 6 < bytes.size() &&
                bytes[peOffset] == 'P' && bytes[peOffset + 1] == 'E' &&
                bytes[peOffset + 2] == 0 && bytes[peOffset + 3] == 0 &&
                bytes[peOffset + 4] == 0x64 && bytes[peOffset + 5] == 0x86,
                "native executable is a PE32+ AMD64 image");
        }
    }
    std::error_code cleanupError;
    std::filesystem::remove(mainObject, cleanupError);
    std::filesystem::remove(helperObject, cleanupError);
    std::filesystem::remove(linkedObject, cleanupError);
    std::filesystem::remove(executable, cleanupError);
}

void testDuplicateGlobalRejected() {
    const std::string firstObject = temporaryObject("link_duplicate_first.obj");
    const std::string secondObject = temporaryObject("link_duplicate_second.obj");
    const std::string linkedObject = temporaryObject("link_duplicate_output.obj");
    std::string errorText;
    check(assembleFixture("src/assembler/testdata/link_helper.asm",
        firstObject, errorText), "assemble first duplicate fixture: " + errorText);
    check(assembleFixture("src/assembler/testdata/link_duplicate.asm",
        secondObject, errorText), "assemble second duplicate fixture: " + errorText);

    citu::assembler::ParseError error;
    check(!citu::linker::linkCoffFiles({ firstObject, secondObject },
        linkedObject, error), "duplicate global definitions are rejected");
    check(error.message.find("duplicate global definition") != std::string::npos,
        "duplicate symbol error names the cause");
    std::error_code cleanupError;
    std::filesystem::remove(firstObject, cleanupError);
    std::filesystem::remove(secondObject, cleanupError);
    std::filesystem::remove(linkedObject, cleanupError);
}

void testInvalidInputRejected() {
    citu::assembler::ParseError error;
    check(!citu::linker::linkCoffFiles({}, temporaryObject("empty.obj"), error),
        "empty input list is rejected");
    check(error.message.find("at least one") != std::string::npos,
        "empty input error explains the requirement");
}

} // namespace

int main() {
    testCrossObjectLink();
    testDuplicateGlobalRejected();
    testInvalidInputRejected();
    if (failures != 0) {
        std::cerr << failures << " COFF linker test(s) failed\n";
        return 1;
    }
    std::cout << "COFF linker tests passed\n";
    return 0;
}

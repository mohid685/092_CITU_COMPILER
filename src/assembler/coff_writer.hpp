#ifndef CITU_COFF_WRITER_HPP
#define CITU_COFF_WRITER_HPP

#include "assembler.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace citu::assembler {

bool assembleCoff(const AssemblyUnit& unit, std::vector<std::uint8_t>& object,
    ParseError& error);
bool assembleFile(const std::string& inputPath, const std::string& outputPath,
    ParseError& error);

} // namespace citu::assembler

#endif

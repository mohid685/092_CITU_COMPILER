#ifndef CITU_PE_WRITER_HPP
#define CITU_PE_WRITER_HPP

#include "assembler.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace citu::linker {

bool writePeExecutable(const std::vector<std::uint8_t>& linkedCoff,
    const std::string& outputPath, citu::assembler::ParseError& error);

} // namespace citu::linker

#endif

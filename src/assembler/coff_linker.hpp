#ifndef CITU_COFF_LINKER_HPP
#define CITU_COFF_LINKER_HPP

#include "assembler.hpp"

#include <string>
#include <vector>

namespace citu::linker {

bool linkCoffFiles(const std::vector<std::string>& inputPaths,
    const std::string& outputPath, citu::assembler::ParseError& error);
bool linkPeFiles(const std::vector<std::string>& inputPaths,
    const std::string& outputPath, citu::assembler::ParseError& error);

} // namespace citu::linker

#endif

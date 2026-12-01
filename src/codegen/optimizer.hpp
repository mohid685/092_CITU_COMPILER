#ifndef CG_OPTIMIZER_HPP
#define CG_OPTIMIZER_HPP

#include "asmitem.hpp"
#include <cstddef>
#include <map>
#include <string>
#include <vector>

struct OptimizationReport {
    std::size_t instructionsBefore = 0;
    std::size_t instructionsAfter = 0;
    std::size_t instructionsRemoved = 0;
    std::size_t instructionsRewritten = 0;
    std::map<std::string, std::size_t> ruleApplications;

    double reductionPercent() const;
};

OptimizationReport optimizeCTP1(std::vector<AsmItem>& items);

#endif

#ifndef MULTI_OBJECTIVE_INPUT_READER_H
#define MULTI_OBJECTIVE_INPUT_READER_H

#include <model/Instance.h>
#include <iostream>
#include <optional>
#include <string>

struct MultiObjectiveInput {
    Instance instance;
    int order; // 0: distancia, cruces. 1: cruces, distancia.
    double percent; // Proporción de deterioro. 0.1 equivale a 10%.
    std::string output_path;
    std::string route_output_path;
};

class MultiObjectiveInputReader {
public:
    std::optional<MultiObjectiveInput> read(int argc, const char* const* argv,
                                            std::ostream& errors = std::cerr) const;
};

#endif

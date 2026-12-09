#ifndef MULTI_OBJECTIVE_SOLUTION_WRITER_H
#define MULTI_OBJECTIVE_SOLUTION_WRITER_H

#include <filesystem>

class NeutralExpandedGraph;
class SuperGraph;
struct SolveResult;

class MultiObjectiveSolutionWriter {
public:
    MultiObjectiveSolutionWriter(const NeutralExpandedGraph& graph, const SuperGraph& super_graph)
        : graph(graph), super_graph(super_graph) {}

    int write(const SolveResult& result, int original_nodes,
              const std::filesystem::path& output_path = {},
              const std::filesystem::path& route_path = {}) const;

private:
    const NeutralExpandedGraph& graph;
    const SuperGraph& super_graph;
};

#endif

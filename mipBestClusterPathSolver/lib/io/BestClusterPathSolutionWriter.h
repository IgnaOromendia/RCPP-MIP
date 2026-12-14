#ifndef BEST_CLUSTER_PATH_SOLUTION_WRITER_H
#define BEST_CLUSTER_PATH_SOLUTION_WRITER_H

#include <io/SolutionWriter.h>

struct BestClusterPathInput;
struct ClusterMergeResult;

struct BestClusterPathSummary {
    double global_gap = -1;
    double distance = -1;
    long long crossings = -1;
    bool optimal = false;
};

class BestClusterPathSolutionWriter : private SolutionWriter {
public:
    BestClusterPathSolutionWriter(const NeutralExpandedGraph& graph, const SuperGraph& super_graph)
        : graph(graph), super_graph(super_graph) {}

    double write(const BestClusterPathInput& input, const ClusterMergeResult& merged,
                 long long crossings) const;

    static void write_summary(const BestClusterPathSummary& summary, double elapsed_ms);

private:
    const NeutralExpandedGraph& graph;
    const SuperGraph& super_graph;
};

#endif

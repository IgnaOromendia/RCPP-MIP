#ifndef CLUSTER_SUB_PROBLEM_BUILDER_H
#define CLUSTER_SUB_PROBLEM_BUILDER_H

#include <graph/SuperGraph.h>
#include <graph/NeutralExpandedGraph.h>
#include <model/ClusterBoundary.h>
#include <map>
#include <memory>
#include <vector>
#include <utility>

struct ClusterArcMapping {
    map<int, int> local_to_global_arc;
    map<int, int> local_to_global_node;
};

struct ClusterProblem {
    int cluster = 0;
    ClusterBoundary boundary;
    unique_ptr<SuperGraph> super_graph;
    ClusterArcMapping mapping;

    ClusterProblem(int cluster, ClusterBoundary boundary)
        : cluster(cluster), boundary(std::move(boundary)) {}

    void add_mapping(const SuperArc& local_arc, const SuperArc& global_arc) {
        mapping.local_to_global_arc[local_arc.id] = global_arc.id;
        mapping.local_to_global_node[local_arc.from] = global_arc.from;
        mapping.local_to_global_node[local_arc.to] = global_arc.to;
    }
};

class ClusterSubProblemBuilder {
public:
    ClusterSubProblemBuilder(
        const NeutralExpandedGraph& instance,
        const SuperGraph& global_super_graph,
        const Solution& global_solution,
        const vector<ProvisionalConnection>& connections);

    ClusterSubProblemBuilder(
        const NeutralExpandedGraph& instance,
        const SuperGraph& global_super_graph,
        map<int, ClusterBoundary> boundaries);

    vector<ClusterProblem> get_subproblems();
    bool services_reassigned() const { return _services_reassigned; }

private:
    const NeutralExpandedGraph& _expanded_graph;
    const SuperGraph& _global_super_graph;
    map<int, ClusterBoundary> _boundaries;

    bool _services_reassigned = false;

    void service_assignments();
};

#endif

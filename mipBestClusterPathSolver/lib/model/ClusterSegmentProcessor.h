#ifndef CLUSTER_SEGMENT_PROCESSOR_H
#define CLUSTER_SEGMENT_PROCESSOR_H

#include <graph/NeutralExpandedGraph.h>
#include <model/ClusterBoundary.h>
#include <model/SolutionEulerCircuit.h>
#include <graph/SuperGraph.h>
#include <map>
#include <utility>
#include <vector>

class ClusterSegmentProcessor {
public:
    ClusterSegmentProcessor(
        const SuperGraph& super_graph,
        const NeutralExpandedGraph& instance,
        const map<int, int>& cluster_by_node);

    map<int, vector<ClusterVisit>> process(const vector<ClusterSolutionArc>& circuit);

private:
    struct ActiveClusterVisit {
        int cluster;
        ClusterPortal entry;
        vector<int> internal_arc_ids;
        vector<int> service_edge_ids;
        bool needs_optimization = false;

        void require_optimization() {
            needs_optimization = true;
            internal_arc_ids.clear();
        }

        ClusterVisit finish(int id, ClusterPortal exit) {
            return {id, entry, exit, std::move(service_edge_ids),
                !needs_optimization, std::move(internal_arc_ids)};
        }
    };

    const SuperGraph& _super_graph;
    const NeutralExpandedGraph& _expanded_graph;
    const map<int, int>& cluster_by_node;

    ActiveClusterVisit active_visit{};
    bool visiting_cluster = false;
    int next_visit_id = 1;
    map<int, vector<ClusterVisit>> visits_by_cluster;

    pair<int, int> resolve_adj_deposit_node(int virtual_node) const;
    void process_segment(const ClusterSolutionArc& segment);
    void process_deposit_segment(const ClusterSolutionArc& segment);
    void process_internal_segment(const ClusterSolutionArc& segment, const SuperArc& arc);
    void process_cluster_crossing(const SuperArc& arc);
    void open_visit(int cluster, const ClusterPortal& entry);
    void close_visit(int expected_cluster, const ClusterPortal& exit);
};

#endif

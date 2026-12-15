#include <model/PathSorterClusters.h>
#include <heuristic/ClusterGuidedHierholzer.h>
#include <heuristic/WarmStart.h>
#include <utility>

PathSorterCluster::PathSorterCluster(): PathSolver() {}

PathSorterCluster::PathSorterCluster(ClusterPathSortInstance instance, int hierholzer_lookahead, int hierholzer_branch_width):
    PathSolver(std::move(instance.path)), _cluster_count(instance.cluster_count),
    _edge_clusters(std::move(instance.edge_clusters)), _hierholzer_lookahead(hierholzer_lookahead) {
    _warm_start_order = ClusterGuidedHierholzer( _instance, _edge_clusters, _segment_map, _segments, hierholzer_lookahead, hierholzer_branch_width).build();
}

PathSorterCluster::~PathSorterCluster() = default;

int PathSorterCluster::cluster_count() const noexcept {
    return _cluster_count;
}

const vector<int>& PathSorterCluster::edge_clusters() const noexcept {
    return _edge_clusters;
}

vector<OrderedPass> PathSorterCluster::hierholzer_order() const {
    vector<OrderedPass> result;
    result.reserve(_warm_start_order.size());
    int position = 1;
    for (int r : _warm_start_order) {
        const auto [edge, pass] = _segments[r];
        result.push_back({position, pass + 1, _instance.edges[edge], edge});
        ++position;
    }
    return result;
}

bool PathSorterCluster::complete_hierholzer_warm_start() {
    return WarmStart(*this).complete_hierholzer();
}

void PathSorterCluster::generate_variables() {
    cout << "|E| = " << _instance.edges.size() << " K = " << _K << " C = " << _cluster_count << "\n";
    PathSolver::generate_variables();
}

void PathSorterCluster::set_objective() {
    IloExpr objective(_env);

    for (int r = 0; r < _K; r++) {
        const int cluster_r = _edge_clusters[_segments[r].first];

        for (int s : _successors[r]) {
            const int cluster_s = _edge_clusters[_segments[s].first];

            if (cluster_r != cluster_s)
                objective += _Z[r][s];
        }
    }

    add_minimization_objective(objective);
    objective.end();
}

void PathSorterCluster::generate_warm_start() {
    WarmStart(*this).generate();
}

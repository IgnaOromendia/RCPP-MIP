#include <model/BestClusterPathSolver.h>

BestClusterPathSolver::BestClusterPathSolver(const SuperGraph& super_graph, const set<int>& neutral_edges, ModelOptions options)
    : RCPPSolver(super_graph, 1, options) {
        
    _neutral_arc_ids.reserve(neutral_edges.size());

    for(const SuperArc& arc: super_graph.arcs()) {
        if (neutral_edges.count(arc.edge_id) == 0) continue;
        _neutral_arc_ids.push_back(arc.id);
    }
}


void BestClusterPathSolver::set_max_distance(double max_distance) {
    if (_max_distance.getImpl()) {
        _max_distance.setUB(max_distance);
    } else {
        IloExpr distance = distance_expression();
        IloRange range(_env, -IloInfinity, distance, max_distance, "max_distance");
        distance.end();
        _model.add(range);
        _max_distance = range;
    }
    invalidate_result();
}

void BestClusterPathSolver::set_objective() {
    IloExpr objective = crossing_expression(_neutral_arc_ids);
    add_minimization_objective(objective);
    objective.end();
}

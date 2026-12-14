#include <model/BestClusterPathSolver.h>

BestClusterPathSolver::BestClusterPathSolver(const SuperGraph& super_graph, ModelOptions options)
    : RCPPSolver(super_graph, 1, options) {
        
    for (const SuperArc& arc : super_graph.arcs()) {
        if (arc.is_crossing_neutral) {
            _neutral_arc_ids.push_back(arc.id);
        }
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
    IloExpr objective = crossing_expression();
    add_minimization_objective(objective);
    objective.end();
}

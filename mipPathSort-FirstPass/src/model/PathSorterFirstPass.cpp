#include <model/PathSorterFirstPass.h>
#include <limits>
#include <queue>
#include <utility>
#include <constraints/ModuleConstraintSetter.h>
#include <stdexcept>

PathSorterFirstPass::PathSorterFirstPass(): PathSorterFirstPass(PathSortInstance{}) {}

PathSorterFirstPass::PathSorterFirstPass(PathSortInstance instance):
    PathSolver(std::move(instance)) {
    calculate_deposit_distances();
}

PathSorterFirstPass::~PathSorterFirstPass() = default;

double PathSorterFirstPass::minimum_distance() const {
    if (!_has_solution)
        throw std::logic_error("No hay una solucion disponible para consultar la distancia minima.");
    return get_objective_value();
}

void PathSorterFirstPass::generate_variables() {
    cout << "|E| = " << _instance.edges.size() << " K = " << _K << "\n";
    PathSolver::generate_variables();

    _D = create_varaible_matrix(_K);
    for (int r = 0; r < _K; ++r) {
        _D[r] = create_variable_array(_K, 0, _K, ILOINT);
        for (int s = 0; s < _K; ++s)
            set_distance_variable(r, s);
    }
}

void PathSorterFirstPass::generate_constraints() {
    ModuleConstraintSetter module_constraint_setter(_instance.edges, _segments, _env, _model);
    module_constraint_setter.set_module_constraints(_D, _X);

    PathSolver::generate_constraints();
}

void PathSorterFirstPass::set_objective() {
    IloExpr objective(_env);
    for (int r = 0; r < _K; ++r) {
        const auto [e, k] = _segments[r];
        const int v = _instance.edges[e].from;
        if (k != 0) continue;
        for (int s = 0; s < _K; ++s) {
            const auto [f, kf] = _segments[s];
            if (kf == 0 and _instance.edges[e].to == _instance.edges[f].from)
                objective += _dist[v] * _D[r][s];
        }
    }
    add_minimization_objective(objective);
    objective.end();
}

void PathSorterFirstPass::set_distance_variable(int r, int s) {
    const string name = "D_" + to_string(r) + "_" + to_string(s);
    set_variable_name(_D[r][s], name);
}

void PathSorterFirstPass::calculate_deposit_distances() {
    _dist.assign(_instance.adj.size(), -1);
    if (_instance.deposit < 0 ||
        _instance.deposit >= static_cast<int>(_instance.adj.size()))
        return;

    std::queue<int> pending;
    _dist[_instance.deposit] = 0;
    pending.push(_instance.deposit);

    while (!pending.empty()) {
        const int u = pending.front();
        pending.pop();

        for (const auto& adjacent : _instance.adj[u]) {
            const int v = adjacent.first;
            if (_dist[v] != -1) continue;
            _dist[v] = _dist[u] + 1;
            pending.push(v);
        }
    }
}

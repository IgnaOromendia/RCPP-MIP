#include "../../lib/model/RCPPSolver.h"
#include "../../lib/constraints/PathConstraintSetter.h"
#include "../../lib/constraints/FlowConstraintSetter.h"
#include <stdexcept>
#include <cmath>
#include <limits>
#include <utility>
#include <algorithm>
#include <exception>

RCPPSolver::RCPPSolver(const SuperGraph& super_graph, int vehicles, ModelOptions options)
	: CPLEXSolver(), _options(options), _super_graph(super_graph) {
    _options.validate();
    if (vehicles <= 0 || vehicles == std::numeric_limits<int>::max())
        throw std::invalid_argument("Cantidad de vehiculos fuera de rango");
    if (_super_graph.deposit() < 0) throw std::invalid_argument("Supergrafo sin construir");
    for (const auto& arc : _super_graph.arcs()) {
        if (arc.zone < -1 || arc.zone > vehicles)
            throw std::invalid_argument("Zona del supergrafo fuera de rango");
    }
    _trucks = vehicles + 1; // Vehicle zero remains unused by the formulation.
	
	set_time_limit(300);
	set_emphasis(1);
}

void RCPPSolver::generate_constraints() {
	PathConstraintSetter path_constriant_setter(_super_graph, _trucks, _env, _model);
	set_path_constraints(path_constriant_setter);
	path_constriant_setter.set_deposit_arrival_constraint(_YKD);
	path_constriant_setter.set_deposit_departure_constraint(_YDK);

	FlowConstraintSetter flow_constraint_setter(_super_graph, _trucks, _env, _model);
	set_flow_constraints(flow_constraint_setter);
}

void RCPPSolver::invalidate_result() {
	_solve_result = {};
}

// Variables
void RCPPSolver::set_arc_variable(VariableMatrix& V, const SuperArc& arc, string var_name, int truck) {
	string name = var_name + "_" + to_string(arc.from + 1) + "_" + to_string(arc.to + 1) + "_" + to_string(truck);
	set_variable_name(V[arc.id][truck], name);
}

void RCPPSolver::set_variable_depo_in(VariableMatrix& V, const SuperArc& arc, string var_name, int truck) {
	string name = var_name + "_D_" + to_string(arc.to + 1) + "_" + to_string(truck);
	set_variable_name(V[arc.id][truck], name);
}

void RCPPSolver::set_variable_depo_out(VariableMatrix& V, const SuperArc& arc, string var_name, int truck) {
	string name = var_name + "_" + to_string(arc.from + 1) + "_D_" + to_string(truck);
	set_variable_name(V[arc.id][truck], name);
}

void RCPPSolver::generate_variables() {
	const int arc_amount = _super_graph.arcs_amount();

	// El eje ij fue satisfecho en el viaje p
	_X = create_varaible_matrix(arc_amount);

	// Cantidad de veces que el eje ij fue recorrido sin recoger en el viaje p
	_Y = create_varaible_matrix(arc_amount);

	// Flujo del eje ij en el viaje p
	_F = create_varaible_matrix(arc_amount);

	// Adyacentes al depósito
	_YDK = create_varaible_matrix(arc_amount);
	_FDK = create_varaible_matrix(arc_amount);
	_YKD = create_varaible_matrix(arc_amount);

	for (const SuperArc& arc: _super_graph.arcs()) {
		if (arc.edge_id == -2) {
			if (arc.from == _super_graph.deposit()) {
				_YDK[arc.id] = create_variable_array(_trucks, 0, deposit_traversal_upper_bound(), ILOINT);
				_FDK[arc.id] = create_variable_array(_trucks, 0, _options.capacity, ILOFLOAT);

				for(int p = 1; p < _trucks; p++) {
					set_variable_depo_in(_YDK, arc, "Y", p);
					set_variable_depo_in(_FDK, arc, "F", p);
				}

			} else {
				_YKD[arc.id] = create_variable_array(_trucks, 0, deposit_traversal_upper_bound(), ILOINT);
				for(int p = 1; p < _trucks; p++)
					set_variable_depo_out(_YKD, arc, "Y", p);
			}

			continue;
		}

		if (arc.requested) _X[arc.id] = create_variable_array(_trucks, 0, 1, ILOINT);
		_Y[arc.id] = create_variable_array(_trucks, 0, _options.max_traversals, ILOINT);
		_F[arc.id] = create_variable_array(_trucks, 0, _options.capacity, ILOFLOAT);
	

		for(int p = 1; p < _trucks; p++) {
			if (arc.requested) set_arc_variable(_X, arc, "X", p);
			set_arc_variable(_Y, arc, "Y", p);
			set_arc_variable(_F, arc, "F", p);	
		}

	}
}

IloNum RCPPSolver::deposit_traversal_upper_bound() const {
    return 1;
}

void RCPPSolver::set_path_constraints(PathConstraintSetter& setter) {
	setter.set_service_constraint(_X);
	setter.set_continuity_constraint(_X, _Y, _YDK, _YKD);
}

void RCPPSolver::set_flow_constraints(FlowConstraintSetter &setter) {
	setter.set_deposit_flow_constraint(_X, _FDK);
	setter.set_flow_conservation_constraint(_X, _F, _FDK);
	setter.set_flow_bounds_constraint(_X, _Y, _F, _FDK, _YDK, _options.capacity);
}

IloExpr RCPPSolver::distance_expression() {
	IloExpr distance = create_expression();

	for(int p = 1; p < _trucks; p++) {
		for (const SuperArc& arc: _super_graph.arcs()) {
			if (arc.edge_id == -2 || arc.is_crossing_neutral) continue;
			distance += arc.cost * _Y[arc.id][p];
			if (arc.requested and (arc.zone == p or arc.zone == -1))
				distance += arc.cost * _X[arc.id][p];
		}
	}
	return distance;
}

IloExpr RCPPSolver::crossing_expression() {
	IloExpr crossings = create_expression();
	for (int p = 1; p < _trucks; ++p) {
		for (const SuperArc& arc : _super_graph.arcs()) {
			if (arc.is_crossing_neutral)
				crossings += _Y[arc.id][p];
		}	
	}
	return crossings;
}

void RCPPSolver::set_objective() {
	IloExpr obj = distance_expression();
	add_minimization_objective(obj);
	obj.end();
}

void RCPPSolver::set_max_crossings(long long max_crossings) {
	if (_max_crossings.getImpl()) {
		_max_crossings.setUB(max_crossings);
	} else {
		IloExpr crossings = crossing_expression();
		IloRange range(_env, -IloInfinity, crossings, max_crossings, "max_crossings");
		crossings.end();
		_model.add(range);
		_max_crossings = range;
	}
	invalidate_result();
}

// Solve and capture the RCPP-specific solution.
SolveResult RCPPSolver::solve(double gapTolerance) {
	_solve_result = {};
	const CPLEXSolveResult cplex_result = CPLEXSolver::solve(gapTolerance);

	SolveResult result;
	result.status = cplex_result.status;
	result.relative_gap = cplex_result.relative_gap;
	if (cplex_result.has_solution) {
		result._solution = capture_solution();
		result.has_solution = true;
	}
	_solve_result = std::move(result);
	return _solve_result;
}

void RCPPSolver::add_warm_start(const SolveResult& result) {
	IloNumVarArray variables(_env);
	IloNumArray values;

	const auto release_arrays = [&] {
		if (values.getImpl()) values.end();
		variables.end();
	};

	const auto append = [&](const auto& arc, const VariableMatrix& matrix) {
		variables.add(matrix[arc.id][arc.vehicle]);
		values.add(arc.value);
	};

	try {
		values = IloNumArray(_env);
		const Solution& solution = result._solution;
		for (const auto& arc : solution.service) append(arc, _X);
		for (const auto& arc : solution.traversals) append(arc, _Y);
		for (const auto& arc : solution.flow) append(arc, _F);
		for (const auto& arc : solution.deposit_traversals) append(arc, arc.from == -1 ? _YDK : _YKD);
		for (const auto& arc : solution.deposit_flow) append(arc, _FDK);

		addWarmStart(variables, values);
	} catch (...) {
		release_arrays();
		throw;
	}
	release_arrays();
}

void RCPPSolver::fix_incumbent_3D_variables(const vector<ArcValue<long long>>& arcs, VariableMatrix& V, const edgeKeySet& free_edges, std::vector<VariableBounds>& original_bounds) {
	for (const ArcValue<long long>& value: arcs) {
		const SuperArc& arc = *_super_graph.super_arc_with_id(value.id);
		bool is_free = free_edges.count(EdgeKey(arc.from, arc.to)) != 0;
		
		if (!is_free && arc.pair != -1) {
			const SuperArc& reverse = *_super_graph.super_arc_with_id(arc.pair);
			is_free = free_edges.count(EdgeKey(reverse.from, reverse.to)) != 0;
		}

		if (is_free) continue;
		fix_and_save_bounds(V[value.id][value.vehicle], value.value, original_bounds);
	}
}

void RCPPSolver::fix_incumbent_depo_variables(const vector<ArcValue<long long>> &arcs, VariableMatrix &VD, VariableMatrix &DV, const edgeKeySet &free_edges, std::vector<VariableBounds> &original_bounds) {
	for (const ArcValue<long long>& arc: arcs) {
		if (free_edges.count(EdgeKey(arc.from, arc.to)) != 0) continue;
		// En Solution, el depósito se representa con -1.
		IloNumVar variable = arc.from == -1 ? DV[arc.id][arc.vehicle] : VD[arc.id][arc.vehicle];
		fix_and_save_bounds(variable, arc.value, original_bounds);
	}
}

SolveResult RCPPSolver::solve_neighborhood(const Solution &incumbent, const edgeKeySet &free_edges, double gapTolerance) {
	_solve_result = SolveResult();

	vector<VariableBounds> original_bounds;
	SolveResult candidate;
	std::exception_ptr failure;

	try {
		fix_incumbent_3D_variables(incumbent.service, _X, free_edges, original_bounds);
		fix_incumbent_3D_variables(incumbent.traversals, _Y, free_edges, original_bounds);
		fix_incumbent_depo_variables(incumbent.deposit_traversals, _YKD, _YDK, free_edges, original_bounds);
		candidate = solve(gapTolerance);
	} catch (...) {
		failure = std::current_exception();
	}

	_solve_result = SolveResult();
	restore_bounds(original_bounds);

	if (failure) std::rethrow_exception(failure);
	return candidate;
}

// Solution
bool RCPPSolver::is_feasible() const {
	return _solve_result.has_solution;
}

// Read all Concert values while the solution is available, before any output I/O.
Solution RCPPSolver::capture_solution() const {
    Solution solution;
    solution.objective = get_objective_value();
    for (int p = 1; p < _trucks; ++p) {
        for (const auto& arc : _super_graph.arcs()) {
            if (arc.requested) {
                solution.service.push_back({arc.id, arc.from, arc.to, p, std::llround(get_value(_X[arc.id][p]))});
            }
            if (arc.edge_id == -2) continue;
            solution.traversals.push_back({arc.id, arc.from, arc.to, p, std::llround(get_value(_Y[arc.id][p]))});
            solution.flow.push_back({arc.id, arc.from, arc.to, p, get_value(_F[arc.id][p])});
        }
        for (const auto* arc : _super_graph.super_arcs_adj_depo_node()) {
            solution.deposit_traversals.push_back({arc->id, -1, arc->to, p, std::llround(get_value(_YDK[arc->id][p]))});
            solution.deposit_flow.push_back({arc->id, -1, arc->to, p, get_value(_FDK[arc->id][p])});
        }
        for (const auto* arc : _super_graph.super_arcs_adj_node_depo()) {
            solution.deposit_traversals.push_back({arc->id, arc->from, -1, p, std::llround(get_value(_YKD[arc->id][p]))});
        }
    }
    return solution;
}

#include <CPLEXSolver.h>
#include <iostream>
#include <stdexcept>

CPLEXSolver::CPLEXSolver(): _environment(), _env(_environment.get()), _model(_env), _solver(_env) {
    _solver.setOut(_env.getNullStream());
}

void CPLEXSolver::set_emphasis(int value) {
    _solver.setParam(IloCplex::Param::Emphasis::MIP, value);
}

void CPLEXSolver::set_time_limit(double limit) {
    _solver.setParam(IloCplex::Param::TimeLimit, limit);
}

void CPLEXSolver::generate_MIP() {
    invalidate_result();
    generate_variables();
    generate_constraints();
    set_objective();
    ensure_model_extracted();
    generate_warm_start();
}

CPLEXSolveResult CPLEXSolver::solve(double gapTolerance) {
    set_gap_tolerance(gapTolerance);
    ensure_model_extracted();

    CPLEXSolveResult result;
    const bool found_solution = _solver.solve();
    result.status = _solver.getStatus();
    result.has_solution = found_solution &&
        (result.status == IloAlgorithm::Feasible ||
         result.status == IloAlgorithm::Optimal);
    if (result.has_solution) {
        result.relative_gap = _solver.getMIPRelativeGap();
    } else {
        const auto cplex_status = _solver.getCplexStatus();
        if (cplex_status == IloCplex::AbortTimeLim || cplex_status == IloCplex::AbortDetTimeLim) {
            std::cerr << "Error de CPLEX: se alcanzo el limite de tiempo sin encontrar "
                         "una solucion factible (" << cplex_status << ").\n";
        }
    }
    return result;
}

void CPLEXSolver::set_gap_tolerance(double gapTolerance) {
    _solver.setParam(IloCplex::EpGap, gapTolerance);
}

IloNumVarArray CPLEXSolver::create_variable_array(IloInt size, IloNum lb, IloNum ub, IloNumVar::Type type) {
    return IloNumVarArray(_env, size, lb, ub, type);
}

VariableMatrix CPLEXSolver::create_varaible_matrix(IloInt size) {
    return VariableMatrix(_env, size);
}

void CPLEXSolver::set_variable_name(IloNumVar variable, const std::string& name) {
    variable.setName(name.c_str());
}

std::pair<IloNum, IloNum> CPLEXSolver::get_variable_bounds(IloNumVar variable) const {
    return {variable.getLB(), variable.getUB()};
}

void CPLEXSolver::set_variable_bounds(IloNumVar variable, IloNum lb, IloNum ub) {
    variable.setBounds(lb, ub);
}

void CPLEXSolver::fix_variable(IloNumVar variable, IloNum value) {
    set_variable_bounds(variable, value, value);
}

void CPLEXSolver::fix_and_save_bounds(IloNumVar variable, IloNum value, std::vector<VariableBounds>& original_bounds) {
    const auto bounds = get_variable_bounds(variable);
    original_bounds.push_back({variable, bounds.first, bounds.second});
    fix_variable(variable, value);
}

void CPLEXSolver::restore_bounds(const std::vector<VariableBounds>& original_bounds) {
    for (const auto& bounds : original_bounds)
        set_variable_bounds(bounds.variable, bounds.lower, bounds.upper);
}

IloExpr CPLEXSolver::create_expression() {
    return IloExpr(_env);
}

void CPLEXSolver::add_constraint(IloNum lhs, IloExpr& expression, IloNum rhs, const std::string& name) {
    if (not expression.getLinearIterator().ok()) return;
    _model.add(IloRange(_env, lhs, expression, rhs, name.c_str()));
}

void CPLEXSolver::add_minimization_objective(const IloExpr& expression) {
    _model.add(IloMinimize(_env, expression));
}

void CPLEXSolver::addWarmStart(const IloNumVarArray& variables,
                               const IloNumArray& values,
                               const std::string& name) {
    if (variables.getSize() != values.getSize())
        throw std::invalid_argument(
            "El warm start debe tener igual cantidad de variables y valores");
    ensure_model_extracted();
    _solver.addMIPStart(
        variables, values, IloCplex::MIPStartCheckFeas, name.c_str());
}

void CPLEXSolver::ensure_model_extracted() {
    if (_model_extracted) return;
    _solver.extract(_model);
    _model_extracted = true;
}

IloAlgorithm::Status CPLEXSolver::get_status() const {
    return _solver.getStatus();
}

IloNum CPLEXSolver::get_value(IloNumVar variable) const {
    return _solver.getValue(variable);
}

IloNum CPLEXSolver::get_objective_value() const {
    return _solver.getObjValue();
}

int CPLEXSolver::get_mip_start_count() const {
    return _solver.getNMIPStarts();
}

std::string CPLEXSolver::get_mip_start_name(int index) {
    const char* name = _solver.getMIPStartName(index);
    return name ? name : "";
}

void CPLEXSolver::invalidate_result() {}

void CPLEXSolver::generate_variables() {}

void CPLEXSolver::generate_constraints() {}

void CPLEXSolver::generate_warm_start() {}

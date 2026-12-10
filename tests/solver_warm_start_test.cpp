#include "TestInstance.h"
#include "lib/model/RCPPSolver.h"
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {

void check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

}

struct RCPPSolverTestAccess {
    static void check_warm_start(RCPPSolver& solver, const SolveResult& source) {
        const Solution snapshot = source.extract_solution();
        IloNumVarArray variables(solver._env);
        std::vector<IloNum> expected_values;
        std::vector<std::pair<IloNum, IloNum>> original_bounds;
        const auto expect = [&](const auto& arc, const VariableMatrix& matrix) {
            const IloNumVar variable = matrix[arc.id][arc.vehicle];
            variables.add(variable);
            expected_values.push_back(arc.value);
            original_bounds.push_back(solver.get_variable_bounds(variable));
        };
        for (const auto& arc : snapshot.service) expect(arc, solver._X);
        for (const auto& arc : snapshot.traversals) expect(arc, solver._Y);
        for (const auto& arc : snapshot.flow) expect(arc, solver._F);
        for (const auto& arc : snapshot.deposit_traversals)
            expect(arc, arc.from == -1 ? solver._YDK : solver._YKD);
        for (const auto& arc : snapshot.deposit_flow) expect(arc, solver._FDK);

        check(solver.get_mip_start_count() == 0, "Fresh destination already has a MIP start");
        solver.add_warm_start(source);
        check(solver.get_mip_start_count() == 1, "Expected one registered MIP start");

        IloNumArray values(solver._env, variables.getSize());
        IloBoolArray is_set(solver._env, variables.getSize());
        check(solver._solver.getMIPStart(0, variables, values, is_set) == IloCplex::MIPStartCheckFeas,
              "Expected CPLEX to check the feasibility of the complete MIP start");
        for (IloInt i = 0; i < variables.getSize(); ++i) {
            const std::string name = variables[i].getName();
            check(is_set[i], "Missing MIP start value for " + name);
            check(std::abs(values[i] - expected_values[i]) < 1e-9, "Wrong MIP start value for " + name);
            check(solver.get_variable_bounds(variables[i]) == original_bounds[i],
                  "Adding the MIP start changed bounds for " + name);
        }
        is_set.end();
        values.end();
        variables.end();
    }
};

int main() {
    try {
        // A vehicle must serve the first arc and deadhead on the other two.
        // The second vehicle can stay idle. Load is fractional on the way to service.
        Instance instance;
        instance.nodes = 3;
        instance.vehicles = 2;
        instance.deposit_nodes = {0};
        instance.arcs = {{0, 1, -1, 7, 0.25}, {1, 2, 0, 2, 0}, {2, 0, 0, 3, 0}};
        const auto super_graph = test_super_graph(instance);
        const ModelOptions options{0.25, 1};
        const auto solve_source = [&] {
            RCPPSolver source(super_graph, instance.vehicles, options);
            source.generate_MIP();
            return source.solve(0);
        };
        const SolveResult source = solve_source();
        check(source.has_solution && std::abs(source.get_obj_value() - 12) < 1e-6,
              "Expected the source route to have cost 7 + 2 + 3");

        RCPPSolver destination(super_graph, instance.vehicles, options);
        destination.generate_MIP();
        RCPPSolverTestAccess::check_warm_start(destination, source);
        const SolveResult result = destination.solve(0);
        check(result.has_solution && result.status == IloAlgorithm::Optimal &&
                  std::abs(result.get_obj_value() - 12) < 1e-6,
              "Expected the destination to solve to the known optimum of 12");
        return 0;
    } catch (const IloException& error) {
        std::cerr << error << '\n';
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
    }
    return 1;
}

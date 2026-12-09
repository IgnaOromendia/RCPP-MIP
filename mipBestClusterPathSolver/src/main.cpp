#include <io/BestClusterPathInstanceReader.h>
#include <io/BestClusterPathSolutionWriter.h>
#include <graph/NeutralExpandedGraph.h>
#include <graph/SuperGraph.h>
#include <model/BestClusterPathSolver.h>
#include <model/ClusterRCPPSolver.h>
#include <model/ClusterSolutionMerger.h>
#include <model/ClusterSubProblemBuilder.h>
#include <model/SubtourBreaker.h>
#include <ilcplex/ilocplex.h>
#include <chrono>
#include <exception>
#include <iomanip>
#include <iostream>
#include <sstream>

int main(int argc, char** argv) {
    const auto start = std::chrono::steady_clock::now();
    BestClusterPathSummary summary;
    int exit_code = 0;
    constexpr double relative_gap = 0.01;

    try {
        const auto input = BestClusterPathInstanceReader::read(argc, argv, std::cerr);
        if (!input) return 1;

        const NeutralExpandedGraph graph(input->instance);
        const SuperGraph super_graph(graph, graph.get_turns(), graph.get_illegal_turns(), graph.get_illegal_ext_turns());

        // Minimze cluster crossings
        BestClusterPathSolver solver(super_graph, graph.get_neutral_edges());
        solver.generate_MIP();
        const SolveResult global_result = solver.solve(relative_gap);

        if (!global_result.has_solution) {
            std::cerr << "No se encontro solucion.\n";
            return global_result.status == IloAlgorithm::Error ? 1 : 2;
        }

        summary.global_gap = global_result.relative_gap;
        const SubtourBreaker subtour_breaker(super_graph, graph, global_result.extract_solution(), solver.get_neutral_arc_ids());
        const Solution& global_solution = subtour_breaker.get_solution();
        summary.crossings = global_solution.objective;

        ClusterSubProblemBuilder subproblem_builder(graph, super_graph, global_solution, subtour_breaker.get_connections());
        const vector<ClusterProblem> subproblems = subproblem_builder.get_subproblems();

        ClusterSolutionMerger solution_merger(super_graph, graph, subproblems);

        summary.optimal = global_result.status == IloAlgorithm::Optimal && !subtour_breaker.was_repaired() && !subproblem_builder.services_reassigned();

        for (const auto& problem : subproblems) {
            if (problem.boundary.optimized_visit_count() == 0) {
                solution_merger.add_solution({});
                continue;
            }

            const auto cluster_start = std::chrono::steady_clock::now();
            ClusterRCPPSolver cluster_solver(*problem.super_graph, problem.boundary, problem.mapping.local_to_global_node);

            cluster_solver.generate_MIP();
            const SolveResult cluster_result = cluster_solver.solve(relative_gap);
            const auto cluster_elapsed = std::chrono::steady_clock::now() - cluster_start;
            std::ostringstream cluster_ms;
            cluster_ms << std::fixed << std::setprecision(3)
                       << std::chrono::duration<double, std::milli>(cluster_elapsed).count();

            const bool cluster_optimal = cluster_result.has_solution && cluster_result.status == IloAlgorithm::Optimal;
            std::cout << "Cluster " << problem.cluster
                      << ": solucion=" << std::boolalpha << cluster_result.has_solution
                      << " optimo=" << cluster_optimal
                      << " tiempo_ms=" << cluster_ms.str() << '\n';

            if (!cluster_result.has_solution) {
                std::cerr << "No se encontro solucion para el cluster" << problem.cluster << ".\n";
                return 2;
            }

            summary.optimal = summary.optimal && cluster_optimal;
            solution_merger.add_solution(cluster_result.extract_solution());
        }

        const auto merged = solution_merger.build_solution();

        const BestClusterPathSolutionWriter writer(graph, super_graph);
        summary.distance = writer.write(*input, merged, summary.crossings);
    } catch (const IloException& error) {
        std::cerr << "Error de CPLEX: " << error << '\n';
        exit_code = 1;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << '\n';
        exit_code = 1;
    }

    const auto elapsed = std::chrono::steady_clock::now() - start;
    BestClusterPathSolutionWriter::write_summary(summary, std::chrono::duration<double, std::milli>(elapsed).count());
    return exit_code;
}

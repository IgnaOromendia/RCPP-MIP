#include <io/MultiObjectiveInputReader.h>
#include <io/MultiObjectiveSolutionWriter.h>
#include <graph/SuperGraph.h>
#include <graph/NeutralExpandedGraph.h>
#include <model/RCPPSolver.h>
#include <model/BestClusterPathSolver.h>
#include <exception>
#include <iostream>

namespace {
int report_no_solution(const SolveResult& result, int stage, const char* objective) {
    std::cerr << "Error: etapa " << stage << " (" << objective
              << "): no hay una solucion factible disponible (estado: " << result.status << ").\n";
    return result.status == IloAlgorithm::Error ? 1 : 2;
}
}

int main(int argc, char** argv) try {
    const MultiObjectiveInputReader reader;
    const auto input = reader.read(argc, argv);
    if (!input) return 1;

    const NeutralExpandedGraph graph(input->instance);
    const SuperGraph super_graph(graph, graph.get_turns(), graph.get_illegal_turns(), graph.get_illegal_ext_turns());

    RCPPSolver distance_solver(super_graph, input->instance.vehicles);
    distance_solver.generate_MIP();

    BestClusterPathSolver crossings_solver(super_graph, graph.get_neutral_edges());
    crossings_solver.generate_MIP();

    SolveResult result;
    if (input->order) {
        result = distance_solver.solve(0.01);
        if (!result.has_solution) return report_no_solution(result, 1, "distancia");

        const double min_distance = result.get_obj_value();
        std::cout << "Distance: " << min_distance << std::endl;

        crossings_solver.add_warm_start(result);
        crossings_solver.set_max_distance(min_distance * (1 + input->percent));
        result = crossings_solver.solve(0.01);
    } else {
        result = crossings_solver.solve(0.01);
        if (!result.has_solution) return report_no_solution(result, 1, "cruces");

        const double min_crosses = result.get_obj_value();
        std::cout << "Crosses: " << min_crosses << std::endl;

        distance_solver.add_warm_start(result);
        distance_solver.set_max_crossings(min_crosses * (1 + input->percent));
        result = distance_solver.solve(0.01);
    }

    if (!result.has_solution) {
        return report_no_solution(result, 2, input->order ? "cruces" : "distancia");
    }

    const MultiObjectiveSolutionWriter writer(graph, super_graph);
    return writer.write(result, input->instance.nodes, input->output_path, input->route_output_path);
} catch (const IloException& error) {
    std::cerr << "Error de CPLEX: " << error << '\n';
    return 1;
} catch (const std::exception& error) {
    std::cerr << "Error: " << error.what() << '\n';
    return 1;
}

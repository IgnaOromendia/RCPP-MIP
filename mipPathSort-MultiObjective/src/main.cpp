#include <io/MultiObjectiveInputReader.h>
#include <io/MultiObjectiveSolutionWriter.h>
#include <graph/SuperGraph.h>
#include <graph/NeutralExpandedGraph.h>
#include <model/RCPPSolver.h>
#include <model/BestClusterPathSolver.h>

int main(int argc, char** argv) {
    const MultiObjectiveInputReader reader;
    const auto input = reader.read(argc, argv);
    if (!input) return 1;

    const NeutralExpandedGraph graph(input->instance);
    const SuperGraph super_graph(graph, graph.get_turns(), graph.get_illegal_turns(), graph.get_illegal_ext_turns());

    RCPPSolver distnace_solver(super_graph, input->instance.vehicles);
    distnace_solver.generate_MIP();

    BestClusterPathSolver crossings_solver(super_graph, graph.get_neutral_edges());
    crossings_solver.generate_MIP();

    SolveResult result;

    if (input->order) {
        result = distnace_solver.solve(0.01);
        double min_distance = result.get_obj_value();
        crossings_solver.set_max_distance(min_distance * (1 + input->percent));
        result = crossings_solver.solve(0.01);
    } else {
        result = crossings_solver.solve(0.01);
        double min_crosses = result.get_obj_value();
        distnace_solver.set_max_crossings(min_crosses * (1 + input->percent));
        result = distnace_solver.solve(0.01);
    }

    const MultiObjectiveSolutionWriter writer(graph, super_graph);
    return writer.write(result, input->instance.nodes, input->output_path, input->route_output_path);
}

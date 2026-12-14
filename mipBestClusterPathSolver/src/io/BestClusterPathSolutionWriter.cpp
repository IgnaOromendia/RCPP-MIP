#include <io/BestClusterPathSolutionWriter.h>
#include <io/BestClusterPathInstanceReader.h>
#include <io/SolutionWriter.h>
#include <graph/Graph.h>
#include <graph/NeutralExpandedGraph.h>
#include <graph/SuperGraph.h>
#include <model/ClusterSolutionMerger.h>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <sstream>
#include <stdexcept>

namespace {
void audit_route(const NeutralExpandedGraph& graph, const SuperGraph& super_graph,
                 const vector<ClusterSolutionArc>& circuit, long long expected_crossings) {
    long long crossings = 0;
    int previous_cluster = 0;
    int pending_crossings = 0;
    for (const auto& step : circuit) {
        const auto& arc = *super_graph.super_arc_with_id(step.id);
        if (step.kind == SolutionArcKind::Deposit) {
            previous_cluster = 0;
            continue;
        }
        if (arc.is_crossing_neutral) {
            ++pending_crossings;
            ++crossings;
            continue;
        }
        if (arc.edge_id < 0) continue;

        const int cluster = graph.edge_cluster(arc.edge_id);
        if (graph.has_shared_streets() &&
            pending_crossings != (previous_cluster != 0 && previous_cluster != cluster))
            throw invalid_argument("El circuito no conserva las transiciones entre barrios");
        pending_crossings = 0;
        previous_cluster = cluster;
    }
    if (crossings != expected_crossings || pending_crossings != 0)
        throw invalid_argument("El circuito fusionado no conserva el conteo de cruces");
}

string serialize_route(const NeutralExpandedGraph& graph, const SuperGraph& super_graph,
                       const vector<ClusterSolutionArc>& circuit) {
    ostringstream csv;
    csv << "vehiculo,orden,nodo_origen,nodo_destino,cluster,cluster_efectivo,arista,servicio\n";
    for (size_t index = 0; index < circuit.size(); ++index) {
        const auto& step = circuit[index];
        if (step.kind == SolutionArcKind::Deposit) continue;
        const auto& arc = *super_graph.super_arc_with_id(step.id);
        if (arc.is_crossing_neutral || arc.edge_id < 0) continue;
        const int from = graph.original_node_id(super_graph.original_node(arc.from));
        const int to = graph.original_node_id(super_graph.original_node(arc.to));
        csv << "1," << index + 1 << ',' << from + 1 << ',' << to + 1 << ','
            << graph.physical_cluster(arc.edge_id) << ',' << graph.edge_cluster(arc.edge_id) << ','
            << graph.original_edge_id(arc.edge_id) + 1 << ','
            << (step.kind == SolutionArcKind::Service) << '\n';
    }
    return csv.str();
}
}

double BestClusterPathSolutionWriter::write(
    const BestClusterPathInput& input, const ClusterMergeResult& merged, long long crossings) const {
    const auto& [instance, output_path, sorter_output_path, route_output_path] = input;
    const auto& [merged_solution, circuit] = merged;
    audit_route(graph, super_graph, circuit, crossings);
    const string route = route_output_path.empty() ? string{} :
        serialize_route(graph, super_graph, circuit);
    const GraphSolution expanded_graph_solution = super_graph.to_graph_solution(merged_solution);
    const GraphSolution contracted_solution = graph.contract_solution(expanded_graph_solution);

    const filesystem::path output = SolutionWriter::write_output(
        contracted_solution,
        instance.nodes,
        filesystem::path(output_path),
        "min_cluster_path");

    if (!sorter_output_path.empty()) {
        if (filesystem::absolute(sorter_output_path).lexically_normal() ==
            filesystem::absolute(output).lexically_normal())
            throw invalid_argument("--sorter-output debe ser distinto de --output");
        const Graph original_graph(instance);
        const SuperGraph original_super(
            original_graph, instance.turns, instance.illegal_turns);
        const Solution sorter_solution = graph.contract_solution(
            merged_solution, super_graph, original_super);
        SolutionWriter::write_output(sorter_solution, instance.nodes, sorter_output_path);
        cout << "Solucion para ordenar guardada en " << sorter_output_path << '\n';
    }

    if (!route_output_path.empty()) {
        ofstream route_file(route_output_path);
        route_file << route;
        if (!route_file) throw runtime_error("Error al escribir " + route_output_path);
    }

    cout << "Cambios entre clusters: " << crossings << '\n'
         << "Distancia optimizada: " << contracted_solution.objective << '\n'
         << "Solucion guardada en " << output.string() << '\n';
    return contracted_solution.objective;
}

void BestClusterPathSolutionWriter::write_summary(
    const BestClusterPathSummary& summary, double elapsed_ms) {
    const bool has_solution = summary.distance >= 0;
    const bool optimal = has_solution && summary.optimal;
    cout << fixed << setprecision(3)
         << "Tiempo_ms: " << elapsed_ms << '\n'
         << boolalpha << "Optimo: " << optimal << '\n'
         << "BEST_CLUSTER_PATH_RESULT elapsed_ms=" << elapsed_ms
         << " has_solution=" << has_solution
         << " optimal=" << optimal
         << " objective=";
    if (summary.crossings >= 0)
        cout << summary.crossings << " crossings=" << summary.crossings;
    else
        cout << "NA crossings=NA";
    cout << setprecision(17) << " distance=";
    if (has_solution)
        cout << summary.distance;
    else
        cout << "NA";
    cout << " global_gap=";
    if (summary.global_gap >= 0)
        cout << summary.global_gap;
    else
        cout << "NA";
    cout << '\n';
}

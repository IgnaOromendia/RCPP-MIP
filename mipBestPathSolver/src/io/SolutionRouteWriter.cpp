#include <io/SolutionWriter.h>
#include <graph/NeutralExpandedGraph.h>
#include <graph/SuperGraph.h>
#include <model/SolutionEulerCircuit.h>

void SolutionWriter::write_route(std::ostream& output, const NeutralExpandedGraph& graph,
                                 const SuperGraph& super_graph,
                                 const std::vector<ClusterSolutionArc>& circuit) {
    output << segment_columns << ",cluster,cluster_efectivo,arista,servicio\n";
    for (std::size_t index = 0; index < circuit.size(); ++index) {
        const auto& step = circuit[index];
        if (step.kind == SolutionArcKind::Deposit) continue;
        const auto& arc = *super_graph.super_arc_with_id(step.id);
        if (arc.edge_id < 0 || arc.is_crossing_neutral) continue;

        const int from = graph.original_node_id(super_graph.original_node(arc.from));
        const int to = graph.original_node_id(super_graph.original_node(arc.to));
        write_segment_prefix(output, 1, index + 1, from, to);
        output << ',' << graph.physical_cluster(arc.edge_id) << ',' << graph.edge_cluster(arc.edge_id)
               << ',' << graph.original_edge_id(arc.edge_id) + 1
               << ',' << (step.kind == SolutionArcKind::Service) << '\n';
    }
}

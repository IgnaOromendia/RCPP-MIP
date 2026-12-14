#include <graph/Graph.h>
#include <model/ClusterSubProblemBuilder.h>
#include <model/Instance.h>
#include <algorithm>
#include <set>
#include <stdexcept>
#include <tuple>

// Una arista fisica queda identificada por el registro original y por la
// orientacion de sus extremos. El registro por si solo no distingue las dos
// orientaciones generadas para una arista no dirigida.
using PhysicalArcKey = tuple<int, int, int>;

ClusterSubProblemBuilder::ClusterSubProblemBuilder(
        const NeutralExpandedGraph& instance,
        const SuperGraph& global_super_graph,
        const Solution& global_solution,
        const vector<ProvisionalConnection>& connections)
    : ClusterSubProblemBuilder(instance, global_super_graph,
          ClusterBoundaryExtractor(global_super_graph, instance, global_solution, connections)
              .get_boundaries()) {}

// testing
ClusterSubProblemBuilder::ClusterSubProblemBuilder(
        const NeutralExpandedGraph& instance,
        const SuperGraph& global_super_graph,
        map<int, ClusterBoundary> boundaries)
    : _expanded_graph(instance),
      _global_super_graph(global_super_graph),
      _boundaries(std::move(boundaries)) {}

vector<ClusterProblem> ClusterSubProblemBuilder::get_subproblems() {
    // Los subproblemas se crean a partir de las fronteras efectivamente usadas
    // por la solucion global. Cada frontera corresponde a un cluster que debe
    // resolverse de forma independiente.
    service_assignments();

    // Estos indices permiten traducir luego los IDs creados por cada
    // SuperGraph local a los IDs equivalentes del SuperGraph global.
    map<PhysicalArcKey, int> global_physical_arcs;
    map<EdgeKey, int> global_turns;
    for (const SuperArc& arc : _global_super_graph.arcs()) {
        if (arc.edge_id == -1)
            global_turns.emplace(EdgeKey(arc.from, arc.to), arc.id);
        if (arc.edge_id >= 0 and not arc.is_crossing_neutral) {
            int from = _global_super_graph.original_node(arc.from);
            int to = _global_super_graph.original_node(arc.to);
            global_physical_arcs.emplace(PhysicalArcKey(arc.edge_id, from, to), arc.id);
        }
    }

    map<int, vector<int>> global_edges_by_cluster;
    auto collect_records = [&](const vector<int>& ids) {
        for (int id : ids) {
            const int cluster = _expanded_graph.edge_cluster(id);
            if (cluster != 0 && _boundaries.count(cluster))
                global_edges_by_cluster[cluster].push_back(id);
        }
    };
    // Los IDs de Graph siguen el orden de registros: aristas y luego arcos.
    collect_records(_expanded_graph.expanded_edge_ids());
    collect_records(_expanded_graph.expanded_arc_ids());

    vector<ClusterProblem> problems;
    problems.reserve(_boundaries.size());
    for (const auto& [cluster, boundary] : _boundaries) {
        ClusterProblem& problem = problems.emplace_back(cluster, boundary);

        map<int, int> local_vehicle_by_global_edge;
        set<int> deposit_nodes;
        int local_vehicle = 0;

        for (const ClusterVisit& visit : boundary.visits) {
            if (visit.is_passthrough()) continue;
            ++local_vehicle;
            deposit_nodes.insert(visit.entry.global_node);
            deposit_nodes.insert(visit.exit.global_node);
            for (int edge_id : visit.service_edge_ids)
                local_vehicle_by_global_edge[edge_id] = local_vehicle;
        }

        Instance instance;
        instance.vehicles = max(1, local_vehicle);
        instance.nodes = _expanded_graph.nodes_amount();
        instance.turns = _expanded_graph.get_turns();
        instance.illegal_turns = _expanded_graph.get_illegal_turns();
        instance.deposit_nodes.assign(deposit_nodes.begin(), deposit_nodes.end());

        const auto& global_edge_ids = global_edges_by_cluster[cluster];
        for (int id : global_edge_ids) {
            const Edge& edge = *_expanded_graph.edge_with_id(id);
            const auto service = local_vehicle_by_global_edge.find(id);
            const int zone = service == local_vehicle_by_global_edge.end() ? 0 : service->second;
            auto& records = edge.is_bidirectional ? instance.edges : instance.arcs;
            records.push_back({edge.from, edge.to, zone, edge.cost, zone == 0 ? 0 : edge.demand});
        }

        const Graph local_graph(instance);
        problem.super_graph = make_unique<SuperGraph>(
            local_graph, instance.turns, instance.illegal_turns);

        // Mapear los arcos físicos locales.
        for (const SuperArc& arc : problem.super_graph->arcs()) {
            if (arc.edge_id < 0) continue;

            const int global_edge_id = global_edge_ids.at(arc.edge_id);
            const int from = problem.super_graph->original_node(arc.from);
            const int to = problem.super_graph->original_node(arc.to);

            const int global_arc_id = global_physical_arcs.at(PhysicalArcKey(global_edge_id, from, to));
            const SuperArc& global_arc = *_global_super_graph.super_arc_with_id(global_arc_id);

            problem.add_mapping(arc, global_arc);
        }

        // Mapear los giros internos.
        for (const SuperArc& arc : problem.super_graph->arcs()) {
            if (arc.edge_id != -1) continue;

            int from = problem.mapping.local_to_global_node.at(arc.from);
            int to = problem.mapping.local_to_global_node.at(arc.to);

            problem.mapping.local_to_global_arc[arc.id] = global_turns.at(EdgeKey(from, to));
        }
    }

    return problems;
}

// Find required originals missing from the circuit before assigning local vehicles.
// A shared service is fixed to the expanded record chosen by the global circuit.
void ClusterSubProblemBuilder::service_assignments() {
    set<int> served_originals;
    for (const auto& [cluster, boundary] : _boundaries)
        for (const auto& visit : boundary.visits)
            for (int id : visit.service_edge_ids)
                if (!served_originals.insert(_expanded_graph.original_edge_id(id)).second)
                    throw invalid_argument("Un servicio global pertenece a mas de una visita");

    for (const Edge* edge : _expanded_graph.requested()) {
        const int cluster = _expanded_graph.edge_cluster(edge->id);
        if (served_originals.count(edge->id)) continue;
        if (_expanded_graph.physical_cluster(edge->id) == -1)
            throw invalid_argument("Falta el servicio global de un tramo compartido");
        auto found = _boundaries.find(cluster);
        if (found == _boundaries.end() || found->second.visits.empty())
            throw invalid_argument("El registro requerido " + to_string(edge->id) +
                " no tiene visita compatible en el cluster " + to_string(cluster));
        auto& visit = found->second.visits.front();
        visit.service_edge_ids.push_back(edge->id);
        visit.passthrough = false;
        visit.passthrough_arc_ids.clear();
        _services_reassigned = true;
    }
}

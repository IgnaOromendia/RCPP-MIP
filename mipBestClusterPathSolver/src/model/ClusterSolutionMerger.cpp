#include <model/ClusterSolutionMerger.h>
#include <stdexcept>
#include <utility>

namespace {
// Recupera el ID del SuperArc global dirigido que une dos nodos virtuales. Los
// conectores necesarios para recomponer la ruta deben existir en el supergrafo;
// su ausencia indica una inconsistencia entre el grafo global y el subproblema.
int find_arc(const map<EdgeKey, int>& arcs, int from, int to) {
    const auto found = arcs.find({from, to});
    if (found == arcs.end())
        throw invalid_argument("No existe el conector global requerido");
    return found->second;
}
}

ClusterSolutionMerger::ClusterSolutionMerger(
        const SuperGraph& global_super_graph,
        const NeutralExpandedGraph& instance,
        const vector<ClusterProblem>& problems)
        : global_super_graph(global_super_graph), instance(instance), problems(problems) {
    for (const SuperArc* arc : global_super_graph.super_arcs_adj_depo_node())
        deposit_arc_by_edge.emplace(EdgeKey(arc->from, arc->to), arc->id);
    for (const SuperArc* arc : global_super_graph.super_arcs_adj_node_depo())
        deposit_arc_by_edge.emplace(EdgeKey(arc->from, arc->to), arc->id);
}

ClusterMergeResult ClusterSolutionMerger::build_solution() {
    add_values_from_local_solution();
    add_values_from_boundary_connectors();
    add_values_from_neutral_in_out();

    ClusterMergeResult result{merge(), {}};
    validate_service();
    result.circuit = SolutionEulerCircuit(global_super_graph.nodes_amount(), result.solution).circuit();
    return result;
}

Solution ClusterSolutionMerger::merge() const {
    // Materializa los mapas acumulados en el formato vectorial de Solution.
    // Todos los vehiculos logicos locales se exportan como vehiculo global 1.
    Solution merged;

    for (const auto& [arc_id, value] : service_value_map) {
        const SuperArc& arc = *global_super_graph.super_arc_with_id(arc_id);
        merged.service.emplace_back(arc, value);
        merged.objective += arc.cost * value;
    }

    for (const auto& [arc_id, value] : traversals_value_map) {
        const SuperArc& arc = *global_super_graph.super_arc_with_id(arc_id);
        merged.traversals.emplace_back(arc, value);

        // Solo los recorridos sobre registros fisicos de clusters positivos
        // aportan costo. Se excluyen giros, conectores de deposito y
        // neutral_in_out sinteticas.
        if (arc.edge_id >= 0 and instance.edge_cluster(arc.edge_id) > 0)
            merged.objective += arc.cost * value;
    }

    // Solution representa el extremo deposito con -1 aunque el SuperArc global
    // utilice internamente el ID del nodo virtual del deposito.
    for (const auto& [arc_id, value] : deposit_value_map) {
        const SuperArc& arc = *global_super_graph.super_arc_with_id(arc_id);
        merged.deposit_traversals.push_back({
            arc.id,
            arc.from == global_super_graph.deposit() ? -1 : arc.from,
            arc.to == global_super_graph.deposit() ? -1 : arc.to,
            1,
            value,
        });
    }
    return merged;
}

void ClusterSolutionMerger::validate_service() const {
    // Acumula el servicio por registro de la instancia original. Las dos
    // orientaciones de una arista no dirigida comparten edge_id y por eso se
    // validan conjuntamente.
    map<int, long long> service_by_record;
    for (const auto& [arc_id, value] : service_value_map) {
        const SuperArc& arc = *global_super_graph.super_arc_with_id(arc_id);
        service_by_record[instance.original_edge_id(arc.edge_id)] += value;
    }

    // Comprueba que cada registro requerido se haya servido una vez. Graph
    // conserva los IDs globales aunque haya conectores de deposito intercalados.
    for (const Edge* edge : instance.requested())
        if (service_by_record[edge->id] != 1)
            throw invalid_argument(
                "La solucion combinada no conserva todos los servicios");
}

void ClusterSolutionMerger::add_solution(Solution sol) {
    cluster_solutions.push_back(std::move(sol));
}

// Incorpora el servicio y los recorridos internos de cada cluster.
void ClusterSolutionMerger::add_values_from_local_solution() {
    if (cluster_solutions.size() != problems.size())
        throw invalid_argument("Faltan soluciones locales de clusters");

    for (size_t i = 0; i < problems.size(); ++i) {
        const ClusterProblem& problem = problems[i];
        const Solution& solution = cluster_solutions[i];

        // Convierte los IDs locales en globales y acumula las multiplicidades
        // de X (servicio) e Y (recorrido sin servicio).
        for (const ArcValue<long long>& value : solution.service) {
            if (value.value <= 0) continue;
            service_value_map[problem.mapping.local_to_global_arc.at(value.id)] += value.value;
        }

        for (const ArcValue<long long>& value : solution.traversals) {
            if (value.value <= 0) continue;
            traversals_value_map[problem.mapping.local_to_global_arc.at(value.id)] += value.value;
        }

        vector<int> visit_ids;
        for (const ClusterVisit& visit : problem.boundary.visits)
            if (!visit.is_passthrough()) visit_ids.push_back(visit.id);

        // Registramos qué nodo virtual eligió el solver para reconstruir después el
        // conector real hacia un neutral_in_out o hacia el deposito global.
        for (const ArcValue<long long>& value : solution.deposit_traversals) {
            if (value.value <= 0) continue;
            if (value.value != 1 || value.vehicle < 1 ||
                static_cast<size_t>(value.vehicle) > visit_ids.size())
                throw invalid_argument("La solucion local contiene una frontera de visita invalida");

            const SuperArc& local_arc = *problem.super_graph->super_arc_with_id(value.id);
            const bool entry = value.from == -1;
            const int local_node = entry ? local_arc.to : local_arc.from;
            const int global_virtual = problem.mapping.local_to_global_node.at(local_node);
            auto& endpoints = choices[visit_ids[value.vehicle - 1]];
            int& endpoint = entry ? endpoints.entry : endpoints.exit;
            if (endpoint != VisitEndpoints::missing)
                throw invalid_argument(
                    "La solucion local duplica un extremo de visita");
            endpoint = global_virtual;
        }
    }
}

// Agrega los conectores de frontera y garantiza el flujo entre clusters.
void ClusterSolutionMerger::add_values_from_boundary_connectors() {
    for (const ClusterProblem& problem : problems) {
        for (const ClusterVisit& visit : problem.boundary.visits) {
            if (visit.is_passthrough()) {
                for (int arc_id : visit.passthrough_arc_ids)
                    ++traversals_value_map[arc_id];

                if (visit.entry.kind == ClusterPortalKind::GlobalDeposit)
                    ++deposit_value_map[visit.entry.global_arc_id];

                if (visit.exit.kind == ClusterPortalKind::GlobalDeposit)
                    ++deposit_value_map[visit.exit.global_arc_id];

                continue;
            }

            const auto found = choices.find(visit.id);
            if (found == choices.end() || found->second.entry == VisitEndpoints::missing ||
                found->second.exit == VisitEndpoints::missing)
                throw invalid_argument("La solucion local no respeta los extremos de la visita");

            const auto& [entry, exit] = found->second;

            if (visit.entry.kind == ClusterPortalKind::NeutralInOut)
                validate_neutral_portal(visit.entry, entry, true);
            else
                add_value_from_deposit_portal(entry, true);
                
            if (visit.exit.kind == ClusterPortalKind::NeutralInOut)
                validate_neutral_portal(visit.exit, exit, false);
            else
                add_value_from_deposit_portal(exit, false);
        }
    }
}

// El cruce directo ya une ambas calles: no hay conectores intermedios que
// reconstruir. La solucion local debe conservar sus extremos exactos.
void ClusterSolutionMerger::validate_neutral_portal(const ClusterPortal& portal, int global_virtual_node, bool entry) const {
    const SuperArc& crossing = *global_super_graph.super_arc_with_id(portal.global_arc_id);
    const int expected = entry ? crossing.to : crossing.from;
    if (!crossing.is_crossing_neutral || portal.global_virtual_node != expected ||
        global_virtual_node != expected)
        throw invalid_argument("La solucion local cambia la calle de un cruce neutral");
}

// Para un portal de deposito se reconstruye directamente el arco entre el
// deposito global y el nodo virtual elegido.
void ClusterSolutionMerger::add_value_from_deposit_portal(int global_virtual_node, bool entry) {
    const int deposit_node = global_super_graph.deposit();
    const int from = entry ? deposit_node : global_virtual_node;
    const int to = entry ? global_virtual_node : deposit_node;
    ++deposit_value_map[find_arc(deposit_arc_by_edge, from, to)];
}

// Agrega los arcos entre los nodos neutros in-out.
void ClusterSolutionMerger::add_values_from_neutral_in_out() {
    // Cada cruce del circuito conectado cierra exactamente una visita. Derivar
    // las multiplicidades desde esas salidas conserva exactamente las
    // ocurrencias del circuito global validado por el extractor.
    for (const ClusterProblem& problem : problems)
        for (const ClusterVisit& visit : problem.boundary.visits)
            if (visit.exit.kind == ClusterPortalKind::NeutralInOut)
                ++traversals_value_map[visit.exit.global_arc_id];
}

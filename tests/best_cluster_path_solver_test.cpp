#include <graph/Graph.h>
#include <graph/SuperGraph.h>
#include <io/BestClusterPathInstanceReader.h>
#include <model/BestClusterPathSolver.h>
#include <model/ClusterBoundary.h>
#include <model/ClusterRCPPSolver.h>
#include <model/ClusterSolutionMerger.h>
#include <model/ClusterSubProblemBuilder.h>
#include <model/SolutionEulerCircuit.h>
#include <model/SubtourBreaker.h>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <set>
#include <sstream>
#include <stdexcept>
#include <string>
#include <type_traits>
#include <vector>
#include "ThreeClusterInstance.h"

static_assert(std::is_base_of_v<RCPPSolver, BestClusterPathSolver>);
static_assert(std::is_base_of_v<RCPPSolver, ClusterRCPPSolver>);

void check(bool condition, const std::string& message) {
    if (!condition) throw std::runtime_error(message);
}

std::set<int> physical_records(const SuperGraph& graph, bool directed_only = false) {
    std::set<int> records;
    for (const SuperArc& arc : graph.arcs()) {
        check(!arc.is_crossing_neutral, "A synthetic connector leaked into a cluster subproblem");
        if (arc.edge_id < 0) continue;
        check(!directed_only || arc.pair == -1, "Expected a directed physical record");
        records.insert(arc.edge_id);
    }
    return records;
}

template<class Action>
void expect_invalid(Action action, const std::string& fragment) {
    try {
        action();
    } catch (const std::invalid_argument& error) {
        check(std::string(error.what()).find(fragment) != std::string::npos,
              "Unexpected validation diagnostic");
        return;
    }
    throw std::runtime_error("Expected invalid_argument");
}

Instance read_instance(int vehicles = 1) {
    std::istringstream graph(std::to_string(vehicles) + " 3 2 2 0\n1 3\n1 2 1 7 3\n2 3 1 11 4\n");
    std::istringstream turns("0 0\n");
    std::istringstream clusters("arista cluster origen destino vehiculo servicio recorridos pasadas\n1 1 1 2 0 0 0 0\n2 2 2 3 0 0 0 0\n");
    std::istringstream neutral("node_id reasons\n2 boundary\n");
    return BestClusterPathInstanceReader::read(graph, turns, clusters, &neutral);
}

class InspectableBestClusterPathSolver : public BestClusterPathSolver {
public:
    using BestClusterPathSolver::BestClusterPathSolver;

    double objective_coefficient(IloNumVar variable) const {
        for (IloExpr::LinearIterator term = _solver.getObjective().getLinearIterator();
             term.ok(); ++term) {
            if (term.getVar().getImpl() == variable.getImpl())
                return term.getCoef();
        }
        return 0;
    }

    double y_objective_coefficient(int arc_id, int vehicle) const {
        return objective_coefficient(_Y[arc_id][vehicle]);
    }

    double x_objective_coefficient(int arc_id, int vehicle) const {
        return objective_coefficient(_X[arc_id][vehicle]);
    }
};

class InspectableClusterRCPPSolver : public ClusterRCPPSolver {
public:
    using ClusterRCPPSolver::ClusterRCPPSolver;

    std::pair<IloNum, IloNum> departure_bounds(int arc, int vehicle) const {
        return get_variable_bounds(_YDK[arc][vehicle]);
    }

};

void check_fixed_neutral_portals() {
    Instance input;
    input.vehicles = 1;
    input.nodes = 5;
    input.deposit_nodes = {0, 3};
    input.arcs = {
        {0, 1, 0, 5, 0}, {0, 2, 0, 1, 0},
        {1, 2, 1, 2, 1},
        {2, 3, 0, 5, 0}, {1, 3, 0, 1, 0},
        {2, 4, 0, 1, 0}, {4, 1, 0, 1, 0},
    };
    const Graph graph(input);
    const SuperGraph super_graph(graph, {}, {});
    std::map<int, int> mapping;
    for (int node = 0; node < super_graph.nodes_amount(); ++node)
        mapping[node] = 1000 + 3 * node;
    const int entry = super_graph.super_arc_with_id(0)->from;
    const int exit = super_graph.super_arc_with_id(3)->to;
    ClusterBoundary boundary;
    boundary.visits = {{1,
        {ClusterPortalKind::NeutralInOut, -1, 0, mapping.at(entry)},
        {ClusterPortalKind::NeutralInOut, -1, 3, mapping.at(exit)},
        {2}}};

    ClusterRCPPSolver solver(super_graph, boundary, mapping);
    solver.generate_MIP();
    const SolveResult result = solver.solve(0);
    // The fixed streets cost 5 + 2 + 5. Choosing the two alternative streets
    // at the same boundary nodes would cost only 8, including both detours.
    check(result.has_solution && result.status == IloAlgorithm::Optimal &&
              std::abs(result.get_obj_value() - 12) < 1e-9,
          "Neutral portals must retain their physical streets despite cheaper alternatives");
    int departures = 0, arrivals = 0;
    for (const auto& value : result.extract_solution().deposit_traversals) {
        if (value.value <= 0) continue;
        const SuperArc& arc = *super_graph.super_arc_with_id(value.id);
        check(value.value == 1, "A fixed portal must be used exactly once");
        if (value.from == -1) {
            ++departures;
            check(arc.to == entry, "The local route changed its entry street");
        } else {
            ++arrivals;
            check(arc.from == exit, "The local route changed its exit street");
        }
    }
    check(departures == 1 && arrivals == 1, "A fixed visit must have one entry and exit");

    ClusterBoundary depot_boundary = boundary;
    depot_boundary.visits.front().entry.kind = ClusterPortalKind::GlobalDeposit;
    depot_boundary.visits.front().exit.kind = ClusterPortalKind::GlobalDeposit;
    depot_boundary.visits.front().entry.global_virtual_node = -1;
    depot_boundary.visits.front().exit.global_virtual_node = -1;
    ClusterRCPPSolver depot_solver(super_graph, depot_boundary, {});
    depot_solver.generate_MIP();
    const SolveResult depot_result = depot_solver.solve(0);
    check(depot_result.has_solution && depot_result.status == IloAlgorithm::Optimal &&
              std::abs(depot_result.get_obj_value() - 8) < 1e-9,
          "Global-deposit portals must still allow different streets at their boundary nodes");

    ClusterBoundary missing_endpoint = boundary;
    missing_endpoint.visits.front().entry.global_virtual_node = -1;
    expect_invalid([&] {
        ClusterRCPPSolver invalid(super_graph, missing_endpoint, mapping);
        invalid.generate_MIP();
    }, "nodo virtual global");
    auto missing_mapping = mapping;
    missing_mapping.erase(entry);
    expect_invalid([&] {
        ClusterRCPPSolver invalid(super_graph, boundary, missing_mapping);
        invalid.generate_MIP();
    }, "mapeo global");
    ClusterBoundary wrong_endpoint = boundary;
    wrong_endpoint.visits.front().exit.global_virtual_node = 99999;
    expect_invalid([&] {
        ClusterRCPPSolver invalid(super_graph, wrong_endpoint, mapping);
        invalid.generate_MIP();
    }, "no tiene conectores locales");
}

Solution three_cluster_circuit(const SuperGraph& super_graph, int repetitions = 1) {
    auto connection = [&](int from, int to) -> const SuperArc& {
        for (const SuperArc& arc : super_graph.arcs())
            if (arc.from == from && arc.to == to) return arc;
        throw std::runtime_error("Missing connection in exact three-cluster circuit");
    };
    auto physical = [&](int id) -> const SuperArc& {
        for (const SuperArc& arc : super_graph.arcs())
            if (arc.edge_id == id) return arc;
        throw std::runtime_error("Missing physical arc");
    };
    // Start inside c1, visit c3 directly, then c2, and return to c1.
    std::vector<const SuperArc*> route = {
        &physical(1), &physical(2), &physical(6), &physical(7), &physical(8),
        &physical(3), &physical(4), &physical(5), &physical(0),
    };
    const auto lap = route;
    for (int repeat = 1; repeat < repetitions; ++repeat)
        route.insert(route.end(), lap.begin(), lap.end());
    std::set<int> serviced;
    Solution solution;
    const SuperArc& departure = connection(super_graph.deposit(), route.front()->from);
    solution.deposit_traversals.push_back({departure.id, -1, departure.to, 1, 1});
    for (size_t i = 0; i < route.size(); ++i) {
        const SuperArc& arc = *route[i];
        (arc.requested && serviced.insert(arc.edge_id).second
            ? solution.service : solution.traversals).emplace_back(arc, 1);
        if (i + 1 < route.size()) {
            const SuperArc& connector = connection(arc.to, route[i + 1]->from);
            const auto existing = std::find_if(solution.traversals.begin(),
                solution.traversals.end(), [&](const auto& value) { return value.id == connector.id; });
            if (existing == solution.traversals.end())
                solution.traversals.emplace_back(connector, 1);
            else
                ++existing->value;
            if (connector.is_crossing_neutral) ++solution.objective;
        }
    }
    const SuperArc& arrival = connection(route.back()->to, super_graph.deposit());
    solution.deposit_traversals.push_back({arrival.id, arrival.from, -1, 1, 1});
    return solution;
}

void check_three_cluster_pipeline(const Instance& input, bool check_changed_portals = false, int repetitions = 1) {
    const NeutralExpandedGraph expanded(input);
    const SuperGraph super_graph(
        expanded, expanded.get_turns(), expanded.get_illegal_turns(),
        expanded.get_illegal_ext_turns());
    BestClusterPathSolver solver(super_graph, expanded.get_neutral_edges());
    solver.generate_MIP();
    const SolveResult result = solver.solve(0);
    check(result.has_solution && result.status == IloAlgorithm::Optimal &&
              std::abs(result.get_obj_value() - 3) < 1e-9,
          "Three directed cycles must need exactly three cluster crossings");

    // Use an exact circuit so segmentation always exercises c1 -> c3.
    const Solution global = three_cluster_circuit(super_graph, repetitions);
    const SubtourBreaker unchanged(super_graph, expanded, global, solver.get_neutral_arc_ids());
    check(!unchanged.was_repaired() && unchanged.get_connections().empty() && unchanged.get_solution().objective == 3 * repetitions,
          "A connected crossing circuit must pass through repair unchanged");
    ClusterBoundaryExtractor extractor(super_graph, expanded, global);
    const auto boundaries = extractor.get_boundaries();
    check(boundaries.size() == 3 && boundaries.at(1).visits.size() == repetitions + 1 &&
              boundaries.at(2).visits.size() == repetitions && boundaries.at(3).visits.size() == repetitions,
          "Three-cluster segmentation lost or duplicated visits");
    const ClusterPortal& exit = boundaries.at(1).visits.front().exit;
    const ClusterPortal& entry = boundaries.at(3).visits.front().entry;
    check(exit.kind == ClusterPortalKind::NeutralInOut &&
              entry.kind == ClusterPortalKind::NeutralInOut &&
              exit.global_arc_id == entry.global_arc_id &&
              exit.global_virtual_node == super_graph.super_arc_with_id(exit.global_arc_id)->from &&
              entry.global_virtual_node == super_graph.super_arc_with_id(entry.global_arc_id)->to,
          "Direct c1 -> c3 must be one shared crossing, without a c2 visit");

    ClusterSubProblemBuilder builder(expanded, super_graph, global, unchanged.get_connections());
    auto problems = builder.get_subproblems();
    check(problems.size() == 3, "Expected three physical subproblems");
    ClusterSolutionMerger merger(
        super_graph, expanded, problems);
    std::vector<Solution> local_solutions;
    for (const ClusterProblem& problem : problems) {
        const auto physical_count = std::count(input.record_clusters.begin(),
            input.record_clusters.end(), problem.cluster);
        check(physical_records(*problem.super_graph, true).size() == physical_count,
              "Subproblem lost a physical record or contains synthetic records");
        ClusterRCPPSolver local(*problem.super_graph, problem.boundary,
            problem.mapping.local_to_global_node);
        local.generate_MIP();
        const SolveResult local_result = local.solve(0);
        check(local_result.has_solution && local_result.status == IloAlgorithm::Optimal,
              "Three-cluster local problem must be optimal");
        local_solutions.push_back(local_result.extract_solution());
        merger.add_solution(local_solutions.back());
    }
    const auto [merged, circuit] = merger.build_solution();
    check(std::abs(merged.objective - 9 * repetitions) < 1e-9,
          "Merged distance must count the nine physical arcs only");
    std::map<int, long long> expected_crossings, merged_crossings;
    for (const auto& traversal : global.traversals)
        if (super_graph.super_arc_with_id(traversal.id)->is_crossing_neutral)
            expected_crossings[traversal.id] += traversal.value;
    check(expected_crossings.size() == 3, "Expected three distinct directed crossings");
    for (const auto& [id, value] : expected_crossings)
        check(value == repetitions, "Each directed crossing must retain every lap");
    long long crossings = 0;
    for (const auto& traversal : merged.traversals)
        if (super_graph.super_arc_with_id(traversal.id)->is_crossing_neutral) {
            crossings += traversal.value;
            merged_crossings[traversal.id] += traversal.value;
        }
    check(crossings == 3 * repetitions && merged_crossings == expected_crossings,
          "Merge changed the IDs or multiplicities of the chosen direct crossings");
    check(!circuit.empty(), "The merged direct crossings must form a connected circuit");
    const GraphSolution contracted = expanded.contract_solution(
        super_graph.to_graph_solution(merged));
    std::map<int, long long> expected;
    for (int id = 0; id < 9; ++id) expected[id] = 1;
    const auto expected_traversals = repetitions == 1 ? std::map<int, long long>{} : expected;
    check(contracted.service == expected && contracted.traversals == expected_traversals &&
              std::abs(contracted.objective - 9 * repetitions) < 1e-9,
          "Contraction must preserve all nine services once and omit synthetic arcs");

    if (check_changed_portals) {
        for (bool entry : {true, false}) {
            auto change_portal = [&] {
                auto changed = local_solutions;
                for (size_t i = 0; i < problems.size(); ++i) {
                    const ClusterProblem& problem = problems[i];
                    int vehicle = 0;
                    for (const ClusterVisit& visit : problem.boundary.visits) {
                        if (visit.is_passthrough()) continue;
                        ++vehicle;
                        const ClusterPortal& portal = entry ? visit.entry : visit.exit;
                        if (portal.kind != ClusterPortalKind::NeutralInOut) continue;
                        auto& values = changed[i].deposit_traversals;
                        const auto selected = std::find_if(values.begin(), values.end(),
                            [&](const auto& value) {
                                return value.value > 0 && value.vehicle == vehicle &&
                                    (value.from == -1) == entry;
                            });
                        check(selected != values.end(), "Missing local portal in merge regression");
                        const auto connectors = entry
                            ? problem.super_graph->super_arcs_adj_depo_node()
                            : problem.super_graph->super_arcs_adj_node_depo();
                        for (const SuperArc* connector : connectors) {
                            const int node = entry ? connector->to : connector->from;
                            if (problem.super_graph->original_node(node) != portal.global_node ||
                                problem.mapping.local_to_global_node.at(node) == portal.global_virtual_node)
                                continue;
                            *selected = {connector->id, entry ? -1 : node,
                                entry ? node : -1, vehicle, 1};
                            return changed;
                        }
                    }
                }
                throw std::runtime_error("Missing alternative street for merge regression");
            };
            const auto changed = change_portal();
            expect_invalid([&] {
                ClusterSolutionMerger invalid(super_graph, expanded, problems);
                for (const Solution& solution : changed) invalid.add_solution(solution);
                invalid.build_solution();
            }, "cambia la calle");
        }
    }
    std::cout << "PASS three clusters: crossings=" << crossings << " distance=" << merged.objective << " service_records=9\n";
}

// Zero preserves the legacy positive-cluster input; otherwise choose which
// effective cluster serves the physically shared (-1) record.
void check_boundary_copy_pipeline(int shared_service_cluster = 0) {
    Instance input;
    input.vehicles = 1;
    input.nodes = 4;
    input.deposit_nodes = {2};
    input.arcs = {{0, 1, 1, 2, 1}, {1, 2, 1, 3, 1}, {2, 0, 1, 4, 1},
                  {1, 3, 1, 5, 1}, {3, 0, 1, 6, 1}};
    input.record_clusters = {2, 1, 1, 2, 2};
    if (shared_service_cluster != 0) {
        input.record_clusters[0] = -1;
        input.shared_record_clusters = {{0, {2, 1}}};
    }
    input.neutral_nodes = {0, 1};
    const NeutralExpandedGraph expanded(input);
    const SuperGraph super(expanded, expanded.get_turns(), expanded.get_illegal_turns(),
                           expanded.get_illegal_ext_turns());
    int copy_id = -1;
    for (int id : expanded.expanded_arc_ids())
        if (id >= 5 && expanded.edge_cluster(id) == 1) copy_id = id;
    check(copy_id >= 0, "Missing shared-street copy in cluster 1");
    InspectableBestClusterPathSolver solver(super, expanded.get_neutral_edges());
    solver.generate_MIP();
    for (const SuperArc& arc : super.arcs())
        if (arc.edge_id == copy_id)
            check(solver.y_objective_coefficient(arc.id, 1) == 0,
                  "Using a physical copy must cost zero crossings");
        else if (arc.is_crossing_neutral)
            check(solver.y_objective_coefficient(arc.id, 1) == 1,
                  "Changing clusters must cost one crossing");
    const auto result = solver.solve(0);
    // The depot is inside c1. Required c2 service forces entry and return.
    check(result.has_solution && result.status == IloAlgorithm::Optimal &&
              std::abs(result.get_obj_value() - 2) < 1e-9,
          "Two clusters with an internal depot require exactly two crossings");

    auto physical = [&](int id) -> const SuperArc& {
        for (const SuperArc& arc : super.arcs())
            if (arc.edge_id == id) return arc;
        throw std::runtime_error("Missing boundary route street");
    };
    auto connector = [&](int from, int to) -> const SuperArc& {
        for (const SuperArc& arc : super.arcs())
            if (arc.from == from && arc.to == to) return arc;
        throw std::runtime_error("Missing legal boundary route connector");
    };
    // An exact circuit forces two uses of the c1 copy. Shared service can be
    // chosen on either copy; the first c1 visit also serves its own records.
    const std::vector<int> route{2, copy_id, 1, 2, 0, 3, 4, copy_id, 1};
    Solution global;
    std::set<int> serviced;
    const SuperArc& departure = connector(super.deposit(), physical(route.front()).from);
    global.deposit_traversals.push_back({departure.id, -1, departure.to, 1, 1});
    for (size_t i = 0; i < route.size(); ++i) {
        const SuperArc& arc = physical(route[i]);
        const int original_id = expanded.original_edge_id(arc.edge_id);
        const bool eligible = original_id != 0 || shared_service_cluster == 0 ||
            expanded.edge_cluster(arc.edge_id) == shared_service_cluster;
        auto& values = arc.requested && eligible && serviced.insert(original_id).second
            ? global.service : global.traversals;
        values.emplace_back(arc, 1);
        if (i + 1 < route.size()) {
            const SuperArc& turn = connector(arc.to, physical(route[i + 1]).from);
            global.traversals.emplace_back(turn, 1);
            if (turn.is_crossing_neutral) ++global.objective;
        }
    }
    const SuperArc& arrival = connector(physical(route.back()).to, super.deposit());
    global.deposit_traversals.push_back({arrival.id, arrival.from, -1, 1, 1});
    check(global.objective == 2, "Copies must not inflate route crossings");
    if (shared_service_cluster != 0) {
        const auto boundaries = ClusterBoundaryExtractor(super, expanded, global).get_boundaries();
        auto missing = boundaries;
        for (auto& [cluster, boundary] : missing)
            for (auto& visit : boundary.visits) {
                auto& services = visit.service_edge_ids;
                services.erase(std::remove_if(services.begin(), services.end(),
                    [&](int id) { return expanded.original_edge_id(id) == 0; }), services.end());
            }
        expect_invalid([&] {
            ClusterSubProblemBuilder invalid(expanded, super, missing);
            invalid.get_subproblems();
        }, "Falta el servicio global de un tramo compartido");

        auto duplicated = boundaries;
        const int other_cluster = shared_service_cluster == 1 ? 2 : 1;
        duplicated.at(other_cluster).visits.front().service_edge_ids.push_back(
            other_cluster == 1 ? copy_id : 0);
        expect_invalid([&] {
            ClusterSubProblemBuilder invalid(expanded, super, duplicated);
            invalid.get_subproblems();
        }, "mas de una visita");
    }
    ClusterSubProblemBuilder builder(expanded, super, global, {});
    auto problems = builder.get_subproblems();
    ClusterSolutionMerger merger(super, expanded, problems);
    for (const ClusterProblem& problem : problems) {
        check(physical_records(*problem.super_graph, true).size() == 3,
              "Each cluster needs all three interior streets");
        int shared_records = 0;
        for (const SuperArc& arc : problem.super_graph->arcs()) {
            if (arc.edge_id < 0) continue;
            const auto& global_arc = *super.super_arc_with_id(
                problem.mapping.local_to_global_arc.at(arc.id));
            if (expanded.original_edge_id(global_arc.edge_id) != 0) continue;
            ++shared_records;
            const bool serves = problem.cluster ==
                (shared_service_cluster == 0 ? 2 : shared_service_cluster);
            check(arc.cost == 2 && arc.requested == serves &&
                      arc.demand == (serves ? 1 : 0),
                  "Each local copy must retain distance and only the chosen copy serves");
            if (serves) {
                const auto visit = std::find_if(problem.boundary.visits.begin(),
                    problem.boundary.visits.end(), [&](const ClusterVisit& visit) {
                        return std::find(visit.service_edge_ids.begin(),
                            visit.service_edge_ids.end(), global_arc.edge_id) !=
                            visit.service_edge_ids.end();
                    });
                check(visit != problem.boundary.visits.end(),
                      "Shared service must remain assigned to the globally chosen visit");
                const int vehicle = std::count_if(problem.boundary.visits.begin(),
                    visit + 1, [](const ClusterVisit& value) { return !value.is_passthrough(); });
                check(arc.zone == vehicle,
                      "Shared service must belong to the logical vehicle of its global visit");
            }
        }
        check(shared_records == 1, "Each cluster must contain its shared-street copy");
        ClusterRCPPSolver local(*problem.super_graph, problem.boundary,
                                problem.mapping.local_to_global_node);
        local.generate_MIP();
        const auto local_result = local.solve(0);
        check(local_result.has_solution && local_result.status == IloAlgorithm::Optimal,
              "Boundary copy subproblem must remain feasible");
        merger.add_solution(local_result.extract_solution());
    }
    const auto [merged, circuit] = merger.build_solution();
    check(!circuit.empty(),
          "Boundary copy merge must form a continuous depot circuit");
    long long crossings = 0;
    for (const auto& value : merged.traversals)
        if (super.super_arc_with_id(value.id)->is_crossing_neutral) crossings += value.value;
    check(crossings == 2 && merged.objective == 31,
          "Merge must preserve crossings and include the cost of both copies");
    const GraphSolution contracted = expanded.contract_solution(super.to_graph_solution(merged));
    check(contracted.service == std::map<int, long long>{{0, 1}, {1, 1}, {2, 1}, {3, 1}, {4, 1}} &&
              contracted.traversals == std::map<int, long long>{{0, 2}, {1, 1}, {2, 1}},
          "Merge must serve once and sum copied traversals into the original");
    const Graph original(input);
    const SuperGraph original_super(original, input.turns, input.illegal_turns);
    const Solution sorter = expanded.contract_solution(merged, super, original_super);
    check(!SolutionEulerCircuit(original_super.nodes_amount(), sorter).circuit().empty(),
          "Sorter export must remain connected in the original supergraph");
    const auto projected = original_super.to_graph_solution(sorter);
    check(projected.service == contracted.service && projected.traversals == contracted.traversals &&
              projected.objective == contracted.objective,
          "Sorter export must preserve physical service, traversals and distance");
}

void check_cross_cluster_prohibitions() {
    Instance input = three_cluster_cycles();
    // No legal first entry into c3: its only access is 0 -> 5.
    input.illegal_turns = {{2, 0, 5}, {4, 0, 5}};
    const Graph original(input);
    const SuperGraph original_super(original, input.turns, input.illegal_turns);
    RCPPSolver solver(original_super, 1);
    solver.generate_MIP();
    const SolveResult result = solver.solve(0);
    check(!result.has_solution && result.status == IloAlgorithm::Infeasible,
          "Control graph must be infeasible: every first entry into c3 is forbidden");
    std::cout << "Control: original graph is infeasible\n";

    const NeutralExpandedGraph expanded(input);
    const SuperGraph expanded_super(
        expanded, expanded.get_turns(), expanded.get_illegal_turns(),
        expanded.get_illegal_ext_turns());

    const SuperGraph unrestricted_super(expanded, {}, {});
    BestClusterPathSolver unrestricted_solver(unrestricted_super, expanded.get_neutral_edges());
    unrestricted_solver.generate_MIP();
    const SolveResult unrestricted_result = unrestricted_solver.solve(0);
    check(unrestricted_result.has_solution &&
              unrestricted_result.status == IloAlgorithm::Optimal &&
              std::abs(unrestricted_result.get_obj_value() - 3) < 1e-9,
          "Direct crossings without prohibitions must preserve the three-crossing optimum");

    BestClusterPathSolver expanded_solver(expanded_super, expanded.get_neutral_edges());
    expanded_solver.generate_MIP();
    const SolveResult expanded_result = expanded_solver.solve(0);
    std::cout << "Prohibited turns: original=" << input.illegal_turns.size()
              << " expanded=" << expanded.get_illegal_turns().size()
              << " extended=" << expanded.get_illegal_ext_turns().size() << '\n';
    check(!expanded_result.has_solution && expanded_result.status == IloAlgorithm::Infeasible,
          "Expansion must preserve infeasibility caused by cross-cluster prohibitions");
}

// Two exact circuits cross the same pair of clusters at different boundary
// nodes. Neither provisional replacement has a direct SuperArc.
void check_unrepairable_crossings() {
    Instance input;
    input.vehicles = 1;
    input.nodes = 11;
    input.deposit_nodes = {8};
    // The two cluster interiors loop around their own nodes. Pairing either
    // interior back to itself would join streets 1->3 / 0->1 and 4->0 / 3->4,
    // respectively: both forbidden U orientations. The original crossings
    // 1->3->4 and 4->0->1 are legal.
    input.arcs = {{0,1,0,1,0}, {1,2,0,1,0}, {2,6,0,1,0}, {6,1,0,1,0}, {1,3,0,1,0},
                  {3,4,0,1,0}, {4,5,0,1,0}, {5,7,0,1,0}, {7,4,0,1,0}, {4,0,0,1,0},
                  {8,9,0,1,0}, {9,10,0,1,0}, {10,8,0,1,0}};
    input.record_clusters = {1,1,1,1,1,2,2,2,2,2,1,1,1};
    input.neutral_nodes = {0,3};
    const NeutralExpandedGraph expanded(input);
    const SuperGraph super(expanded, expanded.get_turns(), expanded.get_illegal_turns(),
                           expanded.get_illegal_ext_turns());
    auto physical = [&](int id) -> const SuperArc& {
        for (const auto& arc : super.arcs()) if (arc.edge_id == id) return arc;
        throw std::runtime_error("Missing no-U fixture street");
    };
    auto connector = [&](int from, int to) -> const SuperArc& {
        for (const auto* arc : super.super_arcs_from(from)) if (arc->to == to) return *arc;
        throw std::runtime_error("Missing legal no-U fixture connector");
    };
    Solution solution;
    const auto& departure = connector(super.deposit(), physical(10).from);
    const auto& arrival = connector(physical(12).to, super.deposit());
    solution.deposit_traversals = {{departure.id,-1,departure.to,1,1},
                                  {arrival.id,arrival.from,-1,1,1}};
    for (int id = 0; id < 13; ++id) {
        const auto& arc = physical(id);
        solution.traversals.emplace_back(arc, 1);
        if (id == 12) continue;
        const auto& turn = connector(arc.to, physical(id == 9 ? 0 : id+1).from);
        solution.traversals.emplace_back(turn, 1);
        if (turn.is_crossing_neutral) ++solution.objective;
    }
    vector<int> neutral_ids;
    for (const auto& arc : super.arcs()) if (arc.is_crossing_neutral) neutral_ids.push_back(arc.id);
    expect_invalid([&] { SubtourBreaker(super, expanded, solution, neutral_ids); },
                   "reconectar la componente con cruces");
}

enum class RepairScenario { Feasible, Infeasible, DiscardFragments, WithoutService };

void check_crossing_repair(RepairScenario scenario = RepairScenario::Feasible) {
    const bool feasible = scenario != RepairScenario::Infeasible;
    const bool detach = scenario == RepairScenario::DiscardFragments;
    const bool service_free = scenario == RepairScenario::WithoutService;
    Instance input;
    input.vehicles = 1;
    input.nodes = 10;
    input.deposit_nodes = {0};
    input.arcs = {{0,1,1,1,1}, {1,2,1,1,1}, {2,3,1,1,1}, {3,0,1,1,1},
                  {4,5,0,1,0}, {8,6,0,1,0}, {6,7,0,1,0}, {9,4,0,1,0},
                  {2,4,0,1,0}, {6,0,0,1,0}, {0,6,0,1,0}, {4,2,0,1,0},
                  {5,8,0,1,0}, {7,9,0,1,0}};
    if (service_free) input.arcs[2].zone = input.arcs[3].zone = 0;
    input.record_clusters = {1,1,2,2,1,1,2,2,1,1,2,2,1,2};
    input.neutral_nodes = {0,2,4,6};
    // Removing the bridge leaves the provisional entry/exit pair infeasible.
    if (!feasible) input.illegal_turns = {{1,2,4}};
    const NeutralExpandedGraph expanded(input);
    const SuperGraph super(expanded, expanded.get_turns(), expanded.get_illegal_turns(),
                           expanded.get_illegal_ext_turns());
    auto physical = [&](int id) -> const SuperArc& {
        for (const auto& arc : super.arcs())
            if (arc.edge_id == id) return arc;
        throw std::runtime_error("Missing repair street");
    };
    auto connector = [&](int from, int to) -> const SuperArc& {
        for (const auto* arc : super.super_arcs_from(from))
            if (arc->to == to) return *arc;
        throw std::runtime_error("Missing repair connector");
    };
    vector<int> neutral_ids;
    for (const auto& arc : super.arcs())
        if (arc.is_crossing_neutral) neutral_ids.push_back(arc.id);
    Solution global;
    const auto& departure = connector(super.deposit(), physical(0).from);
    const auto& arrival = connector(physical(3).to, super.deposit());
    global.deposit_traversals = {{departure.id,-1,departure.to,1,1},
                                {arrival.id,arrival.from,-1,1,1}};
    for (const auto& route : {vector<int>{0,1,2,3}, vector<int>{4,12,5,6,13,7}})
        for (size_t i = 0; i < route.size(); ++i) {
            const auto& arc = physical(route[i]);
            (arc.requested ? global.service : global.traversals).emplace_back(arc, 1);
            if (route[i] == 3) continue;
            const int next = route[(i + 1) % route.size()];
            const auto& turn = connector(arc.to, physical(next).from);
            global.traversals.emplace_back(turn, 1);
            if (turn.is_crossing_neutral) ++global.objective;
        }
    check(global.objective == 3, "Expected one depot crossing and two disconnected crossings");
    // Order the full neutral vector to exercise both admissible operations:
    // reconnect to the depot circuit, or split and discard internal fragments.
    std::stable_partition(neutral_ids.begin(), neutral_ids.end(), [&](int id) {
        const auto& arc = *super.super_arc_with_id(id);
        return arc.from == physical(7).to || (detach && arc.from == physical(5).to);
    });
    const SubtourBreaker repair(super, expanded, global, neutral_ids);
    check(repair.was_repaired() && repair.get_solution().objective == 1 && repair.get_connections().size() == 2,
          "Exchange must remove two crossings and create two internal provisional links");
    // Verify balance independently, including the provisional support.
    map<int,long long> balance;
    for (const auto* values : {&repair.get_solution().service, &repair.get_solution().traversals,
                              &repair.get_solution().deposit_traversals})
        for (const auto& v : *values) { balance[v.from] += v.value; balance[v.to] -= v.value; }
    for (const auto& link : repair.get_connections()) {
        balance[link.from] += link.count;
        balance[link.to] -= link.count;
        check((link.count == 0) == detach, "Reclassification must discard crossing-free fragments: scenario=" + to_string(static_cast<int>(scenario)) + " count=" + to_string(link.count));
        for (const auto* arc : super.super_arcs_from(link.from))
            check(arc->to != link.to, "Fixture must require a provisional path, not a direct turn");
    }
    for (const auto& [node, value] : balance) check(value == 0, "Exchange changed node balance");
    ClusterSubProblemBuilder builder(expanded, super, repair.get_solution(), repair.get_connections());
    auto problems = builder.get_subproblems();
    if (service_free)
        check(problems.at(1).boundary.visits.front().service_edge_ids.empty() &&
              problems.at(1).boundary.optimized_visit_count() == 1,
              "A provisional visit without services must still be optimized");
    ClusterSolutionMerger merger(super, expanded, problems);
    bool no_solution = false;
    for (auto& problem : problems) {
        ClusterRCPPSolver local(*problem.super_graph, problem.boundary, problem.mapping.local_to_global_node);
        local.generate_MIP();
        auto result = local.solve(0);
        if (!result.has_solution) { no_solution = true; break; }
        merger.add_solution(result.extract_solution());
    }
    if (!feasible) {
        check(no_solution, "A forbidden provisional reconstruction must remain infeasible");
        return;
    }
    check(!no_solution, "Local solvers must rebuild provisional connections");
    const auto [merged, circuit] = merger.build_solution();
    check(!circuit.empty(),
          "Repaired merge must be connected and contain only real arcs");
    map<int,long long> expected_neutral, actual_neutral;
    for (const auto& value : repair.get_solution().traversals)
        if (super.super_arc_with_id(value.id)->is_crossing_neutral && value.value)
            expected_neutral[value.id] += value.value;
    for (const auto& value : merged.traversals)
        if (super.super_arc_with_id(value.id)->is_crossing_neutral && value.value)
            actual_neutral[value.id] += value.value;
    check(expected_neutral == actual_neutral, "Merge must preserve the repaired neutral vector");
    const auto projected = expanded.contract_solution(super.to_graph_solution(merged));
    const map<int,long long> services = service_free ? map<int,long long>{{0,1},{1,1}} :
        map<int,long long>{{0,1},{1,1},{2,1},{3,1}};
    check(projected.service == services,
          "Optional reconstruction must not create services");
    const Graph original(input);
    const SuperGraph original_super(original, input.turns, input.illegal_turns);
    const auto sorter = expanded.contract_solution(merged, super, original_super);
    check(!SolutionEulerCircuit(original_super.nodes_amount(), sorter).circuit().empty(),
          "Repaired physical solution must contract legally for the sorter");
}

void check_discarded_services() {
    Instance input;
    input.vehicles = 1;
    input.nodes = 5;
    input.deposit_nodes = {0};
    input.arcs = {{0, 1, 1, 1, 1}, {1, 2, 1, 1, 1}, {2, 0, 1, 1, 1},
                  {0, 3, 1, 1, 0}, {3, 4, 1, 1, 0}, {4, 0, 1, 1, 0}};
    input.record_clusters = {1, 1, 1, 1, 1, 1};
    const NeutralExpandedGraph expanded(input);
    const SuperGraph super(expanded, {}, {});
    auto connector = [&](int from, int to) -> const SuperArc& {
        for (const auto* arc : super.super_arcs_from(from))
            if (arc->to == to) return *arc;
        throw std::runtime_error("Missing test connector");
    };
    Solution global;
    for (int first : {0, 3}) {
        for (int id = first; id < first + 3; ++id) {
            const auto& arc = *super.super_arc_with_id(id);
            global.service.emplace_back(arc, 1);
            const int next = id == first + 2 ? first : id + 1;
            if (first == 3 || id != 2)
                global.traversals.emplace_back(connector(arc.to,
                    super.super_arc_with_id(next)->from), first == 3 ? 3 : 1);
            if (first == 3) global.traversals.emplace_back(arc, 2);
        }
    }
    const auto& departure = connector(super.deposit(), super.super_arc_with_id(0)->from);
    const auto& arrival = connector(super.super_arc_with_id(2)->to, super.deposit());
    global.deposit_traversals = {{departure.id, -1, departure.to, 1, 1},
                                {arrival.id, arrival.from, -1, 1, 1}};
    // The strict extractor still rejects the original snapshot.
    expect_invalid([&] { SolutionEulerCircuit(super.nodes_amount(), global).circuit(); },
                   "desconectada");
    const SubtourBreaker repaired(super, expanded, global, {});
    check(!repaired.was_repaired() && repaired.get_connections().empty(),
          "Discard alone does not invalidate the crossing optimum");
    check(global.service.back().value == 1, "Repair must preserve the original snapshot");
    // A whole extra internal lap attached to the depot route must survive.
    Solution connected = repaired.get_solution();
    for (int id = 0; id < 3; ++id) {
        const auto& arc = *super.super_arc_with_id(id);
        connected.traversals.emplace_back(arc, 1);
        connected.traversals.emplace_back(connector(arc.to,
            super.super_arc_with_id((id + 1) % 3)->from), 1);
    }
    const SubtourBreaker unchanged(super, expanded, connected, {});
    check(!unchanged.was_repaired() && unchanged.get_connections().empty() &&
          SolutionEulerCircuit(super.nodes_amount(), unchanged.get_solution()).circuit().size() ==
          SolutionEulerCircuit(super.nodes_amount(), connected).circuit().size(),
          "Internal cycles in the depot component must remain unchanged");
    for (const auto& value : repaired.get_solution().service)
        check(value.value == (value.id < 3 ? 1 : 0), "Discard must remove disconnected X");
    for (const auto& value : repaired.get_solution().traversals)
        if (value.from >= 6 && value.to >= 6)
            check(value.value == 0, "Discard must remove turns and all multiplicities");
    ClusterSubProblemBuilder builder(expanded, super, repaired.get_solution(), repaired.get_connections());
    auto problems = builder.get_subproblems();
    check(builder.services_reassigned(), "Reassigning a service must invalidate optimality");
    auto passthrough = ClusterBoundaryExtractor(super, expanded, repaired.get_solution()).get_boundaries();
    auto& former_visit = passthrough.at(1).visits.front();
    former_visit.service_edge_ids.clear();
    former_visit.passthrough = true;
    former_visit.passthrough_arc_ids = {connector(
        super.super_arc_with_id(0)->to, super.super_arc_with_id(1)->from).id};
    ClusterSubProblemBuilder promoted(expanded, super, passthrough);
    const auto promoted_problems = promoted.get_subproblems();
    check(promoted.services_reassigned() &&
          promoted_problems[0].boundary.optimized_visit_count() == 1 &&
          promoted_problems[0].boundary.visits[0].service_edge_ids.size() == 6 &&
          promoted_problems[0].boundary.visits[0].passthrough_arc_ids.empty(),
          "Services assigned to a former passthrough must trigger optimization");
    check(problems.size() == 1 && problems[0].boundary.visits[0].service_edge_ids.size() == 6,
          "Discarded zero-demand services must join the first cluster visit");
    ClusterSolutionMerger merger(super, expanded, problems);
    auto& problem = problems[0];
    ClusterRCPPSolver local(*problem.super_graph, problem.boundary, problem.mapping.local_to_global_node);
    local.generate_MIP();
    const auto result = local.solve(0);
    check(result.has_solution, "Discarded services must remain locally feasible");
    merger.add_solution(result.extract_solution());
    const auto [merged, circuit] = merger.build_solution();
    check(!circuit.empty(),
          "Reassigned services must produce a connected route");
    const auto physical = expanded.contract_solution(super.to_graph_solution(merged));
    check(physical.service == std::map<int, long long>{{0,1},{1,1},{2,1},{3,1},{4,1},{5,1}},
          "Every required record must be served once after discard");
    expect_invalid([&] {
        ClusterSubProblemBuilder missing(expanded, super, {});
        missing.get_subproblems();
    }, "cluster 1");
}

void check_merge_validation() {
    Instance input;
    input.vehicles = 1;
    input.nodes = 6;
    input.deposit_nodes = {0};
    input.arcs = {
        {0, 1, 1, 2, 1}, {1, 2, 0, 3, 0}, {2, 0, 0, 5, 0},
        {3, 4, 0, 1, 0}, {4, 5, 0, 1, 0}, {5, 3, 0, 1, 0},
    };
    input.record_clusters = {1, 1, 1, 1, 1, 1};
    const NeutralExpandedGraph expanded(input);
    const SuperGraph super(expanded, {}, {});
    auto connection = [](const SuperGraph& graph, int from, int to) -> const SuperArc& {
        for (const SuperArc* arc : graph.super_arcs_from(from))
            if (arc->to == to) return *arc;
        throw std::runtime_error("Missing connector in merge fixture");
    };

    const auto& departure = connection(super, super.deposit(), super.super_arc_with_id(0)->from);
    const auto& arrival = connection(super, super.super_arc_with_id(2)->to, super.deposit());
    check(departure.to == 0, "The merge fixture must exercise virtual node zero as an endpoint");
    ClusterBoundary boundary;
    boundary.visits = {{1, {ClusterPortalKind::GlobalDeposit, departure.id, 0},
        {ClusterPortalKind::GlobalDeposit, arrival.id, 0}, {0}}};
    auto problems = ClusterSubProblemBuilder(expanded, super, {{1, boundary}}).get_subproblems();
    const auto& local = *problems.front().super_graph;

    Solution valid;
    valid.service.emplace_back(*local.super_arc_with_id(0), 1);
    for (int id : {0, 1, 2}) {
        const auto& street = *local.super_arc_with_id(id);
        if (id != 0) valid.traversals.emplace_back(street, 1);
        if (id != 2)
            valid.traversals.emplace_back(connection(local, street.to,
                local.super_arc_with_id(id + 1)->from), 1);
    }
    const auto& local_departure = connection(local, local.deposit(), valid.service.front().from);
    const auto& local_arrival = connection(local, local.super_arc_with_id(2)->to, local.deposit());
    valid.deposit_traversals = {
        {local_departure.id, -1, local_departure.to, 1, 1},
        {local_arrival.id, local_arrival.from, -1, 1, 1},
    };
    auto merge = [&](const Solution& solution) {
        ClusterSolutionMerger merger(super, expanded, problems);
        merger.add_solution(solution);
        return merger.build_solution();
    };

    const auto [merged, circuit] = merge(valid);
    const auto& first_turn = connection(super, super.super_arc_with_id(0)->to,
        super.super_arc_with_id(1)->from);
    const auto& second_turn = connection(super, super.super_arc_with_id(1)->to,
        super.super_arc_with_id(2)->from);
    check(merged.objective == 10 && merged.service.size() == 1 &&
              merged.traversals.size() == 4 && merged.deposit_traversals.size() == 2,
          "Fixed local solution must preserve distance and aggregate passes");
    const std::vector<int> expected_ids = {
        departure.id, 0, first_turn.id, 1, second_turn.id, 2, arrival.id,
    };
    std::vector<int> actual_ids;
    for (const auto& step : circuit) {
        actual_ids.push_back(step.id);
        check(step.remaining_passes == 0 && step.kind != SolutionArcKind::Provisional,
              "The fixed route must contain one real occurrence per arc");
    }
    check(actual_ids == expected_ids && circuit[1].kind == SolutionArcKind::Service,
          "Merge must return the complete ordered depot circuit");

    Solution disconnected = valid;
    for (int id : {3, 4, 5}) {
        const auto& street = *local.super_arc_with_id(id);
        const auto& next = *local.super_arc_with_id(id == 5 ? 3 : id + 1);
        disconnected.traversals.emplace_back(street, 1);
        disconnected.traversals.emplace_back(connection(local, street.to, next.from), 1);
    }
    expect_invalid([&] { merge(disconnected); }, "conectad");

    Solution unbalanced = valid;
    // The extra internal path is reachable, but has no matching entry or exit.
    for (auto& value : unbalanced.traversals) ++value.value;
    expect_invalid([&] { merge(unbalanced); }, "continuidad");

    Solution missing_service = valid;
    missing_service.traversals.push_back(missing_service.service.front());
    missing_service.service.clear();
    expect_invalid([&] { merge(missing_service); }, "servicios");

    Solution duplicate_service = valid;
    ++duplicate_service.service.front().value;
    for (auto& value : duplicate_service.traversals) ++value.value;
    auto repeated_boundary = boundary;
    auto visit = boundary.visits.front();
    visit.id = 2;
    visit.service_edge_ids.clear();
    repeated_boundary.visits.push_back(visit);
    auto repeated_problems = ClusterSubProblemBuilder(
        expanded, super, {{1, repeated_boundary}}).get_subproblems();
    for (auto connector : valid.deposit_traversals) {
        connector.vehicle = 2;
        duplicate_service.deposit_traversals.push_back(connector);
    }
    expect_invalid([&] {
        ClusterSolutionMerger merger(super, expanded, repeated_problems);
        merger.add_solution(duplicate_service);
        merger.build_solution();
    }, "servicios");

    Solution duplicate_endpoint = valid;
    duplicate_endpoint.deposit_traversals.push_back(valid.deposit_traversals.front());
    expect_invalid([&] { merge(duplicate_endpoint); }, "duplica un extremo");
    Solution missing_endpoint = valid;
    missing_endpoint.deposit_traversals.pop_back();
    expect_invalid([&] { merge(missing_endpoint); }, "extremos de la visita");
    Solution invalid_endpoint = valid;
    invalid_endpoint.deposit_traversals.front().vehicle = 2;
    expect_invalid([&] { merge(invalid_endpoint); }, "frontera de visita invalida");
    invalid_endpoint = valid;
    invalid_endpoint.deposit_traversals.front().value = 2;
    expect_invalid([&] { merge(invalid_endpoint); }, "frontera de visita invalida");
}

// File-based fixtures are shared with the CLI crossing regression suite.
void check_known_crossing_optimum(const Instance& input, long long expected) {
    const NeutralExpandedGraph expanded(input);
    const SuperGraph super(expanded, expanded.get_turns(), expanded.get_illegal_turns(),
                           expanded.get_illegal_ext_turns());
    BestClusterPathSolver solver(super, expanded.get_neutral_edges());
    solver.generate_MIP();
    const auto result = solver.solve(0);
    check(result.has_solution && result.status == IloAlgorithm::Optimal,
          "Known-optimum fixture did not solve to optimality");
    check(std::abs(result.get_obj_value() - expected) < 1e-9,
          "Wrong global crossings: expected=" + std::to_string(expected) +
          " actual=" + std::to_string(result.get_obj_value()));
    auto neutral_vector = [&](const Solution& solution) {
        std::map<int, long long> counts;
        long long total = 0;
        for (const auto& value : solution.traversals) {
            if (!super.super_arc_with_id(value.id)->is_crossing_neutral || !value.value) continue;
            counts[value.id] += value.value;
            total += value.value;
        }
        check(total == expected, "Neutral multiplicities disagree with known optimum");
        return counts;
    };
    const auto original_neutrals = neutral_vector(result.extract_solution());
    const SubtourBreaker repaired(super, expanded, result.extract_solution(),
                                 solver.get_neutral_arc_ids());
    check(!repaired.was_repaired() && repaired.get_connections().empty(),
          "Known-optimum fixture unexpectedly required crossing repair");
    check(neutral_vector(repaired.get_solution()) == original_neutrals,
          "Repair changed the neutral vector");
    ClusterSubProblemBuilder builder(expanded, super, repaired.get_solution(), repaired.get_connections());
    auto problems = builder.get_subproblems();
    check(!builder.services_reassigned(), "Known-optimum service was disconnected");
    ClusterSolutionMerger merger(super, expanded, problems);
    for (const auto& problem : problems) {
        if (!problem.boundary.optimized_visit_count()) {
            merger.add_solution({});
            continue;
        }
        ClusterRCPPSolver local(*problem.super_graph, problem.boundary,
                               problem.mapping.local_to_global_node);
        local.generate_MIP();
        const auto local_result = local.solve(0);
        check(local_result.has_solution && local_result.status == IloAlgorithm::Optimal,
              "Known-optimum local problem did not solve to optimality");
        merger.add_solution(local_result.extract_solution());
    }
    const auto [merged, circuit] = merger.build_solution();
    check(neutral_vector(merged) == original_neutrals, "Merge changed the neutral vector");
    check(!circuit.empty(), "Known-optimum route is empty");
    long long changes = 0;
    int previous = 0;
    for (const auto& step : circuit) {
        if (step.kind == SolutionArcKind::Deposit) { previous = 0; continue; }
        const auto& arc = *super.super_arc_with_id(step.id);
        if (arc.edge_id < 0 || arc.is_crossing_neutral) continue;
        const int cluster = expanded.edge_cluster(arc.edge_id);
        changes += previous != 0 && previous != cluster;
        previous = cluster;
    }
    check(changes == expected, "Ordered physical route has the wrong crossing count");
    const auto physical = expanded.contract_solution(super.to_graph_solution(merged));
    std::map<int, long long> required;
    int id = 0;
    for (const auto& edge : input.edges) {
        if (edge.zone != 0) required[id] = 1;
        ++id;
    }
    for (const auto& arc : input.arcs) {
        if (arc.zone != 0) required[id] = 1;
        ++id;
    }
    check(physical.service == required, "Merge lost or duplicated a required service");
}

void check_objective_degradation() {
    class CrossingGraph : public Graph {
    public:
        using Graph::Graph;
        const std::set<int> neutral_edges{1, 3};
        bool is_neutral_edge(int id) const override { return neutral_edges.count(id) != 0; }
    };

    // All three routes serve 0 -> 1. Their optional tails have
    // (physical distance, crossings) of (8, 2), (19, 1), (21, 0).
    Instance input;
    input.vehicles = 1;
    input.nodes = 8;
    input.deposit_nodes = {0, 7};
    input.arcs = {
        {0, 1, 1, 90, 1},
        {1, 2, 0, 1, 0}, {2, 3, 0, 3, 0}, {3, 4, 0, 1, 0}, {4, 7, 0, 5, 0},
        {2, 5, 0, 7, 0}, {5, 7, 0, 12, 0},
        {1, 6, 0, 9, 0}, {6, 7, 0, 12, 0},
    };
    const CrossingGraph graph(input);
    const SuperGraph super(graph, {}, {});

    const auto expect_route = [&](const SolveResult& result, double objective,
                                  double distance, long long crossings) {
        check(result.status == IloAlgorithm::Optimal && result.get_obj_value() == objective,
              "Unexpected optimal objective with degradation bound");
        const auto solution = result.extract_solution();
        double actual_distance = 0;
        long long actual_crossings = 0;
        for (const auto& value : solution.service)
            actual_distance += super.super_arc_with_id(value.id)->cost * value.value;
        for (const auto& value : solution.traversals) {
            const auto& arc = *super.super_arc_with_id(value.id);
            if (arc.is_crossing_neutral) actual_crossings += value.value;
            else actual_distance += arc.cost * value.value;
        }
        check(actual_distance == distance && actual_crossings == crossings,
              "Unexpected distance or crossing count with degradation bound");
    };

    RCPPSolver distance_solver(super, input.vehicles);
    distance_solver.generate_MIP();
    const auto shortest = distance_solver.solve();
    expect_route(shortest, 98, 98, 2);
    distance_solver.set_max_crossings(-1);
    check(!distance_solver.is_feasible(), "Crossing bound must invalidate the internal result");
    check(distance_solver.solve().status == IloAlgorithm::Infeasible,
          "Negative crossing bound must be infeasible");
    distance_solver.set_max_crossings(1);
    expect_route(distance_solver.solve(), 109, 109, 1);
    distance_solver.set_max_crossings(2);
    expect_route(distance_solver.solve(), 98, 98, 2);
    expect_route(shortest, 98, 98, 2);

    BestClusterPathSolver crossing_solver(super, graph.neutral_edges);
    crossing_solver.generate_MIP();
    expect_route(crossing_solver.solve(), 0, 111, 0);
    crossing_solver.set_max_distance(108.5);
    check(!crossing_solver.is_feasible(), "Distance bound must invalidate the internal result");
    expect_route(crossing_solver.solve(), 2, 98, 2);
    crossing_solver.set_max_distance(109);
    const auto bounded = crossing_solver.solve();
    expect_route(bounded, 1, 109, 1);
    crossing_solver.set_max_distance(111);
    expect_route(crossing_solver.solve(), 0, 111, 0);
    expect_route(bounded, 1, 109, 1);

    const Graph ordinary_graph(input);
    const SuperGraph ordinary_super(ordinary_graph, {}, {});
    RCPPSolver without_crossings(ordinary_super, input.vehicles);
    without_crossings.generate_MIP();
    without_crossings.set_max_crossings(0);
    check(without_crossings.solve().get_obj_value() == 100,
          "Zero crossing bound must leave a graph without crossings feasible");
    without_crossings.set_max_crossings(-1);
    check(without_crossings.solve().status == IloAlgorithm::Infeasible,
          "Negative crossing bound must be infeasible even without crossing variables");

    input.vehicles = 2;
    input.arcs.front().zone = 2;
    const CrossingGraph second_vehicle_graph(input);
    const SuperGraph second_vehicle_super(second_vehicle_graph, {}, {});
    RCPPSolver fleet(second_vehicle_super, input.vehicles);
    fleet.generate_MIP();
    fleet.set_max_crossings(1);
    check(fleet.solve().get_obj_value() == 109, "Crossing bound must include vehicle 2");
}

int main(int argc, char** argv) {
    try {
        if (argc == 7 && std::string(argv[1]) == "--check-crossings") {
            check_known_crossing_optimum(Instance(argv[2], argv[3], argv[4], argv[5]),
                                         std::stoll(argv[6]));
            return 0;
        }
        if (argc == 2 && std::string(argv[1]) == "--check-cross-cluster-turns") {
            check_cross_cluster_prohibitions();
            return 0;
        }
        check(argc == 1, "Usage: best_cluster_path_solver_test [--check-cross-cluster-turns | "
                        "--check-crossings graph turns clusters neutral expected]");
        check_objective_degradation();
        check_discarded_services();
        check_unrepairable_crossings();
        check_crossing_repair();
        check_crossing_repair(RepairScenario::Infeasible);
        check_crossing_repair(RepairScenario::DiscardFragments);
        check_crossing_repair(RepairScenario::WithoutService);
        check_boundary_copy_pipeline();
        check_boundary_copy_pipeline(1);
        check_boundary_copy_pipeline(2);
        check_fixed_neutral_portals();
        check_merge_validation();
        check_three_cluster_pipeline(three_cluster_cycles());
        // Two full laps repeat each directed crossing, serving each record once.
        check_three_cluster_pipeline(three_cluster_cycles(), false, 2);
        Instance branching = three_cluster_cycles();
        branching.arcs.push_back({1, 0, 0, 0.5, 0});
        branching.arcs.push_back({0, 2, 0, 0.5, 0});
        branching.record_clusters.insert(branching.record_clusters.end(), {1, 1});
        check_three_cluster_pipeline(branching, true);
        Instance restricted = three_cluster_cycles();
        restricted.illegal_turns = {{4, 0, 5}};
        check_three_cluster_pipeline(restricted);
        check_cross_cluster_prohibitions();
        constexpr int node_count = 10;
        Solution ordered_input;
        ordered_input.deposit_traversals = {
            {10, -1, 1, 1, 1}, {16, 7, -1, 1, 1},
        };
        ordered_input.service = {
            {11, 1, 2, 1, 1}, {14, 5, 6, 1, 1},
        };
        ordered_input.traversals = {
            {12, 2, 3, 1, 1}, {13, 3, 5, 1, 1},
            {15, 6, 7, 1, 1},
        };
        const std::vector<ClusterSolutionArc> ordered =
            SolutionEulerCircuit(node_count, ordered_input).circuit();
        check(ordered.size() == 7 && ordered.front().from == -1 &&
                  ordered.front().to == 1 && ordered.back().from == 7 &&
                  ordered.back().to == -1,
              "Hierholzer did not order X, Y and deposit connectors");
        for (size_t i = 1; i < ordered.size(); ++i)
            check(ordered[i - 1].to == ordered[i].from,
                  "Hierholzer returned a discontinuous circuit");

        Solution disconnected = ordered_input;
        disconnected.traversals.push_back({17, 8, 9, 1, 1});
        disconnected.traversals.push_back({18, 9, 8, 1, 1});
        expect_invalid([&] {
            SolutionEulerCircuit(node_count, disconnected).circuit();
        }, "desconectada");

        Solution disconnected_service = ordered_input;
        disconnected_service.service.push_back({17, 8, 9, 1, 1});
        disconnected_service.service.push_back({18, 9, 8, 1, 1});
        expect_invalid([&] {
            SolutionEulerCircuit(node_count, disconnected_service).circuit();
        }, "desconectada");

        expect_invalid([&] { read_instance(2); }, "exactamente un vehiculo");
        const NeutralExpandedGraph instance(read_instance());
        const SuperGraph super_graph(
            instance, instance.get_turns(), instance.get_illegal_turns());
        const std::set<int>& neutral_edges = instance.get_neutral_edges();
        InspectableBestClusterPathSolver solver(
            super_graph, neutral_edges);
        solver.generate_MIP();

        std::set<int> neutral_arc_ids;
        for (const SuperArc& arc : super_graph.arcs()) {
            if (neutral_edges.count(arc.edge_id) != 0)
                neutral_arc_ids.insert(arc.id);
        }
        check(neutral_arc_ids.size() == neutral_edges.size(),
              "Each neutral edge must produce exactly one SuperArc");
        for (int arc_id : neutral_arc_ids) {
            check(std::abs(solver.y_objective_coefficient(arc_id, 1) - 1.0) < 1e-12,
                  "Selected Y variable does not have unit objective cost");
        }
        for (int physical_arc_id = 0; physical_arc_id < 4; ++physical_arc_id) {
            check(std::abs(solver.y_objective_coefficient(physical_arc_id, 1)) < 1e-12,
                  "Physical-edge Y variable leaked into the transition objective");
            check(std::abs(solver.x_objective_coefficient(physical_arc_id, 1)) < 1e-12,
                  "X service variable leaked into the transition objective");
        }

        for (const auto& arc : super_graph.arcs()) {
            if (arc.edge_id == -2) continue;
            const double expected = neutral_edges.count(arc.edge_id) != 0 ? 1 : 0;
            check(std::abs(solver.y_objective_coefficient(arc.id, 1) - expected) < 1e-12,
                  "Objective includes a physical/turn arc or omits an in-out direction");
            if (arc.requested)
                check(solver.x_objective_coefficient(arc.id, 1) == 0, "Objective includes service");
        }

        const SolveResult result = solver.solve(0);
        check(result.has_solution, "Best-cluster-path model is not feasible");
        check(std::abs(result.get_obj_value() - 1.0) < 1e-9,
              "A three-node, two-cluster path must change cluster exactly once");
        long long transition_uses = 0;
        for (const ArcValue<long long>& traversal : result.extract_solution().traversals) {
            if (neutral_arc_ids.count(traversal.id) != 0)
                transition_uses += traversal.value;
        }
        check(transition_uses == 1,
              "The solution did not expose the selected cluster-change Y");

        // Los registros sinteticos (cluster 0) conectan subproblemas, pero no
        // deben asignarse como aristas internas de ninguno de ellos.
        const Solution global_solution = result.extract_solution();
        ClusterSubProblemBuilder subproblem_builder(
            instance, super_graph, global_solution, {});
        std::vector<ClusterProblem> subproblems =
            subproblem_builder.get_subproblems();
        check(subproblems.size() == 2,
              "Synthetic cluster records changed the number of subproblems");
        for (const ClusterProblem& problem : subproblems) {
            check(problem.cluster > 0,
                  "A subproblem was created for synthetic cluster 0");
            check(physical_records(*problem.super_graph).size() == 1,
                  "A synthetic connector leaked into a cluster subproblem");
            check(problem.boundary.visits.size() == 1 &&
                      problem.boundary.optimized_visit_count() == 1,
                  "The global circuit was not represented as cluster visits");
            int orientations = 0;
            for (const SuperArc& arc : problem.super_graph->arcs()) {
                if (arc.edge_id < 0) continue;
                ++orientations;
                check(arc.zone == 1 && arc.pair >= 0,
                      "Both directions must retain the service assignment of their visit");
            }
            check(orientations == 2, "Expected two orientations of one undirected record");
        }

        ClusterSolutionMerger solution_merger(
            super_graph,
            instance,
            subproblems);
        for (ClusterProblem& problem : subproblems) {
            ClusterRCPPSolver subproblem_solver(
                *problem.super_graph, problem.boundary, problem.mapping.local_to_global_node);
            subproblem_solver.generate_MIP();
            const SolveResult subproblem_result = subproblem_solver.solve(0);
            check(subproblem_result.has_solution,
                  "A cluster subproblem is not feasible");
            solution_merger.add_solution(subproblem_result.extract_solution());
        }
        const Solution merged_solution = solution_merger.build_solution().solution;
        check(std::abs(merged_solution.objective - 18.0) < 1e-9,
              "The merged cluster solution has the wrong distance");

        const GraphSolution contracted = instance.contract_solution(
            super_graph.to_graph_solution(merged_solution));
        check(std::abs(contracted.objective - 18.0) < 1e-9 && contracted.service.size() == 2,
              "Contraction did not preserve original distance and service");

        Instance local_instance;
        local_instance.vehicles = 2;
        local_instance.nodes = 4;
        local_instance.deposit_nodes = {0, 1, 2, 3};
        local_instance.arcs.push_back({0, 1, -1, 7, 3});
        local_instance.arcs.push_back({2, 3, -1, 11, 4});
        const Graph local_graph(local_instance);
        const SuperGraph local_super_graph(local_graph, {}, {});
        ClusterBoundary boundary;
        boundary.visits = {
            {41,
             {ClusterPortalKind::GlobalDeposit, -1, 0},
             {ClusterPortalKind::GlobalDeposit, -1, 1}, {}, false, {}},
            {42,
             {ClusterPortalKind::NeutralInOut, -1, 2},
             {ClusterPortalKind::NeutralInOut, -1, 3}, {}, false, {}},
        };

        std::map<int, int> identity_mapping;
        for (int node = 0; node < local_super_graph.nodes_amount(); ++node)
            identity_mapping[node] = node;
        boundary.visits[1].entry.global_virtual_node = local_super_graph.super_arc_with_id(1)->from;
        boundary.visits[1].exit.global_virtual_node = local_super_graph.super_arc_with_id(1)->to;
        InspectableClusterRCPPSolver cluster_solver(local_super_graph, boundary, identity_mapping);
        cluster_solver.generate_MIP();
        const int departure_arc =
            local_super_graph.super_arcs_adj_depo_node().front()->id;
        check(cluster_solver.departure_bounds(departure_arc, 1).second == 1,
              "A cluster visit accepts more than one departure");
        const SolveResult cluster_result = cluster_solver.solve(0);
        check(cluster_result.has_solution,
              "Cluster solver rejected two paired visits");
        check(std::abs(cluster_result.get_obj_value() - 18.0) < 1e-9,
              "Cluster solver did not distribute service among visits");
        std::map<int, std::pair<int, int>> endpoints;
        for (const ArcValue<long long>& traversal :
             cluster_result.extract_solution().deposit_traversals) {
            if (traversal.value <= 0) continue;
            const SuperArc& arc =
                *local_super_graph.super_arc_with_id(traversal.id);
            if (traversal.from == -1)
                endpoints[traversal.vehicle].first =
                    local_super_graph.original_node(arc.to);
            if (traversal.to == -1)
                endpoints[traversal.vehicle].second =
                    local_super_graph.original_node(arc.from);
        }
        check(endpoints[1] == std::pair<int, int>(0, 1) &&
                  endpoints[2] == std::pair<int, int>(2, 3),
              "Cluster solver crossed the A1-A2 and A3-A4 visit pairs");
        return 0;
    } catch (const IloException& error) {
        std::cerr << "CPLEX test failure: " << error << '\n';
    } catch (const std::exception& error) {
        std::cerr << "Test failure: " << error.what() << '\n';
    }
    return 1;
}

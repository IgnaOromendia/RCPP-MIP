#include <io/MultiObjectiveSolutionWriter.h>
#include <graph/NeutralExpandedGraph.h>
#include <graph/SuperGraph.h>
#include <io/SolutionWriter.h>
#include <model/SolutionEulerCircuit.h>
#include <model/SolveResult.h>
#include <algorithm>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <system_error>
#include <unistd.h>

namespace fs = std::filesystem;

namespace {
bool existing_output(const fs::path& path) {
    const auto status = fs::symlink_status(path);
    if (!fs::exists(status)) return false;
    if (!fs::is_regular_file(status))
        throw std::invalid_argument("La salida debe ser un archivo regular: " + path.string());
    return true;
}

bool overlapping_outputs(const fs::path& output, const fs::path& route) {
    const auto dat_path = fs::weakly_canonical(output);
    const auto csv_path = fs::weakly_canonical(route);
    const auto [dat_part, csv_part] = std::mismatch(dat_path.begin(), dat_path.end(),
                                                    csv_path.begin(), csv_path.end());
    return dat_part == dat_path.end() || csv_part == csv_path.end();
}

class StagedOutput {
public:
    explicit StagedOutput(const fs::path& destination) : destination(destination) {
        fs::create_directories(destination.parent_path());
        existing_output(destination);
        auto pattern = (destination.parent_path() / ".multi-objective-XXXXXX").string();
        if (!mkdtemp(pattern.data()))
            throw std::system_error(errno, std::generic_category(), "No se pudo preparar " + destination.string());
        directory = pattern;
    }

    StagedOutput(const StagedOutput&) = delete;
    StagedOutput& operator=(const StagedOutput&) = delete;

    ~StagedOutput() {
        std::error_code error;
        if (!directory.empty()) fs::remove_all(directory, error);
    }

    std::ofstream open() const {
        std::ofstream stream;
        stream.exceptions(std::ios::failbit | std::ios::badbit);
        stream.open(directory / "new");
        return stream;
    }

    void publish() const { fs::rename(directory / "new", destination); }

    void publish_with(const StagedOutput& route) {
        const auto backup = directory / "previous";
        const bool had_previous = existing_output(destination);
        if (had_previous) fs::create_hard_link(destination, backup);

        publish();
        try {
            route.publish();
        } catch (...) {
            if (had_previous) {
                std::error_code error;
                fs::rename(backup, destination, error);
                if (error) {
                    directory.clear(); // Preserve the previous output for recovery.
                    throw fs::filesystem_error("No se pudo restaurar la solucion anterior", backup, destination, error);
                }
            } else {
                fs::remove(destination);
            }
            throw;
        }
    }

private:
    fs::path destination;
    fs::path directory;
};

void write_route(std::ostream& stream, const NeutralExpandedGraph& graph,
                 const SuperGraph& super_graph, const std::vector<ClusterSolutionArc>& circuit) {
    stream << "vehiculo,orden,nodo_origen,nodo_destino,cluster,cluster_efectivo,arista,servicio\n";
    for (std::size_t index = 0; index < circuit.size(); ++index) {
        const auto& step = circuit[index];
        if (step.kind == SolutionArcKind::Deposit) continue;
        const auto& arc = *super_graph.super_arc_with_id(step.id);
        if (arc.edge_id < 0 || arc.is_crossing_neutral) continue;
        const int from = graph.original_node_id(super_graph.original_node(arc.from));
        const int to = graph.original_node_id(super_graph.original_node(arc.to));
        stream << "1," << index + 1 << ',' << from + 1 << ',' << to + 1 << ','
               << graph.physical_cluster(arc.edge_id) << ',' << graph.edge_cluster(arc.edge_id) << ','
               << graph.original_edge_id(arc.edge_id) + 1 << ','
               << (step.kind == SolutionArcKind::Service) << '\n';
    }
}
}

int MultiObjectiveSolutionWriter::write(const SolveResult& result, int original_nodes,
        const fs::path& output_path, const fs::path& route_path) const try {
    const auto solution = result.extract_solution();
    const auto nodes = std::to_string(original_nodes);
    const auto output = output_path.empty()
        ? fs::path("data") / nodes / ("min_biobjective_path_" + nodes + ".dat")
        : output_path;
    const auto destination = fs::absolute(output);
    const bool output_exists = existing_output(destination);
    const auto route_destination = route_path.empty() ? fs::path{} : fs::absolute(route_path);
    if (!route_destination.empty()) {
        const bool route_exists = existing_output(route_destination);
        if (overlapping_outputs(destination, route_destination) ||
            (output_exists && route_exists && fs::equivalent(destination, route_destination)))
            throw std::invalid_argument("--output y --route-output deben identificar archivos separados");
    }

    const auto circuit = SolutionEulerCircuit(super_graph.nodes_amount(), solution).circuit();
    long double expanded_distance = 0;
    long double physical_distance = 0;
    long long crossings = 0;
    for (const auto& step : circuit) {
        if (step.kind == SolutionArcKind::Deposit) continue;
        const auto& arc = *super_graph.super_arc_with_id(step.id);
        expanded_distance += arc.cost;
        if (arc.edge_id >= 0 && !arc.is_crossing_neutral) physical_distance += arc.cost;
        if (arc.is_crossing_neutral && step.kind == SolutionArcKind::Traversal) ++crossings;
    }

    auto expanded = super_graph.to_graph_solution(solution);
    expanded.objective = static_cast<double>(physical_distance);
    const auto contracted = graph.contract_solution(expanded);

    StagedOutput dat_file(destination);
    auto dat = dat_file.open();
    dat << std::setprecision(std::numeric_limits<double>::max_digits10);
    SolutionWriter::write(dat, contracted);
    dat.close();

    if (!route_destination.empty()) {
        const StagedOutput route_file(route_destination);
        auto csv = route_file.open();
        write_route(csv, graph, super_graph, circuit);
        csv.close();
        dat_file.publish_with(route_file);
    } else {
        dat_file.publish();
    }

    std::cout << "MULTI_OBJECTIVE_PATH_RESULT distance="
              << std::setprecision(std::numeric_limits<double>::max_digits10)
              << static_cast<double>(expanded_distance)
              << " crossings=" << crossings << '\n';
    return 0;
} catch (const std::exception& error) {
    std::cerr << "Error: " << error.what() << '\n';
    return 1;
}

#include "../../lib/io/SolutionWriter.h"
#include <stdexcept>

namespace {
std::string node_name(int node) {
    return node == -1 ? "D" : std::to_string(node + 1);
}

template<class Value>
void write_values(std::ostream& output, const std::vector<ArcValue<Value>>& values, const char* name) {
    for (const auto& value : values)
        output << name << '_' << node_name(value.from) << '_' << node_name(value.to)
               << '_' << value.vehicle << " = " << value.value << '\n';
}

void write_values(
        std::ostream& output,
        const std::map<int, long long>& values,
        const char* name) {
    for (const auto& [edge_id, value] : values)
        output << name << '_' << edge_id + 1 << " = " << value << '\n';
}

template<class SolutionType>
void write_arc_sections(std::ostream& output, const SolutionType& solution) {
    output << "OBJ: " << solution.objective << "\n\n---- X ----\n";
    write_values(output, solution.service, "X");
    output << "\n---- Y ----\n";
    write_values(output, solution.traversals, "Y");
}
}

void SolutionWriter::write(std::ostream& output, const Solution& solution) {
    write_arc_sections(output, solution);
    output << "\n---- YDK & YKD ----\n";
    write_values(output, solution.deposit_traversals, "Y");
    output << "\n---- F ----\n";
    write_values(output, solution.flow, "F");
    output << "\n---- FDK ----\n";
    write_values(output, solution.deposit_flow, "F");
    if (!output) throw std::runtime_error("Error al escribir la solucion");
}

void SolutionWriter::write(std::ostream& output, const GraphSolution& solution) {
    write_arc_sections(output, solution);
    if (!output) throw std::runtime_error("Error al escribir la solucion");
}

std::filesystem::path SolutionWriter::resolve_output_path(
    int nodes, const std::filesystem::path& path, const std::string& filename_prefix) {
    if (!path.empty()) return path;
    const auto node_count = std::to_string(nodes);
    return std::filesystem::path("data") / node_count / (filename_prefix + "_" + node_count + ".dat");
}

template<class SolutionType>
void SolutionWriter::write_solution_file(const std::filesystem::path& path,
                                          const SolutionType& solution) {
    auto output = open_output_stream(path);
    write(output, solution);
    output.close();
}

template<class SolutionType>
std::filesystem::path SolutionWriter::write_solution_output(
    const SolutionType& solution, int nodes, const std::filesystem::path& path,
    const std::string& filename_prefix) {
    const auto destination = resolve_output_path(nodes, path, filename_prefix);
    if (destination.has_parent_path())
        std::filesystem::create_directories(destination.parent_path());
    write_solution_file(destination, solution);
    return destination;
}

void SolutionWriter::write_file(const std::string& path, const Solution& solution) {
    write_solution_file(path, solution);
}

void SolutionWriter::write_file(const std::string& path, const GraphSolution& solution) {
    write_solution_file(path, solution);
}

std::filesystem::path SolutionWriter::write_output(
    const Solution& solution,
    int nodes,
    const std::filesystem::path& path,
    const std::string& filename_prefix) {
    return write_solution_output(solution, nodes, path, filename_prefix);
}

std::filesystem::path SolutionWriter::write_output(
    const GraphSolution& solution,
    int nodes,
    const std::filesystem::path& path,
    const std::string& filename_prefix) {
    return write_solution_output(solution, nodes, path, filename_prefix);
}

#ifndef SOLUTION_WRITER_H
#define SOLUTION_WRITER_H

#include "../model/Solution.h"
#include <filesystem>
#include <fstream>
#include <ostream>
#include <string>
#include <vector>

class NeutralExpandedGraph;
class SuperGraph;
struct ClusterSolutionArc;

class SolutionWriter {
public:
    static void write(std::ostream& output, const Solution& solution);
    static void write(std::ostream& output, const GraphSolution& solution);
    static void write_file(const std::string& path, const Solution& solution);
    static void write_file(const std::string& path, const GraphSolution& solution);
    static std::filesystem::path write_output(
        const Solution& solution,
        int nodes,
        const std::filesystem::path& path = {},
        const std::string& filename_prefix = "min_dist");
    static std::filesystem::path write_output(
        const GraphSolution& solution,
        int nodes,
        const std::filesystem::path& path = {},
        const std::string& filename_prefix = "min_dist");

protected:
    static std::filesystem::path resolve_output_path(
        int nodes, const std::filesystem::path& path, const std::string& filename_prefix);

    static std::ofstream open_output_stream(
        const std::filesystem::path& path,
        std::ios::iostate exceptions = std::ios::failbit | std::ios::badbit) {
        std::ofstream output;
        output.exceptions(exceptions);
        output.open(path);
        return output;
    }

    static constexpr char segment_columns[] = "vehiculo,orden,nodo_origen,nodo_destino";

    template<class Position>
    static void write_segment_prefix(std::ostream& output, int vehicle, Position position,
                                     int original_from, int original_to) {
        output << vehicle << ',' << position << ',' << original_from + 1 << ',' << original_to + 1;
    }

    static void write_route(std::ostream& output, const NeutralExpandedGraph& graph,
                            const SuperGraph& super_graph,
                            const std::vector<ClusterSolutionArc>& circuit);

private:
    template<class SolutionType>
    static void write_solution_file(const std::filesystem::path& path, const SolutionType& solution);

    template<class SolutionType>
    static std::filesystem::path write_solution_output(
        const SolutionType& solution, int nodes, const std::filesystem::path& path,
        const std::string& filename_prefix);
};

#endif

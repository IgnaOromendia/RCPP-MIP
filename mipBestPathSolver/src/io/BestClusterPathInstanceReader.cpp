#include <io/BestClusterPathInstanceReader.h>
#include <io/ClusterAssignmentReader.h>
#include <io/InstanceReader.h>
#include <fstream>
#include <stdexcept>

std::optional<BestClusterPathInput> BestClusterPathInstanceReader::read(
        int argc, const char* const* argv, std::ostream& errors) {
    if (argc < 5 || (argc - 3) % 2 != 0) {
        errors << "Uso: bestClusterPathExec <input.dat> <curvas.dat> --clusters <graph-clusters.dat>"
                  " [--neutral-nodes <neutral-nodes.dat>] [--output <salida.dat>]"
                  " [--sorter-output <salida-supergrafo.dat>] [--route-output <segmentos.csv>]\n";
        return std::nullopt;
    }

    BestClusterPathInput input;
    std::string clusters_path, neutral_path;
    for (int arg = 3; arg < argc; arg += 2) {
        const std::string option = argv[arg];
        std::string* path;
        if (option == "--clusters") path = &clusters_path;
        else if (option == "--neutral-nodes") path = &neutral_path;
        else if (option == "--output") path = &input.output_path;
        else if (option == "--sorter-output") path = &input.sorter_output_path;
        else if (option == "--route-output") path = &input.route_output_path;
        else throw std::invalid_argument("Opcion desconocida: " + option);

        if (!path->empty()) throw std::invalid_argument("Opcion duplicada: " + option);
        *path = argv[arg + 1];
        if (path->empty()) throw std::invalid_argument("Falta valor para " + option);
    }
    if (clusters_path.empty()) throw std::invalid_argument("Falta --clusters");

    input.instance = read_files(argv[1], argv[2], clusters_path, neutral_path);
    return input;
}

Instance BestClusterPathInstanceReader::read(std::istream& graph, std::istream& turns,
        std::istream& clusters, std::istream* neutral_nodes) {
    Instance result = InstanceReader::read(graph, turns);
    if (result.vehicles != 1)
        throw std::invalid_argument("bestClusterPath requiere exactamente un vehiculo");
    ClusterAssignmentReader::read(result, clusters, neutral_nodes);
    return result;
}
Instance BestClusterPathInstanceReader::read_files(const std::string& graph_path,
        const std::string& turns_path, const std::string& clusters_path,
        const std::string& neutral_path) {
    std::ifstream graph(graph_path), turns(turns_path), clusters(clusters_path), neutral;
    if (!graph) throw std::runtime_error("Error al abrir " + graph_path);
    if (!turns) throw std::runtime_error("Error al abrir " + turns_path);
    if (!clusters) throw std::runtime_error("Error al abrir " + clusters_path);
    if (!neutral_path.empty()) {
        neutral.open(neutral_path);
        if (!neutral) throw std::runtime_error("Error al abrir " + neutral_path);
    }
    return read(graph, turns, clusters, neutral_path.empty() ? nullptr : &neutral);
}

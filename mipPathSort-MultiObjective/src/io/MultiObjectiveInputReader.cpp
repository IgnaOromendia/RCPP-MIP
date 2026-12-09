#include <io/BestClusterPathInstanceReader.h>
#include <io/MultiObjectiveInputReader.h>
#include <charconv>
#include <cmath>
#include <exception>
#include <stdexcept>
#include <string>

std::optional<MultiObjectiveInput> MultiObjectiveInputReader::read(
        int argc, const char* const* argv, std::ostream& errors) const {
    if (argc < 3) {
        errors << "Uso: MultiObjectivePathExec <input.dat> <curvas.dat>"
                  " --clusters <graph-clusters.dat> --order <0|1>"
                  " [--neutral-nodes <neutral-nodes.dat>]"
                  " [--max-degradation-percent <porcentaje>]"
                  " [--output <salida.dat>] [--route-output <recorrido.csv>]\n";
        return std::nullopt;
    }

    try {
        std::string clusters_path, neutral_path, order, degradation_percent;
        std::string output_path, route_output_path;
        for (int arg = 3; arg < argc; arg += 2) {
            const std::string option = argv[arg];
            std::string* value;
            if (option == "--clusters")
                value = &clusters_path;
            else if (option == "--neutral-nodes")
                value = &neutral_path;
            else if (option == "--order")
                value = &order;
            else if (option == "--max-degradation-percent")
                value = &degradation_percent;
            else if (option == "--output")
                value = &output_path;
            else if (option == "--route-output")
                value = &route_output_path;
            else
                throw std::invalid_argument("Opcion desconocida: " + option);

            if (!value->empty())
                throw std::invalid_argument("Opcion duplicada: " + option);
            if (arg + 1 == argc)
                throw std::invalid_argument("Falta valor para " + option);
            *value = argv[arg + 1];
            if (value->empty() || value->compare(0, 2, "--") == 0)
                throw std::invalid_argument("Falta valor para " + option);
        }
        if (clusters_path.empty())
            throw std::invalid_argument("Falta --clusters");
        if (order.empty())
            throw std::invalid_argument("Falta --order");
        if (order != "0" && order != "1")
            throw std::invalid_argument("--order debe ser 0 o 1");

        double percent = 10.0;
        if (!degradation_percent.empty()) {
            const char* begin = degradation_percent.data();
            const char* end = begin + degradation_percent.size();
            const auto parsed = std::from_chars(begin, end, percent);
            if (parsed.ec != std::errc{} || parsed.ptr != end ||
                !std::isfinite(percent) || percent < 0.0)
                throw std::invalid_argument("--max-degradation-percent debe ser un decimal finito mayor o igual a 0");
        }

        return MultiObjectiveInput{
            BestClusterPathInstanceReader::read_files(argv[1], argv[2], clusters_path, neutral_path),
            order == "0" ? 0 : 1,
            percent / 100.0,
            output_path,
            route_output_path
        };
    } catch (const std::exception& error) {
        errors << "Error: " << error.what() << '\n';
        return std::nullopt;
    }
}

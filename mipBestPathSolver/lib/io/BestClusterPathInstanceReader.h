#ifndef BEST_CLUSTER_PATH_INSTANCE_READER_H
#define BEST_CLUSTER_PATH_INSTANCE_READER_H
#include <model/Instance.h>
#include <istream>
#include <optional>
#include <ostream>
#include <string>

struct BestClusterPathInput {
    Instance instance;
    std::string output_path;
    std::string sorter_output_path;
    std::string route_output_path;
};

class BestClusterPathInstanceReader {
public:
    // Prints usage and returns no input for an invalid argument count.
    static std::optional<BestClusterPathInput> read(int argc, const char* const* argv,
                                                   std::ostream& errors);
    static Instance read(std::istream& graph, std::istream& turns,
                         std::istream& clusters, std::istream* neutral_nodes = nullptr);
    static Instance read_files(const std::string& graph_path,
                               const std::string& turns_path,
                               const std::string& clusters_path,
                               const std::string& neutral_path = "");
};
#endif

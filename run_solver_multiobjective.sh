#!/usr/bin/env bash

set -euo pipefail

if [[ $# -lt 3 || ( "$3" != 0 && "$3" != 1 ) ]]; then
    echo "Uso: $0 <mapa> <porcentaje_aristas> <orden: 0|1> [porcentaje_degradacion (default: 10)] [opciones del generador]" >&2
    exit 1
fi

map_name="$1"
percentage="$2"
order="$3"
shift 3

degradation_percent=10
if [[ $# -gt 0 && "$1" != --* && "$1" != -h ]]; then
    degradation_percent="$1"
    shift
fi

cluster_strategy="${RCPP_CLUSTER_STRATEGY:-streets}"
if [[ "$cluster_strategy" != streets && "$cluster_strategy" != bfs ]]; then
    echo "Error: estrategia de clusters invalida: $cluster_strategy" >&2
    exit 1
fi
if [[ ! "$map_name" =~ ^[A-Za-z0-9][A-Za-z0-9_-]*$ ]]; then
    echo "Error: nombre de mapa invalido: $map_name" >&2
    exit 1
fi

graph="data/generator/input/${map_name}.dat"
turns="data/generator/input/${map_name}.turns.dat"
source_coordinates="data/generator/coordinates/nodes_${map_name}.dat"
node_mapping="data/generator/mappings/nodes_${map_name}.dat"
osm_neutral_nodes="data/generator/mappings/neutral_nodes_${map_name}.dat"
osm="data/generator/osm/${map_name}.osm"

if [[ ! -f "$graph" || ! -f "$turns" || ! -f "$source_coordinates" || ! -f "$node_mapping" \
      || ( "$cluster_strategy" == streets && ( ! -f "$osm" || ! -f "$osm_neutral_nodes" ) ) ]]; then
    python3 generator/mapToOsmGraph.py "$map_name" --sin-grilla "$@"
fi

nodes=$(awk 'NR == 1 { print $2; exit }' "$graph")
output_directory="data/${map_name}/multiobjective_${order}/${cluster_strategy}"
clusters="${output_directory}/graph_clusters_${nodes}.dat"
neutral_nodes="${output_directory}/graph_${nodes}.cluster-neutral-nodes.dat"
coordinates="${output_directory}/graph_${nodes}.coords.csv"
solution="${output_directory}/min_biobjective_path_${nodes}_order_${order}.dat"
segments="${output_directory}/route_segments_${nodes}_order_${order}.csv"
animation="${output_directory}/route_${nodes}_order_${order}.html"

mkdir -p "$output_directory"
awk '
    BEGIN { print "node_id,x,y" }
    FILENAME == ARGV[1] { internal_id[$1] = $2; next }
    !($1 in internal_id) {
        printf "Error: no hay ID interno para el nodo OSM %s\n", $1 > "/dev/stderr"
        invalid = 1
        next
    }
    { print internal_id[$1] "," $2 "," $3 }
    END { exit invalid }
' "$node_mapping" "$source_coordinates" > "$coordinates"

cluster_options=(--strategy "$cluster_strategy")
if [[ "$cluster_strategy" == streets ]]; then
    cluster_options+=(--osm "$osm" --node-mapping "$node_mapping" --neutral-nodes "$osm_neutral_nodes")
fi
python3 clusterGeneration/generate_clusters.py --graph-only \
    --graph "$graph" --nodes "$nodes" --percentage "$percentage" \
    --coords "$coordinates" --neutral-nodes-output "$neutral_nodes" \
    --output "$clusters" "${cluster_options[@]}"

make -s -C mipPathSort-MultiObjective
./build/MultiObjectivePathExec "$graph" "$turns" \
    --clusters "$clusters" --neutral-nodes "$neutral_nodes" --order "$order" \
    --max-degradation-percent "$degradation_percent" \
    --output "$solution" --route-output "$segments"
python3 tools/generate_route_html.py "$nodes" \
    --segments "$segments" --coords "$coordinates" --output "$animation" \
    --neutral-nodes "$neutral_nodes" --title "Recorrido multiobjetivo · ${map_name} · orden ${order}"

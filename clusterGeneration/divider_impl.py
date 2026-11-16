"""Algorithm described by algoritmo-cluster.md."""

from __future__ import annotations

from collections import Counter, defaultdict, deque
from dataclasses import dataclass, replace
import math

if __package__:
    from .model import CoordinateGeometry, Edge, PartitionResult, edge_key, node_sort_key
    from .partition_common import attach_optional, edge_incidence, generation_limit, prepare_partition
else:
    from model import CoordinateGeometry, Edge, PartitionResult, edge_key, node_sort_key
    from partition_common import attach_optional, edge_incidence, generation_limit, prepare_partition


def _local_components(
    edges: list[Edge], neutral: set[str], positions: set[int] | None = None,
    *, boundary_positions: set[int], incident: dict[str, list[int]] | None = None,
) -> list[set[int]]:
    """Traverse incidence once per enabled node, without building edge pairs."""
    selected = set(range(len(edges))) if positions is None else set(positions)
    unseen = selected - boundary_positions
    if incident is None:
        incident = edge_incidence(edges)
    visited_nodes = set(neutral)
    result = []
    while unseen:
        start = min(unseen)
        component = {start}
        pending = deque([start])
        unseen.remove(start)
        while pending:
            edge = edges[pending.popleft()]
            for node in (edge.source, edge.target):
                if node in visited_nodes:
                    continue
                visited_nodes.add(node)
                for neighbour in incident[node]:
                    if neighbour in unseen:
                        unseen.remove(neighbour)
                        component.add(neighbour)
                        pending.append(neighbour)
        result.append(component)
    return result


def _distance(coordinates: dict[str, tuple[float, float]], source: str,
              target: str) -> float:
    x1, y1 = coordinates[source]
    x2, y2 = coordinates[target]
    latitude = math.radians((x1 + x2) / 2)
    return math.hypot(x2 - x1, (y2 - y1) * math.cos(latitude))


def _boundary_name(
    edge: Edge, street_names: dict[tuple[str, str], str],
    reasons: dict[int, set[str]],
) -> str:
    name = street_names.get(edge_key(edge.source, edge.target))
    if name:
        return f"street:{name}"
    shared = reasons.get(int(edge.source), set()) & reasons.get(int(edge.target), set())
    dividers = sorted(reason for reason in shared if reason.startswith("divider_"))
    return dividers[0] if dividers else f"edge:{edge.index}"


@dataclass(frozen=True)
class Boundary:
    length: float
    first_position: int
    label: str
    nodes: set[str]


def _bordering_boundaries(
    edges: list[Edge], component: set[int], boundary_positions: set[int],
    street_names: dict[tuple[str, str], str], reasons: dict[int, set[str]],
    coordinates: dict[str, tuple[float, float]],
) -> list[Boundary]:
    component_nodes = {
        node for position in component
        for node in (edges[position].source, edges[position].target)
    }
    grouped: dict[str, list[int]] = defaultdict(list)
    for position in boundary_positions:
        edge = edges[position]
        if edge.source in component_nodes or edge.target in component_nodes:
            grouped[_boundary_name(edge, street_names, reasons)].append(position)
    result = []
    for label, positions in grouped.items():
        nodes = {
            node for position in positions
            for node in (edges[position].source, edges[position].target)
        }
        length = sum(
            _distance(coordinates, edges[position].source, edges[position].target)
            for position in positions
        )
        result.append(Boundary(length, min(positions), label, nodes))
    return sorted(result, key=lambda boundary: (
        -boundary.length, boundary.first_position, boundary.label,
    ))


def _named_components(
    edges: list[Edge], component: set[int],
    street_names: dict[tuple[str, str], str],
) -> dict[str, list[set[int]]]:
    by_name: dict[str, set[int]] = defaultdict(set)
    for position in component:
        name = street_names.get(edge_key(edges[position].source, edges[position].target))
        if name:
            by_name[name].add(position)
    result: dict[str, list[set[int]]] = {}
    for name, positions in by_name.items():
        incident: dict[str, set[int]] = defaultdict(set)
        for position in positions:
            incident[edges[position].source].add(position)
            incident[edges[position].target].add(position)
        unseen = set(positions)
        visited_nodes = set()
        groups = []
        while unseen:
            start = min(unseen)
            group = {start}
            pending = deque([start])
            unseen.remove(start)
            while pending:
                edge = edges[pending.popleft()]
                for node in (edge.source, edge.target):
                    if node in visited_nodes:
                        continue
                    visited_nodes.add(node)
                    for neighbour in incident[node] & unseen:
                        unseen.remove(neighbour)
                        group.add(neighbour)
                        pending.append(neighbour)
            groups.append(group)
        result[name] = groups
    return result


def _street_adjacency(edges: list[Edge], positions: set[int]) -> dict[str, list[str]]:
    adjacency = defaultdict(list)
    for position in positions:
        edge = edges[position]
        adjacency[edge.source].append(edge.target)
        adjacency[edge.target].append(edge.source)
    return {node: sorted(neighbours, key=node_sort_key)
            for node, neighbours in adjacency.items()}


def _node_path(adjacency: dict[str, list[str]], source: str,
               target: str) -> list[str] | None:
    previous = {source: None}
    pending = deque([source])
    while pending:
        current = pending.popleft()
        if current == target:
            break
        for following in adjacency.get(current, ()):
            if following not in previous:
                previous[following] = current
                pending.append(following)
    if target not in previous:
        return None
    path = []
    current: str | None = target
    while current is not None:
        path.append(current)
        current = previous[current]
    return list(reversed(path))


def _path_through(
    adjacency: dict[str, list[str]], source: str, middle: str, target: str,
) -> list[str] | None:
    left = _node_path(adjacency, source, middle)
    right = _node_path(adjacency, middle, target)
    if left is None or right is None:
        return None
    path = left + right[1:]
    return path if len(path) == len(set(path)) else None


def _path_positions(
    edges: list[Edge], positions: set[int], path: list[str],
) -> set[int]:
    traversed = {
        edge_key(source, target) for source, target in zip(path, path[1:])
    }
    return {
        position for position in positions
        if edge_key(edges[position].source, edges[position].target) in traversed
    }


@dataclass
class StreetGroup:
    name: str
    positions: set[int]
    starts: set[str]
    ends: set[str]
    adjacency: dict[str, list[str]]


def _prepare_street_groups(
    edges: list[Edge], component: set[int], neutral: set[str],
    street_names: dict[tuple[str, str], str], selected_nodes: set[str],
    selected_label: str, label_by_node: dict[str, set[str]],
) -> dict[str, list[StreetGroup]]:
    named = _named_components(edges, component, street_names)
    groups_by_node: dict[str, list[StreetGroup]] = defaultdict(list)
    for name, groups in named.items():
        for group in groups:
            nodes = {
                node for position in group
                for node in (edges[position].source, edges[position].target)
            }
            starts = nodes & selected_nodes
            internal = nodes - neutral
            if not starts or not internal:
                continue
            degree: dict[str, int] = defaultdict(int)
            for position in group:
                degree[edges[position].source] += 1
                degree[edges[position].target] += 1
            street_ends = {node for node, value in degree.items() if value == 1}
            ends = street_ends | {
                node for node in nodes & neutral
                if label_by_node[node] - {selected_label}
            }
            street = StreetGroup(name, group, starts, ends,
                                 _street_adjacency(edges, group))
            for node in internal:
                groups_by_node[node].append(street)
    return groups_by_node


def _candidate_order(
    nodes, coordinates: dict[str, tuple[float, float]], center: tuple[float, float],
) -> list[str]:
    # Steps 5 and 7-9: longitude is the horizontal coordinate. Start at the
    # candidate nearest the centroid, then alternate right and left.
    horizontal = sorted(
        nodes,
        key=lambda node: (coordinates[node][1], coordinates[node][0], node_sort_key(node)),
    )
    middle = min(
        horizontal,
        key=lambda node: (math.dist(coordinates[node], center), node_sort_key(node)),
    )
    middle_index = horizontal.index(middle)
    candidate_order = [middle]
    offset = 1
    while middle_index + offset < len(horizontal) or middle_index - offset >= 0:
        if middle_index + offset < len(horizontal):
            candidate_order.append(horizontal[middle_index + offset])
        if middle_index - offset >= 0:
            candidate_order.append(horizontal[middle_index - offset])
        offset += 1

    return candidate_order


def _evaluate_cut(edges, component, neutral, boundary_positions, street,
                  source, candidate, target, incident):
    path = _path_through(street.adjacency, source, candidate, target)
    if path is None or any(node in neutral for node in path[1:-1]):
        return None
    divider_positions = _path_positions(edges, street.positions, path)
    parts = _local_components(
        edges, neutral | set(path), component,
        boundary_positions=boundary_positions | divider_positions, incident=incident,
    )
    if len(parts) >= 2:
        return path, divider_positions, parts
    return None


def _choose_divider(
    edges: list[Edge], component: set[int], neutral: set[str],
    boundary_positions: set[int], coordinates: dict[str, tuple[float, float]],
    street_names: dict[tuple[str, str], str], reasons: dict[int, set[str]],
    incident: dict[str, list[int]],
) -> tuple[list[str], set[int], list[set[int]]] | None:
    boundaries = _bordering_boundaries(
        edges, component, boundary_positions, street_names, reasons, coordinates
    )
    if not boundaries:
        return None
    selected = boundaries[0]
    label_by_node: dict[str, set[str]] = defaultdict(set)
    for boundary in boundaries:
        for node in boundary.nodes:
            label_by_node[node].add(boundary.label)

    component_nodes = {
        node for position in component
        for node in (edges[position].source, edges[position].target)
    }
    center = (
        sum(coordinates[node][0] for node in component_nodes) / len(component_nodes),
        sum(coordinates[node][1] for node in component_nodes) / len(component_nodes),
    )
    groups_by_node = _prepare_street_groups(
        edges, component, neutral, street_names,
        selected.nodes, selected.label, label_by_node,
    )
    if not groups_by_node:
        return None
    for candidate in _candidate_order(groups_by_node, coordinates, center):
        groups = sorted(groups_by_node[candidate],
                        key=lambda street: (min(street.positions), street.name))
        for street in groups:
            for source in sorted(street.starts, key=node_sort_key):
                for target in sorted(street.ends, key=node_sort_key):
                    if target == source:
                        continue
                    cut = _evaluate_cut(edges, component, neutral, boundary_positions,
                                        street, source, candidate, target, incident)
                    if cut is not None:
                        return cut
    return None


def _boundary_memberships(
    edges: list[Edge], boundary_labels: dict[int, tuple[str, str]],
    incident: dict[str, set[int]],
) -> dict[int, tuple[int, ...]]:
    """Find adjacent neighborhoods along each connected corridor."""
    by_node = defaultdict(list)
    for position, label in boundary_labels.items():
        edge = edges[position]
        for node in (edge.source, edge.target):
            by_node[label, node].append(position)

    memberships = {}
    unseen = set(boundary_labels)
    for start, label in boundary_labels.items():
        if start not in unseen:
            continue
        pending = [start]
        unseen.remove(start)
        adjacent = set()
        for position in pending:
            edge = edges[position]
            for node in (edge.source, edge.target):
                adjacent.update(incident[node])
                for neighbour in by_node[label, node]:
                    if neighbour in unseen:
                        unseen.remove(neighbour)
                        pending.append(neighbour)
        for position in pending:
            memberships[position] = tuple(sorted(adjacent))
    return memberships


def _street_endpoints(
    edges: list[Edge], component: set[int], neutral: set[str],
    names: dict[tuple[str, str], str],
) -> tuple[str, str] | None:
    links = {edge_key(edges[pos].source, edges[pos].target) for pos in component}
    # The component is already connected. A connected graph with two leaves,
    # no loops and no degree above two is a single physical path.
    if any(source == target for source, target in links):
        return None
    degree = Counter(node for link in links for node in link)
    ends = {node for node, count in degree.items() if count == 1}
    if len(ends) != 2 or max(degree.values()) > 2 or ends != neutral.intersection(degree):
        return None
    if len(links) > 1:
        street_names = {names.get(link) for link in links}
        if len(street_names) != 1 or not all(street_names):
            return None
    first, second = sorted(ends, key=node_sort_key)
    return first, second


def _absorb_street_components(
    edges: list[Edge], components: list[set[int]], neutral: set[str],
    names: dict[tuple[str, str], str], boundary_ids: set[int], limit: int,
    assignments: list[int],
) -> int:
    candidates = {}
    incident: dict[str, set[int]] = defaultdict(set)
    sizes = [0] + [len(component) for component in components]
    # Components are already sorted by their smallest original record ID.
    for cluster, component in enumerate(components, start=1):
        if all(edges[pos].index not in boundary_ids for pos in component):
            ends = _street_endpoints(edges, component, neutral, names)
            if ends is not None:
                candidates[cluster] = ends
                continue
        for pos in component:
            edge = edges[pos]
            if edge.index not in boundary_ids:
                incident[edge.source].add(cluster)
                incident[edge.target].add(cluster)

    for cluster, (first, second) in candidates.items():
        for target in sorted(incident[first] & incident[second]):
            if sizes[target] + sizes[cluster] <= limit:
                for pos in components[cluster - 1]:
                    assignments[pos] = target
                sizes[target] += sizes[cluster]
                sizes[cluster] = 0
                break
    return max(sizes)


def _classify_boundaries(
    all_edges: list[Edge], required_boundary_ids: set[int],
    reasons: dict[int, set[str]], names: dict[tuple[str, str], str],
) -> dict[int, tuple[str, str]]:
    boundary_labels = {}
    for graph_position, edge in enumerate(all_edges):
        shared = reasons.get(int(edge.source), set()) & reasons.get(int(edge.target), set())
        dividers = sorted(reason for reason in shared if reason.startswith("divider_"))
        if dividers:
            boundary_labels[graph_position] = ("divider", dividers[0])
        elif edge.index in required_boundary_ids or shared & {"avenida", "primary"}:
            name = names.get(edge_key(edge.source, edge.target))
            boundary_labels[graph_position] = ("street", name or "")

    return boundary_labels


def _assignment_seeds(edges, assignments, all_edges, memberships,
                      required_boundary_ids, zones):
    seeds = [(edge, cluster) for edge, cluster in zip(edges, assignments) if cluster]
    # A shared road can propagate reachability to optional records. Its
    # physical label is written only after positive assignment is complete.
    for graph_position, clusters in memberships.items():
        if clusters:
            edge = all_edges[graph_position]
            if edge.index in required_boundary_ids or (zones is not None and not zones[graph_position]):
                seeds.append((edge, clusters[0]))
    if not seeds:
        raise ValueError("Streets no encontro barrios adyacentes a las fronteras")
    return zip(*seeds)


def _apply_shared_boundaries(all_edges, all_assignments, memberships, reasons):
    for graph_position, clusters in memberships.items():
        if len(clusters) < 2:
            continue
        all_edges[graph_position] = replace(all_edges[graph_position], shared_clusters=clusters)
        all_assignments[graph_position] = -1
        for node in (all_edges[graph_position].source, all_edges[graph_position].target):
            reasons.setdefault(int(node), set()).add("frontera_compartida")


def straight_divider_clusters(
    geometry: CoordinateGeometry, percentage: float,
    neutral_node_data: dict[int, tuple[str, ...]],
    street_names: dict[tuple[str, str], str] | None = None,
) -> PartitionResult:
    if not geometry.coordinates:
        raise ValueError("el algoritmo requiere --coords")
    prepared = prepare_partition(geometry)
    edges = prepared.required
    maximum_cluster_edges = generation_limit(len(edges), percentage)
    reasons = {
        node: set(values) for node, values in neutral_node_data.items()
        if (
            {"avenida", "primary"} & set(values)
            or any(value.startswith("divider_") for value in values)
        )
    }
    names = street_names or {}
    neutral = {str(node) for node in reasons}
    boundary_positions = {
        required_position for required_position, edge in enumerate(edges)
        if edge.source in neutral and edge.target in neutral
    }
    components = _local_components(
        edges, neutral, boundary_positions=boundary_positions, incident=prepared.required_incident,
    )
    divider_count = 0
    while components:
        largest = min(components, key=lambda item: (-len(item), min(item)))
        if len(largest) <= maximum_cluster_edges:
            break
        divider = _choose_divider(
            edges, largest, neutral, boundary_positions,
            geometry.coordinates, names, reasons, prepared.required_incident,
        )
        if divider is None:
            raise ValueError(
                "no existe una calle recta que divida el cluster mas grande "
                f"sin superar el limite de {maximum_cluster_edges} aristas"
            )
        path, path_positions, parts = divider
        divider_count += 1
        label = f"divider_{divider_count}"
        for node in path:
            reasons.setdefault(int(node), set()).update(("divider", label))
        neutral.update(path)
        boundary_positions.update(path_positions)
        components.remove(largest)
        components.extend(parts)

    components.sort(key=min)
    assignments = [0] * len(edges)
    for cluster, component in enumerate(components, start=1):
        for required_position in component:
            assignments[required_position] = cluster

    all_edges = prepared.edges
    required_boundary_ids = {edges[required_position].index
                             for required_position in boundary_positions}
    boundary_labels = _classify_boundaries(all_edges, required_boundary_ids, reasons, names)

    maximum = _absorb_street_components(
        edges, components, neutral, names,
        {all_edges[pos].index for pos in boundary_labels}, maximum_cluster_edges,
        assignments,
    )
    incident: dict[str, set[int]] = defaultdict(set)
    for edge, cluster in zip(edges, assignments):
        if cluster:
            incident[edge.source].add(cluster)
            incident[edge.target].add(cluster)
    memberships = _boundary_memberships(all_edges, boundary_labels, incident)
    seed_edges, seed_clusters = _assignment_seeds(
        edges, assignments, all_edges, memberships, required_boundary_ids, geometry.zones,
    )
    all_edges, all_assignments = attach_optional(
        all_edges, prepared.incident, seed_edges, seed_clusters,
    )
    _apply_shared_boundaries(all_edges, all_assignments, memberships, reasons)

    normalized = {node: tuple(sorted(values)) for node, values in reasons.items()}
    return PartitionResult(all_edges, all_assignments, maximum, normalized, divider_count)

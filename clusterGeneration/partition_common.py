"""Graph preparation and required-edge size policy shared by both strategies."""

from collections import defaultdict
from collections.abc import Sequence
from dataclasses import dataclass
import heapq
import math

if __package__:
    from .model import CoordinateGeometry, Edge
else:
    from model import CoordinateGeometry, Edge


def validate_percentage(percentage: float) -> None:
    if not 0 < percentage <= 100:
        raise ValueError("el porcentaje debe estar entre 0 y 100")


def generation_limit(required_count: int, percentage: float) -> int:
    validate_percentage(percentage)
    limit = math.floor(required_count * percentage / 100)
    if limit < 1:
        raise ValueError("el porcentaje es demasiado pequeno para un cluster de una arista")
    return limit


def required_record_count(geometry: CoordinateGeometry) -> int:
    if geometry.zones is None:
        return len(geometry.original_edges)
    if len(geometry.zones) != len(geometry.original_edges):
        raise ValueError("las zonas no coinciden con las aristas del grafo")
    return sum(zone != 0 for zone in geometry.zones)


def edge_incidence(edges: list[Edge]) -> dict[str, list[int]]:
    incident = defaultdict(list)
    for position, edge in enumerate(edges):
        incident[edge.source].append(position)
        incident[edge.target].append(position)
    return incident


def geographic_distance(coordinates: dict[str, tuple[float, float]],
                        source: str, target: str) -> float:
    x1, y1 = coordinates[source]
    x2, y2 = coordinates[target]
    latitude = math.radians((x1 + x2) / 2)
    return math.hypot(x2 - x1, (y2 - y1) * math.cos(latitude))


@dataclass
class PreparedPartition:
    edges: list[Edge]
    required: list[Edge]
    incident: dict[str, list[int]]
    required_incident: dict[str, list[int]]


def prepare_partition(geometry: CoordinateGeometry) -> PreparedPartition:
    required_record_count(geometry)  # Validate directly constructed geometries too.
    edges = [Edge(record_id, source, target, 1, 0, 0)
             for record_id, (source, target) in enumerate(geometry.original_edges, 1)]
    required = (edges if geometry.zones is None else
                [edge for edge, zone in zip(edges, geometry.zones) if zone != 0])
    if not required:
        raise ValueError("el grafo no contiene aristas en la zona obligatoria")
    incident = edge_incidence(edges)
    return PreparedPartition(edges, required, incident,
                             incident if len(required) == len(edges) else edge_incidence(required))


def attach_optional(
    edges: list[Edge], incident: dict[str, list[int]],
    required: Sequence[Edge], assignments: Sequence[int],
    coordinates: dict[str, tuple[float, float]],
) -> tuple[list[Edge], list[int]]:
    """Assign edge midpoints by network distance to the seeded interiors.

    Proximity ignores traffic directions. Coordinate-free BFS retains unit
    lengths. Shared boundaries are traversable, without an exclusive seed.
    """
    lengths = [geographic_distance(coordinates, edge.source, edge.target)
               if coordinates else 1.0 for edge in edges]
    fixed = {edge.index: cluster for edge, cluster in zip(required, assignments)}
    best: dict[str, tuple[float, int]] = {}
    pending = []
    for edge in required:
        cluster = fixed[edge.index]
        for node in (edge.source, edge.target):
            candidate = (0.0, cluster)
            if node not in best or candidate < best[node]:
                best[node] = candidate
                heapq.heappush(pending, (*candidate, node))
    while pending:
        distance, cluster, node = heapq.heappop(pending)
        if best[node] != (distance, cluster):
            continue
        for position in incident[node]:
            edge = edges[position]
            neighbour = edge.target if node == edge.source else edge.source
            candidate = (distance + lengths[position], cluster)
            if neighbour not in best or candidate < best[neighbour]:
                best[neighbour] = candidate
                heapq.heappush(pending, (*candidate, neighbour))

    result = []
    for edge in edges:
        if edge.source not in best or edge.target not in best:
            raise ValueError("hay una arista opcional desconectada de la zona obligatoria")
        # Half the optional's length is common to both approaches to its midpoint.
        result.append(fixed[edge.index] if edge.index in fixed else
                      min(best[edge.source], best[edge.target])[1])
    return edges, result



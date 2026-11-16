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
) -> tuple[list[Edge], list[int]]:
    best: list[tuple[int, int] | None] = [None] * len(edges)
    pending = []
    for edge, cluster in zip(required, assignments):
        best[edge.index - 1] = (0, cluster)
        heapq.heappush(pending, (0, cluster, edge.index - 1))
    while pending:
        distance, cluster, position = heapq.heappop(pending)
        if best[position] != (distance, cluster):
            continue
        edge = edges[position]
        neighbours = {
            neighbour for node in (edge.source, edge.target)
            for neighbour in incident[node]
        }
        for neighbour in neighbours:
            candidate = (distance + 1, cluster)
            if best[neighbour] is None or candidate < best[neighbour]:
                best[neighbour] = candidate
                heapq.heappush(pending, (*candidate, neighbour))
    if any(value is None for value in best):
        raise ValueError("hay una arista opcional desconectada de la zona obligatoria")

    return edges, [value[1] for value in best if value is not None]



"""Deterministic BFS partitions of required edges, bounded by percentage."""

from collections import deque
if __package__:
    from .model import PartitionResult
    from .partition_common import attach_optional, generation_limit, prepare_partition
else:
    from model import PartitionResult
    from partition_common import attach_optional, generation_limit, prepare_partition


def bfs_clusters(geometry, percentage) -> PartitionResult:
    prepared = prepare_partition(geometry)
    edges = prepared.required
    limit = generation_limit(len(edges), percentage)
    incident = prepared.required_incident
    unseen = set(range(len(edges)))
    assignments = [0] * len(edges)
    cluster, maximum = 0, 0
    while unseen:
        cluster += 1
        pending = deque([min(unseen)])
        queued = set(pending)
        size = 0
        while pending and size < limit:
            position = pending.popleft()
            unseen.remove(position)
            assignments[position] = cluster
            size += 1
            edge = edges[position]
            neighbours = sorted(set(incident[edge.source] + incident[edge.target]))
            for neighbour in neighbours:
                if neighbour in unseen and neighbour not in queued:
                    queued.add(neighbour)
                    pending.append(neighbour)
        maximum = max(maximum, size)
    all_edges, all_assignments = attach_optional(
        prepared.edges, prepared.incident, edges, assignments, geometry.coordinates
    )
    return PartitionResult(all_edges, all_assignments, maximum, {}, 0)

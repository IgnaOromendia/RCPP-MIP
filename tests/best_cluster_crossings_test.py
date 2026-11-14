#!/usr/bin/env python3
"""Known crossing optima, checked against both the exact model and the real CLI."""

import argparse
from collections import Counter, defaultdict
import csv
from dataclasses import dataclass, field
from itertools import product
import math
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]


@dataclass
class Fixture:
    name: str
    expected: int
    # Records: from, to, cluster, required, cost; node IDs are one-based.
    records: list = field(default_factory=list)
    deposits: tuple = (2,)
    undirected: int = 0
    forbidden: list = field(default_factory=list)
    witnesses: list = field(default_factory=list)
    sequence: tuple = ()
    boundaries: dict = field(default_factory=dict)

    def cycle(self, nodes, cluster, required=True):
        ids = []
        for a, b in zip(nodes, nodes[1:] + nodes[:1]):
            self.records.append((a, b, cluster, required, 1))
            ids.append(len(self.records))
        return ids

    def write(self, directory):
        nodes = max(max(a, b) for a, b, *_ in self.records)
        graph, turns = directory / 'graph.dat', directory / 'turns.dat'
        clusters, neutral = directory / 'clusters.dat', directory / 'neutral.dat'
        graph.write_text(f'1 {nodes} {len(self.deposits)} {self.undirected} '
                         f'{len(self.records) - self.undirected}\n'
                         + ' '.join(map(str, self.deposits)) + '\n'
                         + ''.join(f'{a} {b} {int(req)} {cost} {int(req)}\n'
                                   for a, b, _, req, cost in self.records))
        turns.write_text(f'0 {len(self.forbidden)}\n'
                         + ''.join(f'{a} {b} {c}\n' for a, b, c in self.forbidden))
        clusters.write_text('arista cluster origen destino vehiculo servicio recorridos pasadas\n'
                            + ''.join(f'{i} {c} {a} {b} 0 0 0 0\n'
                                      for i, (a, b, c, _, _) in enumerate(self.records, 1)))
        incident = defaultdict(set)
        for a, b, cluster, *_ in self.records:
            incident[a].add(cluster)
            incident[b].add(cluster)
        neutral.write_text('node_id reasons\n' + ''.join(
            f'{n} boundary\n' for n, cs in sorted(incident.items()) if len(cs) > 1))
        return graph, turns, clusters, neutral


def petals(name, clusters, expected, optional=()):
    fixture = Fixture(name, expected)
    cycles = [fixture.cycle([1, 2 + 2*i, 3 + 2*i], c, i not in optional)
              for i, c in enumerate(clusters)]
    # Begin in the first petal; postpone its first edge until the return.
    ordered = sorted((i for i in range(1, len(cycles)) if i not in optional),
                     key=lambda i: clusters[i])
    route = cycles[0][1:] + [e for i in ordered for e in cycles[i]] + cycles[0][:1]
    fixture.witnesses.append((expected, route))
    if len(clusters) == 4:
        fixture.witnesses.append((4, cycles[0][1:] + cycles[2] + cycles[1]
                                 + cycles[3] + cycles[0][:1]))
    return fixture


def ring(oriented=True):
    fixture = Fixture('four_zones_three_portals' if oriented else 'four_zones_bidirectional',
                      4, deposits=(18,))
    cycles = []
    for z in range(4):
        incoming = [3*((z-1) % 4) + i + 1 for i in range(3)]
        outgoing = [3*z + i + 1 for i in range(3)]
        nodes = [n for i, p in enumerate(incoming + outgoing)
                 for n in (p, 13 + 6*z + i)]
        cycles.append(fixture.cycle(nodes, z + 1))
    for z in range(4):
        next_zone = (z + 1) % 4
        for i in range(3):
            portal = 3*z + i + 1
            fixture.boundaries[portal] = (z + 1, next_zone + 1)
            if oriented:
                # Incoming street of Q followed by outgoing street of P.
                predecessor = 13 + 6*next_zone + (i-1) % 6
                successor = 13 + 6*z + 3 + i
                fixture.forbidden.append((predecessor, portal, successor))
    if oriented:
        fixture.sequence = (1, 2, 3, 4, 1)
    # 3^4 legal witnesses: full intermediate cycles, then advance to chosen exit.
    for choices in product(range(3), repeat=4):
        route = [cycles[0][-1]] + cycles[0][:2*(3 + choices[0])]
        for z in range(1, 4):
            cycle = cycles[z]
            start, stop = 2*choices[z-1], 2*(3 + choices[z])
            route += cycle[start:] + cycle[:start]  # Serve every edge of this zone.
            route += cycle[start:stop]
        start = 2*choices[3]
        route += cycles[0][start:-1]
        fixture.witnesses.append((4, route))
    return fixture


def fixtures():
    single = Fixture('one_zone', 0)
    cycle = single.cycle([1, 2, 3], 1)
    single.witnesses = [(0, cycle[1:] + cycle[:1])]
    path = Fixture('two_depot_accesses', 1, deposits=(1, 3), undirected=2,
                   records=[(1, 2, 1, True, 7), (2, 3, 2, True, 11)],
                   witnesses=[(1, [1, 2])])
    forced = Fixture('forced_reentries', 4, deposits=(1,))
    for i, c in enumerate([1, 1, 2, 2, 1, 1, 2, 2, 1, 1]):
        forced.records.append((i+1, (i+1) % 10 + 1, c, True, 1))
    forced.witnesses = [(4, list(range(1, 11)))]
    yield from [single, path, petals('two_zones_return', [1, 2], 2),
                petals('three_zones', [1, 2, 3], 3),
                petals('choose_order', [1, 1, 2, 2], 2), forced,
                petals('optional_zone', [1, 2, 3], 2, optional=(2,)), ring(), ring(False)]
    scaled = petals('choose_order_scaled', [1, 1, 2, 2], 2)
    scaled.records = [(a, b, c, req, cost*100) for a, b, c, req, cost in scaled.records]
    yield scaled
    renamed = ring()
    renamed.name = 'four_zones_renamed'
    # Reverse node and record numbering; cluster labels need not be consecutive.
    labels = {1: 41, 2: 7, 3: 99, 4: 12}
    renamed.records = [(37-a, 37-b, labels[c], req, cost)
                       for a, b, c, req, cost in reversed(renamed.records)]
    renamed.deposits = tuple(37-n for n in renamed.deposits)
    renamed.forbidden = [tuple(37-n for n in turn) for turn in renamed.forbidden]
    renamed.boundaries = {37-p: tuple(labels[c] for c in pair)
                          for p, pair in renamed.boundaries.items()}
    renamed.sequence = tuple(labels[c] for c in renamed.sequence)
    renamed.witnesses = [(count, [49-e for e in route]) for count, route in renamed.witnesses]
    yield renamed
    # A two-crossing route needs at least one expensive internal A connection;
    # the short B connections allow a cheaper route only by crossing four times.
    priority = Fixture('crossings_before_distance', 2, deposits=(3,))
    a1 = priority.cycle([1, 3, 4], 1)
    a2 = priority.cycle([2, 5, 6], 1)
    b = priority.cycle([1, 7, 8], 2)
    priority.records += [(1, 9, 1, False, 50), (9, 2, 1, False, 50),
                         (2, 10, 1, False, 50), (10, 1, 1, False, 50),
                         (1, 11, 2, False, 1), (11, 2, 2, False, 1),
                         (2, 12, 2, False, 1), (12, 1, 2, False, 1)]
    priority.witnesses = [(2, a1[1:] + [10, 11] + a2 + [12, 13] + b + a1[:1]),
                          (4, a1[1:] + [14, 15] + a2 + [16, 17] + b + a1[:1])]
    yield priority


def validate_route(fixture, rows):
    """Independent audit on original physical records, with no solver helpers."""
    assert rows, 'empty route'
    service = Counter()
    sequence, portals = [], Counter()
    previous = None
    distance = 0
    for row in rows:
        edge = int(row['arista'])
        assert 1 <= edge <= len(fixture.records), f'unknown record {edge}'
        a, b, cluster, required, cost = fixture.records[edge-1]
        origin, target = int(row['nodo_origen']), int(row['nodo_destino'])
        assert (origin, target) == (a, b) or (edge <= fixture.undirected and
                                                     (origin, target) == (b, a))
        assert int(row['vehiculo']) == 1
        assert int(row['cluster_efectivo']) == cluster
        assert int(row['cluster']) == cluster
        assert int(row['servicio']) in (0, 1)
        if previous:
            assert int(previous['nodo_destino']) == origin, 'discontinuous route'
            turn = (int(previous['nodo_origen']), origin, target)
            assert turn not in fixture.forbidden, f'forbidden turn {turn}'
        if not sequence or sequence[-1] != cluster:
            if sequence and fixture.boundaries:
                pair = fixture.boundaries[origin]
                transition = (sequence[-1], cluster)
                assert transition == pair or (not fixture.forbidden and transition == pair[::-1])
                portals[origin] += 1
            sequence.append(cluster)
        if int(row['servicio']):
            assert required, 'optional record served'
            service[edge] += 1
        distance += cost
        previous = row
    assert int(rows[0]['nodo_origen']) in fixture.deposits
    assert int(rows[-1]['nodo_destino']) in fixture.deposits
    assert service == Counter({i: 1 for i, r in enumerate(fixture.records, 1) if r[3]}), service
    if fixture.boundaries:
        for pair in set(fixture.boundaries.values()):
            counts = sorted(portals[p] for p, boundary in fixture.boundaries.items() if boundary == pair)
            assert counts == [0, 0, 1], (pair, counts)
        if fixture.sequence:
            assert tuple(sequence) == fixture.sequence, sequence
        else:
            assert sequence in ([1, 2, 3, 4, 1], [1, 4, 3, 2, 1]), sequence
    return len(sequence)-1, distance


def witness_rows(fixture, route):
    seen = set()
    rows = []
    for edge in route:
        a, b, cluster, required, _ = fixture.records[edge-1]
        rows.append(dict(arista=edge, nodo_origen=a, nodo_destino=b, vehiculo=1,
                         cluster=cluster, cluster_efectivo=cluster,
                         servicio=int(required and edge not in seen)))
        seen.add(edge)
    return rows


def execute(command, directory):
    result = subprocess.run(list(map(str, command)), cwd=directory, capture_output=True,
                            text=True, timeout=60)
    if result.returncode:
        raise AssertionError(f'{command}\n{result.stdout}\n{result.stderr}')
    return result.stdout


def check_fixture(fixture, solver, model_test):
    for count, route in fixture.witnesses:
        actual, distance = validate_route(fixture, witness_rows(fixture, route))
        assert actual == count, (count, actual)
        if fixture.name == 'crossings_before_distance':
            assert distance == (209 if count == 2 else 13)
    with tempfile.TemporaryDirectory(prefix=f'crossings-{fixture.name}-') as raw:
        directory = Path(raw)
        graph, turns, clusters, neutral = fixture.write(directory)
        output, route = directory / 'solution.dat', directory / 'route.csv'
        stdout = ''
        try:
            execute([model_test, '--check-crossings', graph, turns, clusters, neutral,
                     fixture.expected], directory)
            stdout = execute([solver, graph, turns, '--clusters', clusters, '--neutral-nodes',
                              neutral, '--output', output, '--route-output', route], directory)
            results = [line for line in stdout.splitlines() if line.startswith('BEST_CLUSTER_PATH_RESULT ')]
            assert len(results) == 1
            fields = dict(token.split('=', 1) for token in results[0].split()[1:])
            assert fields['has_solution'] == 'true'
            assert float(fields['objective']) == float(fields['crossings']) == fixture.expected
            rows = list(csv.DictReader(route.read_text().splitlines()))
            actual, distance = validate_route(fixture, rows)
            assert actual == fixture.expected, (fixture.expected, actual)
            if fixture.name == 'crossings_before_distance':
                assert distance > 13, 'A distance-first route incorrectly won'
            assert math.isclose(distance, float(fields['distance']), rel_tol=1e-9)
            exported = float(output.read_text().splitlines()[0].split(':')[1])
            assert math.isclose(distance, exported, rel_tol=1e-9)
        except Exception as error:
            files = '\n'.join(f'{p.name}:\n{p.read_text()}' for p in sorted(directory.iterdir())
                              if p.suffix in ('.dat', '.csv'))
            raise AssertionError(f'{fixture.name}: expected={fixture.expected}: {error}\n'
                                 f'{stdout}\n{files}') from error
    print(f'PASS crossings: {fixture.name} expected={fixture.expected}', flush=True)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--solver', type=Path, default=ROOT / 'bestClusterPathExec')
    parser.add_argument('--model-test', type=Path, default=ROOT / 'build/best_cluster_path_solver_test')
    options = parser.parse_args()
    for fixture in fixtures():
        try:
            check_fixture(fixture, options.solver.resolve(), options.model_test.resolve())
        except Exception as error:
            raise AssertionError(f'{fixture.name}: {error}') from error


if __name__ == '__main__':
    main()

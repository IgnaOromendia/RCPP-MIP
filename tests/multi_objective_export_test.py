#!/usr/bin/env python3
"""Exercise the multiobjective CLI's contracted solution and route exports."""

import argparse
import csv
from pathlib import Path
import subprocess
import tempfile

from best_cluster_crossings_test import Fixture, execute, fixtures, validate_route


def reference_distance(stdout):
    return float(next(line.partition(':')[2] for line in stdout.splitlines()
                      if line.startswith('Distance: ')))


def check_report(result, distance, crossings):
    report = next(line for line in result.stdout.splitlines()
                  if line.startswith('MULTI_OBJECTIVE_PATH_RESULT '))
    values = dict(item.split('=') for item in report.split()[1:])
    assert float(values['distance']) == distance and int(values['crossings']) == crossings


def check_exports(solver, directory):
    fixture = Fixture('two_clusters', 2, deposits=(2,))
    fixture.cycle([1, 2, 3], 1)
    fixture.cycle([1, 4, 5], 2)
    graph, turns, clusters, neutral = fixture.write(directory)
    command = [solver, graph, turns, '--clusters', clusters, '--neutral-nodes', neutral]

    def run(*args):
        return subprocess.run([*command, *args], cwd=directory, capture_output=True,
                              text=True, timeout=60)

    output = directory / 'data/5/min_biobjective_path_5.dat'
    route = directory / 'routes/route.csv'
    for order in ('0', '1'):
        args = []
        if order == '1':
            output = directory / 'results/custom.dat'
            args = ['--output', output]
        result = run('--order', order, '--route-output', route, *args)
        assert result.returncode == 0, (result.stdout, result.stderr)
        with route.open(newline='') as stream:
            crossings, physical_distance = validate_route(fixture, list(csv.DictReader(stream)))
        assert (crossings, physical_distance) == (2, 6)
        # Each synthetic transition costs the sum of the two cluster costs.
        distance = physical_distance + crossings * 6
        dat = output.read_text().splitlines()
        assert float(dat[0].split()[1]) == physical_distance, dat[0]
        assert [line for line in dat if line.startswith(('X_', 'Y_'))] == [
            f'X_{edge} = 1' for edge in range(1, 7)
        ]
        check_report(result, distance, crossings)

        without_route = directory / 'without-route.dat'
        brief = run('--order', order, '--output', without_route)
        assert brief.returncode == 0, (brief.stdout, brief.stderr)
        assert without_route.read_bytes() == output.read_bytes()
        check_report(brief, distance, crossings)

    previous = output.read_bytes()
    assert run('--order', '0', '--output', output, '--route-output', output).returncode == 1
    assert run('--order', '0', '--output', output, '--route-output', route.parent).returncode == 1
    assert output.read_bytes() == previous

    nested_output = directory / 'nested.dat'
    assert run('--order', '0', '--output', nested_output,
               '--route-output', nested_output / 'route.csv').returncode == 1
    assert not nested_output.exists()

    graph.write_text(graph.read_text().replace(' 1 1 1\n', ' 1 1 10001\n', 1))
    for order, objective in (('0', 'cruces'), ('1', 'distancia')):
        no_solution = run('--order', order, '--output', output)
        assert no_solution.returncode == 2, (no_solution.stdout, no_solution.stderr)
        assert f'etapa 1 ({objective})' in no_solution.stderr, no_solution.stderr
        assert 'Infeasible' in no_solution.stderr, no_solution.stderr
        assert output.read_bytes() == previous


def check_shared_street(solver, directory):
    graph, turns = directory / 'graph.dat', directory / 'turns.dat'
    clusters = directory / 'clusters.dat'
    output, route = directory / 'solution.dat', directory / 'route.csv'
    graph.write_text('1 4 1 0 4\n1\n'
                     '1 2 1 2 1\n2 3 1 3 1\n3 4 0 5 0\n4 1 1 7 1\n')
    turns.write_text('0 0\n')
    clusters.write_text('# porcentaje_objetivo 100\n'
                        '# frontera 2 1 2\n# frontera 3 1 2\n'
                        'arista cluster origen destino vehiculo servicio recorridos pasadas\n'
                        '1 1 1 2 0 0 0 0\n2 -1 2 3 0 0 0 0\n'
                        '3 -1 3 4 0 0 0 0\n4 2 4 1 0 0 0 0\n')
    result = subprocess.run([solver, graph, turns, '--clusters', clusters, '--order', '1',
                             '--output', output, '--route-output', route], cwd=directory,
                            capture_output=True, text=True, timeout=60)
    assert result.returncode == 0, (result.stdout, result.stderr)
    with route.open(newline='') as stream:
        rows = list(csv.DictReader(stream))
    assert [int(row['arista']) for row in rows] == [1, 2, 3, 4]
    assert [int(row['cluster']) for row in rows] == [1, -1, -1, 2]
    assert [int(row['servicio']) for row in rows] == [1, 1, 0, 1]
    effective = [int(row['cluster_efectivo']) for row in rows]
    assert set(effective) == {1, 2}
    assert sum(a != b for a, b in zip(effective, effective[1:])) == 1
    dat = output.read_text().splitlines()
    costs = [2, 3, 5, 7]
    physical_distance = sum(costs[int(row['arista']) - 1] for row in rows)
    assert float(dat[0].split()[1]) == physical_distance == 17, dat[0]
    assert reference_distance(result.stdout) == physical_distance, result.stdout
    check_report(result, distance=26, crossings=1)
    assert [line for line in dat if line.startswith(('X_', 'Y_'))] == [
        'X_1 = 1', 'X_2 = 1', 'X_4 = 1', 'Y_3 = 1'
    ]


def check_physical_distance_budget(solver, directory):
    fixture = next(fixture for fixture in fixtures() if fixture.name == 'crossings_before_distance')
    graph, turns, clusters, neutral = fixture.write(directory)
    output, route = directory / 'solution.dat', directory / 'route.csv'
    stdout = execute([solver, graph, turns, '--clusters', clusters, '--neutral-nodes', neutral,
                      '--order', '1', '--max-degradation-percent', '10',
                      '--output', output, '--route-output', route], directory)
    assert reference_distance(stdout) == 13, stdout
    with route.open(newline='') as stream:
        crossings, physical_distance = validate_route(fixture, list(csv.DictReader(stream)))
    assert crossings == 4 and 13 <= physical_distance <= 14.3, (crossings, physical_distance)
    assert float(output.read_text().splitlines()[0].split()[1]) == physical_distance


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--solver', required=True, type=Path)
    args = parser.parse_args()
    with tempfile.TemporaryDirectory(prefix='multi-objective-export-') as workdir:
        check_exports(args.solver.resolve(), Path(workdir))
    with tempfile.TemporaryDirectory(prefix='multi-objective-shared-street-') as workdir:
        check_shared_street(args.solver.resolve(), Path(workdir))
    with tempfile.TemporaryDirectory(prefix='multi-objective-distance-budget-') as workdir:
        check_physical_distance_budget(args.solver.resolve(), Path(workdir))
    print('PASS multiobjective exports')

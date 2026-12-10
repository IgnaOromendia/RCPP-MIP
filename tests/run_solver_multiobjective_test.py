#!/usr/bin/env python3
"""Check the multiobjective runner's animation output without CPLEX."""

import json
import os
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parent.parent


def check_generates_html(order):
    with tempfile.TemporaryDirectory() as temporary_directory:
        directory = Path(temporary_directory)
        files = {
            'data/generator/input/sample.dat': '1 2 1 0 0\n1\n',
            'data/generator/input/sample.turns.dat': '',
            'data/generator/coordinates/nodes_sample.dat': '100 -34 -58\n200 -34.1 -58.1\n',
            'data/generator/mappings/nodes_sample.dat': '100 1\n200 2\n',
            'clusterGeneration/generate_clusters.py': (
                'from pathlib import Path\n'
                'import sys\n'
                'Path(sys.argv[sys.argv.index("--neutral-nodes-output") + 1]).write_text(\n'
                '    "node_id reasons\\n2 avenue\\n")\n'
            ),
            'bin/make': '#!/bin/bash\nexit 0\n',
            'build/MultiObjectivePathExec': (
                '#!/bin/bash\n'
                'touch "${@: -3:1}"\n'
                'printf "vehiculo,orden,nodo_origen,nodo_destino,cluster,cluster_efectivo\\n'
                '1,1,1,2,-1,3\\n" > "${@: -1}"\n'
            ),
        }
        for name, contents in files.items():
            path = directory / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(contents, encoding='utf-8')
        for name in ('bin/make', 'build/MultiObjectivePathExec'):
            (directory / name).chmod(0o755)
        (directory / 'tools').symlink_to(ROOT / 'tools', target_is_directory=True)
        environment = dict(os.environ, RCPP_CLUSTER_STRATEGY='bfs',
                           PATH=f"{directory / 'bin'}:{os.environ['PATH']}")

        result = subprocess.run(
            ['bash', ROOT / 'run_solver_multiobjective.sh', 'sample', '20', order],
            cwd=directory, env=environment, capture_output=True, text=True, timeout=15,
        )
        assert result.returncode == 0, result.stdout + result.stderr
        output = directory / 'data/sample' / f'multiobjective_{order}' / 'bfs'
        assert (output / f'min_biobjective_path_2_order_{order}.dat').is_file()
        animation = output / f'route_2_order_{order}.html'
        assert animation.is_file(), result.stdout
        assert not list(output.glob('*.gif'))
        html = animation.read_text(encoding='utf-8')
        payload = json.loads(html.split('const DATA=', 1)[1].split(';\n', 1)[0])
        segment, = payload['segments']
        assert (segment['source'], segment['target']) == (1, 2)
        assert (segment['cluster'], segment['effectiveCluster']) == (-1, 3)
        assert payload['neutralNodes'] == [2]


def test_generates_html():
    for order in ('0', '1'):
        check_generates_html(order)


if __name__ == '__main__':
    test_generates_html()

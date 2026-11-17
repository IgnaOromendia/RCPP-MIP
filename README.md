# RCPP-MIP

Solver del *Rural Chinese Postman Problem* (RCPP) implementado en C++17 con
programación entera mixta y CPLEX. El proyecto genera una red, calcula qué
tramos debe recorrer cada vehículo, ordena esas pasadas y puede visualizar la
ruta resultante.

## Flujo general

El proceso completo tiene cinco etapas:

1. **Generar o importar el grafo**, sus coordenadas y las restricciones de giro.
2. **Agrupar la red en clusters** y, opcionalmente, penalizar sus cruces.
3. **Resolver el RCPP** para obtener cuántas veces se recorre cada arco.
4. **Ordenar las pasadas** para formar un circuito continuo.
5. **Exportar y visualizar** el recorrido como CSV, GIF o HTML.

Los runners de la raíz automatizan estas etapas y guardan los artefactos de una
instancia de `N` nodos en `data/N/`.

## Requisitos y compilación

- Compilador compatible con C++17.
- IBM ILOG CPLEX.
- GLib y `pkg-config`.
- Python 3.8 o posterior para generadores, experimentos y visualizaciones.

Para compilar todo:

```sh
make
```

La configuración predeterminada busca CPLEX en
`/Applications/CPLEX_Studio2211` para `arm64_osx`. Para otra instalación:

```sh
make CPLEX_DIR=/ruta/CPLEX_Studio CPLEX_PLATFORM=<plataforma>
```

Los componentes también pueden compilarse por separado:

```sh
make mip                 # solverExec
make mip-best-cluster    # bestClusterPathExec
make path-common         # biblioteca compartida de ordenamiento
make path-first-pass     # pathSortExec
make path-clusters       # pathSortClusterExec
```

## Inicio rápido

### Resolver una instancia generada

El siguiente comando genera un grafo de 100 nodos, crea clusters, ajusta el
costo de sus cruces, resuelve el RCPP y ordena la solución por distancia:

```sh
./run_solver.sh 100 mip
```

Para ejecutar el flujo completo con clusters y generar el GIF:

```sh
./run_solver_cluster.sh 100 10 mip
```

El `10` es el porcentaje objetivo inicial de aristas distintas por cluster. Si
`data/100/min_dist_100.dat` ya existe y no está vacío, el runner reutiliza la
solución y omite el solver. `run_solver.sh` usa un 10 % por defecto, modificable
con la variable `CLUSTER_PERCENTAGE`.

### Resolver una instancia manualmente

```sh
./solverExec input.dat curvas.dat [estrategia]
```

Las estrategias son:

- `mip`: resuelve el modelo completo.
- `fixAndOptimize [maxDeadheadCost|random|topKDeadheadCost]`: aplica la
  heurística Fix-and-Optimize.

Si no se indica nada, se usa `fixAndOptimize topKDeadheadCost`. La vecindad BFS
y la cantidad de candidatos se ajustan durante la búsqueda.

La salida se guarda en `data/N/min_dist_N.dat`. El ejecutable termina con código
`0` si obtuvo una solución, `2` si no obtuvo ninguna y `1` ante un error. La
última línea, `RCPP_RESULT ...`, resume tiempo, objetivo y optimalidad.

Para penalizar cruces entre clusters mediante la expansión neutral en memoria:

```sh
./solverExec input.dat curvas.dat mip \
  --expanded-graph \
  --clusters graph-clusters.dat \
  --neutral-nodes neutral-nodes.dat
```

`--clusters` es obligatorio en este modo y `--neutral-nodes` es opcional. El
solver construye `NeutralExpandedGraph`, resuelve el mismo modelo MIP o
Fix-and-Optimize y contrae la solución antes de escribirla. El archivo final
usa los IDs y la cantidad de nodos originales; el objetivo conserva los costos
de las transiciones neutrales optimizadas.

### Minimizar cambios entre clusters

`bestClusterPathExec` primero minimiza la cantidad de usos `Y` de las
transiciones sintéticas. Luego extrae el circuito de Euler global, conserva
cada pareja entrada/salida como una visita y optimiza la distancia interna de
cada cluster con un vehículo local por visita. Al fusionar, todos esos
vehículos lógicos vuelven al único vehículo global:

```sh
./bestClusterPathExec input.dat curvas.dat --clusters graph-clusters.dat \
  --neutral-nodes neutral-nodes.dat --output salida.dat
```

Las entradas son el grafo y los giros originales. `--clusters` es obligatorio;
`--neutral-nodes` es opcional y, si se omite, declara un conjunto vacío. Su
formato es `node_id reasons`, seguido por un nodo original y sus motivos por
fila. Un nodo que une clusters debe estar declarado. Cada componente neutra
debe tocar exactamente dos clusters; las particiones que no cumplen esa
condición se rechazan con un diagnóstico.

`NeutralExpandedGraph` calcula y conserva los costos originales de cada cluster,
crea los dos lados de la frontera en memoria y genera dos arcos dirigidos por
nodo neutro. Después de resolver y fusionar los subproblemas, contrae el circuito
una sola vez. No recibe ni genera archivos de expansión o remapeo. La
contracción conserva todas las pasadas físicas y rechaza subtours desconectados
y giros originales inexistentes o prohibidos.

Si se omite la salida, se escribe `data/N/min_cluster_path_N.dat`. El `OBJ` del
archivo final es la distancia resultante; el ejecutable informa por separado
la cantidad óptima de cambios entre clusters. Para cada subproblema resuelto,
la línea `Cluster ...` también informa `tiempo_ms`, medido desde la creación del
solver local hasta que CPLEX termina la resolución del cluster.

`--sorter-output <archivo>` exporta además la solución fusionada con variables
`X_origen_destino_vehiculo` y `Y_origen_destino_vehiculo`, incluidos los giros y
conectores al depósito. Esta salida usa los nodos virtuales del supergrafo del
grafo original y permite proyectar los clusters y ejecutar `pathSortClusterExec`.
Los runners de mapas la guardan como `min_cluster_path_N.supergraph.dat` y
conservan `min_cluster_path_N.dat` con las multiplicidades físicas contraídas.

## Ordenar la solución

La salida del RCPP contiene multiplicidades, no un recorrido ordenado. Hay dos
formas de convertirla en un circuito.

### Ordenamiento por distancia

```sh
./pathSortExec input.dat curvas.dat data/N/min_dist_N.dat \
  [salida_orden.dat] [salida_segmentos.csv]
```

Si se omiten las salidas, se usan `data/N/order_N.dat` y
`data/N/route_segments_N.csv`.

### Ordenamiento por clusters

```sh
./pathSortClusterExec input.dat curvas.dat data/N/min_dist_N.dat \
  data/N/clusters_N.dat [salida_orden.dat] [salida_segmentos.csv] \
  [--lookahead N] [--branch-width N]
```

Esta variante minimiza las transiciones entre clusters. Primero construye un
circuito factible con Hierholzer guiado por cluster (profundidad `4` y ancho `8`
por defecto), lo exporta con sufijo `_h` y lo usa como punto inicial de CPLEX.
Puede variarse el horizonte sin recompilar; `--lookahead 1` usa una decisión
local.

Antes de optimizar, el modelo restringido valida y completa el circuito
inicial. Si CPLEX termina sin una solución disponible, se exporta ese circuito
ya validado como `order_N.dat` y `route_segments_N.csv`. En ese caso el orden es
factible pero no optimizado, y el código de salida sigue siendo `0`.

Para repetir solamente esta etapa y generar el GIF:

```sh
./run_sorter_cluster.sh 100
```

## Archivos principales

```text
data/N/
├── graph_N.dat                 # grafo original
├── graph_N.coords.csv          # coordenadas
├── graph_clusters_N.dat        # clusters previos al solver
├── graph_N.cluster-neutral-nodes.dat # nodos neutros de la partición
├── min_dist_N.dat              # multiplicidades resueltas por RCPP
├── clusters_N.dat              # cluster de cada pasada
├── order_N.dat                 # recorrido ordenado
├── route_segments_N.csv        # tramos reales en orden
└── route_N.gif                 # animación
```

`route_segments_N.csv` conserva pasadas repetidas, omite conectores virtuales y
usa las columnas `vehiculo,orden,nodo_origen,nodo_destino`. La variante por
clusters agrega la columna `cluster`. El depósito se representa con `D`.

## Formato de entrada

Los archivos usan valores separados por espacios o saltos de línea, sin
comentarios. Los nodos se numeran de `1` a `N`; el depósito se agrega
automáticamente.

### Grafo

```text
V N D E A
d1 ... dD
u v zona costo demanda
...
```

- `V`: vehículos; `N`: nodos.
- `D`: cantidad de nodos adyacentes al depósito, seguida por sus IDs.
- `E` y `A`: cantidad de aristas no dirigidas y arcos dirigidos. Las filas de
  aristas aparecen primero.
- `zona`: `0` para un tramo no requerido, `-1` para uno atendible por cualquier
  vehículo o `1..V` para uno asignado.
- `costo` debe ser positivo y `demanda` no negativa.

### Giros

```text
T P
u v w
...
```

Se escriben primero los `T` giros listados y luego los `P` prohibidos. Cada
triple representa `u → v → w`; su inverso es otro giro. Actualmente solo
los prohibidos restringen el recorrido y los retornos en U siempre se excluyen.
Para no definir giros, usar `0 0`.

## Generar grafos sintéticos

```sh
python3 tools/generate_graph.py 100 --seed 42 --svg
```

Opciones frecuentes:

- `--vehicles`: cantidad de vehículos (2 por defecto).
- `--free`: asigna las aristas interiores a la zona libre `-1`.
- `--demand-type fixed|integer|real`: tipo de demanda.
- `--demand`, `--demand-min`, `--demand-max`: valor fijo o rango.
- `--cost-min`, `--cost-max`: rango de costos.

El generador produce un grafo conexo, plano y no dirigido. El contorno queda en
la zona opcional `0`; las aristas interiores se reparten en zonas conexas, salvo
que se use `--free`.

Para generar instancias desde OpenStreetMap, consultar
[`generator/README.md`](generator/README.md).

## Clusters y ajuste de costos

Para agrupar la instancia antes de resolver:

```sh
python3 clusterGeneration/generate_clusters.py --graph-only \
  --graph data/100/graph_100.dat --nodes 100 --percentage 10 \
  --coords data/100/graph_100.coords.csv \
  --output data/100/graph_clusters_100.dat
```

Para mapas OSM, las avenidas y calles primarias forman las fronteras neutras
iniciales. Dentro del cluster más grande, la estrategia de caminos divisores
elige primero su calle neutra limítrofe más larga y busca cerca del centro una
calle con nombre que llegue hasta el límite opuesto. Si existe, agrega ese
tramo como una nueva frontera y vuelve a clusterizar:

```sh
python3 clusterGeneration/generate_clusters.py --graph-only \
  --graph data/<mapa>/graph_N.dat --nodes N --percentage 10 \
  --coords data/<mapa>/graph_N.coords.csv \
  --neutral-nodes data/<mapa>/graph_N.neutral-nodes.dat \
  --neutral-nodes-output data/<mapa>/graph_N.cluster-neutral-nodes.dat \
  --osm data/generator/osm/<mapa>.osm \
  --node-mapping data/generator/mappings/nodes_<mapa>.dat \
  --output data/<mapa>/graph_clusters_N.dat
```

El `.dat` conserva la asignación que consume el solver. Como única
visualización, los runners OSM generan `graph_clusters_N.html`, un mapa
OpenStreetMap interactivo con zoom, tooltips, leyenda y capas para mostrar u
ocultar clusters, fronteras originales, calles divisorias y nodos neutros. Ya
no se generan los previews estáticos SVG y PNG de los clusters.

La salida de nodos neutros identifica cada camino generado con una razón
`divider_N`. De esta forma, sólo los tramos cuyos extremos pertenecen al mismo
camino se consideran divisores; una calle transversal entre dos caminos
cercanos no se convierte accidentalmente en una frontera.

Los clusters se forman sólo con las aristas obligatorias (`zona != 0`) y el
HTML oculta las calles opcionales (`zona 0`). Para conservar el contrato del
tuner, esas calles opcionales siguen presentes en `graph_clusters_N.dat`, pero
heredan después el cluster interior más cercano por distancia física siguiendo
la red, usando las coordenadas, y no influyen en la partición de los requeridos.
Las fronteras compartidas conservan sus pertenencias y no propagan exclusivamente
el barrio de menor número. La cercanía ignora los sentidos de circulación;
los empates eligen el menor ID. En BFS sin coordenadas se usan tramos de longitud
unitaria.

La calle divisoria conserva su nombre en todo el recorrido y no atraviesa una
tercera frontera. Si el cluster más grande no tiene una calle así, el algoritmo
termina. Ésta es la estrategia predeterminada `--strategy streets`.
Para una partición BFS reproducible, usar `--strategy bfs`: cada cluster
crece por aristas requeridas adyacentes hasta el porcentaje indicado, y las
aristas opcionales heredan después el cluster requerido más cercano.

Después del solver, el mismo script proyecta la partición preexistente sobre
las pasadas de la solución, sin volver a ejecutar el algoritmo:

```sh
python3 clusterGeneration/generate_clusters.py data/100/min_dist_100.dat \
  --graph-clusters data/100/graph_clusters_100.dat \
  --graph data/100/graph_100.dat \
  --coords data/100/graph_100.coords.csv
```

La salida es `clusters_N.dat`. Se suman las pasadas de servicio y adicionales
(`X + Y`), se descartan las de multiplicidad cero y se propaga a cada pasada y
conector virtual el cluster de `graph_clusters_N.dat`.

Para generar la partición y sus nodos neutros antes de resolver:

```sh
python3 clusterGeneration/generate_clusters.py --graph-only \
  --graph data/100/graph_100.dat --nodes 100 --percentage 10 \
  --coords data/100/graph_100.coords.csv \
  --output data/100/graph_clusters_100.dat \
  --neutral-nodes-output data/100/graph_100.cluster-neutral-nodes.dat
```

`solverExec --expanded-graph` consume esos archivos y realiza tanto la
expansión como la contracción en C++. No se generan grafos, giros, mappings ni
soluciones expandidas intermedias.

## Visualizaciones

Generar un GIF directamente:

```sh
python3 tools/generate_route_video.py \
  --segments data/100/route_segments_100.csv \
  --coords data/100/graph_100.coords.csv \
  --output data/100/route_100.gif
```

Generar un HTML autocontenido con controles de reproducción:

```sh
python3 tools/generate_route_html.py 100
```

Agregar `--cluster` para colorear por cluster. En instancias OSM, el script
detecta las coordenadas y puede recibir `--map-image` y `--bounds` para usar una
imagen geográfica de fondo. Los runners también pasan `--graph-clusters` para
que los nodos y las aristas neutras se detecten sobre el grafo completo, aunque
algún cluster incidente no aparezca en el recorrido ordenado.

## Arquitectura

- `cplexSolver/`: infraestructura común de Concert/CPLEX.
- `mipBestPathSolver/`: formulación y heurísticas del RCPP.
- `mipBestClusterPathSolver/`: variante RCPP que cuenta usos `Y` de
  transiciones sintéticas entre clusters.
- `mipPathSort/`: tipos, lectura, escritura y restricciones compartidas.
- `mipPathSort-FirstPass/`: ordenamiento con objetivo de distancia.
- `mipPathSort-Clusters/`: ordenamiento por clusters y warm start de
  Hierholzer.
- `clusterGeneration/`: construcción y proyección de clusters.
- `generator/`: importación geográfica desde OSM.
- `tools/`: generación sintética, experimentos y visualizaciones.

`PathSortInstanceReader` vincula la solución con la misma `Instance` usada por
el solver. Cada `PathEdge` conserva orientación y vehículo, y `times()` devuelve
servicio más recorridos adicionales. El ordenador expande esas multiplicidades,
asigna una posición a cada pasada y enlaza posiciones consecutivas.

## Experimentos y pruebas

Comparar los cambios de cluster de `mipBestClusterPathSolver` contra una solucion
de distancia (`solverExec mip`) ordenada con `mipPathSort-Clusters`:

```sh
python3 tools/compare_cluster_crossings.py
```

Ejecuta `martinezA` y `martinezB` usando los grafos, giros, clusters y nodos
neutros existentes en `data/<mapa>/streets/`. Compila los ejecutables necesarios
y guarda cada corrida en `experiments/cluster_crossings/<fecha>/`, con logs,
soluciones y `summary.csv`. No modifica los datos de entrada ni genera mapas o
videos. Cada mapa usa la misma particion para ambos metodos. El sorter recibe
la solucion del SuperGraph original, sin `--expanded-graph`, para conservar
el formato de variables que requiere su reader.
Antes de resolver, valida las particiones y los nodos neutros. Las particiones
antiguas con `vehiculo=1` y servicio/recorridos/pasadas en cero se convierten a
`vehiculo=0` en una copia bajo `<corrida>/<mapa>/inputs/`; los archivos originales
se conservan. Tambien completa en una copia de los nodos neutros las fronteras
incidentes a mas de un cluster que falten en archivos antiguos. Conserva los
nodos neutros explicitos y sus motivos. Las filas con pasadas reales o
inconsistencias se rechazan.

La tabla muestra cruces de cada metodo y `reduccion = sorter - bestClusterPath`:
un valor positivo favorece a bestClusterPath. Para el sorter se cuentan cambios
de cluster entre pasadas fisicas consecutivas del CSV, sin agregar un cambio
entre la ultima y la primera pasada a traves del deposito. Para bestClusterPath
se usa `crossings` del resultado del solver, que excluye el deposito. El CSV
indica si el sorter uso su MIP o el fallback de Hierholzer y conserva el estado
de optimalidad informado por bestClusterPath; la comparacion de incumbentes no
demuestra optimalidad. Los tiempos del sorter incluyen la resolucion previa de
distancia y la proyeccion de clusters.

```sh
python3 tools/compare_cluster_crossings.py --skip-build
python3 tools/compare_cluster_crossings.py --maps martinezB --timeout 600
```

`--variant` selecciona otra subcarpeta en lugar de `streets`. `--timeout` limita
cada comando: si vence, registra el error y continua con el otro metodo/mapa;
no informa cruces de ejecuciones incompletas. Sin esa opcion se respetan los
limites internos de los solvers. `--output-dir` permite elegir una carpeta
nueva; se rechaza una existente para evitar reutilizar resultados viejos.

Ejecutar juntos los experimentos 1 y 2 del [plan](plan-experimentacion.md):

```sh
make mip mip-best-cluster
.venv/bin/pip install matplotlib
.venv/bin/python tools/distance_time_experiment.py
```

Compara seis configuraciones sobre `acassusoA`, `acassusoB`, `martinezA` y
`martinezB`: MIP; F&O con `random`, `maxDeadheadCost` y `topKDeadheadCost`;
y bestClusterPath con BFS y Streets. MIP y las tres variantes de F&O se ejecutan
una sola vez por mapa, sin clustering. Solo bestClusterPath genera las dos
particiones, con clusters del 20% de las aristas requeridas. Reutiliza los datos
OSM de `data/generator/`;
si faltan, ejecuta el generador sin grilla (requiere Internet y sus recursos).
Las entradas de bestClusterPath conservan el grafo y los giros originales, junto
con clusters y nodos neutros explícitos. La expansión ocurre en memoria en C++. No ejecuta
sorters.

Cada ejecución entrega a la vez el tiempo y el objetivo, por lo que no se vuelven
a correr los modelos para el experimento 2. Guarda cada corrida apenas termina en
`experiments/experimentos_1_2/resultados.csv`,
sin esperar a que termine el experimento completo. Guarda las instancias y los logs
en la misma carpeta, junto
con `experimentos_1_2_tiempos.png` y `experimentos_1_2_objetivo.png`.
El eje X ordena los mapas por cantidad de aristas originales (`E + A`). Un gráfico
muestra el tiempo total informado por cada ejecutable, incluido el refinamiento
interno de bestClusterPath, sin generación ni clustering; el otro muestra el costo
total del viaje. Para MIP y F&O se usa `objective`; para bestClusterPath se usa
`distance`, ya que su objetivo propio cuenta cruces entre clusters. El CSV conserva
la distancia comparable, el objetivo propio y la cantidad de cruces.
Al repetir el comando, reanuda resultados válidos si las entradas y el binario
coinciden, y reintenta errores. `--rerun` reemplaza las mediciones anteriores.

```sh
.venv/bin/python tools/distance_time_experiment.py --plot-only
.venv/bin/python tools/distance_time_experiment.py --no-plots
.venv/bin/python tools/distance_time_experiment.py prueba --maps acassusoA --repetitions 2
```

`--plot-only` regenera los gráficos desde el CSV sin ejecutar los modelos;
`--no-plots` ejecuta o reanuda las corridas y guarda el CSV sin necesitar matplotlib.
Si se interrumpe el experimento, repetí el mismo comando y nombre para continuar
desde las corridas pendientes.

`tools/distance_objective_experiment.py` se conserva como alias compatible del
runner unificado; no hace una segunda batería de corridas.

Comparar estrategias de Fix-and-Optimize:

```sh
python3 tools/selection_strategy_experiments.py comparacion_estrategias
```

El runner admite `--sizes`, `--seed`, `--repetitions`, opciones de demanda y
vehículos, `--plot-only`, `--no-plots` y `--rerun`. Guarda resultados, gráficos
y logs en `experiments/<nombre>/`.

Pruebas principales:

```sh
make test-unit                        # no requiere CPLEX
make test                             # incluye integración con CPLEX
python3 tests/generate_graph_test.py  # generador sintético
```

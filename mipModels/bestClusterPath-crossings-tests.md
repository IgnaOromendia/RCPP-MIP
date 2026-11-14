# Spec de tests: minimización de cruces en bestClusterPath

Este documento especifica los tests que se deberían agregar. No modifica el
solver ni implementa las pruebas.

## Objetivo

Pasar grafos pequeños a `bestClusterPath` y verificar que la cantidad de cruces
sea el mínimo conocido. Cada caso debe tener un recorrido testigo y una
justificación de por qué no puede resolverse con menos cruces.

## Convenciones

- Un vehículo.
- Cada arco es requerido, dirigido, con costo y demanda 1, salvo indicación contraria.
- `h → a → b → h [A]` representa un ciclo de tres arcos de la zona A.
- Los nodos con nombres distintos son distintos.
- Los accesos al depósito no cuentan como cruces.
- Se cuentan las veces que se cambia de zona, incluyendo repeticiones.
- Declarar neutros los nodos incidentes a más de un cluster.
- Mantener separadas la asignación de cluster por registro y la zona de servicio del vehículo.

## Casos que se deberían agregar

| Test | Grafo y depósito | Cruces mínimos |
| --- | --- | ---: |
| Una zona | Un ciclo completo en A. Depósito dentro del ciclo. | **0** |
| Dos zonas, distintos accesos al depósito | Camino no dirigido `p — q [A]`, `q — r [B]`. Depósito con accesos en `p` y `r`. | **1** |
| Dos zonas, regreso a A | Dos ciclos `h → a → a' → h [A]` y `h → b → b' → h [B]`. Depósito sólo en `a`. | **2** |
| Tres zonas en una frontera | Al caso anterior agregar `h → c → c' → h [C]`. | **3** |
| Elección del orden | Cuatro ciclos unidos en `h`: dos de A y dos de B, con interiores distintos. Depósito dentro de un ciclo A. | **2** |
| Reingresos obligatorios | Ciclo dirigido de diez arcos con zonas `A,A,B,B,A,A,B,B,A,A`. Depósito en el nodo inicial. | **4** |
| Zona opcional | Al caso de dos zonas agregar un ciclo C en `h`, completamente opcional. | **2** |
| Cuatro zonas con tres alternativas por frontera | Anillo A–B–C–D–A, con tres portales por frontera y depósito interior en A. | **4** |

### 1. Una zona

No existe ninguna transición necesaria. Detecta que se estén contando calles,
servicios o giros internos.

### 2. Dos accesos al depósito

Se puede salir por `p` y terminar en `r`. Servir ambas zonas requiere exactamente
un cambio. Detecta que se exija incorrectamente regresar al mismo nodo físico.

### 3. Regreso a A

La secuencia es `A → B → A`. El servicio en B obliga a entrar y salir.

### 4. Tres zonas

Una secuencia óptima es `A → B → C → A`. Debe permitirse pasar directamente
de B a C en `h`.

### 5. Elección del orden

Agrupar los ciclos por zona permite dos cruces. También existe un recorrido
válido que alterna ciclos y realiza cuatro. Este test comprueba una decisión
de optimización, porque hay soluciones factibles con cantidades diferentes.

Validar ambos recorridos testigo antes de comparar el resultado del solver.

### 6. Reingresos obligatorios

La dirección del ciclo obliga a atravesar cuatro fronteras para completar el
servicio. Cada bloque entre fronteras contiene un nodo interior privado,
evitando copias físicas que introduzcan alternativas. Detecta que se cuenten
zonas distintas en lugar de ocurrencias de cruces.

La lista de zonas corresponde, en orden, a los arcos de
`v0 → v1 → … → v9 → v0`. El depósito tiene acceso sólo en `v0`.

### 7. Zona opcional

Visitar C no es necesario. Su presencia no debe aumentar el óptimo.
Los registros del ciclo C no requieren servicio y tienen demanda cero.

### 8. Cuatro zonas con tres alternativas por frontera

El recorrido testigo debe empezar en A, pasar a B y completar su servicio,
pasar a C y completarlo, pasar a D y completarlo, y volver a A para completar
el servicio pendiente y regresar al depósito.

Resultado esperado: **4 cruces**, con secuencia comprimida
`A → B → C → D → A`. Usar exactamente un portal y una ocurrencia de cruce
por frontera; los otros dos portales de cada frontera no se usan para cambiar
de zona, aunque sus calles incidentes sí pueden requerir servicio.

#### Fronteras y portales

| Frontera | Tres opciones de cruce | Sentido permitido en la fixture orientada |
| --- | --- | --- |
| A–B | `AB1`, `AB2`, `AB3` | A → B |
| B–C | `BC1`, `BC2`, `BC3` | B → C |
| C–D | `CD1`, `CD2`, `CD3` | C → D |
| D–A | `DA1`, `DA2`, `DA3` | D → A |

Cada portal es un nodo físico neutral compartido exclusivamente por las dos
zonas de su frontera. Son doce nodos distintos. No hay conexiones A–C ni B–D.

#### Construcción reproducible del grafo

Construir un ciclo dirigido requerido en cada zona, recorriendo sus portales
en el siguiente orden:

| Zona | Orden de los seis portales en su ciclo |
| --- | --- |
| A | `DA1, DA2, DA3, AB1, AB2, AB3` |
| B | `AB1, AB2, AB3, BC1, BC2, BC3` |
| C | `BC1, BC2, BC3, CD1, CD2, CD3` |
| D | `CD1, CD2, CD3, DA1, DA2, DA3` |

Para cada zona Z con portales ordenados `p1,…,p6`, crear seis nodos privados
`z1,…,z6` y los doce arcos:

```text
p1 → z1 → p2 → z2 → p3 → z3 → p4 → z4 → p5 → z5 → p6 → z6 → p1
```

Todos estos arcos pertenecen a Z, requieren servicio y tienen costo y demanda 1.
Los nodos privados de distintas zonas nunca se comparten. El grafo tiene
**36 nodos físicos y 48 arcos físicos**. El depósito tiene acceso únicamente
en `a6`, el nodo privado de A situado entre `AB3` y `DA1`.

Intercalar nodos privados evita calles con ambos extremos neutrales y las
copias físicas que podrían introducir caminos alternativos entre zonas.

Para exigir el orden solicitado, agregar un giro prohibido por portal que
impida el cambio inverso. En una frontera P → Q, prohibir el giro físico
`predecesor_en_Q → portal → sucesor_en_P`. Cada ciclo tiene exactamente un
predecesor y un sucesor por portal: son **12 giros prohibidos** en total.
Conservar legales el giro interno de cada zona y el cambio P → Q.
Comprobar estas restricciones también después de la expansión neutral.

#### Testigo y demostración del mínimo

Elegir, por ejemplo, los portales `AB1`, `BC1`, `CD1` y `DA1`.

1. Desde `a6`, avanzar dentro de A hasta `AB1` y cruzar a B.
2. En B, completar una vuelta a su ciclo y avanzar hasta `BC1`; cruzar a C.
3. En C, completar una vuelta a su ciclo y avanzar hasta `CD1`; cruzar a D.
4. En D, completar una vuelta a su ciclo y avanzar hasta `DA1`; cruzar a A.
5. Completar los servicios pendientes de A y regresar a `a6`.

Los arcos ya servidos que sea necesario repetir se recorren sin servicio.
Este testigo es válido con cuatro cruces. Las tres zonas B, C y D tienen
servicio obligatorio, el depósito está exclusivamente dentro de A y las
únicas transiciones permitidas siguen el anillo orientado. Por lo tanto todo
recorrido factible necesita al menos A → B, B → C, C → D y D → A: cuatro.

Cada una de las tres opciones de cada frontera debe ser utilizable: construir
y validar testigos para las **81 combinaciones** de portales (`3^4`), sin
necesidad de ejecutar 81 optimizaciones. Luego resolver la instancia libre de
elección de portales y exigir el mínimo conocido.

#### Aserciones específicas

- Conteo global, reparado, fusionado y exportado igual a **4**.
- Secuencia comprimida de zonas igual a `A, B, C, D, A`.
- Una única visita a B, una a C y una a D; sus servicios se completan antes de salir.
- Por cada frontera, el vector de usos de sus tres portales es una permutación
  de `(1, 0, 0)`, sumando todos los SuperArcs neutrales de cada portal.
- Ningún cruce inverso ni entre zonas no adyacentes.
- Cobertura de los 48 servicios exactamente una vez en el recorrido completo.
- No exigir un portal particular: las tres opciones son alternativas válidas.

El testigo divide el servicio de A entre el comienzo y el final. El objetivo
de cruces también permite servir todo A al comienzo y volver al final sin
servicio pendiente, con los mismos cuatro cruces. No rechazar ese empate:
exigir servicio pendiente en A al regresar requeriría una restricción adicional
que no forma parte del objetivo actual.

Como variante sin los doce giros prohibidos, mantener los mismos cuatro cruces
mínimos y aceptar también la secuencia inversa `A, D, C, B, A`.

## Qué verificar en cada ejecución

- Existe una solución.
- La cantidad obtenida coincide exactamente con el mínimo esperado.
- La suma de las multiplicidades de los arcos neutrales coincide con los cruces informados.
- El recorrido es continuo, está conectado al depósito y sirve cada registro requerido exactamente una vez.
- Tras resolver los subproblemas y fusionar, se conservan los cruces con sus direcciones y multiplicidades.
- El conteo independiente de cambios de zona en el recorrido final coincide con el resultado.

Incluir todos los SuperArcs neutrales elegibles, aunque compartan `edge_id`.
No deduplicar por frontera ni por par de zonas.

En el CLI, comparar con `crossings` de `BEST_CLUSTER_PATH_RESULT`. No comparar
con `OBJ` del archivo de solución, porque ese campo contiene distancia.

No exigir un orden específico cuando existan varios recorridos óptimos.

## Variantes para reforzar la cobertura

- Cambiar IDs de nodos y zonas: el óptimo debe mantenerse.
- Multiplicar los costos físicos por 100: el mínimo de cruces debe mantenerse.
- Repetir dos veces un recorrido testigo, manteniendo servicio único: el contador debe incluir ambas ocurrencias. Esto prueba conteo, no optimalidad.
- Incorporar una fixture donde exista un recorrido más corto con más cruces: el solver debe elegir el de menos cruces. Justificar ambos testigos y el mínimo antes de agregarla.

## Implementación y ejecución previstas

Extender las pruebas existentes de `tests/best_cluster_path_solver_test.cpp`
para el modelo y la fusión, y `tests/best_cluster_pipeline_test.py` para el CLI.
Usar archivos de entrada y salida en directorios temporales, sin sobrescribir
datos del proyecto.

Los tests del modelo deberían resolver con gap cero y exigir estado óptimo.
El CLI actual solicita gap 0.01: verificar igualmente el número exacto conocido;
su indicador de optimalidad por sí solo no reemplaza esa comparación.

Los esperados deben justificarse por la topología y los testigos anteriores,
sin obtenerlos ejecutando el mismo solver que se quiere verificar.

Al fallar, informar el caso, el valor esperado, los cruces globales, los cruces
tras la reparación y los cruces finales, junto con la secuencia de zonas.
Un timeout debe reportarse como fallo de ejecución.

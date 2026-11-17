# Algoritmo de clustering por calles divisorias

Entrada: un grafo con un conjunto `E` de aristas obligatorias y un porcentaje
`p`.

1. Marcar como zona neutra los nodos de avenidas y calles primarias.
2. Clusterizar las aristas obligatorias sin atravesar nodos ni calles neutras.
3. Calcular el tamaño máximo objetivo en cantidad de aristas:
   `L = floor(|E| * p / 100)`. Si `L < 1`, el porcentaje es inválido. Elegir
   el cluster más grande, `C`. Si
   `|C| <= L`, terminar; en caso contrario, continuar con `C`.
4. Entre las calles neutras limítrofes a `C`, elegir la de mayor longitud
   geográfica. En un empate, usar el orden de las aristas del grafo.
5. Calcular el centro geográfico de `C` (v) y elegir el nodo no neutro más cercano
   que pertenezca a una calle con nombre incidente a la frontera elegida.
6. Si esa misma calle llega, sin cambiar de nombre ni atravesar una tercera
   frontera, hasta otro límite de `C`, convertir todo ese tramo en neutro y
   volver al paso 2.
7. Si no existe ese tramo, ordenar los nodos candidatos de izquierda a derecha,
   considerar `v` la posición elegida en el paso 5 y probar `v + 1`.
8. Si tampoco existe, probar `v - 1`.
9. Repetir los pasos 7 y 8 aumentando el desplazamiento:
   `v + 2`, `v - 2`, `v + 3`, `v - 3`, hasta encontrar una calle válida. Si
   se agotan los candidatos, terminar con error sin generar una partición.

Un extremo de la calle también cuenta como límite de `C` cuando convertir el
tramo hasta ese extremo en neutro separa efectivamente el cluster.

Sólo `avenida` y `primary` forman la red neutra inicial. Los tramos creados por
el algoritmo se conservan como `divider_N`. La proporción indicada con
`--percentage` es `p`: el límite crece con la cantidad de aristas obligatorias
del input y no altera la selección de la calle divisoria.

Después de elegir los divisores, un componente obligatorio que sea un único
tramo de calle entre dos nodos neutros puede incorporarse a un cluster vecino
de ambos extremos. Se consideran solo vecinos obligatorios que no sean
fronteras ni otros tramos candidatos. En orden del menor ID de registro de
cada tramo, se elige el vecino común de menor ID con capacidad dentro de `L`.
Los registros paralelos cuentan una vez para reconocer la forma del tramo y
por separado para calcular su tamaño. Luego se recalculan las pertenencias de
las fronteras. Las aristas opcionales heredan el cluster interior más cercano
por distancia física a través de la red y no cuentan para el límite. Se usa
una búsqueda multifuente desde los extremos de las calles interiores, con
longitudes geográficas de los tramos; cada opcional se asigna según la distancia
a su punto medio. La proximidad ignora los sentidos de circulación: no es un
certificado de accesibilidad del recorrido. Los empates eligen el menor ID.

Las fronteras compartidas conservan todas sus pertenencias y pueden atravesarse
para medir distancia, pero no actúan como semillas exclusivas de su primer
barrio. Una frontera con un único barrio sí puede propagar ese barrio. Así se
evita extender artificialmente el barrio de menor ID desde una frontera
compartida hacia un acceso interior vecino. Sin coordenadas, BFS conserva
longitudes unitarias como alternativa; Streets exige coordenadas.

## Contratos de implementación y metadatos

BFS y Streets comparten la preparación de registros, incidencias, límite de
requeridos y asignación de opcionales en `partition_common.py`. El resultado
`PartitionResult` expone `edges`, `assignments`, `maximum_required_size`,
`neutral_nodes` y `divider_count`; conserva también el desempaquetado posicional.
`CoordinateGeometry` conserva el mapa `virtual_to_edge` para proyección; ya no
almacena `virtual_to_original` ni `deposit_adjacent`.

`write_clusters` recibe por nombre `required_count`, `target_size` y
`maximum_required_size`; no infiere la política a partir de la salida.
`aristas_originales_activas` cuenta todos los requeridos del grafo, incluidas
las fronteras físicas. El máximo cuenta solo requeridos con cluster positivo,
excluyendo opcionales y fronteras `-1`, también al releer y proyectar una
partición. La proyección valida el porcentaje, pero admite un objetivo menor
que una arista y escribe en ese caso el objetivo histórico de una arista.
La generación exige `floor(|E| * p / 100) >= 1`.

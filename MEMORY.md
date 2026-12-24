# Plan de ahorro de memoria RAM

Este documento registra mejoras posibles sin afirmar que todas sean prioridad inmediata.

## 1. Evitar celdas creadas solo por referencias

- Riesgo: `set_sources()` crea una `Cell` para cada referencia mediante `sheet_get_or_create_cell()`, aunque la referencia apunte a una celda vacía.
- Mejora: resolver referencias con `sheet_get_cell()` y crear celdas fuente solo si una operación necesita almacenar un valor o estilo.
- Riesgo a preservar: el grafo debe seguir incluyendo dependencias aunque la celda fuente esté vacía; al escribirla después debe recalcularse el target.
- Estado: implementado (`sheet_set_input()` evita crear fuentes inexistentes y usa `sheet_get_cell()` al registrar dependencias).

## 2. Liberar celdas completamente vacías

- Riesgo: borrar contenido y estilos puede dejar una `Cell` vacía en el hash.
- Mejora: eliminar una celda cuando no tenga `formula`, valor calculado, bg/fg, `sources` ni `targets`.
- Riesgo a preservar: una celda puede estar vacía y ser fuente de fórmulas; no debe borrarse mientras participe en `targets`.
- Estado: implementado (`sheet_remove_empty_cell()` elimina celdas vacías sin fuentes, targets, estilos ni valor).

## 3. Compactar undo/redo

- Riesgo: `UndoAction` contiene campos de texto, bg, fg y ancho aunque una acción solo use uno de ellos.
- Mejora: usar variantes/union discriminadas por `UndoKind`, con texto solo para `UNDO_SET_INPUT` y campos de estilo solo para sus acciones.
- Estado: implementado (`UndoAction` usa una unión discriminada por tipo para texto, color y ancho).

## 4. Reducir deduplicación de estructuras de grafo

- Riesgo: cada arista se representa en `sources` y `targets`.
- Mejora: mantener solo `targets` y almacenar coordenadas de refs, o una estructura intermedia compartida; evaluar el costo de búsqueda.
- Estado: pendiente.

## 5. Portapapeles dinámico

- Riesgo: `Clipboard.cells[256][64]` es fija y puede reservar gran parte del UI aunque esté vacío.
- Mejora: asignar un array lineal con `rows * cols` al copiar.
- Estado: pendiente.

## 6. Undo/redo con límite de memoria

- Riesgo: hasta 256 grupos pueden conservar muchos textos duplicados.
- Mejora: añadir límite por bytes de texto además del límite por grupos, o usar un pool de strings.
- Estado: pendiente.

## 7. Evitar duplicar texto simple

- Riesgo: texto simple puede existir en `formula` y en `TYPE_TEXT.text`.
- Mejora: reutilizar el raw text o representar texto calculado sin otra asignación cuando sea un literal simple.
- Estado: pendiente.

## 8. Estilos compactos

- Riesgo: `Cell` siempre reserva RGB bg y fg para todas las celdas.
- Mejora: guardar estilos en un pequeño objeto/puntero compartido o tabla de colores solo para celdas con estilo.
- Estado: pendiente.

## 9. Hash table más compacta

- Riesgo: 1024 buckets consumen memoria fija aunque haya pocas celdas.
- Mejora: medir uso real y bajar/redimensionar dinámicamente si se mantiene la dispersión.
- Estado: pendiente.

## 10. RefList temporal fijo o pool

- Riesgo: `RefList` usa realloc para fórmulas con muchas referencias.
- Mejora: usar un arreglo embebido pequeño dentro de `RefList` y crecer solo al superar su capacidad.
- Estado: pendiente.

## 11. Buffers temporales

- Riesgo: buffers temporales como ajustes de fórmulas tienen tamaños fijos en `ui.c`.
- Mejora: usar buffers solo dentro de operaciones concretas o extenderlos a un pool compartido si se demuestran cuellos de botella.
- Estado: bajo impacto esperado.

## Orden recomendado

1. Undo compacto.
2. Evitar celdas fantasma por referencias.
3. Liberar celdas vacías con seguridad.
4. Portapapeles dinámico.
5. Grafo compacto.
6. Pool de undo/strings.

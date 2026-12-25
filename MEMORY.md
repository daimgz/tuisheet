# Plan de ahorro de memoria RAM

Este documento registra mejoras posibles sin afirmar que todas sean prioridad inmediata.

## 1. Evitar celdas creadas solo por referencias

- Riesgo: `set_sources()` puede crear una `Cell` para cada referencia mediante `sheet_get_or_create_cell()`, aunque la referencia apunte a una celda vacía.
- Riesgo UX: una celda vacía puede convertirse después en el origen de una suma o fórmula; si no queda registrada como fuente, el target no se recalcula.
- Mejora segura: mantener la celda fuente aunque esté vacía mientras tenga targets que dependan de ella. Esto conserva el grafo y permite recalcular al escribir un valor.
- Alternativa futura: no crear celdas fantasma, pero almacenar en cada fórmula una lista de referencias pendientes y realizar una búsqueda o registro inverso al escribir una celda.
- Estado: revertida (`set_sources()` vuelve a usar `sheet_get_or_create_cell()`); no debe marcarse como ahorro hasta existir una alternativa que preserve dependencias vacías.

## 2. Liberar celdas completamente vacías

- Riesgo: borrar contenido y estilos puede dejar una `Cell` vacía en el hash.
- Mejora: eliminar una celda cuando no tenga `formula`, valor calculado, bg/fg, `sources` ni `targets`.
- Garantía UX: una celda referenciada por otra fórmula debe conservar su `target_count > 0`, incluso si no tiene valor ni texto propio; borrarla rompería el recálculo cuando se vuelva a escribir.
- Estado: implementado con esa protección (`sheet_remove_empty_cell()` elimina solo celdas sin fórmulas, valor, estilos, sources ni targets).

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
- Estado: implementado (`Clipboard.cells` es `ClipboardCell *` y se asigna con `ecalloc(rows * cols, ...)`; se libera al reemplazar el portapapeles y al salir).

## 6. Undo/redo con límite de memoria

- Riesgo: hasta 256 grupos pueden conservar muchos textos duplicados.
- Mejora: añadir límite por bytes de texto además del límite por grupos, o usar un pool de strings.
- Estado: pendiente.

## 7. Evitar duplicar texto simple

- Riesgo: texto simple puede existir en `formula` y en `TYPE_TEXT.text`.
- Mejora: reutilizar el raw text o representar texto calculado sin otra asignación cuando sea un literal simple.
- Estado: implementado (`Value.text` es solo texto; puede ser NULL como alias compartido de `formula`, y `text_owned` distingue alias de texto propio).

## 7b. Errores sin asignación y propagación por código

- Riesgo: cada `TYPE_ERR` duplicaba su mensaje con `estrdup()`, incluso en cadenas de celdas que propagan el mismo error.
- Mejora: `Value.error` guarda un `ErrCode` y `err_code_text()` devuelve mensajes estáticos; `Parser.errcode` propaga el código sin depender de la vida del texto de la celda fuente.
- Estado: implementado. Se corrigieron además dos bugs de ciclo detectados al probarlo: `eval_dirty_targets()` ahora tiene guard `propagating` y `eval_cell()` conserva `#CYCLE!` en vez de sobreescribirlo.
- Pendiente relacionado: compartir texto calculado entre celdas (pool de strings inmutables con refcount) requeriría cambiar la propiedad de `ExprValue`; solo conviene si se mide mucho texto repetido.

## 8. Estilos compactos

- Riesgo: `Cell` siempre reserva RGB bg y fg para todas las celdas.
- Mejora: guardar estilos en un pequeño objeto/puntero compartido o tabla de colores solo para celdas con estilo.
- Preparación: `src/cell.c`/`src/cell.h` separan la lógica de celda y encapsulan el estilo tras `cell_style`, `cell_has_bg/fg` y `cell_bg/fg_color`.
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

1. Conservar el recálculo de referencias vacías como primera garantía funcional.
2. Undo compacto.
3. Liberar celdas vacías con seguridad, comprobando `targets` antes de borrar.
4. Portapapeles dinámico.
5. Grafo compacto con soporte explícito para dependencias vacías.
6. Pool de undo/strings.

## Regla general

Cualquier optimización de memoria debe demostrarse con al menos estos casos de UX:

- una fórmula referencia una celda vacía y después esa celda recibe un número;
- una fórmula referencia una celda vacía y después esa celda recibe texto;
- se borra una celda que sigue siendo fuente de otra fórmula;
- una fórmula se mueve/copia y sus dependencias se reconstruyen;
- se hace undo/redo sobre una celda referenciada.

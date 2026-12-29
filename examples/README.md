# Archivo de ejemplo

Abrí la hoja de ejemplo con:

```sh
./tuisheet examples/demo.tsheet
```

Tiene una tabla de productos en `A2:E9` (fila 2 = encabezados), fórmulas en `E3:E9` (`=C3*D3`, etc.) y un resumen en la fila 11 (`=AVG(C3:C9)` y `=SUM(E3:E9)`). La fila 1 (`A1:E1`) está preparada como fila de criterios.

Los colores por defecto de las celdas (fondo blanco, texto negro) y los nombres de color aceptados por `:bg`/`:fg` se definen en `config.def.h` (`STYLE_DEFAULT_BG`, `STYLE_DEFAULT_FG` y `NAMED_COLORS`); si querés cambiarlos, editá `config.h` y recompilá con `make clean all`.

Cosas para probar:

- **Colores y vista previa en vivo**: `:bg lightred`, `:bg litred A2:E2`, `:fg darkblue`, `:bg #f00`, `:bg none`, `:fg none`. Mientras escribís `:bg` o `:fg` el color se previsualiza en el rango destino, tanto en Normal como en Visual, sin modificar la hoja hasta que presiones `Enter`; `none` previsualiza el color por defecto. Acepta nombres de `NAMED_COLORS` (sin distinguir mayúsculas, ignorando `_` y `-`: `light_red`, `LIGHT-BLUE`), `#rgb`, `#rrggbb` y `none`. La prioridad del rango es: explícito > selección Visual > celda actual.
- **Filtro con criterios en vivo**: `:filterui A2:E9` (o seleccioná `A2:E9` en Visual con `v` y escribí `:filterui`). La tabla incluye encabezado y datos, y debe empezar debajo de la fila 1 porque la fila de criterios es `row0 - 1` (`A1:E1`). Escribí `Hardware` en `B1` y `>100` en `C1`: las filas se ocultan en vivo a medida que editás los criterios. `:filterlist` muestra la cantidad de reglas activas y `:filteroff` limpia las celdas de criterios y restaura las filas. Los filtros activos no se guardan en el archivo.
- **Filtro por regla fija**: `:filter C > 100 A2:E9`, `:filter B contains Oficina A2:E9`, `:filterlist`, `:filteroff`. Cada `:filter` agrega una regla (sin rango se aplica a toda la columna). Operadores: `=`, `<>`, `!=`, `<`, `<=`, `>`, `>=`, `contains`, `starts`, `ends`, `blank`, `notblank`.
- **Ordenar**: `:sort asc C2:C9 A2:E9` (o seleccioná `A2:E9` en Visual y usá `:sort asc C2:C9`); también `desc`. El rango clave debe estar dentro de la tabla. Las fórmulas se reescriben y los estilos viajan con las filas.
- **Ocultar/mostrar**: `:hide row 4:5`, `:show row 4:5`, `:hide col B`, `:show col B` (también con selección Visual y `:hide row`, `:show row`, `:hide col`, `:show col`). Participan en Deshacer/Rehacer y se guardan en el archivo.
- **Rellenar rangos**: `:rand 1 100 C3:C9`, `:fill 10 5 D3:D9`, `:today A12`.
- **Visual + comandos**: seleccioná un rango con `v` y flechas o Page Up/Down (también `Shift+Page Up/Down`), o usá `:select A2:E9`; `:goto A1` mueve el cursor. El rango se agrega automáticamente como último argumento de `:bg`, `:fg`, `:hide`, `:show`, `:fill`, `:today`, `:rand`, `:filter`, `:sort` y `:filterui`. Un rango explícito tiene prioridad sobre la selección, y la selección Visual sigue visible mientras escribís `:`.
- **Deshacer/rehacer**: `u` / `U` después de editar, colorear, ocultar, ordenar o filtrar.
- **Guardar**: `Ctrl-S` o `:w` (`:wq` guarda y sale); los filtros activos no se persisten.

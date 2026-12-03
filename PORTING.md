# Guía de porte de midirain-core

Cómo llevar el núcleo a otro firmware de sintetizador. El núcleo es C11, sin
`malloc`, sin coma flotante y sin variables globales mutables. Solo usa
`<stdint.h>`, `<stddef.h>` y `<string.h>` (`memset`/`memcpy`). Tampoco usa
helpers de 64 bits.

Nota para CPUs sin división por hardware (por ejemplo Cortex-M0): el núcleo
evita los helpers de 64 bits, pero sí divide enteros de 32 bits, así que el
compilador necesita su rutina de división de 32 bits (`__aeabi_uidiv` y
similares, que trae libgcc o compiler-rt). Enlázala, o el enlace fallará.

## 1. Lo que el firmware debe aportar

Rellena una `struct mr_host` y pásala a `mr_init`. El núcleo guarda una copia.

| Callback | Obligatorio | Qué hace |
| --- | --- | --- |
| `send(ctx, status, note, velocity)` | sí | Recibe `0x90` (note on) y `0x80` (note off), canal en los bits bajos = 0. Devuelve 0 si la nota se aceptó. El firmware decide a qué pista/canal va. |
| `track_name(ctx, track, out[16])` | no | Escribe el nombre de la pista (0-based) en UTF-8, por ejemplo `"T1 · DX7"`. Sin él no se pinta nombre. |
| `track_count(ctx)` | no | Número de pistas. Con 0 (o sin callback) el campo Track de la página Play queda oculto. |

Además:

- Una instancia es `struct mr_instance` (`MR_INSTANCE_BYTES` = 6144 bytes,
  alineada a 8). Puede ser estática: el núcleo no reserva nada más.
- `mr_init(m, &host, seed)` deja los valores por defecto y la lluvia apagada.
- Reloj: milisegundos en `uint32_t` que dan la vuelta sin problema. Es el mismo
  reloj para `mr_process`, `mr_dirty` y `mr_draw_rows` (el de dibujo puede ir un
  poco por detrás del de proceso).

## 2. El bucle principal

```c
struct mr_host_time t = { .bpm = 120, .playing = 0, .mute_new_notes = 0,
                          .play_step = 0, .has_step = 0 };
for (;;) {
    t.bpm = tempo();  t.playing = is_playing();
    t.has_step = has_step_position();  t.play_step = step_16th();
    mr_process(&inst, millis(), &t);       /* >= cada 10 ms */
    /* ... resto del firmware ... */
}
```

- Llama a `mr_process` **al menos cada 10 ms**, siempre desde el bucle
  principal. **Nunca** desde el audio ni desde una interrupción: el núcleo llama
  a `send`, y esa llamada puede hacer lo que quiera el firmware.
- `mute_new_notes = 1` deja de crear notas nuevas (por ejemplo mientras el
  firmware está en pausa o en una pantalla que no debe sonar) sin cortar las que
  suenan: sus note-off siguen saliendo.
- `has_step`/`play_step` son opcionales: con ellos, Sync se re-ancla a los pasos
  (semicorcheas) del secuenciador; sin ellos corre libre a `bpm`.
- `mr_get_params`/`mr_set_params` leen y escriben todos los parámetros (se
  recortan al rango). Cambiar de pista o de modo corta antes las notas abiertas.

## 3. Botones y knobs

El núcleo no lee botones; el firmware los traduce:

| Evento del firmware | Llamada |
| --- | --- |
| Knob 1..4 girado | `mr_knob(&inst, 0..3, delta)` con delta en pasos (+/-) |
| Botón SEL (cambiar de página) | `mr_next_page(&inst)` (Rain → Notes → Play → Rain) |
| Botón PLAY | `mr_toggle(&inst)` (lluvia sí/no; al apagar manda todos los note-off) |
| Tecla mantenida (modo Held) | `mr_note_in(&inst, nota, velocidad)`; velocidad 0 = suelta |
| Pánico, All Notes Off (CC123/CC120), controlador desconectado | `mr_held_clear(&inst)` (olvida las teclas mantenidas) |
| Estado de la lluvia | `mr_raining(&inst)` |

Para saber qué página está activa y qué rótulo y valor lleva cada knob, usa
`mr_page(&inst)` y `mr_field(&inst, k, label, value)` (k 0..3; devuelve 1 si el
campo está atenuado). Las páginas y sus campos son: Rain (Density, Fall, Wind, Distance), Notes (Root, Scale, Low, High),
Play (Mode, Length, Sync, Track). El pie de la pantalla ya los pinta con su
etiqueta y valor; si el firmware tiene rótulos físicos, que coincidan.

## 4. Pintar la pantalla (240 × 240, RGB565)

```c
static uint16_t band[240 * 16];            /* una banda de 16 filas */
unsigned y0, y1;
if (mr_dirty(&inst, &y0, &y1, millis())) {
    for (unsigned y = y0; y < y1; y += 16) {
        unsigned rows = (y1 - y < 16) ? y1 - y : 16;
        mr_draw_rows(&inst, y, rows, band, 240, millis());
        blit(0, y, 240, rows, band);       /* tu función de pantalla */
    }
}
```

- `mr_dirty` dice si hay filas por repintar y cuáles: `[y0, y1)`, con `y1`
  exclusivo. La primera llamada pide toda la pantalla; después, solo cambios de
  cabecera o pie, y las filas de lluvia cada 33 ms mientras llueve o se
  desvanecen salpicaduras y destellos.
- `mr_draw_rows` pinta las filas `y0..y0+rows-1` (las 240 columnas) en un buffer
  de cualquier altura de banda; `stride_px` >= 240. Es pura: no cambia el
  estado, solo depende de él y de `now_ms`, así que el resultado es el mismo con
  bandas de 1, 7 o 240 filas. No necesita framebuffer completo.
- Si el firmware dibuja otra cosa en la pantalla y luego vuelve a mostrar la
  página, llama a `mr_invalidate(&inst)` para que el siguiente `mr_dirty` pida
  todo.
- La pantalla es blanco sobre negro (grises en RGB565). La tipografía (Jost, bajo
  licencia OFL, ver `licenses/`) va incrustada en `src/mr_font.inc`.
- **Si no cabe en la flash:** Jost ocupa unos 12 KB. Compila el núcleo con
  `-DMR_HOST_FONT` y Jost se queda fuera: los textos se dibujan con la fuente
  5 × 7 del aparato (la que casi todos llevan), a 6 px por letra. El firmware
  define entonces esta función:

  ```c
  /* Las cinco columnas del carácter c (bit 0 = fila de arriba), o NULL si va en
   * blanco. c es ASCII imprimible; las minúsculas llegan tal cual, así que una
   * fuente sin ellas las pasa a mayúsculas. */
  const uint8_t *mr_host_glyph(unsigned char c);
  ```

  Así lo hace el FM1, que tiene la flash llena. Las pruebas de este modo:
  `make -C tests test-host`.
- **Si aún falta sitio:** `-DMR_NO_HELD` deja fuera el modo Held (alrededor de
  1 KB entre el núcleo y lo que el firmware necesita para alimentarlo). Mode
  queda siempre en Scale, el campo Mode de la página Play se queda vacío y no
  existen `mr_note_in` ni `mr_held_clear`. El FM1 se compila así. Pruebas:
  `make -C tests test-fm1`.

## 5. Guardar y cargar el estado

```c
uint8_t blob[MR_STATE_BYTES];              /* 32 bytes */
int n = mr_state_save(&inst, blob, sizeof blob);  /* devuelve 32, o -1 */
...
if (mr_state_load(&inst, blob, sizeof blob) != 0) { /* blob inválido: valores por defecto, lluvia apagada */ }
```

El blob lleva cabecera `MR`, versión, los parámetros, si llovía y un CRC16. Es
un blob opaco: guárdalo tal cual en el preset/proyecto del firmware. Cárgalo al
arrancar o al cambiar de preset. Tras `mr_state_load` de un estado con la
lluvia encendida, el núcleo la activa; si no quieres que arranque sola, apágala
con `mr_toggle`.

Si el firmware corta el sonido por su cuenta (por ejemplo al parar el
transporte) y descarta las notas abiertas sin mandar note-off, llama a
`mr_forget(&inst)`: olvida la tabla de voces sin enviar nada. Si además se
pierden los note-off de entrada (pánico, controlador desconectado, All Notes
Off), llama a `mr_held_clear(&inst)` para que ninguna columna Held quede fija.

Cada `mr_process` manda como mucho 16 mensajes (8 note-off y 8 note-on): de las
notas que caen a la vez (una línea de Sync, o varias gotas en el mismo paso)
suenan solo las 8 más fuertes, una por voz.

## 6. Lo que siempre decide el adaptador

El núcleo no sabe nada de estas cosas, y deben ser decisión del firmware:

- **Cómo se entra y se sale de la página**: qué botón o menú abre la pantalla de
  midirain, y a dónde vuelve.
- **PLAY fuera de la página**: si el botón de reproducción del firmware sigue
  controlando la lluvia cuando la pantalla no se está mostrando.
- **Held y el resto del firmware**: en modo Held, las teclas pulsadas son las
  columnas. El adaptador decide si esas teclas, además, siguen sonando
  normalmente (lo habitual es **tragarse** las que van a `mr_note_in`) y cómo se
  reparte el teclado.
- **Grabación**: si las notas que salen de `send` entran a la grabación del
  secuenciador, o solo suenan.
- **Mapa de pistas**: qué significa `track` y a qué voz/canal/destino se envía
  cada nota en `send`.
- **Persistencia**: dónde se guarda el blob de 32 bytes y cuándo.

## 7. Lista de comprobación

- [ ] `struct mr_instance` reservada (estática o en la pila del bucle principal).
- [ ] `mr_host.send` lleva las notas al sintetizador; devuelve 0 si las acepta.
- [ ] `track_name` y `track_count` si el firmware tiene pistas.
- [ ] `mr_process` desde el bucle principal, al menos cada 10 ms, nunca desde
      audio ni ISR.
- [ ] Reloj en ms de 32 bits, con el mismo reloj base para proceso y dibujo.
- [ ] `mr_host_time` relleno con el tempo y, si lo hay, el paso del secuenciador.
- [ ] SEL, PLAY y los cuatro knobs conectados.
- [ ] Modo Held: teclas a `mr_note_in`, decidido si se tragan.
- [ ] Pantalla: `mr_dirty` + `mr_draw_rows` en bandas; `mr_invalidate` al volver
      a la página.
- [ ] Estado: blob de 32 bytes guardado y cargado.
- [ ] En CPUs sin división (Cortex-M0): la rutina de división de 32 bits
      enlazada.
- [ ] Pruebas del núcleo en tu máquina: `make -C tests && make -C tests strict`.

## 8. Ejemplo y simulador

- El adaptador de `fm1_open` (carpeta `midirain-fm1`) es el ejemplo trabajado:
  botones, pantalla, estado y pistas de un firmware real.
- `sim/` compila el núcleo a WebAssembly y lo muestra en el navegador, sin
  firmware: pantalla, cuatro knobs, SEL, PLAY, un teclado para Held y un
  sintetizador sencillo. Es la referencia más rápida de cómo se usa la API
  (`sim/sim.c` es un adaptador de unas 100 líneas que solo incluye
  `midirain.h`).

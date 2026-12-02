# midirain-core

Núcleo portable en C11 del efecto MIDI «midirain»: la lluvia cae sobre columnas
de notas y cada gota que toca el suelo dispara una nota.

Está pensado para incrustarse en el firmware de sintetizadores FM1. Sin
`malloc`, sin coma flotante y sin variables globales mutables; solo usa
`<stdint.h>`, `<stddef.h>` y `<string.h>`.

- API pública: `include/midirain.h`
- Pruebas: `make -C tests && make -C tests strict`
- Licencia: MIT
- Cómo integrarlo en otro firmware: ver `PORTING.md` (se añadirá más adelante)

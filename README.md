# midirain-core

Núcleo portable en C11 del efecto MIDI «midirain»: la lluvia cae sobre columnas
de notas y cada gota que toca el suelo dispara una nota.

Está pensado para incrustarse en el firmware de sintetizadores FM1. Sin
`malloc`, sin coma flotante y sin variables globales mutables; solo usa
`<stdint.h>`, `<stddef.h>` y `<string.h>`.

- API pública: `include/midirain.h`
- Pruebas: `make -C tests && make -C tests strict`
- Licencia: MIT
- Cómo integrarlo en otro firmware: ver `PORTING.md`
- Simulador en el navegador: `sim/build.sh` (necesita WASI SDK 27+, variable
  `WASI_SDK`; por defecto `../tools/wasi-sdk-27.0-arm64-macos`). Genera
  `sim/out/` (`index.html`, `midirain.wasm`, `fonts/`). Ábrelo con un servidor
  local, por ejemplo `cd sim/out && python3 -m http.server 8000` y luego
  http://localhost:8000/ (el navegador no carga `.wasm` desde `file://`).
  Haz clic una vez para activar el sonido.

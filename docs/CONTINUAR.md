# Prisma HOME (OmniLaunch-Mod): cómo continuar

Para una conversación nueva con el asistente: **lee este archivo completo antes de tocar nada.**
El dueño escribe en **español (México, zona America/Mazatlan)**: responde siempre en español.
Este archivo se actualiza al final de cada ronda.

## Qué es

Mod de OmniLaunch 1.4.0 (GPL-3.0): un HOME propio para Nintendo Switch con Atmosphère.
En «Acerca de» se llama **Prisma HOME**. El fork es `inclink/omnilaunch`.

- La rama local es `fork-master`.
- Se sube con `git push fork fork-master:master`, al remoto `fork` = https://github.com/inclink/omnilaunch.

**Partes:**
- **daemon** (`projects/daemon`): reemplaza a qlaunch (`0100000000001000`). Lleva:
  - Instalar cartuchos (`cart_install.cpp`).
  - Aplicar actualizaciones al arrancar (`update_apply.cpp`).
  - El cierre de homebrew al pulsar HOME.
- **menu** (`projects/menu`): applet de biblioteca `0x010000000000100D`, es decir, el lugar del Álbum del sistema.
  - Todo el diseño «Cards» está en `projects/menu/src/cards/`.
- **Prisma TV**: basada en TsVitch, se arma con `projects/tv/prisma-tv.patch`.

## Reglas del dueño (obligatorias)

1. **Nunca subir a GitHub sonidos ni música de Sony/PS5.** Viven solo en su PC y en su SD.
2. **«Dime antes de aplicar»**: un cambio de comportamiento se explica antes de hacerlo, salvo que lo haya pedido directo.
3. **Nunca redistribuir firmware ni claves de Nintendo.**
   - La instalación de cartuchos lee `header_key` del `sdmc:/switch/prod.keys` del propio dueño, generado con Lockpick_RCM.
4. Solo copias legales propias (cartuchos, ROMs). Sabe que jugar en línea con copias instaladas puede causar baneo.
5. Hacer cada arreglo con calma y bien: no romper lo que ya funcionaba.
   - En la última ronda pidió revisar dos veces antes de subir.
6. Quitar o mover cosas solo cuando él lo pide.
   - Si algo es ambiguo, preguntar con una sola pregunta corta.
7. **Ahorrar uso: un chat por ronda.** Cada mensaje relee todo el chat, así que un chat largo gasta mucho más.
   - El dueño manda todo lo de la ronda junto, en una lista. Aprueba en bloque («sí a todo menos el 3»).
   - Rondas de unos 3 a 6 puntos. Si su lista trae más, partirla en rondas y anotarlas en «Pendientes».
   - Abrir solo las partes del código que hagan falta, sin narrar cada paso.
   - **El asistente avisa** cuando conviene pasar a un chat nuevo: al terminar una ronda, o antes si el chat ya va largo
     (mucho código leído, varias builds, muchos mensajes). Antes de avisar, deja este archivo al día y subido, y le da
     al dueño la frase para el chat nuevo:
     `Agrega el repositorio inclink/omnilaunch, lee docs/CONTINUAR.md y sigue con <la siguiente ronda>`
   - Sus faltas de ortografía no importan: escribe rápido y se le entiende.

## Flujo de cada ronda

1. Editar el código.
2. **Revisión rápida** (no compila para la Switch, solo verifica):
   ```
   bash tools/claude/setup.sh          # una vez por sesión nueva
   bash /home/claude/tools/hostcheck.sh <archivos .cpp del menú cambiados>   # debe decir: compile: OK
   bash /home/claude/tools/linkcheck.sh | grep _ZN                         # no debe imprimir nada
   ```
   - Para el daemon:
     ```
     aarch64-linux-gnu-g++ -std=gnu++20 -fsyntax-only -Wall -D__SWITCH__ -include /home/claude/gen/defs.h -Iprojects/common/include -Iprojects/daemon/src -I/home/claude/gen -I/home/claude/libnx/nx/include -idirafter /home/claude/stubs -idirafter /usr/include -idirafter /usr/include/x86_64-linux-gnu projects/daemon/src/<archivo>.cpp
     ```
     `main.cpp` tiene errores conocidos del entorno; ignorarlos.
3. Hacer el commit con estas líneas al final:
   ```
   Co-Authored-By: Claude Opus 5.5 <noreply@anthropic.com>
   Claude-Session: <URL de la sesión actual>
   ```
4. Subir y compilar:
   - `git push -q fork fork-master:master`
   - `gh workflow run switch.yml -R inclink/omnilaunch --ref master`
   - Esperar con bucles de `gh run view <id> --json status,conclusion` de menos de 590 s cada uno.
5. **El workflow publica la build sola como release `b<número>`.** La consola se actualiza desde **Ajustes › Actualizaciones**, o con el aviso que sale al encender.
   - Al actualizar se reinicia **dos veces**: la segunda la hace el daemon tras instalar. Es normal.
   - Al dueño solo hay que decirle el número de build. Ya no copia archivos a mano.
6. Responder en español con lo que cambió, con viñetas y sin relatar los pasos.

**Compilación en GitHub:**
- Tarda unos 10 min la primera vez.
- xmake guarda lo compilado en `build/.build_cache` (cacheado en el workflow). Las rondas siguientes deberían tardar menos.
  - Verificar con `cache hit rate` en el log del job.

**Símbolos de un crash:** workflow `.github/workflows/symbolize.yml` con entradas `run_id`, `binary` y `addrs`. El resultado sale en las anotaciones del check-run.

## Documentos en la PC del dueño (pendientes)

Están en `C:\Users\marti\Desktop\OmniLaunch-Mod`:
- `cambios\NN-*.md` (último hecho: 39).
- Una fila por ronda en `04-MIS-PETICIONES.md` (última: 40).
- Una sección por ronda en `GUIA-COMPLETA.md`.

Se editan con las herramientas del dispositivo, siempre que la PC esté prendida y el escritorio conectado: stage → editar → convertir a CRLF → commit con `expectedMtimeMs`.

**Pendiente:** documentar estas rondas, que aún no están en esos archivos.

| Ronda | Commit | Resumen |
|---|---|---|
| 40 | f90e818 / 4f8d06d | Ajustes estilo iOS; pestañas (Juegos fija); icono de usuario; pantalla de música; panel rápido monocromo; núcleo arcade por carpeta |
| 41 | fe33ee7 | Ventanas con salida suave (`CardsMotion.hpp`); fondo sin parpadeo; barra de estado pareja; reproductor nuevo; ajustes reorganizados; animación PS5 fija |
| 42 | 7e0cc97 | Sin cascada en la fila; notificaciones tipo isla dinámica; brillo de carga; no jugar mientras se instala; íconos de consola y micro SD |
| 43 | 420cb3f | Íconos que aparecen sin parpadeo; isla de instalación; % en batería; sliders táctiles exactos; reproductor teñido por la portada |
| 44 | a2cb22c | **Actualizador**: releases `b<N>`, aviso al encender, descarga en segundo plano y reinicio (build 49) |
| 45 | c06016f | Páginas sin cuadros grises; pantalla de música sin repetir (build 50) |
| 46 | 1dd2920 | **Fondo por capas** (`drawHomeBackground`); arte ajustado al iniciar el juego; cascada de la biblioteca de vuelta; Recibir como interruptor; luz HOME en avisos; mini reproductor (Y = Música, se cierra solo) (build 51) |
| 47 | aa3416b | **Enviar capturas por LocalSend** (`CardsShare.cpp`, `LocalSendSender.cpp`); pantalla de música solo con íconos de juegos (build 52) |
| 48 | ced943c / 8411136 | Caché de compilación; pantalla de música con 18 juegos fijos y sin huecos; la isla no salta al enviar (builds 53–54) |
| 49 | 7a94a4f | Galería: imágenes recibidas, agrupación por fecha, filtros, zoom, navegación, borrado y envío múltiple (build 69) |

## Pendientes (en orden)

1. **Galería propia** (base completada en la build 69): capturas, videos e imágenes recibidas por LocalSend, agrupadas por fecha; filtros Todo / Capturas / Recibidas / Videos; vista completa con navegación y zoom; borrar y compartir una o varias.
   - Queda pendiente explorar un filtro por juego: el escaneo actual encuentra fechas y archivos, pero no tiene una relación fiable entre cada captura y el nombre del juego.
2. **Revisar qué opciones de Ajustes todavía abren la configuración del sistema** y hacerlas propias. Explicarle antes de hacerlo.
3. **Un solo reinicio al actualizar.** Hoy son dos. Hay que planearlo y explicárselo antes.
4. **Documentos de la PC**: las rondas 40–49, cuando la PC esté prendida.
5. **Ideas para después** (no aprobadas aún):
   - Rehacer «¿Quién va a jugar?».
   - Pantallas de error propias.
   - El applet de overlay: mantener HOME, volumen, batería baja.
   - No recomendado: teclado ni la pantalla de emparejar controles.
   - Spotify (Switify/NXpotify) quedó en pausa.

## Dónde está cada cosa (menú, `projects/menu/src/cards/`)

- `CardsHomeActivity.cpp`:
  - Entrada, actualización y dibujo del HOME.
  - `drawHomeBackground`: el fondo como pila de capas, con fijado en `CardsArt::setPinnedBackgrounds`.
  - `drawCard` e `iconFade`: los íconos que cargan.
  - `drawToast`: la isla de notificaciones.
  - La pantalla de música (`m_musicIdle`).
- `CardsHomeSheets.cpp`:
  - Menú +, apagado, ajustes (`settingsSections`, reorganizados con `move()`/`drop()` al final) y pestañas (`goToPage`).
- `CardsSheet.cpp`: render de Ajustes (dos columnas, táctil, `Row::onMove`, `setSlider`).
- `CardsChrome.cpp`: barra superior, islas, batería, Wi-Fi, `drawFramedArt`, `drawConsoleIcon` y `drawMicroSdIcon`.
- `CardsMusicSheet.cpp`: reproductor estilo iPad.
- `CardsMiniPlayer.cpp`: mini reproductor (L+R) y `drawMusicScreen`.
- `CardsInstall.cpp`: instalar cartuchos (diálogo y progreso).
- `CardsReceive.cpp`: Recibir (LocalSend) y la luz del botón HOME.
- `CardsShare.cpp`: enviar capturas.
- `CardsSystemUpdate.cpp`: actualizador.
- `CardsLibrary.cpp`: biblioteca (cascada al entrar).
- `CardsMotion.hpp`: la regla única de entrada y salida de ventanas.
- `core/Config.{hpp,cpp}`: opciones (`cards.*`).
- Textos en `romfs/i18n/es-ES.json` y `en-US.json`: JSON anidado; editarlo con `json.load` / `json.dump(indent=2, ensure_ascii=False)`.

## Leer la consola (si hace falta)

La Switch aparece por USB/MTP como «Nintendo Switch › SD Card» en el Explorador de la PC del dueño.
- Logs del menú y del daemon: `config/OmniLaunch/`.
- Log de la instalación de cartuchos: `config/OmniLaunch/cart_install/log.txt`.

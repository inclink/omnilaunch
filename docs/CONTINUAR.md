# Prisma HOME (OmniLaunch-Mod): cómo continuar

Para una conversación nueva con el asistente: **lee este archivo completo antes de tocar nada.**
El dueño escribe en **español (México, zona America/Mazatlan)**: responde siempre en español.
Este archivo se actualiza al final de cada ronda.

## Qué es

Mod de OmniLaunch 1.4.0 (GPL-3.0): un HOME propio para Nintendo Switch con Atmosphère.
En «Acerca de» se llama **Prisma HOME**. El fork es `inclink/omnilaunch`.

- La rama local es `fork-master`.
- Se sube con `git push fork fork-master:master`, al remoto `fork` = https://github.com/inclink/omnilaunch.
- En una sesión nueva (clon con «Agrega el repositorio…») el remoto es `origin` y la rama `master`: `git push origin master`.

**Partes:**
- **daemon** (`projects/daemon`): reemplaza a qlaunch (`0100000000001000`). Lleva:
  - Instalar cartuchos (`cart_install.cpp`).
  - Aplicar actualizaciones al arrancar (`update_apply.cpp`).
  - El cierre de homebrew al pulsar HOME.
- **menu** (`projects/menu`): applet de biblioteca `0x010000000000100D`, es decir, el lugar del Álbum del sistema.
  - Todo el diseño «Cards» está en `projects/menu/src/cards/`.
- **share** (`projects/share`): módulo de sistema `0100000000001E01` de «Mi otra Switch». Lo enciende el daemon solo cuando el menú lo pide.
- **Prisma TV**: basada en TsVitch, se arma con `projects/tv/prisma-tv.patch`.
- **overlay** (`projects/overlay`): applet de overlay `010000000000100C`, lo que se dibuja encima de los juegos (volumen, menú de apagado). Solo si el dueño lo activa (Ronda 80).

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
   - Ojo: la Switch compila en C++ estricto. Funciones como `strnlen` o `fseeko` pasan aquí y fallan en GitHub (build 104).
   - Ojo: la libnx local es más vieja que la de GitHub. Con estructuras que cambiaron (las de `nfp`, build 118) leer las dos formas con `if constexpr (requires …)`, como en `CardsSettingsScreens.cpp`.
   - Desde la 1.9 `hostcheck.sh` ya no usa `-fpermissive`: dejaba pasar una función `const` que llamaba a otra que no lo es (falló en GitHub).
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
   - Desde la build 100 debe reiniciarse **una sola vez** al actualizar. Si el menú no pudo poner el daemon antes, son dos: no es una falla.
   - **Desde la Ronda 82 al dueño se le habla de versiones («Prisma HOME 1.0»), no de builds.** Ya no copia archivos a mano.
   - **Antes de publicar: subir `version.txt`** (raíz del repositorio): 1.0.1 = arreglos, 1.1 = novedades. El número de build sigue por dentro (`b<N>`, `build.txt`): decide cuál es más nueva.
   - **El mensaje del commit que se publica son las novedades** que lee en la consola: primera línea «Prisma HOME X.Y» y grupos `Nuevo:`, `Mejorado:`, `Corregido:` con puntos `- `, **sin palabras técnicas**.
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

El resumen de las rondas 40–63 quedó en `cambios\40-a-63-RESUMEN.md` (2026-12-16). **Pendiente:** pasarlas a `04-MIS-PETICIONES.md` y `GUIA-COMPLETA.md`.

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

| 50 | ver `git log` («Ronda A») | Ajustes recuperados (onda, movimiento, animaciones, reloj 24 h, imagen de fondo); pantalla de música sin saltos y 30 FPS apagado; la música de fondo vuelve sola; videos de la Galería con sonido; PS Vita por los accesos de Vista; carpeta `Nintendo 3DS` |

| 51 | ver `git log` («Ronda B») | Carpeta `Prisma HOME`; lista de músicas de fondo; sonido de notificación; sección Notificaciones; al pausar una canción vuelve la música del menú |

| 52 | ver `git log` («Ronda C») | Un solo menú de imágenes (Ícono, Portada, Fondo, Logo) para todas las pestañas con juegos; ROMs solo con libretro (logos y arcade incluidos); homebrew solo desde la SD; errores de arte con su motivo real (build 76) |

| 53 | ver `git log` («Ronda C, arreglo») | Arte de RetroArch desde GitHub con índice propio (el servidor de libretro está vacío); elegir entre libretro y SteamGridDB; nombres reales en Arcade (builds 77–78) |

| 54 | ver `git log` («Biblioteca en todas las pestañas») | Una sola regla de fila y biblioteca para todas las pestañas; abrir una pestaña ya no revisa la SD por cada juego; mantener presionado avanza en la biblioteca |

| 55 | ver `git log` («Ronda D») | Batería estilo iPhone; pantalla de bloqueo al encender con PIN opcional; despertar rápido y sin ver el juego antes del bloqueo (build 80) |

| 56 | ver `git log` («Dormir con un juego») | Arreglo real de suspender con un juego abierto; el bloqueo sin tocar duerme de verdad; marca y aviso para juegos en disco USB (Nexus) |

| 57 | ver `git log` («Mi otra Switch») | Ronda E, parte 1: emparejar las dos consolas con un código y medir la velocidad entre ellas (build 84) |

| 58 | ver `git log` («Ronda F») | Galería: A ve o reproduce, Y elige, X envía, − borra; álbumes separados y filtro por juego (build 85) |

| 59 | ver `git log` («Ronda G») | Menú ordenado por temas, sin cambios visibles (build 86; el dueño la probó bien) |

| 60 | ver `git log` («Ronda G, parte 2» y «Pestañas con muchos juegos») | Daemon ordenado por temas; las pestañas ya no cargan portadas que no se dibujan (build 88; la 87 se canceló) |

| 61 | ver `git log` («Mover juegos de la consola al disco USB») | Mover juegos al disco USB, expulsarlo, e ícono sin la marca USB (build 95; falta instalar el módulo nuevo) |
| 62 | ver `git log` («entran y salen juntos») | Cascada suave de los juegos USB; módulo USB permanente (build 96) |
| 63 | ver `git log` («Ronda USB») | Copia al disco más rápida y con MB/s, formatear el disco, carpetas `Prisma HOME` en el disco, capturas y videos al disco, USB 3.0 opcional (build 97; necesita el módulo `prisma3`) |
| 64 | ver `git log` («Ronda 64») | El módulo USB se instala y se prueba desde Prisma; un solo reinicio al actualizar (builds 100 y 101) |
| 65 | ver `git log` («Ronda 65») | Cartucho directo al almacenamiento externo; logo suave; Álbum en Multimedia; solo la marca USB; íconos de DS completos; sonidos propios; registro de RetroArch (build 98) |
| 66 | ver `git log` («Ronda 66») | Tarjeta traslúcida sin su cartucho y vuelta a su color al ponerlo; marca con el cartucho real; dibujo y logo de micro SD; una animación por camino al copiar (build 102) |
| 67 | ver `git log` («Ronda 67») | Pantalla propia de Mandos: buscar, ordenar, batería, vibrar, juntar o separar Joy-Con y desconectar (build 103) |
| 68 | ver `git log` («Ronda 68») | Mandos, parte 2: solo los conectados y sin huecos, vibración, luces al buscar, dibujos con su color; actualizador más estricto (build 106; la 104 no compiló y la 105 se canceló) |
| 69 | ver `git log` («Ronda 69») | Búsqueda de mandos con dibujos grandes; textos cortos, estilo consola, en todo el menú; avisos de Mandos que se quitan solos; mantener arriba o abajo avanza en todas las ventanas (build 107) |
| 70 (parte 1) | ver `git log` («Ronda 70») | Apagar y reiniciar sin corte seco: cierra el juego, retira el almacenamiento externo y funde a negro (build 109; la 108 se canceló) |
| 70 (parte 2) | ver `git log` («Ronda 70, parte 2») | Wi-Fi con pantalla propia: buscar, contraseña y conectar; la de Nintendo queda de respaldo (build 112) |
| 71 | ver `git log` («Ronda 71») | Wi-Fi y Mandos encima de Ajustes; Ronda H completa (certificado de LocalSend, recibir solo del aceptado, xmake fijo); la copia al disco se detiene antes de suspender (build 113) |
| 72 | ver `git log` («Ronda 72») | Ajustes en 13 secciones con títulos de grupo; nombres más claros; la barra de secciones cabe entera (build 114) |
| 73 | ver `git log` («Ronda 73») | Aspecto de Ajustes: usuario y consola arriba, sección con color, `‹ valor ›`, › en filas que abren pantalla, barra de botones por fila, ola apagada atenúa sus filas (build 115) |
| 74 | ver `git log` («Ronda 74») | Pantallas propias de Almacenamiento externo, SteamGridDB y Actualizaciones (con notas de la versión) (build 116, compiló bien) |
| 75 | ver `git log` («Ronda 75») | Fondos desde la Galería; «Música del menú» con portada y duración; Wi-Fi más angosto; aviso al conectar un mando; luz de HOME al ritmo de la isla (build 117) |
| 76 | ver `git log` («Ronda 76») | Conexiones (Wi-Fi, Bluetooth, amiibo, LocalSend); Mandos listados en Ajustes; tamaño de pantalla en la TV y más opciones de TV; zona horaria con UTC; luz fija y vibración con cada aviso; Wi-Fi angosto con «Buscar» arriba (build 119; la 118 no compiló) |
| 77 | ver `git log` («Ronda 77») | `.nro` en pestañas de juegos se quedan en pausa con HOME; pestaña 3DS con homebrew movido; fondo animado propio en Homebrew (build 120) |
| 78 | ver `git log` («Ronda 78») | Música con el estilo de Apple Music: colores de la portada, etiquetas reales, barra que mueve la canción, biblioteca con Álbumes y Artistas, mini reproductor abajo (build 121) |
| 79 | ver `git log` («Ronda 79») | Música, parte 2: botón Biblioteca abajo a la izquierda (pestañas solo arriba), corazón en el reproductor y en L+R, anterior en las dos barras, portadas suaves, sin conteos ni marca de música del menú, movimientos y táctil suaves (build 122) |
| 80 | ver `git log` («Ronda 80») | **Overlay propio** (build 123) (`projects/overlay`, `010000000000100C`): barra de volumen y menú de apagado encima de los juegos; se activa en Ajustes › Sistema › Menús de Prisma (apagado de fábrica) |
| 81 | ver `git log` («Ronda 81») | Overlay funcionando (builds 124–126); build 127: isla de volumen que ya no entra cortada; menú de apagado que sale de la isla; oscurecido más fuerte; menú de apagado del HOME más suave al entrar y salir |
| 81 (parte 2) | ver `git log` («Ronda 81, parte 2») | Menú al mantener HOME encima de los juegos, saliendo de la isla: hora y fecha, batería, brillo, volumen, mandos y «Buscar» que abre Mandos de Prisma (build 128) |
| 81 (parte 3) | ver `git log` («Ronda 81, parte 3») | Menú de HOME como panel a la derecha (build 130, probado bien); build 131: 9 fichas (avión, Wi-Fi, Suspender, Boost, Base en mano, Recibir, Música, No molestar, Ajustes), solo aspecto |
| 81 (parte 4) | ver `git log` («Ronda 81, parte 4») | Build 132: las 9 fichas ya hacen su función (hecha sin el dueño presente: «dale sí a todo»; ver Pendientes) |
| 82 | ver `git log` («Prisma HOME 1.0») | **Versión 1.0**: volumen de un paso, menú de HOME distinto en juego y en HOME, Boost con 3 niveles y barras, oscurecido gradual, Actualizaciones estilo iOS |
| 82 (parte 2) | ver `git log` («Prisma HOME 1.1») | **Versión 1.1**: menú lateral ordenado y mandos en tarjetas, Boost con CPU, GPU y RAM; Mandos y Actualizaciones (con homebrew) dentro de Ajustes, sin ventanas; Recibir sin pantalla |
| 83 y 84 | ver `git log` («Prisma HOME 1.2») | **Versión 1.2**: enviar juegos, ROMs y homebrew a la otra Switch desde el menú +; avisos encima de los juegos (batería baja, capturas y videos, mandos) |
| 85 | ver `git log` («Prisma HOME 1.3») | **Versión 1.3**: enviar sin emparejar (Recibir en una, + en la otra); aviso de descarga completa |
| 87 | ver `git log` («Prisma HOME 1.5») | **Versión 1.5**: textos e íconos que desaparecían al copiar; «Guardar reporte» |
| 88 | ver `git log` («Prisma HOME 1.6») | **Versión 1.6**: envío entre consolas ajustado y con medición; isla sin rebote; Joy-Con puestos dibujados con la consola |
| 90 | ver `git log` («Prisma HOME 1.8») | **Versión 1.8**: ventana de recibir nueva, administrar almacenamiento, lazo de regalo, sonidos propios, sin rebotes, botones abajo |
| 89 | ver `git log` («Prisma HOME 1.7») | **Versión 1.7**: elegir juego base, actualización o DLC al enviar; todo va con su arte; HOME abre la pestaña de lo recibido |
| 91 | ver `git log` («Prisma HOME 1.9») | **Versión 1.9**: enviar varios a la vez, textos de enviar y recibir, isla de música que se va en pausa, Ajustes sin leer la SD al abrir, errores que dicen el archivo |
| 92 | ver `git log` («Prisma HOME 2.0») | **Versión 2.0**: envío de varios que se detenía en el primero, avisos desde los botones HOME y captura, ventana de Mandos, fondo de Homebrew, sonido al iniciar por pestaña |
| 93 | ver `git log` («Prisma HOME 2.1») | **Versión 2.1**: avisos como una gota pegada al borde con la luz azul de HOME, su altura y tamaño los pone el dueño, dibujos con sus imágenes, cartucho y caja en 3D |
| 94 | ver `git log` («Prisma HOME 2.2») | **Versión 2.2**: Ajustes y menú + rediseñados, pantalla propia de botones, regreso del juego sin saltos, galería a pantalla completa, portadas de música guardadas, lazo nuevo, mandos con un solo estilo |
| 95 | ver `git log` («Prisma HOME 2.2.1») | **Versión 2.2.1**: posición de los avisos fija y sin su opción; los botones de un mando ya cambiado se vuelven a poder cambiar o restablecer |
| 96 | ver `git log` («Prisma HOME 2.3») | **Versión 2.3**: Ajustes con las categorías siempre a la izquierda y una sola lista por categoría; menú + con ventana nueva |
| 97 | ver `git log` («Prisma HOME 2.4») | **Versión 2.4**: jugar ROMs en línea (crear sala o unirse, con código) |
| 98 | ver `git log` («Prisma HOME 2.5») | **Versión 2.5**: amigos con aviso y Unirse, salas en el mismo Wi-Fi, ROMs con ñ, aviso de fecha mal y captura al instante |
| 99 | ver `git log` («Prisma HOME 2.6») | **Versión 2.6**: Ajustes regresa un paso a la vez y es sólido, panel de HOME reordenado, cartucho nuevo, menú + en dos columnas, textos revisados |
| 100 | ver `git log` («Prisma HOME 2.7») | **Versión 2.7**: biblioteca hacia los lados, vistas de los juegos (íconos, portadas, lista vertical), pantalla de actividad |
| 101 | ver `git log` («Prisma HOME 2.8») | **Versión 2.8**: batería (nivel, estado, límite de carga), eliminar redes Wi-Fi, avisos del PIN |
| 102 | ver `git log` («Prisma HOME 2.9») | **Versión 2.9**: cartucho que se expulsa, biblioteca suave con efecto gelatina y orden animado, botón Cerrar, pestañas, panel de HOME, luz al recibir |
| 86 | ver `git log` («Prisma HOME 1.4») | **Versión 1.4**: ventana con las consolas cercanas, tarjeta del juego que se llena con su %, animación de la isla nueva, y el envío que no arrancaba |

## Pendientes (en orden)

**Rediseño de Ajustes (2026-12-17, «dale sin miedo»). Va antes que lo demás.** El dueño pidió a ChatGPT una propuesta (larga: categorías, aspecto, subpantallas);
se aceptó con estas correcciones: «Cerrar homebrew» e «Icono de usuario» se quedan como están (ChatGPT los leyó mal); «Reducir música durante avisos» no es opción
aparte (solo si él lo pide); Mandos sigue con la pantalla propia, nunca la de Nintendo; HOME cierra Ajustes, no Prisma; **sin grupos avanzados plegables**.
- **Ronda 72 — hecha** (build 114). **Sin probar en su consola.** Solo orden y nombres; ninguna opción cambió lo que hace.
  - **Una tabla:** `kLayout` en `arrangeSettings` (`CardsSettings.cpp`) dice sección, grupos y filas (por sección de origen y etiqueta). Las `add*Settings` siguen
    armando las filas como antes. Fila que la tabla no nombra: va al final de su sección (`kHome`) y deja `[settings] row not in the layout` en el log.
    **Al agregar una fila nueva: ponerla en `kLayout`.** Renombrar una etiqueta en el código sin cambiar la tabla la manda al final.
  - **Títulos de grupo:** `Row::header` (`CardsSheet`): 48 px, sin foco ni toque (`isHeader`, `standable`); cada grupo en su tarjeta; el título de arriba
    queda a la vista al subir; un título solo al fondo espera a sus filas (`lastVisibleFrom`).
  - Claves nuevas `cards.grp_*`, `set_library`, `set_sound_notices`, `set_system`, `sysupd_check`, `bt_pads` (es y en). Cambiadas: `speed_test`, `bt_grip`, `set_controllers_bt`.
  - Prueba en la PC: `bash tools/settings_test/test.sh <carpeta>` (CardsSheet real, navegación con títulos e imágenes).
- **Ronda 73 — hecha** (build 115, compiló bien). **Sin probar en su consola.** Solo aspecto; ninguna opción cambió lo que hace, salvo que las filas de la ola no cambian con la ola apagada.
  - **Arriba:** «Ajustes» chico y una tarjeta con el usuario del icono de HOME (misma elección que `loadAvatar`) y el nombre de la consola (`setsysGetDeviceNickname`):
    `settingsProfile()` en `CardsSettings.cpp`, puesta en `openSettingsAt` con `CardsSheet::setProfile`. Abrir la hoja con otro título la borra; refrescar la conserva.
  - **Sección elegida** con el color de resaltado (90 % con el foco en ella, 28 % con el foco en las filas).
  - **Valores:** `‹ valor ›` con flechas propias del tamaño de la etiqueta (acento en la fila enfocada); valor en blanco. Los deslizadores ya traían su %.
  - **`Row::opens`:** dibuja › al final y la barra dice «Abrir». Puesto en las filas que abren pantalla (fondo, música de fondo, red, Mandos, fecha, zona horaria, etc.).
    **Al agregar una fila que abre pantalla: `opens = true`.**
  - **Filas de solo información** (sin A, sin izquierda/derecha, sin interruptor): etiqueta tenue y valor más tenue, aunque estén marcadas `enabled = false`.
  - **`Row::active`:** función leída en cada cuadro; en falso la fila se ve apagada y A, izquierda/derecha y el toque no hacen nada. Usada en estilo, color, opacidad y altura de la ola.
  - **Barra de botones** (`CardsSheet::drawHints`, todas las hojas): A Cambiar (interruptor), A Abrir / Seleccionar, cruceta Cambiar (valor o deslizador), Y Mover; sin A en filas de solo información o apagadas.
  - Íconos: Pantalla usa `moon` y Mandos `pad` (ya estaban).
  - Prueba en la PC: `bash tools/settings_test/test.sh <carpeta>`; ahora usa DejaVu Sans (la fuente real del menú) y revisa la barra de botones y la ola apagada.
- **Ronda 74 — hecha** (build 116, compiló bien). **Sin probar en su consola.** Todo en el menú; el daemon no cambió.
  - **Una sola pieza para las tres** (`CardsSettingsScreens.cpp`, `openScreen(SubScreenKind, fromSettings)`): se abren encima de Ajustes como Wi-Fi y Mandos; B regresa a Ajustes, HOME cierra las dos,
    el bloqueo la cierra. Izquierda: lo que se puede hacer (`screenItems`, armado cada cuadro); derecha: lo que es verdad ahora. Los diálogos (`m_userSelect`) y el teclado salen encima; mientras están, la pantalla no toma botones (`held`).
  - **Almacenamiento externo** (Ajustes › Sistema › Almacenamiento, fila nueva `cards.usb_storage`, primera del grupo): `drive.txt` se lee en segundo plano cada 2 s. Barra usado/libre (naranja <15 %, roja <5 %), exFAT/FAT32 (`UsbDrive::exfat`, nuevo),
    juegos (`m_usbGames`), módulo y USB 3.0. Expulsar, Formatear (mismas dos preguntas de antes, Cancelar primero; solo FAT32 o sin leer), USB 3.0 y Módulo USB (este cierra Ajustes, como antes).
    **Las filas viejas de Expulsar, Formatear, Módulo y USB 3.0 siguen en Ajustes** (regla 6): quitarlas solo si él lo pide.
  - **SteamGridDB** (la fila de la clave en Ajustes › Imágenes ahora abre la pantalla): la clave sale como `••••••••  abcd`; «Escribir otra clave» abre el teclado **vacío** (antes salía la clave entera);
    vacío no cambia nada. Al guardarla y al abrir la pantalla se prueba sola (`SteamGridDbManager::checkKey`: una búsqueda; 401/403 = no válida). Quitar pregunta antes. Idioma ‹ › (lista en `CardsHomeShared.hpp`, la misma de Ajustes).
  - **Actualizaciones** («Buscar actualizaciones» ahora abre la pantalla, que busca sola): instalada, más reciente, «Instalar la build N», barra de descarga, error si falla. Mientras está abierta, `pollSystemUpdate` no saca el diálogo ni el aviso; con «Ready» la cierra y reinicia como siempre.
    **Novedades:** pide `releases?per_page=6` y muestra las notas de las builds más nuevas que la instalada (o la instalada). Derecha entra a las notas; arriba/abajo, stick derecho o el dedo las mueven.
  - **Notas = mensaje del commit.** `switch.yml` ahora pone el mensaje completo sin las líneas `Co-Authored-By`/`Claude-Session`/`Signed-off-by` (la pantalla también las quita). **Escribir los commits como notas para el dueño**: primera línea «Ronda N: …» y puntos `- ` cortos en español.
  - Prueba en la PC: `bash tools/screens_test/test.sh <carpeta>` (las tres pantallas reales con un HOME falso; dibuja con DejaVu Sans).
- **Ronda 75 — hecha** (build 117; «sí» el 2026-12-17). **Sin probar en su consola.** Todo en el menú; el daemon no cambió.
  - **Fondos en la Galería** (`openBackgroundGallery(1|2)` en `CardsShare.cpp`): Ajustes › Imagen de fondo (1) y Fondo predeterminado (2) cierran Ajustes y abren la Galería en modo elegir (`m_sharePickBg`).
    Solo fotos (`pickable`); el álbum «Recibidas» se llama «Imágenes» y además lee `config/OmniLaunch/backgrounds` y la carpeta vieja de fondos. Abre en «Imágenes» (o «Todo» si está vacía), sobre la que está en uso (con la marca).
    A o tocar pone el fondo y regresa a la misma fila de Ajustes; Y la ve en grande (ahí A la pone); X «Arte de cada juego» / «Azul (dibujado)»; B regresa a Ajustes. Se quitaron `openWallpaperSheet` y `openDefaultBgPicker` (las listas de nombres).
  - **«Música de fondo» ahora es «Música del menú»** (solo el texto, `cards.set_menu_music`). La carpeta sigue siendo `Prisma HOME/Musica de fondo` (no se movió nada).
    Cada canción con portada y duración: `core/SongInfo` (WAV y OGG/Opus exactos; MP3 con Xing/Info/VBRI exacto, si no por tamaño y bit rate) y `readSongCoverFile`. Se leen en segundo plano, una tarea a la vez (`pumpSongInfo`), y se recuerdan mientras el menú corre (hasta 300).
    **Portada de OGG/Opus** (`songinfo::oggCover`, METADATA_BLOCK_PICTURE o COVERART): también la usan el reproductor y el mini reproductor.
  - **Filas con imagen:** `CardsSheet::Row::picture` / `pictureK` / `pictureIcon` (cuadro de 46 px a la izquierda) y `Row::subline` (segunda línea leída en cada cuadro). Sirven para cualquier hoja.
  - **Wi-Fi:** la lista y los botones van en una columna de 720 px al centro (`kListW`); título y línea de arriba alineados a ella.
  - **Aviso de mando conectado** (`watchPadArrivals` en `CardsPads.cpp`): J1–J8 cada 0.5 s; «Mando Pro conectado · J2». No con Mandos abierto, bloqueado, al abrir o cerrar un juego. Log: `[pads] notice: P… arrived`.
  - **Luz de HOME con la isla** (`homeled::Mode::NoticeIn/Hold/Out`, decidido en `updateHomeLed`): sube con rebote al abrirse la isla (0.42 s, y otra vez si rebota o cambia el texto), se queda encendida mientras está el aviso y se apaga en 0.75 s cuando se va. Vale para todo `showToast`. Recibir (pulsos rápidos) sigue teniendo prioridad.
    **Por confirmar en su consola:** que la luz quede fija (patrón con duración 0, como dice `hidsys.h`) y no parpadee entre las tres partes.
  - Pruebas en la PC: `tools/settings_test` (hoja «Música del menú» con portadas) y `tools/wifi_test` (la lista nueva); `pads_test` sigue bien.

**Lista del dueño del 2026-12-17 (noche), repartida en rondas. Al final de todas, el menú de mantener HOME.**
- **Ronda 76 — hecha** (build 119, la 118 no compiló por las estructuras de libnx; la pidió directo el 2026-12-17, con lo que faltó de la 75). **Sin probar en su consola.** Todo en el menú; el daemon no cambió.
  Respuestas del dueño: luz **fija mientras está la isla**; NFC = amiibo; TV = **tamaño de pantalla de la consola** (no la app Prisma TV) y otras opciones de TV sin internet; Mandos = **lista de mandos en Ajustes**.
  - **Luz de HOME** (`HomeLed.cpp`, `NoticeHold`): la forma «sin duración» de `hidsys.h` solo parpadeaba en su consola. Ahora es un patrón sin fin con todos los pasos al mismo nivel (0xC, base 0xF). **Por confirmar** que quede fija.
  - **Vibrar con cada aviso:** `showToast` llama a `m_rumble.notify` (Ajustes › Vibrar con avisos). `Rumble.cpp`: vuelve a leer los mandos en cada aviso, usa la sesión de permiso como Mandos (sin ella, en portátil no vibraba), un poco más fuerte, y dos avisos en 0.6 s cuentan como uno.
  - **Wi-Fi** (`CardsWifi.cpp`): ventana de 712 px (lista de 640). Sin «Ajustes de Nintendo» (ni en la ventana de error: ahí queda Aceptar). «Buscar» es una píldora junto al título (flecha que gira mientras busca); arriba desde la primera red llega a ella; Y busca desde cualquier lugar. Con el Wi-Fi apagado: «Activar Wi-Fi» al centro, bajo el mensaje. El respaldo de Nintendo sigue en Ajustes › Conexiones.
  - **Conexiones** (sección `connections`; filas de `addInternetSettings` y `addBluetoothSettings`): Wi-Fi (abre Wi-Fi), IP, comprobar, prueba, ajustes de red de la consola; Bluetooth y Dispositivos de audio; **amiibo** (pantalla propia); **LocalSend** (pantalla propia); Mi otra Switch.
    El dueño dudó si los audífonos van aquí («no sé si sea indicado»): se quedaron en Conexiones › Bluetooth; moverlos solo si lo pide.
  - **Mandos** (sección `pads`): un renglón por mando conectado (`padRows` en `CardsPads.cpp`: «J1  Mando Pro», batería en %, «Con cable»), A abre Mandos con **sus opciones ya abiertas** (`openPads(true, false, slot)`).
    Debajo: Buscar mandos (abre Mandos buscando), Ordenar mandos (apagada con menos de dos), Cambiar botones, Probar, Vibración. Se quitaron «Mandos conectados ›» y «Cambiar agarre/orden ›».
    Si un mando llega o se va con Ajustes abierto, `watchPadArrivals` rearma Ajustes (`m_padSignature`).
  - **Pantallas nuevas** en `CardsSettingsScreens.cpp`: `SubScreenKind::LocalSend` (recibir ahora, en segundo plano, cuánto tiempo, aceptar solo, luz; a la derecha nombre, estado, IP, puerto),
    `Nfc` (`startNfcRead`: nfp en un hilo, espera 30 s en todos los lectores, monta, lee nombre, propietario, fechas, veces guardado e ID; **solo lee**) y `TvSize`.
  - **Tamaño de pantalla** (`TvSize`, dibujada en toda la pantalla): flechas en las esquinas, 95–100 % como el de Nintendo (`TvSettings.underscan` 0–5), cruceta o stick, A guarda, B regresa al de antes. Solo en la base.
    **Por confirmar:** que cambie en el momento (vi `SetDisplayUnderscan` está desactivado en consolas de venta; se escribe con `setsysSetTvSettings`). Si no cambia hasta volver a ponerla en la base, decírselo. Log: `[screen] tv underscan`.
  - **Más de TV** en Ajustes › Pantalla › Televisión: Rango RGB, Sonido de la TV (mono, estéreo, envolvente; también por `audctl` al momento), Encender la TV con la consola (CEC, bit 2) y Reducir el desgaste (bit 3).
  - **Hora:** «Fijar fecha y hora» muestra la fecha y hora actuales; «Zona horaria» dice `America/Mazatlan · UTC−07:00`; la lista de zonas trae `(UTC−07:00)` en cada una (leídas una vez en segundo plano, `readZoneOffsets`).
  - Pruebas en la PC: `tools/screens_test` (LocalSend, amiibo y tamaño de pantalla con una consola simulada), `tools/pads_test` (lista de Ajustes y abrir con opciones), `tools/wifi_test` (Wi-Fi nuevo).
  - **Idea del dueño, sin hacer:** que la luz de HOME indique un aviso pendiente (como un celular). Preguntarle cuándo se apaga (al abrir Notificaciones, al tocar algo).
- **Ronda 77 — hecha** (build 120; «dale a todo» el 2026-12-17). **Sin probar en su consola.** Todo en el menú; el daemon no cambió.
  - **Regla de pestaña** (`homebrewStaysOpen` en `CardsHomePages.cpp`): lo elegido en el menú + gana; si no, un `.nro` cuya pestaña (`homePage`) no es Homebrew ni Multimedia se queda en pausa con HOME. En Homebrew/Multimedia, como antes (solo los reproductores de TV se quedan).
    Con «Cerrar homebrew» apagado todo se queda; RetroArch siempre se cierra. Se usa al abrir (escribe `hbl_keep_open.txt`, que lee el daemon), en la revisión del primer cuadro y en el texto del menú +.
    Aplica también a ports que caen solos en una pestaña de consola (`retro::portPage`) y a los `.nro` de 3DS y Vita. Si un port en pausa pone lento el menú: «Al pulsar HOME: cerrar» en su menú +.
  - **Pestaña 3DS** (`publishOptionalPages` en `CardsCatalog.cpp`): solo contaba los `.nro` de su carpeta y títulos instalados; ahora también cualquier homebrew movido a ella.
  - **Fondo de Homebrew** (`CardsChrome::drawHomebrewBackground`): cielo claro y 5 cintas suaves (5 bandas de opacidad cada una, ~4300 vértices) que ondulan y se mueven. Es la capa «sin arte» (`BgLayer::homebrew`) cuando `m_page` es Homebrew: entra y sale con fundido.
    Con «Fondo predeterminado» propio o «Imagen de fondo» para todo, gana la del dueño. El bloqueo usa el fondo de siempre. Con «Movimiento del fondo» apagado, quieto.
  - **4K (pregunta del dueño):** se le explicó que no se puede: el sistema saca 1080p como máximo y no hay homebrew que lo cambie; el Tegra X1 no tiene fuerza para eso. Su TV ya escala.
- **Ronda 78 — hecha** (build 121; «si todo» el 2026-12-17). **Sin probar en su consola.** Todo en el menú; el daemon no cambió.
  - **Etiquetas** (`songinfo::tags` en `core/SongInfo`): ID3v2.2/2.3/2.4 (UTF-16, UTF-8, Latin-1; TPE2 si no hay artista), ID3v1 al final, comentarios de OGG/Opus. WAV no.
  - **`cards/SongLibrary`** (reemplaza `SongRowInfo` de la 75): etiquetas y duración de cada canción, leídas una vez en segundo plano; portada chica (128 px) solo cuando se dibuja, máx. 150 texturas (las menos usadas se sueltan y se vuelven a leer).
    Primero portadas, luego etiquetas (32 por tarea). `m_songs` en el HOME; la usan la Música y Ajustes › Música del menú.
  - **Reproduciendo** (`CardsMusicSheet.cpp`): fondo con una imagen de 6×6 hecha de la portada (`makeBlob`), estirada y moviéndose (quieta con «Movimiento del fondo» apagado); portada al 84 % en pausa.
    Zonas: 4 progreso (izq./der. ±5 s, salta al soltar 0.45 s o con A; también con el dedo, `seekTo`), 0 botones, 1 volumen, 3 las cinco pestañas abajo.
  - **Biblioteca:** pestañas Canciones, Álbumes, Artistas, Favoritas, Más escuchadas (L/R). Álbum = etiqueta o carpeta; artista = etiqueta o «Artista desconocido». Álbumes en cuadrícula de 6; Artistas en lista con círculo.
    Barra de abajo (zona 5): canción (vuelve a Reproduciendo), ⏯, ⏭. Se quitó el reproductor compacto de la izquierda (aprobado). Y, X, − y compartir varias, igual que antes.
  - **Títulos:** se muestra el título de la etiqueta si existe; el orden de «Canciones» sigue siendo el de los archivos.
  - **Mini reproductor** (`CardsMiniPlayer.cpp`): barra que sube desde abajo con portada, título, artista, ⏯ y ⏭ (izq./der.), hilo de progreso. Se quitaron aleatorio, anterior y repetir de la barra (aprobado); ZL/ZR, Y, B y L+R igual.
  - Textos nuevos: `music_songs`, `music_artists`, `music_artist_unknown`, `music_count(_one)`; «Top» ahora «Más escuchadas».
  - Prueba en la PC: `bash tools/music_test/test.sh <carpeta>` (crea canciones con ffmpeg, revisa etiquetas y dibuja cada pantalla).
- **Ronda 79 — hecha** (build 122; la pidió directo el 2026-12-17 tras ver la 78, «aplica todo esto»). **Sin probar en su consola.** Todo en el menú; el daemon no cambió.
  - **Reproduciendo:** ya no tiene las cinco pestañas abajo (subían al abrir la biblioteca: el dueño notó que se movían). Un botón **Biblioteca** abajo a la izquierda (`kLibButton`, zona 3)
    abre la biblioteca en la última pestaña; ahí las pestañas están siempre arriba. B regresa al reproductor sobre ese botón.
  - **Corazón** al final del título (`kHeart`, zona 6: arriba desde la barra de progreso o los controles; o con el dedo). Lo mismo en el mini reproductor de L+R.
    Favoritas por nombre de archivo, compartidas: `CardsMusicSheet::favoriteSong` / `toggleFavoriteSong`. Íconos `heart`, `heart_fill`, `heart_small` (`tools/make_heart_icons.py`).
  - **Barra de abajo de la biblioteca:** 600 px al centro (era de lado a lado) con anterior, ⏯ y siguiente (zona 5, columnas 0 canción, 1–3 botones).
  - **Mini reproductor (L+R):** corazón, anterior, ⏯, siguiente (`miniPress`, orden 6-1-2-3). **Táctil arreglado:** buscaba el reproductor arriba de la pantalla (donde ya no está), así que cualquier toque lo cerraba;
    ahora los botones responden, tocar la canción abre Música y solo un toque fuera lo cierra (`handleMiniPlayerTouch`, `m_miniBox`).
  - **Portadas pixeleadas:** la reducción de nxui (`fitSide`) toma un pixel de cada N (vecino más cercano) y las texturas no tienen *mipmaps*. `decodeCover` (en `SongLibrary`) reduce promediando.
    `SongLibrary` guarda dos tamaños: chica 96 px (filas, barra, mini; 150 máx.) y grande 224 px (cuadrícula de álbumes; 36 máx.); `cover(path, now, fade, large)`, `coverSettled`.
    La portada grande del reproductor y la de la pantalla de música también pasan por `decodeCover`. `fitSide` no se tocó (lo usa todo el menú).
  - **Lo que el dueño no tiene por qué ver:** sin «34x» en Más escuchadas (se cuenta igual, solo para ordenar; se muestra la duración) y sin el ícono de casita en canciones usadas como música del menú. Solo el corazón.
  - **Movimiento:** la biblioteca entra en 0.34 s con curva suave (`m_listT`) y casi sin encimarse con el reproductor; la luz de la pestaña se desliza; la fila o el álbum elegido se desliza (`m_hlX/m_hlY`);
    al cambiar de pestaña, abrir o cerrar un álbum el contenido entra desde ese lado (`startSwap`). Táctil: la lista sigue al dedo, pasa los extremos con resistencia y regresa, y un lanzamiento sigue y se frena (`m_flingV`);
    tocar una fila ya no mueve la lista. `kScrollSnap` reemplaza el `-1` que significaba «ir directo a la fila».
  - Prueba en la PC: `bash tools/music_test/test.sh <carpeta>` (ahora con el botón Biblioteca, el corazón, la transición, el lanzamiento y «anterior» por toque).
- **Ronda 80 — overlay propio, parte 1: hecha** (build 123, compiló bien; «avancemos» el 2026-12-18; el dueño aprobó el plan de tres rondas y quiere aprovechar el menú de HOME para agregarle cosas). **Sin probar en su consola.**
  - **Qué es:** `projects/overlay` (target `prisma-overlay`, npdm `overlay.json`, applet tipo Overlay). Reemplaza a `overlayDisp` de Nintendo: **solo puede haber uno**, así que lo que no haga desaparece.
    Lo que dibujaba el de Nintendo: barra de volumen, menú de apagado, menú de mantener HOME, avisos de captura, batería baja, mandos, descargas, volumen alto con audífonos.
  - **No va en `atmosphere/contents` por la build** (`switch.install_contents = false`): queda en `switch/OmniLaunch/bin/overlay/{main,main.npdm}`. Ajustes › Sistema › «Encima de los juegos» › **Menús de Prisma**
    (`CardsOverlay.cpp`) lo copia a `atmosphere/contents/010000000000100C/exefs/` con la marca `prisma.txt` y ofrece reiniciar. Apagarlo borra solo si está la marca (lo de otro no se toca).
    Tras una actualización, `syncOverlay` (al abrir el menú, en segundo plano) pone la copia nueva: corre **desde el reinicio siguiente**.
  - **No se puede probar con una entrada aparte de Hekate** (lo de `atmosphere/contents` vale para todas). Red de seguridad: **mantener L al encender** desactiva los reemplazos de Atmosphère
    (también Prisma, esa vez; **por confirmar** que su `atmosphere/config/override_config.ini` tenga `override_key=!L`). Si no arranca: borrar `atmosphere/contents/010000000000100C` desde Hekate (USB Tools).
  - **Qué hace** (`main.cpp`): mensajes del sistema (log `[msg] N`): 22 (encendido corto) y 27/28/29/32 → pide dormir al daemon por el canal general (`SAMS` 3), **como el de Nintendo: con un juego al frente
    el botón de encendido llega al overlay, no al HOME** (por eso el daemon veía `[sams] msg=3`). 23/24 (mantener encendido) → menú de apagado. 20 (HOME corto) solo cierra el menú. 21 (mantener HOME): por ahora nada.
    Suspender = SAMS 3, Reiniciar = SAMS 6, Apagar = SAMS 5: pasan por `startPowerSequence` del daemon (cierra el juego y suelta el disco), igual que antes.
    **Números 21, 23 y 24 por confirmar en el log** (no se encontró la tabla completa de AppletMessage).
  - **Daemon:** ignora un segundo «dormir» si ya va a dormir (5 s), por `[sams]` o por `[ae]` (`menu_messages.cpp`): el overlay puede pasar lo que el HOME también recibe.
  - **Dibujo:** por software, sin GPU: lienzo RGBA8 de 512×340 por región (`draw.cpp`, stb_truetype con DejaVu Sans y los íconos de `icons/cards`, reducidos promediando) copiado a una capa de 1280×720 en RGBA4444 con *dither*.
    Heap: intenta 12, 10, 8 y 6 MB; con menos de 8 no dibuja, pero sigue pasando el botón de encendido (mantenerlo entonces suspende). Nunca se cierra solo; si falta el applet, espera sin hacer nada.
  - **Barra de volumen** (`ui.cpp`, `VolumeIsland`): la isla del menú (misma caída y rebote), altavoz, barra y número. Lee el volumen cada 50 ms (`audctl`). Si puede leer los botones (`gpio` 25/26) y una pulsación no cambia el volumen en 0.25 s,
    lo cambia él: el log dice cuál de los dos lo hace (`[vol] the console changed it` o `nobody changed it: the overlay does`). **Por confirmar:** que los botones de volumen sigan funcionando.
  - **Menú de apagado** (`PowerMenu`): la misma tarjeta y fichas que el del menú (Suspender, Reiniciar, Apagar; sin Hekate), «¿Reiniciar?/¿Apagar?» con Cancelar primero, táctil, B/HOME cierran, se cierra solo a los 30 s.
    Mientras está abierto tiene los botones (`BeginToWatchShortHomeButtonMessage`) y el juego no los recibe. Acento e idioma de `config.json` del menú.
  - Al arrancar pone `SetScreenShotPermissionGlobally(true)` y `SetAutoSleepTimeAndDimmingTimeEnabled(true)` (como el de Nintendo, se supone) y anota si pide el aviso de salud.
  - **Capturas:** las toma el sistema (desde la 5.0 `caps:sc` ya no tiene la orden); solo el aviso era del overlay. **Por confirmar** que se sigan guardando.
  - **Log:** `config/OmniLaunch/overlay.log` (y `overlay-anterior.log`). Pedirle: `[overlay]`, `[layer]`, `[vol]`, `[msg]`, `[home]`, `[input]`.
  - Prueba en la PC: `bash tools/overlay_test/test.sh <carpeta> [imagen]` (dibuja los cuadros reales sobre una imagen y revisa teclas, táctil y que la capa quede limpia).
- **Antes de la 81 (pedido el 2026-12-18, «tú decide»): textos e íconos que desaparecen al copiar o mover al disco USB.** Capturas del 2026-12-17: tarjetas sin nombre ni ícono, menú de encendido sin íconos ni textos,
  filas de Ajustes vacías (los interruptores sí salen), reloj cortado. Lo ya cargado sigue; lo nuevo no se crea. Se arregla al reiniciar y una vez «solo» (¿al abrir un juego, que relanza el menú?).
  - **Build 125 (diagnóstico):** `GpuDevice::diag` manda al `menu*.log` lo que antes solo iba a stdout/stderr: `[gpu-diag] image budget full`, `image memory refused by the heap`,
    `new picture refused: GPU memory pinned`, `no picture slots left` (cada línea con veces, pinned y heap libre; 1–3, 10, 100, 1000…). Ya existía `[gpu-q] quiesce … NOT proven` (pin pegajoso: desde ahí todo se queda sin liberar → se acaban los lugares).
  - Siguiente: que copie algo al disco hasta que pase y, **sin abrir juegos ni reiniciar**, copie los `menu*.log` de `config/OmniLaunch/` y `cart_install/log.txt`. Arreglar según la línea que salga.
  - Le sugerí apagar el overlay (Ajustes › Sistema › Menús de Prisma) mientras tanto: con él puesto no tiene barra de volumen ni menú de encendido.
- **Ronda 81 — arreglos del overlay (hecha, ver abajo) y después el menú al mantener HOME** (2026-12-18). **Primero: la build 123 no dibuja nada.** El dueño activó el overlay y reinició: no sale la barra de volumen (el volumen sí cambia) ni el menú de apagado;
  **no hay `overlay.log`**; sí están `atmosphere/contents/010000000000100C/exefs/main` y `main.npdm`. La barra de Nintendo tampoco sale: la consola sí intentó arrancar el nuestro.
  - **Build 124 (diagnóstico, nada visible cambia):** el overlay abre su log antes de `appletInitialize` y anota cada paso (`[start] …`); el daemon anota a los 10 s, 30 s y 2 min
    si el proceso `010000000000100C` corre (`[overlay] N s: process running/NOT running`, `checkOverlayProcess` en `main.cpp`).
  - Siguiente: pedirle `overlay.log` y el log del daemon tras actualizar a la 124 y reiniciar, y si hay `atmosphere/crash_reports` o `fatal_reports` con `010000000000100C`.
    Él copia archivos a `C:\Users\marti\Desktop\OmniLaunch-Mod` (carpeta ya conectada en esa sesión; pedir acceso de nuevo en un chat nuevo).
    Ojo: libnx reintenta sin fin si AM responde «ocupado» al abrir el proxy del overlay (`applet.c`, `AM_BUSY_ERROR`): si el log se queda en `[start] applet: asking`, es eso.
  - **Resultado de la 125 (2026-12-18):** el overlay SÍ arranca (`applet rc=0x0`, hid/set/audctl/gpio = 1) y recibe **21 = mantener HOME** y **23 = mantener encendido** (confirmados; 55/56/57 también llegan).
    El volumen lo cambia él. Falla solo la pantalla: `[layer] open rc=0x559` = libnx OutOfMemory. Causa: `__nx_nv_transfermem_size` por defecto 8 MB + 2 cuadros 1280×720 + copia lineal > 12 MB.
    **Build 126:** `__nx_nv_transfermem_size = 0x40000` (como Tesla/Ultrahand) y el log dice el paso que falla y el heap usado. Siguiente: que pruebe si ya sale la barra y el menú de encendido encima del juego.
  - **Build 126 probada (2026-12-18): FUNCIONA.** Sale la barra de volumen desde la isla y el menú de encendido encima del juego. Al dueño le gustó.
    Notas suyas: (1) dentro de un juego, la **entrada** de la isla de volumen se ve cortada (la salida no). Causa probable: el overlay en reposo revisa el volumen cada 50 ms
    (`eventWait(..., 50 ms)`) y el reloj de la animación arranca al detectar el cambio, no al primer cuadro mostrado; el primer cuadro (copia lineal de 1280×720) llega tarde y se
    come el inicio. Arreglo propuesto: el reloj de entrada arranca en el primer cuadro mostrado y en reposo revisar cada ~16 ms.
    (2) El menú de encendido entra y sale «muy seco»: quiere que **salga desde la isla dinámica** (rediseño de la ventana). Propuesta enviada (esperando su sí):
    la isla arriba al centro crece hacia abajo hasta ser la tarjeta (ancho y luego alto, contenido aparece al final) y al cerrar se encoge de vuelta a la isla;
    tarjeta más compacta (Suspender / Reiniciar / Apagar en fila, ícono + nombre; «¿Apagar?» dentro de la misma tarjeta); sin el oscurecido de pantalla completa
    (o uno muy ligero): redibujar 1280×720 en cada cuadro es lo que lo hace tosco. Pregunta abierta: ¿igualar también el menú de encendido del HOME?
  - **Ronda 81 — hecha** (build 127, compiló bien; respuestas del dueño el 2026-12-18: oscurecido «un poquito más» que antes; HOME con el mismo estilo pero **entrando por el mismo lado de siempre**, más suave y con mejor salida). **Sin probar en su consola.**
    - **Reloj de animación** (`anim` en `main.cpp` del overlay): con algo en pantalla avanza máx. 1/40 s por cuadro, así un cuadro lento (el primero tras estar quieto) ya no se come la entrada. En reposo revisa el volumen cada 16 ms (era 50).
    - **Solo se redibuja lo que cambia** (`ovl::FrameState`): la imagen lineal guarda el cuadro anterior; se rellena todo solo si cambia el oscurecido, si no solo las regiones del cuadro anterior. `fill4444` con rectángulo nuevo en `draw.cpp`.
    - **Menú de apagado desde la isla** (`PowerMenu` en `ui.cpp`): una línea de tiempo `progress` 0–1 (abre en `kGrow` 0.55 s, cierra al revés en `kShrink` 0.42 s; abrir a medio cierre sigue desde ahí): la píldora baja, se abre a lo ancho (con rebote), crece hacia abajo y el contenido aparece al final.
      Tarjeta compacta de 480×262 colgada arriba (y=12), negro de isla que pasa a azul oscuro; tres fichas de 124 px; «¿Apagar?» dentro de la misma tarjeta. Oscurecido `kDim` = 0.68 (era 0.55). Con el menú abierto la isla de volumen no sale (está en su lugar).
    - **HOME** (`drawPower` en `CardsHomePower.cpp`): ya no usa `motion::step`; entra en ~0.32 s desde abajo, un poco más chica (0.95→1), con las fichas una tras otra; sale en ~0.23 s bajando y encogiéndose un poco. El oscurecido del HOME no cambió (`drawGlassCard`, lo usan otras ventanas).
    - Prueba en la PC: `bash tools/overlay_test/test.sh <carpeta>` (ahora con `grow0–4` y `shrink0–2`, y revisa que la capa quede limpia).
    - **Ronda 81, parte 2 — hecha** (build 128, compiló bien; 2026-12-18; el dueño: «el menú HOME no entra desde la isla dinámica, el de volumen entra y sale bien», es decir: no había menú y lo quiere saliendo de la isla). **Sin probar en su consola.**
      - **Overlay** (`HomeMenu` en `ui.cpp`): mensaje 21 (mantener HOME) lo abre; otra vez 21, HOME corto, B, tocar fuera o 30 s sin tocar lo cierran. Misma línea de tiempo que el de apagado (píldora → ancho → alto → contenido; al cerrar, al revés). Tarjeta de 600 px colgada arriba; alto según los mandos.
        Arriba hora (24 h o 12 h según `clockUse12Hour` de `config.json`) y fecha, batería dibujada (verde cargando, roja ≤15 %). Brillo (`lbl`, pasos de 10 %, mín. 5 %; A = automático, marca «AUTO»; se guarda con `lblSaveCurrentSetting` al cerrar) y volumen (`audctl`, el mismo destino que la isla). Mantener izquierda/derecha repite; el dedo arrastra la barra.
        Mandos: J1–J8 y «En la consola» (misma lectura que `readLook` de Mandos, el par muestra la batería menor), con batería en % o «Con cable». **Buscar** escribe `config/OmniLaunch/overlay_ask.txt` (`pads <tick>`) y pide HOME (SAMS 2).
      - **Menú** (`takeOverlayAsk`/`pumpOverlayAsk` en `CardsPads.cpp`): al llegar ese HOME (arriba de `HomeDismiss`) o al arrancar desde un juego, si el pedido tiene menos de 20 s abre Mandos buscando (`openPads(false, false, -1, true)`); bloqueado, lo descarta. El daemon no cambió.
      - **Dibujo:** lo que no cabe en el lienzo se dibuja en tiras (`renderFrame`). Con el menú quieto (sin animación, sin botones ni cambios por 0.3 s) no se redibuja la capa.
      - Servicios nuevos en el overlay: `lbl`, `psm`, `time` (log `[start] lbl= psm= time=`); log `[home] menu: …`, `[home] find controllers`; en el menú `[pads] overlay asked for 'pads'`.
      - Prueba en la PC: `bash tools/overlay_test/test.sh <carpeta>` (ahora `home0–8`, `homeout0–1`: abrir, teclas, táctil, Buscar, sin mandos e inglés, cerrar limpio).
      - **Por confirmar:** que el 21 llegue también con el HOME de Prisma al frente; que el brillo cambie en el momento; que «Buscar» abra Mandos buscando con un juego abierto.
    - **Build 128 probada (2026-12-18):** el menú de HOME no salió y el de apagado entra y sale lento; preguntó si la «textura» (en la isla y la ventana) es para ahorrar y si plano ayudaría.
      Causas: (1) tras actualizar corría el overlay viejo: `syncOverlay` copia el nuevo al abrir el menú y la consola lo lee al arrancar → hacía falta **otro reinicio**. (2) Cada cuadro tardaba más de 1/40 s y el reloj de animación avanzaba solo 1/40 s por cuadro: todo se estiraba.
      La textura es el *dither* de la capa de 4 bits por canal (RGBA4444, por memoria), no un ahorro de dibujo; plano o degradado cuesta casi igual.
    - **Arreglos (build 129, compiló bien):** `placeUpdateOverlay` (`CardsOverlay.cpp`) saca el overlay del `update.zip` y lo pone en `exefs` justo antes del reinicio de la actualización (junto a `placeUpdateDaemon`): ya basta un reinicio.
      Overlay más rápido (en la PC 3.8 → 1.8 ms por cuadro del menú de apagado): regiones del tamaño de la tarjeta en ese momento (no la final), sombra solo bajo el borde (`Canvas::clip`), tarjetas por renglones (`roundRows`: el interior se llena de corrido con `blendSpan` o se salta en el borde), mezcla en enteros y tabla para el *dither*.
      Reloj: máx. 1/15 s por cuadro (era 1/40). Oscurecido en los 16 niveles exactos de la capa (sin textura encima del juego; se rellena toda la pantalla solo al cambiar de nivel). Isla negra sólida (0.97 hacía textura).
      **Propuesto, sin hacer (esperando su sí):** fondo de las tarjetas en un color exacto de 4 bits para quitar la textura que queda en ellas.
    - **Build 129 probada (2026-12-18):** el menú de HOME ya sale (con el segundo reinicio). Quejas: apagado aún algo lento; el menú de HOME entra, sale y funciona lento;
      **lo quiere desde el lado derecho, como el original de Nintendo, sin la isla**; mientras está abierto (y al mover sus barras) **la música del menú y del juego se entrecorta**; con overclock en portátil se corta menos, pero la animación igual de lenta.
    - **Arreglos (build 130, compiló bien; sin probar en su consola):**
      - **Sin conversión completa por cuadro:** antes libnx (`framebufferMakeLinear`) pasaba los 1280×720 al orden de bloques de la GPU **cada cuadro**. Ahora `main.cpp` tiene su propia imagen lineal y `ovl::toBlockLinear` (`draw.cpp`) solo pasa los rectángulos tocados (`FrameState::dirty`),
        con una lista pendiente por cada uno de los dos buffers (`pending[slot]`, el slot sale del puntero de `framebufferBegin`). La prueba en la PC compara con el algoritmo de libnx byte por byte.
      - **Prioridad del hilo 52** (era 44): la música del menú y lo del sistema en ese núcleo van primero.
      - **Menú de HOME = panel a la derecha** (`HomeMenu` reescrito en `ui.cpp`): 420 px de ancho, alto completo, entra en 0.26 s (outCubic) y sale en 0.2 s (lineal). Oscurece 6/15 en solo 3 pasos.
        Se dibuja una vez en su propio lienzo (`FrameState::panel`, 420×720) y al deslizarse solo se copia movido (`copyTo4444Shifted`); quieto, solo se redibuja la parte que cambia (`takeDirty` + `Canvas::clip`, que ahora también vale para letras e íconos, y `Canvas::clear`). El foco ya no se desliza (salta).
        Mismo contenido: hora, batería, brillo (A automático), volumen, mandos uno por renglón, Buscar; botones abajo en el panel; tocar fuera lo cierra.
      - **Menú de apagado:** abre en 0.40 s y cierra en 0.30 s (eran 0.55 y 0.42).
      - En la PC (x86): panel deslizándose 0.85 ms por cuadro, mover una barra 0.45 ms, menú de apagado 1.85 ms.
    - **Build 130 probada (2026-12-18): funciona bien** el menú de HOME (panel a la derecha) y el de apagado.
    - **Ronda 81, parte 3 — solo el aspecto** (build 131; pedido directo: «agrega esas opciones pero no su función interna, primero quiero ver cómo queda el menú»). **Sin probar en su consola.**
      - Panel: encabezado de 96 px, barras de 50 px, y abajo **9 fichas de 3×3** (`HomeTile`, `HomeMenu::tile`): Modo avión, Wi-Fi, Suspender / **Boost**, **Base en mano**, Recibir / Música, No molestar, Ajustes.
        Modo avión y Suspender son las del menú original de Nintendo que faltaban. «Base en mano» = el modo sobremesa en portátil (nombre propuesto por el asistente; en inglés «Dock to go»). Recibir = LocalSend (sin decirlo).
      - Interruptores (`homeTileSwitch`): avión, Wi-Fi (encendido de inicio), Boost, Base en mano, Recibir, No molestar: A o tocar cambia **solo el dibujo** (acento = encendido). Suspender, Música y Ajustes: nada.
        `main.cpp` solo anota `[home] tile N on=… (no action yet)`. Barra: «A Activar/Desactivar», «A Abrir», «A Suspender».
      - Movimiento: arriba/abajo pasa por barras → 3 filas de fichas (misma columna, `m_col`) → Buscar; izquierda/derecha entre fichas.
      - Mandos: caben 5 renglones; con más, 4 y «+N».
      - Íconos nuevos `gauge.png`, `dock_hand.png`, `bell_off.png` (`tools/make_quick_icons.py`); los demás ya estaban (`airplane`, `wifi`, `moon`, `download`, `music`, `gear`).
      - Prueba en la PC: `bash tools/overlay_test/test.sh <carpeta>` (ahora `home6` fichas, `home7` siete mandos; revisa movimiento, toque y que el dibujo por partes sea igual al completo).
    - **Ronda 81, parte 4 — hecha** (build 132, compiló bien; 2026-12-22; el dueño no estaba en la PC: «has lo que puedas y dale sí a todo»). **Sin probar en su consola.** Overlay y menú; el daemon no cambió.
      - **Modo avión** (`setWireless`, nifm:s cmd 16, como `core/WifiNifm`): apaga la comunicación inalámbrica. **No toca Bluetooth** (los mandos siguen; decisión del asistente, el de Nintendo sí lo apaga).
      - **Wi-Fi**: `setsysSetWirelessLanEnableFlag`; al encender también nifm 16 = 1 (sale del modo avión, como «Activar Wi-Fi»). **Por confirmar** que apagarlo corte la red en el momento (log `[home] wifi … now wireless= lan=`).
      - **Suspender**: cierra el panel y SAMS 3.
      - **Boost** = CPU 1785 MHz; **Base en mano** = en portátil GPU 768 + memoria 1600 MHz (en la base no cambia nada). Solo velocidades de la tabla de la consola (`clkrst`, `Clocks` en `main.cpp`).
        Se revisan cada 1 s y se suben otra vez (la consola las regresa al abrir o cerrar juegos, con la base, al despertar). Al apagarlas: las de la configuración de apm actual (misma tabla que `restoreNormalPerformance` del daemon, más las 4 de boost).
        Solo en memoria: reiniciar las apaga. Si está sys-clk (`00FF0000636C6BFF/flags/boot2.flag`) lo anota: puede pisarlas. Riesgo dicho al dueño: más batería y calor (la consola se protege sola).
      - **No molestar**: archivo `config/OmniLaunch/quiet.txt`; el menú (`quietNow` en `CardsHomeNotices.cpp`, cada 2 s) calla sonido, vibración y luz de HOME de los avisos; la isla sí sale.
      - **Recibir, Música, Ajustes**: abren el HOME con esa pantalla (como «Buscar»: `askMenu("receive"|"music"|"settings")` → `overlay_ask.txt`; en el menú `OverlayAsk` en `takeOverlayAsk`/`pumpOverlayAsk`).
        **Recibir dejó de ser interruptor**: el menú no corre mientras hay un juego, así que no puede recibir en segundo plano encima del juego. Si el dueño lo quiere distinto, preguntar.
      - Al abrir el panel las fichas leen el estado real (`readTiles`, `HomeMenu::setTileOn`) y otra vez tras cada toque.
      - Log: `[home] airplane mode`, `[home] wifi`, `[home] boost`/`dock to go`, `[clock] …`, `[home] do not disturb`, `[home] asked the menu for '…'`; en el menú `[overlay-ask]` y `[notices] do not disturb`.
      - Sigue pendiente: en Wi-Fi, red actual y «Cambiar» (abre el Wi-Fi de Prisma).
    - (Plan anterior de la parte 4:) la función de cada ficha, cuando el dueño apruebe cómo se ve. Ideas: avión `nifmSetWirelessCommunicationEnabled`/setsys; Wi-Fi como Prisma; Suspender = SAMS 3;
      Boost y Base en mano = reloj de CPU/GPU (`clkrst`/`pcv`, como sys-clk; investigar y avisar riesgos antes); Recibir = el interruptor de LocalSend del menú; Música = mini reproductor; No molestar = callar avisos; Ajustes = abrir Ajustes de Prisma (pedido al menú como «Buscar»).
      Wi-Fi con la red actual y «Cambiar» (abre el Wi-Fi de Prisma) seguía pendiente de la parte 2.
    - (Plan original de la 81 parte 2, ya cubierto arriba lo primero:) overlay + brillo, volumen, batería y hora, mandos; luego modo avión, Wi-Fi, Rendimiento, «Ir a Ajustes de Prisma».
  - **Lo que eligió para el menú** (repartido): **81** = overlay funcionando + brillo, volumen, batería y hora, mandos (J1–J8 con batería, «Buscar» abre Mandos de Prisma).
    **81 parte 2** = modo avión, Wi-Fi (red actual, «Cambiar» abre el Wi-Fi de Prisma), Rendimiento, «Ir a Ajustes de Prisma». Música, después. Quiere agregarle más cosas más adelante.
- **Ronda 82 — hecha** (Prisma HOME 1.0; «sí a todo» el 2026-12-22). **Sin probar en su consola.** Overlay, menú, daemon y workflow.
  - **Volumen** (`projects/overlay/src/volume_logic.hpp`): un clic subía dos. La consola sí responde a los botones; si su cambio se veía antes que el botón, el overlay creía que nadie respondió y lo subía otra vez a los 0.25 s.
    Ahora un cambio a menos de 0.3 s del botón cuenta como suyo, y visto una vez, el overlay ya no lo mueve. Log: `[vol] the console answers the buttons`. **Por confirmar:** si dice `nobody answered the button`, es al revés.
  - **Regla del dueño: dentro de un juego, nada que saque del juego.** El daemon escribe `config/OmniLaunch/front.txt` (`home`, `game <título>`, `other` = homebrew o pantalla de la consola; `publishFront` en su `main.cpp`) y el overlay lo lee al abrir el panel (`readFront`). Listas en `homeTiles` (`ui.cpp`).
    - En juego (6): Modo avión, Wi-Fi, Boost, Vibración, Sin suspender, Suspender; mandos sin «Buscar».
    - En HOME (9): Modo avión, Wi-Fi, Suspender, Boost, Vibración, No molestar, Recibir, Música, Ajustes; mandos con «Buscar».
    - No molestar solo en HOME: hoy todos los avisos salen ahí. Con la 83, regresarlo también al juego.
    - **Vibración** (`hidPermitVibration`): es la de la consola entera. **Sin suspender** (`appletSetAutoSleepTimeAndDimmingTimeEnabled`): solo con ese juego al frente; con otro juego se apaga sola. **Por confirmar** las dos.
  - **Boost** (`BoostState` en `ui.hpp`, `Clocks` en `main.cpp`): A sube de nivel (Suave 1224/460, Medio 1581/537, Máximo 1785/614 MHz con batería; con buen cargador la gráfica 460/614/768) y luego apagado. X, o dejar el dedo, abre dos barras.
    **Tope de la gráfica con batería como sys-clk: 614 MHz en Mariko, 460 en el primer modelo** (`boostGpuLimit`; modelo por `setsysGetProductModel`). La build 132 ponía 768 con batería: era un error. En la base solo cambia el procesador. «Base en mano» se quitó (aprobado).
    **Ojo:** en el overlay `appletGetOperationMode` se queda con lo que era al arrancar; usar `Clocks::docked()`.
  - **Entrada y salida:** panel y oscurecido salen juntos en 0.26 s, por cada paso de la capa (antes eran 3); el de apagado también baja parejo. Al deslizarse solo se copian renglones (`FrameState::panel16`).
    Prioridad 44 solo mientras se mueve (52 el resto) y el log espera (`holdLog`). Log: `[frame] menu moved: N frames, slowest X ms, drawing Y ms`: **pedirle `overlay.log` después de abrirlo en el juego donde iba lento.**
  - **Actualizaciones:** ícono (`prisma.png`), versión, tamaño, «Descargar e instalar», y Novedades por grupos (`noteGroup`). Sin builds ni errores técnicos (quedan en el log). `versionOfTitle` lee la versión del título del release. «Acerca de» muestra la versión de Prisma y abajo la de OmniLaunch.
  - Pruebas en la PC: `tools/overlay_test` (volumen, fichas en juego, topes de Boost, oscurecido paso a paso) y `tools/screens_test`.
- **Ronda 82, parte 2 — hecha** (Prisma HOME 1.1; lista directa del dueño, 2026-12-23, tras probar la 1.0). **Sin probar en su consola.** Donde contradiga a la 1.0, vale esto.
  - **Textos (regla del dueño): formales y cortos, como los de iOS.** Nada de «a tu gusto», «para no forzarla» ni frases de asistente. CPU, GPU y RAM con esas siglas. Niveles de Boost: Bajo, Medio, Alto, Manual.
  - **Menú lateral:** fichas de 4 por fila (`kTilesAcross`). Fila 1 **igual en juego y en HOME**: Modo avión, Boost, No molestar, Suspender. Fila 2 solo en HOME: Recibir, Música, Mandos, Ajustes.
    Quitadas: Wi-Fi (al quitar el modo avión vuelve solo), Vibración y Sin suspender (no les vio sentido). Al arrancar, el overlay deja la vibración encendida **una vez** si la 1.0 la dejó apagada (`vibration_reset.txt`).
    Mandos en tarjetas con su dibujo y color reales (`drawPads`, `kPadArt`), ya no en lista.
  - **Boost:** tercera barra, RAM (1331 / 1600 MHz); en la base GPU y RAM las lleva la consola. El botón de su página apaga y **vuelve a encender** lo que había (`switchBoost`, `m_boostLast`).
  - **Recibir sin pantalla:** se quitó `openReceive` y todo su dibujo. La ficha pide `receive_on` / `receive_off` y el panel se queda abierto; el menú deja `config/OmniLaunch/receiving.txt` mientras está encendido (`updateHomeLed`). Lo que llega se pregunta con el diálogo de siempre.
  - **Secciones de Ajustes con contenido propio** (`CardsSheet::Panel`: `draw`, `input`, `busy`; `Section::key`; `enterContent` = B sale directo). Se ponen al final de `arrangeSettings`.
    - **Mandos** (`CardsPads.cpp`): ya no es ventana; `startPads`/`endPads` según `sectionKey()`. La búsqueda ocupa el lugar de los mandos. Se quitaron la lista y las filas de esa sección, y la vibración de la consola; «Probar botones» está en el menú de cada mando.
    - **Actualizaciones** (`CardsSettingsUpdates.cpp`, nuevo): Prisma HOME y homebrew juntos; busca solo al quedarse 0.6 s en la sección, y otra vez a los 10 min. Se quitaron la ventana y la hoja de homebrew.
  - La ficha Mandos del HOME, la de Actualizaciones y las del menú lateral abren Ajustes en esa sección (`openSettingsSection`).
  - Pruebas en la PC: `overlay_test`, `pads_test`, `screens_test` (también Actualizaciones) y `settings_test`.
- **1.1 probada por el dueño (2026-12-23): «funcionaron bien».** No dijo por separado si emparejó las dos consolas: preguntarle.
- **Ronda 83 — avisos encima de los juegos: hecha, menos descargas** (Prisma HOME 1.2, build 136, compiló bien; 2026-12-23). **Sin probar en su consola.** Solo overlay (necesita Menús de Prisma activado).
  - `NoticeIsland` en `ui.cpp` (la misma isla del volumen, 2.6 s, uno a la vez; el volumen o un menú la quitan) y `notice_logic.hpp` (cuándo avisar, sin libnx). `NoticeWatch` en `main.cpp` lee la consola.
  - **Batería:** a 15 % y a 5 %, una vez cada una hasta cargar. Sale también con No molestar.
  - **Mandos:** conectado, desconectado y batería baja (25 % o menos). Solo con un juego o homebrew al frente (en HOME avisa el menú). Lo que cambia debe durar 1.5 s; mover de lugar no avisa; los Joy-Con de la consola tampoco.
  - **Capturas y videos:** no se usó `ovln`. Cada segundo se pregunta a `caps:a` por la última (`capsaGetLastOverlayScreenShotThumbnail` / `…MovieThumbnail`), que trae su imagen chica; además se pide el mensaje 92/93 (`appletSetAlbumImageTakenNotificationEnabled`).
    **Por confirmar** cuál de los dos funciona. Si no sale: pedir `overlay.log`, líneas `[notice]`, `[overlay] screenshot notices` y `[msg]` justo después de una captura.
  - Avisos de descargas: hechos en la Ronda 85, sin `ovln`.
  - Prueba en la PC: `tools/overlay_test` (`notice0–4`, `noticein0–2`).
- **Ronda 84 — enviar a su otra Switch (parte 2 de la Ronda E; el modo de uso cambió en la 85): hecha** (Prisma HOME 1.2, build 136; la 135 no compiló; 2026-12-23; la pidió directo). **Sin probar en su consola.** Las **dos** consolas necesitan la 1.2 (`kVersion` 2).
  - **Uso:** en la otra, activar **Recibir** (o abrir Mi otra Switch). En esta, + sobre un juego › «Enviar a mi otra Switch». La otra pregunta y elige micro SD o memoria (con «Aceptar solo», va a la de «Instalar cartuchos en», salvo que se reemplacen archivos).
    Progreso en la isla de instalar. Se detiene desde el mismo menú + o en Mi otra Switch.
  - **Qué se envía:** juegos de Switch **instalados**, con su actualización y DLC; ROMs (con lo que nombren su `.cue`, `.gdi` o `.m3u`); homebrew con su carpeta; `.nro` de 3DS. **No:** datos de guardado, PS Vita (Vista), juegos del disco USB.
    **El cartucho puesto no se envía** (cambio respecto al diseño): se le dice que lo inserte en la otra o que lo instale primero.
    Lo comprado en la eShop no se envía (ticket personal, `es` 10/12): si es el juego, se dice antes; si es la actualización o un DLC, va el resto y se avisa. Los tickets comunes sí van (`es` 22/23 y 1).
  - **Módulo** (`projects/share`): `Transfer.cpp` (protocolo: quien recibe pide cada parte, así sabe seguir donde iba), `Games.cpp` (ncm, es, ns), `Files.cpp`, y el control en `main.cpp`. Ahora con permiso a todos los servicios y 4.5 MB de memoria.
    Cada mensaje lleva su HMAC-SHA256: no hay una comprobación aparte al final. Si se corta (Wi-Fi, suspensión) sigue solo hasta 10 min. Lo incompleto se borra al cancelar o, tras un apagado, la siguiente vez que arranca el módulo (`parts.txt`).
    Solo escribe en `roms/`, `switch/` (nunca `switch/OmniLaunch`) y `Nintendo 3DS/`; un archivo distinto con el mismo nombre se avisa antes de reemplazarlo.
  - **Daemon** (`share_control.hpp`): con algo en curso (archivo `busy`) no apaga el módulo por un juego ni al dormir; le dice qué juego hay en `game.txt` y el módulo se pausa solo. El juego se registra cuando no está abierto.
  - **Menú:** `CardsSendGame.cpp`. `usbBusy()` ahora incluye las transferencias: no se mezclan con copias, actualizaciones ni suspensión sola.
  - **Por confirmar:** `es` 22/23 y la lista de tickets personales; que el juego recibido salga en HOME y abra; velocidad; que una transferencia siga tras suspender.
    Si falla: `config/OmniLaunch/share/log.txt` de **las dos** consolas (dice el paso y el código).
  - Pruebas en la PC: `bash tools/share_test.sh` (protocolo, cortes, pausas, cancelar) y `bash tools/share_e2e/test.sh` (el módulo entero dos veces, en dos redes; pide root). `Games.cpp` **no** se prueba en la PC.
- **Ronda 85 — envío directo y aviso de descargas: hecha** (Prisma HOME 1.3, build 137, compiló bien; la pidió directo el 2026-12-23, antes de probar la 1.2). **Sin probar en su consola.** El daemon no cambió.
  - **Envío directo** (donde contradiga a la 84, vale esto): en una, **Recibir**; en la otra, + › «Enviar a otra Switch», sin ventana y sin código. Las **dos** necesitan la 1.3 (`kVersion` 3).
    - El módulo corre siempre que Recibir esté encendido (antes, solo ya emparejada) y lo dice en su anuncio (`receiving.txt` → bit 2, más el nombre). Quien envía busca 2 s; con una va directo, con varias (hasta 3) pregunta (`choose` en el módulo, fase `choosing`, orden `to <id>`; `askWhichConsole` en el menú).
    - **Primera vez** (`Meet`, `meetJoin`/`meetHost` en `Link.cpp`): mismo intercambio de claves, sin código. La que recibe **siempre pregunta**, aunque esté «Aceptar automáticamente»; al aceptar quedan emparejadas (`pair.bin`, una sola: la última aceptada). Al rechazar no se guarda nada.
      Límite dicho al dueño: sin código, la primera vez no se comprueba quién es la otra. Emparejar con código sigue en Mi otra Switch.
    - «Los datos de guardado no se incluyen» ahora sale en la pregunta de la que recibe.
  - **Descarga completa** (`DownloadWatch` en `notice_logic.hpp`, `pollDownloads` en el `main.cpp` del overlay): lee el estado de los juegos (`nsGetApplicationView`, bit 5 = descargando), 16 por segundo y nunca con algo en pantalla. No usa el evento de `ns`: es el que espera el daemon.
    Encima de un juego avisa siempre que termine; en HOME solo si iba al 90 % o más (ahí se puede cancelar). **Por confirmar** en su consola: líneas `[notice] download` de `overlay.log`, y los ms de `[notice] downloads: … looked at`.
  - Pruebas en la PC: `tools/share_test.sh`, `tools/share_e2e/test.sh` (ahora tres consolas; necesita `iproute2`) y `tools/overlay_test` (`notice5`).
- **Ronda 86 — enviar, rediseño y arreglo: hecha** (Prisma HOME 1.4, build 138, compiló bien; la pidió directo el 2026-12-23 tras probar la 1.3). **Sin probar en su consola.** Las **dos** necesitan la 1.4 (`kVersion` 4). Donde contradiga a la 84 o la 85, vale esto.
  - **Lo que falló en la 1.3:** en la que envía salía «Error al iniciar. Reinicia la consola» = el módulo `0100000000001E01` no dio señales en 20 s. **Causa sin confirmar** (no hay registro de ese intento). El 2026-12-16 sí arrancó (`share/log.txt` viejo, `network rc=0x0`), con 3.5 MB; la 1.2 lo subió a 4.5 MB
    y `system free` es de 7–8 MB. Ahora usa 3 MB (`kHeapSize`, `sb_efficiency` 2).
    - **Si vuelve a fallar, sale un código:** `share/start_error.txt` = `launch` (no arrancó, con el resultado de `pm`), `network` (sin sockets) o `ended` (se cerró solo: buscar `atmosphere/crash_reports/*0100000000001e01*`). El daemon también lo anota en `[share]`.
  - **1.4 probada (2026-12-23):** el módulo ya arrancó, encontró la otra y empezó a enviar; a media copia salió «El envío se detuvo de forma inesperada». **Causa confirmada por el dueño (vio que el % seguía avanzando en las dos): falsa alarma del menú** (`readTransfer`): el módulo reemplaza `status.txt` (borrar y renombrar) y por un momento no existe.
    **1.4.1** (build 140, compiló bien; la 139 falló por `version.txt` vacío): solo cuenta como cerrado si falta 5 s seguidos. Además, un envío de más de 10 min hacía que el módulo saliera al terminar, sin decir cómo le fue (`command`, `lastAsked`). El registro anota el avance cada 30 s.
    **Falta que diga:** si el juego llegó completo y abre, y si con la 1.4.1 ya no sale el mensaje. Si sale con «Código: ended…», sí se cerró: pedir `crash_reports` y los dos `share/log.txt`.
  - **Copiar la SD de una consola a otra** duplicaba `id.bin` y las dos se ignoraban. Ahora `id2.bin` lleva una marca de la consola (SHA-256 de su número de serie); si no coincide, identidad nueva y se olvida la pareja. Al pasar a la 1.4 todas estrenan identidad: el primer envío pregunta otra vez.
  - **Ventana** (`CardsSendPanel.cpp`, `SendPanel`): lista en vivo (fase `choosing`, hasta 5), se elige con A o tocando, «Esperando respuesta», y se cierra sola al aceptar. Ya no se elige sola aunque haya una. B o HOME cancelan. Se quitó `askWhichConsole`.
  - **Tarjeta** (`drawTransferCard`): la que envía, con flecha, luz y %; la que recibe, oscura y llenándose desde abajo. En la que recibe el juego entra primero en Juegos al aceptar (`CardsCatalog::setIncoming`, `showIncomingCard`), con la imagen que viaja en la oferta (`Manifest::icon`, máx. 128 KB → `share/icon.jpg`).
    A avisa que todavía llega; + solo ofrece detener. ROMs y homebrew: solo la isla (en la que recibe).
  - **Isla** (`drawCopyRoute`): las consolas estaban a 8 px; ahora 156 de ancho entre consolas y 116 en lo demás, tres piezas con estela. Vale para todas las copias.
  - Pruebas en la PC: `bash tools/send_test/test.sh <carpeta>` (ventana, tarjetas e isla reales), `tools/share_test.sh`, `tools/share_e2e/test.sh`.
- **Ronda 87 — memoria de imágenes y reporte: hecha** (Prisma HOME 1.5, build 141, compiló bien; «avanza» el 2026-12-23). **Sin probar en su consola.** El daemon no cambió.
  1. **Textos e íconos que desaparecían al copiar.** Reproducido en la PC con el `Font.cpp` real (`bash tools/font_test/test.sh`): cada texto distinto es una imagen y `Font` guardaba 384 por fuente sin límite de memoria; el avance de una copia los llenaba.
     Ahora: 5 MB por fuente (`kMaxCacheBytes`, solo lo que ya no se ve), y si a **cualquier** imagen se le niega la memoria, todas las fuentes sueltan lo que no está en pantalla (`GpuDevice::notePressure` → `Font::relieve`).
     Íconos de juegos (`CardsCatalog`), íconos del menú (`CardsChrome::iconTexture`) y portadas (`CardsArt`): una negativa por memoria ya no cuenta como «dañada»; se reintenta. Antes quedaban vacíos hasta volver a abrir el menú.
     **Regla:** un texto con números que cambian (%, MB/s) se dibuja con `textWords`, no con `textMid`.
     **Por confirmar en su consola:** si vuelve a pasar, el reporte lo dice («La memoria de imágenes se llenó»; si dice «La gráfica dejó de responder», es otra causa).
  2. **Guardar reporte** (Ajustes › Sistema › Ayuda): `CardsReport.cpp` (pantalla) y `core/Report` (qué entra y qué está mal; `bash tools/report_test/test.sh`). ZIP en `Prisma HOME/Reportes` (quedan 5) con `RESUMEN.txt` arriba de todo; al terminar dice los problemas y ofrece enviarlo por LocalSend.
     **Al pedirle registros al dueño, pedirle solo el reporte.** Leer primero `RESUMEN.txt`. Señales conocidas en `kSigns`: **al agregar un aviso de error importante al log, agregarlo ahí.**
     Nunca entra `config.json`, `share/pair.bin`, `prod.keys`, PIN ni capturas; la clave de SteamGridDB se tapa en los registros. Los del menú y el daemon se sueltan con `rotateLogs`; el overlay copia el suyo al ver `report_ask.txt` (cada 2 s).
  3. **Probada por el dueño el 2026-12-23:** «todo lo que probé funciona de momento». No dijo cuáles puntos: preguntar solo si hace falta.
- **Ronda 88 — envío, isla y Joy-Con: hecha** (Prisma HOME 1.6, build 142, compiló bien; la pidió directo el 2026-12-23). **Sin probar en su consola.** El daemon no cambió. El protocolo tampoco (`kVersion` 4): una consola con la 1.6 y otra con la 1.4 o 1.5 se entienden.
  1. **Envío entre consolas, por la misma red Wi-Fi.** Prefirió no usar cables; la conexión directa entre consolas (`ldn`) se investigó y la dejó fuera: no empezarla salvo que la pida.
     - `CardThread` (`projects/share`): otro hilo lee por adelantado o escribe mientras se recibe, con 4 bloques de 256 KB. Los 3 extra salen del heap de 3 MB que ya tenía (el módulo no arrancó con más memoria); si no caben, funciona como antes.
       `Place` solo cuenta lo ya escrito: tras un corte se pide otra vez desde ahí.
     - Los búferes de red empiezan en 256 KB (antes 64 KB, y crecían hasta 256). Es la misma memoria.
     - **Medido en la PC con una red y una tarjeta simuladas: casi igual que antes (0 a 3 %).** Los búferes de red ya cubrían casi toda la espera; la explicación de «por turnos» que se le dio exageraba. La mejora real, si la hay, vendría de los búferes de red. No prometer velocidad.
     - **Para decidir qué sigue:** `share/log.txt` de las dos (entra en el reporte), línea `sent at … KB/s` / `received at … KB/s`: segundos con la tarjeta ocupada, esperando a la tarjeta y en la red. Si casi todo es red, el límite es el Wi-Fi y no hay más que ajustar en Prisma. Comparar con «Probar la velocidad».
  2. **Sin rebote en las islas de arriba** (regla del dueño: «no me gusta»): avisos, volumen, menú de apagado del overlay y las islas de la barra (`CardsChrome`). `outCubic` en lugar de `outBack`. Un aviso repetido ya no salta, solo dura más. **No usar rebote en islas nuevas.**
     Conservan su movimiento la barra de música de abajo, la biblioteca y los diálogos (no los mencionó).
  3. **Joy-Con puestos en la consola:** se dibujan a los lados de la consola (`drawOnConsole` en `CardsPads.cpp` y en `ui.cpp` del overlay; `pads/console.png`, de `make_pad_art.py`). Solo el lugar «En la consola» (`Handheld`); separados o unidos sin cable, igual que antes. Con uno solo puesto, sale solo ese.
- **1.6 probada (2026-12-23):** envió un juego de Switch y uno de arcade, y los dos llegaron. No comentó la isla, los Joy-Con ni la velocidad.
- **Ronda 89 — lo que salió de esa prueba: hecha** (Prisma HOME 1.7, build 143, compiló bien; la pidió directo el 2026-12-23). **Sin probar en su consola.** El daemon no cambió. Las **dos** consolas necesitan la 1.7 (`kVersion` 5).
  1. **El juego recibido se iba a la biblioteca:** la fila va por último uso y uno recién llegado no tenía. Ahora llegar cuenta como uso (`noteOpened`), igual que los del disco USB.
  2. **HOME va a la pestaña de lo recibido** (`pollArrival` en `CardsSendGame.cpp`): espera a que la consola o el escaneo lo liste y a que la fila esté a la vista (`rowInSight`); no cierra nada. Con la pestaña oculta, no cambia de pestaña.
     Los archivos se buscan por su ruta sin distinguir mayúsculas (`CardsCatalog::findFile`); si el número de la tarjeta sale distinto, sus imágenes se renombran (`movePictures`).
  3. **Arte** (`CardsArtSources::picturesOf` → líneas `art` de `job.txt` → `Manifest::pictures`, siempre al final de `streams`): portada, fondo, logo, ícono y `metadata.json`. También van la pestaña a la que se movió y el nombre puesto a mano.
     Lo que la otra consola ya tenga se queda. Una imagen que falla se omite, nunca detiene el envío. Solo se aceptan esas rutas y solo de esa tarjeta (`artPath`).
     Volver a enviar una ROM que ya está allá manda solo el arte que falte; con un juego de Switch dice que ya lo tiene. **No viajan** el encuadre hecho a mano ni la música.
  4. **Qué enviar** (juegos de Switch con actualización o DLC): fase `parts`, orden `parts <1 base + 2 actualización + 4 DLC>`, en la misma ventana, antes de elegir consola. Todo marcado al abrir. Los DLC van juntos, no uno por uno.
     Sin el juego base solo se acepta si la otra ya lo tiene (`nobase`). Lo comprado en la eShop sale apagado.
  - **Por confirmar en su consola:** una actualización o un DLC solos (`GameSink::record` conserva el registro que había), sobre todo si allá el juego está en cartucho. Si falla: el reporte de las dos.
  - Pruebas en la PC: `tools/share_test.sh`, `tools/share_e2e/test.sh` y `tools/send_test/test.sh`. `Games.cpp` y `pollArrival` solo se compilan ahí, no se ejecutan.
- **1.7 probada (2026-12-23):** un envío funcionó bien. No dijo si probó la actualización sola.
- **Ronda 90 — hecha** (Prisma HOME 1.8, build 144, compiló bien; pedida directo el 2026-12-23). **Sin probar en su consola.** El daemon sí cambió (petición 9).
  1. **Ventana de recibir** (`drawReceivePanel` en `CardsSendPanel.cpp`), hermana de la de enviar: arte, quién envía, dónde instalar con espacio libre. No responde los primeros 0.35 s, por si estaba presionando algo.
  2. **Regla nueva del dueño: sin efecto rebote en la app.** Quitado en las consolas de la isla, mini reproductor, biblioteca, ventana de cuentas y juegos del disco USB. **No volver a usar `outBack` ni resortes que se pasen.** Única excepción, pedida por él: el lazo.
  3. «Recibiendo de… / Enviando a…» bajo la tarjeta: se desliza si no cabe.
  4. **Ajustes › Sistema › Administrar almacenamiento** (`CardsStorage.cpp`): juegos y ROMs por tamaño, filtros con L/R, mover entre micro SD y memoria, borrar.
     Mover lo hace el daemon (`moveInside` en `cart_install.cpp`): copia, relee y compara, cambia el registro y solo entonces borra el original. **Es lo más delicado de la ronda y no se puede probar en la PC.** Si falla: `cart_install/log.txt` (va en el reporte).
     Los juegos del disco USB no salen ahí; las ROMs solo se borran.
  5. La foto de usuario ya no se puede tocar. Nombre, datos y botones de Inicio, abajo (`CardsLayout.hpp`, `kBtnTop`).
  6. **Sonidos propios** (`tools/make_transfer_sounds.py` → `romfs/sounds/prisma`, hechos por síntesis, se pueden publicar): solicitud, enviado, recibido y lazo. Un preset puede traer los suyos en `sfx/` con el mismo nombre.
  7. **Lazo de regalo** (`CardsGift.cpp`, `cards.gifts` en la configuración) en lo que llega con juego base, ROM o app: la primera A lo desata, la siguiente abre.
  8. **La tarjeta que se iba y volvía al terminar:** la consola lista el juego un momento antes de que acabe el envío y aún no contaba como usado, así que se iba a la biblioteca. Ahora cuenta desde que entra, y conserva su imagen (`refreshIcon` en vez de `dropIcon`, `CardsArt::forget` en vez de `invalidate`).
     Entrada propia al empezar: los vecinos abren espacio, crece y salen aros de luz.
  - Prueba en la PC: `tools/send_test/test.sh` (ventanas, lazo y almacenamiento, con imágenes).
- **1.8 probada (2026-12-23):** «me gustó mucho cómo quedó». Salió lo de la 1.9.
- **Ronda 91 — hecha** (Prisma HOME 1.9, build 146, compiló bien; la 145 falló; «sí, hazlo» el 2026-12-23). **Sin probar en su consola.** El daemon no cambió. Las **dos** consolas necesitan la 1.9 (`kVersion` 6).
  1. **Enviar varios** (+ › «Enviar varios»): la biblioteca de la pestaña en modo elegir (`m_pick`, `handlePick` en `CardsSendGame.cpp`): A marca, Y todos o ninguno, + envía, B sale. Máximo 100, de una sola pestaña. De cada juego de Switch va todo lo que se pueda (no pregunta partes).
     - **Módulo:** cada uno es un envío completo y aparte, en su propia conexión (`sendAll` → `sendOne`; `receiveRest` en la que recibe). `Manifest::batch` dice cuál es, cuántos y los bytes. Se acepta una vez (`g_taken`). Uno que falla o que ya estaba no detiene a los demás; cancelar conserva los que ya llegaron enteros.
     - `job.txt`: cada uno empieza con la línea `item`. `status.txt`: `batch=<cuál> <cuántos> <tipo> <enviados> <ya estaban> <fallaron>` y `miss=<motivo> <nombre>`. Lo recibido queda en `arrived.txt`.
     - **Al terminar caen juntos con la animación del disco USB** (`pollArrivals` → `m_usbWaiting`, `m_dropPage`, `m_dropHeld`): una sola animación para los dos. Caen hasta 8; el resto queda en la biblioteca.
  2. **Textos:** «Sala te envía un juego / 5 ROMs», «Enviar <nombre>», «Enviar a otra consola».
  3. **Isla de música:** no se muestra en pausa (`CardsChrome::drawIslands`). Se reanuda desde el mini reproductor (L+R) o Música.
  4. **Ajustes:** el espacio de la SD y el Wi-Fi se leen en segundo plano. **Causa probable, sin medir en su consola.** Log del menú: `[settings] ready in N ms`. Si todavía se corta, pedir el reporte y ver ese número.
  5. **ROM que no se envía «(read)»: causa sin encontrar.** En la PC no falla. Ahora reintenta la lectura 4 veces y el error dice el archivo y el código (`Fault` en `Files.hpp`, línea `file '…'` de `share/log.txt`). Se le pidió el reporte y de qué consola era la ROM.
  - Pruebas en la PC: `tools/share_e2e/test.sh` («several at once»: uno repetido, uno que no existe, corte, cancelar, juego y ROM) y `tools/send_test/test.sh` (`several1`, `several2`). Elegir en la biblioteca y la caída solo se compilan, no se ejecutan.
- **1.9 probada (2026-12-23):** el envío de unas 10 ROMs se quedó en 2 %; la que envía marcó error y la otra siguió «recibiendo». De ahí salió la 2.0.
- **Ronda 92 — hecha** (Prisma HOME 2.0, build 147, compiló bien; pedida directo el 2026-12-23). **Sin probar en su consola.** Las **dos** consolas necesitan la 2.0 (el protocolo sigue en `kVersion` 6: con una en 1.9 vuelve a pasar lo mismo).
  1. **Envío de varios.** Causa, reproducida en la PC con el mismo síntoma: la red de la consola solo guarda memoria para una conexión más la de escucha, y la que recibe no cerraba la del primer juego antes de esperar el segundo. `tools/share_e2e/limit.cpp` pone ese límite en la PC (`TCP_MOST=2`): **toda prueba del envío debe pasar con él.**
     - `offered` cierra la conexión antes de `receiveRest`; búfer chico en el sentido que solo lleva mensajes cortos (`kSmallBuffer`).
     - `offerNext`: entre uno y otro reintenta 3 min y pregunta (`Resume`) antes de volver a ofrecer. Recuerda la dirección (`g_toIp`) aunque se pierdan los anuncios.
     - Nadie espera a quien ya se rindió: la que envía avisa (`sendNoMore`) y su anuncio dice si está ocupada (bit 4, `Lost::gaveUp`, 6 s). Entre dos juegos se espera 2 min como máximo; si vuelve después, el «sí» sigue valiendo.
     - `beat=` en `status.txt` cambia cada 5 s. Si se detiene (30 s tras cancelar, 120 s normal, 240 s en «finishing»), el menú lo da por terminado y pide al daemon cerrarlo (`share/kill`, `transferStuck`).
  2. **Avisos:** salen del borde, a la altura de los botones (y = 608, aproximada; **por confirmar** con su consola): a la derecha, junto a HOME, con el contorno al brillo de la luz (`homeled::Controller::level` lee el mismo patrón); las capturas, a la izquierda y sin contorno (overlay).
     En la pantalla de música salen a la derecha de la canción, sobre la ola.
  3. **Mandos** desde su ficha (Sistema o menú lateral): ventana propia sobre HOME (`openPads`, hoja de una sola sección con `panel`: `CardsSheet::window`). También sigue como sección de Ajustes.
  4. **Homebrew** usa el fondo predeterminado de HOME; se quitó el claro con cintas de la 77.
  5. **Sonido al iniciar, uno por pestaña:** `Prisma HOME/Sonidos/Inicio/<pestaña>.wav|ogg|mp3` (nombres en `LEEME.txt`, que Prisma crea ahí; tabla `kTabNames`). El arte se queda hasta que termina, 10 s como máximo; A o B lo salta. No suena al reanudar.
     Los sonidos los pone el dueño: **nunca en el repositorio** (regla 1).
  - Pruebas en la PC: `share_e2e`, `overlay_test`, `pads_test`, `settings_test`. El aviso del HOME, el sonido y `transferStuck` solo se compilan ahí.
- **2.0 probada en parte (2026-12-23):** pidió los avisos más arriba, con brillo azul y salida fluida, y mandó las imágenes. No dijo si probó el envío de varios.
- **Ronda 93 — hecha** (Prisma HOME 2.1, build 148, compiló bien; pedida directo el 2026-12-23). **Sin probar en su consola.** Menú y overlay; el daemon y el envío no cambiaron.
  1. **Avisos = una gota pegada al borde** (`projects/common/include/switchu/notice_blob.hpp`, la misma forma para los dos; el menú la dibuja con triángulos en `CardsNoticeBlob.cpp` y `Renderer::drawMesh`, el overlay por píxel en `Canvas::field`).
     **Regla del dueño: nunca se separa del borde** (no como la isla dinámica); sale y regresa como un fluido, primero redonda, del tamaño del botón HOME. Las pruebas lo revisan (`solid_test`, `overlay_test`).
     Contorno azul (`lightTint`) al ritmo de la luz: `homeled::level` en el menú; en los juegos la luz del botón no se enciende, solo el dibujo sigue el mismo ritmo. La captura sale por la izquierda, sin luz.
  2. (Quitado en la 2.2.1: ya es fija.) **Ajustes › Notificaciones › Posición de los avisos** (`SubScreenKind::NoticePlace`): altura y tamaño a mano, con los dos avisos saliendo; `cards.noticeHeight` y `cards.noticeSize` (0 = lo de fábrica). El overlay los lee de `config.json` antes de cada aviso.
     De fábrica: altura 562 (medida en la foto de la consola que mandó) o 540 en OLED (calculada), tamaño 60.
  3. **Dibujos con sus imágenes** (`tools/make_owner_art.py`; los originales no están en el repositorio): Joy-Con en dos capas con su color real, consola normal u OLED (`CardsChrome::consoleModel() == 6`: pantalla más grande), micro SD, USB y memoria de la consola.
     «Buscar mandos» muestra sus siete: Joy-Con, soporte, PS4 y Xbox (dos colores cada uno) y el Pro. **El Mando Pro sigue siendo el dibujo propio:** no mandó imagen. PS5 tampoco.
     Verlos ahí no hace que se conecten: los de PS4 y Xbox necesitan MissionControl (en pausa, Ronda 68).
  4. **En 3D** (`CardsSolid.cpp`, rebanadas con `drawQuad3D`): el cartucho gira al abrir «Instalar cartucho» y flota sobre la tarjeta cuando está fuera; la caja del juego en el menú + se inclina con el stick derecho.
  - Pruebas en la PC: `tools/solid_test` (nueva), `overlay_test`, `screens_test` (paso 19), `pads_test`, `send_test`. El 3D dentro de sus pantallas solo se compila; se ve en `solid_test`.
- **Ronda 94 — hecha** (Prisma HOME 2.2, build 149, compiló bien; pedida directo el 2026-12-24, «aplica lo que creas mejor»). **Sin probar en su consola.** Solo el menú; daemon, overlay y envío no cambiaron.
  1. **Regreso del juego** (`CardsHomeFrames.cpp`): `settleReturnView` deja el HOME como será al volver (juego primero y elegido, biblioteca cerrada) cuando el arte ya tapa la pantalla (55 %; 82 % con el otro estilo).
     La imagen de regreso se toma **al final** (`Renderer::keepFrame`, antes de dibujar el arte encima), no al empezar. El fondo sigue desde donde quedó (`driftTime`, guardado en `LeaveFrameCache` v2) y la imagen espera a los íconos (`rowReady`, 2.2 s como máximo).
     **Por confirmar en su consola:** que no se vea ningún salto. Si lo hay, mirar primero esos tres puntos.
  2. **Nombre y botones** otra vez arriba, como antes de la 1.8 (`CardsLayout.hpp`).
  3. **Menú +** (`CardsCardMenuView.cpp`; qué lleva, en `CardsHomeCardMenu.cpp`): pestañas Acciones, Organizar, Imágenes e Información. Ya no hay «Más opciones» ni mantener +. **Una opción nueva: ponerle su grupo**, no agregar otro nivel. Portada plana, sin 3D (la caja se borró de `CardsSolid`).
  4. **Ajustes** (`CardsSheet`, `kLayout` en `CardsSettings.cpp`): al abrir, categorías (`settingsPlaces`); dentro, las secciones de esa categoría a la izquierda. Fondo sólido; mientras cubre, el HOME no se dibuja (`covers`). La explicación sale solo en la fila elegida. Ya no se reordenan secciones.
     **Al agregar una fila: ponerla en `kLayout`** (sigue igual).
  5. **Botones de los mandos** (`CardsRemap.cpp`, `core/PadRemap`): Ajustes › Mandos › Botones. Guarda en la consola, por mando, y aplica en todos los juegos. Desde el firmware 18 los comandos están en `hid:dbg` 601–616 (switchbrew); antes, en `hid:sys`.
     Los 40 bytes de cada botón no están documentados: **no se inventan**, se copian los de fábrica de otro botón del mismo mando; si lo leído no cuadra, no escribe nada y ofrece la pantalla de Nintendo. Relee lo escrito y, sin confirmar en 15 s, regresa.
     **Lo menos seguro de la ronda: por confirmar.** Si sale la pantalla de Nintendo, buscar `[remap]` en el registro.
  6. **Mandos:** Xbox, PS4 y Joy-Con con el estilo del Pro (`tools/make_pad_art.py`), uno de cada uno. Las imágenes que él mandó de mandos ya no se usan.
  7. **Galería** (`CardsViewer.cpp`, nuevo): foto o video a pantalla completa, sin nombre ni datos; crece desde su miniatura y vuelve a ella; sigue al dedo de una a otra. Botones con toque, con Y, o con A en una foto; se van a los 3 s. Zoom con el stick derecho y mover con el izquierdo.
     La miniatura de un video es la del Álbum de la consola (`capsaLoadAlbumFileThumbnail`); los videos recibidos no tienen.
  8. **Portadas de música** (`SongLibrary`): se guardan ya reducidas en `config/OmniLaunch/cache/covers` (una por imagen distinta) y las etiquetas en `cache/songs.txt`. Una canción se abre solo la primera vez o si cambia su archivo. **La primera entrada con canciones nuevas sigue tardando.** Borrar `cache` solo hace que se lean otra vez.
  9. **Lazo** (`CardsGift.cpp`): listón de tela con luz, se desata y suelta confeti. **Enviar varios:** pila junta que pasa de un juego a otro con su nombre.
  - Pruebas en la PC: `menu_test`, `remap_test` y `viewer_test` (nuevas); `settings_test`, `send_test` y `music_test` (ampliadas); las demás siguen bien.
- **2.2 probada en parte (2026-12-24):** cambiar botones funciona (ZR hizo +), pero al volver decía que se cambian en los ajustes de la consola. Mandó altura 543 y tamaño 88. No está conforme con Ajustes ni con el menú +.
- **Ronda 95 — hecha** (Prisma HOME 2.2.1, build 150, compiló bien; pedida directo el 2026-12-24). Menú y overlay; el daemon y el envío no cambiaron.
  1. **Avisos:** `kHeight` 543 y `kSize` 88 en `notice_blob.hpp`, iguales en todas las consolas. Se borraron la pantalla de ajuste, su fila y `cards.noticeHeight` / `noticeSize`.
  2. **Botones** (`core/PadRemap`): **la causa exacta no se vio en su consola** (falta su registro, líneas `[remap]`). El código quitaba el cambio un instante en cada visita para leer lo de fábrica; si esa lectura no salía limpia, no dejaba seguir.
     Ahora lo de fábrica se guarda la primera vez (`config/OmniLaunch/buttons_<firmware>_<tipo>.bin`), las lecturas esperan hasta 0.2 s, y si aun así no se puede, sale «Restablecer» (`Session::restore`) antes que la pantalla de la consola.
     **Por confirmar:** su mando quedó cambiado con la 2.2, así que la primera vez puede pedirle «Restablecer».
  - Pruebas en la PC: `remap_test` (con una consola que tarda, que no contesta y que deja el cambio apagado).
- **Ronda 96 — hecha** (Prisma HOME 2.3, build 151, compiló bien; «sí todo» el 2026-12-24 a los bocetos de la propuesta de ChatGPT). **Sin probar en su consola.** Solo el menú, solo aspecto y orden: ninguna opción se quitó ni cambió lo que hace.
  - **Código:** `CardsPalette.hpp` (colores de las dos pantallas); `CardsSheet` (`renderSide`, `renderPage`, `showPlace`, `jumpGroup`; la lista se mueve en px con `m_scrollY`); `settingsSections` junta las páginas de `kLayout` en una sección por categoría, con títulos. **Al agregar una fila: ponerla en `kLayout`** (sigue igual).
    `CardsCardMenuView.cpp`: medidas arriba del archivo, `layoutCardOptions` acomoda y `CardOptionItem::about` es la línea bajo el nombre.
  - La foto del usuario quedó junto al título de Ajustes; el nombre de la consola ya no sale ahí.
  - Pruebas en la PC: `settings_test` y `menu_test` (ampliadas), con imágenes.
  - **Colores:** fondo `#0B1220`, panel `#111D30`, filas `#172438`, texto `#F3F6FC` / `#9AABC4`. La selección usa el color de resalte del dueño (con azul: `#244B85` y borde `#3985FF`).
  - **Ajustes:** sin pantalla de cuadros. Panel de 290 con las 10 categorías siempre a la vista (x 24, filas de 58); a la derecha (x 338, ancho 906) una sola lista por categoría, con sus páginas de hoy como títulos de grupo (`Row::header`) en tarjetas de filas de 60; explicación fija abajo (y 650).
    L/R categoría, ZL/ZR salta de apartado, B a las categorías y luego sale. Mandos, Botones y Actualizaciones conservan su diseño propio; Mandos | Botones con un selector arriba.
  - **Menú +:** ventana de 1040 x 600; panel izquierdo de 300 con portada, nombre, tiempo y tipo o estado; pestañas con raya abajo; botón principal grande (76), lo demás en filas de 58 o de dos en dos, borrar abajo y separado; Información en bloques. Las condiciones de cada ficha no se tocan.
  - **Corregido de la propuesta:** 1080p ya usa el mismo lienzo de 1280 x 720 (sin segunda distribución); las medidas del menú + no sumaban (260 + 740 + 24 no cabe en 1040); filas de 60 y no de 68–76 para que quepan 7 u 8; sin descripción en las categorías.
- **2.3 probada (2026-12-24):** «todo funcionó». Pidió seguir con el juego en línea.
- **Ronda 97 — hecha** (Prisma HOME 2.4, build 152, compiló bien; pedida directo el 2026-12-24). **Sin probar en su consola.** Menú y cargador (`projects/loader`); daemon y overlay no cambiaron.
  - **Qué es:** menú + de una ROM › «Jugar en línea»: crear sala o unirse a una de ese mismo juego. Usa el juego en línea de RetroArch: su lista pública (`http://lobby.libretro.com/list`) y su relevo de Nueva York (`nyc`), sin abrir puertos.
  - **Código:** `core/OnlineRooms` (lista, qué emulador puede, ajustes y opciones; sin libnx) y `CardsOnlinePlay.cpp` (pantalla). La lista se revisa sola cada 8 s con la hoja abierta. `launchRom(card, &start)` escribe los ajustes en
    `retroarch_resume.cfg` y las opciones en `retroarch_online.txt`, que el cargador lee una vez y borra.
  - **Solo emuladores con estados exactos** (`kCores`, «deterministic» en libretro-core-info): FBNeo, Snes9x, PCSX-ReARMed, Genesis Plus GX y PicoDrive. Con los demás (N64, PSP, DS, MAME 2003) las dos consolas se separan: no sale la opción. GBA tampoco: sería una sola pantalla para dos.
  - **RetroArch 1.17 o más nuevo en las dos** (`--mitm-session` no existe antes); `coreIsNew` lo busca dentro del `.nro` y lo dice.
  - **Partidas:** en línea no se guarda ni carga el estado automático. El invitado juega con la partida del que creó la sala; la suya no se toca (`--sram-mode noload-nosave`). Nada se queda en los ajustes de RetroArch (`config_save_on_exit`).
  - **El código lo pide RetroArch**, no Prisma: en RetroArch no hay forma de darlo desde fuera al unirse. **Por confirmar** que su teclado salga en la Switch; si no, crear la sala con «Pedir un código» apagado.
  - **La sala es pública:** la lista muestra el nombre del usuario y, según RetroArch, la IP de quien la crea. Dicho al dueño.
  - `core_info_savestate_bypass`: sin los `.info` de los núcleos, RetroArch niega el juego en línea (visto en la prueba).
  - **Si falla:** el reporte; en el log del menú `[online]`, en `loader.log` la línea `argv=` y en `retroarch/retroarch.log` las líneas `[Netplay]`.
  - Prueba en la PC: `bash tools/online_test/test.sh <carpeta> real`: dos RetroArch 1.18 reales se encuentran por una lista y un relevo simulados (y con `CODE=4821`, sin el código no entra). `settings_test` dibuja la hoja.
- **2.4 probada en parte (2026-12-24): se cerraba al iniciar** (Snow Bros. en FBNeo y Mario All-Stars en Snes9x). **Causa encontrada en su reporte; es de RetroArch, no de Prisma:** su RetroArch es el estable 1.22.2 (19 nov 2025), compilado con una libnx anterior a la 4.10.
  Desde el firmware 21 (y Atmosphère 1.10) el kernel escribe en el espacio donde esa libnx guardaba los datos de cada hilo (TLS desde 0x108; ahora 0x180). Al terminar un hilo de red, `threadExit` llama al destructor con basura en `x0` (`x1` = el destructor, `x2` = máscara de casilleros). Los 18 `crash_reports` son iguales, desde el 17 de diciembre: también le cerraba juegos sin jugar en línea.
  - **Arreglo: RetroArch nightly reciente, con sus núcleos** (issues 18500 y 20282 de libretro/RetroArch; no hay estable nuevo). La lista real de salas sí responde (20 a 22 salas).
  - **2.4.1:** `coreIsNew` busca la marca `LNY2` (la misma que mira hbmenu) y avisa en lugar de dejar que se cierre. **Falta:** que instale el nightly y pruebe crear y unirse. El issue 17837 (cierre al unirse desde Switch en la 1.20) no tiene respuesta: vigilarlo.
- **2.4.2 (2026-12-25), por el reporte de la OTRA consola** (firmware 23.6.0, Atmosphère 1.12.3, RetroArch nightly del 4 dic): al unirse a una sala de Snow Bros. se cerraba. **No llegó a abrir RetroArch:** se cayó hbloader dentro del juego prestado `01000F600B01E000` (7 de 8 veces, en medio segundo).
  Su pila mide ahí 32 KB (`Stack Region`) y `hbl+0x538` baja 147 KB; en `0100000000010000` mide 1 MB y abre bien, pero ese juego no siempre se puede usar (`skipped`). **No se sabe por qué** recibe 32 KB: nuestro `main.npdm` pide 1 MB.
  - **Arreglo (daemon):** si el homebrew termina y `hbl_next.txt` sigue ahí (el cargador lo borra al empezar), nunca abrió: se repite solo en otro juego (hasta 3 más) y se recuerda en `hbl_hosts.txt` (`good` / `bad`; los malos quedan al final). `homebrew_hosts.hpp`, prueba en `tools/hosts_test`.
  - **Sin probar en consola.** En el log del daemon: `never reached the loader`. Si todos los juegos fallan, el problema es otro: mirar la pila en los `crash_reports`.
  - Todavía **sin confirmar** que unirse funcione: no se llegó a intentar. La sala sí salió en la lista de esa consola.
- **Ronda 98 — hecha** (Prisma HOME 2.5; «aplica todo esto» el 2026-12-25). **Sin probar en su consola.** Menú y overlay; daemon y cargador no cambiaron.
  1. **ROMs con ñ o acentos** (`core/FileNames.hpp`, `scanDir`): la consola las lista con `_` (`Espa_ol.sfc`) y con ese nombre no las encuentra. Se prueba cada letra posible hasta que el archivo exista; la tarjeta conserva su id de antes (`g_listed`), con su portada y su lugar.
     **Sin confirmar** que la consola abra el nombre con ñ: en el log, `[roms] listed as '…': found with its real name` o `its real name was not found`. Si no, al jugar o enviar sale un aviso que pide cambiarle el nombre (`sayBadName`).
  2. **Fecha mal** (`clockWrong`, `CardsSystemUpdate.cpp`): si es anterior a la compilación, un aviso por arranque, con «Corregir por internet» (hora automática y `NtpClient`). Con la fecha atrasada fallan los certificados.
  3. **Sala en este Wi-Fi:** misma hoja («Jugar con amigos»). RetroArch contesta en la red a quien pregunta (`RANQ` al puerto UDP 55435, respuesta de 688 bytes, `parseNearby`), solo si la sala no usa relevo. Sin internet, sin lista pública y sin código. Hasta 4 personas (tope de RetroArch); con más de 2, depende del juego y su núcleo.
  4. **Amigos** (`core/Friends`, `CardsFriends.cpp`; Ajustes › Internet › Amigos, y en la hoja): sin servidor. Cada quien tiene un código de 8 (`K7Q2-M8XD`); los primeros 4 van tras el nombre en la sala (`Martín #K7Q2`) y del código completo sale el número que pide la sala, siempre el mismo (se puede cambiar el código).
     Con HOME a la vista se revisa cada minuto. Un amigo con sala: ventana con **Unirse** si el juego está aquí; si no, solo el aviso. Una vez por sala (`friend_rooms.txt`). Nada con «No molestar».
     - **No se ve** lo que juega un amigo sin sala (necesita servidor propio), ni sale el aviso encima de un juego (red en el overlay: medir memoria antes).
     - Preguntó si dejar todo siempre abierto: se decidió **elegir la sala antes de jugar** (siempre abierto pide red, agrega retraso, publica la IP y quita el guardado automático).
  5. **Capturas al instante** (overlay): cada captura cambia la foto en el mismo aviso, sin esperar; `ShotWatch` junta el mensaje de la consola con su foto (antes ignoraba las de menos de 2.5 s). Va antes que otros avisos.
  - Pruebas en la PC: `online_test` (también `near`: dos RetroArch reales en la misma red, uno encontrado y unido; si la dirección de la PC no es privada, `ADDRESS=` una que sí), `overlay_test` (`capture_again*`), `settings_test`.
- **2.5 probada en parte (2026-12-25):** crear sala y unirse en línea a Snow Bros. **funciona** (y abrir en la otra consola, 2.4.2). El personaje del otro da saltitos (relevo en Nueva York): pulirlo en una ronda aparte de juego en línea.
- **Lista del dueño del 2026-12-25 (noche), repartida en tres versiones. Va antes que lo demás.** No quiso respaldo de partidas ni buscador.
  - **2.6, lo que vio mal: hecha (Ronda 99). Sin probar en su consola.** Menú y overlay (hay que reiniciar **dos** veces o esperar a que el overlay nuevo se copie: ver Ronda 81); daemon sin cambios.
    1. **Regresar un paso siempre:** `CardsSheet::goInside` (una sección `inside` se abre en el lugar de otra y B vuelve a ella), `sheetBackTo` (hojas que abren otra), y las filas de Ajustes ya no cierran la hoja para preguntar algo. Quitado `m_direct`: B desde una página va a la lista de categorías y de ahí a HOME. El menú + no regresaba porque la hoja seguía «abierta» mientras se cerraba.
    2. **Nada de HOME detrás de Ajustes:** `m_onGround` (la hoja abierta desde Ajustes conserva su fondo), ventanas y diálogos sólidos (`drawGlassCard`, `OverlayDialog::setSolid`).
    3. **Tirón al entrar en Ajustes (visto en su reporte: 300 ms + 150 ms):** los 599 husos horarios ocupaban el reloj de la consola mientras Ajustes preguntaba la suya; ahora con pausas. Y el primer dibujo se reparte en varios cuadros (`CardsChrome::setNewPerFrame`).
    4. **Panel de HOME:** fichas arriba, volumen y brillo abajo, sin los Joy-Con acoplados, ayudas fijas (Boost lleva una X en su ficha). Quitado el menú del stick izquierdo (`QuickSettingsOverlay` ya no se usa en Cards).
    5. **Cartucho:** sin 3D (tampoco en Instalar; `CardsSolid` quedó sin uso). El ícono baja a su lugar, hace clic y sube al sacarlo (`cardFlight`, `kCartFall`).
    6. **Mandos:** «Asignar botones», sin pestañas; «Jugador 1» en lugar de J1; el aviso lleva el dibujo del mando y su batería.
    7. **Menú +:** dos columnas; portada en todas las pestañas con su forma real. **Íconos** que llenan su cuadro (`fillTile` quita bordes transparentes).
    8. Pestañas siempre en el primer juego; batería de la pantalla bloqueada en el lugar de HOME; texto de la canción con su propio reloj; almacenamiento en tres tarjetas; luz de HOME que parpadea con un aviso sin ver (hasta tocar un botón, solo con HOME a la vista).
    9. **Textos:** unas 300 frases de `es-ES` reescritas. Tono: infinitivos y sustantivos cortos, «Eliminar», «Seleccionar», sin preguntas coloquiales. Seguir así.
  - **2.7: hecha (Ronda 100). Sin probar en su consola.** Solo menú; overlay y daemon sin cambios.
    1. **Biblioteca** (`CardsLibrary.cpp`): tres filas que siguen a la derecha, por columnas; se arrastra con el dedo; número de juegos bajo el título; B la saca con su entrada al revés (`leaveLibrary`, 0.40 s) y luego entra la fila.
    2. **Vista de los juegos** (`layout::View`, `cards.rowView`; Ajustes › Inicio › Juegos): íconos, portadas, lista vertical a la derecha. En la lista arriba/abajo mueve, izquierda va a los botones. Todo lo que coloca tarjetas pasa por `layout::cardRect`, `pitch()` y `extra()`: no usar `kCardPitch` directo.
    3. **Actividad** (`CardsActivity.cpp`, ficha en la pestaña del sistema): tiempo total, juegos jugados, últimos 7 días y más jugados; A lleva al juego. Los días salen del registro de la consola (`playtime::recentDays`, 14 días, partidos a medianoche), del perfil elegido. ROMs y homebrew no tienen horas: la consola no las lleva.
       Prueba en la PC: `bash tools/activity_test/test.sh <carpeta>`.
  - **2.8: hecha (Ronda 101). Sin probar en su consola.** Menú y daemon (hay que reiniciar); overlay sin cambios.
    1. **Batería** (Ajustes › Sistema, `CardsBattery.cpp`): nivel, estado (`psmGetBatteryAgePercentage`) y límite 80/85/90/95 %, apagado de fábrica. El menú escribe `config/OmniLaunch/battery_limit.txt`; el daemon (`battery_care.cpp`, hilo de eventos, cada 15 s) detiene la carga al llegar y la reanuda 5 puntos abajo.
       Reglas puras en `switchu/battery_limit.hpp`, prueba `bash tools/battery_test/test.sh`. Solo usa los comandos 2, 3 y 4 de `psm`. Se devuelve la carga antes de suspender, apagar o reiniciar, al desconectar el cargador y al quitar el límite. No se usa `IsEnoughPowerSupplied`: con la carga detenida podría dar falso y encender y apagar sin parar. Log del daemon: `[charge] …`.
       Falta confirmar en su consola: que 2 y 3 funcionen en firmware 22.5.0, y que `GetBatteryAgePercentage` dé algo creíble. Quedan sin hacer: carga suave, temperatura, historial.
    2. **Wi-Fi:** X en una red guardada (o A en la conectada) abre Conectar / Eliminar red / Cancelar (`Control::remove`).
    3. **Mandos:** los botones que no aplican se ven apagados. **PIN:** dice «PIN incorrecto» y cuántos intentos quedan; textos nuevos.
- **2.8 probada en parte (2026-12-26).** Le gustó la animación al insertar el cartucho. No dijo nada de la batería, de eliminar redes ni del PIN: preguntarle.
- **Ronda 102 — hecha** (Prisma HOME 2.9, build 159, compiló bien; lista directa del dueño, 2026-12-26). **Sin probar en su consola.** Menú y overlay (dos reinicios, o esperar a que el overlay nuevo se copie); daemon sin cambios.
  - **Dos piezas nuevas para animar:** `Renderer::setOpacity` (todo lo que se dibuja después se ve así de tenue; vuelve a 1 en cada cuadro) y `m_calm` (como `m_time`, pero un cuadro lento cuenta como uno corto: la animación nunca se salta un pedazo). **Usar `m_calm` en lo que se mueve.** `motion::jelly` es el efecto gelatina.
  1. **Cartucho al sacarlo** (`cardFlight`, `CardSeat::outAt`): se hunde, salta hacia arriba, espera y se va (0.98 s), junto con el sonido. No se vio en su consola por qué la de la 2.6 no se notaba: empezaba muy lento, se desvanecía a la vez y el aviso de «sin cartucho» puede llegar antes que el de «no se puede abrir». Ahora empieza en `trackGameCards`.
  2. **Biblioteca** (`CardsLibrary.cpp`): entra por columnas con gelatina, sale en 0.30 s, y el HOME entra entero con opacidad (`homeShown`, `libraryReturnRect`). Al ordenar, cada juego se desliza de donde se ve a su lugar (`m_libShown`, `m_sortFrom`, `m_sortLeaving`). El nombre del orden tiene el ancho del más largo y se funde.
     Cuenta: «juegos»; «apps homebrew» en Homebrew; «apps» en Sistema y Multimedia (`countText`).
  3. **Cerrar** (`drawPanel`, `m_closeK`, índice 4 de la fila): botón rojo con X, también con el dedo y con la cruceta; aparece y se va suave. «Open now…» era un texto sin traducir (`cards.open_now_desc`): «En pausa».
  4. **Nombre, tiempo y botones** 48 px más abajo (`CardsLayout.hpp`).
  5. **Pestañas:** la fila que se va sale por el otro lado (`leaveRow`, `drawRowGhosts`), la nueva entra con opacidad en 0.50 s, y la raya se desliza de una pestaña a otra.
  6. **Ajustes:** con el HOME quieto se prepara antes (`warmSettings`); al abrir espera hasta 0.20 s a que sus textos estén listos, y mientras se mueve no se cargan imágenes. Si sigue a tirones: en el registro, `[settings] ready in … ms`.
  7. **Panel de HOME** (overlay): volumen y brillo debajo de las fichas, mandos hasta abajo, tarjetas de un solo tamaño desde la izquierda, más espacio antes del número.
  8. **Luz al recibir** (`homeled::Mode::Breathing`): ahora es el patrón de ejemplo de libnx (sube 1.5 s, baja 1.5 s), repetido cada 10 respiraciones. **La causa de que no prendiera no se confirmó.** Si sigue apagada: ver que esté activada la opción «Luz del botón HOME» y buscar `[homeled] breathing: X of Y controllers took it` en el reporte.
     El ícono de arriba tiene el color de resalte, respira con la luz y suelta un anillo.
  - Prueba nueva en la PC: `bash tools/home_test/test.sh <carpeta>` (biblioteca, pestañas, cartucho y botones, con tiras de imágenes). `overlay_test` dibuja también un solo mando con las barras llenas (`one0`, `one1`).
- **Juegos de Switch en línea (2026-12-25): dejado para después; él lo quiere.** El modo local cercano ya funciona solo: no tocarlo.
  Pretendo dijo que no hará Switch. **Nextendo** (Mario Kart 8, Splatoon 2, Smash) cerró sus servidores el 2026-12-10 y no publicó los de juego. Queda llevar el modo local por internet:
  `ryu_ldn_nx` (sin PC, servidor de otra persona, sin cifrar, contraseña en su `config.ini`; último cambio visto 2026-06) o `ldn_mitm` (necesita lan-play en una PC por casa).
  Ninguno confirmado con Atmosphère 1.12.2 y firmware 22.5.0; cada uno aparta más de 1 MB del grupo `system` (quedan 7–8). Instalar solo con respaldo completo y como prueba aparte.
- **Pedido el 2026-12-23, falta su respuesta o sus imágenes:**
  - Imagen del **Mando Pro** y de los de **PS5** (PNG transparente, 512 px o más): **los deja para cuando pula la app** (2026-12-25). No insistir.
  - **Usar los dibujos de mandos de la consola** en lugar de los propios: leerlos de su consola al arrancar, nunca en el repositorio (regla 3). Falta ver `config/OmniLaunch/pads_images.txt` (Ronda 68, punto 5).
- **Siguiente, sin aprobar todavía: por internet** (alguien en otra casa; él dice «amigos», no «hermano»). Pidió dos cosas; se le propuso empezar por la primera:
  1. **Jugar en línea sin Nintendo:** el de RetroArch, hecho en la 2.4; faltan los juegos de Switch (ver «Juegos de Switch en línea», arriba).
  2. **Enviar a otra casa:** necesita un servidor pequeño que presente a las dos consolas y pase los datos si el router no deja la conexión directa. Dijo que solo enviará **juegos hechos por la comunidad** (NSP con sus DLC y actualizaciones), nada comercial: hacerlo solo para eso, revisando la firma del contenido (lo comercial va firmado por Nintendo).
- Después, lo que ya estaba: Bluetooth de audio se junta con la 76; pulir Wi-Fi, Mandos y PIN.

**Lista del dueño del 2026-12-16 (noche). Va antes que lo demás. La 70 y la 71 quedaron completas; la Ronda H también. Falta que pruebe la build 113.**
- **Ronda 71 — hecha** (build 113; «sí» el 2026-12-17). **Nada de esto está probado en su consola.**
  - **Wi-Fi de la build 112, probado por el dueño el 2026-12-17: buscar, contraseña y conectar funcionan.** Solo falló que al salir regresaba al menú y no a Ajustes.
  1. **Wi-Fi y Mandos encima de Ajustes:** desde Ajustes ya no se cierra la hoja (`CardsSettingsSystem.cpp`); se dibujan después de `m_sheet.render` (`CardsHomeDraw.cpp`) y su entrada va antes que la de la hoja.
     B o tocar fuera regresa a Ajustes en la misma fila (`reopenSettings` refresca la hoja abierta: el nombre de la red se actualiza). HOME cierra los dos (`CardsHomeSystem.cpp`). La causa exacta de que antes no volviera no se encontró: con esto ya no se cierra.
  2. **Ronda H 2, LocalSend al enviar** (`LocalSendSender.cpp`, `peerAllowed`): `CURLOPT_CERTINFO` y, en el primer `read` de cada petición (también `prepare-upload`, que ahora usa `readBody`), el SHA-256 del certificado (DER, del PEM de «Cert:») contra la huella anunciada, sin importar mayúsculas.
     LocalSend la calcula así (`fingerprint_from_cert_der`, hex en mayúsculas). Distinto: no sale ni un byte, estado `Untrusted`, aviso «no es el dispositivo de la lista». Sin certificado legible, o sin huella con HTTPS: se envía y queda en el log. HTTP: no se compara.
     - Confirmado en el código de devkitPro (`switch/curl`, 7.69.1): el backend libnx sí llena `CERTINFO` (cadena con `GetServerCertChain`), y `PINNEDPUBLICKEY` regresa OK antes de comparar (`if(!retcode) return retcode;`).
     - Prueba en la PC: el emisor real contra un servidor HTTPS falso (huella buena, mala y vacía): con la mala el servidor no recibió nada.
     - Log del menú: `[localsend] certificate … is not the announced …` o `certificate not readable`.
  3. **Ronda H 3, al recibir** (`LocalSendServer.cpp`): `upload` y `cancel` solo de la IP aceptada (`m_senderIp`) y con su `sessionId`. v1 solo contesta `info` y `register` (404 a lo demás). Log: `upload refused: another device` / `session`, `v1 … refused`.
  4. **Ronda H 5:** `xmake-version: sha@27c879e1…ae27e`, el commit de la build 112 (`v3.1.3+HEAD.27c879e18`). Para cambiarlo, el de una build buena. `xmake repo --update` sigue tomando el índice de paquetes más nuevo.
  5. **Disco al suspender** (`letGoForSleep` en `cart_install.cpp`, llamado en `startSleepSequence`): el módulo USB suelta el disco al dormir **sin** guardar (`DetachDrive` por suspensión, sin `Flush`).
     Sin un archivo abierto no hay nada pendiente (`f_close` → `CTRL_SYNC` → SYNCHRONIZE CACHE). Por eso solo se cuida lo que escribe: copia al disco (2, 7) y capturas (5) se cancelan limpio (12 s máx.) y el menú avisa al despertar (motivo `sleep`, `cards.usb_stopped_sleep`); un formateo (6) termina antes (60 s máx.).
     Log del daemon: `before sleep: copy ended after N ms`. No cubre suspensiones que la consola decida sola sin pasar por el daemon.
- **Ronda 64 — hecha** (builds 100 y 101; «sí» a los 6 puntos el 2026-12-17). **Confirmado por el dueño el 2026-12-17: con la build 101 el módulo quedó permanente.** Falta que diga si la actualización usó un solo reinicio. El módulo USB se instala solo y las actualizaciones usan un solo reinicio.
  1. **Módulo** (`CardsUsbModule.cpp`, todo en el menú): los archivos van en `romfs/usbmodule` (`ams_mitm` de `prisma3` y el Loader). Con el `package3` de la consola arma `package3-prueba`
     (`switchu/package3.hpp`) y solo acepta el SHA-256 `653042588f…b771`, idéntico al de `Prisma-USB-ronda-63.zip`. Bases que acepta: Xenosphere 1.12.2, `prisma1` y `prisma2`. Cualquier otra, firmware fuera de 21–22 o emuMMC: dice el motivo y no toca nada.
  2. **Prueba:** respaldo en `atmosphere/package3-respaldo` (leído de vuelta), entradas en `bootloader/ini/zz-prisma.ini` y un reinicio directo a «PRISMA PRUEBA». Su consola es Mariko: se usa la
     «razón de reinicio» del reloj (`hekate_rtc_reason.hpp`), que Hekate borra al leerla. `hekate_entries.hpp` cuenta el número de la entrada como Hekate 6.5.6 (la suya); `zz-` va al final para no mover las demás (hay una de Android).
  3. **Dejarlo** (corregido en la build 101): la 100 arrancó bien en la prueba en su consola (2026-12-17), pero «Dejarlo» falló con `(write)`. Causa: **`ams.mitm` mantiene abierto `atmosphere/package3` mientras la consola está
     encendida** (`amsmitm_initialization.cpp`, a propósito): no se puede escribir, renombrar ni borrar desde Prisma. No forzarlo. Ahora el módulo queda en `atmosphere/package3-prisma-65304258` y cambia **una línea** de
     `hekate_ipl.ini`: el `pkg3=` de la entrada con la que arranca sola (copia del original en `hekate_ipl.ini.prisma-respaldo`). `atmosphere/package3` nunca se toca. «PRISMA ANTERIOR (RESPALDO)» se queda en Hekate.
     - **Ojo al actualizar Atmosphère:** la entrada normal ya no usa `atmosphere/package3`; antes hay que regresar esa línea, o arrancaría un `package3` viejo con un `stratosphere.romfs` nuevo.
  4. Estado en `config/OmniLaunch/usb_module/state.txt`; en el log del menú, líneas `[usbmod]` y `[hekate] rtc reboot reason set entry=N`. Se ofrece solo una vez; después, Ajustes › Consola › Módulo USB.
  5. USB 3.0, formatear y el disco en «Enviar a» ya no se esconden con el módulo viejo: dicen que falta el nuevo.
  6. **Un solo reinicio al actualizar** (`placeUpdateDaemon`): justo antes de reiniciar, el menú pone el daemon nuevo con el mismo diario de respaldo. Si no puede, son dos, como antes. **Pasar a la build 100 todavía usa dos**; se nota desde la siguiente. Log: `[sysupd] daemon in place: one restart`.
  - Pruebas en la PC: `tools/usbmodule/test.sh` (armado) y `tools/usbmodule/steps.sh` (todos los pasos en una SD simulada, con su `hekate_ipl.ini`). Para un módulo nuevo: cambiar los `.kip`, `kWanted`, `kBases` y `kVersion`.
  - El respaldo de su configuración de arranque está en su PC: `Desktop/Respaldo-SD-Switch/2026-12-16_funciona` (entrada normal `CFW (SYSMMC)`, `autoboot=1`).
- **Ronda 65 — hecha** (build 98; «sí a todo», y sí a instalar directo al almacenamiento externo). **Nada de esto está probado en su consola.**
  1. Menú + del cartucho: «Instalar», y dentro micro SD, memoria y, si hay uno conectado, **almacenamiento externo**. Siempre salen todos; el elegido en Ajustes va primero.
     Directo del cartucho al disco: petición `7` (`copyToUsb(id, true)` y `playCardFromDrive` en `cart_install.cpp`). Es lo mismo que «Mover», con el cartucho como tercer origen (`Storages::kCard`),
     su encabezado corregido (`readPiece`) y sus tickets. Se comprueba entero antes de cambiar el registro. Pide `prod.keys` y el módulo `prisma2` o más nuevo. Si el juego ya está en la consola, al final pregunta si lo borra de ahí.
     - **Ojo:** un juego que el módulo ya conoce **no abre desde su cartucho** si el disco no está. Si la copia falla o se cancela, `forgetServed` hace que lo olvide; también al instalar un cartucho en la consola.
  2. «Almacenamiento externo» en todos los textos.
  3. Logo del juego: mientras carga no sale el texto; entra y sale suave (`CardsHomePanel.cpp`, `m_logoId`).
  4. Álbum está en Multimedia (si esa pestaña está oculta, se queda en Sistema).
  5. El «paquete» era la marca del módulo, dibujada dentro del ícono. `plainUsbIcons` (daemon) la apaga una sola vez en `usbloadernx/config.ini` (`badge = 0`) y vuelve a leer los íconos con el disco puesto.
     Los ya limpios están en `cart_install/usb_plain_icons.txt`; Prisma pone su marca USB en esos. Para repetirlo: borrar `cart_install/usb_mark_off`.
  6. Íconos de DS: la caja mide 512×462 y se recortaba a un cuadrado. Regla para todas las pestañas (`fitAlmostSquare`): una imagen casi cuadrada (hasta 1.2 a 1) se ve entera; las más anchas o altas se recortan como antes.
  7. **RetroArch «Failed to load content»: solo pasa con Nintendo DS. En pausa** (2026-12-17: él cree que es el emulador y pidió olvidarlo por ahora). Prisma manda la ruta igual que en las otras consolas;
     se usa `desmume` y, si no está, `melonds`; ninguno exige BIOS en su código actual. Si lo retoma: pedirle `config/OmniLaunch/retroarch/retroarch.log` y `loader.log` justo después del error, y si sus juegos son `.nds`, `.zip` o `.7z`.
  8. Sonidos propios: `Prisma HOME/Sonidos/Cartuchos/juego-entra.wav` y `juego-sale.wav`, en memoria al arrancar (`playCartSound`). Sin ellos, como antes.
  9. Al expulsar, la fila espera a que salga el último. Además, el juego de la derecha se dibujaba 52 px metido en el lugar del que salía (el tamaño extra de la tarjeta enfocada): corregido en `applyReflow`.
- **Ronda 66 — hecha** (build 102; «sí a todo» el 2026-12-17). **Nada de esto está probado en su consola.** Todo en el menú; el daemon no cambió.
  1. **Micro SD:** `microsd.png` en el diálogo de instalar, con `microsd_logo.png` a la derecha de esa fila. En chico (isla y Ajustes) se usa `microsd_small.png` (48×48): las texturas no tienen *mipmaps* y la grande se ve dentada.
     En Ajustes sale junto al valor (`Row::valueIcon`, nuevo) en «Libre en la tarjeta SD» y en «Instalar cartuchos en» cuando está elegida la micro SD.
  2. **Cartucho fuera / puesto** (`cardPresence` en `CardsHomeDraw.cpp`): la tarjeta queda al 40 % y vuelve a su color en 0.75 s, con una luz suave y un aro que se abre. Se aplica igual en la fila y en la biblioteca.
     Solo se atenúa si el cartucho está fuera **y** la consola dice que no se puede abrir (`canLaunch`, que ya cuenta los del disco).
     **Por confirmar:** que esa marca de la consola se apague al sacar el cartucho. Si la tarjeta no se atenúa, ver en el log del menú las líneas `[cards] game card … flags=… in=… opens=…`: con `in=0` debe decir `opens=0`.
  3. **Marca:** `icons/cards/gamecard.png` (48×48), hecha de `romfs/icons/gamecard.png`, recortada y aclarada para que el gris se distinga del círculo oscuro. También en la esquina de la portada del diálogo.
  4. **Animaciones de la isla** (`drawCopyRoute` y `drawCopyPlace` en `CardsChrome.cpp`): origen, piezas que viajan y destino. Con capturas viajan fotos. En pausa salen dos barras y nada se mueve.
     La isla mide 104 en lugar de 60; si no hay lugar (las cuatro islas y muchas pestañas) se queda en 60, solo con el destino.
  5. **Origen y destino:** `m_cartInstall.from` / `to` (`CopyPlace`). El menú los guarda en `cart_install/route.txt` al pedir la copia y los lee si se abre a media copia (`restoreCopyRoute`); lo borra al terminar.
  - Cómo se revisó: el código real de los dibujos, compilado en la PC con un `Renderer` falso que escribe las figuras, y dibujado con cairo.
- **Ronda 67 — hecha** (build 103; «sí» a los 5 puntos el 2026-12-17). **Probada por el dueño el 2026-12-17: le gustó; buscar, conectar y cambiar el orden funcionan. Vibrar no funciona** (ver la 68). Todo en el menú (`CardsPads.cpp`); el daemon no cambió.
  1. **Pantalla** (`openPads`): desde el mosaico Mandos y Ajustes › Mandos y Bluetooth. Ocho lugares (J1–J8) y, aparte, los Joy-Con puestos en la consola, que no entran en el orden. «Change grip/order» abre esta misma, ya ordenando.
     No cierra el juego suspendido, como sí pedía la de Nintendo. La batería son 4 barras: la consola solo da cinco niveles.
  2. **Buscar:** `btmsysStartGamepadPairing` en el hilo de `BluetoothManager` (`StartGamepadPairing`, `KeepGamepadPairing` cada 4 s). Se detiene al llegar uno, al salir, con HOME, al bloquear o a los 60 s.
  3. **Orden:** `hidSwapNpadAssignment`. «Ordenar de nuevo»: L + R (SL + SR en un solo Joy-Con), + para terminar antes.
  4. **Opciones** (A sobre un mando): cambiar de lugar, vibrar, juntar o separar Joy-Con, desconectar.
  5. **Respaldo:** «Pantalla de Nintendo» es el último botón (`openSystemTile(id, true)`). «Cambiar botones» abre la de Nintendo.
  - **Orden y juegos (visto en su consola):** al abrir un juego con un solo mando en J4 o J8, el juego lo pone como primero. Con el juego ya abierto, si lo mueve de J1 a otro lugar y vuelve al juego, el mando ya no manda:
    el juego sigue esperando a J1. Se arregla en la 68 sin dejar huecos. Juntar, separar y desconectar: sin confirmar.
  - Revisado con el código real de la pantalla en la PC: una consola simulada (cambiar, ordenar, juntar, separar, buscar, desconectar, cerrar) y dibujado con cairo.
- **Ronda 68 — hecha** (build 106). **Nada de esto está probado en su consola.** Todo en el menú; el daemon no cambió.
  1. **Solo los conectados, sin huecos** (`compactPads` en `CardsPads.cpp`): J1, J2, J3… al abrir, al mover y cuando uno se va. «Cambiar de lugar» intercambia dos mandos. Los Joy-Con de la consola son una tarjeta más, sin número: se eligen y vibran.
  2. **Vibrar:** el dueño lo notó en **modo portátil**; en sobremesa sí vibró. **Causa sin confirmar.** Lo que cambió: el valor se manda en cada cuadro (antes, una vez), el Mando Pro usa sus dos motores,
     cada motor va por separado, y mientras vibra hay una sesión de permiso (`hidBeginPermitVibrationSession`, siempre se cierra en `quiet`). Los avisos (`Rumble.cpp`) igual, sin la sesión.
     Si sigue fallando: pedir en el log del menú `[pads] buzz …` (`docked=0` es portátil) y las dos líneas `[pads] motor …`. `actual` en 0 = la consola no acepta el valor; `actual` igual a `sent` = lo acepta y el mando no responde.
     Preguntar también qué mando era (Pro, Joy-Con sueltos o puestos en la consola).
  3. **Buscar:** cuatro luces que van y vienen, y la barra se consume hacia el centro.
  4. **Se quitó «Pantalla de Nintendo»** y sus avisos. «Cambiar botones» se queda.
  5. **Dibujos propios** (`tools/make_pad_art.py` → `romfs/icons/cards/pads`): dos capas, el cuerpo se multiplica por el color real del mando.
     **Las imágenes de la consola siguen pendientes:** al abrir Mandos, una sola vez, Prisma anota qué trae la consola (solo nombres, medidas y formatos, sin copiar nada) en `config/OmniLaunch/pads_images.txt` (`PadImagesProbe.cpp`).
     Con esa lista se decide si vale la pena leerlas (regla 3: nunca en el repo ni en la build).
  6. **MissionControl y los mandos de PS4, PS5 y Xbox: en pausa** (2026-12-17: pidió ignorarlo por el momento). Lo investigado: el fabricante y modelo están en `setsysGetBluetoothDevicesSettings`, unidos por `hidsysGetUniquePadBluetoothAddress`;
     la tabla de modelos, en `mc_mitm/source/controllers/*.hpp` de github.com/ndeadly/MissionControl. Es un módulo de arranque (`010000000000bd00`); la 0.15.2 agregó el firmware 22.5.0. Antes de instalarlo: su «sí», medir memoria y respaldo completo.
  7. **Añadido de la Ronda H** (pidió adelantar más puntos): el actualizador exige el archivo `OmniLaunch.zip` y su SHA-256 (`digest`); sin eso no instala. Números dañados en `pageMoves`: se ignoran. README con los enlaces del fork.
  - **Prueba en la PC:** `bash tools/pads_test/test.sh <carpeta>`: la pantalla real con una consola simulada; revisa orden, huecos, vibración y búsqueda, y deja imágenes de cada paso.
- **Ronda 69 — hecha** (build 107; lo pidió directo el 2026-12-17, tras probar la 68: el módulo de Mandos va bien, vibra, se conecta y le gusta la búsqueda). **Nada de esto está probado en su consola.** Todo en el menú; el daemon no cambió.
  1. **Buscar mandos** (`drawPairing`): sin círculos; el Mando Pro y los Joy-Con se turnan, grandes, con los dibujos de la 68. También «No hay mandos conectados» usa el dibujo nuevo.
  2. **Regla de textos (para todo lo nuevo):** como los diría una consola. Una frase corta, sin explicar cómo funciona por dentro ni tranquilizar. Se conservan siempre los avisos de riesgo (no desconectar, se borra todo, no apagar).
     Se reescribieron unos 240 de `cards.*` en español e inglés (y el texto de respaldo del código); varios seguían en inglés en `es-ES.json`.
  3. **Línea de arriba en Mandos:** el aviso dura 3 s (`kNoteFor`) o hasta mover la selección, y el cambio es suave. «Ordenar mandos» se cancela solo tras 20 s sin que nadie presione (`kOrderIdle`).
     Dijo que el texto «se mantenía fijo»: en la prueba de la PC sí se quitaba a los 5 s; si lo vuelve a ver, preguntar cuál texto es y cuántos mandos había.
  4. **Mantener arriba o abajo:** `Input::isStep` (nxui) = presionado, o dirección mantenida (0.38 s y luego cada 0.10 s). Usarlo en lugar de `isDown` en toda lista nueva. Donde la lista da la vuelta, al mantener se detiene en el extremo (`isRepeating`).
     Puesto en secciones de Ajustes, menú +, encendido, instalar, Mandos, Noticias, Galería, menús de música y puntos. Los diálogos (nxui) ya repetían.
- **Ronda 70, parte 1 — Apagar sin corte seco: hecha** (build 109; la 108 se canceló; la pidió directo el 2026-12-17). **Nada de esto está probado en su consola.**
  1. **Un solo camino** (`startPowerOut` en `CardsHomePower.cpp`) para apagar, reiniciar, Hekate, actualizar y probar el módulo USB: cierra el juego abierto, retira el almacenamiento externo, baja la música,
     funde a negro y solo entonces apaga. Todo apagado o reinicio nuevo del menú debe pasar por ahí, no llamar directo a `launcher().reboot()`.
  2. **Retirar el disco:** petición `8` (`cart_install.hpp`). Detiene la copia en curso, expulsa con la misma orden del módulo que «Expulsar» y contesta en `eject.txt` al final, con la micro SD ya guardada.
     Si no se puede (o no contesta en 45 s), pregunta: cancelar o seguir de todos modos. Sin módulo y sin copia no espera nada.
  3. **En el daemon** (`letGoForPower`): lo mismo para lo que no pasa por el menú (`startPowerSequence`: desinstalar, salir del modo seguro, avisos del sistema; y el reinicio al aplicar una actualización al arrancar).
     El reinicio del menú va directo a la consola (`appletStartRebootSequence`) y el daemon no se entera: por eso lo pide el menú.
  4. La actualización ya no reinicia a media copia ni sobre una ventana abierta: espera.
  5. No cubre dejar presionado el botón de encendido 12 s (corte forzado) ni el instalador aparte (`projects/manager`). Suspender no cambió.
  - **Se nota desde la siguiente actualización:** al pasar a esta build, quien reinicia es el menú viejo.
  - En el log del menú: `[power] …`; en `cart_install/log.txt`: `before power: drives …`.
  - **Prueba en la PC:** `bash tools/power_test/test.sh <carpeta>` (el código real con un daemon simulado, y dibujos).
- **Ronda 70, parte 2 — Wi-Fi con el estilo de Prisma: hecha** (build 112). **Nada de esto está probado en su consola.** Todo en el menú; el daemon no cambió.
  1. **Pantalla** (`CardsWifi.cpp`, `openWifi`): desde el mosaico Internet, Ajustes › Consola › Internet y Ajustes › Internet › Red. Redes cercanas con señal, candado y «Conectada» / «Guardada».
     La contraseña se escribe con el teclado de Prisma (se ve al escribirla) y se conserva para corregirla mientras la pantalla siga abierta.
  2. **«Ajustes de Nintendo»** es el respaldo: botón de la pantalla y Ajustes › Internet › Abrir ajustes de red (`openSystemTile(id, true)`). Ahí se quedan redes ocultas, WEP, empresas, IP fija, borrar redes y las que piden iniciar sesión (3400).
  3. **Lógica** (`core/WifiControl`) y **órdenes a la consola** (`core/WifiNifm`; cada una en su propia sesión). La prueba `WifiProbe` ya se quitó.
     - **Red cercana (0x34 bytes), confirmado con `wifi_probe2.txt`:** 0x00 largo del nombre, 0x01 nombre, 0x21 dirección del router, 0x28 señal en dBm, 0x2C barras, 0x2E canal, 0x30 seguridad, 0x31 y 0x32 cifrados, 0x33 la consola la admite.
     - **Conectar:** `IRequest` (preset 2) con el identificador de la red guardada; se espera hasta 45 s y se comprueba que la red en uso sea esa.
     - **Forma de la contraseña guardada, sin confirmar:** las fuentes no coinciden (largo + texto, o solo texto). `learnKeyForm` la saca de una red ya guardada; si no se puede leer, prueba una y luego la otra.
     - Si no conecta, una red nueva **no queda guardada** y a una guardada se le regresa su contraseña anterior. Las que piden iniciar sesión o no tienen internet sí se quedan.
     - Nunca se escribe el nombre de la red ni la contraseña en el log.
  4. **Para pedirle si falla:** el código que sale en pantalla (`2110-XXXX`) y las líneas `[wifi]` del log del menú. `state 2` hasta `no answer` = la consola no soltó la red anterior (revisar el preset o la prioridad, órdenes 6 y 8);
     `key form 0` = no se pudo leer la forma de la contraseña; `save rc=` distinto de 0 = no dejó guardar (las órdenes nuevas usan un registro más grande, 436 bytes).
  - **Prueba en la PC:** `bash tools/wifi_test/test.sh <carpeta> [wifi_probe2.txt]` (la pantalla y la lógica reales con una consola simulada).


Plan armado el 2026-12-15 con la lista de mejoras del dueño. Cada ronda va en un chat nuevo (regla 7).
Al empezar una ronda: explicar en corto qué se va a cambiar y esperar su «sí» en bloque (regla 2).
El orden evita tocar dos veces el mismo código: primero lo que otras rondas usan.

**Ronda A — hecha** (ronda 50). Falta que el dueño la pruebe en su consola.
- **PS Vita:** usa **Vista** (github.com/aks796/Vista). Sus accesos son títulos instalados (`05…`) y deja
  `sdmc:/switch/vista/forwarders/<title id>.cfg` por cada uno; el menú lee esa lista (`pages::loadVistaShortcuts`).
- **3DS:** una app de su PC compila un `.nro` por juego y él lo copia a mano a `sdmc:/roms/Nintendo 3DS` (el menú crea la carpeta).
  También se leen `roms/3ds`, `sdmc:/Nintendo 3DS` y `sdmc:/switch/Nintendo 3DS`.

**Ronda B — hecha** (ronda 51). Falta que el dueño la pruebe en su consola.
- **Carpeta propia:** `sdmc:/Prisma HOME/` con `Musica`, `Musica de fondo`, `Sonidos`, `Imagenes` y `Descargas` (sin acentos a propósito).
  Rutas y mudanza en `core/PrismaFolder.{hpp,cpp}`; usar siempre esas constantes. Al arrancar mueve `/music`, `config/OmniLaunch/music`,
  `/imagenes`, `switch/OmniLaunch/wallpapers` y `/descargas`. Nunca borra ni reemplaza archivos: si el nombre ya existe, el viejo se queda en su
  carpeta, que se sigue leyendo. `config/OmniLaunch/backgrounds` no se movió (la usa el fondo aleatorio); la lista de fondos lee ambas.
- **Música de fondo:** Ajustes › Música (`openMenuMusicSheet`, guarda en `menuTracks`). Lo elegido va antes que la música del tema.
- **Sonido de notificación:** un solo archivo, el primero por nombre de `Sonidos` (`playNoticeSound`). Canal 0 del mezclador reservado; la música baja con `setDuck`.
- **Canción en pausa:** solo hay un reproductor de música, así que la canción pausada se guarda aparte (`HomeAudio::park` / `unpark`) y suena la del menú.
  Las pantallas deben leer la canción del dueño con `HomeAudio::song()`, no con `queue`.

**Ronda C — hecha** (ronda 52). Falta que el dueño la pruebe en su consola.
- **La regla** está en `CardsHomeActivity::artOnline` (por la pestaña donde vive el juego, `homePage`), no en cada pestaña:
  - ROMs de RetroArch: dos opciones en el menú, libretro y SteamGridDB. «Descargar imágenes nuevas» usa libretro y completa con SteamGridDB.
  - Switch, PS Vita, 3DS y ports: SteamGridDB. Los de Switch también GameTDB y nlib.
  - Homebrew y apps propias en Homebrew o Multimedia: solo la micro SD. Si se mueve uno a una pestaña de juegos, ya puede buscar en internet.
- **Menú +:** `openArtKindSheet` (internet, micro SD, quitar) sirve para los cuatro tipos. Lo elegido se guarda siempre en `CardsArtSources::destination`
  con `publishPicture`, que valida antes (`checkPicture`) y regresa la imagen anterior si algo falla. `ArtError` lleva el motivo hasta el aviso.
- **libretro sale de GitHub** (`raw.githubusercontent.com/libretro-thumbnails`): `thumbnails.libretro.com` respondía 404 a todo y su índice estaba vacío (2026-12-16).
  Los nombres no se adivinan: `romfs/data/thumbs/*.tsv` lista lo que existe y `retro::thumbnailMatches` compara por palabras, región y subtítulo.
- **Arcade:** `romfs/data/arcade_art.tsv` une `mslug4` con su título («Metal Slug 4», el que muestra la tarjeta) y sus imágenes. El archivo conserva su nombre.
  Los dos índices se regeneran con `tools/make_rom_art_index.py`.
- **Ojo con las rutas:** el menú instalado **no tiene `romfs:`**. Lo de `romfs/` del repo queda en `sdmc:/switch/OmniLaunch/` (la build 77 falló por esto).
- **Íconos de ROMs:** libretro no tiene íconos cuadrados; se usa la portada recortada, o la imagen que elija el dueño.

**Biblioteca — una sola regla** (ronda 54, pedida por el dueño: vale para todas las pestañas y las futuras)
- `CardsCatalog::setPage` arma la lista de la pestaña y, **al final y en un solo lugar**, ordena, recorta a `kRecentGames` (12) y pone el mosaico Biblioteca.
  Una pestaña nueva solo agrega sus tarjetas (`titlesHere`, `homebrewHere`, `fileCard`): la biblioteca le llega sola. Juegos siempre la muestra; Sistema nunca.
- Para buscar un juego que no está en la fila: `findCard` (abre la biblioteca sobre él).
- **En `setPage` no se toca la SD por juego.** El ícono propio se busca en `decodeCardIcon`, en segundo plano y solo para lo que se ve.

**Ronda D — hecha** (ronda 55). Falta que el dueño la pruebe en su consola.
- **Batería:** un solo dibujo, `widgets/BatteryIcon.hpp` (barra, bloqueo y panel rápido), estilo iPhone: corta, número adentro sin «%», rayo adentro al cargar.
  El rayo es una imagen (`icons/cards/bolt.png`, al doble de su tamaño): `drawTriangle` no suaviza bordes y en 720p perdía la forma.
  Opción en Ajustes › Pantalla › Porcentaje de la batería (`batteryNumber`).
- **Pantalla de bloqueo** (Ajustes › Pantalla de bloqueo): sale al encender (`cards.lockBoot`, activada) y al despertar. PIN opcional de 4 a 8 números
  (`widgets/LockPin`, teclado en `LockScreen::renderPad`). Si lo olvida: borrar `config/OmniLaunch/lock_pin` desde la PC; a propósito no hay combinación de botones.
- **Dormir con un juego abierto:** el daemon (`requestSleep`) abre primero el menú en negro (`SleepLock`) y duerme cuando ya dibujó, 3.5 s como máximo.
  Así al despertar el bloqueo ya está listo y no se ve el juego. Calor y batería baja duermen de inmediato; con homebrew/RetroArch al frente, como antes.
- **El botón de encendido llega por dos caminos:** con el menú al frente, como mensaje de applet (22); **con un juego al frente, por el canal general (`[sams] msg=3`)**.
  La build 80 solo cubría el primero, por eso el menú seguía abriéndose hasta despertar. Los dos deben pasar por `requestSleep`.
- **Bloqueo sin tocar:** a los 15 s (45 s al encender) la consola duerme de verdad (`idleSleepAllowed`); antes solo quedaba negra, despierta y con el juego sonando.
  No duerme si hay descarga, instalación, envío, recepción o música del dueño sonando.
- **Dormir desde el menú:** ya no suelta íconos ni fondos (`setFrontendSleepPrep`); antes se recargaba todo al despertar.
- «Al despertar con un juego: Volver al juego» usa el archivo `config/OmniLaunch/wake_to_game` (lo lee el daemon; con PIN no existe).
- **Build 82: el dueño confirmó que suspender con un juego abierto ya funciona** (2026-12-16). Lo del disco USB aún no lo prueba.
- **Para medir:** en los logs, `[sleep]` y `[wake]` (daemon) y `[wake] lock screen drawn N ms` (menú).

**Ronda Nexus USB — hecha en lo que no depende de tener Nexus** (ronda 56). El dueño **no lo tiene instalado** (no hay `atmosphere/usb_content` ni `usb_badges`).
- Su consola: **firmware 22.5.0**, con `xenosphere`. El paquete de Nexus v2026.10.24 es para Atmosphère 1.12.1 y firmware 23.0.1: no instalarlo tal cual.
  Además trae Atmosphère/Hekate y un paquete de menú HOME que puede pisar `0100000000001000` (Prisma).
- Hecho: marca USB en la tarjeta (`icons/cards/usb.png`), «Tipo: Disco USB» en la información y aviso si un juego del disco regresa al instante (`noticeUsbDrive`).
  Los títulos salen de `switchu/nexus_usb.hpp` (`title_map.bin` y `usb_badges`).
- Sin probar en consola. Nexus no documenta cómo saber si el disco está conectado ni su espacio libre; verlo cuando lo instale.
- **Paquete NX5 revisado el 2026-12-16** (`Nexus-NX5-Nexus-Themed-HOC-Xenosphere.zip`, en Descargas de su PC; no hace falta volver a leerlo). El dueño quiere instalarlo. Aún no instalado.
  - Su guía dice Atmosphère 1.12.3 para firmwares **hasta** 23.6.0 (22.5.0 entra). `nexus-pack.json` pone `supported_hos: 23.6.0`; RoomCircuit sí es solo para 23.6.0.
  - No trae `0100000000001000` ni `0100000000001E01`: no pisa Prisma. La edición con **CardsNX** sí trae otro HOME: no usarla.
  - Reemplaza `package3`, `stratosphere.romfs`, `exosphere.bin`, `hbl.nsp`, `system_settings.ini`, `hekate_ipl.ini`, `nyx.ini`, `payload.bin`, `boot.dat`, sys-patch y ldn_mitm.
  - Xenosphere solo en la entrada `CFW (emuMMC)`; la de sysMMC usa el kernel normal (sin Vista). **El dueño usa sysNAND.**
  - **Paquete unido entregado el 2026-12-16, falló al arrancar: 2001-0132 (límite de recursos del kernel) en `hid` (0100000000000013), firmware 22.5.0. Causa exacta sin confirmar. Descartado** (`Prisma-Nexus-NX5-sysNAND.zip`; contiene software de terceros, no subirlo al repo): la entrada `CFW (SYSMMC)` usa el kernel con Xenosphere
    (`atmosphere/package3` + `nexus-loader.kip`), porque entre las dos entradas solo cambian mesosphere y Loader. Respeta su `hekate_ipl.ini` (respaldo del 2026-11-30) y agrega `CFW SIN VISTA (SYSMMC)`.
  - Se quitó del original: Horizon OC (`hoc.kip` y `00FF0000636C6BFF`), ventilador, RoomCircuit/ldn_mitm, lector de red, temas, `nyx.ini` y `atmosphere/hosts` (**bloqueaba los servidores de Nintendo también en sysMMC**).
    `system_settings.ini` quedó solo con las líneas de USB: el original además bloqueaba las partidas en la nube y los avisos de actualización.
  - Horizon OC va en `00FF0000636C6BFF`, la misma carpeta de sys-clk: revisar los presets de Rendimiento de Prisma después de instalar.
  - Los juegos (NSP y XCI) se enlazan una vez en Nexus Manager › Install Games › Direct NSP Link. Disco en exFAT.

**USB Loader NX — alternativa a Nexus, investigada el 2026-12-16** (github.com/NedcloarBR/USB-Loader-NX, GPLv2, v1.4.0). **El dueño la eligió en lugar de Nexus** (2026-12-16): es la siguiente ronda, antes de la H
- **Estado de su consola (2026-12-16):** no había respaldo de ese día. Se regresaron a la micro SD el Atmosphère 1.12.2 y el Hekate de su PC (`Respaldo-SD-Switch/2026-11-30_1549`), verificados byte por byte.
  **Arrancó bien con Prisma.** Respaldo de ese estado: `Respaldo-SD-Switch/2026-12-16_funciona` (atmosphere, bootloader y payload.bin).
  Después se instaló el Xenosphere oficial `xenosphere-1.12.2.zip` (solo cambian kernel y Loader; lo demás es idéntico). **El dueño confirmó (2026-12-16): arranca, los juegos de Vita abren y suspender/despertar va bien.** Esta es la base para USB Loader NX; respaldarla antes de cambiarla. Para volver a Atmosphère sin Xenosphere: copiar `package3` de ese respaldo.
  - Antes de Nexus usaba Xenosphere sobre Atmosphère **1.12.3** (`atmosphere/xenosphere.txt`: master 48d32d177 + los 8 parches; kernel suelto en `atmosphere/mesosphere.bin`).
  - Reportes del fallo: `atmosphere/fatal_reports/*_0100000000000013.log`. Quedaron sin uso `kips/nexus-loader.kip`, `exosphere.bin`, `nexus-pack.json` y `bootloader/nexus-*`.
- **Regla para cualquier cambio de arranque:** antes, respaldo completo de `atmosphere`, `bootloader` y la raíz hecho y verificado por el asistente. No tocar los archivos de Hekate (`bootloader/sys`, `payload.bin`, `update.bin`):
  el `nyx.bin` de Nexus le cambió la apariencia y no le gustó.
- **Ojo con la memoria:** el paquete de Nexus falló al arrancar por un límite de recursos, y USB Loader NX también vive dentro de `ams.mitm`. Medir y comparar antes de entregarlo; probar primero sin módulos extra.
- **Avance del 2026-12-16 (rama `usbloader-xenosphere`; `package3` armado y verificado, **sin instalar**):**
  - **Memoria, medida:** en 22.5.0 el kernel da 7 MB extra a los módulos (40 MB desde 23.0, donde lo probó su autor). Los `[mem]` de su consola marcan `system free` 7–8 MB
    y el `ams_mitm` de USB Loader NX ocupa 6.2 MB más que el oficial. Tal cual quedaría cerca de 1 MB: **no instalarlo sin liberar memoria antes**.
  - **De dónde sale (corregido con los registros de la build 91):** el daemon bajó su heap de 8 a 2 MB y usa 6 MB menos, pero vive en el grupo `applet` (`pool_partition: 1`), no en `system`.
    Así que `system free` siguió en 7–8 MB y `applet` ganó 6. Para pasarlos, el kernel del paquete cambia **una instrucción**: en 21.0–22.x da 13 MB a `system` en vez de 7 (`POOL_NEW` en `make_package.py`).
    Resultado esperado con todo instalado: `applet` 494 MB en total, `system free` otra vez 7–8 MB. **Necesita la build 91 o más nueva.** La 91 va bien: juegos, dormir y despertar, sin errores en el registro.
  - **Posible causa del `2001-0132` de Nexus (no confirmada):** el parche de Autorun subía el límite de hilos de toda la consola. Xenosphere lo corrigió el 2026-12-01; su 1.12.2 actual ya no lo trae.
  - **Solo cambian `package3` y `mesosphere.bin` (es el mismo kernel, suelto):** el `package3` oficial, con el kernel de Xenosphere y el `ams_mitm` de USB Loader NX v1.4.0 (tomados de sus ZIP) y un Loader compilado con los dos proyectos.
    `stratosphere.romfs`, `hbl.nsp`, `reboot_payload.bin` y Hekate no se tocan. `tools/usbloader/make_package.py` lo arma; reconstruye byte por byte el `package3` oficial y el de Xenosphere.
  - **Loader: revisado.** Run 49906497903; está en la rama `usbloader-build` (`loader-uln-xeno.kip`, SHA-256 `146b3c68…a60`), porque el entorno del asistente no puede bajar artefactos.
    Sin parches no sale idéntico al del release solo por la versión del compilador: la misma diferencia hay entre el Loader oficial y el de Xenosphere que ya usa. El combinado lleva lo de Vista y el servicio `usbl`.
  - **FALLÓ el 2026-12-16 (primera prueba): pantalla negra, sin arrancar; hubo que apagar a la fuerza. No reinstalar ese ZIP.** El dueño copió `VOLVER ATRAS`. Causa sin confirmar.
    - **La consola volvió a arrancar bien** con los archivos de antes. Sin reportes nuevos en `fatal_*` ni `crash_reports`: se quedó colgada, no hubo error.
    - **Hasta dónde llegó** (`usbloadernx.log`, en su PC en `OmniLaunch-Mod/fallo-usb/logs`): a los 5.4 s, «known contents: none yet». La siguiente línea, «ncm mitm ready», no sale nunca.
      Entre las dos solo están `LoadHiddenGames` y `StartNcmMitm` (`usbl_module.cpp`): lo más probable es que se cuelgue al engancharse a `ncm`. `ns` espera a `ncm`, y sin `ns` no hay HOME.
    - El kernel con 13 MB, la micro SD y el módulo sí arrancaron hasta ahí; no descarta del todo el kernel ni el Loader.
    - Ese enganche es **nuevo en la 1.4.0** (commit 598dce0). La 1.3.0 usaba cambios dentro del `ncm` de Atmosphère: alternativa, pero antes confirmar cuál `ncm` carga Hekate (el de Atmosphère o el de Nintendo).
    - Su repositorio no tiene reportes de otros usuarios (2026-12-16).
    - Revisado y descartado: Hekate sí carga el `ncm` de Atmosphère de `package3`; los mitm de `ams.mitm` no comparten sesión de `sm`.
    - **RESUELTO, confirmado en su consola el 2026-12-16: era una espera mutua.** Con el arreglo arranca, abre juegos de Switch y Vita y suspende y despierta bien.
      El diagnóstico se paró al preguntarle a `sm` por la sesión compartida del proceso.
      `sysupdater` (dentro de `ams.mitm`) pide `nim` y deja ocupada esa sesión; `nim` lo lanza `boot2`; `boot2` espera a `ncm`; y USB Loader NX libera `ncm` (`ClearFutureMitm`) por esa misma sesión.
      Es una carrera, por eso al autor puede funcionarle. Arreglo: `ClearFutureMitm` y `UninstallMitm` con sesión propia (`tools/usbloader/ncm-diagnostico-atmosphere.patch`).
      Afecta a cualquiera con la 1.4.0: si se confirma, ofrecer al dueño avisarle al autor (pedir permiso antes de publicar nada).
    - **Probado con su disco el 2026-12-16:** el juego aparece, abre y se cierra bien. `[mem]` con USB: `system` 230/238 MB (7–8 libres) y `applet` 494, justo lo calculado.
      El juego se quedaba en el menú sin el disco: pidió que se oculte y que entren y salgan con animación.
    - **Versión fija entregada, sin respuesta todavía: `Prisma-USB-version-fija.zip`.** Reemplaza `package3` y `mesosphere.bin`, sin las líneas `watch`; módulo `ams_mitm-1.4.0-prisma1.kip`
      (`usbloader-build`), solo con `tools/usbloader/sm-sesion-propia.patch`. Trae `hide_when_removed = 1` y la entrada «PRISMA SIN USB (RESPALDO)» en Hekate. Se arma con `make_package.py`.
    - **Animación (`CardsUsbGames.cpp`):** los juegos USB caen desde arriba en cascada, con un sonido al terminar, y al quitar el disco se van hacia arriba y la fila se cierra después.
      Prisma reconoce los juegos por `usbloadernx/data/known_contents.bin` (`usb_loader.hpp`). Al llegar van al principio de la fila, como los cartuchos (hasta 8; el resto, en la biblioteca).
      Si el disco se conecta con un juego abierto, al volver a HOME ya están ahí, sin animación. Sin probar en consola.
    - **Falta:** confirmar la versión fija y la animación, y ofrecer al dueño avisarle del fallo de arranque al autor de USB Loader NX.
    - **Pedido el 2026-12-16 (aprobado): mover juegos entre el disco y la consola en los dos sentidos, y expulsar el disco de forma segura.** Por partes:
      1. **Disco → consola o micro SD (hecho; el dueño lo probó bien el 2026-12-16, el juego copiado abre):** menú + › «Copiar a la consola». `installFromUsb` en `cart_install.cpp` (petición con un tercer campo, `1`).
         `ncm` dice que los juegos del disco ya están en la micro SD: lo que hay de verdad sale de `known_contents.bin`. Copia todo a *placeholders*, compara el SHA-256 con el nombre de cada contenido
         y solo al final entrega el juego: `ncmContentStorageDelete` hace que el módulo olvide el contenido (no borra nada del disco). La copia del disco se queda; el módulo la ignora después.
         - Conservaba el ícono con la marca USB: el módulo la dibuja **dentro** del ícono, y quedaba en la caché de `ns` y en `control_cache`.
           Arreglo: `core::refreshControlData` (daemon) lo vuelve a leer al terminar; los ya copiados se corrigen una vez al arrancar (`fixOldUsbIcons`, los saca del `log.txt`).
      2. **Expulsar (hecho; el dueño lo probó bien el 2026-12-16):** menú + de un juego del disco y Ajustes › Consola. Guarda lo pendiente, detiene el disco y lo suelta; no se vuelve a montar hasta
         desconectarlo (si la consola duerme con él puesto, al despertar se monta otra vez). Se niega con un juego del disco abierto.
      3. **Consola → disco (hecho; probado el 2026-12-16 con 3 juegos, uno de 8 GB: los borró de la consola y los tres abren desde el disco):** menú + › «Mover al disco USB». `copyToUsb` / `removeFromConsole` en `cart_install.cpp` (tercer campo de la petición: `2` copiar,
         `3` quitar de la consola, `4` expulsar).
         - Un solo NSP por juego (con su actualización y DLC) en `usbloadernx/games`, con nombre temporal `prisma-copia.part` hasta terminar. Se lee todo de vuelta y se compara el SHA-256.
         - Solo entonces se pregunta si se borra de la consola. Al decir que sí se revisa otra vez que el disco lo tenga. Si el disco ya lo tenía, no se copia: solo se comprueba.
         - Los tickets no se copian: un juego con ticket queda jugable desde el disco **solo en esta consola**. FAT32 no acepta archivos de más de 4 GB.
      - **Módulo:** `tools/usbloader/prisma-modulo.patch` (rama `usbloader-xenosphere`), versión `v1.4.0-prisma2`, órdenes 100–109 del servicio `usbl`. FatFs ahora con escritura.
        El daemon habla con él en `usb_module.hpp`, que pregunta antes si el servicio existe (pedirlo sin que exista lo deja esperando para siempre).
        `drive.txt` le dice al menú si hay disco; sin el módulo nuevo, las opciones no aparecen.
      - Probado en la PC: la escritura, sobre imágenes exFAT y FAT32 (disco lleno, fragmentado, cancelar, error de escritura, nombre repetido), con `fsck` limpio en exFAT.
      - **Instalarlo:** `swap_module.py` cambia solo el `ams_mitm` de un `package3` anterior y lo deja en una entrada aparte de Hekate, «PRISMA USB NUEVO (PRUEBA)» (`package3-prueba`).
        Compilado y guardado en `usbloader-build` (`ams_mitm-1.4.0-prisma2.kip`, SHA-256 `1dd7cbef…44fc`). **Entregado y probado bien el 2026-12-16:**
        `Prisma-USB-mover-y-expulsar.zip` (`package3-prueba`, SHA-256 `75f4438d…b3ce8`, y `bootloader/ini/prisma-nuevo.ini`; no reemplaza nada). Armado con el `package3` de Xenosphere de su respaldo
        «Copias del 16 12 de las horas 2 48» (`--from` ese, más `--loader loader-uln-xeno.kip`); el kernel salió idéntico al de la versión fija (`322588d4…4c80`). Necesita la build 95.
        **Versión permanente entregada después, `Prisma-USB-definitivo.zip` (falta que confirme):** ese mismo `package3` en `atmosphere/package3`, con `mesosphere.bin`, `package3-sinusb` y la entrada de respaldo. Al reiniciar desde Prisma se vuelve a la entrada normal, con el módulo anterior.
    - **Cascada arreglada (ronda 62, build 96; falta que la vea):** el módulo avisa de cada juego por separado y la lista se recargaba con cada aviso. `usbGamesSettling` (daemon, `main.cpp`)
      espera 0.9 s sin avisos y a que todos tengan nombre e ícono (8 s como máximo). En el menú solo caen los que caben en pantalla, con su ícono listo (`m_usbHoldUntil`),
      y no se recarga la lista mientras se mueven (`m_usbBusyUntil`). Los nombres e íconos de los juegos USB ya no se olvidan al quitar el disco.
    - **Ronda USB 63 — hecha** (aprobada: «sí a todo»; build 97 y módulo `v1.4.0-prisma3`, `PrismaVersion` 2). **Nada de esto está probado en consola.**
      1. **Velocidad:** el módulo escribe los archivos de una sola pieza directo al disco, en comandos de 256 KB (antes, por *cluster*); en el daemon, `DriveWriter` lee de la consola
         y escribe en el disco a la vez. Los MB/s salen junto al porcentaje y quedan en `cart_install/log.txt` (líneas `speed:`, con consola y disco por separado): **pedírselas antes de tocar más**.
         USB 3.0: Ajustes › Consola, apagado de fábrica y con aviso. Cambia solo `[usb] usb30_force_enabled` en `atmosphere/config/system_settings.ini` (`switchu/system_settings_ini.hpp`);
         el original queda en `system_settings.ini.prisma-respaldo`.
      2. **Formatear** (`HandleFormat` en el módulo, `askFormatUsb` en el menú): solo con FAT32 o un disco que no se lee. Dos confirmaciones; el módulo revisa tamaño y serie, y se niega con un juego
         del disco abierto. Deja exFAT (clusters de 128 KB desde 32 GB) con nombre `PRISMA`. Un disco que no se lee avisa solo, una vez.
      3. **Carpetas:** `Prisma HOME/` del disco con `Capturas`, `Videos`, `Musica` y `ROMs/<las mismas carpetas de sdmc:/roms>`. Se crean al formatear y al copiar la primera captura.
      4. **Capturas y videos:** Galería › X › «Disco USB» (primer lugar de «Enviar a»; desde ahí mismo se detiene). Petición `5`, con `files.txt` y `files_done.txt`. Se comprueban uno por uno y al final
         se pregunta si se borran de la consola. Si ya están en el disco no se repiten; con mismo nombre y otro contenido, «(2)».
      - **Pruebas en la PC:** `tools/usbloader/test/test.sh <USB Loader NX con el parche> [fast]` (rama `usbloader-xenosphere`): el código real del módulo sobre imágenes exFAT y FAT32, con `fsck`.
        Antes de subir el módulo, revisarlo también con `aarch64-linux-gnu-g++-14 -fsyntax-only` y los encabezados de Atmosphère: compilarlo en GitHub tarda 20 min.
      - **Entregado, falta que lo pruebe:** `Prisma-USB-ronda-63.zip` (`package3-prueba`, SHA-256 `653042588f42…b771`; módulo `d5247cab…d98d`, en `usbloader-build`). Va en la entrada de Hekate
        «PRISMA USB NUEVO (PRUEBA)», no toca el arranque normal. Armado igual que el de `prisma2`, que salió idéntico al ya probado (`75f4438d…`). Ocupa unos 20 KB más de memoria.
        Si lo prueba bien: armar el permanente con ese mismo archivo como `atmosphere/package3`, como se hizo con `Prisma-USB-definitivo.zip`.
        Orden de la prueba, un paso a la vez: arrancar y abrir un juego del disco; copiar un juego y ver los MB/s; capturas; USB 3.0; formatear solo si hay un disco sin nada importante.
      - **Siguiente parte (no empezada):** mover ROMs al disco y jugarlas desde ahí (necesita `homebrew_access`: medir memoria antes) y ver en la Galería lo que ya está en el disco.
    - Para probar arranques, siempre con una entrada aparte de Hekate (`make_tests.py`), sin tocar `package3`.
    - Al dueño darle **un solo paso a la vez**: dos pruebas juntas lo confundieron.
  - **Paquete de esa prueba:** `Prisma-USB-Loader-NX-Xenosphere.zip`; `package3` SHA-256 `ce78a785…49da`, `mesosphere.bin` `322588d4…4c80`.
    Trae `VOLVER ATRAS` con los dos archivos actuales (iguales a los del respaldo). Se rearma con `make_package.py`. Copiar por Hekate (USB Tools › SD Card), no por MTP.
    Respaldo: `2026-12-16_funciona` (completo, antes de Xenosphere) más `Copias del 16 12 de las horas 2 48` (archivos de arranque actuales, verificados).
  - `homebrew_access = 0` en `usbloadernx/config.ini`: activado, la micro SD de Vista y RetroArch pasa por `ams.mitm`. Con eso apagado no se leen ROMs del disco.
  - Los juegos llegan por los registros de `ns`, que Prisma ya vigila. Si se cambia la marca USB en su Manager, los juegos pueden tardar hasta 5 min en volver
    (espera a que se cierre `100D`, que aquí es el menú).
  - **Sigue:** arrancar sin disco y leer `[mem]` (`system` debe sumar unos 238 MB en total) y `usbloadernx/logs/usbloadernx.log`; luego Vista, dormir y despertar; al final, el disco con un solo juego.
  - Docker Hub respondía 429 a GitHub Actions: en la rama, las imágenes salen de `mirror.gcr.io`.
- Es lo que pidió: los NSP/XCI van en `usbloadernx/games/` del disco (exFAT o FAT32) y salen solos en HOME al conectarlo, sin enlazar. El disco se monta de solo lectura.
- Es un Atmosphère 1.12.2 modificado: **Nexus o este, no los dos**. Probado por su autor en 19.0.1 y 23.5.0, no en 22.5.0. Proyecto nuevo (v0.1.0 de noviembre de 2026).
- No trae Xenosphere, así que tal cual **Vista no funciona**. Comprobado: los 8 parches de Xenosphere del ZIP de Nexus se aplican limpios sobre su rama `atmosphere` (97cc1940d; quitarles antes los CR).
  Falta compilar y probar. Vista RC12 pide Atmosphère 1.9.1 a 1.12.2, y este es 1.12.2.
- Lo que el disco tenga en `usbloadernx/usb/` se lee en `sdmc:/usbloadernx/usb/<serie>/`: Prisma podría mostrar ROMs del disco desde ahí.
- La marca USB de Prisma solo conoce Nexus; este dibuja la suya en el ícono.

**Ronda E — pasar un juego a su otra Switch** (parte 1 en prueba; diseño aprobado por el dueño el 2026-12-16: «sí a todo»)
- **El dueño ya tiene su otra Switch (2026-12-16)** y va a probar la parte 1. Preguntarle si emparejaron, los MB/s y el firmware de la otra; si funcionó, seguir con la parte 2.
- **Estuvo en pausa el 2026-12-16:** el dueño no estaba en casa y no tenía su otra Switch. No seguir con la parte 2 hasta que pruebe la parte 1 (build 84) y lo pida.
  Mientras, es normal que el menú + no tenga la opción de enviar.
- **Parte 1 — hecha** (build 84): emparejar y prueba de velocidad. Ajustes › Internet › Mi otra Switch. Falta que el dueño la pruebe en sus dos consolas.
  - `projects/share`: `Link.cpp` (protocolo), `main.cpp` (módulo), `X25519.hpp`. Daemon: `share_control.hpp`. Menú: `CardsOtherSwitch.cpp`.
  - La red va en un módulo aparte, no en el daemon (regla que ya traía el código con el notificador): si falla, el HOME no se cae, y usa su propia memoria.
  - Menú y módulo hablan por archivos en `config/OmniLaunch/share/` (`start`, `command.txt`, `status.txt`). Ahí también están `pair.bin` (clave: no compartirla) y `log.txt`.
  - Puerto 53318 (TCP y UDP). Se encuentran solas, con aviso propio; no usa LocalSend.
  - Pruebas en la PC: `bash tools/share_test.sh` (protocolo). `tools/share_e2e/switch.h` sirve para compilar el módulo entero en Linux y correr dos, cada uno en su red virtual (`ip netns`).
- **Parte 2 — hecha en la Ronda 84** (ver arriba; lo de abajo es el diseño original): «Enviar a mi otra Switch» en el menú +, en **todas las pestañas menos Sistema**.
  - Vale para el cartucho puesto **y para lo ya instalado en la consola** (pedido por el dueño al aprobar).
  - Switch: juego + actualización + DLC, directo a la instalación del otro lado (ncm), sin archivo temporal. El encabezado se corrige en la que envía (`gameCardHeader`), así la otra no necesita `prod.keys`; sí necesita sys-patch.
  - Lo comprado en la eShop no: su ticket es personal de la cuenta y la consola. Detectarlo y decirlo antes de enviar.
  - ROMs, homebrew, ports, 3DS y PS Vita: copiar sus archivos a la misma carpeta. Nunca reemplazar un archivo distinto sin avisar.
  - Antes de empezar: espacio libre y firmware requerido en la otra. Elegir micro SD o memoria. La otra consola debe poder aceptar o rechazar.
  - Se pausa con un juego al frente en cualquiera de las dos, retoma si se cae el Wi-Fi, y si se cancela borra lo incompleto. Verificar cada parte (SHA-256) antes de registrarla.
  - No dormir mientras envía (`idleSleepAllowed`). Hoy el módulo se apaga con un juego al frente, al dormir y al cerrar la pantalla: hay que cambiarlo para envíos largos.

**Rondas de mejoras** (pedidas por el dueño el 2026-12-16; una por chat, en este orden). Al empezar cada una: explicar en corto y esperar su «sí».

**Ronda F — Galería: hecha** (ronda 58, build 85). Falta que el dueño la pruebe en su consola.
- **Botones** (`CardsShare.cpp`, `handleShareInput`): A = ver o reproducir, Y = elegir, X = enviar, − = borrar. Al compartir música, A sigue eligiendo.
  Dentro de una foto o video, X y − valen solo para esa (`m_shareOnly`, `m_sharePreview`) y no tocan lo ya elegido.
- **Táctil:** tocar abre; la esquina del círculo elige (o toda la captura si ya hay elegidas); arrastrar mueve la lista. Volver, Enviar y Borrar tienen botón adentro.
- **Álbumes** (L/R, `AlbumFilter`): Capturas (fotos y videos de la consola; abre en este), Videos, Recibidas (`Imagenes` y `Descargas`, con videos) y Todo.
- **Filtro por juego** (ZL/ZR, `openGamePanel`): `albumOwners` pregunta a `caps:a`. El código de 32 letras del nombre del archivo es igual en todas las capturas de un juego,
  así que basta reconocer una. Sin nombre conocido van a «Otros»; las del sistema, a «Menú HOME». Las recibidas no tienen juego.
- **Error viejo corregido:** la confirmación de borrar solo se dibujaba en la ventana de elegir dispositivo, así que − y luego A borraba sin avisar en pantalla.
- **`textMid` escribe desde `x`, no centra.** Para centrar: restar la mitad de `measure`.
- **Para revisar:** en el log del menú, `[gallery] N listed by the console, N captures with their game, N titles`.

**Ronda G — Ordenar el código: hecha** (sin cambiar nada de lo que se ve ni cómo funciona)
- **Parte 1, menú: hecha** (ronda 59, build 86). El dueño la probó bien el 2026-12-16; solo notó lentitud al pasar entre SNES y Arcade (ver abajo).
  `CardsHomeActivity.cpp` y `CardsHomeSheets.cpp` quedaron repartidos en `CardsHome*.cpp` y `CardsSettings*.cpp` (ver «Dónde está cada cosa»).
  La clase sigue siendo una sola (`CardsHomeActivity.hpp`). Lo que usan varios de esos archivos va en `CardsHomeShared.hpp`.
- **Parte 2, daemon: hecha** (ronda 60, build 88). Falta que el dueño la pruebe en su consola (ver «Dónde está cada cosa (daemon)»).
  - **Ojo:** `menu_launcher.hpp` y `app_manager.hpp` guardan estado (qué juego está abierto, si el menú vive). Sus variables son `inline`:
    con `static`, cada archivo tendría su propia copia y nada avisaría al compilar.
- **Lentitud entre SNES y Arcade** (modo TV, ronda 60, build 88): **resuelta** (2026-12-16). El dueño tenía un overclock activo que dejaba la GPU en 320 en modo TV;
  al quitarlo volvió a 700 y algo y ya no está lento. El cambio de las portadas se queda: quita trabajo que nunca se veía.
  - Cada tarjeta de la fila cargaba también su portada grande, que la fila nunca dibuja (en una ROM, el mismo archivo del ícono, leído dos veces).
    Ahora solo se carga la del juego enfocado y dos a cada lado (animación de abrir y menú +). La imagen guardada de cada pestaña (`cards_page<N>.snap`) ya solo lleva íconos.
  - Si sigue lento: repetirlo en la TV y leer `config/OmniLaunch/perf.log` («slow frame»; el registro está siempre activo). Seguir en la Ronda I.
- **Cómo revisar un movimiento así:** comparar las líneas del original con las de los archivos nuevos (no debe faltar ninguna) y luego el código compilado
  de cada función (`-S -O0 -fno-pie`), además de `hostcheck.sh` y `linkcheck.sh`.

**Ronda H — hecha** (1, 4 y 6 en la ronda 68; 2, 3 y 5 en la 71)
- **Los puntos 1, 4 y 6 ya están (ronda 68). 2, 3 y 5 en la ronda 71 (build 113).**
- 1) Actualizador: exigir `digest` y nombre exacto `OmniLaunch.zip`. 2) LocalSend al enviar: comparar el certificado con el `fingerprint`; si no coincide, no enviar.
  3) Al recibir: solo el dispositivo aprobado (misma IP) y su sesión; se cierra v1. 4) Números dañados de la configuración: ignorarlos. 5) Fijar xmake (la build 88 usó `v3.1.3+HEAD.bf6bb8ad0`). 6) README con los enlaces del fork.
- **Ojo con el punto 2:** el curl de la Switch (7.69.1, backend libnx) **no aplica `CURLOPT_PINNEDPUBLICKEY`** aunque acepte la opción: regresa antes de comparar.
  Usar `CURLOPT_CERTINFO` y comparar el SHA-256 del certificado en la misma conexión, antes de mandar el contenido (en el callback de lectura).
  Primera build: si no se puede leer el certificado, enviar como hoy y dejarlo en el log; si no coincide, no enviar.

**Ronda H — Seguridad** (de la auditoría del dueño, `OmniLaunch_Traspaso_Claude.md` del 2026-12-14, comparada con el código el 2026-12-16)
- Actualizador (`CardsSystemUpdate.cpp`): instala aunque el release no traiga `digest`, y acepta cualquier `.zip`. Exigir el digest y el nombre `OmniLaunch.zip`.
- LocalSend al enviar: no comprueba el certificado (`VERIFYPEER 0`); comparar con el `fingerprint` del dispositivo. Al recibir por v1 no se revisa `sessionId`.
  El espacio libre ya se comprueba: ese punto de la auditoría está resuelto.
- Menores: `std::atoi` sin validar (`Config.hpp`, `CardsCatalog.cpp`); `xmake-version: branch@dev` sin fijar; el README apunta al proyecto original.
- Ese documento es para trabajar con Copilot (ramas, PR, prompts): **aquí manda el flujo de este archivo**. Su sección 4 (colores, medidas, movimiento) sirve de guía de diseño; verificar los números de línea.

**Ronda Batería — pedida el 2026-12-17; el dueño la dejó «para mucho después»** (nada hecho)
- Origen: un texto que le dio ChatGPT, revisado con él. Todo dentro de Prisma (daemon + menú), sin instalar nada aparte; ChargeCap y nx-battery-limiter solo como referencia.
- **Parte 1:** pantalla de batería (salud, carga, temperatura, estado; diagnóstico desplegable), límite 80/85/90/95/100 % (85 de fábrica, apagado de fábrica) con margen de 5 puntos, y carga **Automática** o **Suave**.
  - No hay modo «Rápida»: la consola ya carga rápido sola con PD; nunca tocar el chip de carga ni el de la pila (i2c), ni límites eléctricos.
  - **El porcentaje se muestra real**, con una marca «limitada a 85 %». El dueño aceptó no mostrarlo como 100 %.
  - `psm` (IPsmServer): 2 Enable/3 DisableBatteryCharging, 4 IsBatteryChargingEnabled, 10/11 Enable/DisableFastBatteryCharging, `GetBatteryAgePercentage` (en libnx), ChargeInfoFields (no está en esta libnx: llamarlo a mano y verificar).
    Ciclos y capacidad: probablemente «No disponible».
  - Volver a revisar en cada vuelta (el sistema reactiva la carga solo). Al arrancar el daemon y al apagar la opción: reanudar la carga. Si el cargador no da suficiente (`IsEnoughPowerSupplied`), reanudar.
  - Aviso de vez en cuando para cargar a 100 % una vez (el indicador se desajusta si siempre se limita); sin descargas automáticas.
- **Parte 2:** historial de salud (una lectura al día, gráfica).
- **Suspendida o apagada no protege:** carga a 100 % (Prisma no corre). Ya se le explicó. No despertar la consola con alarmas: cada despertar prende los USB y el disco.
- **Idea relacionada (no aprobada):** medir cada cuánto la consola se despierta a medias en suspensión (el dueño oye que la PC conecta y desconecta y el disco arranca). Es del sistema (descargas, avisos), no de Prisma.

**Ronda I — Velocidad y errores**
- Medir antes de cambiar: arranque, abrir pestañas, biblioteca y memoria, con los logs de su consola. Arreglar solo lo que los números señalen.

**Ronda J — Ajustes:** rediseño de aspecto y funciones. Preguntarle qué quiere cambiar.

**Siguen pendientes de antes**
- Revisar qué opciones de Ajustes todavía abren la configuración del sistema (se puede juntar con el plan de Ajustes).
- **Documentos de la PC**: las rondas 40–49, cuando la PC esté prendida.
- Ideas para después (no aprobadas): rehacer «¿Quién va a jugar?»; pantallas de error propias; applet de overlay (mantener HOME, volumen, batería baja). No recomendado: teclado ni emparejar controles. Spotify en pausa.

## Dónde está cada cosa (menú, `projects/menu/src/cards/`)

El HOME es una sola clase, `CardsHomeActivity`, repartida por temas:
- `CardsHomeActivity.cpp`: arranque (`onCreate`), actualización (`onUpdate`), controles y táctil, selección, cartuchos que entran y salen.
- `CardsHomeDraw.cpp`: dibujo del HOME.
  - `onRender`; `drawHomeBackground`: el fondo como pila de capas, con fijado en `CardsArt::setPinnedBackgrounds`.
  - `drawCard` e `iconFade`: las tarjetas y los íconos que cargan.
- `CardsHomePanel.cpp`: la fila bajo las tarjetas (Jugar, Opciones, Ajustes, Apagar y Cerrar).
- `CardsNoticeBlob.cpp`: la gota de los avisos. `CardsSolid.cpp`: el cartucho en 3D.
- `CardsHomeNotices.cpp`: `showToast` y `drawToast` (la isla), sonido y vibración de avisos, animación de carga.
- `CardsHomeLaunch.cpp`: abrir, reanudar y cerrar juegos, homebrew y ROMs; `drawLaunch`.
- `CardsHomeLock.cpp`: bloqueo, PIN y cuándo dormir (`idleSleepAllowed`).
- `CardsHomeSystem.cpp`: avisos del daemon, botón HOME y USB a la computadora.
- `CardsHomeFrames.cpp`: primer cuadro, imagen que se guarda al salir y log de rendimiento.
- `CardsHomePages.cpp`: pestañas (`goToPage`, menú de puntos, en qué pestaña va cada juego), ordenar y mover.
- `CardsHomeCardMenu.cpp`: qué lleva el menú +; `CardsCardMenuView.cpp`: su ventana. `CardsHomePower.cpp`: apagado (`startPowerOut`). `CardsHomeDelete.cpp`: borrar juegos.
- `CardsHomeArtwork.cpp`: imágenes de los juegos (elegir, encuadrar, descargar, clave de SteamGridDB).
- `CardsHomeNet.cpp`: descarga de apps, revisión de conexión y prueba de velocidad.
- `CardsHomeSheets.cpp`: guardar la configuración, panel rápido, notificaciones, logros, usuarios y texto.
- `CardsSettings.cpp`: Ajustes. `settingsSections` junta los grupos; `arrangeSettings` los reordena con `move()`/`drop()` y tiene Notificaciones y Pantalla de bloqueo.
  - `CardsSettingsHome.cpp` (pestañas, inicio), `CardsSettingsLook.cpp` (apariencia, sonido, imágenes), `CardsSettingsSystem.cpp` (consola, acerca de, internet, Bluetooth, actualizaciones).
- `CardsHomeShared.hpp`: lo poco que usan varios de esos archivos.
- `CardsSheet.cpp`: render de Ajustes (categorías, dos columnas, táctil, `Row::onMove`, `setSlider`).
- `CardsChrome.cpp`: barra superior, islas, batería, Wi-Fi, `drawFramedArt`, `drawConsoleIcon`, `drawMicroSdIcon` y el camino de una copia (`drawCopyRoute`).
- `CardsMusicSheet.cpp`: reproductor estilo iPad. `SongLibrary.cpp`: etiquetas y portadas de las canciones, y su copia en la SD.
- `CardsMiniPlayer.cpp`: mini reproductor (L+R) y `drawMusicScreen`.
- `CardsInstall.cpp`: instalar cartuchos (diálogo y progreso).
- `CardsPads.cpp`: Mandos (buscar, orden, batería y opciones de cada uno). `CardsRemap.cpp` y `core/PadRemap`: qué hace cada botón.
- `CardsWifi.cpp`: Wi-Fi (redes, contraseña, conectar); la lógica en `core/WifiControl`.
- `CardsOnlinePlay.cpp`: jugar ROMs con otros, en línea o en el mismo Wi-Fi; la lógica en `core/OnlineRooms`.
- `CardsFriends.cpp`: amigos y su aviso; la lógica en `core/Friends`.
- `CardsStorage.cpp`: administrar almacenamiento. `CardsGift.cpp`: el lazo de lo que llega.
- `CardsSettingsScreens.cpp`: pantallas propias de Ajustes (almacenamiento, SteamGridDB, LocalSend, amiibo y tamaño de pantalla en la TV).
- `CardsSettingsUpdates.cpp`: Ajustes › Actualizaciones (Prisma HOME y homebrew).
- `CardsHomeLaunch.cpp`: también el sonido de inicio por pestaña (`playStartSound`, `watchStartSound`).
- `CardsReceive.cpp`: Recibir (LocalSend, sin pantalla) y la luz del botón HOME.
- `CardsSendGame.cpp`: enviar a otra Switch y recibir de ella (menú +); `CardsSendPanel.cpp`: su ventana y sus tarjetas. `CardsOtherSwitch.cpp`: emparejarlas.
- `CardsShare.cpp`: Galería (álbumes, filtro por juego, borrar) y enviar capturas o canciones. `CardsViewer.cpp`: una foto o video a pantalla completa.
- `CardsReport.cpp`: guardar reporte; `core/Report`: qué lleva y qué detecta.
- `CardsSystemUpdate.cpp`: actualizador. `CardsUsbModule.cpp`: instalar el módulo USB.
- `CardsOverlay.cpp`: activar, quitar y actualizar el overlay propio (Ajustes › Sistema › Menús de Prisma).
- `CardsArtSources.cpp`: de dónde sale el arte y cómo se guarda; `CardsArt.cpp`: cargarlo; `CardsLocalImages.cpp`: imágenes de la SD.
- `CardsLibrary.cpp`: biblioteca (entrada, salida y cambio de orden).
- `CardsHomeSettingsExtra.cpp`: sub-hojas de Ajustes (imagen de fondo, música de fondo, hora).
- `CardsMotion.hpp`: la regla única de entrada y salida de ventanas.
- `core/Config.{hpp,cpp}`: opciones (`cards.*`).
- Textos en `romfs/i18n/es-ES.json` y `en-US.json`: JSON anidado; editarlo con `json.load` / `json.dump(indent=2, ensure_ascii=False)`.

## Dónde está cada cosa (daemon, `projects/daemon/src/`)

- `main.cpp`: arranque de servicios (`__appInit`), hilo de eventos, `mainLoop` y `main()`.
- `daemon_state.hpp`: lo que comparten los archivos (variables `extern` y funciones). `daemon_state.cpp`: esas variables, definidas una sola vez.
- `power.cpp`: apagar, reiniciar, dormir (`requestSleep`) y velocidades del procesador al cerrar un juego.
- `clock.cpp`: fecha y hora.
- `app_catalog.cpp`: lista de juegos instalados y el hilo que guarda nombres e íconos.
- `menu_messages.cpp`: avisos al menú, botón HOME, batería, mensajes del sistema y órdenes del menú (`processMenuStorage`).
- `launch_actions.cpp`: abrir juegos, homebrew y applets del sistema.
- `boot_protection.cpp`: protección de arranque y vigilancia de que el menú responda.

## Leer la consola (si hace falta)

**Desde la 1.5: pedirle el reporte (Ajustes › Sistema › Guardar reporte), no archivos sueltos.** Lo de abajo es el respaldo si el menú no abre.

La Switch aparece por USB/MTP como «Nintendo Switch › SD Card» en el Explorador de la PC del dueño.
- Logs del menú y del daemon: `config/OmniLaunch/`.
- Log de la instalación de cartuchos: `config/OmniLaunch/cart_install/log.txt`.
- El log vivo del daemon está bloqueado (sale con 0 bytes): **reiniciar la consola** y leer el último `daemon-<fecha>.log`.
- Desde el asistente: en el Explorador, «Pegar» sale desactivado. Sirve abrir el log con doble clic y, en el Bloc de notas, «Guardar como» en `OmniLaunch-Mod`.

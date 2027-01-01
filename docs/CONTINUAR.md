# Prisma HOME (OmniLaunch-Mod): cómo continuar

Para una conversación nueva con el asistente: **lee este archivo completo antes de tocar nada** (el historial, `docs/HISTORIAL.md`, no: solo se busca en él).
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
- **share** (`projects/share`): módulo de sistema `0100000000001E01`, el envío entre consolas (Recibir en una, menú + › Enviar en la otra; sin registrarlas desde la 4.1). Lo enciende el daemon solo cuando el menú lo pide.
- **Prisma TV**: basada en TsVitch, se arma con `projects/tv/prisma-tv.patch`. Desde la 3.5 viaja en el ZIP de Prisma HOME.
- **Prisma DS**: melonDS con JIT para los juegos de DS, se arma con `projects/ds/prisma-ds.patch` (Ronda 110).
- **overlay** (`projects/overlay`): applet de overlay `010000000000100C`, lo que se dibuja encima de los juegos (volumen, menú de apagado). Siempre activo desde la 4.1: el menú lo coloca solo (`ensureOverlay`), salvo que otro programa ocupe su lugar.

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
   Co-Authored-By: Claude Opus 5.6 <noreply@anthropic.com>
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
   - **Tono de las novedades (pedido del dueño, 2026-12-31): como las notas de actualización de Nintendo**, no como un asistente. Frases impersonales y sobrias: «Se agregó…», «Se modificó…», «Se eliminó…», «Se corrigió un problema por el que…». Un hecho por punto, sin explicar de más, sin tutear, sin «ahora puedes» ni promesas («ya no puede pasar»). Lo mismo en `romfs/notes/novedades.json`. Modelo: las de la 5.5.3. La consola lee las de GitHub (las últimas 5 releases), pero **la sesión no puede editar una release ya publicada** (403): escribirlas bien antes del commit que se publica.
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

Las rondas 40 a 102, con su detalle, están en `docs/HISTORIAL.md` (**buscar ahí con `grep`, no leerlo completo**).
**Ojo (2026-12-26):** ese archivo no está en GitHub: `.gitignore` excluye `/docs/` y solo se subió este. Si aparece la copia, subirla con `git add -f docs/HISTORIAL.md`. Lo mismo con cualquier archivo nuevo en `docs/`.

## Pendientes (en orden)

- **Mejoras de los juegos de Switch: lo que falta, SIN aprobar** (el orden que se le propuso; aprobó la parte 1, hecha en la 132, y la 3). **Preguntarle antes.**
  - **Parte 3, mods: lo local está hecho en la 133.** Falta **buscar y bajar mods de GameBanana** desde la consola. En la sesión de la 133 `gamebanana.com` estaba bloqueado por la red (403): el dueño puede permitirlo en claude.ai › Configuración › Capacidades; sin eso no hay forma de comprobarlo. **GameBanana no se busca por Title ID:** SimpleModDownloader busca por el nombre del juego y puede equivocarse. Muchos vienen en `.7z` o `.rar`, que Prisma no abre.
    - **Aprobado: es la siguiente ronda.** En la 134 (2026-12-30) la red seguía bloqueada (403): falta que el dueño agregue `*.gamebanana.com`. No escribirlo a ciegas: primero comprobar las respuestas reales.
    - Direcciones que usa SimpleModDownloader (GPL-3.0), **leídas en su código, sin probar**, todas bajo `https://gamebanana.com/apiv11/`: el juego, `Util/Game/NameMatch?_sName=…` (escoger el que diga «Switch») o `Util/Search/Results?_sModelName=Game&_sOrder=best_match&_sSearchString=… (Switch)`; sus mods, `Game/<id>/Subfeed?_nPage=1&_nPerpage=50&_sName=…&_csvModelInclusions=Mod`; uno, `Mod/<id>?_csvProperties=_sText,_aFiles,_aPreviewMedia` (en `_aFiles`: `_sFile`, `_sDownloadUrl`, `_nFilesize`, `_sMd5Checksum`); lo que trae un archivo sin bajarlo, `File/<id>` (`_aArchiveFileTree`). Las respuestas llevan `_aMetadata` y `_aRecords` (`_idRow`, `_sName`).
    - Idea: que el dueño confirme una vez el juego encontrado (y recordarlo), enseñar solo los `.zip` cuyo contenido traiga `romfs`, `exefs` o `exefs_patches`, revisar la huella y dejarlo en `sdmc:/mods/<juego>/`, donde ya lo lee Mods.
  - **Parte 2, FPSLocker** (795 juegos), al final y como prueba aparte: necesita **SaltyNX**, un módulo que arranca con la consola. Su autor solo da soporte a Atmosphère original (el del dueño lleva Xenosphere), avisa de baneo en línea y usa memoria del grupo `system` (quedan 7–8 MB). Convertir su `.yaml` es código de FPSLocker (GPL-2.0: revisar si dice «or later»). No a la vez que un truco de 60 FPS.
  - Descartado: NXGraphicsPatches (sin cambios desde 2024-06; su autor recomienda FPSLocker).
- **Ronda 145** (Prisma HOME 5.7.3; pedido directo del dueño, 2026-12-31). Solo menú (un reinicio). **Sin probar en su consola.**
  1. **Portadas de la biblioteca de Música:** no salían porque `SongLibrary::cover` recibía el reloj de la app de Música y `pump` usa el del HOME: las tomaba por portadas que ya no se veían y las descartaba. Ahora usa solo el de `pump`. `tools/music_test` ya corre con los dos relojes distintos (con el código anterior falla).
  2. Pestañas: Álbumes, Canciones, Más escuchadas, Favoritas, Artistas (`CardsMusicSheet::List`, el orden del `enum` es el de la pantalla). La biblioteca abre en Álbumes.
  3. El nombre del álbum ya no toca el contorno (`kTileText`). Y sobre un álbum o artista: enviarlo completo (por ahora, LocalSend).
  - **Siguiente, aprobado, espera el repositorio privado:** enviar en línea a un **amigo**, con los códigos que ya existen (`core/Friends`), sin registrar otra Switch aparte. Con Y o +: LocalSend o un amigo, con su imagen si es posible. Primero imágenes y música. Ojo: los 4 primeros caracteres del código salen en las salas públicas, así que el código **no** sirve solo como clave.
- **Ronda 144** (Prisma HOME 5.7.2; reporte del dueño, 2026-12-31): al acomodar el fondo de un juego con Waves o «Mi imagen», la imagen del juego sale encima mientras se acomoda (`drawArtBeingPlaced`). **Sin probar en su consola.**
  - **Pendiente, aprobado: pasar todo a un repositorio PRIVADO** (`inclink/prisma-home`, lo crea él, vacío). Orden: copiar el proyecto; updates por su Cloudflare con un código de acceso que escribe una vez en cada consola (clave de GitHub aparte, **solo lectura**); una última versión pública que pasa al camino nuevo; probar en sus dos Switch; **solo entonces** él borra el público. En privado cada build gasta unos 18 de 2,000 minutos al mes y los artefactos solo tienen 500 MB: bajar su retención. Hasta entonces, no subir ideas nuevas a este.
  - **Siguiente, lo pidió:** enviar en línea a una consola ya registrada, que llegue como regalo (ver «Enviar a otra casa»). Encontró una página que podría servir: falta el enlace.
- **Ronda 143** (Prisma HOME 5.7.1; pedido directo del dueño, 2026-12-31): el intro va **limpio, sin textos ni logo**; su sonido, incluido. Las novedades, muy cortas: «Se agregó una animación…», «Se corrigieron varios errores». **Así las quiere.**
- **Ronda 142 — hecha** (Prisma HOME 5.7, build 206, compiló bien; pedido directo del dueño, 2026-12-31). Solo menú (un reinicio). **Sin probar en su consola.**
  1. **Animación al encender** (`CardsStart.cpp`; el armado del HOME sigue en `CardsTour.cpp`, con `m_tour.boot`): negro, entra la ola agitada de izquierda a derecha con el nombre, a los 4 s se arma el HOME y la ola se calma. Solo en `StartupBoot`; nunca con PIN, modo seguro o tour pendiente. Cualquier botón la acorta. Si el fondo no es Waves, uno se funde en el otro.
  2. **La ola:** `ps3::arrive` mueve los puntos de control y `ps3bg::enter(in, rush)` dice cuánto entró y qué tan agitada va; (1, 0) es lo de siempre. Ningún shader cambió.
  3. **Sonido:** el archivo más nuevo de `Prisma HOME/Sonidos/Encendido` (MP3 de 1 MB máx.). LocalSend pone ahí los que se llamen Startup o Encendido. La música del menú espera a que termine. El suyo (`Startup.mp3`, 8 s) viaja con Prisma desde la 5.7.1, en `romfs/sounds/incluidos/Sonidos/Encendido`: **él dijo que no es de Sony** y pidió incluirlo. Falta saber de quién es, para el crédito.
  4. Ajustes › Bloqueo: «Al encender la consola» (animación, bloqueo o HOME) y «Ver la animación de inicio». Log: `[start] …`.
  5. Pruebas: `tools/ps3wave_test/intro.py` (la ola con sus shaders, `pip install moderngl`) y `tools/tour_test` con `FILM` (video de todo).
- **Ronda 141 — hecha** (Prisma HOME 5.6, build 205, compiló bien; aprobada por el dueño, 2026-12-31): enviar el reporte a su repositorio PRIVADO, `inclink/prisma-reportes`. Solo menú (un reinicio). **Sin probar en su consola.** El servicio está en `https://prisma-reportes.grobuts12.workers.dev` y dice «Listo»; **falta confirmar un envío real** (que la clave pueda escribir). Su clave de GitHub vence: al vencer, esa dirección lo dice.
  1. **Servicio:** `tools/report_server/worker.js` (Cloudflare Workers; variable `REPO`, secreto `GITHUB_TOKEN`: clave fina, solo ese repositorio, Contents e Issues de lectura y escritura). Guarda el ZIP en `reportes/AAAA-MM/` y abre un issue; **su número es el del reporte**. Solo acepta un ZIP que sea reporte nuestro, hasta 6 MB, 5 por hora por dirección y 80 al día, y nunca escribe en un repositorio público. Al abrir su dirección en el navegador dice «Listo» o qué falta. Prueba: `node tools/report_server/test.mjs <reporte.zip>` (el ZIP lo hace `tools/report_test`).
  2. **Consola:** `CardsReport.cpp`. Tras Guardar reporte: Cerrar, «A un celular o PC» (LocalSend) y «A Prisma HOME». Dice qué incluye, deja describir el problema y envía solo si la persona acepta. Con `report::kServer` vacío (`core/ReportServer.hpp`) el botón no aparece.
  3. Los reportes tapan la mitad de las direcciones IP públicas, y LocalSend ya no escribe el nombre de los aparatos en el registro.
  - Si cambia `worker.js`, el dueño tiene que pegarlo otra vez en Cloudflare. Nunca pedirle la clave de GitHub en el chat. Para leer los reportes: agregar `inclink/prisma-reportes` a la sesión.
- **Mejorar Cachalote: idea del dueño (2026-12-31), quiere quitar las pausas y los cortes de audio en Wii U (Yoshi's Woolly World).** Leído en su código, sin medir en consola: los efectos se compilan la primera vez que se ven y **el dibujo espera** (`wiiu/switch/paint_dk.cpp`, hasta un segundo); se guardan en la SD. El audio (`wiiu/switch/main.cpp`, `sound`) pone silencio si el juego no le da muestras a tiempo y espera a juntar 40 ms para seguir: por eso se corta con la pausa (**deducido**). Falta saber si las pausas vuelven en el mismo lugar la segunda vez, y su `cachalote/wiiu/log.txt` (va en el reporte). Código en C++, EUPL-1.2, de Olmectron; avanza casi a diario. La **0.1.4** (31 dic) trae vibración, trucos, texturas, 1.5x a 2.5x, cuadros intermedios, juegos desde USB y red, y más juegos de Wii U, pero es *pre-release*: Prisma pregunta por `releases/latest` y se queda en la 0.1.2. Propuesto, sin aprobar: ofrecer la 0.1.4. Ojo: cambia las partidas de carpeta (la 0.1.2 no las ve después; deja copia `.old`).
- **Ronda 140 — hecha** (Prisma HOME 5.5.3, build 204, compiló bien; pedido directo del dueño, 2026-12-31). Solo textos: las novedades, con el tono de Nintendo (ver «Flujo de cada ronda», punto 5). Mismo programa que la 5.5.2.
- **Ronda 139 — hecha** (Prisma HOME 5.5.2, build 203, compiló bien; reporte del dueño, 2026-12-31: su otra Switch se quedó en ciclo con el mensaje de Prisma y no iniciaba). Menú y los programas de Hekate (un reinicio). **Sin probar en su consola.**
  1. **La causa** (el ciclo está comprobado en el código de Hekate; él confirmó que eligió «Volver a Prisma HOME» en Auto Boot): Options › Auto Boot también ofrece las entradas de `bootloader/ini`. «Volver a Prisma HOME» termina abriendo Hekate, que la vuelve a iniciar. El aviso de la 5.5 pedía elegir «la entrada que inicia Prisma HOME».
  2. **Tres seguros:** `main.c` abre el menú de Hekate si no había nada que cambiar (`PRISMA_ALREADY`); `hekset::stopLoop` pone `autoboot=0` si apunta a una de las dos entradas, y lo dice; y el aviso pide no elegirlas.
  3. **Iniciar directo con el payload** (esa Switch abre Atmosphère desde Payloads): si `hekate_ipl.ini` no tiene entrada de CFW y hay un solo `fusee*.bin` en `bootloader/payloads`, nuestro `.ini` lleva una tercera entrada, «Prisma HOME», que lo abre. Se activa solo si él acepta (`autoboot_list=1`). Va al final para no mover los números de las otras.
  4. Prueba: `bash tools/rescue_test/test.sh`. Antes daba por bueno justo este caso.
  - **SIN RESOLVER, la pantalla negra de antes:** eligió Auto Boot *después* de que, tras el update, esa Switch se quedara en negro. Con «fusee primary» desde Payloads sí inició. Posible, **sin comprobar**: que hubiera aceptado «Iniciar directo» y la entrada de `hekate_ipl.ini` que eligió Prisma no sirva en esa consola. Ver en su reporte `[hekate] job 1` y `entry=`. Si es eso, `usual()` no debe preferir esa entrada sobre fusee. Se le dijo que no active Iniciar directo si la entrada no dice «fusee».
  - **Por confirmar en su otra Switch:** que inicie directo desde Ajustes › Sistema. Si no lo ofrece, pedirle qué hay en `bootloader/payloads` y su `hekate_ipl.ini`.
- **Ronda 138 — hecha** (Prisma HOME 5.5.1, build 202, compiló bien; pedido directo del dueño, 2026-12-31). Solo menú (un reinicio). **Sin probar en su consola.**
  1. **Ajustes ya no repite el nombre de la sección** a la derecha. `CardsSheet::hasHead()` lo deja solo en Asignación de botones (`inside`) o si un lugar tiene varias páginas. Sin título, la página empieza en 24 (`pageTop()`, `panelArea()`) y termina donde siempre; Almacenamiento enseña 7 filas.
  2. Sin la imagen del usuario junto a «Ajustes». `settingsProfile` sigue: la usan el perfil y jugar en línea.
  3. **Créditos y easter egg desactivados, NO borrados:** `kAboutCredits` y `kAboutEgg` en `CardsSettingsSystem.cpp`. **Él pedirá activarlos cuando Prisma HOME esté completa:** ponerlos en `true`. «Hecho por» se quedó.
  - **Siguiente:** lo que encontró al probar la 5.5 (dijo que lo mandará; su lista llegó vacía). GameBanana sigue esperando el permiso de red (403 el 2026-12-31).
- **Ronda 137 — hecha** (Prisma HOME 5.5, build 201, compiló bien; aprobada por el dueño, 2026-12-31; del último update dijo que «funcionó bien», sin detalles de la 5.3 ni la 5.4). Menú, daemon y dos programas para Hekate (un reinicio). **Sin probar en su consola.**
  1. **Iniciar sin Prisma HOME desde Hekate**, por si un update falla: More Configs › «CFW sin Prisma HOME» y «Volver a Prisma HOME». Atmosphère siempre carga el `exefs.nsp` de `0100000000001000`: ni una tecla ni una opción de Hekate lo evitan (leído en su código, `CaptureOverrideStatus`). Por eso hay que cambiarle el nombre antes del sistema.
     - `projects/rescue` (GPL-2.0, con el arranque de CTCaer/hekate 9bd6645): `toggle.c` cambia nombres (`exefs.nsp` a `exefs.nsp.disabled`; el overlay, `exefs` a `exefs.prisma-off`, solo con su `prisma.txt`) y `main.c` vuelve a abrir `bootloader/update.bin` como recién encendida: Hekate inicia lo de siempre. Con error, su menú. Sin Prisma se queda así hasta elegir Volver.
     - `core/HekateSetup` copia los programas a `bootloader/prisma/` (solo si están completos: marca `PRISMFIN`) y escribe `bootloader/ini/zzz-prisma-hekate.ini`. **Tiene que ser el último por nombre:** Hekate cuenta las entradas en ese orden. Desinstalar Prisma los quita.
     - Sale en el reporte como `hekate_log.txt`.
  2. **Iniciar directo** (`CardsHekate.cpp`; su otra Switch se queda en Hekate en cada reinicio, **lo más probable** por `autoboot=0`, sin confirmar): lo pregunta una vez (`cards.hekateSaid`) y está en Ajustes › Sistema. Cambia solo `autoboot` y `autoboot_list` de `hekate_ipl.ini`, con copia (`.prisma-directo-respaldo`). Si no es seguro qué entrada usa, no cambia nada y explica Options › Auto Boot.
  3. La portada de la Guía tiene ahora cuatro filas (caben 16).
  4. Prueba: `bash tools/rescue_test/test.sh`: los cambios de nombre en FAT32 y exFAT (con cortes de luz), los programas compilados en un emulador de ARM (sin el hardware) y `hekate_ipl.ini`.
  - **Por confirmar en su consola:** las dos entradas, una vez, con Prisma funcionando; y en su otra Switch, que pregunte y que inicie directo.
  - **Siguiente:** lo que encuentre al probar 5.3, 5.4 y 5.5. GameBanana sigue esperando el permiso de red.
- **Ronda 136 — hecha** (Prisma HOME 5.4, build 200, compiló bien; aprobada por el dueño, 2026-12-31). Menú y `loader.nro` (un reinicio). **Sin probar en su consola.** Tampoco ha probado Cachalote (5.3): dijo que probará los dos juntos.
  1. **Nintendo 3DS con Toronja Loader** (Olmectron/toronja-loader, EUPL-1.2, 0.4.6). La página 21 sigue siendo pestaña propia (no es `isRetroPage`), pero ahora también es un `retro::System` (`retro::k3dsPage`): muestra los archivos del juego y los `.nro` de 3ds-nx.
     - **Carpetas:** `roms/Nintendo 3DS` (la que se le dice al dueño y a donde manda LocalSend), `roms/3ds`, `roms/n3ds`, `3ds-nx/roms`, `3ds`, `cias` y las copias que hace Toronja en `3ds-nx/games`. Hasta tres carpetas adentro. `retro::tellToronja` agrega `roms/Nintendo 3DS` a `3ds-nx/folders.txt`: sin eso no vería ahí las actualizaciones.
     - **Qué es cada archivo** lo dice su número por dentro (`romplace::ctrTitle`): solo juegos y demos son tarjetas; actualizaciones y DLC no salen (Toronja los usa solos). Una tarjeta por juego aunque haya dos copias. Los juegos de DSi en `.cia` no salen.
     - **Se abre con `--game RUTA`:** lo agrega `loader.nro` cuando el programa es `toronja-loader.nro`. Primero sale la pantalla de ajustes del propio Toronja, en inglés.
     - **Descarga:** nunca va en el ZIP. `hbupdate::releasesUrl` pide la lista (`/releases?per_page=10`) y toma la versión más alta que tenga `-switch.zip`, aunque sea preliminar; si GitHub no contesta, la 0.4.6 fija con su huella. También en Actualizaciones de Homebrew. El ZIP real se abrió bien con el lector de Prisma; **la respuesta de la lista solo se probó con una de mentira** (la API de ese repositorio estaba bloqueada en la sesión).
     - HOME lo deja en pausa (`homebrewStaysOpen`). El reporte lleva `3ds/boot.txt` (hasta dónde llegó al abrir) y `3ds/log.txt` (el último juego).
  2. Portadas de 3DS (libretro), Guía (dos páginas), bienvenida y una tarjeta de primera vez (`Tip3ds`).
  3. Prueba: `bash tools/ctr_test/test.sh` (nueva) y `rom_place_test`.
  - **Por confirmar en su consola:** la descarga, un juego sin cifrar, uno con actualización, HOME y volver, cerrar con X, y que un `.nro` de 3ds-nx siga abriendo. De la 5.3: un juego de GameCube, uno de Wii y uno de Wii U.
  - Los cifrados piden archivos de su 3DS en `3ds-nx/keys` (Toronja deja ahí el script `3ds-nx/3ds-nx-keys.gm9` para GodMode9).
  - **Siguiente:** arreglar lo que encuentre al probar 5.3 y 5.4. GameBanana sigue esperando el permiso de red.
- **Ronda 135 — hecha** (Prisma HOME 5.3, build 199, compiló bien; pedido directo del dueño, 2026-12-30). Solo menú (un reinicio). **Sin probar en su consola.** Confirmó que con la 5.2.1 los juegos de DS ya abren.
  1. **GameCube, Wii y Wii U con Cachalote** (Olmectron/cachalote, EUPL-1.2, 0.1.2; reemplaza a Dolphin por defecto). Páginas 17, 24 y 25 (`retro::isDiscPage`); carpetas `roms/gamecube`, `roms/wii` y `roms/wiiu`, y también lo que haya en `cachalote/games` (ahí se separa por lo que trae dentro, `romplace::discOf`).
     - **Nunca va en el ZIP:** `wantedCore("cachalote")` lo descarga de la página de su autor. `AppFetch::Release` pregunta por la última versión (el archivo que termina en `-switch.zip`, con su huella) y, si GitHub no contesta, usa la 0.1.2 fija. Se actualiza con las Actualizaciones de Homebrew (`kPacked`).
     - Se abre con el juego como argumento, igual que RetroArch. Uno de Wii U pasa por `cachalote.nro` y este abre `cachalote/wiiu/cachalote-u.nro`: la cadena de `loader.nro` lo permite, **sin confirmar en consola**.
     - **HOME lo deja en pausa** (`homebrewStaysOpen`): no tiene puntos de guardado y cerrarlo perdería el avance.
     - `retro::tellCachalote` agrega las carpetas de `roms/` a `cachalote/folders.txt`: sin eso no encuentra el segundo disco.
     - Una sola tarjeta por juego de dos discos; juegos en partes (`.part0`, `.wbf1`) y carpetas de Wii U (`code`, `content`). Los de varias piezas no se ofrecen para Enviar.
  2. LocalSend reconoce estos juegos por dentro y los pone en su carpeta. Carátulas: tres listas nuevas de libretro. El reporte lleva `cachalote/`.
  3. Pruebas: `bash tools/disc_test/test.sh` (nueva) y `rom_place_test`.
  - **Por confirmar en su consola:** la descarga, un juego de cada consola, HOME y volver, y el cierre con X.
  - **Ideas, sin aprobar:** el GamePad de Wii U en el celular (Cachalote ya manda esa pantalla a otra Switch, 640 x 480 y unos 20 por segundo; habría que modificarlo o proponérselo a su autor). App propia para Samsung y LG: lo está pensando; la página de la segunda pantalla ya debería servir en su navegador, sin probar en una TV real. Sonido en la segunda pantalla.
  - GameBanana: lo dejó para después; `gamebanana.com` seguía bloqueado (403).
- **Ronda 134 — hecha** (Prisma HOME 5.2.1, build 198, compiló bien; reporte del dueño, 2026-12-30: con la 5.2 abrir un juego de DS regresaba al menú). Solo Prisma DS (un reinicio). **Sin probar en su consola.**
  1. **La causa, comprobada:** `ShaderCodeHeap` (`Gfx.cpp`) tenía lugar para 64 sombreadores. En la resolución original son 58; al pasar a x2 (lo automático en portátil) se cargan 32 más, y el programa se cerraba en el primer cuadro del juego. Ahora caben 256 (`ShaderPlaces`). Las imágenes grandes también le quitaban unos 10 MB a las texturas de los juegos: `TextureHeap` subió de 120 a 132 MB.
  2. **Por qué la prueba no lo vio:** `tools/ds_test/gpu` usaba un repartidor de memoria de mentira. Ahora usa el real, con los tamaños leídos de `Gfx.cpp`: con la 5.2 falla en el mismo punto y con la 5.2.1 pasa entera.
  3. **Un seguro** (`TryFiner`, `FinerWorks` en `Prisma.cpp`; `ds/3d.txt`): antes de usar x2 o x3 por primera vez se anota, y se borra a los 3 s de ir bien. Si el programa se cerró ahí, la siguiente vez usa una menos sola, y el menú lo dice en Imagen. Se olvida al cambiar la Resolución 3D a mano o con una versión nueva. Prueba: `bash tools/ds_test/finer.sh <melonDS con el parche>`.
  - **Por confirmar en su consola:** que los juegos de DS abran y que x2 y x3 vayan fluidos. En `ds/log.txt`: `3D: going to x2`, `3D x2 …` y `3D: x2 goes on well`. Si dice `the program closed at x…`, hay otra falla en la GPU: pedirle el reporte.
- **Ronda 133 — hecha** (Prisma HOME 5.2, build 197, compiló bien; pedido del dueño, 2026-12-31; de la 5.1 dijo que las mejoras funcionan, pero que faltaban juegos y las de 720p en portátil). Menú y Prisma DS (un reinicio). **Sin probar en su consola.**
  1. **Mods** (menú + › Mods, juegos de Switch): `CardsMods.cpp` y `core/GameMods` (sin nada de la consola). Lee `sdmc:/mods/<juego>/<mod>/`; reconoce la carpeta del juego por su ID, por su nombre (aquí o en inglés) o por lo que trae dentro. Acepta `atmosphere/…`, `contents/<ID>/…`, `exefs_patches/…`, `romfs/` y `exefs/` sueltos, con carpetas de más alrededor, y `.zip` (se descomprime al lado la primera vez; límite de `ZipReader`: 256 MB por archivo, 512 MB en total).
     - Lo copiado se anota **antes** de copiar en `config/OmniLaunch/mods/<ID>.txt` (`H` = a medias, `M` = completo). Al desactivar se quita solo eso y las carpetas vacías; un archivo que cambió de tamaño ya no es del mod y se queda. Una copia cortada se deshace al entrar a Mods o al abrir el juego (`mods::mend`).
     - Nunca escribe encima de un archivo puesto a mano. Dos mods que cambian lo mismo: pregunta y cambia uno por otro. Solo con el juego cerrado. Nada de `kip_patches`, `package3` ni otros juegos.
     - Prueba: `bash tools/mods_test/test.sh`. Log: `[mods] …`.
  2. **Más mejoras gráficas:** 176 paquetes para 173 juegos (`romfs/data/patches.tsv`, de ChanseyIsTheBest/NX-IPS-romfs-compilation, MIT; se rehace con `tools/make_patch_index.py`), 87 juegos que no estaban en la otra lista y 39 con 720p en portátil. Se escriben como `atmosphere/exefs_patches/prisma-<ID>/<BUILD>.ips`. **L al abrir no los apaga** (no son trucos): se quitan en la misma ventana. Si ya hay otro parche del mismo juego, avisa. La versión de cada juego también se busca en `switch-cheats-db`. Las opciones «Default… 100 % (720p)» estaban escondidas como si fueran la original: ya salen.
     - El autor los ajustó para consolas nuevas o con Boost: pueden ir lentos sin él.
  3. **Prisma DS, resolución:** los shaders 3D de melonDS 1.0 (x2 y x3) pasados al port de la Switch (`GPU3D_Comp.glsl`, `GPU3D_Deko`, `GPU2D_Deko`). Menú › Imagen › Resolución 3D: Automática (x2 en portátil, x3 en la TV, baja sola si va lento), Original, x2, x3. Los juegos con 3D en las dos pantallas a la vez siguen en la original (parpadeaban). Con más de x1 en portátil sube la GPU a 460.8 MHz mientras se juega y la regresa al pausar o salir. Log: `3D x…` en `ds/log.txt`.
  4. **Prisma DS, menú nuevo** (`PrismaMenu.{h,cpp}`, reemplaza el de melonDS y `SettingsDialog`): lista a la izquierda, contenido a la derecha, táctil, partidas rápidas con imagen (`ds/states/*.img`), y Y mantenido para ver el juego.
  5. **R3** recorre las vistas elegidas en Pantallas (`StickViews`): lado a lado, grande arriba, grande táctil, solo arriba, solo táctil.
  6. Pruebas de DS (con una copia de melonDS con el parche): `tools/ds_test/gpu/test.sh` (dibuja escenas 3D en la PC y las compara) y `tools/ds_test/menu/test.sh` (el menú, con imágenes).
  - **Por confirmar en su consola:** que x2 y x3 vayan fluidos (es lo más incierto: nada de la GPU se probó en una Switch), el menú nuevo, un paquete de 720p y un mod.
  - Preguntarle qué juegos siguen sin mejoras (nombres).
- **Ronda 132 — hecha** (Prisma HOME 5.1, build 195, compiló bien; 2026-12-30). Solo menú (un reinicio). **Sin probar en su consola.**
  1. **Menú + › Mejoras gráficas** en los juegos de Switch (`CardsTweaks.cpp`; la lógica, sin nada de la consola, en `core/Tweaks`). De ChanseyIsTheBest/NX-60FPS-RES-GFX-Cheats (531 juegos): se descarga de su página, nunca viaja en el ZIP (no tiene licencia). Se guarda un día en `config/OmniLaunch/tweaks/`.
  2. **Qué escribe:** `atmosphere/contents/<id>/cheats/<build>.txt`, solo lo elegido, con nombres que empiezan con `Prisma: `. Lo demás del archivo es del dueño y no se toca. Atmosphère lo lee al abrir el juego. `toggles.txt` solo si ya existe o si los trucos arrancan apagados (`dmnt_cheats_enabled_by_default`).
  3. **Grupos:** los nombres de la lista son libres. `kKinds` los agrupa (FPS, resolución, sombras…) y lo que no reconoce va en «Otras» con su nombre original. Dos que escriben en el mismo lugar valores distintos no pueden quedar juntas (`conflict`): se suelta la anterior y se avisa. Las que dicen «Default» no salen: son «Original».
  4. **La versión del juego:** con el juego abierto la da `ldr:dmnt` (y se recuerda en `versions.txt`); si no, el número de versión contra `GAMES.md`, que trae 825 de 927. Si no se sabe, pide abrir el juego una vez. Si se equivocara, Atmosphère simplemente no usa el archivo.
  5. **Al actualizar un juego** hay que entrar una vez a Mejoras gráficas: ahí se pasan solas a la versión nueva, si las tiene.
  6. La primera vez avisa: no usarlas en línea, L al abrir inicia sin ellas, y Boost si va lento.
  7. Prueba: `bash tools/tweaks_test/test.sh <copia de la lista>` (toda la lista, con las reglas de lectura de Atmosphère, y la ventana dibujada). Log: `[tweaks] …`.
  - **Por confirmar en su consola:** que un juego abra con 60 FPS, que reconozca la versión con el juego abierto (`build=` en el log), y que L al abrir los apague.
  - Ideas (no aprobadas): recordar un nivel de Boost por juego junto a sus mejoras.
- **Ronda 131 — hecha** (Prisma HOME 5.0.1, build 193, compiló bien; 2026-12-30). Solo menú (un reinicio). **Sin probar en su consola.** En la del dueño no cambia nada: ya tiene Xenosphere y Vista.
  1. **Una sola pregunta** (`askPrepareVita`, `CardsVitaSetup.cpp`): primero revisa en silencio, y la ventana dice solo lo que esa consola necesita (si se reinicia, cuánto descarga, si se cierra un juego). Conserva la explicación de qué hacer si no arranca.
  2. **Orden:** Vista, luego Xenosphere, luego el reinicio (`m_vitaThenTry`, `tryXenosphere`). Si la descarga falla o se cancela, no se tocó el arranque.
  3. **Se conserva sola** al volver de la prueba (`st.trying`), y el aviso final recuerda quitarla antes de actualizar Atmosphère. Quien la probó en la 5.0 y eligió «Más tarde» no recibe nada; si abre un juego, se le pregunta y se prueba otra vez.
  4. Xenosphere se nombra solo en Ajustes › Sistema › PS Vita y cuando no se puede preparar (la dirección de su autor). También sigue en la Guía, en el módulo USB.
  5. Prueba: `bash tools/vita_setup_test/test.sh` (el camino por las ventanas: 14 casos, sin descargar nada).
  - **Por confirmar en otra consola** (sin Xenosphere, de preferencia una con emuMMC): el camino completo, antes de compartir el paquete.
  - 3DS: el port que usa Xenosphere sigue en desarrollo; cuando salga, la misma preparación.
- **Ronda 130 — hecha** (Prisma HOME 5.0, build 192, compiló bien; 2026-12-30). Solo menú (un reinicio). **Sin probar en su consola.** No ha dicho nada de la 4.7 a la 5.0.
  1. **Preparar PS Vita** (`CardsVitaSetup.cpp`): se ofrece una vez con el primer juego si no está Vista (`cards.vitaSaid`, bit 1), al abrir un juego, y en Ajustes › Sistema › PS Vita. Orden: Xenosphere, luego Vista (`vista.nro` de la RC13, 54 MB, con su huella fija; después Vista se actualiza sola).
  2. **Xenosphere** (`core/Xenosphere`, sin nada de dibujo): se descarga de la página de su autor, no viaja en el ZIP. Solo sobre un Atmosphère **oficial byte por byte** y solo el de esa misma versión, también byte por byte (`kBuilds`, de 1.9.1 a 1.12.2). Un paquete que lo modifica, o una entrada con `kernel=` o `kip1=`, se rechaza y se explica.
     - `atmosphere/package3` nunca se toca. El nuevo queda como `package3-prisma-vita-<huella>`; se prueba desde una **copia de la entrada de Hekate en uso** (`entryInUse`, `entryLike`), así que sirve con emuMMC y con Hekate esperando en su menú. Archivo: `bootloader/ini/zz-prisma-vita.ini`. Al conservar cambia una sola línea de `hekate_ipl.ini`.
     - **Cómo sabe el arranque que es la prueba:** la entrada de prueba lleva `usb3force` al revés de como estaba, y `splGetConfig(65010)` lo dice. Leído en el código de Hekate y de Atmosphère, sin confirmar en consola.
     - **Al actualizar Atmosphère hay que quitarlo antes.** Si no, la consola sigue arrancando con el package3 anterior y puede no arrancar: se resuelve en Hekate › More configs › «ATMOSPHERE ORIGINAL (RESPALDO)». Si arranca, `look()` lo detecta y lo quita.
     - **1.12.3 no está incluida:** su autor no la había probado en consola, Vista pide hasta 1.12.2 y no se pudo bajar el paquete oficial para sacar su huella. Para agregar versiones: `tools/xenosphere_test/numbers.py`. Su autor a veces rehace sus ZIP en el mismo lugar: entonces la huella no coincide, Prisma no lo usa y hay que poner la nueva.
     - En la consola del dueño lo detecta (su `package3` con el módulo USB, comprobado con el mismo archivo rehecho en la PC) y **no ofrece ni cambia nada**.
     - Quien reciba Xenosphere así todavía no puede instalar el módulo USB: `CardsUsbModule` mira `atmosphere/package3`. Pendiente chico.
  3. **Vista sin ícono** (`openVistaOverGame`): se abre como cualquier homebrew, en el lugar de un juego, sin parches de firma. No se le puede decir qué juego abrir, así que abre su menú (o su lista, para instalar). Leído en el código de la RC13; **por confirmar**.
  4. **HOME cierra la Galería** (lo pidió), igual que el gesto: también cancela un envío en curso.
  5. **La imagen de perfil es solo de Prisma:** preguntó qué sentido tendría cambiarla en la consola; se queda así. No volver a preguntar.
  6. El reporte lleva `xenosphere/state.txt` y los registros de Vista (`vista/`). Falta el de Prisma TV. Log: `[xeno] …`.
  7. Prueba: `bash tools/xenosphere_test/test.sh <carpeta de numbers.py> [package3 con el módulo USB]` (todo el camino, con los archivos reales de cada versión).
  - **Por confirmar en su consola:** que un juego de PS Vita abra igual que antes, que Ajustes › Sistema › PS Vita diga que está listo, y HOME en la Galería. **En otra consola** (sin Xenosphere, de preferencia una con emuMMC): la prueba completa. Hacerla antes de compartir el paquete.
- **Ronda 129 — hecha** (Prisma HOME 4.9, build 191, compiló bien; tercera parte de la lista del dueño, 2026-12-30). Solo menú (un reinicio). **Sin probar en su consola.** No ha dicho nada de la 4.7 ni de la 4.8.
  1. **Fila de abajo** (`CardsDock.cpp`: levantar, mover, colocar y dibujo; `CardsDockApps.cpp`: imágenes, abrir, menú y opción del menú +). Y, o el dedo quieto 0.42 s (`kHold`), levanta un ícono; abajo se abre un lugar y unas flechas bajan hacia él. A coloca, B cancela; con Y sobre uno de la fila se mueve, y X lo quita. Cinco como máximo (`kDockMost`).
     - Eligió **las dos opciones**: Ajustes y Apagado son un bloque que cambia de lado cuando un ícono lo pasa. Se guarda en `cards.dock` (id, nombre, ícono, pestaña) y `cards.dockPair` (cuántos van antes del bloque). Los accesos de antes (`panelTitle`) ya no se leen.
     - `m_panelIndex`: 0 Jugar, 1 Opciones, desde 2 los lugares de izquierda a derecha, y al final Cerrar. **No comparar con 2, 3 o 4:** usar `pinAtPlace` y `dockPair`.
     - Abrir uno de otra pestaña va primero a ella, y al volver del juego se regresa a la fila (`m_launchOrigin`).
     - En la Biblioteca, Y sigue ordenando y el dedo quieto no levanta: ahí es con menú + › Dejar abajo.
  2. **Perfil** (`CardsProfile.cpp`; fila alta `Row::hero` en `CardsSheet`): al inicio de Ajustes › Inicio, con tiempo de juego, últimos 7 días, juegos jugados y el más jugado (horas de la consola: sin ROMs ni homebrew). La sección unida de ese lugar tiene ahora la clave `profile`, no `home`.
     - La imagen es **solo de Prisma HOME**: no cambia la del usuario de la consola. Se guarda en `config/OmniLaunch/user_picture.bin` (`topUser` 101).
     - Las de la consola (`core/ConsoleFaces`) se leen al momento de sus datos `010000000000080A`, carpeta `chara`: Yaz0 con 256 x 256 RGBA. **Es lo documentado, sin confirmar en firmware 22.5.0.** Si no salen, la ventana lo dice; log: `[faces] …`. Nunca van en el repositorio, el paquete ni el reporte.
  3. Pruebas: `tools/profile_test` (nueva) y la fila en `tools/home_test`.
  - **Por confirmar en su consola:** que salgan las imágenes de la consola, que 0.42 s sea cómodo y no estorbe al mover la fila, y la fluidez al levantar un ícono.
- **Ronda 128 — hecha** (Prisma HOME 4.8, build 190, compiló bien; segunda parte de la lista del dueño, 2026-12-30). Solo menú (un reinicio). **Sin probar en su consola.** No ha dicho nada de la 4.7.
  1. **Gestos** (`nxui/core/EdgeSwipe.hpp`: cuál es un gesto, sin nada de la Switch; `CardsSwipe.cpp`: cómo se ve y qué hace). `Input::update` retiene el dedo que empieza a 26 px de una orilla hasta saber qué es: hacia adentro es el gesto y nadie más lo ve; un toque, un deslizamiento a lo largo o quedarse quieto (0.20 s) se entrega desde su inicio.
     - **Desde un lado:** `Input` presiona B (`setBackAs`; en el teclado es X, porque B borra una letra). Una gota con flecha, azul cuando soltar ya regresa. En la fila del inicio está apagado: ahí el dedo mueve los juegos.
     - **Desde abajo:** `finishSwipeHome` cierra **todo** lo abierto de una vez (el botón HOME cierra una cosa por pulsación) y no vuelve a abrir el juego en pausa. Lo abierto es una imagen (`OFF_SETTINGS`) que se encoge sobre el inicio real (`drawHomeFront`); `drawTopmost` es lo que siempre va encima. Una ventana nueva que se abra sobre el inicio debe agregarse en `finishSwipeHome` y `onBareHome`, y en `drawSwipeHome` si se desvanece al dibujarse (`motion::step`).
     - Apagados en: bloqueo, tour, tarjetas de primera vez, prueba de mandos, encuadrar imagen, mover pestañas, descargas y eliminar.
  2. **Listas con `TouchScroll`:** Actividad, Actualizaciones, Noticias (las dos columnas), Enviar, menú + y las ventanas chicas de `CardsSheet` (ya se dibujan por píxeles, como Ajustes: `followRows`). La Guía mueve sus páginas con el dedo. **Mandos e Instalar no tienen lista** (todo cabe): ahí se corrigió que deslizar contaba como presionar. Para un toque usar `Input::tapped()`, no `touchUp()`.
  3. Pruebas: `tools/touch_test` (nueva) y casos con el dedo en `settings_test`, `guide_test`, `activity_test`, `menu_test` y `send_test`. Noticias y Actualizaciones no tienen prueba con dibujo.
  - **Por confirmar en su consola:** la fluidez al encoger la pantalla, que 26 px de orilla sean cómodos (`kZone`), y que no se active solo al mover la fila o un deslizador.
- **Ronda 127 — hecha** (Prisma HOME 4.7, build 189, compiló bien; primera parte de la lista del dueño, 2026-12-30; la 4.6 «quedó bien», salvo la lista de Ajustes que se recogía). Solo menú (un reinicio). **Sin probar en su consola.**
  1. **Ajustes:** la lista de lugares ya no se recoge (no le gustó: lo de la derecha quedaba muy largo). Son doce lugares: **Bluetooth** tiene el suyo. HOME sale con una transición (`leaveSheetHome`, `CardsSheet::leaveHome`): antes cortaba con `close()`.
     Nuevo en `CardsSheet`: `setRows` (cambia las filas de una sección en su lugar), `Row::busy` (tres puntos) y `Row::badge` (cápsula, «Beta» en Amigos).
  2. **Bluetooth** (`CardsBluetooth.cpp`, prueba `tools/bluetooth_test`): interruptor, Buscar, cercanos y vinculados en la misma página. La búsqueda dura 30 s y se reinicia sola: la consola termina la suya a los pocos segundos y antes ahí acababa (**causa probable, no confirmada**, de que no apareciera nada). La consola solo entrega **audífonos y bocinas**: un teléfono nunca sale. Log: `[bt] Discovery …`.
  3. **Luz del HOME:** el último paso de un patrón dura un instante (lo dice el ejemplo de libnx), y era la bajada. Cada patrón termina ahora con un paso de más (`HomeLed.cpp`, `end`).
  4. **Almacenamiento:** lista o íconos (botón − o los dos botones de arriba, `cards.storageGrid`), se desliza con `TouchScroll` (medidas en píxeles, ya no en filas) y más aire junto al ícono de la consola.
  5. **Pestañas** (`CardsTabMove.cpp`): el hueco mide siempre lo mismo (`kGap`), las vecinas se juntan y se apartan con gelatina, flechas animadas a los lados en lugar de los textos, y sacudida cuando no se puede (Juegos dice «tiene un lugar fijo»).
  6. **Acerca de:** su nombre (Martín Armenta y x_X-Luther_X_x), créditos y la consola. Se quitaron de la vista melonDS y las Waves **por ahora** (él rehará su información para la versión final); sus licencias viajan en `switch/OmniLaunch/THIRD_PARTY_NOTICES.md`, que ahora va en el ZIP: **no quitarlo**. Sorpresa: siete veces A sobre la versión (`CardsEgg.cpp`).
     Guía, Revisar la consola y Guardar reporte pasaron a un grupo «Ayuda».
  7. **Color de selección** fijo en azul: `cards.accent` se queda en 1 al leer la configuración (el panel también lo lee).
  8. **Navegador:** usa siempre el ícono de Prisma, no el del programa.
  9. **5 GHz que una de sus consolas no ve:** lo más probable es el canal del router. Hay modelos (reportado en los japoneses) que no ven del 149 en adelante. Se le dijo que ponga del 36 al 48; la ventana de Wi-Fi lo dice si no encuentra ninguna de 5 GHz. **Falta que confirme.**
  - **Por confirmar en su consola:** todo; sobre todo que aparezcan sus audífonos o bocina, la luz del HOME y el movimiento de las pestañas.
- **Ronda 126 — hecha** (Prisma HOME 4.6, build 187, compiló bien; lista del dueño, 2026-12-29; la 4.5 «me gustó como quedó»). Cambian menú, overlay y daemon: reiniciar, y quizá una segunda vez para el panel. **Sin probar en su consola.**
  1. **Mover pestañas** (`CardsTabMove.cpp`): sin cápsula (no le gustó: no era del estilo de la app). El nombre levantado lleva su raya blanca; las demás se apartan con un resorte que no se pasa (`spring`), cada una en su lugar (`tabSeat`). También con el joystick y los botones de dirección; A coloca. Prueba: `tools/home_test`.
  2. **Wi-Fi** es un lugar aparte en Ajustes (`arrangeSettings`: once lugares; Conexiones quedó con Bluetooth y dispositivos).
  3. **La lista de Ajustes se recoge** al entrar en una sección: 76 px, solo íconos (`CardsSheet`: `updateSide`, `sideW`, `pageX`, `pageW`). Las páginas con dibujo propio (`Section::panel`) reciben su lugar en `panelArea()`, que **cambia de ancho mientras se mueve**: no guardar medidas de un cuadro a otro. Espera si hay un dedo en la pantalla. Prueba: `tools/settings_test`.
  4. **Almacenamiento externo:** aviso al conectarlo, en el HOME (`watchUsbDrive`, `CardsUsbGames.cpp`) y dentro de un juego (overlay). **Expulsar** en el panel HOME, en una fila propia que solo sale con una unidad conectada (`HomeTile::Eject`, `DriveWatch` en `overlay/src/main.cpp`). Usa los mismos archivos que el menú: lee `cart_install/drive.txt`, escribe `0 0 4` en `request.txt` y espera `eject.txt` (45 s). No expulsa con una copia en curso ni con el juego abierto desde esa unidad. El daemon ahora revisa las unidades también con un juego delante (`noteDrive`).
     También con X sobre Externo en Ajustes › Almacenamiento.
  5. **Limpieza:** unas 1100 líneas de la HOME clásica: opciones que nadie leía en `Config`, carpetas, widgets, cuadrícula y el dibujo de sus íconos (`GlossyIcon`, `SidebarAnimation`, `WidgetStore`, `FolderStore`, `AppLayoutMode`; `IconStreamer` quedó solo como decodificador). Al guardar, esas opciones desaparecen de `config.json`.
     Quedan, a propósito: `customBgmEnabled` (lo usa el modo seguro), `OverlayDialog.cpp` y `cart_install.cpp` (grandes).
  - **Por confirmar en su consola:** la fluidez de la lista al recogerse y de las pestañas; el aviso en el HOME y dentro de un juego; expulsar desde el panel, con y sin juego.
  - **Sin respuesta:** si quita la barra de volumen de la app de Música, y para qué son los «iconos tour».
- **Ronda 125 — hecha** (Prisma HOME 4.5, build 186, compiló bien; lista del dueño, 2026-12-29; el tour le gustó). Solo menú (un reinicio). Le gustó.
  1. **Almacenamiento** (`CardsStorage.cpp`): ya no es una ventana, es la página de Ajustes (`Section::panel`). Memoria interna, micro SD y Externo arriba (Externo abre la pantalla de siempre: expulsar, formatear); listas de Juegos, ROMs, Homebrew y Capturas. Y marca, X todos, A opciones, izquierda y derecha cambian de lista.
     Mover varios: `m_moveQueue`, de uno en uno con el daemon (se pierde si se cierra el menú). Eliminar varios: juegos con `m_deleteQueue` (se detiene si uno falla); archivos con `FileSweep`. Un homebrew borra su carpeta solo si es de `switch/`, no está protegida y no la comparte con otro.
     Prueba: `bash tools/storage_test/test.sh` (borra archivos de verdad en una carpeta aparte).
  2. **Cambios de lugar:** Instalar cartuchos, Módulo USB y USB 3.0 en Sistema (Cartuchos y USB); Al conectar a una computadora en Conexiones, con ícono nuevo (`cards/link.png`).
  3. **Sonido:** un solo volumen (`musicVolume`, la música del menú) y «Silenciar la música del menú» (`musicEnabled` al revés; ya no corta la canción del dueño). El volumen de los sonidos (`sfxVolume`) se quedó como estaba, sin control. El menú siempre repite su lista. Solo usa canciones de `Musica de fondo`; se quitó «Agregar a la música del menú» de la app.
     El reproductor conserva su propia barra de volumen: el dueño dijo que «sigue al volumen del sistema»; no se tocó, preguntarle si la quiere fuera.
  4. **Quitado de Ajustes, con su valor fijo:** transparencia, animaciones, vista de los juegos (íconos; el código de las otras sigue: `rowView` es `constexpr`), abrir DS con, ícono de usuario (se respeta el que hubiera), resplandor (verde), música por apartado, canciones encontradas, 30 FPS, altura del visualizador (220) y estilo Puntos. Fondos azul y al azar: quien los tenía pasa a Waves o a su imagen.
  5. **Waves** (antes «Olas de PS3»; así se les dice al dueño): también en el reproductor (`musicScene` 2; se borraron Ondas de neón, Disco de luz y los colores de la portada), en la pantalla del reproductor (`musicScreen` 3) y en la de bloqueo (`lockGround`: 0 el mismo del menú, 1 Waves, 2 fondos de los juegos). Oscurecer y Movimiento solo valen con «Arte de fondo de cada juego».
  6. **Mover pestañas en el inicio** (`CardsTabMove.cpp`): ZL + ZR levanta la abierta y baja la pantalla (`Renderer::setBaseShift`), ZL o ZR la mueve, los dos la colocan. Un botón solo espera 0.07 s al otro; si llega hasta 0.30 s después, se deshace lo que hizo el primero. Juegos sigue siempre primero. Prueba: `tools/home_test`.
  - **Por confirmar en su consola:** todo; sobre todo mover y eliminar varios, que ZL + ZR no estorbe al cambiar de pestaña, y la fluidez de las Waves en el reproductor.
  - Tiene en su Escritorio una carpeta «iconos tour» (`ajustes`, `menu`, `sistema`, `tour`): no ha dicho para qué es.
- **Ronda 124 — hecha** (Prisma HOME 4.4, build 185, compiló bien; pedido y reporte del dueño, 2026-12-28; la 4.3 «quedó muy bien»). Menú y Prisma DS (un reinicio). **Sin probar en su consola.** Notó una falla en una animación: la dirá después.
  1. **Los juegos de DS se cerraban al abrir** (4 de 4 en su reporte, 2359-0001, a los 2 s). En `Gfx.cpp` de melonDS un cuadro que empieza esperando la imagen del juego no activaba los sombreadores; solo estaban si un cuadro anterior dibujó algo. Lo único que se dibujaba antes era el aviso de RetroAchievements sin cuenta («game load failed»): con «Sin avisos de logros» no se dibuja nada y la GPU se detiene. Corregido en `IssueDrawCall`, y sin cuenta ya no sale ese aviso.
     La falla está comprobada en la PC (`tools/ds_test/view.sh`, `first.cpp`: falla con el código anterior) y el punto exacto del cierre, en el programa de la 4.2 (la cola que dibuja la interfaz). **Es deducción** que tuviera apagados los avisos: su ajuste no viene en el reporte. Log nuevo: `3 frames on the screen` y `120 frames…`.
     Los símbolos de Prisma DS se guardan en el artefacto `prisma-ds-symbols` (binario `prisma-ds.elf`) para `symbolize.yml`.
  2. **Fondo de olas blanco**: en sus capturas (16:05 a 16:11) el resplandor calculaba un `exp()` entre 2^-126 y 2^-149, donde la GPU de la consola se equivoca (**deducido**, no medido). También de 07:46 a 07:57. `ps3_back_fsh.glsl`: `fall()` limita el exponente; en la PC la imagen no cambia. Puede ser la causa verdadera de la «mitad rosa» de la 4.1. Si vuelve, calcular el fondo de 64 x 32 en la CPU.
  3. **Íconos de Sistema y Multimedia** llenan la tarjeta (`customIcon` en `tileCard`); los de un paquete de íconos siguen con aire alrededor.
  4. **Avisos de la primera vez** al centro y más grandes; solo se cierran con Entendido o Ver más (ni B, ni HOME, ni tocar fuera).
  5. **NES (página 22, fceumm) y Game Boy con Color (23, gambatte)**: `RetroSystems`, `RomPlace`, `PrismaFolder`, portadas (`make_rom_art_index.py`, 3 listas nuevas), tour y Guía. Una pestaña nueva entra después de la que le toca (`CardsPrefs::normalize`), aunque el dueño haya cambiado el orden. NES también con Jugar con amigos.
     Confirmado en el sitio de libretro (2026-12-28): `fceumm`, `gambatte`, `mame2003_plus` y `desmume` están.
  - **Por confirmar en su consola:** DS, el fondo entre 16:03 y 16:14, y la descarga de fceumm y gambatte.
- **Ronda 123 — hecha** (Prisma HOME 4.3, build 184, compiló bien; pedido del dueño, 2026-12-28). Solo menú (un reinicio). **Sin probar en su consola.**
  1. **Regla nueva del dueño: que la app no se atore sin avisar antes.** Antes de cada acción, revisar lo que necesita y decir qué falta y cómo resolverlo.
  2. **Emuladores al abrir una ROM** (`offerEmulator`, `emulatorArrived` en `CardsHomeNet.cpp`; `retro::wantedCore`): avisa sin internet o sin espacio, descarga con avance y abre el juego. `AppFetch` acepta `.zip`. El tour ya no descarga nada (quitados `TourJob` y `cards.tourCores`); el navegador se baja desde su tarjeta.
     Log: `[fetch] …`. **Por confirmar:** `mame2003_plus` y `desmume` (para `.7z` de DS) en el sitio de libretro.
  3. **Revisión** (`core/SystemCheck`, prueba `tools/check_test`): Atmosphère contra firmware (tabla `kReleased`: **agregar cada versión nueva**), paquete, espacio, sys-patch (`420000000000000B` con `boot2.flag`) y claves. Sale en el tour solo si algo falta, y en Ajustes › Sistema › Revisar la consola. Instalar un cartucho avisa antes si faltan claves o parches.
  4. **Tour:** textos revisados con ChatGPT y corregidos con el código; pasos nuevos `Native` (PS Vita y 3DS; la app de 3DS es **3ds-nx**, crea un `.nro` que va en `roms/Nintendo 3DS`) y `Ports` (GameCube, PS2, Wii, Wii U, Xbox 360, con Mover a pestaña y Boost). La Guía tiene páginas nuevas en ROMs y PS Vita.
  5. **Íconos** (`tools/make_prisma_icons.py`, dibujo propio): vidrio azul marino con el símbolo de violeta a azul. **No le gustan** el 3D, los emojis, los colores de caramelo ni los tonos sucios (mezclados con negro). En Ajustes y el menú +, línea blanca con puntas redondas.
     **Consolas y logos** (`tools/make_console_art.py <su carpeta Imagenes> romfs/icons`): de su ZIP. `consoles/*.png` son cuadradas de 256 y salen en las ROMs sin portada; `cards/tour/` lleva las chicas aparte (las texturas no tienen mipmaps).
  6. Se dice **«almacenamiento externo»**, nunca «disco» (salvo «Disco de luz»). En el menú +, una opción larga ocupa toda la fila (`layoutCardOptions`).
  - Pruebas: `tour_test`, `guide_test`, `menu_test`, `check_test`. Los avisos `!! cut` dicen qué texto no cabe.
  - **Por confirmar en su consola:** la descarga de un emulador desde una ROM (y que abra solo), Revisar la consola, el tour completo con Probar la bienvenida y su fluidez, y los íconos nuevos.
- **Ronda 122 — hecha** (Prisma HOME 4.2, build 183, compiló bien; pedido del dueño, 2026-12-28; incluye la 120, PS Vita). Cambian menú, overlay, Prisma DS y Prisma TV. **Sin probar en su consola.** Le gustaron la Guía y el tour; mandará correcciones del tour en otra ronda.
  1. **PS Vita** (`core/VitaGames`, `cards/CardsVita.cpp`; prueba `tools/vita_test`): tarjetas de lo instalado (`vista/vita/ux0/app/<ID>`, con `eboot.bin`) y de lo que espera en `vista/install` (dos niveles de carpetas).
     - Vista arranca desde su propio ícono instalado (`0x055043A4E7895000`, o uno de sphaira llamado «Vista»). `aim()` escribe `vista/forwarders/<ícono>.cfg` con `-r <ID>`; `.prisma_game` dice cuál quedó. Con Vista cerrado, `restoreVista()` lo regresa a su menú.
     - **Instalar no es automático:** la versión publicada (RC13) no acepta `--install` desde su ícono. Se deja `home_library.txt` y Vista abre en su Biblioteca; ahí se pulsa Instalar. El código posterior (2026-12-20, sin publicar) sí recibe argumentos del `.cfg`: revisar cuando salga, con cuidado de que no instale dos veces.
     - El original no se borra solo: Vista lo pregunta al terminar. Si quedó, menú + › Eliminar el archivo original (comprueba antes que el juego esté instalado).
     - Falta: actualizaciones y DLC sin tarjeta propia; `.7z` y `.vci` sin ícono; Xenosphere no se detecta (lo dice Vista).
  2. **Pestaña al volver (PS2, N64):** dos causas, leídas en el código. Al arrancar no se sabía de las pestañas que solo tienen juegos movidos; y desde la 4.1 los programas ya están en la fila antes que los juegos, y el primero se tomaba por el elegido (`m_listSeen`).
  3. **Olas:** su estado se guarda con la imagen de salida (`wave_state.bin`) y esperan mientras ella se ve; un cuadro lento ya no se compensa. **Fondo al encender:** oscuro hasta saber cuál va.
  4. **Panel:** Wi-Fi de 30 px; Suspender pide confirmar (4 s, B o moverse lo cancela).
  5. **5 GHz:** la consola no permite elegir banda. `wifi::otherBand` busca la otra red del router por su nombre; con el mismo nombre en las dos, solo lo explica.
  6. **DS:** el sonido se calla si el programa estuvo detenido, y vuelve a los 0.3 s si sigue (`Awake` en `main.cpp` del parche).
  7. **Prisma TV:** abre con `last_channel.json` antes de leer la lista (`openLast`, `adopt`); la sesión de Pluto en su propio hilo (antes detenía la pantalla); una pausa que no pidió el dueño se quita sola; reintenta siempre; baja de calidad con red débil. − menú, + pausa. En la PC abre y reproduce en 0.2 s con canales locales; Pluto no se pudo probar (sin acceso).
     Para probarla en la PC: aplicar el parche, quitar `brls::isSteamDeck()`, `cmake -DPLATFORM_DESKTOP=ON -DUSE_SDL2=ON -DM3U8_URL=<lista local>` y abrirla en Xvfb con `ao=null` en `config/tsvitch/mpv.conf`.
  - **Pendiente chico:** el reporte no lleva el registro de Prisma TV (`config/PrismaTV/log.txt`, quitarle las direcciones: llevan la sesión) (los de Vista ya van desde la 130). Agregarlo en `core/Report.cpp`.
  - **Por confirmar en su consola:** todo; sobre todo Vista desde la tarjeta, la pestaña de PS2 y N64, y Prisma TV con Pluto. Si la TV se cierra, pedir el reporte.
- **Ronda 121 — hecha** (Prisma HOME 4.1, build 182, compiló bien; pedido del dueño, 2026-12-27). Cambian menú, overlay y share: reiniciar, y quizá una segunda vez para el panel. Para enviar entre consolas, **las dos en 4.1**. **Sin probar en su consola.**
  1. **Guía** (`CardsGuide.cpp`, `romfs/notes/guia.json`): `SystemTile::Guide` en la pestaña Sistema y fila en Ajustes › Sistema. Once temas y «Repetir el tour» (`repeatTour`, sobre su consola real, no es la prueba). Página con `rows`: una tabla. `openGuide("tema", página)` abre directo.
  2. **Tarjetas de primera vez** (`CardsFirstTime.cpp`): `cards.tips`, un bit por tarjeta; -1 = no se muestran (quien ya usaba Prisma). El tour lo pone en 0 al terminar. `tipNow()` mira qué hay enfrente: no hay llamadas repartidas por el menú.
  3. **Tour:** menú + y HOME de ejemplo fieles a los reales, cuatro formas de agregar juegos (con Otra Switch), paneles de Prisma con muestra y posición de las notificaciones (izquierda y derecha la cambian). El panel ya no se pregunta; «Reiniciar y empezar» sale solo si el overlay aún no corre (`overlayRunning`).
  4. **Panel:** Wi-Fi con nombre y banda (`NetWatch`, solo con el panel abierto). `cards.noticesTop`: todas las notificaciones desde la isla de arriba; también lo lee el overlay (Ajustes › Notificaciones).
  5. **Quitado** «Mi otra Switch» (registrar con código), en el menú y en `share`.
  6. **Fila:** los programas se guardan en `config/OmniLaunch/program_list.json`, para que los ports movidos estén desde el primer cuadro. Mover a otra pestaña los pone al frente (`noteOpened`).
  7. **Manchas rosas:** causa **más probable**, un buffer del brillo de las olas con basura o valores fuera de rango. Ahora se limpia y es de 0 a 1 (`kGlareGain`). **Onda de música congelada:** `spectrum()` da silencio si el mezclador se detiene más de 400 ms; deja `[audio] the wave stops/goes on` en el registro. La imagen de ese error que ofreció no llegó.
  - Los textos del tour, la Guía y Ajustes: tono de app profesional (sustantivos e infinitivos, sin preguntas ni frases coloquiales). Es regla para todo texto nuevo.
  - La letra de la consola es **DejaVu Sans**: las pruebas con dibujo deben definir `PADS_FONT` con ella (es más ancha).
  - Pruebas: `tools/guide_test`, `tools/tour_test`, `tools/overlay_test`, `tools/share_test.sh`, `tools/share_e2e`.
  - **Por confirmar en su consola:** que no vuelva lo rosa; la onda de música; ports en la fila y su orden al volver; Wi-Fi y banda en el panel; notificaciones desde la isla; enviar un juego sin registrar; Guía y tarjetas (con «Probar la bienvenida»). Si todo va bien, crear **un paquete nuevo** para compartir.
  - Prisma TV: la lista M3U propia (B › + › «M3U8 URL») no está en la Guía hasta que él la pruebe.
- **Ronda 119 — hecha** (Prisma HOME 4.0, build 181, compiló bien; pedido del dueño, 2026-12-27). Solo menú (un reinicio). **Sin probar en su consola.** Confirmó que en la 3.9 las descargas de emuladores funcionaron y que creó el paquete.
  Las 23 pantallas del primer guion le parecieron demasiadas: de ahí el tour corto, y las tarjetas y la Guía de la 121.
  1. **Tour** (`CardsTour.cpp`: qué pasa; `CardsTourScenes.cpp`: cómo se ve; `CardsTourSystem.cpp`: descargas y panel): pantalla completa sobre el fondo del HOME. Hola, Internet, Así se usa (un HOME de ejemplo que responde a los botones: `pumpLesson`), Pon tus juegos, Emuladores, Y hay más, Panel, Todo listo. `planTour()` quita lo que esa consola no necesita y agrega «Algo antes de seguir» si faltan archivos o espacio.
     Mientras el tour cubre (`tourCovers()`), `onRender` no dibuja el HOME.
  2. **El HOME se arma solo** (`pumpBuild`, `buildK`, `buildCard`): espera la lista y sus íconos (4 s como mucho). Si se activó el panel, se arma después de reiniciar (`cards.tourBuild`). Cualquier botón lo termina.
     `Renderer::setShift(x, y)` es nuevo: mueve todo lo que se dibuje después, con sus recortes. Se devuelve a 0 en cada cuadro.
  3. **Emuladores de fondo:** siguen al avanzar y al terminar el tour. Si se cierra el menú (un juego, apagar), continúan en otro arranque, hasta tres (`cards.tourCores`). Con reinicio pendiente, primero terminan. TikTok ya no está.
  4. **PS Vita por LocalSend** (`romplace::forVista`): `.vpk`, `.pkg` de Vita (id `PCS…`) y su licencia (`work.bin` o `.rif`, 512 bytes) van a `switch/vista/install`. Los que ya estaban en Descargas no se mueven. No instala: eso es la 120.
  5. Pruebas: `tools/tour_test` (tour completo), `tools/home_test` (`0-build.png`: el HOME armándose), `tools/rom_place_test`.
  - **Por confirmar en su consola:** Ajustes › Sistema › Probar la bienvenida; que vaya fluida, sobre todo el armado; el sonido de cada ícono; y que las descargas sigan de fondo.
- **Ronda 118 — hecha** (Prisma HOME 3.9, build 180, compiló bien; pedido del dueño, 2026-12-27). Solo menú (un reinicio). Para compartir Prisma HOME con otra persona. **Sin probar en su consola** (él la prueba antes de compartir). La 3.8 la dio por buena («muy bien»), sin detalles.
  1. **Bienvenida** (`cards/CardsTour.cpp`, su trabajo en `CardsTourSystem.cpp`): sale en una consola sin ajustes de Prisma (`!tutorialDone && whatsNewSeen == 0`). Pasos: hola, internet (abre la ventana de Wi-Fi del menú), revisión de la consola (paquete completo, espacio, llaves), emuladores y programas por descargar, panel de Prisma, listo. Recuerda el paso (`cards.tourStep`). HOME no la cierra.
     - Emuladores: el primero de cada consola en `RetroSystems`, de `buildbot.libretro.com/nightly/nintendo/switch/libnx/latest/<núcleo>_libretro_libnx.nro.zip` (unos 11 MB cada uno). Navegador y TikTok, de donde siempre. **Por confirmar en la consola:** esas descargas (desde aquí el sitio está bloqueado) y que un núcleo abra sin haber tenido RetroArch.
  2. **Paquete para compartir** (Ajustes › Sistema): baja el `OmniLaunch.zip` publicado, revisa que esté completo y le agrega `switch/OmniLaunch/look.json` (su diseño: lista cerrada en `core/SharePack.cpp`, sin claves, amigos, juegos, imágenes ni canciones) y `LEEME Prisma HOME.txt`. Queda en `Prisma HOME/Compartir`, y se puede mandar con LocalSend. No lleva Atmosphère, llaves, ROMs ni sonidos.
     `look.json` se lee una sola vez, cuando no hay `config.json`. Quien lo instala recibe las actualizaciones de este repositorio.
  3. **Probar la bienvenida** (Ajustes › Sistema): el menú se reinicia con ajustes aparte (`ensayo.json`; marca `ensayo.txt`), sin tocar los suyos. Finge que falta todo, descarga de verdad y borra lo descargado; el panel no se instala. Termina en Ajustes, al final de la bienvenida, al reiniciar la consola o en modo seguro.
  4. Prueba: `bash tools/tour_test/test.sh <OmniLaunch.zip>` (pantallas, paquete y ajustes que no se mezclan).
- **Ronda 117 — hecha** (Prisma HOME 3.8, build 179, compiló bien; pedido del dueño, 2026-12-27). Menú y Prisma DS (un reinicio) y el canal de la Roku (`build_version` 6).
  1. **Los juegos de DS empiezan desde el principio** (antes seguían donde se quedaron). Ajuste "Al abrir un juego" (`Config::StartMode`: 0 principio, 1 seguir, 2 preguntar). Al empezar de cero avisa, y el menú (ZL + ZR) trae "Donde me quedé" mientras el juego no haya guardado algo más nuevo. Se sigue guardando al salir, salvo que salga antes de un minuto sin haber vuelto: así no se pierde el punto anterior.
  2. **ROMs por LocalSend a su sistema** (`cards/RomPlace.cpp`): se reconocen por dentro (.zip por los nombres que trae, .iso/.bin por su cabecera, .chd por sus notas, .pbp por su clase, .cue y .m3u con sus partes). Lo dudoso se queda en Descargas. No borra ni reemplaza. Una sola vez mueve también las que ya estaban en Descargas (marca: `config/OmniLaunch/roms_sorted.txt`). El aviso dice el sistema. Prueba: `tools/rom_place_test/test.sh`.
  3. **Todos los ajustes juntos en ZL + ZR:** "Ajustes" con páginas (L y R): Emulador, Pantalla, Segunda pantalla, Controles y Logros. Son los de melonDS y los de Prisma DS, sin separar. Consola, arranque y JIT se cambian con el juego abierto pero se aplican al reiniciarlo o abrirlo otra vez (`Prisma::Next`); el modo difícil, solo al abrirlo. Si se elige DSi sin sus archivos, avisa y abre como DS.
  4. **Aviso animado en la TV y la página:** pausa, consola en HOME y juego cerrado. La consola dice cómo va cada cuarto de segundo (paquete `kind 0`, último byte 16/17/18); a los 1.3 s de silencio es HOME (el sistema congela el juego sin avisar) y la conexión se conserva: al volver sigue al instante. Pruebas: `tools/ds_test/away.py` (página) y `roku_away.py` (canal en el simulador, que no pinta la imagen del juego en sus capturas).
  - **Pendiente:** el sonido en la consola o en la otra pantalla (nunca en las dos), y su reporte nuevo por el error de Atmosphère de la 3.6.
- **Ronda 116 — hecha** (Prisma HOME 3.7.1, build 177, compiló bien; reporte del dueño, 2026-12-27). Menú y Prisma DS (un reinicio) y el canal de la Roku (`build_version` 5).
  1. **Tironcitos en la TV y en el celular (3.7):** el Wi-Fi entrega los cuadros amontonados y se dibujaban al llegar. Ahora cada cuadro lleva su número (el byte más alto del largo) y cada pantalla lo muestra a su momento, con la espera justa (6 a 60 ms, se ajusta sola). `tools/ds_test/even.py`: quieta 11 % de los refrescos a 1 %; con mala red, 26 % a 2 %. **Por confirmar en sus aparatos.**
  2. La consola trabaja menos: la compresión usa las instrucciones vectoriales y dos aparatos con la misma pantalla comparten el trabajo.
  3. **Registro de la segunda pantalla:** `ds/tv.txt` (y `tv-anterior.txt`), en el reporte. Una línea por segundo y aparato: `game` (la consola: fps y el cuadro más lento), `sent` (enviados, sin pérdida, KB, pérdida, trabajo, hueco), `not ready` (la pantalla no había pedido: red o aparato lento), `busy` (la red aún tenía los anteriores), `there` (lo que dice la pantalla: vistos, hueco, espera, perdidos, tarde, abrir).
     Cómo leerlo: `worst` del juego alto = la consola; `not ready` o `busy` altos = la red; `open` alto = el aparato; todo bien y `gap` de allá alto = el paso (página o canal).
- **Ronda 115 — hecha** (Prisma HOME 3.7, build 176, compiló bien; pedido del dueño, 2026-12-27). Solo Prisma DS (un reinicio) y el canal de la Roku (`build_version` 4). La 3.6.2 le dio 57 a 60 fps, con ruido en la imagen.
  1. **Segunda pantalla** (menú de Prisma DS, ZL + ZR): código QR y dirección (`http://<ip>:8080`, o 8794) de una página que da la propia consola, para celular, tablet, PC, Samsung y LG. Dos aparatos a la vez, cada uno con su pantalla. La fuente es `projects/ds/page/index.html`; `pack.py` la vuelve `PrismaPage.h`, dentro del parche (**regenerarlo al cambiarla**).
  2. **Qué pantalla:** cada uno cambia con un botón (en la Roku, izquierda o derecha). El celular en el dock empieza siempre en la táctil; en portátil, en la última elegida (`PhoneShows`); la TV, en `TvShows`. La consola se queda con la que nadie más muestra; con las dos fuera, en el dock la de arriba y en portátil la táctil.
  3. **El celular es táctil** cuando muestra la táctil (`Tv::Finger`: un toque dura al menos 3 cuadros).
  4. **Calidad:** el ruido era de las tablas normales de JPEG; ahora son casi parejas (unos 3 dB mejor con el mismo peso). Con 256 colores o menos va en PNG, sin pérdida. Automática baja solo tras dos segundos malos y nunca tanto como antes. Opciones: automática, mejor imagen, más fluida.
  5. Seguridad: la página solo responde bajo el número de la consola y solo a su propia página (otras páginas abiertas en el celular no pueden entrar). Cualquiera en la misma red sí puede abrirla.
  6. Pruebas: `tools/ds_test/page.py` (Chrome de verdad), `tv.sh` (canal en el simulador), `network.py`.
  7. **Siguiente, ya aprobado: el sonido.** El dueño lo quiere en la consola **o** en la pantalla, **nunca en los dos**. En la página, por el mismo WebSocket; en la Roku no hay forma conocida de sonar al momento (solo archivos o transmisiones con segundos de retraso): investigarlo y decírselo antes.
  8. **Sigue pendiente** el error de Atmosphère de la Ronda 113: falta su reporte.
- **Ronda 114 — hecha** (Prisma HOME 3.6.2, build 174, compiló bien; pedido del dueño, 2026-12-27). Solo Prisma DS (un reinicio) y el canal de la Roku (`build_version` 3).
  1. **La TV ya funciona** (3.6.1 y su canal): «va muy bien, no noto latencia». Kirby (60 fps) se veía de 20 a 45, con 37 KB y 5 a 6 ms por cuadro: la TV sobra, el límite era el viaje por la red.
  2. El canal pide 4 cuadros por adelantado (antes 2) y salta el que ya es viejo; la consola lleva hasta 3 a la vez y baja la calidad (90 a 60) cuando la red no alcanza, y la sube sola. En `ds/log.txt`, `quality` es la última.
     Prueba: `python3 tools/ds_test/network.py <tv> <ms de ida> <variación> <Mbit/s>` imita la red: con 8 10 25 pasó de 39 a 58 por segundo; con 12 12 14, de 30 a 54. **Por confirmar en su TV.**
  3. **Sigue pendiente** el error de Atmosphère de la Ronda 113: falta su reporte.
- **Ronda 113 — hecha** (Prisma HOME 3.6.1, build 173, compiló bien; reporte del dueño, 2026-12-27). Menú y Prisma DS (un reinicio).
  1. **Lo que confirmó su reporte de la 3.6:** HOME deja abierto el juego de DS, y al cerrarlo suspendido tarda 0.7 s y guarda el punto. Retomar un estado nuevo: sin confirmar (abrió desde el título porque la partida era más nueva).
  2. **La TV conectaba y se soltaba cada 3 s, 0 imágenes:** en una Roku real, si el `roStreamSocket` recibe su puerto de mensajes antes de `Connect()`, nunca dice que está listo (el simulador no lo reproduce). El canal ahora conecta primero y luego se lo da. Es la causa más probable. En la pantalla de espera sale abajo, chico, lo último que pasó: `S2` = pidió imágenes, `R<llegó>/<leído>`, `E<error>`.
  3. **Error de Atmosphère, sin resolver:** la consola entera se detuvo una vez con el juego de DS abierto (3.6, entre las 11:43 y las 11:50, cerca de la primera prueba con la TV). No quedó rastro en el reporte: ahora incluye `atmosphere/fatal_errors/report_*.bin` (como texto, sin la memoria del programa) y `ds/log-anterior.txt`. **Pedirle el reporte y leer `fatal_errors/`:** 000 marca y código de error, 008 programa, 010 a 108 registros, 110 pc, 118 base del módulo.
- **Ronda 112 — hecha** (Prisma HOME 3.6, build 172, compiló bien; pedido del dueño, 2026-12-27). Menú y Prisma DS (un reinicio). **Sin probar en su consola.** La 3.5.1 se ve bien («funciona muy bien»).
  1. **HOME ya no cierra los juegos de DS:** `homebrewStaysOpen` dice que Prisma DS se queda (el daemon lo lee de `hbl_keep_open.txt`). RetroArch se sigue cerrando: suspendido dejaba lento al menú. **Por confirmar:** que el menú vaya fluido con un juego de DS detrás, y que al cerrarlo con X se guarde el punto (`left: saved` en `ds/log.txt`; si tarda 15 s, la consola no le da turno para cerrarse).
  2. **Retomar cerraba el juego** (3 de 3 en su reporte; la GPU se detenía, 2359-0001): el estado de melonDS guardaba mal las esquinas de cada polígono 3D (dividía dos veces el índice). Corregido en `GPU3D.cpp`; los estados anteriores (8.0) se abren sin el cuadro 3D pendiente. Además se retoma en el sexto cuadro, con el emulador ya dibujando. Es la causa más probable; la prueba en la PC (`tools/ds_test/geometry.cpp`) confirma la falla del guardado, no la de la GPU. En el log debe salir `two seconds after: going on well`.
  3. **La pantalla de arriba en la TV Roku** (primera versión, sin sonido): `PrismaTv.{h,cpp}` y `PrismaJpeg.h` (dentro del parche) mandan cada cuadro como JPEG por TCP; la TV pide el siguiente, así que nunca se atrasa. La Roku no tiene navegador: usa un canal propio, `projects/roku` (`pack.sh` hace el zip), que el dueño instala en modo desarrollador. Se encuentran solos (UDP 8791 y 8792; imágenes, TCP 8790). Con la TV mirando, la consola muestra solo la táctil. Se apaga en el menú de Prisma DS › Pantalla (`TvScreen`).
     **Por medir en su TV:** cuadros por segundo (botón * del control), retraso y si lee bien los archivos de `tmp:`. En `ds/log.txt`: `TV <ip>: … pictures (… per second, … KB and … ms each)`.
     Prueba: `bash tools/ds_test/tv.sh <melonDS con el parche>` (canal real en un simulador de Roku: `npm i brs-node`).
     Siguiente, si le gusta: sonido en la TV, que HOME instale el canal, otras TV.
- **Ronda 111 — hecha** (Prisma HOME 3.5.1, build 170, compiló bien; reporte del dueño, 2026-12-27). Solo Prisma DS (un reinicio). **Sin probar en su consola.**
  1. **Juegos de DS de cabeza y táctil mal** (sus capturas de la 3.5): la deko3d que se fijó en `projects/ds/build.sh` (RSDuck 4a37258) traía al revés `Device::viewportFlipY`; su autor lo corrigió en devkitPro/deko3d 373bfd4 (2026-10-17). Todo se dibujaba volteado de arriba abajo: menú y fondos una vez, los personajes dos (por eso salían bien), y el dedo tocaba el lugar contrario. En vertical, lo mismo.
     `projects/ds/deko3d-upright.sh` cambia esa línea y detiene la compilación si no la encuentra. No quitarlo al mover `DEKO3D`.
  2. Prueba: `bash tools/ds_test/view.sh <melonDS con el parche> <deko3d>` (también dentro de `test.sh`): imagen, táctil y recorte en los cuatro giros, con el código real. Con la 3.5 fallaba en los cuatro.
  3. **Por confirmar en su consola:** todo lo de Prisma DS de la Ronda 110 (velocidad, sonido, giro). No ha dicho nada de lo demás de la 3.5.
- **Ronda 110 — hecha** (Prisma HOME 3.5, build 169, compiló bien; pedido del dueño, 2026-12-27). Menú y dos programas aparte; daemon y overlay sin cambios (un reinicio). **Sin probar en su consola.**
  1. **Galería:** eliminar bien ya no avisa (ni luz, ni vibración, ni sonido). Si algo no se pudo eliminar, sí.
  2. **Vibración de avisos** (`core/Rumble.cpp`): un solo toque grave de 0.17 s que sube y baja (máximo 0.26, sin la voz de 320 Hz). Antes eran dos golpes de 0.6 y 0.5 en dos tonos. La prueba de Mandos sigue igual. Si aún suena, bajar `kPeak`.
  3. **Prisma DS** (`projects/ds`): melonDS para Switch (ArcDelta 831b7c7, GPL-3.0) con `prisma-ds.patch`; viaja en `switch/OmniLaunch/bin/prisma-ds.nro`. Los dos de RetroArch no traen JIT en la Switch: por eso iban lentos.
     - Abre el `.nds` o `.zip` que manda HOME (`retro::coreFor`, página 19); los `.7z` siguen con RetroArch. Ajustes › Inicio › Juegos › «Abrir los juegos de Nintendo DS con» (`cards.dsRetroArch`) regresa a RetroArch. No lleva sala en línea.
     - Lo nuestro está en `Prisma.cpp` y `PrismaTilt.h` (dentro del parche). Sin BIOS usa el abierto (`FreeBIOS.h`) y un firmware hecho ahí en español; si están `bios7.bin`, `bios9.bin` y `firmware.bin` en `config/OmniLaunch/ds/` o `switch/melonds/`, usa esos.
     - Partida: `<juego>.sav` junto al ROM. Si no hay, copia la más nueva de RetroArch (`.dsv`, `.srm`, `.sav`), sin tocar la original. Al salir guarda el punto en `<juego>.mla` y lo retoma; si la partida es más nueva, o si retomar cerró el emulador, empieza desde el título.
     - Giro: por el acelerómetro, solo en portátil. El signo del sensor lo aprende al sostenerla en horizontal (`TiltSign`). Con los Joy-Con puestos, cruceta, sticks y A B X Y giran también.
     - Botones: ZL + ZR menú, ZL avance rápido, ZR toca con el cursor, L3 sopla, R3 cambia de pantalla, ZL + L / ZL + R guardado y carga rápidos. Procesador a 1785 MHz de fábrica (se baja en su menú, Pantalla).
     - Log: `config/OmniLaunch/ds/log.txt` (va en el reporte). **Por confirmar en su consola:** velocidad, sonido, que el JIT abra, el giro (`sensor: …`, `turned to …`) y el giro con los Joy-Con sueltos.
     - Prueba en la PC: `bash tools/ds_test/test.sh <programa libre .nds>`. Para cambiar el parche: clonar, aplicarlo, editar y `git diff --cached <commit>`.
  4. **Cierres de Prisma TV:** los dos puntos eran `ff_nvtegra_wait_decode` y `ff_nvtegra_dfs_update`, del decodificador de video de ffmpeg: una imagen pendiente leía su decodificador ya liberado cuando el video cambiaba (anuncios, otro canal). `projects/tv/ffmpeg/frame-outlives-decoder.patch` hace que cada imagen guarde lo que usa; `build.sh` recompila solo ese archivo y lo pone en la biblioteca. **Por confirmar.**
     Ojo: el reproductor de video del menú (`VideoPlayer.cpp`) usa la misma pieza sin corregir; si la Galería se cierra con un video, es eso.
  5. **Compilación:** `switch.yml` arma primero DS y TV (`programs`) y los mete en el ZIP; cada uno se rehace solo si cambia su carpeta. `symbolize.yml` sirve también para la TV (`artifact` PrismaTV-symbols de `tv.yml`, `crashed_run` = la build que falló).
- **Ronda 109 — hecha** (Prisma HOME 3.4.2, build 166, compiló bien; pedido del dueño, 2026-12-27). Solo menú (un reinicio). **Sin probar en su consola.** La 3.4.1 tampoco la había probado cuando la pidió.
  1. **Fundidos de la música** (idea suya; `AudioManager::pause`, `resume`, `comeIn`, `stepGate`): pausar baja en 0.4 s, reanudar sube en 0.6 s, y al volver de un juego la música espera 1.2 s de menú y sube en 1.5 s. `isPaused()` dice que sí desde el primer momento; `pause(true)` es sin fundido.
  2. **Reproductor:** poner una canción la abre en segundo plano (`playHomeTrackSoon`; lo que suena sigue hasta entonces) y buscar canciones nuevas también (`refreshLibrary`). La música del menú que entra tras una pausa va ya abierta.
  3. **Ajustes:** lo que leía de la SD y de la consola al armarse (disco, USB 3.0, overlay, otra Switch, zona horaria) lo lee un hilo aparte (`SettingsFacts`). Se abre con lo último que se supo y, si algo cambió, se rehace un momento después; `reopenSettings` lee en el acto. Era también el tirón de 50 ms al volver (`cards-lock` = `warmSettings`).
  4. **Cerrar un juego:** el menú no pregunta nada a la consola en los 0.45 s siguientes (`justAskedToClose`): el cuadro se quedaba esperando de 0.1 a 0.5 s (`cards-daemon`). **Por confirmar.** Los 220 ms de la GPU (`acquire`) siguen.
  5. **El medidor decía 62 cuadros por segundo:** cortaba los decimales. Son 60, sincronizados con la pantalla. En los reportes anteriores, 62.5 quiere decir 60.
  6. En el reporte del 27, `svc-hbupdates` de 0.27 a 0.48 s era el reinicio de una actualización, no un tirón.
  Pruebas: `tools/places_test` (fundidos, canción pedida, biblioteca).
- **Ronda 108 — hecha** (Prisma HOME 3.4.1, build 165, compiló bien; pedido del dueño, 2026-12-27). Solo menú (un reinicio). **Sin probar en su consola.**
  La 3.4 le funcionó «sin ningún fallo, solo unos microcortes». Su reporte confirma: ROMs con «ñ» (12 renombradas), volver de un juego sin la pausa de más de 1 s, brillitos a 62 cuadros por segundo; en sus capturas el listón ya sale morado.
  1. **LocalSend a su PC, «bad answer»:** la PC tiene LocalSend 1.17.0, que contesta por trozos (`Transfer-Encoding: chunked`); `readAnswer` comparaba 9 letras con `" chunked"`, que tiene 8, y nunca lo reconocía. El «busy» de después era la PC esperando los archivos. Si un envío falla a medias ahora se le avisa (`bye`).
     Prueba: `bash tools/localsend_test/test.sh` (sin ruta: solo contra `old_pc.py`, que contesta como la 1.17).
  2. **Tirones de 50 a 195 ms al salir de Ajustes (`cards-audio`):** `home.mp3` del menú no iba en memoria (lo más probable: pasa de 16 MB) y el mezclador saltaba leyendo la SD, unos 5 ms por segundo de canción. Ahora se abre en ese segundo desde la SD, en segundo plano (`AudioManager::openCard`). Por confirmar en el reporte: `[audio] read from the card: … from X s, asked X` (los dos números iguales) y que no salga `cannot start at`.
  3. **Primera entrada a Ajustes (83 + 67 ms de dibujo):** eran sus íconos, leídos de la SD. `warmSettings` los lee en segundo plano; si se entra antes, uno por cuadro.
  4. **Por medir:** armar Ajustes tarda unos 35 a 45 ms cada vez. El log dice ahora en qué grupo: `[settings] ms: …`. Arreglar el que salga grande.
     Quedan, sin tocar: `cards-lock` (50 ms al volver), cerrar un juego (220 ms, la GPU ocupada) y abrir un juego (la pantalla ya está cubierta).
- **Ronda 107 — hecha y probada** (Prisma HOME 3.4, build 164, compiló bien; pedido del dueño, 2026-12-27). Solo menú (un reinicio).
  1. **Al listón de las olas le faltaba el azul** (se veía en sus capturas: verde, amarillo o rojo). `uam` emitía el azul en el mismo ciclo que una lectura de textura (`ffma … || texs`) y la consola lo perdía. Se rompió la pareja en `ps3_tone_fsh.glsl` y `ps3_show_fsh.glsl` (los `min(…, 0.0)` parecen no hacer nada: **no quitarlos**).
     `python3 tools/ps3wave_test/pairs.py <uam> <envydis>` busca esa pareja en todos los shaders: correrlo al tocar cualquiera. La prueba de la PC no ve esta falla. Por confirmar en su consola.
  2. **Brillitos** (`Ps3Flakes.cpp`, `ps3_flake_*.glsl`, `cards.ps3Flakes`, encendidos de fábrica): portados de `particles-reverse.js` y `particles.js`, sin control ni íconos que los soplen. Movimiento y luz en el procesador (0.27 ms en la PC; quizá 1 a 2 en la consola); la GPU solo pinta. Mismo número, luz y color que la original (`flakes.py`, dentro de `tools/ps3wave_test/test.sh`). Por confirmar: que vaya fluido.
  3. **Nombres:** los 12 colores por su color (`cards.ps3_c1` a `c12`, en el orden de los meses) y «Automático (según el mes)». La forma Música es «Nebulosa»: pidió que no se relacionara con música. Cada forma tiene su descripción (`Row::subline`).
  4. **Pausa al volver de un juego (1.2 a 1.7 s en su reporte, `cards-audio`):** el salto al segundo de la canción se decodificaba en el hilo del menú. Ahora la canción va entera en memoria (hasta 16 MB), se abre en segundo plano (`HomeAudio::userSessionReady`) y un MP3 empieza desde los bytes de ese segundo (`core/Mp3Seek.hpp`).
     También debería evitar pausas como la de 8.6 s al cerrar Dusklight: la SD estaba ocupada y el mezclador leía de ella (es lo más probable, no confirmado). El dueño aclara que Dusklight no falló a la vista: el informe de error se escribió al cerrarlo.
     Prueba: `tools/places_test`.
  5. **ROMs con «ñ»** (12 suyas: «Espa_ol»): ninguna letra servía para abrirlas (`names::recover`). `names::mend` las busca por su nombre corto 8.3 y les deja para siempre el nombre con que se listan, así conservan imágenes y lugar. **Por confirmar:** si la SD es exFAT no hay nombres cortos y no servirá. Log: `[roms] … file(s) got a name that opens`. Si da 0, que las renombre en la PC (ñ por n).
  6. **Hecho en la Ronda 110:** los cierres de **Prisma TV** (6 el 2026-12-26, en `TsVitch` + 0x1227f88 y 0x11301d8; el reporte dice «hbloader»).
     También fallaron antes RetroArch (12-20 a 12-24) y N-Xplorer (12-25 y 26); no lo ha mencionado.
- **Ronda 106 — hecha y probada** (Prisma HOME 3.3, build 163; 2026-12-26 y 27). Va fluida (62 cuadros por segundo) y le gusta que Ajustes se vuelva transparente al elegir.
  1. **Olas de la PS3, portadas del código** de `ps3xmbwave/` (github.com/bungholesurfers/Nagare, commit f549bf8, MIT de Mart y Fran: aviso en `Ps3Wave.hpp`, `THIRD_PARTY_NOTICES.md` y Acerca de). Sin barco (era de `native/`, no se usa) y sin ningún archivo de Sony: no agregar ninguno.
     - `cards/Ps3Wave.{hpp,cpp}`: simulación (19 líneas con resortes a 60 Hz) y parámetros, sin nada de la Switch. `Ps3WaveData.inc` lo escribe `tools/ps3wave_test/bake.js`.
     - `cards/Ps3Background.{hpp,cpp}`: los pases en deko3d, una vez por cuadro (fondo 64 × 32, luz de la tela, tono, resplandor), con memoria, búferes y shaders propios (`shaders/ps3_*.glsl`). Entra y sale del dibujo del menú con `Renderer::beginForeign()` / `endForeign()`, que deja todo como estaba. La malla se evalúa en el shader de vértices: a la GPU solo van los 19 × 19 puntos.
     - Si no hay memoria o falta un shader, y en modo seguro: el fondo azul. Log: `[ps3] ready: …` o `[ps3] no …`. Con «Movimiento del fondo» apagado se dibuja una vez por minuto.
     - Los `.dksh` van en `romfs/shaders/`; `uam` los vuelve a hacer en GitHub.
     - Fidelidad: `bash tools/ps3wave_test/test.sh <ps3xmbwave>` compara siete casos con la original en Chrome (diferencia media ≤ 0.6 de 255).
  2. **Una sola opción «Fondo»** (`Bg`, `background()`, `chooseBackground()` en `CardsHomeSettingsExtra.cpp`): imagen de cada juego, olas, azul, mi imagen, mis imágenes al azar. Izquierda y derecha cambian; A abre la Galería. Se ve detrás de Ajustes mientras se elige (`Row::ground`). Se guarda en `cards.wallpaper` (`waves`, `blue` o una ruta) y `cards.wallPicture` recuerda la última imagen. Quien tenía imagen en «Fondo predeterminado» la conserva hasta que cambie de fondo; luego queda como «Mi imagen».
  3. **Forma** (`cards.ps3Shape`: según la hora, amanecer, día, atardecer, noche, música, clásica) y **Color** (`cards.ps3Colour`: según el mes, o uno de los 12; nombres en la Ronda 107). Con «Imagen de cada juego», los juegos sin imagen muestran las olas.
  4. Se quitó `CardsSilkWaves` (las olas de la 3.2, que no le gustaron).
  5. Los brillitos: Ronda 107. **Si no va fluida:** bajar la luz de la tela a la mitad de tamaño, y como último recurso un video en bucle.
- **Ronda 105 — hecha** (Prisma HOME 3.2, build 162, compiló bien; lista directa del dueño, 2026-12-26, noche). **Sin probar en su consola.** Cambian menú, overlay y share (el overlay nuevo se copia al arrancar: ver Ronda 81; share necesita reinicio, y la imagen llega solo si **las dos** consolas tienen la 3.2).
  1. **Recibir de otra Switch:** la imagen se guardaba después de aceptar; ahora antes de preguntar (`saveIcon` en `share/src/main.cpp`). También la lleva un ROM con portada y el aviso de «aceptar sin preguntar». De varios, la del primero. Prueba: `tools/share_e2e` (necesita `apt-get install iproute2`).
  2. **Sonidos que viajan con Prisma:** `romfs/sounds/incluidos/` con las mismas carpetas y nombres que `Prisma HOME` (`PrismaFolder::included`). Suenan solo donde el dueño no puso uno. **La carpeta está vacía:** falta que diga en qué carpeta de su PC los dejó. Antes de subir cada uno, saber de dónde salió: nada de Sony, Nintendo ni con derechos de otros.
  3. **Novedades al iniciar** (`CardsWhatsNew.cpp`): una vez por versión, con el sonido de notificación. Los textos se escriben a mano en `romfs/notes/novedades.json` (es y en). **En cada ronda:** subir `id` (el número de la ronda) y `version`, y escribir las novedades sin palabras técnicas; si no cambia el `id`, no aparece. Guardado en `cards.whatsNewSeen`. Prueba: `tools/whatsnew_test`.
  4. **Panel lateral:** la X de Boost va en la esquina de su mosaico; la página de Boost muestra una tabla con CPU, GPU y RAM de cada nivel (sale de `boostCpuStep` y las demás).
  5. **Música:** deslizar la portada cambia de canción (`m_artX`, `m_artAsk`); HOME la cierra como B; fondos con ritmo (`Look::beat`, `treble`, `bands`); Ondas con cosmos; **Disco de luz** (`CardsRecord.cpp`) en lugar de la ciudad. Cuando la app cubre la pantalla ya no se dibuja HOME detrás (`CardsMusicSheet::covers`).
  6. **Olas** (quitadas en la Ronda 106; código propio; pidió algo como la PS3 y mandó github.com/bungholesurfers/Nagare): en Ajustes › Apariencia, «Imagen de fondo» (siempre) o «Fondo predeterminado» (donde no hay imagen), botón «Olas» (+). Se guarda como la palabra `waves` en lugar de una ruta.
  7. **Galería** (`CardsGalleryWindows.cpp`): ventana de eliminar compacta con la imagen; lo eliminado se despide (`Farewell`) y el hueco se cierra después; ventana de enviar con búsqueda animada y avance en un anillo. En la SD las capturas conservan su nombre largo (con otro, el Álbum de la consola ya no las reconoce); por LocalSend llegan como «Captura 2026-12-24 13.25.07.jpg». Por USB siguen con el largo.
  8. **Reproductor L + R:** el táctil nunca se consultaba con él abierto; ya sí.
- **3.1 probada (2026-12-26):** «todo funciona bien, el manejo con la pantalla táctil funciona muy bien».
- **Ronda 104 — hecha** (Prisma HOME 3.1, build 161, compiló bien; lista directa del dueño, 2026-12-26, noche). **Probada.** Solo menú: el daemon y el overlay no cambiaron (un reinicio).
  1. **«Jugando ahora»** va justo debajo del ícono (`layout::nowPlayingTop()`); en la lista vertical, arriba del logo como antes.
  2. **Mosaico de la biblioteca:** su texto se compone una vez y crece con el mosaico, como una imagen (`drawLibraryTile`).
  3. **Cartucho que sale** (`startEject`, `drawEject` en `CardsHomeGameCard.cpp`): aparte del mosaico. Antes dependía de `isGameCard()`, que se apaga en cuanto se saca un cartucho cuyo juego también está instalado: por eso solo sonaba (**es la causa más probable, no confirmada en su consola**). Si el mosaico no está a la vista, sale por el borde de abajo. Log: `[cards] game card out: … in the row N`.
  4. **LocalSend «SSL connect error»:** desde LocalSend 1.18 (2026-08) el que recibe exige que quien envía muestre un certificado propio. `LocalSendIdentity` lo crea la primera vez (`config/OmniLaunch/localsend_id.pem`, tarda unos segundos; no va en el reporte) y `LocalSendLink` hace la conexión con mbedtls, sin libcurl.
     Prueba contra el LocalSend real: `bash tools/localsend_test/test.sh <localsend-cli>` (se arma con `cargo build -p localsend-cli` del repositorio de LocalSend).
  5. **Wi-Fi** (`CardsWifiDetails.cpp`, `CardsWifiSheet.hpp`): A en la red conectada abre su información (banda, canal, señal, internet, NAT, IP, DNS, MAC) y su configuración (IP, DNS, proxy, MTU, conectar automáticamente). En una guardada, X › Configuración de red. La lista dice la banda de cada red.
     NAT: `core/NatProbe` con servidores STUN públicos (es la medida de Prisma, no la de Nintendo). **Por confirmar en su consola:** que la orden 36 de nifm (`accessPoint`) dé el canal en uso; si no, se usa el de la búsqueda, y si el router usa el mismo nombre en las dos bandas dirá «2.4 / 5 GHz». Log: `[wifi] access point rc=… channel …`.
     Pruebas: `tools/wifi_test`, `tools/nat_test`.
  6. **Fondos de la Música** (`CardsScenes.hpp`, `CardsSceneMesh.hpp`): Atardecer (sol liso, sin franjas; más estrellas fugaces, nubes, reflejos), Ondas de neón (`CardsNeonWaves.cpp`, de la imagen que mandó) y Ciudad de noche (`CardsNeonCity.cpp`). `cards.musicScene` 0 a 3 (antes `musicSynthwave`). Prueba: `bash tools/scenes_test/test.sh`.
  7. **Galería** (`CardsGallery.cpp`: cuadrícula; `CardsViewer.cpp`: una foto): fechas con nombre, 3 a 6 por fila (dos dedos o stick derecho), mantener presionado marca y arrastrar sigue marcando, barra con la fecha, deslizar hacia abajo cierra, zoom con dos dedos o dos toques, tira de miniaturas. Prueba: `tools/viewer_test`.
  8. **Táctil:** `TouchScroll.hpp` (sigue al dedo, inercia, rebote) en Galería, Wi-Fi, fila de HOME, biblioteca y Ajustes. `nxui::Input` sigue siempre al mismo dedo y da el segundo (`twoFingers`). **Quedan con su arrastre anterior:** Almacenamiento, Actividad, Actualizaciones y Noticias; la Música ya tenía el suyo.
- **3.0 probada (2026-12-26):** «quedó bien, el Navegador también (dejarlo así)».
- **Ronda 103 — hecha** (Prisma HOME 3.0, build 160, compiló bien; lista directa del dueño, 2026-12-26). **Probada.** Solo menú: el daemon y el overlay no cambiaron (un reinicio).
  1. **Fondo synthwave en la Música** (`CardsSynthwave.{hpp,cpp}`, todo con `drawMesh`, sin imágenes; unos 5600 vértices): sol con franjas, montañas y cuadrícula que avanza; se frena en pausa y late con los graves. Encendido de fábrica.
     Se cambia con el botón del sol junto a «Biblioteca» (zona 3, columna 1) o en Ajustes › Sonido › Visualizador › «Fondo del reproductor» (`cards.musicSynthwave`). Con él, el reproductor es más chico (`playerAt(k)` en `CardsMusicLayout.hpp`: 0 el grande, 1 el chico); con los colores de la portada queda como antes.
  2. **Navegador:** no era una falla de Prisma. En `switch/BrowseNX/BrowseNX.nro` tenía **otro programa con el mismo nombre** (crc-32, «Press [L] to choose url»). `home::installedBrowserPath` ya lo reconoce (menos de 4 MB y con ese texto) y no lo usa: la tarjeta ofrece descargar el correcto (ad3333m, 14 MB) en `switch/OmniLaunch/apps/`. El otro no se borra.
     El dueño confirmó que funciona: **no tocarlo**.
  3. **Música por apartado** (`HomePlaceMusic.cpp`, `CardsPlaces.cpp`): `Prisma HOME/Musica por apartado/` con un archivo por lugar (`Ajustes.mp3`, `Galeria.mp3`, `PlayStation 2.mp3`…; los nombres los escribe `PrismaFolder.cpp` en su `LEEME.txt`).
     Solo hay un canal de música: la que se va baja (0.60 s) y la que llega, ya abierta en segundo plano (`AudioManager::prepareTrack`), sube (0.90 s); la del menú sigue en el segundo en que se quedó. Nunca entra sobre una canción del dueño. Pasar rápido por una pestaña (menos de 0.28 s) no cambia nada.
     Se apaga en Ajustes › Sonido › Música del menú (`cards.placeMusic`). **Un lugar nuevo:** su nombre en `kPlaceNames` y su caso en `tellPlace()`.
     Prueba en la PC: `bash tools/places_test/test.sh` (SDL_mixer real, escucha el tono y el volumen).
  4. **Limpieza:** unas 9,000 líneas que nadie llamaba (la HOME clásica, tienda de temas, lector de pantalla, cartucho en 3D, panel rápido viejo, QR de SteamGridDB), la mitad de los textos, íconos y sonidos sin uso, y los servidores del proyecto original (`web/`, `tools/themes-server`). Todo sigue en el historial de git.
     **Cómo se comprobó:** compilar con `-ffunction-sections` y enlazar con `--gc-sections --print-gc-sections` dice qué función no usa nadie; luego `hostcheck`, `linkcheck` y las pruebas de la PC. Ojo: `-O1` marca como «sin uso» funciones que solo quedaron incrustadas.
     **Archivos divididos:** `CardsMusicSheet.cpp` (en 3 y `CardsMusicLayout.hpp`) y `CardsHomeActivity.cpp` (en 4; `onUpdate` ya no lleva los controles: `routeInput`).
     **Quedan grandes, sin tocar a propósito:** `cart_install.cpp` (daemon, 2600 líneas: es la que instala juegos; dividirla sola y probar un cartucho) y `OverlayDialog.cpp` (1900; lleva código del lector de pantalla y del QR que ya no se usa). (Las opciones de la HOME clásica en `Config` se quitaron en la 126.)
- **2.9 probada (2026-12-26):** «quedó bien todo», y de la 2.8 también.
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
- `CardsHomeActivity.cpp`: arranque (`onCreate`) y actualización de cada cuadro (`onUpdate`).
- `CardsHomeInput.cpp`: controles y táctil; `routeInput` decide qué ventana los recibe. `CardsHomeStatus.cpp`: barra de arriba, red, usuario y horas jugadas.
- `CardsHomeGameCard.cpp`: último juego y cartuchos que entran y salen. `CardsPlaces.cpp`: en qué lugar se está, para su música.
- `CardsHomeDraw.cpp`: dibujo del HOME.
  - `onRender`; `drawHomeBackground`: el fondo como pila de capas, con fijado en `CardsArt::setPinnedBackgrounds`.
  - `drawCard` e `iconFade`: las tarjetas y los íconos que cargan.
- `CardsHomePanel.cpp`: lo de abajo de las tarjetas (logo, datos, Jugar, Opciones y Cerrar). `CardsDock.cpp` y `CardsDockApps.cpp`: Ajustes, Apagado y los íconos que deja el dueño. `CardsProfile.cpp`: el perfil y su imagen.
- `CardsNoticeBlob.cpp`: la gota de los avisos.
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
- `CardsSheet.cpp`: render de Ajustes (categorías y su lista que se recoge, dos columnas, táctil, `Row::onMove`, `setSlider`).
- `CardsChrome.cpp`: barra superior, islas, batería, Wi-Fi, `drawFramedArt`, `drawConsoleIcon`, `drawMicroSdIcon` y el camino de una copia (`drawCopyRoute`).
- `CardsMusicSheet.cpp`: la app de Música (listas, estado, portadas); `CardsMusicInput.cpp`: sus controles y táctil; `CardsMusicDraw.cpp`: su dibujo; `CardsMusicLayout.hpp`: dónde va cada cosa; `CardsScenes.hpp`: sus fondos animados (`CardsSynthwave.cpp`; las Waves, de `Ps3Background`). `Ps3Wave.cpp`, `Ps3Flakes.cpp` y `Ps3Background.cpp`: las olas de la PS3 del menú y sus brillitos. `CardsWhatsNew.cpp`: las novedades al iniciar. `CardsTour.cpp`, `CardsTourScenes.cpp` y `CardsTourSystem.cpp`: la bienvenida. `CardsGalleryWindows.cpp`: eliminar y enviar en la Galería. `SongLibrary.cpp`: etiquetas y portadas de las canciones, y su copia en la SD.
- `CardsMiniPlayer.cpp`: mini reproductor (L+R) y `drawMusicScreen`.
- `CardsInstall.cpp`: instalar cartuchos (diálogo y progreso).
- `CardsPads.cpp`: Mandos (buscar, orden, batería y opciones de cada uno). `CardsRemap.cpp` y `core/PadRemap`: qué hace cada botón.
- `CardsWifi.cpp`: Wi-Fi (redes, contraseña, conectar); `CardsWifiDetails.cpp`: la red en uso y su configuración; `CardsWifiSheet.hpp`: su estado y medidas; la lógica en `core/WifiControl`.
- `TouchScroll.hpp`: listas que siguen al dedo, para cualquier pantalla nueva. `CardsSwipe.cpp`: los gestos desde las orillas.
- `CardsOnlinePlay.cpp`: jugar ROMs con otros, en línea o en el mismo Wi-Fi; la lógica en `core/OnlineRooms`.
- `CardsFriends.cpp`: amigos y su aviso; la lógica en `core/Friends`.
- `CardsStorage.cpp`: la página de Almacenamiento. `CardsTabMove.cpp`: mover pestañas (ZL + ZR las levanta). `CardsUsbGames.cpp`: también el aviso del almacenamiento externo. `CardsGift.cpp`: el lazo de lo que llega.
- `CardsSettingsScreens.cpp`: pantallas propias de Ajustes (almacenamiento, SteamGridDB, LocalSend, amiibo y tamaño de pantalla en la TV).
- `CardsSettingsUpdates.cpp`: Ajustes › Actualizaciones (Prisma HOME y homebrew).
- `CardsHomeLaunch.cpp`: también el sonido de inicio por pestaña (`playStartSound`, `watchStartSound`).
- `CardsReceive.cpp`: Recibir (LocalSend, sin pantalla) y la luz del botón HOME.
- `CardsSendGame.cpp`: enviar a otra Switch y recibir de ella (menú +); `CardsSendPanel.cpp`: su ventana y sus tarjetas.
- `CardsShare.cpp`: Galería (álbumes, filtro por juego, borrar) y enviar capturas o canciones. `CardsGallery.cpp`: su cuadrícula, táctil y dibujo. `CardsViewer.cpp`: una foto o video a pantalla completa.
- `CardsReport.cpp`: guardar reporte; `core/Report`: qué lleva y qué detecta.
- `CardsSystemUpdate.cpp`: actualizador. `CardsUsbModule.cpp`: instalar el módulo USB.
- `CardsOverlay.cpp`: colocar y actualizar el overlay propio (siempre activo).
- `CardsTour.cpp`, `CardsTourScenes.cpp`, `CardsTourSystem.cpp`: el tour. `CardsGuide.cpp`: la Guía; su texto, en `romfs/notes/guia.json`. `CardsFirstTime.cpp`: las tarjetas de primera vez. `CardsDrawings.cpp`: los dibujos animados que usan los tres.
- `CardsVita.cpp`: juegos de PS Vita (abrir e instalar con Vista); la lógica en `core/VitaGames`. `CardsVitaSetup.cpp`: revisar y descargar Vista y Xenosphere; la lógica en `core/Xenosphere`.
- `CardsHekate.cpp`: entradas de Hekate e iniciar directo; la lógica en `core/HekateSetup`, y lo que abre Hekate en `projects/rescue`.
- `CardsTweaks.cpp`: mejoras gráficas de los juegos de Switch; la lógica en `core/Tweaks`.
- `CardsMods.cpp`: mods de los juegos de Switch; la lógica en `core/GameMods`.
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

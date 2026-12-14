# NBA JAM Recomp

*English: [README.md](README.md)*

La saga recreativa NBA JAM de Midway **recompilada desde su codigo fuente original** y
jugable en una sola aplicacion de Windows / Linux (SteamOS) con lanzador y menu de pausa,
shaders CRT, modos panoramicos, juego en red, trucos y **recompilacion estatica** del programa
TMS34010 de cada juego.

Creado por **Pocket_lucho** con **Claude** (Anthropic).
Si quieres apoyarme ve a https://buymeacoffee.com/pocket_lucho

| Juego | Placa | Estado |
|---|---|---|
| NBA JAM (1993), rev 3.01 | T-Unit | funciona con el romset de MAME (su codigo fuente nunca se publico) |
| NBA JAM Tournament Edition, rev 4.0 | T-Unit | **compilado desde la fuente: programa y graficos identicos byte a byte a la ROM original** |
| NBA JAM T.E. Special Edition, rev 5.02 (Asure, 2025) | T-Unit | **compilado desde la fuente: programa identico** |
| NBA Hangtime, L1.3 / L1.1 | Wolf Unit | funciona con las ROMs |
| NBA Maximum Hangtime, 1.3 | Wolf Unit | **compilado desde la fuente: programa identico** (tambien la 1.03 de MAME) |

## Descarga

Paquetes para Windows x64 y Linux x64 (SteamOS incluido): **[Releases](https://github.com/PocketLucho/NBA-JAM---Recompiled/releases/latest)**.
GitHub Actions los compila desde este repositorio en cada cambio de `main`. Descomprime, copia
tus ROMs en `roms/` (ver abajo) y ejecuta `NBAJamRecomp`.

## No incluye datos de los juegos

El codigo, los graficos, el sonido y la musica de Midway tienen derechos de autor, asi que
ni este repositorio ni las versiones publicadas los contienen. Cada usuario copia sus
propios ficheros en `roms/`:

* romsets de MAME: `nbajam.zip`, `nbajamte.zip`, `nbahangt.zip`, `nbamht.zip`
* y/o los ZIP de los repositorios publicos del codigo fuente ("Code → Download ZIP"):
  [historicalsource/nba-jam-tournament-edition](https://github.com/historicalsource/nba-jam-tournament-edition),
  [Asure/nba-jam-tournament-edition-SE](https://github.com/Asure/nba-jam-tournament-edition-SE),
  [historicalsource/nba-hangtime](https://github.com/historicalsource/nba-hangtime)

La aplicacion recorre `roms/` (subcarpetas y ZIP incluidos), reconoce cada fichero por su
CRC32 y extrae lo que necesita cada juego al arrancarlo. La lista por juego esta en
`dist/NBAJamRecomp/LEEME.txt`. Los juegos compilados con `tools/build_roms.sh` (abajo) van
a `data/<juego>/` y se usan si no se encuentran las ROMs.

## Caracteristicas

* **Lanzador** (juegos por fecha de salida, juego en red, ajustes, acerca de, salir y una
  tarjeta de estado) y **menu de pausa** durante la partida (Esc, F1 o un atajo del mando) con
  pestanas: partida, trucos, video, controles, maquina (interruptores DIP) y sistema. Se dibuja
  a la resolucion de la ventana (de 4:3 a 21:9) con tipografias TrueType; castellano / ingles
* Todas las teclas (por jugador, 4 jugadores) y botones del mando se pueden reasignar; atajos
  del mando para el menu (Back+Start, Guia o L3+R3) y para cambiar el filtro jugando
* Hasta 4 mandos, uno por jugador: un mando nuevo toma el primer jugador libre, y Menu >
  Controles > Mando del jugador N da cualquier mando a cualquier jugador (izquierda / derecha lo
  cambia con el jugador siguiente; A y un boton en un mando le pasa ese mando). Un mando
  desconectado recupera su jugador al volver a conectarse
* Trucos: turbo infinito para cada jugador, en todas las revisiones (direcciones sacadas de los
  mapas de enlace del codigo fuente y comprobadas en el emulador)
* Shaders OpenGL 2.1 / GLES 2: nitido, suavizado, scanlines, CRT, CRT curvo; escalado
  entero (pixel perfect); 4:3, 16:9, 16:10 o llenar
* Juego en red hasta 4 jugadores: lockstep con huella de ROMs y deteccion de desincronizacion,
  sobre [vnet](https://github.com/VenKamikaze/vnet): salas en un relay vnet (un codigo de 6
  letras, sin abrir puertos; jugadores de escritorio y de navegador juntos) o UDP directo por IP
* NVRAM por juego, capturas (F12), carpeta de ROMs extra, opcion `--game <id>` (Steam)

## Recompilacion estatica (desde tus ROMs)

Ademas de compilar tres de los juegos desde su codigo fuente, la aplicacion puede ejecutar el
programa TMS34010 de cada juego **recompilado estaticamente a C++** desde las ROMs del usuario:

1. `tools/recomp/nbarecomp` lee el programa (de `roms/` o `data/`), encuentra el codigo (los 32
   vectores, destinos de saltos y llamadas, punteros a codigo guardados en la ROM y las
   direcciones que el programa anota en `recomp/<juego>.miss`) y escribe C++: cada instruccion
   es una etiqueta; los saltos (JRcc, JAcc, DSJ, DSJS) son condiciones y `goto` nativos; las
   instrucciones de registros usan los macros del interprete con el codigo de operacion
   constante; el resto llama directamente a su manejador, ya decodificado.
2. Ese C++ se compila en `recomp/<juego>.dll` (Windows) o `.so` (Linux / SteamOS). Los modulos
   solo usan una interfaz C, asi que vale cualquier compilador: el del sistema, o Zig, que se
   descarga una vez si no hay ninguno.
3. La aplicacion carga el modulo (tras comprobar que salio de esas ROMs) y el lanzador muestra
   **REC**. Lo no recompilado lo ejecuta el interprete y queda anotado en `recomp/<juego>.miss`
   para la siguiente generacion.

Tras cada instruccion se comprueban el presupuesto de ciclos y el PC como en el bucle del
interprete, asi que el resultado es **identico instruccion a instruccion**: imagen, RAM y PC
coinciden con el interprete en cada fotograma en los cinco juegos (2.400 fotogramas de demo y
partida), y tras una pasada de realimentacion el 100 % del codigo ejecutado sale del modulo.

Los paquetes lo incluyen listo para usar: `RECOMPILAR_RECOMPILE.bat` (Windows) o
`build_recomp.sh` / `Recompilar - Recompile.desktop` (Linux / SteamOS). Un modulo solo contiene
el codigo traducido: los graficos, el sonido y los datos del programa siguen saliendo de las ROMs
(o de la carpeta `data/` compilada desde la fuente), asi que un juego recompilado las sigue
necesitando. Desde el codigo
fuente: `tools/build_recomp.sh <carpeta NBAJamRecomp> [--windows]`. **Los modulos salen de
ROMs con derechos de autor: no los compartas ni los subas.**

## Compilar la aplicacion

vnet es un submodulo de git: antes, `git submodule update --init` (o clona con `--recursive`).

Windows (compilacion cruzada desde Linux con
[llvm-mingw](https://github.com/mstorsjo/llvm-mingw) y SDL2 2.30 para mingw):

```sh
make BUILD=build/win CXX=x86_64-w64-mingw32-g++ build/win/libcore.a
make win SDL2W=/ruta/a/SDL2-2.30.x/x86_64-w64-mingw32   # -> dist/NBAJamRecomp/NBAJamRecomp.exe
```

Linux: `make linux-app SDL2L=/ruta/a/sdl2-estatico` → `build/linux/NBAJamRecomp` (SDL2 y
libstdc++ enlazados estaticamente). El flujo de publicacion (`.github/workflows/release.yml`)
compila SDL2 con todos los sistemas de audio y video en Ubuntu 22.04 (glibc 2.35+), la version
de Windows con MinGW-w64, el recompilador para los dos sistemas y un emu2 estatico, y publica
los paquetes.

## Version para navegador (WebAssembly)

`make web` (con [emsdk](https://emscripten.org) 7.0.5 activo) compila la aplicacion con
Emscripten y SDL2 en `dist/web/`: lanzador, menus, shaders y juegos en el navegador, hasta 4
jugadores con mando (Gamepad API) y los ZIP de ROMs se suben una vez y se guardan en IndexedDB.
El juego en red funciona en salas del relay (WebTransport o WebSocket), con jugadores de
escritorio en la misma sala; los modulos recompilados no forman parte de esta version. Detalles
(en ingles): [web/README.md](web/README.md).

## Compilar los juegos desde la fuente

Necesita bash, python3 y emu2 con `tools/emu2-ems.patch` (Linux, o WSL en Windows):

```sh
git clone https://github.com/historicalsource/nba-jam-tournament-edition repos/nba-jam-tournament-edition
git clone https://github.com/Asure/nba-jam-tournament-edition-SE        repos/nba-jam-tournament-edition-SE
git clone https://github.com/historicalsource/nba-hangtime              repos/nba-hangtime
tools/build_roms.sh repos /ruta/a/emu2 dist/NBAJamRecomp/data
```

Desde un paquete publicado es mas facil: copia los ZIP de los tres repositorios en `roms/` y ejecuta
`tools/build_data.sh` (Linux, SteamOS o WSL); los descomprime y usa el emu2 estatico incluido.

El script ensambla y enlaza cada juego con `gspasm`, ejecuta el `LOAD2.EXE` de Midway para
empaquetar el arte, compara el resultado con las ROMs originales y escribe `data/<juego>/`.

### Que hizo falta para obtener ROMs identicas

* **gspasm** reproduce las rarezas de GSPA: la precedencia de operadores de TI (`| ^` como
  `+ -`, `& << >>` como `*`), los argumentos de macro sobrantes van al ultimo parametro y el
  relleno `0x0000FFFF` de GSPLNK.
* **Empaquetado del arte de la T.E.** - en 1994 se uso un LOAD2 anterior que daba a cada
  imagen los bits por pixel de su paleta; el LOAD2 de 1995 de los fuentes usa el minimo.
  `lod_palbpp.py` anade lineas `PPP> n` a los LOD (si no, los rotulos salen como ruido).
* **Imagenes estrechas** - el LOAD2 de 1995 rellena hasta 3 pixeles de ancho;
  `fix_narrow.py` quita la columna de relleno y recoloca las direcciones posteriores.
* **Segundo punto de animacion** - el LOAD2 de 1995 escribe `-1` en `PWRD1..3` (donde se
  sujeta el balon); `fix_pwrd.py` los toma de los `.IMG`. Sin esto el balon flota y no bota.

## Licencia

El codigo de este proyecto se publica con licencia BSD de 3 clausulas (ver `LICENSE`).
Codigo de terceros: nucleos de CPU de MAME e ymfm (BSD 3 clausulas), miniz (MIT / Unlicense),
stb_truetype (dominio publico / MIT), SDL2 (zlib). Tipografias Bowlby One, Russo One y Oswald
con licencia SIL Open Font License 1.1 (`src/third_party/fonts`). NBA JAM, NBA Hangtime y Midway son marcas de sus
propietarios; es un proyecto de aficionados sin animo de lucro y sin relacion con ellos.

## Creditos

* Midway Games: los juegos originales y el codigo fuente publicado por
  [historicalsource](https://github.com/historicalsource)
* [Asure](https://github.com/Asure): NBA JAM T.E. Special Edition y sus fuentes
* El equipo de MAME, Aaron Giles (ymfm), dmsc (emu2)

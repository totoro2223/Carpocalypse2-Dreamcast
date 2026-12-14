# Dreamcast: tiempos de carga

Medido en Newcity1, Flycast con intérprete (sin build estricta). Sirve para comparar, no es el tiempo
de consola: no simula la caché ni el lector de discos.

## Cómo medir

`-DCARPOCALYPSE2_DC_LOADTIME=ON` (`platform/dreamcast/dc_loadtime.c`): tras cada línea `[mem]` sale una
`[time]` con lo que tardó el tramo **anterior**, por tipo (ms/llamadas). En ese build, `[prep] ... out of
order` avisa si el ordenado nuevo de vértices difiere del viejo.

## Cambios (solo Dreamcast) y qué mirar si algo se ve raro

| Cambio | Archivo | Si falla se vería como | Cómo descartarlo |
|---|---|---|---|
| Vértices y caras del `.DAT` leídos en bloque | `brender/core/fw/datafile.c` (`DcReadPlainArray`) | geometría rota, caras sueltas, `BADFACE` en el log | quitar la llamada en `DfStructReadArray` |
| Peatones: al nacer no se busca el suelo, usan la altura de la cara | `carma2/common/pedestrn.c` (`gDCPed_spawning`) | peatones hundidos o flotando al empezar | dejar `gDCPed_spawning` en 0 |
| Comparación de nombres sin `toupper` | `brender/core/fw/pattern.c` | texturas o modelos que no se encuentran | volver a `toupper` |
| Animaciones de peatones: cada matriz en una lectura y huesos buscados una vez | `carma2/common/pedestrn.c` (`ReadMove`, `bone_of`) | peatones con poses o miembros deformados | quitar los `#ifdef __DREAMCAST__` de `ReadMove` |
| Sonidos convertidos a ADPCM en la PC | `tools/dreamcast/adpcm.py`, `make-cdi.ps1`, `dc_audio.c` (`Store`) | sonidos mudos, con ruido, o a otra velocidad | quitar la línea de `adpcm.py` en `make-cdi.ps1` (y `SOUND` de `/XD`), borrar `build-dc\disc\DATA\SOUND` |
| Texturas del arranque ya comprimidas en la PC | `tools/dreamcast/boottex.py`, `pretex.c` (`--image`), `loadtif.c` (`LoadReadyTexture`), `make-cdi.ps1` | explosiones, sangre, huellas, barro, íconos de powerups o texturas generales con colores o transparencias mal | quitar la línea de `boottex.py` en `make-cdi.ps1` y borrar `build-dc\disc\DATA` |

## Resultados (carga de la carrera)

- Al empezar: ~57 s
- Con `.DAT`, peatones y ordenado: ~40 s
- Sin suavizado: ~38 s
- Con animaciones, sonidos y caché de nombres: ~28 s (y ~3,5 s menos en el arranque)

- Arranque hasta el menú principal: de ~16,7 s a ~9,2 s con las texturas ya comprimidas

## Revertido

El ordenado por cubetas, el salteo del suavizado y la caché de búsquedas por nombre se quitaron: en las
pruebas se estiraban huellas y rejas y se duplicó un paragolpes (causa probable, no reproducida). Los
tiempos de arriba se midieron con ellos puestos; sin ellos la carga de la carrera es más larga.

## Pendiente

Ordenar el disco por carrera, modelos preparados en la PC
(volver a medir antes). El conversor ADPCM da los mismos bytes que el de la consola (comparado en 25
sonidos), pero nadie los escuchó todavía. Falta probar en la build estricta, en otras pistas y en consola.

## Fallos abiertos (3/12/2026, vistos en la consola emulada)

- Las huellas de frenada se repiten y se estiran muy lejos.
- Se duplican partes del auto de Max (paragolpes y otras piezas) que no terminan de desprenderse; afectan al manejo.
- Las rejas ya no se rompen.

Revertir el ordenado de vértices, el salteo del suavizado y la caché de nombres **no** los arregló. Falta
comparar con un build sin los cambios de carga (el del commit `d1123fb`) para saber si venían de antes.

La niebla quedó fija en `DENS 1.87` (`dc_fog.c`, `FOG_DENSER`), elegida a ojo.


## Lectura del disco en bloques (2026-12-14)

El juego lee sus archivos de a 1 KB (el búfer de stdio): 14 088 lecturas para 13,5 MB en una carga de
carrera, y cada una cae en el controlador de disco como un comando por sector. Flycast no cobra esos
comandos (el lector de la consola real sí: un giro del disco cada uno), así que **la mejora no se ve en
el emulador**; allí se ve el costo real de leer en continuo.

- `platform/dreamcast/dc_cdcache.c`: los archivos de `/cd/DATA` se leen por una ventana de 8 KB que
  crece hasta 64 KB si la lectura es seguida (y vuelve a 8 KB tras un salto), en sectores enteros y a un
  búfer alineado, que es lo que deja correr el modo continuo del controlador. La posición del archivo
  se lleva ahí (`fs_seek`, `fs_tell` y `fs_close` también pasan por ahí). La ventana se libera al cerrar.
- En una carga de NEWCITY2: 14 163 lecturas de 1 KB → 1 441 de ventana; 15,2 MB leídos (21,9 MB con
  ventana fija de 32 KB, de ahí el crecimiento gradual). Sin archivos abiertos con ventana al empezar la
  carrera (RAM libre igual).
- `tools/dreamcast/loadorder.py`: añade a `bootorder.txt` los archivos que abre la carga de una carrera,
  en orden (145 más), para que estén juntos en el disco. Se corre sobre el log de un build
  `-DCARPOCALYPSE2_DC_LOADTIME=ON`, que ahora imprime `[file]` por archivo (KB leídos, ventanas).
- Con la medición (guest, Flycast): 22 s hasta empezar la carrera, de los que ~11 s son el disco a su
  velocidad en continuo; el resto es CPU (~12 s): `prepmodel` 1,5 s (818 modelos), `matfind` 4342
  búsquedas, `spawnpeds` 17 622 llamadas, 650 ms sin medir en el mundo de IA.

Falta medir en consola real; lo siguiente con más efecto sería leer por adelantado (otro hilo) mientras
la CPU prepara los modelos, y los modelos ya preparados en la PC.

# Módulo privado MM3D para Android

Esta ruta prepara y compila localmente el módulo whole-AOT de **MM3D Europa Rev 1**
con TriAevum `672d13f`. El generador consume únicamente `code.bin` y ExHeader
verificados; no necesita RomFS para traducir el programa. El módulo y sus fuentes
son derivados del juego y se conservan como archivos privados, separados del
repositorio público y del APK gráfico sintético.

## Preparación y compilación

Requisitos: extracción local validada en `extracted/mm3d-eur-rev1/`, checkout
limpio y fijado en WSL, Python con Capstone (versión instalada/verificada: 5.0.9),
NDK r29 y las dependencias de la [base nativa](ANDROID_NATIVE.md). La extracción
comprueba otra vez tamaño y SHA-256 de los dos archivos contra el contrato MM3D
del checkout. No acepta los archivos de otra región/receta por su nombre.

Desde PowerShell, en la raíz:

```powershell
# Sólo IR estructural y auditoría de cobertura.
wsl -d Ubuntu -- python3 -B tools/android/prepare_title.py --phase ir

# IR auditado y fuentes C++ privadas.
wsl -d Ubuntu -- python3 -B tools/android/prepare_title.py --phase sources

# Preparar/reutilizar las fuentes y compilar módulo + comprobador del cargador.
wsl -d Ubuntu -- bash tools/android/build_title.sh

# Verificar y enviar únicamente el módulo privado y su comprobador al teléfono.
python -B tools/android/test_title.py

# Ejecutar el inicio real hasta su primer SVC, sin atender servicios CTR.
python -B tools/android/test_startup.py

# Ejecutar las primeras 64 llamadas CTR con servicios y planificador upstream.
# Transfiere también RomFS verificado a un directorio privado del teléfono.
python -B tools/android/test_ctr.py

# Ampliar el diagnóstico hasta 256 SVC; admite límites entre 64 y 4096.
python -B tools/android/test_ctr.py --svc-limit 256

# Validación actual del inicio completo anterior al primer dibujo.
python -B tools/android/test_ctr.py --svc-limit 1596

# Reutilizar entradas verificadas de una ejecución privada anterior.
# Sustituir la ruta por un recibo CTR existente en local/android-logs/.
python -B tools/android/test_ctr.py --svc-limit 256 --reuse-report 'local/android-logs/ctr-<UTC>.json'
```

`build_title.sh --probe-only` compila los comprobadores de carga, inicio y CTR, sin
generar ni compilar el título ni preparar archivos para el teléfono.
La compilación normal usa dos trabajos por defecto
y `-O1 -ffp-model=strict` para el código traducido. `CMAKE_BUILD_PARALLEL_LEVEL`
permite ajustar los trabajos. No se compila NRI en esta configuración aislada:
esta operación construye el módulo del título y su soporte, no el renderizador.
También prepara la prueba de inicio con el generador upstream de manifiestos
de proceso: obtiene segmentos, BSS, pila, TLS y páginas de sistema del ExHeader.
Para ese manifiesto lee el encabezado local de RomFS y su tamaño; no lo copia
al staging ni lo envía al teléfono.
La preparación CTR posterior verifica el SHA-256 completo de RomFS contra la
receta upstream y lo referencia en su manifiesto privado. `test_ctr.py` sí lo
envía al dispositivo para usar el servicio real de archivos; mantiene separado
el APK sintético. Requiere unos 800 MiB libres adicionales en el teléfono por
ejecución, además de las pruebas anteriores. `--reuse-report` verifica de nuevo
los hashes locales y remotos y reutiliza los archivos sin cambios mediante
enlaces duros o copias dentro del dispositivo. Si no están disponibles, los
transfiere por USB. El directorio y los posibles guardados de cada ejecución
siguen siendo nuevos; el recibo registra los archivos y métodos reutilizados.

Los procesos son incrementales. La caché IR identifica código, ExHeader, receta
y archivos del frontend. El generador comprueba su propia identidad, la selección
y los hashes de salida antes de reutilizar C++. La preparación tiene un bloqueo
para impedir dos generaciones simultáneas en el mismo destino. CMake verifica
los hashes del inventario C++ antes de configurar la compilación.

## Archivos locales

| Ruta | Contenido |
| --- | --- |
| `~/mm3d-android/private/mm3d-eur-672d13f/inputs/` en WSL | Copias verificadas de code.bin y ExHeader |
| `.../ir-cache/` | Programa estructural y auditoría del frontend |
| `.../translated/` | Shards C++, headers y `TITLE_SOURCE_MANIFEST.json` |
| `.../preparation.json` | Recibo de generación y hashes; no es un recibo de arranque |
| `~/mm3d-android/build/title-mm3d-672d13f/` | Objetos y biblioteca ARM64 |
| `local/android-title-stage/` | Módulo privado, comprobador, libc++ y hashes |
| `local/android-startup-stage/` | Comprobador de inicio, code.bin y manifiesto privado de memoria |
| `local/android-ctr-stage/` | Comprobador de servicios y referencias/hash de las entradas privadas |
| `local/android-logs/title-build.log` | Resultado incremental de compilación |
| `local/android-logs/title-*.json` | Resultado de carga en dispositivo |
| `local/android-logs/startup-*.json` | Ejecución real hasta el primer SVC y comparación tras reanudar |
| `local/android-logs/ctr-*.json` | Inicio real con servicios, hilos y acceso a RomFS |

La preparación comprueba que el directorio privado también esté excluido por Git
en la copia WSL. No se publica ningún archivo de estas rutas. El empaquetador del
APK gráfico mantiene su lista permitida de bibliotecas y no incorpora este módulo.

## Qué verifica cada etapa

La extracción estructural obtuvo **18 751 funciones**, **241 681 bloques** y
**1 258 192 instrucciones únicas**, sin bloques sin identificar. La auditoría
upstream pasó contra el contrato MM3D: esto comprueba cobertura y entradas
estructurales, no que la traducción reproduzca cada escena correctamente.

El generador utiliza el contrato de 256 shards con estrategia `affinity` y escribe
el inventario de hashes que consume el CMake upstream Android. Estas fuentes son
una generación privada para nuestro prototipo; no se presentan como un artefacto
publicado o una compilación cualificada de Moonfall Curse.

El comprobador usa **el cargador real upstream** (`ConfigureTitlePlugin`), no una
implementación alternativa. Verifica tabla ABI V2, observación de escrituras,
capacidad de salida reanudable, lista ordenada/sin duplicados de entradas,
presencia de la entrada del juego, revalidación de la misma ruta y rechazo de
una selección diferente después de consultar la ABI.
No llama a las funciones del juego. Un PASS de carga no equivale a arrancar MM3D.

## Resultado del 17 de noviembre de 2026

**Compilación y carga correctas en el moto g24 power** (salida 0). Se generaron
259 archivos privados con 18 751 funciones; el módulo ARM64 ocupa 141 695 960
bytes. Los tres ELF preparados tienen segmentos LOAD alineados a 16 KiB. Se
comprobaron las dos funciones de consulta ABI exportadas antes de enviarlos al
dispositivo. Una ejecución incremental reutilizó las fuentes y objetos.

La comprobación en el teléfono confirmó ABI V2, observación de escrituras,
capacidad de solicitar salida, 241 681 entradas ordenadas y únicas, entrada
`0x100000`, revalidación de la misma biblioteca y rechazo de una selección
diferente tras consultarla. La prueba negativa del módulo vacío también fue
rechazada. El módulo se carga como proceso del usuario shell de ADB; no se ha
incorporado al APK gráfico ni se han ejecutado funciones del juego.

Evidencia privada: `local/android-logs/title-20261117T215135776549Z.json` y
`local/android-logs/title-loader-negative.json`. SHA-256 de la biblioteca probada:
`2ac59c45990a824585e6af29836bbd2a3c603a0fe84c8222c90bc2d8b4beabf9`.
El inventario de fuentes y los hashes del comprobador/libc++ están en el informe
y en `local/android-title-stage/manifest.json`.

## Ejecución inicial real en el moto

**PASS el 17 de noviembre de 2026**, salida 0. `mm3d_startup_probe` carga la misma
biblioteca whole-AOT con el cargador upstream e inicializa nueve regiones de
memoria con el layout generado: texto y rodata protegidos, datos/BSS, pila, TLS
y regiones fijas CTR. Ejecuta desde `0x00100000` hasta el primer SVC y se detiene
antes de atenderlo. No usa handlers de servicios, recursos RomFS ni GPU.

Resultado en el moto g24 power:

- **292 449 bloques** ejecutados y **292 447 escrituras** registradas.
- Primer SVC: `0x21` (`CreateAddressArbiter` en el host upstream), PC `0x0010FDCC`.
  Se comprueba que la instrucción ARM de la imagen verificada coincide con el SVC.
- Cero salidas por fallo de memoria, instrucciones no admitidas o llamadas externas.
- La ejecución con un primer presupuesto de un bloque y reanudaciones de hasta
  4096 bloques llega al mismo SVC tras 73 llamadas. Coinciden todos los registros
  arquitectónicos y la huella del contenido de la memoria con la ejecución continua.
- Límite total de dos millones de bloques y timeout remoto de 60 segundos.
  Los cinco archivos transferidos se verifican también por SHA-256 en el teléfono.

Evidencia privada: `local/android-logs/startup-20261117T220115943912Z.json`.
El ejecutable probado tiene SHA-256
`0950e969a254062119a9a326b26d2ea467e58d0c45173e4696e199aacb02a2a5`.
El módulo del juego mantiene el hash indicado en la prueba ABI anterior.
El manifiesto y code.bin también son privados. El APK gráfico no cambia.

Esta ejecución cubre solamente el inicio anterior al primer servicio CTR.
Todavía no crea ese objeto de sincronización, ejecuta el planificador del
runtime, instala los observadores y parches MM3D, ni presenta una escena.

Los dos comprobadores comparten ahora la biblioteca estática del cargador.
La compilación ARM64, la prueba de inicio y la repetición aislada de
`test_title.py` de esta versión pasaron en el moto. La comprobación ABI confirma
241 681 entradas, observación de escrituras, capacidad de salida, revalidación
de la misma ruta y rechazo de cambiar de biblioteca después de consultarla.
Evidencia privada de la repetición: `local/android-logs/title-20261117T223444175994Z.json`,
salida 0, ejecutable SHA-256
`66fbb896a091809b326e12afe237e87dbf2426518293f3978c93c83dd9080092`.

## Primeros servicios CTR y planificador real

**PASS en el moto g24 power el 17 de noviembre de 2026**, salida 0. La prueba
`mm3d_ctr_probe` monta la imagen con `MountNativeA32ProcessImage` y usa
`NativeA32Process::Run` y `NativeA32CtrHostServices` upstream sin modificar sus
fuentes. Compila la variante `OOT3D_CTR_HOST_SERVICE_PICA_ONLY`, que permite
atender servicios sin dependencia directa del frontend gráfico/Vulkan.

Resultado: **1 166 633 bloques whole-AOT**, **64 SVC atendidos** y **tres hilos**
del juego, con cero fallos de memoria, instrucciones rechazadas o fallback.
Se verificó el resultado y el handle de `CreateAddressArbiter`. La secuencia
incluye conexión a `srv:`, límites de recursos, asignación y consulta de memoria,
creación de hilos y eventos, esperas y mutex, inicialización APT, `ndm:u`,
inicialización de `fs:USER`, apertura y lecturas reales de RomFS.

Esa ejecución se detuvo **por el límite deliberado de 64 SVC**, sin error.
Cada dispatch está limitado a
16 384 bloques; la ejecución completa tiene límites de bloques, llamadas y
30 segundos, además del timeout remoto de 60 segundos. Los reemplazos manuales
de funciones de OoT3D están desactivados para MM3D.

Para este diagnóstico temprano se pasa un registro vacío de observadores.
**No sustituye el registro MM3D exigido por el producto**: faltan las fronteras
de los observadores/parches y su instalación antes de integrar el host completo.
Ese proceso tampoco tenía puente PICA/backend GPU conectado, reloj de vblank
integrado en una ventana, controles físicos/táctiles ni salida de audio.

El módulo, code.bin, layout y RomFS se verifican por SHA-256 antes de enviarlos
y en el dispositivo. RomFS conserva su ventana de servicio upstream (IVFC con
desplazamiento de 4096 bytes), es de lectura y permanece en `extracted/`; no se
duplica en Git ni se incorpora al APK. Cada ejecución usa un directorio nuevo
`/data/local/tmp/mm3d-private-ctr-<UTC>` con modo 700. Los posibles datos de
guardado de la sonda quedan en `probe-savedata` dentro de ese directorio,
separados de partidas del usuario. Esta prueba inicial no contiene operaciones
de escritura de partidas.

Evidencia privada: `local/android-logs/ctr-20261117T225509977168Z.json`.
SHA-256 del comprobador:
`e01beccb4b24459442f332d4abb8e9d4de9f49033a0132208088580064485f7a`.
El módulo whole-AOT mantiene su hash anterior y el APK gráfico no se modifica.

Falta integrar servicios, observadores MM3D, recursos y puente de planes PICA
con el backend GLES dentro del host Android visible. También siguen pendientes
audio, controles, guardado, selector de archivos y configuración. La ROM y sus
recursos no cambian de licencia por haber sido traducidos.

## Puente PICA de inicialización

La sonda CTR enlaza ahora el frontend PICA del mismo checkout fijado y lo
conecta mediante `NativeA32CtrPicaBridge`, sin modificar upstream. Las escrituras
HW, incluidas sus máscaras, conservan estado y se comprueban por lectura de
retorno. El host conserva las selecciones de framebuffer y el estado de LCD;
registrarlos no produce una imagen.

El planificador incorpora una [corrección de cesión entre llamadas](ANDROID_SCHEDULER.md)
en una copia verificada del archivo dentro de la compilación. El checkout fijado
permanece limpio. La corrección tiene regresión sin ROM y control original.

Las listas PICA se decodifican con un consumidor que rechaza cualquier dibujo.
Una lista que solo cambia estado puede completarse y entregar las interrupciones
que genere el frontend. Si aparece un dibujo o falla la decodificación, la lista
falla y se descartan sus interrupciones pendientes: no se anuncia trabajo GPU
completado. Los comandos de memoria utilizan las copias/fills reales del host
CTR y sus interrupciones posteriores, con todos los indicadores de trabajo GPU
diferido desactivados. Esta ruta necesita revisión al integrar superficies
propiedad del renderizador GLES.

Antes de ejecutar el título, la sonda verifica escritura con máscara, rechazo de
direcciones desalineadas y máscaras de tamaño incorrecto, aceptación de estado
sin dibujo y rechazo de un disparo de dibujo. También comprueba que una lista
que solicita una interrupción y después intenta dibujar no publique esa
interrupción al fallar. El informe privado incluye los contadores, la última
lista inspeccionada y los metadatos del primer dibujo rechazado, si existe.

Este puente sigue siendo un diagnóstico de arranque: no conecta todavía el
consumidor de planes al backend GLES ni instala los observadores MM3D del
producto. El APK sintético permanece separado.

Los saltos de listas usan `Oot3dPicaPhysicalMemoryView::ReadCommandBuffer`
upstream. El mapa relaciona memoria física lineal `0x20000000` con el heap lineal
del manifiesto y VRAM `0x18000000` con su región `ctr_vram`. Se comprueban rangos
y mapeos antes de leer. El recibo registra las lecturas y sus errores; no publica
el contenido de los comandos.

Cuando todos los hilos esperan, la sonda puede avanzar el reloj virtual y
publicar muestras HID neutrales con las funciones upstream. Atiende primero
los vencimientos de esperas finitas, después las muestras y la ejecución del
invitado, y por último vblank. El reloj utiliza 268 111 856 ticks por segundo
y 60 refrescos por segundo, conservando el resto de la división, con un máximo
de 120 vblanks de diagnóstico. También siguen vigentes los límites de bloques,
llamadas y tiempo real. El informe distingue muestras, ticks y vblanks virtuales;
no representan FPS medidos, entrada táctil ni sensores físicos del moto.

## Primer diagnóstico del 18 de noviembre de 2026

Este resultado precede a la corrección de planificación descrita abajo.

La compilación ARM64 y el contrato sintético del puente pasaron en el moto g24
power. Pasaron también dos ejecuciones reales del título con el mismo módulo
privado y sin modificar las fuentes upstream:

| Límite SVC | Resultado | Bloques whole-AOT | Hilos | Ticks virtuales | Vblanks de diagnóstico |
| --- | --- | --- | --- | --- | --- |
| 256 | PASS, salida 0 | 1 704 158 | 6 | 5 782 318 | 1 |
| 4 096 | PASS, salida 0 | 1 952 599 | 6 | 22 673 878 | 5 |

Ambas ejecuciones atendieron todos sus servicios y terminaron por `svc_limit`,
con cero fallos de memoria, instrucciones rechazadas o fallback. La comprobación
de `CreateAddressArbiter` y el contrato del puente también pasaron.

Avance gráfico verificado antes de ese límite:

- **68 escrituras HW**, cuatro con máscara, comprobadas por lectura de retorno.
- Una lista PICA de **29 824 bytes / 7 456 palabras**, con **6 590 escrituras de
  registros y ningún dibujo**. El frontend conserva su estado y el host recibe
  la interrupción P3D generada, una vez completada la lista.
- Un vaciado de caché y una transferencia de imagen completada mediante la
  implementación CPU del host, sin anunciar trabajo diferido a una GPU.
- En la ejecución de 4 096 SVC: **16 muestras de pad, 7 de acelerómetro y 7 de
  giroscopio**, todas neutrales; 679 vencimientos de esperas finitas atendidos.

**Límite observado:** las últimas **3 016 llamadas consecutivas** son
`SleepThread(0)` del hilo principal, PC `0x00160EB8`. En esa secuencia permanece
ejecutable y el reloj de esta sonda, que avanza cuando todos esperan, queda en
22 673 878 ticks (aproximadamente 84,57 ms virtuales). El PASS demuestra cobertura
de servicios hasta el límite solicitado; no demuestra progreso del juego durante
esa repetición. Ampliar solamente el límite no resuelve esa espera activa.

Ese resultado motivó la revisión de prioridades y planificación. En aquella
ejecución no se había observado un dibujo real. La corrección posterior supera
esa espera; todavía no se presenta una escena, audio o entrada física.

Evidencias privadas:
`local/android-logs/ctr-20261118T152151426061Z.json` y
`local/android-logs/ctr-20261118T152250111172Z.json`.
SHA-256 del comprobador probado:
`168deb5e46cc95d26e70384a3bf1481d9c2d297fcd2a736069c223f6a9354403`
(20 308 064 bytes, LOAD de 16 KiB). El módulo whole-AOT conserva su hash del
17 de noviembre. Los seis archivos de la segunda ejecución se reutilizaron
mediante copias dentro del teléfono y se verificaron de nuevo por SHA-256.
Cada ejecución conserva su directorio y posibles guardados separados.

## Bloqueo de hilos corregido y primera orden de dibujo

**Validado en el moto g24 power el 18 de noviembre de 2026.** El fallo de
`SleepThread(0)` se reproduce con el archivo original y desaparece con la
corrección, tanto en la [regresión sin ROM](ANDROID_SCHEDULER.md) como en el
arranque whole-AOT real. No se cambian las prioridades ni se parchean las
instrucciones del juego.

La sonda nueva obtiene **PASS hasta 1 596 SVC**, salida 0, con **2 148 970
bloques**, **ocho hilos** y cero fallos de memoria, instrucciones rechazadas o
fallback. Antes del primer dibujo se verifican:

- Configuración de los framebuffers de las pantallas 0 y 1.
- Siete listas PICA completadas sin dibujos, con 8 976 escrituras de registros
  acumuladas y siete interrupciones publicadas por el frontend.
- Cuatro lecturas de búferes de salto, sin errores, con traducción física/virtual
  upstream; ambas listas enlazadas pueden leerse de nuevo.
- Una DMA, dos comandos de relleno de memoria, dos transferencias de imagen y
  tres vaciados de caché completados mediante el host.
- 31 279 716 ticks virtuales, siete vblanks de diagnóstico y entrada neutral:
  24 muestras de pad, 11 de acelerómetro y 11 de giroscopio.

Al solicitar 4 096 SVC, la ejecución se detiene en la **llamada 1 597**, hilo 4,
al decodificar la **primera orden de dibujo real**. Captura un dibujo sin índices,
con programa de vértices de 512 palabras y 75 palabras de swizzle. El consumidor
devuelve `PICA draw requires the Android GLES consumer` y la sonda conserva
**FAIL, salida 1**, con 2 149 053 bloques y cero fallos de memoria/instrucciones.
El paquete queda identificado, pero no se ha ejecutado en GLES ni presentado.
Las primeras 1 596 entradas del historial coinciden exactamente con la prueba
positiva independiente.

Evidencias privadas:

- Prefijo positivo: `local/android-logs/ctr-20261118T162558203001Z.json`.
- Límite de dibujo: `local/android-logs/ctr-20261118T162450427505Z.json`.
- Regresión y control del planificador: `local/android-logs/scheduler-20261118T162724439071Z.json`.

SHA-256 del comprobador real probado:
`d1a58ba2adad3dade2a92d3b8217da76cedb6824c321da8e43f4e23175dcfd8e`
(23 340 544 bytes, LOAD de 16 KiB). El módulo del juego conserva su hash anterior.
Los seis archivos de ambas ejecuciones están verificados por SHA-256, con
directorios de prueba/guardado nuevos. La ROM, los recursos, las fuentes
traducidas y el módulo permanecen fuera de Git y del APK sintético.

El siguiente paso gráfico es consumir ese paquete mediante la cola de recursos,
los planes PICA y el backend GLES, con sus comprobaciones de estados y memoria.
Siguen pendientes los observadores MM3D obligatorios del producto, audio,
controles y la integración con la ventana Android.

## Sonda EGL del primer dibujo, compilada y pendiente del moto

La [sonda integrada del primer dibujo](ANDROID_NATIVE.md#sonda-integrada-del-primer-dibujo)
ya une el arranque real con el consumidor GLES y captura fuera de pantalla.
Tiene su propio ejecutable e inventario privados. Su contrato pasa en Mesa con
datos sintéticos; todavía no hay una nueva ejecución de MM3D en el moto.

```powershell
wsl -d Ubuntu -- bash tools/android/build_first_draw.sh
python -B tools/android/test_ctr.py --first-draw --reuse-report local/android-logs/ctr-20261118T162558203001Z.json
```

El resultado, incluso una captura parcial de una prueba fallida, queda en
`local/android-logs/first-draw-<UTC>.json` y `.ppm`. Una captura privada no equivale
a presentación en una Activity. Se mantienen los límites de importación de
memoria, el registro diagnóstico sin observadores MM3D y la detención tras el
primer dibujo; no se continúa jugando sin coherencia CPU/GPU.

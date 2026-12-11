# Cesión de hilos entre llamadas al runtime

La sonda de arranque llama a `NativeA32Process::Run(16384, 1)` para observar cada
SVC. En TriAevum `672d13f`, `Run` aplicaba el resultado del servicio, seleccionaba
el siguiente hilo y después comprobaba el límite de transiciones. Al alcanzar
ese límite devolvía el control sin ejecutar el hilo seleccionado. La siguiente
llamada seleccionaba otra vez y había perdido la cesión pendiente.

El efecto se comprobó en el moto: el hilo principal y el trabajador preparado
tenían prioridad 48, pero el principal repetía `SleepThread(0)`. La espera del
juego consultaba una bandera de finalización; no requería cambiar su código ni
la fecha del sistema. El reloj detenido era una consecuencia del bloqueo de la
sonda, no evidencia suficiente para atribuirlo a una política temporal del juego.

## Corrección integrada

`ports/android/title_module/scheduler_boundary.cmake` verifica SHA-256 del archivo
original `oot3d_native_a32_process.cpp`:

`138aee0223c1c2c24104f3d6ef3b300e4ed93935a9e553fabedf20966195ab47`

Exige exactamente las dos continuaciones esperadas y genera una copia en el
directorio de compilación. Cuando se alcanza el presupuesto, devuelve el
resultado antes de seleccionar otro hilo; conserva así la cesión para la
siguiente llamada. Se aplica a las continuaciones de SVC y fallback.

El checkout upstream permanece limpio. Se mantienen las prioridades y las
instrucciones del juego. El módulo whole-AOT tampoco cambia. El informe CTR
registra `scheduler_yield_boundary_fix=true` y las prioridades, entradas y
registros de los hilos para diagnosticar futuras esperas.

## Regresión sin ROM

La prueba usa un protocolo sintético de tres hilos:

1. El principal (0, prioridad 48) cede mientras espera al trabajador.
2. El trabajador (1, prioridad 48) completa su trabajo y termina.
3. El principal observa la finalización y termina.
4. Solo entonces se ejecuta el hilo de menor prioridad (2, prioridad 50).

El orden de servicios debe ser `[0, 1, 0, 2]` con presupuestos de 1, 2, 7 y 64
transiciones. Se compilan dos ejecutables del mismo caso: uno con la corrección
y otro con el archivo original como control. El control debe reproducir el fallo
con presupuesto 1 y pasar los otros casos. El comprobador global solo devuelve
éxito si se cumplen ambas condiciones.

Con el proyecto de sondas ya configurado:

```powershell
wsl -d Ubuntu -- bash tools/android/build_scheduler.sh
python -B tools/android/test_scheduler.py
```

La configuración inicial puede hacerse con `build_title.sh --probe-only`: estas
pruebas no necesitan ROM, code.bin, RomFS ni módulo del juego. Requieren el
checkout fijado, el NDK y las dependencias de compilación existentes.
Se preparan únicamente los dos comprobadores y libc++; se verifica ELF64 ARM64,
LOAD de 16 KiB y SHA-256 local/remoto. Se ejecutan por ADB en un directorio nuevo.

**PASS en el moto g24 power el 18 de noviembre de 2026.** La versión corregida
obtuvo el orden esperado en los cuatro presupuestos. El control original repitió
el hilo 0 durante sus 32 llamadas permitidas con presupuesto 1, reproduciendo el
fallo; con 2, 7 y 64 obtuvo el orden esperado.

Evidencias locales: `local/android-logs/scheduler-20261118T161852709870Z.json` y
`local/android-logs/scheduler-20261118T162724439071Z.json` (repetición con los
artefactos finales de esta fase).
La regresión usa el despachador de registro sintético; la sonda real conserva la
ruta whole-AOT. La [guía del módulo](ANDROID_TITLE_MODULE.md) registra su validación
con el juego y los límites gráficos que quedan pendientes.

<div align="center">

<img src="docs/assets/majoras-android-banner.svg" alt="Majora's Mask 3D para Android: luna, bosque y reloj sobre un fondo morado y dorado" width="100%">

# Majora's Mask 3D · Android

**Un viaje de Termina al bolsillo.**

Recompilación nativa de *The Legend of Zelda: Majora's Mask 3D* para Android ARM64.

![Estado: en desarrollo](https://img.shields.io/badge/Estado-En_desarrollo-7655B5?style=flat-square)
![Objetivo: moto g24 power](https://img.shields.io/badge/Objetivo-moto_g24_power-315D50?style=flat-square)
![Arquitectura: ARM64](https://img.shields.io/badge/Android-ARM64-C6A866?style=flat-square)
![Renderizador: OpenGL ES 3.2](https://img.shields.io/badge/Renderizador-OpenGL_ES_3.2-7655B5?style=flat-square)

[Avances y pruebas](docs/ANDROID_NATIVE.md) · [Plan de desarrollo](docs/ROADMAP.md) · [Preparar Windows](docs/WINDOWS_VSCODE.md)

</div>

> **En desarrollo: todavía no hay un APK jugable.** El juego real llega a su primera orden de dibujo en el moto. La nueva sonda que conecta ese dibujo a GLES está compilada y probada con datos sintéticos en Mesa; falta ejecutarla con MM3D en el teléfono.

## La aventura hasta ahora

El objetivo obligatorio es el **moto g24 power**, con Android 14, ARM64 y Mali-G52. La base es **TriAevum / Moonfall Curse**, fijada en [`672d13f`](config/android-base.json). La ruta gráfica usa **OpenGL ES 3.2**: el Vulkan 1.1 del teléfono no cumple los requisitos Vulkan 1.2 del renderizador upstream.

| Hito | Resultado verificado | Dónde se probó |
| :--- | :--- | :--- |
| Servicios y shaders | Servicios/cargador, TEV generado y las 16 operaciones lógicas RGBA8 | moto g24 power, 16–17 nov. 2026 |
| Ventana Android | APK técnico con textura animada; pausa, regreso y recreación de contexto | moto g24 power, 17 nov. 2026; contenido sintético |
| Módulo nativo MM3D | Módulo ARM64 real, ABI V2; 18 751 funciones traducidas localmente | Cargador en el moto |
| Planificador e inicio CTR | Regresión corregida; 8 hilos, 1 596 servicios atendidos y 2 148 970 bloques | MM3D real en el moto, 18 nov. 2026 |
| Primer dibujo del juego | Se alcanza la orden PICA; aquella ejecución se detuvo al necesitar el consumidor GLES | MM3D real en el moto, 18 nov. 2026 |
| Paquetes PICA → GLES | Geometría, shaders, mipmaps, LUT, formatos nativos y capturas GPU | Pruebas sintéticas en WSL / Mesa, 10 dic. 2026 |
| Sonda integrada del primer dibujo | Compilación ARM64 y contrato EGL con lectura de píxeles correctos | Compilada; contrato sintético en Mesa. **Prueba del juego en el moto pendiente** |

### El último límite confirmado en el teléfono

**Sí pasó de `CreateAddressArbiter` (SVC `0x21`).** La ejecución real más avanzada llegó al servicio número **1 597**, un `SendSyncRequest` (SVC `0x32`) de `gsp::Gpu`, y se detuvo con este diagnóstico:

```text
TRIAEVUM_HOST_REQUEST_UNSERVED svc=0x32 pc=0x164f38 thread=4 request="SendSyncRequest:gsp::Gpu:TriggerCmdReqQueue:PICA draw requires the Android GLES consumer" detail=0xc0000
```

Ese resultado corresponde al **18 de noviembre**, antes de integrar la nueva sonda EGL. No hay una imagen del juego validada en el teléfono. La [guía del módulo](docs/ANDROID_TITLE_MODULE.md) conserva los resultados y límites; la [guía Android](docs/ANDROID_NATIVE.md#sonda-integrada-del-primer-dibujo) explica la integración posterior.

## Próximo hito

1. Ejecutar la sonda integrada con MM3D en el moto y verificar su primer dibujo fuera de pantalla.
2. Completar estados PICA y coherencia de memoria CPU/GPU para sostener los dibujos siguientes.
3. Llevar el juego a la ventana Android e incorporar controles, audio y guardado.
4. Validar escenas, estabilidad y rendimiento en el dispositivo objetivo.

El menú de inicio, la configuración, los controles táctiles y el soporte para mandos forman parte del [plan](docs/ROADMAP.md). El APK visible actual demuestra la ventana y el backend con datos sintéticos.

## Taller de desarrollo

La compilación nativa se realiza con **WSL / Ubuntu y Android NDK r29**. La [guía Android](docs/ANDROID_NATIVE.md#preparar-las-herramientas) documenta dependencias y preparación; la [guía de Windows](docs/WINDOWS_VSCODE.md) cubre VS Code y ADB.

**Sondas de compatibilidad y renderizador:**

```powershell
wsl -d Ubuntu -- bash tools/android/build_native.sh
python -B tools/android/test_device.py
```

**APK gráfico sintético:**

```powershell
python -B tools/android/build_window_apk.py
python -B tools/android/test_window_app.py --install
```

**Sonda privada del primer dibujo de MM3D**, después de preparar el módulo y los recursos locales según la [guía del módulo](docs/ANDROID_TITLE_MODULE.md):

```powershell
wsl -d Ubuntu -- bash tools/android/build_first_draw.sh
python -B tools/android/test_ctr.py --first-draw
```

Esta última sonda genera una captura privada fuera de pantalla; todavía no presenta el juego en la Activity. Los informes y capturas se guardan en `local/`, fuera de Git.

## El mapa del proyecto

| Ruta | Contenido |
| :--- | :--- |
| [`ports/android/renderer/`](ports/android/renderer/) | Backend GLES, formatos, recursos y consumidor de paquetes PICA |
| [`ports/android/title_module/`](ports/android/title_module/) | Integración del módulo nativo, servicios CTR y primer dibujo |
| [`ports/android/compat_probe/`](ports/android/compat_probe/) | Sondas y contratos con datos sintéticos |
| [`tools/android/`](tools/android/) | Compilación, preparación local y ejecución de pruebas |
| [`config/android-base.json`](config/android-base.json) | Commit upstream y receta de referencia |
| [`docs/`](docs/) | Evidencias documentadas, decisiones y pasos reproducibles |

<details>
<summary><strong>Consultar las guías</strong></summary>

- [Compatibilidad Android y resultados gráficos](docs/ANDROID_NATIVE.md)
- [APK de prueba y ciclo de vida de la ventana](docs/ANDROID_WINDOW_APP.md)
- [Módulo MM3D, servicios CTR y arranque real](docs/ANDROID_TITLE_MODULE.md)
- [Corrección y regresión del planificador](docs/ANDROID_SCHEDULER.md)
- [Base técnica](docs/TECHNICAL_BASE.md)
- [Verificación de región, descifrado y hashes](docs/ROM_VERIFICATION.md)
- [Fases y criterios de validación](docs/ROADMAP.md)

</details>

## Tu copia del juego permanece local

La copia verificada es **Majora's Mask 3D Europa Rev 1**, descifrada: `CTR-P-AJRP`, programa `0004000000125600`, build `1.1.0`. Los hashes de `code.bin`, ExHeader y RomFS coinciden con la receta fijada de TriAevum; véase la [auditoría](docs/ROM_VERIFICATION.md). Los requisitos USA v1.1 de MM3D-PC corresponden a otra base.

Para extraer los archivos desde la copia local en `roms/`:

```powershell
python tools/extract_mm3d_rom.py
```

**Este repositorio no distribuye la ROM, recursos extraídos, código traducido del juego ni el módulo binario privado.** `.gitignore` excluye `roms/`, `extracted/`, `local/`, `private/`, `generated/`, `source/`, formatos de ROM, binarios y capturas del primer dibujo. Cada persona prepara sus recursos localmente.

---

<div align="center">

Proyecto de la comunidad, sin afiliación con Nintendo.

Basado en [TriAevum / Moonfall Curse](https://github.com/coccofresco/TriAevum). Las integraciones deben conservar GPL-3.0-or-later y las atribuciones de sus componentes; iMMERSE/MXAO queda excluido por el alcance de su permiso upstream. [Licencias del renderizador](ports/android/renderer/licenses/) · [Licencias de la ventana](ports/android/window_app/licenses/)

*Ilustración vectorial original para este repositorio; no contiene recursos extraídos del juego.*

</div>

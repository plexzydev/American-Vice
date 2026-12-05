---
name: modificar-no-rehacer
description: Regla de trabajo de American Vice para CUALQUIER cambio de codigo, scripts, configuracion o documentos del proyecto. Usar siempre antes de editar, corregir, ampliar, refactorizar o "arreglar" algo que ya existe (C++, Python de Blender/Unreal, .ini, .json, .md). Obliga a ubicar la pieza en el mapa del proyecto y a modificarla en el lugar, en vez de borrar y rehacer desde cero.
---

# Modificar, no rehacer

El dueno del proyecto pidio que el codigo existente se **modifique en el lugar**. Borrar un archivo o sistema y escribirlo de nuevo desde cero esta prohibido salvo que el lo pida de forma explicita.

## Pasos

1. **Ubicar antes de abrir.** Leer `Docs/ProjectMap.md` (mapa visual: modulos, clases, dependencias, herramientas, contenido). Buscar ahi la clase o script que hay que tocar. Abrir solo los archivos que el mapa senala; no recorrer el proyecto archivo por archivo.
2. **Leer lo que se va a tocar.** Solo la funcion, clase o seccion afectada y sus llamadores directos.
3. **Cambiar lo minimo.** Usar `Edit` sobre el texto existente. Conservar nombres, firmas, estructura de carpetas, comentarios y estilo (comentarios en espanol sin acentos, ASCII).
4. **Respetar los contratos.** Interfaces de `AVCore`, nombres de `FAVAnimNames`, columnas de `AnimCatalog.csv`, nombres de huesos y rutas `/Game/AV/...` no se cambian sin actualizar a todos los que los usan.
5. **Agregar al lado, no encima.** Si hace falta algo nuevo, se agrega un archivo/clase nuevo junto a lo existente; lo viejo se deja funcionando hasta que lo nuevo este probado.
6. **Verificar.** Compilar y correr las pruebas (`Tools/Scripts/build.ps1`, `Tools/Scripts/run_tests.ps1`).
7. **Actualizar el mapa.** Si se agregaron o renombraron clases, scripts o carpetas: `python Tools/ProjectMap/generate_project_map.py`.

## Cuando SI se puede reescribir

- El usuario lo pide con esas palabras.
- El archivo es generado (por ejemplo `Docs/ProjectMap.md`, mapas `L_AV_*` creados por script, FBX de `Art/Export`): se regenera con su herramienta, no se edita a mano.

## Senales de que se esta haciendo mal

- Se va a usar `Write` sobre un archivo de codigo que ya existe.
- Se va a borrar una carpeta de `Source/` o `Tools/`.
- El diff toca muchas mas lineas que las que pide el cambio.

En esos casos: parar, y hacer el cambio como edicion puntual.

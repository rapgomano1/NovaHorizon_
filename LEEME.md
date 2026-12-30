# Nova Horizon (nombre provisional) - Etapa 1
## Obtener el VST3 y el instalador
1. Crea un repositorio nuevo en GitHub y sube TODO el contenido de esta carpeta (incluida .github).
2. Pestaña Actions > build > Run workflow (o se inicia al subir).
3. Descarga "NovaHorizon-Windows": contiene NovaHorizon_Setup.exe y el VST3.
Si falla, copia el error del registro y envíalo.

Local: Visual Studio 2022 + CMake + Git:  cmake -B build -A x64  y  cmake --build build --config Release
## Uso en FL Studio
Instala, abre Options > Manage plugins > Find installed plugins y añade Nova Horizon como instrumento.
## Licencia
JUCE tiene licencia propia (AGPLv3 o comercial): revísala antes de distribuir.

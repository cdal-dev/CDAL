<!-- translated from PORTING_GUIDE.md @ b232fa99 -->
# Pasar tu mod .asi a CDAL, paso a paso

> Esta página se tradujo automáticamente. La [versión en inglés](../PORTING_GUIDE.md) es la referencia; avisa de un error en #porting-help en el Discord de CDAL. Las páginas enlazadas están en inglés, salvo las marcadas en español.

Esta guía lleva un mod `.asi` de Crimson Desert de «guarda sus propios patrones de bytes y se rompe con cada actualización del juego» a «está en CDAL, probado, inscrito y sobrevive a las actualizaciones del juego». Tú eliges cómo hacer el port en sí; los pasos de antes y de después son los mismos para todas las formas. Los plugins de BSX y los scripts de BSX Lua tienen sus propias guías ([BSX](../../../bsx/README.md), [BSX Lua](../../../bsx/lua/README.md)).

Las capturas muestran CDAL Companion en modo básico, en inglés, portando un pequeño mod de ejemplo llamado Lantern Tweaks. Los números naranjas de una imagen corresponden a los del texto.

## Qué cambia para ti

Hoy tu mod seguramente encuentra el código del juego con patrones de bytes (`48 8B 05 ?? ?? ?? ??`) y hace hook con MinHook, SafetyHook o Detours. Cuando el juego se actualiza, un patrón deja de coincidir y publicas una versión nueva.

Con CDAL:

1. Cada sitio de `CrimsonDesert.exe` que usa tu mod tiene un **ID** permanente, como `StatusComponent::ApplyStatDelta`. Tu mod le pide el ID a CDAL y recibe la dirección para la versión del juego que se esté ejecutando.
2. Cuando el juego se actualiza, los datos de CDAL se actualizan una vez, y todos los mods que usan el ID siguen funcionando. **No recompilas ni vuelves a subir tu mod por una actualización del juego.**
3. Si CDAL no encuentra un ID, tu mod desactiva solo la función que lo necesita, con una línea en su registro. Nada se bloquea.
4. Tus hooks pasan por el gestor de hooks compartido de CDAL, así que dos mods que hacen hook en la misma función siguen funcionando los dos.

## Elige cómo portar

| Forma | Lo que haces | Elígela si |
|---|---|---|
| **A. CDAL Companion** | Studio analiza el mod, configura CDAL en una copia, te da el código que pegar para cada hook, comprueba, compila y lo instala. | Quieres ver cada cambio y no usas un agente de IA. Las capturas siguen esta forma. |
| **B. Tu agente de programación con IA** | Claude Code, Codex, Cursor o Copilot hace los cambios de código siguiendo las reglas de CDAL para agentes. Tú respondes a sus preguntas y revisas. | Ya usas un agente de IA. |
| **C. A mano** | Sigues tú mismo el procedimiento para portar y sus recetas. | Prefieres no instalar Studio, o la compilación es poco habitual. |
| **D. El mantenedor de CDAL** | Compartes el código; el mantenedor lo porta, compila y prueba. | Prefieres no portarlo tú. |

Puedes combinarlas: por ejemplo, analizar con Studio, dejar que un agente porte y luego usar Comprobar y Compilar de Studio.

## Antes de empezar

Necesitas:

1. **El juego, con Ultimate ASI Loader y CDAL instalados** ([Instalar CDAL](QUICKSTART.md)).
2. **El SDK de CDAL**: `CDAL-SDK-<version>.zip` de las [versiones](https://github.com/cdal-dev/CDAL/releases), descomprimido en su propia carpeta fuera del juego, como `C:\CDAL-SDK`, nunca en `bin64`. Su carpeta `tools` tiene `cdal-studio.exe`, la línea de comandos de Studio ([STUDIO.md](../STUDIO.md#the-command-line)).
3. **El código de tu mod**, y Visual Studio 2022 o sus Build Tools con «Desktop development with C++». ¿Solo tienes el `.asi` compilado? Mira [Only have the .asi?](../STUDIO.md#only-have-the-asi).
4. **Para la forma A (y la B desde Studio): CDAL Companion** (abajo, Studio), `CDAL-Companion-<version>-setup.exe` de la misma página de versiones ([Install](../STUDIO.md#install)).
5. **Para la forma B: tu agente de IA**, instalado y con la sesión iniciada.

Haz una copia de seguridad de tu código o haz commit antes. Studio trabaja en una copia, pero un agente o tus propios cambios modifican tu carpeta.

## Paso 1. Analiza tu mod

El análisis lee tu código, no cambia nada y busca en CDAL cada dirección del juego que usa tu mod.

**Con Studio:** abre CDAL Companion y elige la carpeta de tu mod en **Portarlo con mi agente de IA** ① (forma B) o **Portarlo yo mismo, sin IA** ② (forma A), o arrastra la carpeta a la ventana. Si un recuadro arriba dice que hay que arreglar algo en este PC, haz clic primero en **Muéstramelo**.

![El Inicio de CDAL Companion en modo básico, con las tres formas de pasar a CDAL](../img/porting/studio-home.png)

**Sin Studio:** ejecuta `tools\cdal-studio.exe scan <your mod's source> -o cdal-port-scan.md` desde el SDK, o `python -B -m cdal_tools port-scan <your mod's source> -o cdal-port-scan.md` desde su carpeta `python`.

![La página Portar: 2 de 4 direcciones están en CDAL, una desapareció del juego, una aún no está en CDAL](../img/porting/studio-port.png)

El resultado tiene cuatro partes:

1. **En CDAL:** ① direcciones con un ID de CDAL. Se portan tal cual.
2. **Aún no está en CDAL:** ② el juego todavía tiene el código, pero CDAL no tiene ID. El paso 2 lo resuelve.
3. **Desaparecidos del juego:** ③ tus bytes coinciden con código que el juego actual ya no tiene. Esa parte de tu mod ya no funciona, con o sin CDAL; el paso 3 muestra qué usar en su lugar.
4. **Llamadas de hook o parche:** ④ cada llamada a MinHook, SafetyHook, Detours o `VirtualProtect` que pasa a los hooks de CDAL.

En Studio, escribe también el nombre de tu mod tal como lo conocen los jugadores ⑤. Será el propietario de cada hook.

## Paso 2. Resuelve las direcciones que CDAL no tiene

| La dirección es | Haz esto |
|---|---|
| Algo que otros mods también podrían usar: una función conocida, un singleton, un desplazamiento de estructura | **Pide un ID de CDAL** ([REQUEST_IDS.md](../REQUEST_IDS.md)). En Studio: **Buscar y pedir ID** en **Aún no está en CDAL**. |
| Algo que solo necesita tu mod: la instrucción exacta que parcheas, una lista larga de sitios | **Ponla en el paquete de direcciones de tu mod** ([PACKS.md](../PACKS.md)). |

Mientras esperas un ID, porta todo lo demás. La función que lo necesita se queda desactivada con una línea en el registro; cuando se añade el ID, lo añades a esa función ([Getting a new ID](../MOD_AUTHORS.md#getting-a-new-id)).

## Paso 3. Porta el código

Elijas la forma que elijas, el resultado sigue las mismas reglas ([AGENTS.md](../../../AGENTS.md#the-rules) las da con sus motivos):

- `DllMain` solo comprueba que se ejecuta en `CrimsonDesert.exe` e inicia un hilo. CDAL arranca en ese hilo.
- Cada función llama a `require()` una vez, con todos los ID que usa. Si falla, solo esa función se desactiva, con una línea en el registro.
- No queda en el código ninguna dirección del juego, RVA ni patrón de bytes.
- Cada hook y parche sobre código del juego pasa por los hooks de CDAL, con el nombre de tu mod como propietario.
- La compilación define `CDAL_SHARED`, enlaza `cdal.lib` y nunca incluye `cdal.dll`.

### Forma A: con CDAL Companion

En la página Portar, abre **Sin agente** en **Siguiente: portarlo** y haz clic en **Configurarlo por mí**. Studio hace una copia, `<your folder>-cdal`, configura en ella el arranque y la compilación de CDAL y abre **Comprobar**. **Falta por portar** ① enumera entonces cada sitio de tu código con el código que pegar ②; guarda el archivo y el elemento se marca solo ③. [Next: port it](../STUDIO.md#next-port-it) tiene todos los detalles.

![Comprobar tras Configurarlo por mí: quedan cuatro sitios por portar, cada uno con el código que pegar](../img/porting/studio-check-todo.png)

Nombra cada función en `cdal_port::require("Feature", …)` con palabras que conozcan los jugadores, como `"Half damage"`: el nombre aparece en tu registro y en el tablero de estado.

### Forma B: con tu agente de IA

Desde Studio: en la página Portar, abre **Con un agente de IA** y haz clic en el botón de tu agente. Sin Studio: descomprime el SDK en la carpeta de tu mod como `third_party/cdal-sdk/` y pide al agente que porte el mod siguiendo `third_party/cdal-sdk/AGENTS.md`. Revisa la tabla de funciones e ID que muestra antes de que cambie el código, y revisa el resultado como cualquier pull request. [Using an AI coding agent](../MOD_AUTHORS.md#using-an-ai-coding-agent) tiene la petición exacta.

Desde Studio, Claude Code y Codex portan en su propia ventana **CDAL port**: responde al agente allí. Studio solo observa ([Next: port it](../STUDIO.md#next-port-it)).

### Forma C: a mano

Sigue [PORTING.md](../../agents/PORTING.md), escrito tanto para agentes como para personas: añade el SDK a la compilación, mueve el arranque a un hilo, relaciona cada dirección con un ID, un `require()` por función, y sustituye cada hook, parche y búsqueda por su receta. [examples/hello_cdal](../../../examples/hello_cdal/hello_cdal.cpp) y [examples/shared_hooks](../../../examples/shared_hooks/shared_hooks.cpp) son mods completos de los que copiar.

### Forma D: lo porta el mantenedor de CDAL

En Studio, haz clic en **Abrir el formulario** en **Pedir al mantenedor de CDAL que lo porte**, o usa el formulario **Port my mod** en GitHub, o pregunta en Discord. Comparte el código; lo recibes probado, y no se publica nada sin tu visto bueno ([We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you)). Luego sigue en el [paso 6](#paso-6-pruébalo-en-el-juego).

## Paso 4. Comprueba el port

**Con Studio:** haz clic en **Comprobar**. Comprueba las reglas de CDAL cada vez que guardas, así que déjalo abierto junto a tu editor. Arregla cada línea roja; cuando diga **Listo para publicar** ①, se cumplen las reglas del paso 3. **Para la página y el README de tu mod** ② da la línea «Requires CDAL x.y» para el paso 7.

![Comprobar tras el port: no queda nada por portar, todas las comprobaciones pasan, la línea para la página de tu mod y el botón Compilar](../img/porting/studio-check-done.png)

**Sin Studio:** ejecuta `tools\cdal-studio.exe check <your port>`. Con un agente, pídele que rellene la lista «Done means» de [AGENTS.md](../../../AGENTS.md#done-means) y que ejecute esta comprobación.

## Paso 5. Compílalo y ponlo en el juego

**Con Studio:** en **Comprobar**, haz clic en **Compilar** ③ y luego en **Ponerlo en el juego** ④. Studio copia el mod en `bin64` y antes mueve un archivo antiguo con el mismo nombre a `bin64\CDAL\backup\mods`. Una versión antigua con otro nombre de archivo la quitas tú.

**Sin Studio:** compila como siempre (Release, x64) y copia el `.asi` en `bin64`, o ejecuta `tools\cdal-studio.exe build <your port> --install`.

Nunca copies `cdal.dll` en tu salida ni en el zip de tu mod: los jugadores instalan CDAL una vez para todos sus mods.

## Paso 6. Pruébalo en el juego

1. Asegúrate de que la versión antigua sin portar no está en `bin64`.
2. Abre el **Registro en directo** en Studio (desde Comprobar), o `bin64\CDAL\hooks.log` después de jugar, o ejecuta `tools\cdal-studio.exe hooks --owner "Your Mod"`.
3. Inicia el juego, carga una partida y usa cada función una vez.
4. En el registro, cada uno de tus hooks tiene una línea `hook` con `owner=<your mod's name>` ①, y ninguna línea `refused` ② nombra tu mod. Un rechazo dice por qué: un ID sin dirección en esta versión del juego, o un conflicto que nombra el otro mod.

   ![El registro en directo siguiendo hooks.log: hooks con sus propietarios y cadenas](../img/porting/studio-livelog.png)

5. El registro propio de tu mod (`<YourMod>.asi.cdal.log` para un port configurado por Studio) empieza por `CDAL <game version>`. Una línea «off» solo es normal para una función que espera un ID nuevo.
6. Si otro mod hace hook en la misma función que el tuyo, ejecuta los dos. `hooks.log` los muestra en una sola cadena, como `chain: Other Mod(0) > Your Mod(0)`.
7. Si te atascas o quieres comentarios, publica `CDAL\hooks.log` y el registro de tu mod en #porting-help en Discord.

Si el juego se bloquea, adjunta `bin64\CDAL\crash-<date>-<time>-<number>.txt` a tu informe ([REPORTING.md](../REPORTING.md)).

## Paso 7. Publícalo

1. **Publica solo tu mod** (`.asi`, y su archivo de ajustes si lo tiene), nunca `cdal.dll` ni la carpeta `CDAL\`.
2. **Di qué CDAL necesita**: pon la línea del paso 4 en tu descripción y tu registro de cambios ([What to ship](../MOD_AUTHORS.md#what-to-ship) sin Studio).
3. **En Nexus Mods**, añade CDAL como requisito del archivo nuevo ([On your Nexus Mods page](../MOD_AUTHORS.md#on-your-nexus-mods-page)).
4. Si una función espera un ID nuevo, di qué datos de CDAL necesita.
5. Mueve tu último archivo sin CDAL a **Old versions**.

## Paso 8. Inscríbelo

Inscribirlo pone tu mod en el tablero de estado de los mods, para que todos vean si sigue funcionando tras cada actualización del juego. En Studio, haz clic en **Inscribir**, revisa los nombres ① ② y pega el código que copia ③ en el formulario de Discord. Sin Studio es un solo comando. [Inscribir un mod](ENROLL.md) tiene las dos formas.

![Inscribir: las funciones leídas del código, su estado en el juego actual y el botón del formulario de inscripción](../img/porting/studio-enroll.png)

## Después de una actualización del juego

No haces nada, salvo que tu mod tenga su propio paquete de direcciones o use código que el juego borró. Los jugadores ejecutan `Update CDAL.cmd` cuando salen los datos nuevos. [Qué pasa cuando el juego se actualiza](GAME_UPDATES.md) cubre cada caso.

## Conseguir ayuda

- **Preguntas sobre portar:** #porting-help en Discord, con tu análisis o la lista de Comprobar de Studio, y `CDAL\hooks.log`.
- **Solicitudes de ID:** #porting-help con la etiqueta ID request, o el formulario **Request an ID** en GitHub.
- **Que te lo porten:** el formulario **Port my mod** ([We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you)).
- **Algo se rompió:** `Collect report.cmd` en `bin64\CDAL` ([REPORTING.md](../REPORTING.md)); para Studio, **Ajustes**, **Crear un informe de fallo** ([STUDIO.md](../STUDIO.md#when-something-goes-wrong)).

Para ir más allá: [MOD_AUTHORS.md](../MOD_AUTHORS.md) explica las reglas y el gestor de hooks, [STUDIO.md](../STUDIO.md) cada pantalla de Studio y [docs/agents/API.md](../../agents/API.md) cada función.

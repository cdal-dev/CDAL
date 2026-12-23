<!-- translated from GAME_UPDATES.md @ 3b107bc9 -->
# Qué pasa cuando el juego se actualiza

> Esta página se tradujo automáticamente. La [versión en inglés](../GAME_UPDATES.md) es la referencia; avisa de un error en #help en el Discord de CDAL.

En resumen: **los jugadores actualizan los datos de CDAL, y los autores de mods en CDAL no hacen nada.**

Los mods piden a CDAL identificadores permanentes como `WorldSystem::sInstance`. Una sola actualización de datos puede restaurar funciones de muchos mods. Algunas correcciones llegan más tarde.

## Para jugadores

1. Instala CDAL una vez: [Install CDAL](../QUICKSTART.md#install-cdal) (en inglés; [la parte de jugadores en español](QUICKSTART.md)). No lo vuelves a instalar para cada mod.
2. Cuando el juego se actualiza, tus mods en CDAL siguen funcionando. Justo después de la actualización, puede que algunas funciones se desactiven solas hasta que CDAL tenga datos para la nueva versión del juego. El resto de cada mod sigue funcionando.
3. Cierra el juego y haz doble clic en `Update CDAL.cmd` en `bin64\CDAL`. Descarga los datos para tu versión del juego y los instala ([los detalles](../QUICKSTART.md#after-a-game-patch)).
4. Si el [mensaje](../QUICKSTART.md#when-theres-no-data-for-your-game-version-yet) indica que la comprobación o la publicación sigue en curso, que ha fallado la verificación de la descarga o que se desconoce el estado, inténtalo más tarde. Las novedades se anuncian en `#updates` en Discord.
5. Eso es todo. No reinstalas CDAL ni actualizas tus mods.

Para saltarte el paso 3, haz doble clic una vez en `Keep CDAL updated.cmd` en `bin64\CDAL`. CDAL comprueba entonces con regularidad e instala los datos solo cuando salen, con una notificación de Windows ([actualizaciones automáticas](../QUICKSTART.md#automatic-updates)).

Los datos de CDAL cubren la versión más reciente del juego y las dos anteriores. En una versión más antigua tus mods siguen funcionando: CDAL encuentra las direcciones con un análisis, que es más lento en el primer arranque y puede desactivar algunas funciones más. Actualiza el juego para volver a tener datos exactos. Si te quedas en una versión más antigua, la versión publicada como [Older game versions](https://github.com/cdal-dev/CDAL/releases/tag/old-versions) tiene datos exactos para ella. Desde CDAL 0.11, `Update CDAL.cmd` los instala por sí solo y CDAL Companion puede añadir datos para cualquier versión en **Ajustes**.

Solo instalas una versión más nueva de CDAL cuando la página de un mod la pide, por ejemplo «Requires CDAL 0.7». Cuando hay una, `Update CDAL.cmd` pregunta si instalarla, y solo la instala si escribes `Y` ([cómo](../QUICKSTART.md#installing-a-newer-cdal-release)).

Para saber si un mod funciona en la nueva versión del juego, abre [CDAL & BSX Hub](https://cdal-dev.github.io/status/), mira el tablero de estado de los mods en #mod-status en el servidor de Discord de CDAL, o [mods.md](../../reference/mods.md).

El Hub muestra el estado de las descargas por separado. La pestaña **Enrolled Mods** indica la compatibilidad de cada función.

## Qué esperar el día del parche

Las entregas del día del parche priorizan la seguridad frente a la velocidad, así que suelen llegar por fases:

1. **Primera actualización de datos.** CDAL identifica automáticamente los ID. El Hub marca los datos como disponibles una vez que CDAL verifica las dos descargas, el ZIP para jugadores y el catálogo de Studio.
2. **Los ID en cuarentena (`none`) tardan más:** cuando un parche reescribe una función, desplaza estructuras, cambia convenciones de llamada o altera código protegido, los ID rotos quedan en cuarentena (`none`) en lugar de adivinarse. Así los mods no se cierran ni dañan partidas, y solo desactivan esa función.
3. **Actualizaciones de seguimiento y comprobaciones de BSX:** los ID restantes vuelven en entregas posteriores conforme los mantenedores y colaboradores los verifican, y los eventos de BSX siguen bloqueados hasta comprobarse en la nueva compilación. Vuelve a ejecutar `Update CDAL.cmd` (o deja que `Keep CDAL updated.cmd` compruebe solo) cuando salgan.
4. **ID retirados:** rara vez, el juego elimina o cambia por completo el sentido de un punto (`changed meaning`). CDAL retira ese ID e indica su sustituto.

¿Quieres ayudar a acelerar el día del parche? Consulta [Helping on Patch Day](../../../CONTRIBUTING.md#helping-on-patch-day) (en inglés).

## Para autores de mods

### Lo que haces: nada

Si tu mod obtiene sus direcciones del juego de ID de CDAL:

1. No recompilas tu mod, no subes un archivo nuevo ni cambias código. Sus ID siguen siendo los mismos; solo cambian las direcciones detrás de ellos, y esas vienen de los datos de CDAL.
2. Justo después de la actualización, CDAL vuelve a encontrar solo la mayoría de las direcciones, buscando en el juego el patrón de bytes de cada ID. Lo que aún no encuentre desactiva solo la función que lo necesita, y el registro de tu mod dice por qué.
3. Los jugadores instalan los datos verificados con `Update CDAL.cmd`. Una función puede volver a estar disponible cuando CDAL encuentra todos los ID necesarios y se superan las comprobaciones de BSX que correspondan.
4. El tablero de estado muestra la compatibilidad de los mods [inscritos](ENROLL.md). Si diste tu ID de usuario de Discord, el bot te menciona cuando cambia el estado de tu mod.

Inscribirlo no cambia cómo funciona tu mod. Solo añade el tablero de estado, la línea en [mods.md](../../reference/mods.md) y la mención. Un mod en CDAL que no está inscrito sigue funcionando tras las actualizaciones igual.

### Cuándo sí tienes algo que hacer

| Caso | Lo que haces |
|---|---|
| Tu mod tiene su propio [paquete de direcciones](../PACKS.md) (direcciones para las que CDAL no tiene ID) | Ejecuta la herramienta de paquetes en la nueva versión del juego y publica los nuevos archivos del paquete: [PACKS.md, paso 6](../PACKS.md#6-after-every-game-update). Hasta entonces, CDAL analiza las direcciones de tu paquete al iniciar el juego, así que la mayoría de tus funciones siguen funcionando. |
| El juego borró el código que usa una función | Es raro. CDAL retira ese ID, el tablero de estado muestra la función desactivada y la descripción del ID nombra lo que lo sustituye. Cambia el código de esa función para usar el sustituto. El paso Comprobar de CDAL Companion muestra el código que usar. |
| Tu mod cambia archivos de datos del juego, o lee un campo de estructura para el que CDAL no tiene ID de desplazamiento | CDAL no cubre esto. Compruébalo tú tras una actualización, como antes. |
| Quieres usar algo de una versión más nueva de CDAL | Sube la línea «Requires CDAL» de la página de tu mod ([What to ship](../MOD_AUTHORS.md#what-to-ship)). |

### ¿Aún no estás en CDAL?

[Pasar tu mod .asi a CDAL, paso a paso](PORTING_GUIDE.md) te guía. Hay tres formas de llegar:

- **Pórtalo con tu agente de IA:** [Using an AI coding agent](../MOD_AUTHORS.md#using-an-ai-coding-agent), o [CDAL Companion](../STUDIO.md), que lo prepara todo e inicia el agente por ti.
- **Pide al mantenedor que lo porte por ti:** [We can port it for you](../MOD_AUTHORS.md#we-can-port-it-for-you).
- **Pórtalo tú:** [docs/agents/PORTING.md](../../agents/PORTING.md) tiene cada paso, y CDAL Companion hace la configuración por ti.

Luego [inscríbelo](ENROLL.md).

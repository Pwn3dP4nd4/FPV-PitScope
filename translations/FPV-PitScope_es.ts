<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE TS>
<TS version="2.1" language="es_ES">
<context>
    <name>C5Backend</name>
    <message>
        <source>No ESP32-C5 found. Connect it by its native USB port (not the UART bridge).</source>
        <translation>No se encuentra ningún ESP32-C5. Conéctalo por su USB nativo (no por el del puente UART).</translation>
    </message>
    <message>
        <source>This browser cannot talk to the ESP32-C5 (it has no Web Serial): open the page in Chrome or Edge on a computer.</source>
        <translation>Este navegador no puede hablar con el ESP32-C5 (no tiene Web Serial): abre la página en Chrome o Edge en un ordenador.</translation>
    </message>
    <message>
        <source>Could not open %1: %2</source>
        <translation>No se puede abrir %1: %2</translation>
    </message>
    <message>
        <source>The board on %1 does not have a compatible firmware (pitscope-c5, or ESPsoup with SWEEP). How to install it: %2</source>
        <translation>La placa de %1 no tiene un firmware compatible (pitscope-c5, o ESPsoup con SWEEP). Cómo instalarlo: %2</translation>
    </message>
    <message>
        <source>The board on %1 does not answer. If it is your ESP32-C5, press Connect to restart it.</source>
        <translation>La placa de %1 no contesta. Si es tu ESP32-C5, pulsa Conectar para reiniciarla.</translation>
    </message>
    <message>
        <source>ESP32-C5 connected (%1, %2)</source>
        <translation>ESP32-C5 conectado (%1, %2)</translation>
    </message>
    <message>
        <source>This ESP32-C5 firmware has no video (DEMODFM): update it from %1</source>
        <translation>Este firmware del ESP32-C5 no tiene vídeo (DEMODFM): actualízalo desde %1</translation>
    </message>
    <message>
        <source>No analog video found</source>
        <translation>No se ha encontrado vídeo analógico</translation>
    </message>
    <message>
        <source>The ESP32-C5 does not do the 2.4 GHz analyzer yet: it needs the adapter</source>
        <translation>El ESP32-C5 aún no hace el analizador de 2,4 GHz: hace falta el adaptador</translation>
    </message>
    <message>
        <source>ESP32-C5 disconnected</source>
        <translation>ESP32-C5 desconectado</translation>
    </message>
</context>
<context>
    <name>ChannelAnalyzer</name>
    <message>
        <source>Bands to analyse</source>
        <translation>Bandas a analizar</translation>
    </message>
    <message>
        <source>L  Low band</source>
        <translation>L  Banda baja</translation>
    </message>
    <message>
        <source>Pilots flying together</source>
        <translation>Pilotos que vuelan a la vez</translation>
    </message>
    <message>
        <source>5.8 GHz channels</source>
        <translation>Canales 5,8 GHz</translation>
    </message>
    <message>
        <source>Analog</source>
        <translation>Analógico</translation>
    </message>
    <message>
        <source>WiFi rules</source>
        <translation>Reglas WiFi</translation>
    </message>
    <message>
        <source>Europe</source>
        <translation>Europa</translation>
    </message>
    <message>
        <source>USA and others</source>
        <translation>EE. UU. y otros</translation>
    </message>
    <message>
        <source>Which 5 GHz WiFi channels exist where you fly, and how wide a network on each one can be (in Europe, channels 144 and 169-177 do not exist).</source>
        <translation>Qué canales WiFi de 5 GHz existen donde vuelas y lo ancha que puede ser una red en cada uno (en Europa no existen los canales 144 ni 169-177).</translation>
    </message>
    <message>
        <source>Stop</source>
        <translation>Parar</translation>
    </message>
    <message>
        <source>Start analysis</source>
        <translation>Empezar el análisis</translation>
    </message>
    <message>
        <source>WiFi seen (dashed: rest of its block while its width is unknown)</source>
        <translation>WiFi visto (discontinua: resto de su bloque mientras no se sabe su ancho)</translation>
    </message>
    <message>
        <source>The history is open in a window of its own.</source>
        <translation>El historial está abierto en su propia ventana.</translation>
    </message>
    <message>
        <source>Bring it back here</source>
        <translation>Traerlo aquí</translation>
    </message>
    <message>
        <source>last %1 s</source>
        <translation>últimos %1 s</translation>
    </message>
    <message>
        <source>How many recent seconds the graph and the advice average. Fewer: it follows changes faster but is noisier. More: steadier, slower to forget.</source>
        <translation>Cuántos segundos recientes promedian la gráfica y la recomendación. Menos: sigue antes los cambios pero se ve más ruidosa. Más: más estable, tarda más en olvidar.</translation>
    </message>
    <message>
        <source>Anything on the air is treated as taken, unless it is on a pinned channel or you tick it in the list (only for this analysis). It averages the last seconds (Remember). No video while it runs.</source>
        <translation>Todo lo que esté en el aire cuenta como ocupado, salvo si está en un canal fijado o lo marcas en la lista (solo para este análisis). Promedia los últimos segundos (Recordar). No se ve vídeo mientras analiza.</translation>
    </message>
    <message>
        <source>How many times it has gone over the band. The graph and the advice average only the last seconds (Remember).</source>
        <translation>Cuántas veces ha recorrido la banda. La gráfica y la recomendación solo promedian los últimos segundos (Recordar).</translation>
    </message>
    <message>
        <source>Pinned channel (right-click a mark to pin)</source>
        <translation>Canal fijado (clic derecho en una marca para fijar)</translation>
    </message>
    <message>
        <source>Sweep: just measured (bright), fading until the next pass</source>
        <translation>Barrido: recién medido (brillante), se apaga hasta la siguiente pasada</translation>
    </message>
    <message>
        <source>Share measurement...</source>
        <translation>Compartir medición...</translation>
    </message>
    <message>
        <source>Legend</source>
        <translation>Leyenda</translation>
    </message>
    <message>
        <source>Waterfall: one row per sweep, newest on top</source>
        <translation>Cascada: una fila por barrido, el más reciente arriba</translation>
    </message>
    <message>
        <source>Bands, pilots and on the air</source>
        <translation>Bandas, pilotos y en el aire</translation>
    </message>
    <message>
        <source>analog</source>
        <translation>analógico</translation>
    </message>
    <message>
        <source>Add one of your pilots without seeing it yet (while analysing)</source>
        <translation>Añadir uno de tus pilotos sin haberlo visto aún (mientras se analiza)</translation>
    </message>
    <message>
        <source>System</source>
        <translation>Sistema</translation>
    </message>
    <message>
        <source>Channel</source>
        <translation>Canal</translation>
    </message>
    <message>
        <source>MHz</source>
        <translation>MHz</translation>
    </message>
    <message>
        <source>Interference</source>
        <translation>Interferencia</translation>
    </message>
    <message>
        <source>Pin</source>
        <translation>Fijar</translation>
    </message>
    <message>
        <source>Tick to pin the channel you have given to a pilot: it stays in every analysis and the advice only chooses the rest.</source>
        <translation>Marca para fijar el canal que ya has dado a un piloto: se mantiene en todos los análisis y la recomendación solo elige los demás.</translation>
    </message>
    <message>
        <source>Recommendation</source>
        <translation>Recomendación</translation>
    </message>
    <message>
        <source>Race</source>
        <translation>Carrera</translation>
    </message>
    <message>
        <source>Live</source>
        <translation>En vivo</translation>
    </message>
    <message>
        <source>Tick a row to pin its channel; right-click a channel mark on the graph to pin any other. Pinned channels are kept between analyses.</source>
        <translation>Marca una fila para fijar su canal; con clic derecho en una marca de canal de la gráfica puedes fijar cualquier otro. Los canales fijados se conservan entre análisis.</translation>
    </message>
    <message>
        <source>Unpin all</source>
        <translation>Quitar todos los fijados</translation>
    </message>
    <message>
        <source>Start race now</source>
        <translation>Empezar a mano</translation>
    </message>
    <message>
        <source>During the race, keeps sweeping and follows each pinned channel: its pilot&apos;s signal, dropouts, other signals on top of it and interference. Pilots on pinned channels count as yours. Suggests a move if a pilot would clearly do better on another free channel.</source>
        <translation>Durante la carrera sigue barriendo y vigila cada canal fijado: la señal de su piloto, los cortes, otras señales encima y la interferencia. Los pilotos en canales fijados cuentan como tuyos. Recomienda un cambio si a un piloto le iría claramente mejor en otro canal libre.</translation>
    </message>
    <message>
        <source>Start when the pilots are up</source>
        <translation>Empezar al salir los pilotos</translation>
    </message>
    <message>
        <source>Starts the analysis if needed and waits: race tracking starts by itself as soon as the chosen number of pilots are on the air on their pinned channels. Press again to cancel.</source>
        <translation>Arranca el análisis si hace falta y espera: el seguimiento de carrera empieza solo en cuanto estén en el aire, en sus canales fijados, los pilotos elegidos. Vuelve a pulsarlo para cancelar.</translation>
    </message>
    <message>
        <source>How the race starts, and whether it stops by itself</source>
        <translation>Cómo empieza la carrera y si para sola</translation>
    </message>
    <message>
        <source>Pilots:</source>
        <translation>Pilotos:</translation>
    </message>
    <message>
        <source>Heat:</source>
        <translation>Manga:</translation>
    </message>
    <message>
        <source>A saved group of pilots with their channels: choosing one pins its channels, each with its pilot&apos;s name.</source>
        <translation>Un grupo guardado de pilotos con sus canales: al elegirlo se fijan sus canales, cada uno con el nombre de su piloto.</translation>
    </message>
    <message>
        <source>all</source>
        <translation>todos</translation>
    </message>
    <message>
        <source>How many pilots on their pinned channels start the race (all = every pinned channel).</source>
        <translation>Cuántos pilotos en sus canales fijados hacen empezar la carrera (todos = uno por canal fijado).</translation>
    </message>
    <message>
        <source>Stop when all have landed</source>
        <translation>Parar cuando aterricen todos</translation>
    </message>
    <message>
        <source>Stops race tracking by itself when no pinned pilot has been seen for about a minute and a half (VTXs off). A pilot that leaves its VTX on after landing keeps it going.</source>
        <translation>Para el seguimiento solo cuando no se ve a ningún piloto fijado durante cerca de minuto y medio (VTX apagados). Un piloto que deja el VTX encendido al aterrizar lo mantiene en marcha.</translation>
    </message>
    <message>
        <source>Now: the last sweep alone</source>
        <translation>Ahora: solo el último barrido</translation>
    </message>
    <message>
        <source>Max hold: the highest level seen at each frequency</source>
        <translation>Retener máximos: el nivel más alto visto en cada frecuencia</translation>
    </message>
    <message>
        <source>VTX off its channel, from the channel to where it is (it may be overheating)</source>
        <translation>VTX fuera de su canal, desde el canal hasta donde está (puede estar demasiado caliente)</translation>
    </message>
    <message>
        <source>Compare: the reference; filled, what has appeared since; hatched, what has gone</source>
        <translation>Comparar: la referencia; relleno, lo que ha aparecido desde entonces; rayado, lo que se ha ido</translation>
    </message>
    <message>
        <source>Strongest moment of each sweep, newest on top (faint blue the floor, red a nearby VTX)</source>
        <translation>Momento más fuerte de cada barrido, el más reciente arriba (azul muy tenue el suelo, rojo un VTX cerca)</translation>
    </message>
    <message>
        <source>A continuous band is a VTX; scattered dots, a WiFi (in most rows: with traffic)</source>
        <translation>Una banda continua es un VTX; puntos sueltos, un WiFi (en casi todas las filas: con tráfico)</translation>
    </message>
    <message>
        <source>Dashed: the edges of a pinned channel</source>
        <translation>Discontinua: los bordes de un canal fijado</translation>
    </message>
    <message>
        <source>Compare</source>
        <translation>Comparar</translation>
    </message>
    <message>
        <source>See what has changed since a moment you choose, for example before and after the pilots arrive. Click now to keep the average as it is; from then on, what appears is filled and what goes is hatched. It stays when you clear the graphs or start another analysis. Click again to stop.</source>
        <translation>Para ver qué ha cambiado desde un momento que eliges tú, por ejemplo antes y después de que lleguen los pilotos. Pulsa ahora para guardar la media tal como está; desde entonces, lo que aparece sale relleno y lo que se va, rayado. Se conserva al limpiar las gráficas o empezar otro análisis. Otro clic lo quita.</translation>
    </message>
    <message>
        <source>Data (CSV)</source>
        <translation>Datos (CSV)</translation>
    </message>
    <message>
        <source>Picture of the graph (PNG)</source>
        <translation>Imagen de la gráfica (PNG)</translation>
    </message>
    <message>
        <source>Spectrum: level over the noise floor, and the channels</source>
        <translation>Espectro: nivel sobre el ruido, y los canales</translation>
    </message>
    <message>
        <source>Max hold</source>
        <translation>Retener máximos</translation>
    </message>
    <message>
        <source>Keep the highest level seen at each frequency, to catch signals that come and go. Click again to stop; turning it on or starting the analysis starts it afresh.</source>
        <translation>Guarda el nivel más alto visto en cada frecuencia, para pillar las señales que van y vienen. Otro clic lo quita; al encenderlo o al empezar el análisis, vuelve a empezar de cero.</translation>
    </message>
    <message>
        <source>Export...</source>
        <translation>Exportar...</translation>
    </message>
    <message>
        <source>Clear</source>
        <translation>Limpiar</translation>
    </message>
    <message>
        <source>Save what has been measured: the data as CSV (one row per frequency) or the graph as a PNG picture, to compare it later or send it to the race organiser.</source>
        <translation>Guarda lo medido: los datos en CSV (una fila por frecuencia) o la gráfica como imagen PNG, para compararlo luego o mandárselo al organizador de la carrera.</translation>
    </message>
    <message>
        <source>What each colour and mark on the graph means</source>
        <translation>Qué significa cada color y cada marca de la gráfica</translation>
    </message>
    <message>
        <source>The ESP32-C5 was disconnected</source>
        <translation>Se ha desconectado el ESP32-C5</translation>
    </message>
    <message>
        <source>Connect the ESP32-C5 first.</source>
        <translation>Conecta antes el ESP32-C5.</translation>
    </message>
    <message>
        <source>%1 MHz from %2: the VTX may be drifting because it is overheating.</source>
        <translation>%1 MHz de %2: puede que el VTX se esté desviando porque se ha calentado demasiado.</translation>
    </message>
    <message>
        <source>On a pinned channel: counts as yours</source>
        <translation>En un canal fijado: cuenta como tuyo</translation>
    </message>
    <message>
        <source>Export spectrum</source>
        <translation>Exportar el espectro</translation>
    </message>
    <message>
        <source>Could not save %1.</source>
        <translation>No se ha podido guardar %1.</translation>
    </message>
    <message>
        <source>Measuring...</source>
        <translation>Midiendo...</translation>
    </message>
    <message>
        <source>Not measured yet</source>
        <translation>Aún sin medir</translation>
    </message>
    <message>
        <source>better on %1</source>
        <translation>mejor en %1</translation>
    </message>
    <message>
        <source>For more pilots: %1.</source>
        <translation>Para más pilotos: %1.</translation>
    </message>
    <message>
        <source>Better on another channel: %1.</source>
        <translation>Mejor en otro canal: %1.</translation>
    </message>
    <message>
        <source>The noise floor has risen %1 dB since the start: is a radio transmitting at high power close to the adapter (ELRS, Crossfire)? Move it away or lower its power; meanwhile every channel reads noisier.</source>
        <translation>El suelo de ruido ha subido %1 dB desde el principio: ¿hay una emisora a mucha potencia cerca del adaptador (ELRS, Crossfire)? Aléjala o bájale la potencia; mientras tanto, todos los canales se ven más ruidosos.</translation>
    </message>
    <message>
        <source>Very strong signal near %1 MHz: the adapter lowered its gain there (a VTX right next to it?). Weak signals there may not show.</source>
        <translation>Señal muy fuerte cerca de %1 MHz: el adaptador ha bajado ahí su ganancia (¿un VTX justo al lado?). Las señales flojas de esa zona pueden no verse.</translation>
    </message>
    <message>
        <source>The saved pilots and heats, or their history, could not be read. A copy is kept in the settings file: %1</source>
        <translation>Los pilotos y mangas guardados, o su historial, no se pueden leer. Queda una copia en el fichero de ajustes: %1</translation>
    </message>
    <message>
        <source>Connecting to %1...</source>
        <translation>Conectando con %1...</translation>
    </message>
    <message>
        <source>Its FPV-PitScope plugin speaks version %1 and this app version %2: update the older one.</source>
        <translation>Su plugin de FPV-PitScope habla la versión %1 y esta app la %2: actualiza el más antiguo.</translation>
    </message>
    <message>
        <source>The timer answers, but without the FPV-PitScope plugin: install it from Settings &gt; Plugins &gt; Community Plugins in RotorHazard.</source>
        <translation>El cronometrador contesta, pero sin el plugin de FPV-PitScope: instálalo en RotorHazard desde Settings &gt; Plugins &gt; Community Plugins.</translation>
    </message>
    <message>
        <source>Following heat %1 of RotorHazard.</source>
        <translation>Siguiendo la manga %1 de RotorHazard.</translation>
    </message>
    <message>
        <source>Not pinned (switched off, outside the bands or on another pilot&apos;s channel): %1.</source>
        <translation>Sin fijar (apagado, fuera de las bandas o en el canal de otro piloto): %1.</translation>
    </message>
    <message>
        <source>RotorHazard · %1</source>
        <translation>RotorHazard · %1</translation>
    </message>
    <message>
        <source>practice</source>
        <translation>práctica</translation>
    </message>
    <message>
        <source>Started by RotorHazard</source>
        <translation>Empezada por RotorHazard</translation>
    </message>
    <message>
        <source>Stopped by RotorHazard</source>
        <translation>Parada por RotorHazard</translation>
    </message>
    <message>
        <source>No answer from the timer (%1): is it on and on this network?</source>
        <translation>El cronometrador no contesta (%1): ¿está encendido y en esta red?</translation>
    </message>
    <message>
        <source>Race in progress</source>
        <translation>Carrera en curso</translation>
    </message>
    <message>
        <source>Following the pinned channels %1. Click to see the race.</source>
        <translation>Siguiendo los canales fijados %1. Haz clic para ver la carrera.</translation>
    </message>
    <message>
        <source>SNR %1 dB</source>
        <translation>SNR %1 dB</translation>
    </message>
    <message>
        <source>someone else on its channel</source>
        <translation>otro emitiendo en su canal</translation>
    </message>
    <message>
        <source>Race history</source>
        <translation>Historial de carrera</translation>
    </message>
    <message>
        <source>History</source>
        <translation>Historial</translation>
    </message>
    <message>
        <source>For the next race: %1. Tell the pilots, then Apply.</source>
        <translation>Para la próxima carrera: %1. Díselo a los pilotos y pulsa Aplicar.</translation>
    </message>
    <message>
        <source>No change needed for the next race: no pilot would clearly do better on another free channel.</source>
        <translation>No hace falta ningún cambio para la próxima carrera: ningún piloto estaría claramente mejor en otro canal libre.</translation>
    </message>
    <message>
        <source>Not seen yet</source>
        <translation>Sin ver aún</translation>
    </message>
    <message>
        <source>Not seen yet. On %1?</source>
        <translation>Sin ver aún. ¿En %1?</translation>
    </message>
    <message>
        <source>These signals are on the air and on no pinned channel: one of them may be this pilot&apos;s VTX, on the wrong channel.</source>
        <translation>Estas señales están en el aire y en ningún canal fijado: una de ellas puede ser el VTX de este piloto, en un canal equivocado.</translation>
    </message>
    <message>
        <source>SNR</source>
        <translation>SNR</translation>
    </message>
    <message>
        <source>Signal-to-noise ratio of its pilot, as last measured.</source>
        <translation>Relación señal/ruido de su piloto, la última medida.</translation>
    </message>
    <message>
        <source>Status</source>
        <translation>Estado</translation>
    </message>
    <message>
        <source>Whether its pilot is on the air and, if not, on which unpinned channels it may be.</source>
        <translation>Si su piloto está en el aire y, si no, en qué canales sin fijar puede estar.</translation>
    </message>
    <message>
        <source>Pinned for the next race.</source>
        <translation>Fijado para la próxima carrera.</translation>
    </message>
    <message>
        <source>Apply</source>
        <translation>Aplicar</translation>
    </message>
    <message>
        <source>Channels</source>
        <translation>Canales</translation>
    </message>
    <message>
        <source>Analysis mode</source>
        <translation>Modo análisis</translation>
    </message>
    <message>
        <source>Edit heats</source>
        <translation>Editar mangas</translation>
    </message>
    <message>
        <source>Edit the pilots and heats: names, and which channel each pilot flies in each heat.</source>
        <translation>Editar los pilotos y las mangas: nombres y el canal de cada piloto en cada manga.</translation>
    </message>
    <message>
        <source>Pins the new channel instead of the old one (tell the pilot to change it). The other channels keep their history.</source>
        <translation>Fija el canal nuevo en lugar del antiguo (dile al piloto que lo cambie). Los demás canales conservan su historial.</translation>
    </message>
    <message>
        <source>SNR (median / low)</source>
        <translation>SNR (mediana / baja)</translation>
    </message>
    <message>
        <source>Dropouts</source>
        <translation>Cortes</translation>
    </message>
    <message>
        <source>Intruders</source>
        <translation>Intrusos</translation>
    </message>
    <message>
        <source>Quality</source>
        <translation>Calidad</translation>
    </message>
    <message>
        <source>What to do with each channel: move it (→ new channel, tell the pilot and Apply), or why not. Right-click a row to apply only that one.</source>
        <translation>Qué hacer con cada canal: moverlo (→ canal nuevo, díselo al piloto y Aplicar) o por qué no. Clic derecho en una fila para aplicar solo esa.</translation>
    </message>
    <message>
        <source>Signal-to-noise ratio of its pilot while seen: the median and the worst moments (10th percentile).</source>
        <translation>Relación señal/ruido de su piloto mientras se ve: la mediana y los peores momentos (percentil 10).</translation>
    </message>
    <message>
        <source>Sweeps in which its pilot was missing, between the first and the last time it was seen (take-off and landing do not count).</source>
        <translation>Barridos en los que no se vio a su piloto, entre la primera y la última vez que se le vio (el despegue y el aterrizaje no cuentan).</translation>
    </message>
    <message>
        <source>Share of the sweeps in which someone else&apos;s signal overlapped its channel.</source>
        <translation>Parte de los barridos en los que la señal de otro se metía en su canal.</translation>
    </message>
    <message>
        <source>Average interference on its channel with its pilot&apos;s own signal removed. Interference right under the carrier of a pilot that is transmitting cannot be seen.</source>
        <translation>Interferencia media en su canal, quitada la señal de su propio piloto. La interferencia justo debajo de la portadora de un piloto que está emitiendo no se ve.</translation>
    </message>
    <message>
        <source>Estimate of its video in dB (higher is better): the worst SNR minus what the channel and the dropouts take away. The worst one is highlighted.</source>
        <translation>Estimación de su vídeo en dB (más es mejor): la peor SNR menos lo que quitan el canal y los cortes. El peor aparece resaltado.</translation>
    </message>
    <message>
        <source>Waterfall</source>
        <translation>Cascada</translation>
    </message>
    <message>
        <source>The adapter was disconnected</source>
        <translation>Se ha desconectado el adaptador</translation>
    </message>
    <message>
        <source>The chosen receiver, RTL8812BU, is not connected.</source>
        <translation>El receptor elegido, RTL8812BU, no está conectado.</translation>
    </message>
    <message>
        <source>Connect the adapter or an ESP32-C5 first.</source>
        <translation>Conecta primero el adaptador o un ESP32-C5.</translation>
    </message>
    <message>
        <source>Channels of this band to analyse: %1 of %2</source>
        <translation>Canales de esta banda a analizar: %1 de %2</translation>
    </message>
    <message>
        <source>Choose which channels of this band to analyse</source>
        <translation>Elige qué canales de esta banda analizar</translation>
    </message>
    <message>
        <source>All</source>
        <translation>Todos</translation>
    </message>
    <message>
        <source>None</source>
        <translation>Ninguno</translation>
    </message>
    <message>
        <source>The analysis was stopped</source>
        <translation>Se ha parado el análisis</translation>
    </message>
    <message>
        <source>The receiver went back to scanning or watching</source>
        <translation>El receptor ha vuelto a buscar o a ver vídeo</translation>
    </message>
    <message>
        <source>Added by hand: not seen yet</source>
        <translation>Añadido a mano: aún no se ha visto</translation>
    </message>
    <message>
        <source>Not seen for %1 s</source>
        <translation>No se ve desde hace %1 s</translation>
    </message>
    <message>
        <source>On the air</source>
        <translation>En el aire</translation>
    </message>
    <message>
        <source>Not seen</source>
        <translation>No se ve</translation>
    </message>
    <message>
        <source>Untick to remove it from the list</source>
        <translation>Desmárcalo para quitarlo de la lista</translation>
    </message>
    <message>
        <source>Band %1</source>
        <translation>Banda %1</translation>
    </message>
    <message>
        <source>Nothing measured yet: start the analysis, and after the first sweep you can save the data as CSV or the graph as a PNG picture.</source>
        <translation>Aún no hay nada medido: empieza el análisis y, tras el primer barrido, podrás guardar los datos en CSV o la gráfica como imagen PNG.</translation>
    </message>
    <message>
        <source>Clear the graphs and the average and sweep again from scratch, without stopping the analysis: to see the band as it is now.</source>
        <translation>Limpia las gráficas y la media y vuelve a barrer desde cero, sin parar el análisis: para ver la banda tal como está ahora.</translation>
    </message>
    <message>
        <source>Not during a race: the receiver would forget the pilots it is following. Stop the race to clear the graphs.</source>
        <translation>En carrera no: el receptor olvidaría los pilotos que está siguiendo. Para la carrera para limpiar las gráficas.</translation>
    </message>
    <message>
        <source>Start the analysis to clear the graphs while it runs.</source>
        <translation>Empieza el análisis para poder limpiar las gráficas mientras se hace.</translation>
    </message>
    <message>
        <source>Save report...</source>
        <translation>Guardar informe...</translation>
    </message>
    <message>
        <source>Cancel</source>
        <translation>Cancelar</translation>
    </message>
    <message>
        <source>JSON (*.json)</source>
        <translation>JSON (*.json)</translation>
    </message>
    <message>
        <source>Analysing %1-%2 MHz: sweep %3.</source>
        <translation>Analizando %1-%2 MHz: barrido %3.</translation>
    </message>
    <message>
        <source>The heat sets these channels. Raise the number of pilots flying together to get channels for more.</source>
        <translation>Estos canales los pone la manga. Sube el número de pilotos que vuelan a la vez para ver canales para más.</translation>
    </message>
    <message>
        <source>In the heat (%1)</source>
        <translation>En la manga (%1)</translation>
    </message>
    <message>
        <source>Recommended for more pilots</source>
        <translation>Recomendados para más pilotos</translation>
    </message>
    <message>
        <source>Pinned: %1.</source>
        <translation>Fijados: %1.</translation>
    </message>
    <message>
        <source>Pinned: untick to let the advice choose this pilot&apos;s channel again.</source>
        <translation>Fijado: desmárcalo para que la recomendación vuelva a elegir el canal de este piloto.</translation>
    </message>
    <message>
        <source>not measured yet</source>
        <translation>aún sin medir</translation>
    </message>
    <message>
        <source>not measured yet: start the analysis</source>
        <translation>aún sin medir: empieza el análisis</translation>
    </message>
    <message>
        <source>Tick to pin this channel (it is already given to a pilot).</source>
        <translation>Marca para fijar este canal (ya se lo has dado a un piloto).</translation>
    </message>
    <message>
        <source>Pinned: %1. Suggested for the rest: %2.</source>
        <translation>Fijados: %1. Sugeridos para los demás: %2.</translation>
    </message>
    <message>
        <source>Not enough room for that many pilots with safe spacing next to the pinned channels: unpin some, add bands or fly fewer at once.</source>
        <translation>No caben tantos pilotos con una separación segura junto a los canales fijados: quita algún fijado, añade bandas o volad menos a la vez.</translation>
    </message>
    <message>
        <source>WiFi seen on channel(s) %1: it counts against the channels it covers, even while quiet.</source>
        <translation>WiFi visto en los canales %1: cuenta en contra de los canales que pisa, aunque esté callado.</translation>
    </message>
    <message>
        <source>Pinned channels changed by hand</source>
        <translation>Canales fijados cambiados a mano</translation>
    </message>
    <message>
        <source>Tracking starts again with %1.</source>
        <translation>El seguimiento vuelve a empezar con %1.</translation>
    </message>
    <message>
        <source>No pinned channels left</source>
        <translation>No queda ningún canal fijado</translation>
    </message>
    <message>
        <source>Connecting...</source>
        <translation>Conectando...</translation>
    </message>
    <message>
        <source>Different version</source>
        <translation>Otra versión</translation>
    </message>
    <message>
        <source>No plugin</source>
        <translation>Sin el plugin</translation>
    </message>
    <message>
        <source>RotorHazard is in practice mode: the frequencies of its nodes are pinned.</source>
        <translation>RotorHazard está en práctica: se fijan las frecuencias de sus nodos.</translation>
    </message>
    <message>
        <source>Connected</source>
        <translation>Conectado</translation>
    </message>
    <message>
        <source>No answer</source>
        <translation>No contesta</translation>
    </message>
    <message>
        <source>By hand</source>
        <translation>A mano</translation>
    </message>
    <message>
        <source>Race started</source>
        <translation>Carrera empezada</translation>
    </message>
    <message>
        <source>%1. Pinned: %2.</source>
        <translation>%1. Fijados: %2.</translation>
    </message>
    <message>
        <source>Race stopped</source>
        <translation>Carrera parada</translation>
    </message>
    <message numerus="yes">
        <source>%1, after %n sweep(s).</source>
        <translation>
            <numerusform>%1, tras %n barrido.</numerusform>
            <numerusform>%1, tras %n barridos.</numerusform>
        </translation>
    </message>
    <message>
        <source>Start race</source>
        <translation>Empezar la carrera</translation>
    </message>
    <message>
        <source>Stop race</source>
        <translation>Parar la carrera</translation>
    </message>
    <message>
        <source>Stop waiting</source>
        <translation>Dejar de esperar</translation>
    </message>
    <message>
        <source>Started by itself: %1 of %2 pilot(s) on their channels</source>
        <translation>Empezada sola: %1 de %2 piloto(s) en sus canales</translation>
    </message>
    <message>
        <source>Still on the air: the race will not stop by itself</source>
        <translation>Sigue en el aire: la carrera no parará sola</translation>
    </message>
    <message>
        <source>The other pilots are no longer seen. If this is not one of your pilots (someone else&apos;s VTX near its channel), stop the race by hand.</source>
        <translation>Ya no se ve a los demás pilotos. Si no es uno de tus pilotos (el VTX de otro cerca de su canal), para la carrera a mano.</translation>
    </message>
    <message>
        <source>Stopped by itself: no pilot on the air for over a minute</source>
        <translation>Parada sola: ningún piloto en el aire durante más de un minuto</translation>
    </message>
    <message>
        <source>Summary (worst video)</source>
        <translation>Resumen (peor vídeo)</translation>
    </message>
    <message>
        <source>Summary</source>
        <translation>Resumen</translation>
    </message>
    <message>
        <source>History (%1)</source>
        <translation>Historial (%1)</translation>
    </message>
    <message>
        <source>Channel problem</source>
        <translation>Problema del canal</translation>
    </message>
    <message>
        <source>Pin the channels you have given to the pilots first (Channels tab), or choose a heat.</source>
        <translation>Fija antes los canales que has dado a los pilotos (pestaña Canales), o elige una manga.</translation>
    </message>
    <message numerus="yes">
        <source>Press the button before the start: tracking starts by itself when %n pilot(s) are on their pinned channels.</source>
        <translation>
            <numerusform>Pulsa el botón antes de la salida: el seguimiento empieza solo cuando %n piloto esté en su canal fijado.</numerusform>
            <numerusform>Pulsa el botón antes de la salida: el seguimiento empieza solo cuando %n pilotos estén en sus canales fijados.</numerusform>
        </translation>
    </message>
    <message>
        <source>Press Start race when the race starts.</source>
        <translation>Pulsa Empezar la carrera en la salida.</translation>
    </message>
    <message>
        <source>Start the analysis, then press Start race when the race starts.</source>
        <translation>Empieza el análisis y pulsa Empezar la carrera en la salida.</translation>
    </message>
    <message>
        <source>For the next race: %1</source>
        <translation>Para la próxima carrera: %1</translation>
    </message>
    <message>
        <source>not seen</source>
        <translation>no se ve</translation>
    </message>
    <message>
        <source>Someone else is transmitting on top of it.</source>
        <translation>Hay otro emitiendo encima.</translation>
    </message>
    <message>
        <source>Interference or WiFi on its channel.</source>
        <translation>Interferencia o Wi-Fi en su canal.</translation>
    </message>
    <message>
        <source>Tell the pilot, then Apply (right-click: only this one).</source>
        <translation>Díselo al piloto y pulsa Aplicar (clic derecho: solo esta).</translation>
    </message>
    <message>
        <source>No better free channel</source>
        <translation>No hay canal libre mejor</translation>
    </message>
    <message>
        <source>No free channel compatible with the other pinned ones would be clearly better: unpin one or add bands.</source>
        <translation>Ningún canal libre compatible con los demás fijados sería claramente mejor: desfija alguno o añade bandas.</translation>
    </message>
    <message>
        <source>Weak video: not the channel</source>
        <translation>Vídeo degradado: no es el canal</translation>
    </message>
    <message>
        <source>Weak video on a clean channel: changing channel would not fix it. Check its antennas, VTX power and distance.</source>
        <translation>Vídeo degradado con el canal limpio: cambiar de canal no lo arreglaría. Revisa sus antenas, la potencia del VTX y la distancia.</translation>
    </message>
    <message>
        <source>OK</source>
        <translation>Bien</translation>
    </message>
    <message>
        <source>Which channel to change it to comes when the race stops, for the next one.</source>
        <translation>A qué canal cambiarlo se dice al parar la carrera, para la siguiente.</translation>
    </message>
    <message>
        <source>The worst video so far</source>
        <translation>El peor vídeo hasta ahora</translation>
    </message>
    <message>
        <source>Waiting for the pilots: %1 of %2 on their pinned channels. Tracking starts by itself.</source>
        <translation>Esperando a los pilotos: %1 de %2 en sus canales fijados. El seguimiento empezará solo.</translation>
    </message>
    <message numerus="yes">
        <source>Tracking stopped after %n sweep(s).</source>
        <translation>
            <numerusform>Seguimiento parado tras %n barrido.</numerusform>
            <numerusform>Seguimiento parado tras %n barridos.</numerusform>
        </translation>
    </message>
    <message>
        <source>Learning the channels: sweep %1 of %2...</source>
        <translation>Aprendiendo los canales: barrido %1 de %2...</translation>
    </message>
    <message numerus="yes">
        <source>Following %n pinned channel(s): %1 sweeps.</source>
        <translation>
            <numerusform>Siguiendo %n canal fijado: %1 barridos.</numerusform>
            <numerusform>Siguiendo %n canales fijados: %1 barridos.</numerusform>
        </translation>
    </message>
    <message>
        <source>Moved to %1 (%2 MHz)</source>
        <translation>Movido a %1 (%2 MHz)</translation>
    </message>
    <message>
        <source>%1 is on the air here: taken as yours (if it is not, unpin this channel)</source>
        <translation>%1 está en el aire aquí: se da por tuyo (si no lo es, desfija este canal)</translation>
    </message>
    <message>
        <source>Spectrum</source>
        <translation>Espectro</translation>
    </message>
    <message>
        <source>Channel marks</source>
        <translation>Marcas de canal</translation>
    </message>
    <message>
        <source>Average level over the noise floor</source>
        <translation>Nivel medio sobre el ruido</translation>
    </message>
    <message>
        <source>Clean</source>
        <translation>Limpio</translation>
    </message>
    <message>
        <source>Some interference</source>
        <translation>Algo de interferencia</translation>
    </message>
    <message>
        <source>Bursty interference (WiFi)</source>
        <translation>Interferencia a ráfagas (WiFi)</translation>
    </message>
    <message>
        <source>Busy or noisy</source>
        <translation>Ocupado o con ruido</translation>
    </message>
    <message>
        <source>Pilot already on the air</source>
        <translation>Piloto ya en el aire</translation>
    </message>
    <message>
        <source>Recommended analog channel</source>
        <translation>Canal analógico recomendado</translation>
    </message>
    <message>
        <source>Recommended HDZero channel</source>
        <translation>Canal HDZero recomendado</translation>
    </message>
    <message>
        <source>Strongest recent burst</source>
        <translation>Ráfaga más fuerte reciente</translation>
    </message>
    <message>
        <source>Share of the time the channel is hit by intermittent signals (WiFi and similar): they come and go, much stronger than the average, which hides them. 0% = nothing intermittent.</source>
        <translation>Parte del tiempo que pisan el canal señales intermitentes (WiFi y similares): van y vienen, mucho más fuertes que la media, que las esconde. 0% = nada intermitente.</translation>
    </message>
    <message>
        <source>HDZero narrow mode</source>
        <translation>HDZero en modo estrecho</translation>
    </message>
    <message>
        <source>HDZero in narrow mode takes about 17 MHz instead of 27: more of them fit.</source>
        <translation>HDZero en modo estrecho ocupa unos 17 MHz en vez de 27: caben más.</translation>
    </message>
    <message>
        <source>On the air (tick yours)</source>
        <translation>En el aire (marca los tuyos)</translation>
    </message>
    <message>
        <source>Pilots the analyzer has seen. Those on a pinned channel are already yours. Tick the other ones that are yours: their channel is not treated as taken and the advice may give them another one.</source>
        <translation>Pilotos que ha visto el analizador. Los que están en un canal fijado ya son tuyos. Marca los otros que sean tuyos: su canal no cuenta como ocupado y la recomendación puede darles otro.</translation>
    </message>
    <message>
        <source>(none)</source>
        <translation>(ninguno)</translation>
    </message>
    <message>
        <source>Stopped: the receiver went back to scanning or watching.</source>
        <translation>Parado: el receptor ha vuelto a escanear o a ver un canal.</translation>
    </message>
    <message>
        <source>Bursts</source>
        <translation>Ráfagas</translation>
    </message>
    <message>
        <source>Average interference level across the channel width, in dB above the noise floor.</source>
        <translation>Nivel medio de interferencia en el ancho del canal, en dB sobre el suelo de ruido.</translation>
    </message>
    <message>
        <source>Notes</source>
        <translation>Notas</translation>
    </message>
    <message>
        <source>Connect the adapter first.</source>
        <translation>Conecta antes el adaptador.</translation>
    </message>
    <message>
        <source>Analysing %1-%2 MHz...</source>
        <translation>Analizando %1-%2 MHz...</translation>
    </message>
    <message>
        <source>Ready: choose the bands and press Start analysis.</source>
        <translation>Listo: elige las bandas y pulsa Empezar el análisis.</translation>
    </message>
    <message>
        <source>Apply %1 only</source>
        <translation>Aplicar solo %1</translation>
    </message>
    <message>
        <source>Apply %1 only (apply the others first)</source>
        <translation>Aplicar solo %1 (antes hay que aplicar las demás)</translation>
    </message>
    <message>
        <source>Apply all (%1)</source>
        <translation>Aplicar todas (%1)</translation>
    </message>
    <message>
        <source>Remember</source>
        <translation>Recordar</translation>
    </message>
    <message numerus="yes">
        <source>Stopped after %n sweep(s).</source>
        <translation>
            <numerusform>Parado tras %n barrido.</numerusform>
            <numerusform>Parado tras %n barridos.</numerusform>
        </translation>
    </message>
    <message>
        <source>Analysing %1-%2 MHz: first sweep...</source>
        <translation>Analizando %1-%2 MHz: primer barrido...</translation>
    </message>
    <message>
        <source>already in use (%1)</source>
        <translation>ya está en uso (%1)</translation>
    </message>
    <message>
        <source>closer than ideal to another pilot</source>
        <translation>más cerca de lo ideal de otro piloto</translation>
    </message>
    <message>
        <source>intermodulation from %1 and %2 lands here</source>
        <translation>aquí cae la intermodulación de %1 y %2</translation>
    </message>
    <message>
        <source>partly outside the analysed range</source>
        <translation>en parte fuera de la zona analizada</translation>
    </message>
    <message>
        <source>WiFi-like bursts nearby</source>
        <translation>ráfagas tipo WiFi cerca</translation>
    </message>
    <message>
        <source>on WiFi network %1: quiet now, not when it is used</source>
        <translation>encima de la red WiFi %1: ahora callada, no cuando se use</translation>
    </message>
    <message>
        <source>its edge overlaps WiFi network %1</source>
        <translation>su borde roza la red WiFi %1</translation>
    </message>
    <message>
        <source>PNG picture (*.png)</source>
        <translation>Imagen PNG (*.png)</translation>
    </message>
    <message>
        <source>CSV (*.csv)</source>
        <translation>CSV (*.csv)</translation>
    </message>
    <message>
        <source>Share measurement</source>
        <translation>Compartir medición</translation>
    </message>
    <message>
        <source>Send this measurement to help improve the analyzer?</source>
        <translation>¿Mandar esta medición para ayudar a mejorar el analizador?</translation>
    </message>
    <message>
        <source>It is one file with the spectrum, the receiver used and what the app detected, without pilot or WiFi names. It is most useful after a few sweeps and with the channels in use pinned.

Publishing opens a form on GitHub, partly filled in: drag the file there and complete it. You need a GitHub account, what you send is public, and nothing is published until you submit the form.</source>
        <translation>Es un archivo con el espectro, el receptor usado y lo que ha detectado la app, sin nombres de pilotos ni de redes WiFi. Es más útil tras unos cuantos barridos y con los canales en uso fijados.

Publicar abre un formulario en GitHub, medio relleno: arrastra ahí el archivo y complétalo. Hace falta una cuenta de GitHub, lo que mandes es público y no se publica nada hasta que envíes el formulario.</translation>
    </message>
    <message>
        <source>Publish on GitHub...</source>
        <translation>Publicar en GitHub...</translation>
    </message>
    <message>
        <source>in the block, up to %1 MHz, of WiFi network %2: hit if it uses its whole width</source>
        <translation>en el bloque, de hasta %1 MHz, de la red WiFi %2: lo pisa si usa todo su ancho</translation>
    </message>
    <message>
        <source>on WiFi network %1: seen in the last minutes, not right now</source>
        <translation>encima de la red WiFi %1: vista en los últimos minutos, ahora no</translation>
    </message>
    <message>
        <source>on WiFi network %1: in use</source>
        <translation>encima de la red WiFi %1: en uso</translation>
    </message>
    <message>
        <source>Waiting for the first sweep...</source>
        <translation>Esperando al primer barrido...</translation>
    </message>
    <message>
        <source>Choose the bands and how many pilots will fly, then start the analysis.</source>
        <translation>Elige las bandas y cuántos pilotos van a volar, y empieza el análisis.</translation>
    </message>
    <message>
        <source>Set how many pilots will fly.</source>
        <translation>Indica cuántos pilotos van a volar.</translation>
    </message>
    <message>
        <source>Recommended: %1.</source>
        <translation>Recomendados: %1.</translation>
    </message>
    <message>
        <source>Not enough room for that many pilots in these bands with safe spacing: add bands or fly fewer at once.</source>
        <translation>No caben tantos pilotos en estas bandas con una separación segura: añade bandas o volad menos a la vez.</translation>
    </message>
    <message>
        <source>Even the best channels have noticeable interference here.</source>
        <translation>Incluso los mejores canales tienen interferencia apreciable aquí.</translation>
    </message>
    <message>
        <source>(still learning: let it run a few sweeps)</source>
        <translation>(aún aprendiendo: déjalo unos cuantos barridos)</translation>
    </message>
    <message>
        <source>your pilot %1 is already here</source>
        <translation>ya está aquí tu piloto %1</translation>
    </message>
    <message>
        <source>%1 must change to one of the suggested channels (or pin its channel if it stays).</source>
        <translation>%1 tiene que cambiar a uno de los canales sugeridos (o fija su canal si se queda).</translation>
    </message>
    <message>
        <source>%1 must change to the suggested channels (or pin their channels if they stay).</source>
        <translation>%1 tienen que cambiar a los canales sugeridos (o fija sus canales si se quedan).</translation>
    </message>
</context>
<context>
    <name>ChannelPicker</name>
    <message>
        <source>Channel</source>
        <translation>Canal</translation>
    </message>
    <message>
        <source>Analog</source>
        <translation>Analógico</translation>
    </message>
    <message>
        <source>Analog video: every channel</source>
        <translation>Vídeo analógico: todos los canales</translation>
    </message>
    <message>
        <source>HDZero digital video: its channels only (R, L, E1, F1, F2, F4). It needs 40 MS/s on a USB 3 port.</source>
        <translation>Vídeo digital HDZero: solo sus canales (R, L, E1, F1, F2, F4). Necesita 40 MS/s en un puerto USB 3.</translation>
    </message>
    <message>
        <source>Pick a band and channel</source>
        <translation>Elige banda y canal</translation>
    </message>
    <message>
        <source>Unpin %1 from the list</source>
        <translation>Quitar %1 de la lista</translation>
    </message>
    <message>
        <source>Pin %1 to the list</source>
        <translation>Fijar %1 en la lista</translation>
    </message>
</context>
<context>
    <name>ElrsAnalyzer</name>
    <message>
        <source>Connect the adapter first.</source>
        <translation>Conecta antes el adaptador.</translation>
    </message>
    <message>
        <source>ELRS 2.4 GHz</source>
        <translation>ELRS 2,4 GHz</translation>
    </message>
    <message>
        <source>I fly</source>
        <translation>Vuelo</translation>
    </message>
    <message>
        <source>Racing</source>
        <translation>Carreras</translation>
    </message>
    <message>
        <source>Freestyle</source>
        <translation>Freestyle</translation>
    </message>
    <message>
        <source>Long range</source>
        <translation>Largo alcance</translation>
    </message>
    <message>
        <source>What you fly: it changes which packet rates are suggested</source>
        <translation>Qué vuelas: cambia las tasas de paquetes que se sugieren</translation>
    </message>
    <message>
        <source>ELRS regulatory domain</source>
        <translation>Dominio regulatorio de ELRS</translation>
    </message>
    <message>
        <source>Other ELRS pilots</source>
        <translation>Otros pilotos ELRS</translation>
    </message>
    <message>
        <source>How many other pilots will fly ELRS 2.4 GHz at the same time as you (not counting you). Their packets hop over the same 80 channels and sometimes meet yours. Pilots already flying while you measure also show in the spectrum as short bursts.</source>
        <translation>Cuántos pilotos más van a volar con ELRS de 2,4 GHz a la vez que tú (sin contarte). Sus paquetes saltan por los mismos 80 canales y a veces coinciden con los tuyos. Los que ya vuelan mientras mides también salen en el espectro como ráfagas cortas.</translation>
    </message>
    <message>
        <source>ISM 2.4 GHz (FCC, most countries)</source>
        <translation>ISM 2,4 GHz (FCC, la mayoría de países)</translation>
    </message>
    <message>
        <source>EU LBT (CE_LBT)</source>
        <translation>UE LBT (CE_LBT)</translation>
    </message>
    <message>
        <source>The 2.4 GHz regulatory domain your ELRS firmware was built with (shown as ISM2G4 or CE_LBT). The EU build listens before transmitting above 10 mW and skips the packet when the channel is busy.</source>
        <translation>El dominio regulatorio de 2,4 GHz con el que se compiló tu firmware de ELRS (aparece como ISM2G4 o CE_LBT). El de la UE escucha antes de transmitir por encima de 10 mW y se salta el paquete si el canal está ocupado.</translation>
    </message>
    <message>
        <source>Average</source>
        <translation>Media</translation>
    </message>
    <message>
        <source>Stop</source>
        <translation>Parar</translation>
    </message>
    <message>
        <source>Start analysis</source>
        <translation>Empezar el análisis</translation>
    </message>
    <message>
        <source>Stop when the result is steady</source>
        <translation>Parar cuando el resultado no cambie</translation>
    </message>
    <message>
        <source>Settings</source>
        <translation>Ajustes</translation>
    </message>
    <message>
        <source>last %1 s</source>
        <translation>últimos %1 s</translation>
    </message>
    <message>
        <source>How many recent seconds the graph and the advice average. Fewer: it follows changes sooner; more: it also catches WiFi that only transmits now and then.</source>
        <translation>Cuántos segundos recientes promedian la gráfica y los consejos. Menos: sigue antes los cambios; más: también pilla las WiFi que solo transmiten de vez en cuando.</translation>
    </message>
    <message>
        <source>Stop the analysis by itself once it has run for at least %1 s and the verdict and the suggestions have not changed for %2 s; and after %3 s in any case.</source>
        <translation>Para el análisis solo cuando ha medido al menos %1 s y el veredicto y las sugerencias no han cambiado en %2 s; y a los %3 s en cualquier caso.</translation>
    </message>
    <message>
        <source>On the air</source>
        <translation>En el aire</translation>
    </message>
    <message>
        <source>Signal</source>
        <translation>Señal</translation>
    </message>
    <message>
        <source>Frequency</source>
        <translation>Frecuencia</translation>
    </message>
    <message>
        <source>Peak</source>
        <translation>Pico</translation>
    </message>
    <message>
        <source>Activity</source>
        <translation>Actividad</translation>
    </message>
    <message>
        <source>Ready: press Start analysis.</source>
        <translation>Listo: pulsa Empezar el análisis.</translation>
    </message>
    <message>
        <source>Legend</source>
        <translation>Leyenda</translation>
    </message>
    <message>
        <source>Graph:</source>
        <translation>Gráfica:</translation>
    </message>
    <message>
        <source>ELRS channels:</source>
        <translation>Canales de ELRS:</translation>
    </message>
    <message>
        <source>average level</source>
        <translation>nivel medio</translation>
    </message>
    <message>
        <source>peaks</source>
        <translation>picos</translation>
    </message>
    <message>
        <source>bursts</source>
        <translation>ráfagas</translation>
    </message>
    <message>
        <source>WiFi network</source>
        <translation>red WiFi</translation>
    </message>
    <message>
        <source>sweep</source>
        <translation>barrido</translation>
    </message>
    <message>
        <source>clean</source>
        <translation>limpio</translation>
    </message>
    <message>
        <source>busy at times</source>
        <translation>ocupado a ratos</translation>
    </message>
    <message>
        <source>busy often</source>
        <translation>ocupado a menudo</translation>
    </message>
    <message>
        <source>not measured</source>
        <translation>sin medir</translation>
    </message>
    <message>
        <source>dB over the adapter&apos;s noise floor, measured where the adapter is (the drone&apos;s receiver in flight may hear more or less). This analyzer measures from 2402 MHz up: the two lowest ELRS channels (2400.4 and 2401.4) are not measured, and near the band edges signals read a few dB low.</source>
        <translation>dB sobre el suelo de ruido del adaptador, medidos donde está el adaptador (el receptor del dron en vuelo puede oír más o menos). Este analizador mide a partir de 2402 MHz: los dos canales de ELRS más bajos (2400,4 y 2401,4) no se miden, y cerca de los bordes de la banda las señales salen unos dB más débiles.</translation>
    </message>
    <message>
        <source>Analysing %1-%2 MHz...</source>
        <translation>Analizando %1-%2 MHz...</translation>
    </message>
    <message numerus="yes">
        <source>Stopped after %n sweep(s).</source>
        <translation>
            <numerusform>Parado tras %n barrido.</numerusform>
            <numerusform>Parado tras %n barridos.</numerusform>
        </translation>
    </message>
    <message>
        <source>Stopped: the receiver went back to scanning or watching.</source>
        <translation>Parado: el receptor ha vuelto a escanear o a ver un canal.</translation>
    </message>
    <message numerus="yes">
        <source>Analysing %1-%2 MHz: %n sweep(s) so far.</source>
        <translation>
            <numerusform>Analizando %1-%2 MHz: %n barrido hasta ahora.</numerusform>
            <numerusform>Analizando %1-%2 MHz: %n barridos hasta ahora.</numerusform>
        </translation>
    </message>
    <message>
        <source>Connect adapter</source>
        <translation>Conectar adaptador</translation>
    </message>
    <message>
        <source>Not possible with the ESP32-C5</source>
        <translation>Con el ESP32-C5 no se puede</translation>
    </message>
    <message>
        <source>%1 of 80 ELRS channels measured: %2 clean, %3 busy at times, %4 busy often. About %5 of the hops land on a busy moment.</source>
        <translation>%1 de 80 canales de ELRS medidos: %2 limpios, %3 ocupados a ratos, %4 ocupados a menudo. Más o menos el %5 de los saltos cae en un momento ocupado.</translation>
    </message>
    <message numerus="yes">
        <source>Other pilots would meet about %1 more.</source>
        <translation>
            <numerusform>Los otros pilotos pisarían más o menos un %1 más.</numerusform>
            <numerusform>Los otros pilotos pisarían más o menos un %1 más.</numerusform>
        </translation>
    </message>
    <message>
        <source>Clean band</source>
        <translation>Banda limpia</translation>
    </message>
    <message>
        <source>Some interference</source>
        <translation>Algo de interferencia</translation>
    </message>
    <message>
        <source>Heavy interference</source>
        <translation>Mucha interferencia</translation>
    </message>
    <message>
        <source>Still measuring</source>
        <translation>Aún midiendo</translation>
    </message>
    <message>
        <source>WiFi channel %1</source>
        <translation>Canal WiFi %1</translation>
    </message>
    <message>
        <source>traffic, %1 of the time</source>
        <translation>tráfico, el %1 del tiempo</translation>
    </message>
    <message>
        <source>beacons only (idle)</source>
        <translation>solo beacons (sin tráfico)</translation>
    </message>
    <message>
        <source>whole band</source>
        <translation>toda la banda</translation>
    </message>
    <message>
        <source>short bursts in %1 of the channels</source>
        <translation>ráfagas cortas en el %1 de los canales</translation>
    </message>
    <message>
        <source>Continuous signal</source>
        <translation>Señal continua</translation>
    </message>
    <message>
        <source>always on</source>
        <translation>siempre encendida</translation>
    </message>
    <message>
        <source>Very strong signal nearby</source>
        <translation>Señal muy fuerte cerca</translation>
    </message>
    <message>
        <source>Nothing besides noise</source>
        <translation>Nada aparte del ruido</translation>
    </message>
    <message>
        <source>&lt;b&gt;Packet rate:&lt;/b&gt; the band is clean: &lt;b&gt;F1000&lt;/b&gt; or &lt;b&gt;F500&lt;/b&gt; (FLRC, lowest latency) or &lt;b&gt;500 Hz&lt;/b&gt; (LoRa). The ELRS documentation recommends 500 Hz or faster for racing.</source>
        <translation>&lt;b&gt;Tasa de paquetes:&lt;/b&gt; la banda está limpia: &lt;b&gt;F1000&lt;/b&gt; o &lt;b&gt;F500&lt;/b&gt; (FLRC, la menor latencia) o &lt;b&gt;500 Hz&lt;/b&gt; (LoRa). La documentación de ELRS recomienda 500 Hz o más para carreras.</translation>
    </message>
    <message>
        <source>&lt;b&gt;Packet rate:&lt;/b&gt; &lt;b&gt;500 Hz&lt;/b&gt; (LoRa: the ELRS documentation notes that 2.4 GHz LoRa handles WiFi noise very well) or &lt;b&gt;D500&lt;/b&gt;, which sends every packet twice on 2 different frequencies (higher LQ, a little more latency).</source>
        <translation>&lt;b&gt;Tasa de paquetes:&lt;/b&gt; &lt;b&gt;500 Hz&lt;/b&gt; (LoRa: la documentación de ELRS dice que LoRa en 2,4 GHz aguanta muy bien el ruido de las WiFi) o &lt;b&gt;D500&lt;/b&gt;, que manda cada paquete dos veces en 2 frecuencias distintas (más LQ, algo más de latencia).</translation>
    </message>
    <message>
        <source>&lt;b&gt;Packet rate:&lt;/b&gt; &lt;b&gt;D250&lt;/b&gt; (every packet 4 times across 3 frequencies) or &lt;b&gt;D500&lt;/b&gt; (twice on 2 frequencies): higher LQ, a little more latency. Avoid F1000/F500 without repeats.</source>
        <translation>&lt;b&gt;Tasa de paquetes:&lt;/b&gt; &lt;b&gt;D250&lt;/b&gt; (cada paquete 4 veces repartidas en 3 frecuencias) o &lt;b&gt;D500&lt;/b&gt; (dos veces en 2 frecuencias): más LQ, algo más de latencia. Evita F1000/F500 sin repeticiones.</translation>
    </message>
    <message>
        <source>&lt;b&gt;Packet rate:&lt;/b&gt; &lt;b&gt;250 Hz&lt;/b&gt; (LoRa, more sensitive) or &lt;b&gt;D500&lt;/b&gt; (every packet twice on 2 different frequencies). Avoid F1000.</source>
        <translation>&lt;b&gt;Tasa de paquetes:&lt;/b&gt; &lt;b&gt;250 Hz&lt;/b&gt; (LoRa, más sensible) o &lt;b&gt;D500&lt;/b&gt; (cada paquete dos veces en 2 frecuencias distintas). Evita F1000.</translation>
    </message>
    <message>
        <source>&lt;b&gt;Packet rate:&lt;/b&gt; &lt;b&gt;D250&lt;/b&gt; (every packet 4 times across 3 frequencies) or &lt;b&gt;150 Hz&lt;/b&gt; / &lt;b&gt;100 Hz Full&lt;/b&gt; (LoRa, more sensitive).</source>
        <translation>&lt;b&gt;Tasa de paquetes:&lt;/b&gt; &lt;b&gt;D250&lt;/b&gt; (cada paquete 4 veces repartidas en 3 frecuencias) o &lt;b&gt;150 Hz&lt;/b&gt; / &lt;b&gt;100 Hz Full&lt;/b&gt; (LoRa, más sensibles).</translation>
    </message>
    <message>
        <source>&lt;b&gt;Packet rate:&lt;/b&gt; &lt;b&gt;150 Hz&lt;/b&gt; or &lt;b&gt;100 Hz Full&lt;/b&gt; for range with good response; &lt;b&gt;50 Hz&lt;/b&gt; for the most range (the best sensitivity).</source>
        <translation>&lt;b&gt;Tasa de paquetes:&lt;/b&gt; &lt;b&gt;150 Hz&lt;/b&gt; o &lt;b&gt;100 Hz Full&lt;/b&gt; para alcance con buena respuesta; &lt;b&gt;50 Hz&lt;/b&gt; para el máximo alcance (la mejor sensibilidad).</translation>
    </message>
    <message numerus="yes">
        <source>Estimate from what was measured and %n other pilot(s) flying the same mode. A packet that meets another pilot&apos;s is often still received if it arrives stronger: take it as an upper bound.</source>
        <translation>
            <numerusform>Estimación a partir de lo medido y de %n piloto más volando el mismo modo. Un paquete que coincide con el de otro piloto a menudo llega igual si llega más fuerte: tómalo como un máximo.</numerusform>
            <numerusform>Estimación a partir de lo medido y de %n pilotos más volando el mismo modo. Un paquete que coincide con el de otro piloto a menudo llega igual si llega más fuerte: tómalo como un máximo.</numerusform>
        </translation>
    </message>
    <message>
        <source>Estimate from what was measured: with repeats (D250, D500) a packet is lost only if every frequency it goes out on is busy.</source>
        <translation>Estimación a partir de lo medido: con repeticiones (D250, D500) un paquete solo se pierde si están ocupadas todas las frecuencias en las que sale.</translation>
    </message>
    <message>
        <source>Mode</source>
        <translation>Modo</translation>
    </message>
    <message>
        <source>Modulation</source>
        <translation>Modulación</translation>
    </message>
    <message>
        <source>Sensitivity</source>
        <translation>Sensibilidad</translation>
    </message>
    <message>
        <source>Packets lost (estimate)</source>
        <translation>Paquetes perdidos (estimación)</translation>
    </message>
    <message>
        <source>only Gemini TX modules; Switch if the receiver is not true diversity</source>
        <translation>solo en módulos TX Gemini; Switch si el receptor no es true diversity</translation>
    </message>
    <message>
        <source>a starting point, not from the ELRS documentation: never above your legal limit</source>
        <translation>un punto de partida, no sale de la documentación de ELRS: nunca por encima de tu límite legal</translation>
    </message>
    <message>
        <source>Race turns telemetry off while armed</source>
        <translation>Race apaga la telemetría con el dron armado</translation>
    </message>
    <message>
        <source>In your radio&apos;s ExpressLRS Lua script:</source>
        <translation>En el script Lua de ExpressLRS de tu emisora:</translation>
    </message>
    <message>
        <source>&lt;b&gt;Gemini:&lt;/b&gt; with a Gemini TX module and a true-diversity receiver, every packet goes out at once on two frequencies 40 MHz apart: a hop that lands on a WiFi burst or on another pilot&apos;s packet is not lost. It raises LQ, not range. The ELRS documentation recommends it for events with 6-8 pilots. With a single-antenna receiver, leave the TX in Switch mode.</source>
        <translation>&lt;b&gt;Gemini:&lt;/b&gt; con un módulo TX Gemini y un receptor true diversity, cada paquete sale a la vez en dos frecuencias separadas 40 MHz: un salto que cae en una ráfaga de WiFi o en el paquete de otro piloto no se pierde. Sube el LQ, no el alcance. La documentación de ELRS lo recomienda para eventos de 6-8 pilotos. Con un receptor de una sola antena, deja el TX en modo Switch.</translation>
    </message>
    <message numerus="yes">
        <source>&lt;b&gt;%n other pilot(s):&lt;/b&gt; about %1 of your packets would meet one of theirs on the same channel at the same moment (all on 500 Hz; less with F500, which is on the air for less time). Use your own binding phrase, never a common one: it sets your hop sequence. Turn off the radios of pilots who are not flying: a handset left on in the pits still transmits.</source>
        <translation>
            <numerusform>&lt;b&gt;%n piloto más:&lt;/b&gt; más o menos el %1 de tus paquetes coincidiría con uno suyo en el mismo canal y en el mismo momento (todos a 500 Hz; menos con F500, que está menos tiempo en el aire). Usa tu propia frase de enlace, nunca una común: de ella sale tu secuencia de saltos. Que apaguen la emisora los pilotos que no vuelan: una emisora encendida en boxes sigue transmitiendo.</numerusform>
            <numerusform>&lt;b&gt;%n pilotos más:&lt;/b&gt; más o menos el %1 de tus paquetes coincidiría con uno suyo en el mismo canal y en el mismo momento (todos a 500 Hz; menos con F500, que está menos tiempo en el aire). Usa tu propia frase de enlace, nunca una común: de ella sale tu secuencia de saltos. Que apaguen la emisora los pilotos que no vuelan: una emisora encendida en boxes sigue transmitiendo.</numerusform>
        </translation>
    </message>
    <message>
        <source>&lt;b&gt;Dynamic Power:&lt;/b&gt; set Max Power with some headroom (within your legal limit) and Dynamic to Dyn: the TX lowers power while the link is good and jumps to the maximum when LQ drops. It needs telemetry (not with Telem Ratio Off or Race); with an AUX switch, switch low forces Max Power.</source>
        <translation>&lt;b&gt;Potencia dinámica:&lt;/b&gt; pon Max Power con margen (sin pasar del límite legal) y Dynamic en Dyn: el TX baja la potencia mientras el enlace va bien y salta al máximo cuando cae el LQ. Necesita telemetría (no con Telem Ratio en Off ni en Race); con un interruptor AUX, el interruptor abajo fuerza Max Power.</translation>
    </message>
    <message>
        <source>&lt;b&gt;EU LBT (CE_LBT):&lt;/b&gt; above 10 mW the radios listen before transmitting and skip the packet when the channel is busy (EN 300 328). With this much activity more packets are skipped: fly closer, or remove the sources nearby.</source>
        <translation>&lt;b&gt;UE LBT (CE_LBT):&lt;/b&gt; por encima de 10 mW las radios escuchan antes de transmitir y se saltan el paquete si el canal está ocupado (EN 300 328). Con tanta actividad se saltan más paquetes: vuela más cerca o quita las fuentes cercanas.</translation>
    </message>
    <message numerus="yes">
        <source>&lt;b&gt;WiFi:&lt;/b&gt; strong network on channel %1 (%n network(s)). If it is yours (router, phone hotspot, goggles&apos; or DVR WiFi, a laptop), turn its 2.4 GHz off or move it to 5 GHz. If not, move away from it: distance helps more than any setting. ELRS hops over the whole band, so a WiFi channel cannot be avoided by choosing ELRS channels.</source>
        <translation>
            <numerusform>&lt;b&gt;WiFi:&lt;/b&gt; red fuerte en el canal %1. Si es tuya (router, punto de acceso del móvil, la WiFi de las gafas o del DVR, un portátil), apaga su 2,4 GHz o pásala a 5 GHz. Si no, aléjate de ella: la distancia ayuda más que cualquier ajuste. ELRS salta por toda la banda, así que un canal WiFi no se puede esquivar eligiendo canales de ELRS.</numerusform>
            <numerusform>&lt;b&gt;WiFi:&lt;/b&gt; redes fuertes en los canales %1. Si alguna es tuya (router, punto de acceso del móvil, la WiFi de las gafas o del DVR, un portátil), apaga su 2,4 GHz o pásala a 5 GHz. Si no, aléjate de ellas: la distancia ayuda más que cualquier ajuste. ELRS salta por toda la banda, así que un canal WiFi no se puede esquivar eligiendo canales de ELRS.</numerusform>
        </translation>
    </message>
    <message>
        <source>&lt;b&gt;ELRS&apos;s own WiFi:&lt;/b&gt; the TX module (Enable WiFi), the VRx backpack (Enable VRX WiFi) and the receiver use 2.4 GHz WiFi for updates. The receiver turns its WiFi on by itself if it gets no link for a while (60 s with the default options): power the receiver with the TX already on, and do not leave any of them in WiFi mode while flying.</source>
        <translation>&lt;b&gt;La WiFi del propio ELRS:&lt;/b&gt; el módulo TX (Enable WiFi), el backpack del VRx (Enable VRX WiFi) y el receptor usan WiFi de 2,4 GHz para actualizar. El receptor enciende su WiFi solo si pasa un rato sin enlace (60 s con las opciones por defecto): conecta la batería con el TX ya encendido, y no dejes ninguno en modo WiFi mientras vuelas.</translation>
    </message>
    <message>
        <source>&lt;b&gt;Antennas&lt;/b&gt; (common practice, not from the ELRS documentation): the receiver&apos;s at 90° to each other, out of the carbon frame and away from the VTX antenna and the power wires; the TX antenna not hidden behind your body.</source>
        <translation>&lt;b&gt;Antenas&lt;/b&gt; (práctica habitual, no de la documentación de ELRS): las del receptor a 90° entre sí, fuera del chasis de carbono y lejos de la antena del VTX y de los cables de potencia; la del TX sin taparla con el cuerpo.</translation>
    </message>
    <message>
        <source>&lt;b&gt;Telemetry ratio:&lt;/b&gt; the ELRS documentation recommends &lt;b&gt;Race&lt;/b&gt; for racing: while armed, every packet goes to your sticks (without telemetry there is no Dynamic Power).</source>
        <translation>&lt;b&gt;Ratio de telemetría:&lt;/b&gt; la documentación de ELRS recomienda &lt;b&gt;Race&lt;/b&gt; para carreras: mientras está armado, todos los paquetes van a tus sticks (sin telemetría no hay potencia dinámica).</translation>
    </message>
    <message>
        <source>&lt;b&gt;Telemetry ratio:&lt;/b&gt; &lt;b&gt;Std&lt;/b&gt; (it follows the packet rate). Every telemetry packet is one your sticks do not get (1:64 = one in 64), so do not raise it in a busy band.</source>
        <translation>&lt;b&gt;Ratio de telemetría:&lt;/b&gt; &lt;b&gt;Std&lt;/b&gt; (se ajusta a la tasa de paquetes). Cada paquete de telemetría es uno que no van a tener tus sticks (1:64 = uno de cada 64), así que no lo subas con la banda ocupada.</translation>
    </message>
    <message>
        <source>&lt;b&gt;Another band:&lt;/b&gt; 2.4 GHz is very busy here. If you always fly at this spot, ELRS on 900 MHz (868/915) does not share the band with WiFi; with LR1121 hardware, GemX sends on 900 MHz and 2.4 GHz at once.</source>
        <translation>&lt;b&gt;Otra banda:&lt;/b&gt; aquí los 2,4 GHz están muy ocupados. Si siempre vuelas en este sitio, ELRS de 900 MHz (868/915) no comparte banda con la WiFi; con hardware LR1121, GemX transmite a la vez en 900 MHz y en 2,4 GHz.</translation>
    </message>
    <message>
        <source>&lt;b&gt;About the Lua settings:&lt;/b&gt; the script hides the rates your radio cannot use: pick another one from the table. The names are for SX1280 modules; LR1121 modules have DK250 and DK500 instead of D250 and D500, and no F500 (use 500Hz). Leave the other settings as they are: they do not depend on how busy the band is.</source>
        <translation>&lt;b&gt;Sobre los ajustes del Lua:&lt;/b&gt; el script oculta las tasas que tu emisora no admite: elige otra de la tabla. Son los nombres de los módulos SX1280; los LR1121 tienen DK250 y DK500 en lugar de D250 y D500, y no tienen F500 (usa 500Hz). Deja los demás ajustes como están: no dependen de lo ocupada que esté la banda.</translation>
    </message>
    <message>
        <source>From the ExpressLRS documentation:</source>
        <translation>De la documentación de ExpressLRS:</translation>
    </message>
    <message>
        <source>&lt;b&gt;Packet rate:&lt;/b&gt; &lt;b&gt;250 Hz&lt;/b&gt; or &lt;b&gt;500 Hz&lt;/b&gt; (LoRa): good range and response. F500 also works in a clean band.</source>
        <translation>&lt;b&gt;Tasa de paquetes:&lt;/b&gt; &lt;b&gt;250 Hz&lt;/b&gt; o &lt;b&gt;500 Hz&lt;/b&gt; (LoRa): buen alcance y buena respuesta. Con la banda limpia, F500 también va bien.</translation>
    </message>
    <message>
        <source>Why, and more advice</source>
        <translation>Por qué y más consejos</translation>
    </message>
    <message>
        <source>The ESP32-C5 cannot measure 2.4 GHz yet: this analyzer needs the RTL8812BU adapter. Plug it in and connect it here; the ESP32-C5 stays connected.</source>
        <translation>El ESP32-C5 todavía no puede medir 2,4 GHz: este analizador necesita el adaptador RTL8812BU. Enchúfalo y conéctalo aquí; el ESP32-C5 sigue conectado.</translation>
    </message>
    <message>
        <source>Not measured yet</source>
        <translation>Aún sin medir</translation>
    </message>
    <message>
        <source>the verdict</source>
        <translation>el veredicto</translation>
    </message>
    <message>
        <source>which suggestions apply</source>
        <translation>qué sugerencias salen</translation>
    </message>
    <message numerus="yes">
        <source>Stopped by itself after %n sweep(s): the suggestions had not changed for %1 s. Start again to measure anew.</source>
        <translation>
            <numerusform>Parado solo tras %n barrido: las sugerencias no habían cambiado en %1 s. Empieza otra vez para volver a medir.</numerusform>
            <numerusform>Parado solo tras %n barridos: las sugerencias no habían cambiado en %1 s. Empieza otra vez para volver a medir.</numerusform>
        </translation>
    </message>
    <message>
        <source>Stopped by itself after %1 s: the band keeps changing (last change: %2), so the suggestions cover what was seen in that time. Start again to measure anew.</source>
        <translation>Parado solo tras %1 s: la banda no deja de cambiar (lo último que cambió: %2), así que las sugerencias recogen lo visto en ese tiempo. Empieza otra vez para volver a medir.</translation>
    </message>
    <message>
        <source>Hopping signals (ELRS, Bluetooth, other radios)</source>
        <translation>Señales que saltan (ELRS, Bluetooth, otras emisoras)</translation>
    </message>
    <message>
        <source>&lt;b&gt;Packet rate:&lt;/b&gt; &lt;b&gt;50 Hz&lt;/b&gt; or &lt;b&gt;100 Hz Full&lt;/b&gt; (LoRa, the most sensitive): the link margin is what keeps you flying through the interference.</source>
        <translation>&lt;b&gt;Tasa de paquetes:&lt;/b&gt; &lt;b&gt;50 Hz&lt;/b&gt; o &lt;b&gt;100 Hz Full&lt;/b&gt; (LoRa, las más sensibles): el margen del enlace es lo que te mantiene volando a pesar de la interferencia.</translation>
    </message>
    <message>
        <source>&lt;b&gt;Packet rate:&lt;/b&gt; &lt;b&gt;50 Hz&lt;/b&gt;. For long range here, consider ELRS on 900 MHz instead.</source>
        <translation>&lt;b&gt;Tasa de paquetes:&lt;/b&gt; &lt;b&gt;50 Hz&lt;/b&gt;. Para largo alcance aquí, plantéate ELRS de 900 MHz.</translation>
    </message>
    <message>
        <source>Set it on the ground, never in flight: changing the packet rate drops the link. If you come from a Full rate, turn the receiver off first, because Switch Mode changes too.</source>
        <translation>Cámbialo en tierra, nunca en vuelo: al cambiar la tasa de paquetes se corta el enlace. Si vienes de una tasa Full, apaga antes el receptor, porque también cambia Switch Mode.</translation>
    </message>
    <message>
        <source>&lt;b&gt;Other radios:&lt;/b&gt; short bursts all over the band: Bluetooth, other radio links or other pilots&apos; ELRS. ELRS hops past them; make sure every pilot uses their own binding phrase. If it is your own radio, turn it and the receiver off while measuring: your own link is not interference, but it hides what else is on the air (it hid two WiFi networks in a test).</source>
        <translation>&lt;b&gt;Otras emisoras:&lt;/b&gt; ráfagas cortas por toda la banda: Bluetooth, otros enlaces de radio o el ELRS de otros pilotos. ELRS salta por encima de ellas; asegúrate de que cada piloto usa su propia frase de enlace. Si es tu propia emisora, apágala junto con el receptor mientras mides: tu propio enlace no es interferencia, pero tapa lo demás que hay en el aire (en una prueba tapó dos redes WiFi).</translation>
    </message>
    <message>
        <source>&lt;b&gt;Continuous signal&lt;/b&gt; at %1-%2 MHz (not WiFi): it could be a 2.4 GHz analog video transmitter, a wireless camera or a baby monitor. ELRS loses every hop that lands there: find it and turn it off, or move away from it.</source>
        <translation>&lt;b&gt;Señal continua&lt;/b&gt; en %1-%2 MHz (no es WiFi): puede ser un emisor de vídeo analógico de 2,4 GHz, una cámara inalámbrica o un vigilabebés. ELRS pierde cada salto que cae ahí: búscalo y apágalo, o aléjate de él.</translation>
    </message>
    <message>
        <source>&lt;b&gt;Very strong signal&lt;/b&gt; (%1 dB over the noise) at %2 MHz: something transmits very close to the adapter. A transmitter that close can deafen a receiver even outside its own channel: keep the receiver&apos;s antennas away from the VTX and other radios, and the TX module away from phones and routers.</source>
        <translation>&lt;b&gt;Señal muy fuerte&lt;/b&gt; (%1 dB sobre el ruido) en %2 MHz: algo transmite muy cerca del adaptador. Un emisor tan cerca puede ensordecer a un receptor aunque no esté en su canal: aleja las antenas del receptor del VTX y de otras radios, y el módulo TX de móviles y routers.</translation>
    </message>
    <message>
        <source>Wait for a few sweeps: the suggestions need most of the band measured.</source>
        <translation>Espera unos barridos: las sugerencias necesitan medida la mayor parte de la banda.</translation>
    </message>
    <message>
        <source>Press Start analysis. In a couple of sweeps (a few seconds) you will see how busy each ELRS channel is and how to set up ELRS for it.</source>
        <translation>Pulsa Empezar el análisis. En un par de barridos (unos segundos) verás lo ocupado que está cada canal de ELRS y cómo configurar ELRS para ello.</translation>
    </message>
    <message>
        <source>ELRS hops over all 80 channels in an order set by the binding phrase, and no channel can be left out: what you can choose is how robust each packet is, the power and where the antennas go.</source>
        <translation>ELRS salta por los 80 canales en un orden que sale de la frase de enlace, y no se puede quitar ninguno: lo que sí se puede elegir es lo robusto que es cada paquete, la potencia y dónde van las antenas.</translation>
    </message>
</context>
<context>
    <name>FreqCursor</name>
    <message>
        <source>avg %1 dB · peak %2 dB</source>
        <translation>media %1 dB · pico %2 dB</translation>
    </message>
    <message>
        <source>max %1 dB</source>
        <translation>máx. %1 dB</translation>
    </message>
</context>
<context>
    <name>HeatsDialog</name>
    <message>
        <source>Pilots and heats</source>
        <translation>Pilotos y mangas</translation>
    </message>
    <message>
        <source>Pilots</source>
        <translation>Pilotos</translation>
    </message>
    <message>
        <source>Double-click a name to change it.</source>
        <translation>Doble clic en un nombre para cambiarlo.</translation>
    </message>
    <message>
        <source>Add</source>
        <translation>Añadir</translation>
    </message>
    <message>
        <source>Pilot %1</source>
        <translation>Piloto %1</translation>
    </message>
    <message>
        <source>Remove</source>
        <translation>Quitar</translation>
    </message>
    <message>
        <source>History...</source>
        <translation>Historial...</translation>
    </message>
    <message>
        <source>How the chosen pilot has done in each race.</source>
        <translation>Cómo le ha ido al piloto elegido en cada carrera.</translation>
    </message>
    <message>
        <source>Heats</source>
        <translation>Mangas</translation>
    </message>
    <message>
        <source>New heat</source>
        <translation>Nueva manga</translation>
    </message>
    <message>
        <source>Heat %1</source>
        <translation>Manga %1</translation>
    </message>
    <message>
        <source>Remove heat</source>
        <translation>Quitar manga</translation>
    </message>
    <message>
        <source>Pilot</source>
        <translation>Piloto</translation>
    </message>
    <message>
        <source>Channel</source>
        <translation>Canal</translation>
    </message>
    <message>
        <source>Add pilot to heat</source>
        <translation>Añadir piloto a la manga</translation>
    </message>
    <message>
        <source>Remove from heat</source>
        <translation>Quitar de la manga</translation>
    </message>
    <message>
        <source>Every pilot is already in this heat: add pilots on the left.</source>
        <translation>Todos los pilotos ya están en esta manga: añade pilotos a la izquierda.</translation>
    </message>
    <message>
        <source>%1 is already in this heat.</source>
        <translation>%1 ya está en esta manga.</translation>
    </message>
    <message>
        <source>%1 is already %2&apos;s channel in this heat: two video transmitters on the same frequency interfere.</source>
        <translation>%1 ya es el canal de %2 en esta manga: dos transmisores de vídeo en la misma frecuencia se pisan.</translation>
    </message>
    <message>
        <source>No answer</source>
        <translation>No contesta</translation>
    </message>
    <message>
        <source>Not used</source>
        <translation>Sin usar</translation>
    </message>
    <message>
        <source>Not tested</source>
        <translation>Sin probar</translation>
    </message>
    <message>
        <source>Not valid</source>
        <translation>No válida</translation>
    </message>
    <message>
        <source>Connecting...</source>
        <translation>Conectando...</translation>
    </message>
    <message>
        <source>No plugin</source>
        <translation>Sin el plugin</translation>
    </message>
    <message>
        <source>Different version</source>
        <translation>Otra versión</translation>
    </message>
    <message>
        <source>Connected</source>
        <translation>Conectado</translation>
    </message>
    <message>
        <source>Timer address, for example 192.168.1.50</source>
        <translation>Dirección del cronometrador, por ejemplo 192.168.1.50</translation>
    </message>
    <message>
        <source>The address of a RotorHazard timer with the FPV-PitScope plugin. Then choose RotorHazard as the heat: its pilots and channels are pinned and the race starts and stops with its race.</source>
        <translation>La dirección de un cronometrador RotorHazard con el plugin de FPV-PitScope. Después elige RotorHazard como manga: se fijan sus pilotos y canales, y la carrera empieza y para con la suya.</translation>
    </message>
    <message>
        <source>Test connection</source>
        <translation>Probar conexión</translation>
    </message>
    <message>
        <source>%1 is not an address: write the timer&apos;s, for example 192.168.1.50.</source>
        <translation>%1 no es una dirección: escribe la del cronometrador, por ejemplo 192.168.1.50.</translation>
    </message>
</context>
<context>
    <name>MainWindow</name>
    <message>
        <source>Desktop shortcut created</source>
        <translation>Acceso directo creado en el escritorio</translation>
    </message>
    <message>
        <source>Could not create the shortcut.</source>
        <translation>No se pudo crear el acceso directo.</translation>
    </message>
    <message>
        <source>Experimental mode: other digital signals (DJI...) are listed too</source>
        <translation>Modo experimental: también salen en la lista las demás señales digitales (DJI...)</translation>
    </message>
    <message>
        <source>Scan 5.8 GHz</source>
        <translation>Escanear 5,8 GHz</translation>
    </message>
    <message>
        <source>Stop</source>
        <translation>Parar</translation>
    </message>
    <message>
        <source>E&amp;xperimental mode</source>
        <translation>Modo e&amp;xperimental</translation>
    </message>
    <message>
        <source>An analyzer is using the adapter to measure: there is no video until it stops.</source>
        <translation>Un analizador está usando el adaptador para medir: no hay vídeo hasta que pare.</translation>
    </message>
    <message>
        <source>Stop the analysis</source>
        <translation>Parar el análisis</translation>
    </message>
    <message>
        <source>HDZero on %1: looking for the picture...

It needs 40 MS/s on a USB 3 port. If no picture comes, move the drone further away or lower its power: too strong a signal also loses it.</source>
        <translation>HDZero en %1: buscando la imagen...

Necesita 40 MS/s en un puerto USB 3. Si no sale imagen, aleja el dron o baja su potencia: una señal demasiado fuerte también la pierde.</translation>
    </message>
    <message>
        <source>Stop recording the &amp;video</source>
        <translation>Parar la grabación de &amp;vídeo</translation>
    </message>
    <message>
        <source>Cannot record video: install the ffmpeg program (Linux) or Microsoft&apos;s Media Feature Pack (Windows N editions).</source>
        <translation>No se puede grabar vídeo: instala el programa ffmpeg (Linux) o el Media Feature Pack de Microsoft (ediciones N de Windows).</translation>
    </message>
    <message>
        <source>Start recording the &amp;video</source>
        <translation>Empezar a grabar &amp;vídeo</translation>
    </message>
    <message>
        <source>Record IQ 5 s</source>
        <translation>Grabar IQ 5 s</translation>
    </message>
    <message>
        <source>Pilots found (click to watch):</source>
        <translation>Pilotos encontrados (clic = ver):</translation>
    </message>
    <message>
        <source>%1

Click to control it</source>
        <translation>%1

Toca para controlarla</translation>
    </message>
    <message>
        <source>%1 was opened again: this is its window.</source>
        <translation>Se ha vuelto a abrir %1: esta es su ventana.</translation>
    </message>
    <message>
        <source>The VTX seems to be at about %1 MHz, but %2 MHz is tuned: the picture may be worse.</source>
        <translation>El VTX parece estar a unos %1 MHz, pero están sintonizados %2 MHz: la imagen puede verse peor.</translation>
    </message>
    <message>
        <source>The analyzer is set to the RTL8812BU, which is not connected</source>
        <translation>El analizador tiene elegido el RTL8812BU, que no está conectado</translation>
    </message>
    <message>
        <source>It may be set to a nearby channel, or drifting because it is overheating.</source>
        <translation>Puede estar en un canal cercano, o desviándose porque se ha calentado demasiado.</translation>
    </message>
    <message>
        <source>Stopped: the 2.4 GHz analyzer (ELRS) is using the adapter.</source>
        <translation>Parado: el analizador de 2,4 GHz (ELRS) está usando el adaptador.</translation>
    </message>
    <message>
        <source>Scan 1 channel</source>
        <translation>Escanear 1 canal</translation>
    </message>
    <message>
        <source>Scan %1 channels</source>
        <translation>Escanear %1 canales</translation>
    </message>
    <message>
        <source>Sweep the whole 5.3-5.9 GHz range</source>
        <translation>Barrer todo el rango de 5,3 a 5,9 GHz</translation>
    </message>
    <message>
        <source>Choose which channels to scan</source>
        <translation>Elegir qué canales escanear</translation>
    </message>
    <message>
        <source>40 MS/s (USB 3)</source>
        <translation>40 MS/s (USB 3)</translation>
    </message>
    <message>
        <source>Sample rate while watching a channel. 20 MS/s gives the same picture; 40 MS/s needs USB 3 and a fast host.</source>
        <translation>Muestreo al ver un canal. 20 MS/s da la misma imagen; 40 MS/s necesita USB 3 y un equipo rápido.</translation>
    </message>
    <message>
        <source>AGC</source>
        <translation>AGC</translation>
    </message>
    <message>
        <source>Receiver gain: automatic (AGC) or fixed.</source>
        <translation>Ganancia del receptor: automática (AGC) o fija.</translation>
    </message>
    <message>
        <source>Sample rate</source>
        <translation>Muestreo</translation>
    </message>
    <message>
        <source>Detailed, with an ESP32-P4 board only: 526 pixels per line, full colour and every line. With NTSC video, about 30 pictures per second on Windows and 18 elsewhere.</source>
        <translation>Detallada, solo con una placa con ESP32-P4: 526 píxeles por línea, a todo color y con todas las líneas. Con vídeo NTSC, unas 30 imágenes por segundo en Windows y 18 en los demás.</translation>
    </message>
    <message>
        <source>Detailed</source>
        <translation>Detallada</translation>
    </message>
    <message>
        <source>Sharp</source>
        <translation>Nítida</translation>
    </message>
    <message>
        <source>Smooth</source>
        <translation>Fluida</translation>
    </message>
    <message>
        <source>Colour</source>
        <translation>Color</translation>
    </message>
    <message>
        <source>Black and white</source>
        <translation>Blanco y negro</translation>
    </message>
    <message>
        <source>Gain</source>
        <translation>Ganancia</translation>
    </message>
    <message>
        <source>&amp;File</source>
        <translation>&amp;Archivo</translation>
    </message>
    <message>
        <source>Take a &amp;snapshot</source>
        <translation>Hacer una &amp;captura</translation>
    </message>
    <message>
        <source>Snapshots folder</source>
        <translation>Carpeta de capturas</translation>
    </message>
    <message>
        <source>Videos folder</source>
        <translation>Carpeta de vídeos</translation>
    </message>
    <message>
        <source>Open</source>
        <translation>Abrir</translation>
    </message>
    <message>
        <source>Change...</source>
        <translation>Cambiar...</translation>
    </message>
    <message>
        <source>Open &amp;recordings folder</source>
        <translation>Abrir carpeta de &amp;grabaciones</translation>
    </message>
    <message>
        <source>Open &amp;log folder</source>
        <translation>Abrir carpeta del &amp;log</translation>
    </message>
    <message>
        <source>Create &amp;desktop shortcut</source>
        <translation>Crear acceso directo en el &amp;escritorio</translation>
    </message>
    <message>
        <source>Install adapter &amp;driver (WinUSB)...</source>
        <translation>Instalar &amp;driver del adaptador (WinUSB)...</translation>
    </message>
    <message>
        <source>&amp;Quit</source>
        <translation>&amp;Salir</translation>
    </message>
    <message>
        <source>&amp;View</source>
        <translation>&amp;Ver</translation>
    </message>
    <message>
        <source>Picture shape</source>
        <translation>Forma de la imagen</translation>
    </message>
    <message>
        <source>4:3 (standard analog)</source>
        <translation>4:3 (analógico estándar)</translation>
    </message>
    <message>
        <source>16:9 (camera in widescreen mode)</source>
        <translation>16:9 (cámara en modo panorámico)</translation>
    </message>
    <message>
        <source>Stretch to the window</source>
        <translation>Estirar a la ventana</translation>
    </message>
    <message>
        <source>Crop the borders (overscan)</source>
        <translation>Recortar los bordes (sobrebarrido)</translation>
    </message>
    <message>
        <source>Hide the dirty edges of the analog picture, as a TV does (3 % per side)</source>
        <translation>Oculta los bordes sucios de la imagen analógica, como hace un televisor (3 % por lado)</translation>
    </message>
    <message>
        <source>&amp;Mosaic: every receiver at once</source>
        <translation>&amp;Mosaico: todos los receptores a la vez</translation>
    </message>
    <message>
        <source>With several receivers (the adapter and ESP32-C5 boards), the picture of each one side by side. The panel on the left controls the highlighted one: click another picture to control it.</source>
        <translation>Con varios receptores (el adaptador y placas ESP32-C5), la imagen de cada uno a la vez. El panel de la izquierda controla la resaltada: toca otra imagen para controlarla.</translation>
    </message>
    <message>
        <source>&amp;Theme</source>
        <translation>&amp;Tema</translation>
    </message>
    <message>
        <source>System</source>
        <translation>Sistema</translation>
    </message>
    <message>
        <source>Light</source>
        <translation>Claro</translation>
    </message>
    <message>
        <source>Dark</source>
        <translation>Oscuro</translation>
    </message>
    <message>
        <source>Colour-blind friendly colours</source>
        <translation>Colores para daltónicos</translation>
    </message>
    <message>
        <source>Clean, some interference and busy in blue, yellow and red, and channel marks that also differ in shape: full, half and crossed out</source>
        <translation>Limpio, algo de interferencia y ocupado en azul, amarillo y rojo, y marcas de canal que también se distinguen por la forma: llena, a medias y con aspa</translation>
    </message>
    <message>
        <source>Full screen	F</source>
        <translation>Pantalla completa	F</translation>
    </message>
    <message>
        <source>&amp;Options</source>
        <translation>&amp;Opciones</translation>
    </message>
    <message>
        <source>&amp;Connect the adapter on startup</source>
        <translation>&amp;Conectar el adaptador al abrir</translation>
    </message>
    <message>
        <source>&amp;Developer mode</source>
        <translation>Modo &amp;desarrollador</translation>
    </message>
    <message>
        <source>Shows sample rate, gain, IQ recording and the receiver&apos;s technical data</source>
        <translation>Muestra el muestreo, la ganancia, la grabación IQ y los datos técnicos del receptor</translation>
    </message>
    <message>
        <source>Check for new &amp;versions</source>
        <translation>Buscar &amp;versiones nuevas</translation>
    </message>
    <message>
        <source>Ask GitHub every hour whether there is a new version, and offer to install it</source>
        <translation>Pregunta a GitHub cada hora si hay una versión nueva y ofrece instalarla</translation>
    </message>
    <message>
        <source>Features still being tested: the scan also lists the other digital signals (DJI...), so you can see which channels are taken and record their signal in developer mode. HDZero is always listed.</source>
        <translation>Funciones aún en pruebas: el escaneo también lista las demás señales digitales (DJI...), para ver qué canales están ocupados y grabar su señal en modo desarrollador. HDZero sale siempre.</translation>
    </message>
    <message>
        <source>When Video is first opened</source>
        <translation>Al entrar en Vídeo por primera vez</translation>
    </message>
    <message>
        <source>Go back to the &amp;last channel</source>
        <translation>Volver al &amp;último canal visto</translation>
    </message>
    <message>
        <source>&amp;Scan the bands</source>
        <translation>&amp;Escanear las bandas</translation>
    </message>
    <message>
        <source>&amp;Language</source>
        <translation>&amp;Idioma</translation>
    </message>
    <message>
        <source>&amp;System default</source>
        <translation>Idioma del &amp;sistema</translation>
    </message>
    <message>
        <source>An analyzer is using the ESP32-C5 to measure: there is no video until it stops.</source>
        <translation>Un analizador está usando el ESP32-C5 para medir: no hay vídeo hasta que pare.</translation>
    </message>
    <message>
        <source>Use Auto</source>
        <translation>Usar Automático</translation>
    </message>
    <message>
        <source>Connect your receiver:</source>
        <translation>Conecta tu receptor:</translation>
    </message>
    <message>
        <source>Close</source>
        <translation>Cerrar</translation>
    </message>
    <message>
        <source>F / double-click: full screen   O: OSD   Esc: leave full screen
S: snapshot   R: record video</source>
        <translation>F / doble clic: pantalla completa   O: OSD   Esc: salir de pantalla completa
S: captura   R: grabar vídeo</translation>
    </message>
    <message>
        <source>Press &quot;%1&quot; and then &quot;Scan&quot;.</source>
        <translation>Pulsa &quot;%1&quot; y luego &quot;Escanear&quot;.</translation>
    </message>
    <message>
        <source>Exit full screen (Esc)</source>
        <translation>Salir de pantalla completa (Esc)</translation>
    </message>
    <message>
        <source>Full screen (F)</source>
        <translation>Pantalla completa (F)</translation>
    </message>
    <message>
        <source>Tune</source>
        <translation>Sintonizar</translation>
    </message>
    <message>
        <source>Tune to where the VTX seems to be</source>
        <translation>Sintonizar la frecuencia donde parece estar el VTX</translation>
    </message>
    <message>
        <source>Ignore</source>
        <translation>Ignorar</translation>
    </message>
    <message>
        <source>Hide this notice until another frequency is tuned</source>
        <translation>Quitar este aviso hasta que se sintonice otra frecuencia</translation>
    </message>
    <message>
        <source>No adapter connected</source>
        <translation>No hay ningún adaptador conectado</translation>
    </message>
    <message>
        <source>No ESP32-C5 connected</source>
        <translation>No hay ningún ESP32-C5 conectado</translation>
    </message>
    <message>
        <source>Install the ESP32-C5 &amp;firmware (pitscope-c5)</source>
        <translation>Instalar el &amp;firmware del ESP32-C5 (pitscope-c5)</translation>
    </message>
    <message>
        <source>Connect ESP32-C5</source>
        <translation>Conectar ESP32-C5</translation>
    </message>
    <message>
        <source>&amp;Help</source>
        <translation>A&amp;yuda</translation>
    </message>
    <message>
        <source>&amp;Manual and source code (GitHub)</source>
        <translation>&amp;Manual y código (GitHub)</translation>
    </message>
    <message>
        <source>&amp;About %1</source>
        <translation>&amp;Acerca de %1</translation>
    </message>
    <message>
        <source>Digital signal, %1 MHz wide: its video cannot be shown (this program decodes analog video and HDZero only). In developer mode you can record its raw signal (Record IQ).</source>
        <translation>Señal digital de %1 MHz de ancho: su vídeo no se puede mostrar (este programa solo decodifica vídeo analógico y HDZero). En modo desarrollador se puede grabar su señal (Grabar IQ).</translation>
    </message>
    <message>
        <source>Connect adapter</source>
        <translation>Conectar adaptador</translation>
    </message>
    <message>
        <source>Picture: Sharp has more detail (the OSD can be read), but not every line is refreshed in each picture; Smooth refreshes almost every line, with less detail. Black and white leaves out the board&apos;s colour.</source>
        <translation>Imagen: Nítida tiene más detalle (se lee el OSD), pero no todas las líneas se renuevan en cada imagen; Fluida renueva casi todas las líneas, con menos detalle. Blanco y negro prescinde del color de la placa.</translation>
    </message>
    <message>
        <source>Connecting to the adapter...</source>
        <translation>Conectando con el adaptador...</translation>
    </message>
    <message>
        <source>%1 on %2: this program cannot show this video mode.

Choose 720p60, 540p or 1080p30 in the VTX.</source>
        <translation>%1 en %2: este programa no puede mostrar este modo de vídeo.

Elige 720p60, 540p o 1080p30 en el VTX.</translation>
    </message>
    <message>
        <source>%1 on %2, %3 MHz wide.

It is digital video: this program shows analog video only and cannot decode it.
In developer mode (Options menu), &quot;Record IQ&quot; saves the raw signal for analysis.</source>
        <translation>%1 en %2, de %3 MHz de ancho.

Es vídeo digital: este programa solo muestra vídeo analógico y no puede decodificarlo.
En el modo desarrollador (menú Opciones), «Grabar IQ» guarda la señal sin procesar para analizarla.</translation>
    </message>
    <message>
        <source>Adapter ready. Scan or pick a channel.</source>
        <translation>Adaptador listo. Escanea o elige un canal.</translation>
    </message>
    <message>
        <source>The driver installer (driver\windows-driver.ps1) was not found.</source>
        <translation>No se encuentra el instalador del driver (driver\windows-driver.ps1).</translation>
    </message>
    <message>
        <source>The driver installer next to the program (driver\windows-driver.ps1 and its .inf) is not the one of this version, or it has been modified: it will not be run as administrator. Download the program again.</source>
        <translation>El instalador del driver que hay junto al programa (driver\windows-driver.ps1 y su .inf) no es el de esta versión o se ha modificado: no se ejecutará como administrador. Vuelve a descargar el programa.</translation>
    </message>
    <message>
        <source>This installs the WinUSB driver for the adapter, once. Windows will ask for administrator permission.

It creates a local certificate to sign the driver (its private key is deleted right after signing) and adds it to the trusted stores of this PC; it replaces Zadig and survives unplugging the adapter. It can be removed with the same script and -Uninstall.

Close this program after installing and unplug and replug the adapter. Continue?</source>
        <translation>Esto instala el driver WinUSB del adaptador, una sola vez. Windows pedirá permiso de administrador.

Crea un certificado local para firmar el driver (su clave privada se borra nada más firmar) y lo añade a los almacenes de confianza de este PC; sustituye a Zadig y se mantiene al desenchufar el adaptador. Se puede quitar con el mismo script y -Uninstall.

Al terminar, cierra este programa y desenchufa y vuelve a enchufar el adaptador. ¿Continuar?</translation>
    </message>
    <message>
        <source>Driver installation cancelled</source>
        <translation>Instalación del driver cancelada</translation>
    </message>
    <message>
        <source>About %1</source>
        <translation>Acerca de %1</translation>
    </message>
    <message>
        <source>&lt;h3&gt;%1 %2&lt;/h3&gt;&lt;p&gt;FPV channel analyzer and race assistant with a 5.8 GHz video receiver, with an RTL8812BU USB WiFi adapter or an ESP32-C5 board.&lt;/p&gt;&lt;p&gt;It owes a lot to other free projects: &lt;a href=&apos;https://github.com/gilankpam/kepyur&apos;&gt;kepyur&lt;/a&gt; (gilankpam), for the starting point of the radio and of the video decoders; &lt;a href=&apos;https://github.com/Auburn/fpvDROID&apos;&gt;fpvDROID&lt;/a&gt; (Auburn), for the analog and HDZero video decoders; &lt;a href=&apos;https://github.com/gilankpam/wifi-sdr&apos;&gt;wifi-sdr&lt;/a&gt;, &lt;a href=&apos;https://github.com/snokvist/devourer&apos;&gt;devourer&lt;/a&gt; and libusb, for the adapter; &lt;a href=&apos;https://github.com/pit711/espsoup-firmware&apos;&gt;ESPsoup&lt;/a&gt; (pit711), for the board&apos;s firmware; and Qt and FFmpeg.&lt;/p&gt;&lt;p&gt;GPL-2.0 license &amp;middot; &lt;a href=&apos;%3&apos;&gt;%3&lt;/a&gt;&lt;/p&gt;</source>
        <translation>&lt;h3&gt;%1 %2&lt;/h3&gt;&lt;p&gt;Analizador de canales y asistente de carreras FPV con receptor de vídeo de 5,8 GHz, con un adaptador WiFi USB RTL8812BU o una placa ESP32-C5.&lt;/p&gt;&lt;p&gt;Debe mucho a otros proyectos libres: &lt;a href=&apos;https://github.com/gilankpam/kepyur&apos;&gt;kepyur&lt;/a&gt; (gilankpam), por el punto de partida de la radio y de los decodificadores de vídeo; &lt;a href=&apos;https://github.com/Auburn/fpvDROID&apos;&gt;fpvDROID&lt;/a&gt; (Auburn), por los decodificadores de vídeo analógico y HDZero; &lt;a href=&apos;https://github.com/gilankpam/wifi-sdr&apos;&gt;wifi-sdr&lt;/a&gt;, &lt;a href=&apos;https://github.com/snokvist/devourer&apos;&gt;devourer&lt;/a&gt; y libusb, por el adaptador; &lt;a href=&apos;https://github.com/pit711/espsoup-firmware&apos;&gt;ESPsoup&lt;/a&gt; (pit711), por el firmware de la placa; y Qt y FFmpeg.&lt;/p&gt;&lt;p&gt;Licencia GPL-2.0 &amp;middot; &lt;a href=&apos;%3&apos;&gt;%3&lt;/a&gt;&lt;/p&gt;</translation>
    </message>
    <message>
        <source>Folder for the videos</source>
        <translation>Carpeta para los vídeos</translation>
    </message>
    <message>
        <source>Folder for the snapshots</source>
        <translation>Carpeta para las capturas</translation>
    </message>
    <message>
        <source>Videos will be saved in %1</source>
        <translation>Los vídeos se guardarán en %1</translation>
    </message>
    <message>
        <source>Snapshots will be saved in %1</source>
        <translation>Las capturas se guardarán en %1</translation>
    </message>
    <message>
        <source>No picture to capture</source>
        <translation>No hay imagen que capturar</translation>
    </message>
    <message>
        <source>Could not create the folder %1.</source>
        <translation>No se pudo crear la carpeta %1.</translation>
    </message>
    <message>
        <source>Could not save the snapshot to %1</source>
        <translation>No se pudo guardar la captura en %1</translation>
    </message>
    <message>
        <source>Snapshot saved: %1</source>
        <translation>Captura guardada: %1</translation>
    </message>
    <message>
        <source>Finishing the video...</source>
        <translation>Terminando el vídeo...</translation>
    </message>
    <message>
        <source>Only %1 MB free in %2: the video takes about 60 MB per minute.</source>
        <translation>Solo quedan %1 MB libres en %2: el vídeo ocupa unos 60 MB por minuto.</translation>
    </message>
    <message>
        <source>Recording video to %1</source>
        <translation>Grabando vídeo en %1</translation>
    </message>
    <message>
        <source>The disk is almost full (%1 MB free): the video recording was stopped.

%2</source>
        <translation>El disco está casi lleno (%1 MB libres): se ha parado la grabación de vídeo.

%2</translation>
    </message>
    <message>
        <source>Video saved: %1 (%2 s, %3 MB)</source>
        <translation>Vídeo guardado: %1 (%2 s, %3 MB)</translation>
    </message>
    <message numerus="yes">
        <source>%n frame(s) lost: the encoder could not keep up</source>
        <translation>
            <numerusform>%n fotograma perdido: el codificador no daba abasto</numerusform>
            <numerusform>%n fotogramas perdidos: el codificador no daba abasto</numerusform>
        </translation>
    </message>
    <message>
        <source>No video recorded: no picture was received</source>
        <translation>No se ha grabado vídeo: no llegó ninguna imagen</translation>
    </message>
    <message>
        <source>The video recording stopped because of an error:
%1

What was recorded until then was saved in %2</source>
        <translation>La grabación de vídeo se ha parado por un error:
%1

Lo grabado hasta entonces se ha guardado en %2</translation>
    </message>
    <message>
        <source>The video recording failed:
%1

%2</source>
        <translation>Falló la grabación de vídeo:
%1

%2</translation>
    </message>
    <message>
        <source>Snapshot</source>
        <translation>Captura</translation>
    </message>
    <message>
        <source>Save the current picture as PNG (S)</source>
        <translation>Guarda la imagen actual en PNG (S)</translation>
    </message>
    <message>
        <source>Save the current picture as PNG (S). Folder: %1</source>
        <translation>Guarda la imagen actual en PNG (S). Carpeta: %1</translation>
    </message>
    <message>
        <source>Recording to %1. Press again (R) to stop.</source>
        <translation>Grabando en %1. Pulsa otra vez (R) para parar.</translation>
    </message>
    <message>
        <source>Record video</source>
        <translation>Grabar vídeo</translation>
    </message>
    <message>
        <source>Record the picture to an MP4 file (R); press again to stop. Folder: %1</source>
        <translation>Graba la imagen en un archivo MP4 (R); pulsa otra vez para parar. Carpeta: %1</translation>
    </message>
    <message>
        <source>Disconnect %1</source>
        <translation>Desconectar %1</translation>
    </message>
    <message>
        <source>Connecting %1...</source>
        <translation>Conectando %1...</translation>
    </message>
    <message>
        <source>Connect %1</source>
        <translation>Conectar %1</translation>
    </message>
    <message>
        <source>Adapter ready</source>
        <translation>Adaptador listo</translation>
    </message>
    <message>
        <source>Could not open the adapter</source>
        <translation>No se pudo abrir el adaptador</translation>
    </message>
    <message>
        <source>Recording...</source>
        <translation>Grabando...</translation>
    </message>
    <message>
        <source>Saves 5 s of the raw signal of the channel being watched (about %1 MB at %2 MS/s), for analysis or replay with kepyur&apos;s kp_replay. A .sigmf-meta file next to it opens it in inspectrum, GNU Radio or Universal Radio Hacker.</source>
        <translation>Guarda 5 s de la señal sin procesar del canal que estás viendo (unos %1 MB a %2 MS/s), para analizarla o reproducirla con kp_replay de kepyur. Con el fichero .sigmf-meta que se guarda al lado se abre en inspectrum, GNU Radio o Universal Radio Hacker.</translation>
    </message>
    <message>
        <source>At %1 MS/s only about %2 MHz of this %3 MHz wide signal fit: choose 40 MS/s to record all of it.</source>
        <translation>A %1 MS/s solo caben unos %2 MHz de esta señal de %3 MHz: elige 40 MS/s para grabarla entera.</translation>
    </message>
    <message>
        <source>Not enough free space in %1: the recording needs about %2 MB and there are %3 MB free.</source>
        <translation>No hay espacio suficiente en %1: la grabación necesita unos %2 MB y quedan %3 MB libres.</translation>
    </message>
    <message>
        <source>Recording %1 s (about %2 MB) to %3.cs16...</source>
        <translation>Grabando %1 s (unos %2 MB) en %3.cs16...</translation>
    </message>
    <message>
        <source>WARNING: at %1 MS/s only part of this %2 MHz wide signal is recorded.</source>
        <translation>AVISO: a %1 MS/s solo se graba parte de esta señal de %2 MHz.</translation>
    </message>
    <message>
        <source>Recorded: %1 (%2 MB)</source>
        <translation>Grabado: %1 (%2 MB)</translation>
    </message>
    <message numerus="yes">
        <source>WARNING: %n gap(s) in the stream, listed in the .json</source>
        <translation>
            <numerusform>AVISO: %n hueco en el flujo, anotado en el .json</numerusform>
            <numerusform>AVISO: %n huecos en el flujo, anotados en el .json</numerusform>
        </translation>
    </message>
    <message>
        <source>incomplete, the channel was left while recording</source>
        <translation>incompleta, se dejó de ver el canal durante la grabación</translation>
    </message>
    <message>
        <source>the file could not be created, see the log (File &gt; Open log folder)</source>
        <translation>no se pudo crear el fichero, mira el log (Archivo &gt; Abrir carpeta del log)</translation>
    </message>
    <message>
        <source>Recording failed: %1</source>
        <translation>La grabación falló: %1</translation>
    </message>
    <message>
        <source>Adapter disconnected</source>
        <translation>Adaptador desconectado</translation>
    </message>
    <message>
        <source>HDZero</source>
        <translation>HDZero</translation>
    </message>
    <message>
        <source>HDZero narrow</source>
        <translation>HDZero estrecho</translation>
    </message>
    <message>
        <source>digital %1 MHz</source>
        <translation>digital %1 MHz</translation>
    </message>
    <message>
        <source>DJI %1 MHz</source>
        <translation>DJI %1 MHz</translation>
    </message>
    <message>
        <source>Stopped: the 5.8 GHz analyzer (video) is using the adapter.</source>
        <translation>Parado: el analizador de 5,8 GHz (vídeo) está usando el adaptador.</translation>
    </message>
    <message>
        <source>Analyzer running: no video until it stops</source>
        <translation>Analizador en marcha: sin vídeo hasta que pare</translation>
    </message>
    <message>
        <source>Analyzer stopped</source>
        <translation>Analizador parado</translation>
    </message>
    <message>
        <source>Adapter</source>
        <translation>Adaptador</translation>
    </message>
    <message>
        <source>Connecting to the ESP32-C5...</source>
        <translation>Conectando con el ESP32-C5...</translation>
    </message>
    <message>
        <source>ESP32-C5 ready. Scan or pick a channel.</source>
        <translation>ESP32-C5 listo. Escanea o elige un canal.</translation>
    </message>
    <message>
        <source>Could not open the adapter:
%1

Plug it in and press &quot;%2&quot;.</source>
        <translation>No se pudo abrir el adaptador:
%1

Conéctalo y pulsa &quot;%2&quot;.</translation>
    </message>
    <message>
        <source>Could not open the ESP32-C5:
%1

Plug it in and press &quot;%2&quot;.</source>
        <translation>No se pudo abrir el ESP32-C5:
%1

Conéctalo y pulsa &quot;%2&quot;.</translation>
    </message>
    <message>
        <source>Analog</source>
        <translation>Analógico</translation>
    </message>
    <message>
        <source>Pinned channel: click to watch it. Right-click to unpin it.</source>
        <translation>Canal fijado: clic para verlo. Clic derecho para quitarlo.</translation>
    </message>
    <message>
        <source>%1 unpinned from the list</source>
        <translation>%1 quitado de la lista</translation>
    </message>
    <message>
        <source>%1 pinned to the list</source>
        <translation>%1 fijado en la lista</translation>
    </message>
    <message>
        <source>Unpin %1 from the list</source>
        <translation>Quitar %1 de la lista</translation>
    </message>
    <message>
        <source>%1 MHz is between several standard channels (%2): from the frequency alone it is not possible to tell which one. Right-click to say which one is yours.</source>
        <translation>%1 MHz está entre varios canales estándar (%2): solo con la frecuencia no se puede saber cuál es. Clic derecho para decir cuál es el tuyo.</translation>
    </message>
    <message>
        <source>Channel %1, as you chose (it could also be %2). Right-click to change it.</source>
        <translation>Canal %1, como elegiste (también podría ser %2). Clic derecho para cambiarlo.</translation>
    </message>
    <message>
        <source>HDZero on %1: click to watch it. It needs 40 MS/s on a USB 3 port.</source>
        <translation>HDZero en %1: clic para verlo. Necesita 40 MS/s en un puerto USB 3.</translation>
    </message>
    <message>
        <source>Which channel is it? (%1 MHz)</source>
        <translation>¿Qué canal es? (%1 MHz)</translation>
    </message>
    <message>
        <source>%1 will be shown as %2 from now on</source>
        <translation>%1 se mostrará como %2 a partir de ahora</translation>
    </message>
    <message>
        <source>Scanning %1/%2</source>
        <translation>Escaneando %1/%2</translation>
    </message>
    <message>
        <source>%1 (digital, no picture)</source>
        <translation>%1 (digital, sin imagen)</translation>
    </message>
    <message>
        <source>%1 B/W</source>
        <translation>%1 B/N</translation>
    </message>
    <message>
        <source>no sync</source>
        <translation>sin sincronismo</translation>
    </message>
    <message>
        <source>%1: this video mode cannot be shown</source>
        <translation>%1: este modo de vídeo no se puede mostrar</translation>
    </message>
    <message>
        <source>HDZero: no picture yet</source>
        <translation>HDZero: aún sin imagen</translation>
    </message>
    <message>
        <source>idle</source>
        <translation>reposo</translation>
    </message>
    <message>
        <source>scan</source>
        <translation>escaneo</translation>
    </message>
    <message>
        <source>watch</source>
        <translation>viendo</translation>
    </message>
    <message>
        <source>test</source>
        <translation>prueba</translation>
    </message>
    <message>
        <source>unknown</source>
        <translation>desconocido</translation>
    </message>
    <message>
        <source>mode: %1  rx: %2</source>
        <translation>modo: %1  rx: %2</translation>
    </message>
    <message>
        <source>%1 MS/s%2  lock %3%  %4 fps</source>
        <translation>%1 MS/s%2  lock %3%  %4 fps</translation>
    </message>
    <message>
        <source> (fallback)</source>
        <translation> (fallback)</translation>
    </message>
    <message>
        <source>dropped: %1  restarts: %2</source>
        <translation>perdidos: %1  reinicios: %2</translation>
    </message>
    <message>
        <source>HDZero: EVM %1 dB  late banks: %2  missing packets: %3</source>
        <translation>HDZero: EVM %1 dB  bancos tarde: %2  paquetes que faltan: %3</translation>
    </message>
    <message>
        <source>dropped: %1</source>
        <translation>perdidos: %1</translation>
    </message>
    <message>
        <source>error: %1</source>
        <translation>error: %1</translation>
    </message>
    <message>
        <source>WARNING: USB 2, no 40 MS/s. Use a USB 3 port.</source>
        <translation>AVISO: USB 2, sin 40 MS/s. Usa un puerto USB 3.</translation>
    </message>
</context>
<context>
    <name>NavBar</name>
    <message>
        <source>Receive</source>
        <translation>Recibir</translation>
    </message>
    <message>
        <source>Analyze</source>
        <translation>Analizar</translation>
    </message>
    <message>
        <source>Video</source>
        <translation>Vídeo</translation>
    </message>
    <message>
        <source>5.8 GHz channels</source>
        <translation>Canales 5,8 GHz</translation>
    </message>
    <message>
        <source>ELRS 2.4 GHz</source>
        <translation>ELRS 2,4 GHz</translation>
    </message>
    <message>
        <source>5.8 GHz</source>
        <translation>5,8 GHz</translation>
    </message>
    <message>
        <source>Expand the sidebar</source>
        <translation>Desplegar la barra lateral</translation>
    </message>
    <message>
        <source>Collapse the sidebar</source>
        <translation>Plegar la barra lateral</translation>
    </message>
    <message>
        <source>%1 (measuring)</source>
        <translation>%1 (midiendo)</translation>
    </message>
    <message>
        <source>Receivers</source>
        <translation>Receptores</translation>
    </message>
    <message>
        <source>Connect or disconnect each receiver</source>
        <translation>Conectar o desconectar cada receptor</translation>
    </message>
</context>
<context>
    <name>PilotHistoryDialog</name>
    <message>
        <source>History of %1</source>
        <translation>Historial de %1</translation>
    </message>
    <message>
        <source>Date</source>
        <translation>Fecha</translation>
    </message>
    <message>
        <source>Heat</source>
        <translation>Manga</translation>
    </message>
    <message>
        <source>Channel</source>
        <translation>Canal</translation>
    </message>
    <message>
        <source>Video quality</source>
        <translation>Calidad del vídeo</translation>
    </message>
    <message>
        <source>SNR (median / low)</source>
        <translation>SNR (mediana / baja)</translation>
    </message>
    <message>
        <source>Dropouts</source>
        <translation>Cortes</translation>
    </message>
    <message>
        <source>Intruders</source>
        <translation>Intrusos</translation>
    </message>
    <message>
        <source>Serious</source>
        <translation>Graves</translation>
    </message>
    <message>
        <source>Warnings</source>
        <translation>Avisos</translation>
    </message>
    <message>
        <source>not seen</source>
        <translation>no visto</translation>
    </message>
    <message>
        <source>No races yet: they are recorded when a race with this pilot in a heat ends.</source>
        <translation>Aún no hay carreras: se apuntan al acabar una carrera con este piloto en una manga.</translation>
    </message>
    <message>
        <source>Races: %1</source>
        <translation>Carreras: %1</translation>
    </message>
    <message>
        <source>video quality %1 (median)</source>
        <translation>calidad del vídeo %1 (mediana)</translation>
    </message>
    <message>
        <source>SNR %1</source>
        <translation>SNR %1</translation>
    </message>
    <message>
        <source>dropouts %1 %</source>
        <translation>cortes %1 %</translation>
    </message>
    <message>
        <source>not seen in %1</source>
        <translation>no se le vio en %1</translation>
    </message>
    <message>
        <source>%1 serious, %2 warnings</source>
        <translation>%1 graves, %2 avisos</translation>
    </message>
    <message>
        <source>%1 (%2, races: %3)</source>
        <translation>%1 (%2, carreras: %3)</translation>
    </message>
    <message>
        <source>%1 (not seen, races: %2)</source>
        <translation>%1 (no visto, carreras: %2)</translation>
    </message>
    <message>
        <source>By channel, best first: %1</source>
        <translation>Por canal, del mejor al peor: %1</translation>
    </message>
</context>
<context>
    <name>RaceHistory</name>
    <message>
        <source>Channel</source>
        <translation>Canal</translation>
    </message>
    <message>
        <source>Race</source>
        <translation>Carrera</translation>
    </message>
    <message>
        <source>Time</source>
        <translation>Hora</translation>
    </message>
    <message>
        <source>Event</source>
        <translation>Evento</translation>
    </message>
    <message>
        <source>Details</source>
        <translation>Detalles</translation>
    </message>
    <message>
        <source>Time since race tracking started (sweep number in the tooltip).</source>
        <translation>Tiempo desde que empezó el seguimiento de carrera (el número de barrido, en la ayuda emergente).</translation>
    </message>
    <message>
        <source>Warnings, recommendations and changes of every race since the program started, and a summary of each channel when it stops.</source>
        <translation>Avisos, recomendaciones y cambios de cada carrera desde que se abrió el programa, y un resumen de cada canal al pararla.</translation>
    </message>
    <message>
        <source>By pilot</source>
        <translation>Por piloto</translation>
    </message>
    <message>
        <source>Timeline</source>
        <translation>Cronológico</translation>
    </message>
    <message>
        <source>By pilot: who had the most trouble and which, grouped as serious, warnings, channel changes and information. Timeline: every event in order.</source>
        <translation>Por piloto: quién ha tenido más problemas y cuáles, agrupados en graves, avisos, cambios de canal e información. Cronológico: todos los eventos en orden.</translation>
    </message>
    <message>
        <source>Pilot</source>
        <translation>Piloto</translation>
    </message>
    <message>
        <source>Video</source>
        <translation>Vídeo</translation>
    </message>
    <message>
        <source>Serious</source>
        <translation>Graves</translation>
    </message>
    <message>
        <source>Warnings</source>
        <translation>Avisos</translation>
    </message>
    <message>
        <source>Changes</source>
        <translation>Cambios</translation>
    </message>
    <message>
        <source>Info</source>
        <translation>Info</translation>
    </message>
    <message>
        <source>One pilot per pinned channel when the race started, with the channels it went through.</source>
        <translation>Un piloto por canal fijado al empezar la carrera, con los canales por los que ha pasado.</translation>
    </message>
    <message>
        <source>Estimated video quality (dB, more is better) and its SNR in the worst moments. After a move, only on its new channel.</source>
        <translation>Calidad estimada del vídeo (dB, más es mejor) y su SNR en los peores momentos. Tras moverlo, solo en su canal nuevo.</translation>
    </message>
    <message>
        <source>Its channel gave it trouble: someone else on top of it or interference (move recommended, or no better free channel).</source>
        <translation>Su canal le ha dado problemas: otro emitiendo encima o interferencias (se recomendó moverlo, o no había canal libre mejor).</translation>
    </message>
    <message>
        <source>Weak video that is not the channel&apos;s fault (antennas, power, distance), or a signal that would not go away.</source>
        <translation>Vídeo degradado que no es culpa del canal (antenas, potencia, distancia), o una señal que no se iba.</translation>
    </message>
    <message>
        <source>Channel changes applied.</source>
        <translation>Cambios de canal aplicados.</translation>
    </message>
    <message>
        <source>Copy as text</source>
        <translation>Copiar como texto</translation>
    </message>
    <message>
        <source>The race chosen above (or all), one line per event, to paste in a message or an e-mail.</source>
        <translation>La carrera elegida arriba (o todas), una línea por evento, para pegarla en un mensaje o un correo.</translation>
    </message>
    <message>
        <source>Export...</source>
        <translation>Exportar...</translation>
    </message>
    <message>
        <source>The events as a table (CSV) or text, to open in a spreadsheet; the pictures go in a folder next to it.</source>
        <translation>Los eventos como tabla (CSV) o texto, para abrirlos en una hoja de cálculo; las imágenes van en una carpeta al lado.</translation>
    </message>
    <message>
        <source>Its report as PDF</source>
        <translation>Su informe en PDF</translation>
    </message>
    <message>
        <source>Automatic saving: the report and/or the data of each race, when it ends.</source>
        <translation>Guardado automático: el informe y/o los datos de cada carrera, al acabar.</translation>
    </message>
    <message>
        <source>Open a report already saved: automatically when each race ended, or by hand.</source>
        <translation>Abrir un informe ya guardado: solo al acabar cada carrera, o a mano.</translation>
    </message>
    <message>
        <source>Clear history</source>
        <translation>Limpiar historial</translation>
    </message>
    <message>
        <source>Removes the events and pictures of the races already finished, and the events so far of the one running (it carries on).</source>
        <translation>Quita los eventos e imágenes de las carreras ya terminadas, y los eventos hasta ahora de la que está en marcha (sigue).</translation>
    </message>
    <message>
        <source>Not seen for %1</source>
        <translation>Sin verlo durante %1</translation>
    </message>
    <message>
        <source>From %1 (+%2, its last SNR measured) until it was seen again.</source>
        <translation>Desde las %1 (+%2, su última SNR medida) hasta que se le volvió a ver.</translation>
    </message>
    <message>
        <source>Weak video: picture</source>
        <translation>Vídeo degradado: imagen</translation>
    </message>
    <message>
        <source>Back to the tab</source>
        <translation>Volver a la pestaña</translation>
    </message>
    <message>
        <source>Open in window</source>
        <translation>Abrir en ventana</translation>
    </message>
    <message>
        <source>The history in a window of its own: more room for the pictures.</source>
        <translation>El historial en su propia ventana: más sitio para las imágenes.</translation>
    </message>
    <message>
        <source>Race report</source>
        <translation>Informe de carrera</translation>
    </message>
    <message>
        <source>Race %1 already has a report.</source>
        <translation>La carrera %1 ya tiene informe.</translation>
    </message>
    <message>
        <source>It was saved automatically when the race ended: %1</source>
        <translation>Se guardó solo al acabar la carrera: %1</translation>
    </message>
    <message>
        <source>Open it</source>
        <translation>Abrirlo</translation>
    </message>
    <message>
        <source>Generate a new one...</source>
        <translation>Generar otro...</translation>
    </message>
    <message>
        <source>Save race report</source>
        <translation>Guardar el informe de la carrera</translation>
    </message>
    <message>
        <source>Web page (*.html)</source>
        <translation>Página web (*.html)</translation>
    </message>
    <message>
        <source>PDF (*.pdf)</source>
        <translation>PDF (*.pdf)</translation>
    </message>
    <message>
        <source>Report saved to %1.</source>
        <translation>Informe guardado en %1.</translation>
    </message>
    <message>
        <source>No reports saved yet</source>
        <translation>Aún no hay informes guardados</translation>
    </message>
    <message>
        <source>Other report...</source>
        <translation>Otro informe...</translation>
    </message>
    <message>
        <source>Open race report</source>
        <translation>Abrir un informe de carrera</translation>
    </message>
    <message>
        <source>Race reports (*.html *.pdf)</source>
        <translation>Informes de carrera (*.html *.pdf)</translation>
    </message>
    <message>
        <source>Double-click to see the picture. It is what the adapter received in the pits, not what the pilot saw in the goggles.</source>
        <translation>Doble clic para ver la imagen. Es lo que recibió el adaptador en boxes, no lo que vio el piloto en las gafas.</translation>
    </message>
    <message>
        <source>What the adapter received in the pits, not what the pilot saw in the goggles.</source>
        <translation>Lo que recibió el adaptador en boxes, no lo que vio el piloto en las gafas.</translation>
    </message>
    <message>
        <source>no data</source>
        <translation>sin datos</translation>
    </message>
    <message>
        <source>No data yet: no sweep in this race.</source>
        <translation>Aún sin datos: ningún barrido en esta carrera.</translation>
    </message>
    <message>
        <source>No data yet: no sweep.</source>
        <translation>Aún sin datos: ningún barrido.</translation>
    </message>
    <message>
        <source>%1 of %2 sweeps without it (%3 %)</source>
        <translation>%1 de %2 barridos sin verlo (%3 %)</translation>
    </message>
    <message>
        <source>SNR %1 / %2 dB, quality %3 dB, %4, intruders %5 %, interference %6 dB (%7 sweeps).</source>
        <translation>SNR %1 / %2 dB, calidad %3 dB, %4, intrusos %5 %, interferencia %6 dB (%7 barridos).</translation>
    </message>
    <message>
        <source>SNR %1 / %2 dB, quality %3 dB, %4, intruders %5 %, interference %6 dB.</source>
        <translation>SNR %1 / %2 dB, calidad %3 dB, %4, intrusos %5 %, interferencia %6 dB.</translation>
    </message>
    <message>
        <source>From</source>
        <translation>Desde</translation>
    </message>
    <message>
        <source>Duration (s)</source>
        <translation>Duración (s)</translation>
    </message>
    <message>
        <source>worst moment %1: %2</source>
        <translation>peor momento %1: %2</translation>
    </message>
    <message>
        <source>until %1, when it was seen again</source>
        <translation>hasta las %1, cuando se le volvió a ver</translation>
    </message>
    <message>
        <source>Could not save all of %1 (or its pictures).</source>
        <translation>No se pudo guardar entero %1 (o sus imágenes).</translation>
    </message>
    <message>
        <source>Channel changes</source>
        <translation>Cambios de canal</translation>
    </message>
    <message>
        <source>Information</source>
        <translation>Información</translation>
    </message>
    <message>
        <source>Race %1</source>
        <translation>Carrera %1</translation>
    </message>
    <message>
        <source>Whole race</source>
        <translation>Toda la carrera</translation>
    </message>
    <message>
        <source>Pilot %1</source>
        <translation>Piloto %1</translation>
    </message>
    <message>
        <source>Sweep %1</source>
        <translation>Barrido %1</translation>
    </message>
    <message>
        <source>The most trouble</source>
        <translation>El que más problemas ha tenido</translation>
    </message>
    <message>
        <source>Most trouble: &lt;b&gt;%1&lt;/b&gt;: its pilot was never seen.</source>
        <translation>Más problemas: &lt;b&gt;%1&lt;/b&gt;: no se ha visto nunca a su piloto.</translation>
    </message>
    <message>
        <source>Most trouble: &lt;b&gt;%1&lt;/b&gt;: %2 serious, %3 warning(s).</source>
        <translation>Más problemas: &lt;b&gt;%1&lt;/b&gt;: %2 graves, %3 aviso(s).</translation>
    </message>
    <message>
        <source>No trouble: %1.</source>
        <translation>Sin problemas: %1.</translation>
    </message>
    <message>
        <source>No pilot had any trouble.</source>
        <translation>Ningún piloto ha tenido problemas.</translation>
    </message>
    <message>
        <source>Which race to show, copy and report: all, or one of them.</source>
        <translation>Qué carrera mostrar, copiar y poner en el informe: todas, o una de ellas.</translation>
    </message>
    <message>
        <source>Report...</source>
        <translation>Informe...</translation>
    </message>
    <message>
        <source>When each race ends, save automatically:</source>
        <translation>Al acabar cada carrera, guardar automáticamente:</translation>
    </message>
    <message>
        <source>Its report</source>
        <translation>Su informe</translation>
    </message>
    <message>
        <source>Its data (CSV and pictures)</source>
        <translation>Sus datos (CSV e imágenes)</translation>
    </message>
    <message>
        <source>Folder: %1 (change...)</source>
        <translation>Carpeta: %1 (cambiar...)</translation>
    </message>
    <message>
        <source>Open the folder</source>
        <translation>Abrir la carpeta</translation>
    </message>
    <message>
        <source>A web page or a PDF, to read, send or print: each pilot with its weak video pictures and times, and the timeline. Of the race chosen above.</source>
        <translation>Una página web o un PDF, para leerlo, enviarlo o imprimirlo: cada piloto con las imágenes y horas de su vídeo degradado, y la cronología. De la carrera elegida arriba.</translation>
    </message>
    <message>
        <source>Web page (HTML)...</source>
        <translation>Página web (HTML)...</translation>
    </message>
    <message>
        <source>PDF...</source>
        <translation>PDF...</translation>
    </message>
    <message>
        <source>Folder for the race reports</source>
        <translation>Carpeta para los informes de carrera</translation>
    </message>
    <message>
        <source>Could not create the folder %1.</source>
        <translation>No se pudo crear la carpeta %1.</translation>
    </message>
    <message>
        <source>Race %1 saved automatically in %2: %3.</source>
        <translation>Carrera %1 guardada automáticamente en %2: %3.</translation>
    </message>
    <message>
        <source>All races</source>
        <translation>Todas las carreras</translation>
    </message>
    <message numerus="yes">
        <source>Race %1 · %2–%3 · %n pilot(s)</source>
        <translation>
            <numerusform>Carrera %1 · %2–%3 · %n piloto</numerusform>
            <numerusform>Carrera %1 · %2–%3 · %n pilotos</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <source>Race %1 · %2, in progress · %n pilot(s)</source>
        <translation>
            <numerusform>Carrera %1 · %2, en marcha · %n piloto</numerusform>
            <numerusform>Carrera %1 · %2, en marcha · %n pilotos</numerusform>
        </translation>
    </message>
    <message>
        <source>Its pilot was never seen.</source>
        <translation>No se ha visto nunca a su piloto.</translation>
    </message>
    <message>
        <source>Clear the race history?</source>
        <translation>¿Limpiar el historial de carrera?</translation>
    </message>
    <message>
        <source>The events and pictures of the finished races go, and the events so far of the one running. It cannot be undone: export it or generate the report first to keep it.</source>
        <translation>Se quitan los eventos e imágenes de las carreras terminadas, y los eventos hasta ahora de la que está en marcha. No se puede deshacer: para guardarlo, expórtalo o genera el informe antes.</translation>
    </message>
    <message>
        <source>Date</source>
        <translation>Fecha</translation>
    </message>
    <message>
        <source>Sweep</source>
        <translation>Barrido</translation>
    </message>
    <message>
        <source>Race no.</source>
        <translation>Nº carrera</translation>
    </message>
    <message>
        <source>Category</source>
        <translation>Categoría</translation>
    </message>
    <message>
        <source>Export race history</source>
        <translation>Exportar el historial de carrera</translation>
    </message>
    <message>
        <source>CSV (*.csv);;Text (*.txt)</source>
        <translation>CSV (*.csv);;Texto (*.txt)</translation>
    </message>
    <message>
        <source>Could not save %1.</source>
        <translation>No se ha podido guardar %1.</translation>
    </message>
    <message>
        <source>Exported to %1.</source>
        <translation>Exportado a %1.</translation>
    </message>
    <message>
        <source>not seen</source>
        <translation>no se ve</translation>
    </message>
    <message>
        <source>Its pilot has not been seen.</source>
        <translation>Aún no se ha visto a su piloto.</translation>
    </message>
</context>
<context>
    <name>RaceReport</name>
    <message>
        <source>%1 h %2 min</source>
        <translation>%1 h %2 min</translation>
    </message>
    <message>
        <source>%1 min %2 s</source>
        <translation>%1 min %2 s</translation>
    </message>
    <message>
        <source>%1 s</source>
        <translation>%1 s</translation>
    </message>
    <message>
        <source>Pilot %1</source>
        <translation>Piloto %1</translation>
    </message>
    <message>
        <source>until %1, when it was seen again</source>
        <translation>hasta las %1, cuando se le volvió a ver</translation>
    </message>
    <message>
        <source>until the end · worst moment %1: %2</source>
        <translation>hasta el final · peor momento %1: %2</translation>
    </message>
    <message>
        <source>until %1 (%2) · worst moment %3: %4</source>
        <translation>hasta las %1 (%2) · peor momento %3: %4</translation>
    </message>
    <message>
        <source>+%1 to +%2 from the start</source>
        <translation>+%1 a +%2 desde la salida</translation>
    </message>
    <message>
        <source>%1 – until the end</source>
        <translation>%1 – hasta el final</translation>
    </message>
    <message>
        <source>from +%1</source>
        <translation>desde +%1</translation>
    </message>
    <message>
        <source>Worst moment: %1 (+%2, sweep %3), on %4: %5.</source>
        <translation>Peor momento: %1 (+%2, barrido %3), en %4: %5.</translation>
    </message>
    <message>
        <source>Weak video</source>
        <translation>Vídeo degradado</translation>
    </message>
    <message>
        <source>What the adapter received in the pits, not what the pilot saw in the goggles.</source>
        <translation>Lo que recibió el adaptador en boxes, no lo que vio el piloto en las gafas.</translation>
    </message>
    <message>
        <source>Click to enlarge</source>
        <translation>Clic para ampliar</translation>
    </message>
    <message>
        <source>SNR at each sweep</source>
        <translation>SNR en cada barrido</translation>
    </message>
    <message numerus="yes">
        <source>Pilot not seen: %n time(s), %1 in total</source>
        <translation>
            <numerusform>Piloto sin ver: %n vez, %1 en total</numerusform>
            <numerusform>Piloto sin ver: %n veces, %1 en total</numerusform>
        </translation>
    </message>
    <message>
        <source>From its last SNR measured before (pilots are measured every ~14 s) to the sweep that sees it again. Under 30 s without it is not counted.</source>
        <translation>Desde su última SNR medida antes (los pilotos se miden cada ~14 s) hasta el barrido que lo vuelve a ver. Menos de 30 s sin verlo no cuenta.</translation>
    </message>
    <message>
        <source>SNR %1 / %2 dB · quality %3 dB · %4 of %5 sweeps without it (%6 %) · intruders %7 % · interference %8 dB</source>
        <translation>SNR %1 / %2 dB · calidad %3 dB · %4 de %5 barridos sin verlo (%6 %) · intrusos %7 % · interferencia %8 dB</translation>
    </message>
    <message>
        <source>%1 MHz off its channel in %2 of %3 sweeps: the VTX may be drifting because it is overheating, or be on a nearby channel.</source>
        <translation>%1 MHz fuera de su canal en %2 de %3 barridos: puede que el VTX se esté desviando porque se ha calentado demasiado, o que esté en un canal cercano.</translation>
    </message>
    <message>
        <source>no data</source>
        <translation>sin datos</translation>
    </message>
    <message>
        <source>never seen</source>
        <translation>nunca visto</translation>
    </message>
    <message>
        <source>off channel</source>
        <translation>fuera de canal</translation>
    </message>
    <message numerus="yes">
        <source>%n serious</source>
        <translation>
            <numerusform>%n grave</numerusform>
            <numerusform>%n graves</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <source>%n weak video(s)</source>
        <translation>
            <numerusform>%n vídeo degradado</numerusform>
            <numerusform>%n vídeos degradados</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <source>%n dropout(s)</source>
        <translation>
            <numerusform>%n corte</numerusform>
            <numerusform>%n cortes</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <source>%n warning(s)</source>
        <translation>
            <numerusform>%n aviso</numerusform>
            <numerusform>%n avisos</numerusform>
        </translation>
    </message>
    <message numerus="yes">
        <source>%n change(s)</source>
        <translation>
            <numerusform>%n cambio</numerusform>
            <numerusform>%n cambios</numerusform>
        </translation>
    </message>
    <message>
        <source>no trouble</source>
        <translation>sin problemas</translation>
    </message>
    <message>
        <source>Lap</source>
        <translation>Vuelta</translation>
    </message>
    <message>
        <source>Time</source>
        <translation>Tiempo</translation>
    </message>
    <message>
        <source>few data (%1)</source>
        <translation>pocos datos (%1)</translation>
    </message>
    <message>
        <source>best lap</source>
        <translation>mejor vuelta</translation>
    </message>
    <message>
        <source>worst video</source>
        <translation>peor vídeo</translation>
    </message>
    <message>
        <source>not seen for %1</source>
        <translation>%1 sin verlo</translation>
    </message>
    <message>
        <source>intruder</source>
        <translation>intruso</translation>
    </message>
    <message>
        <source>Start</source>
        <translation>Salida</translation>
    </message>
    <message>
        <source>Laps</source>
        <translation>Vueltas</translation>
    </message>
    <message>
        <source>Lap times from RotorHazard. The video is what the adapter received in the pits; laps with fewer than %1 measurements are not rated.</source>
        <translation>Tiempos de RotorHazard. El vídeo es el que recibió el adaptador en boxes; las vueltas con menos de %1 medidas no se puntúan.</translation>
    </message>
    <message>
        <source>Not seen in any of the %1 sweeps: its VTX was off, on another channel or out of reach of the adapter.</source>
        <translation>No se le ha visto en ninguno de los %1 barridos: su VTX estaba apagado, en otro canal o fuera del alcance del adaptador.</translation>
    </message>
    <message>
        <source>Last seen %1 (+%2).</source>
        <translation>Visto por última vez a las %1 (+%2).</translation>
    </message>
    <message>
        <source>Events (%1)</source>
        <translation>Eventos (%1)</translation>
    </message>
    <message>
        <source>%1 (%2) · %3 dB</source>
        <translation>%1 (%2) · %3 dB</translation>
    </message>
    <message>
        <source>Worst video</source>
        <translation>Peor vídeo</translation>
    </message>
    <message>
        <source>Weak video episodes</source>
        <translation>Empeoramientos del vídeo</translation>
    </message>
    <message>
        <source>No trouble</source>
        <translation>Sin problemas</translation>
    </message>
    <message>
        <source>%1 %</source>
        <translation>%1 %</translation>
    </message>
    <message>
        <source>All pilots</source>
        <translation>Todos los pilotos</translation>
    </message>
    <message>
        <source>SNR of all pilots</source>
        <translation>SNR de todos los pilotos</translation>
    </message>
    <message>
        <source>Pilot</source>
        <translation>Piloto</translation>
    </message>
    <message>
        <source>Good video</source>
        <translation>Buen vídeo</translation>
    </message>
    <message>
        <source>SNR usual / low</source>
        <translation>SNR habitual / baja</translation>
    </message>
    <message>
        <source>Quality</source>
        <translation>Calidad</translation>
    </message>
    <message>
        <source>Not seen</source>
        <translation>Sin verlo</translation>
    </message>
    <message>
        <source>Intruders</source>
        <translation>Intrusos</translation>
    </message>
    <message>
        <source>Good video: sweeps measured at %1 dB or more with nobody else on its channel.</source>
        <translation>Buen vídeo: barridos medidos a %1 dB o más y sin nadie más en su canal.</translation>
    </message>
    <message>
        <source>Summary by channel</source>
        <translation>Resumen por canal</translation>
    </message>
    <message>
        <source>Race %1</source>
        <translation>Carrera %1</translation>
    </message>
    <message>
        <source>Trouble</source>
        <translation>Con problemas</translation>
    </message>
    <message>
        <source>Median quality</source>
        <translation>Calidad mediana</translation>
    </message>
    <message>
        <source>%1 of %2</source>
        <translation>%1 de %2</translation>
    </message>
    <message>
        <source>Race %1 · %2</source>
        <translation>Carrera %1 · %2</translation>
    </message>
    <message numerus="yes">
        <source>%1 – %2 (%3) · %n pilot(s) on %4 · %5 sweeps</source>
        <translation>
            <numerusform>%1 – %2 (%3) · %n piloto en %4 · %5 barridos</numerusform>
            <numerusform>%1 – %2 (%3) · %n pilotos en %4 · %5 barridos</numerusform>
        </translation>
    </message>
    <message>
        <source>For the next race: move to %1.</source>
        <translation>Para la próxima carrera: cambiarlo a %1.</translation>
    </message>
    <message>
        <source>Applied.</source>
        <translation>Aplicado.</translation>
    </message>
    <message>
        <source>For the next race</source>
        <translation>Para la próxima carrera</translation>
    </message>
    <message>
        <source> · no pilot seen after %1 (+%2)</source>
        <translation> · ningún piloto visto después de las %1 (+%2)</translation>
    </message>
    <message numerus="yes">
        <source>Timeline (%n event(s))</source>
        <translation>
            <numerusform>Cronología (%n evento)</numerusform>
            <numerusform>Cronología (%n eventos)</numerusform>
        </translation>
    </message>
    <message>
        <source>Race report</source>
        <translation>Informe de carrera</translation>
    </message>
    <message>
        <source>SNR (dB)</source>
        <translation>SNR (dB)</translation>
    </message>
    <message>
        <source>time from the start</source>
        <translation>tiempo desde la salida</translation>
    </message>
    <message>
        <source>weak video below this line (%1 dB)</source>
        <translation>vídeo degradado por debajo de esta línea (%1 dB)</translation>
    </message>
    <message>
        <source>weak video</source>
        <translation>vídeo degradado</translation>
    </message>
    <message>
        <source>pilot not seen</source>
        <translation>no se ve al piloto</translation>
    </message>
    <message>
        <source>someone else on its channel</source>
        <translation>otro emitiendo en su canal</translation>
    </message>
</context>
<context>
    <name>RadioBackend</name>
    <message>
        <source>Windows: the adapter has just switched to USB 3 and Windows gave it its Realtek driver again. Install the WinUSB driver once with File &gt; Install adapter driver: it stays across replugs and USB 2/3 switches. Then unplug and replug the adapter and press Connect adapter.</source>
        <translation>Windows: el adaptador acaba de pasar a USB 3 y Windows le ha vuelto a poner su driver Realtek. Instala una vez el driver WinUSB con Archivo &gt; Instalar driver del adaptador: se mantiene al desenchufar y al cambiar entre USB 2 y USB 3. Después desenchufa y vuelve a enchufar el adaptador y pulsa Conectar adaptador.</translation>
    </message>
    <message>
        <source>Windows: the adapter needs the WinUSB driver. Install it once with File &gt; Install adapter driver (administrator permission), then unplug and replug the adapter. Plug it into a USB 3 (blue) port.</source>
        <translation>Windows: el adaptador necesita el driver WinUSB. Instálalo una vez con Archivo &gt; Instalar driver del adaptador (permiso de administrador) y después desenchufa y vuelve a enchufar el adaptador. Conéctalo a un puerto USB 3 (azul).</translation>
    </message>
    <message>
        <source>Linux: the rtw88_8822bu driver must not hold the adapter and your user needs permission: sudo cp packaging/linux/60-kepyur.rules /etc/udev/rules.d/ &amp;&amp; sudo udevadm control --reload &amp;&amp; sudo udevadm trigger, then replug it. Use a USB 3 port.</source>
        <translation>Linux: el driver rtw88_8822bu no debe tener el adaptador y tu usuario necesita permiso: sudo cp packaging/linux/60-kepyur.rules /etc/udev/rules.d/ &amp;&amp; sudo udevadm control --reload &amp;&amp; sudo udevadm trigger, y vuelve a enchufarlo. Usa un puerto USB 3.</translation>
    </message>
    <message>
        <source>Looking for the adapter...</source>
        <translation>Buscando el adaptador...</translation>
    </message>
    <message>
        <source>Switching the adapter to USB 3...</source>
        <translation>Cambiando el adaptador a USB 3...</translation>
    </message>
    <message>
        <source>Starting the chip (~5 s)...</source>
        <translation>Arrancando el chip (~5 s)...</translation>
    </message>
    <message>
        <source>The adapter was disconnected. Plug it back in: it will reconnect by itself.</source>
        <translation>Se ha desconectado el adaptador. Vuelve a enchufarlo: se reconectará solo.</translation>
    </message>
    <message>
        <source>Could not reopen the adapter; retrying.</source>
        <translation>No se pudo volver a abrir el adaptador; reintentando.</translation>
    </message>
    <message>
        <source>Adapter reconnected</source>
        <translation>Adaptador reconectado</translation>
    </message>
    <message>
        <source>Receiver stuck: reopening the adapter...</source>
        <translation>Receptor bloqueado: reabriendo el adaptador...</translation>
    </message>
    <message>
        <source>Adapter recovered</source>
        <translation>Adaptador recuperado</translation>
    </message>
</context>
<context>
    <name>ReceiverPicker</name>
    <message>
        <source>Receiver</source>
        <translation>Receptor</translation>
    </message>
    <message>
        <source>Auto</source>
        <translation>Automático</translation>
    </message>
    <message>
        <source>Which radio shows the video. Auto: the RTL8812BU adapter (colour, full resolution), otherwise the ESP32-C5 (black and white, 48 pixels per line).</source>
        <translation>Con qué radio se ve el vídeo. Automático: el adaptador RTL8812BU (en color y a resolución completa); si no, el ESP32-C5 (en blanco y negro, de 48 píxeles por línea).</translation>
    </message>
    <message>
        <source>Which radio measures. Auto: the RTL8812BU adapter if it is free (it listens longer and recognises digital video), otherwise the ESP32-C5. An analysis keeps its radio until it stops.</source>
        <translation>Con qué radio se mide. Automático: el adaptador RTL8812BU si está libre (escucha más tiempo y reconoce el vídeo digital); si no, el ESP32-C5. Un análisis sigue con su radio hasta que se para.</translation>
    </message>
    <message>
        <source>The ESP32-C5 cannot do this analyzer yet: it reads the 2.4 GHz band differently from the adapter.</source>
        <translation>El ESP32-C5 aún no puede hacer este análisis: lee la banda de 2,4 GHz de otra forma que el adaptador.</translation>
    </message>
    <message>
        <source>Measuring with the %1</source>
        <translation>Midiendo con el %1</translation>
    </message>
</context>
<context>
    <name>ScanChannelsDialog</name>
    <message>
        <source>L  Low band</source>
        <translation>L  Banda baja</translation>
    </message>
    <message>
        <source>Channels to scan</source>
        <translation>Canales a escanear</translation>
    </message>
    <message>
        <source>Scan only the channels your VTX may be on: every 20 MHz step skipped saves about a second. With every channel selected the full range is swept, including non-standard frequencies.</source>
        <translation>Escanea solo los canales en los que puede estar tu VTX: cada paso de 20 MHz que se omite ahorra alrededor de un segundo. Con todos los canales marcados se barre el rango completo, incluidas las frecuencias no estándar.</translation>
    </message>
    <message>
        <source>Also look for HDZero</source>
        <translation>Buscar también HDZero</translation>
    </message>
    <message>
        <source>HDZero can only be on the channels in this colour (R, L, E1, F1, F2, F4): on those both analog and HDZero are looked for, with a scan step centred on each channel so its 27 MHz signal is seen whole.</source>
        <translation>HDZero solo puede estar en los canales de este color (R, L, E1, F1, F2, F4): en ellos se busca vídeo analógico y HDZero, con un paso del escaneo centrado en cada canal para ver entera su señal de 27 MHz.</translation>
    </message>
    <message>
        <source>All</source>
        <translation>Todos</translation>
    </message>
    <message>
        <source>None</source>
        <translation>Ninguno</translation>
    </message>
    <message>
        <source>On the channels in %1purple&lt;/span&gt; both analog and HDZero are looked for.</source>
        <translation>En los canales en %1morado&lt;/span&gt; se busca vídeo analógico y HDZero.</translation>
    </message>
    <message>
        <source>Only analog. Tick it and the channels HDZero can be on turn %1purple&lt;/span&gt;.</source>
        <translation>Solo analógico. Al marcarla, los canales donde puede haber HDZero se ponen en %1morado&lt;/span&gt;.</translation>
    </message>
    <message>
        <source>%1: analog and HDZero</source>
        <translation>%1: analógico y HDZero</translation>
    </message>
    <message>
        <source>All %1 channels: full sweep, %2 steps.</source>
        <translation>Los %1 canales: barrido completo, %2 pasos.</translation>
    </message>
    <message>
        <source>%1 of %2 channels: %3 of %4 steps.</source>
        <translation>%1 de %2 canales: %3 de %4 pasos.</translation>
    </message>
</context>
<context>
    <name>SpectrumView</name>
    <message>
        <source>Analog</source>
        <translation>Analógico</translation>
    </message>
    <message>
        <source>Sweeping the band...</source>
        <translation>Barriendo la banda...</translation>
    </message>
    <message>
        <source>reference %1 dB (%2)</source>
        <translation>referencia %1 dB (%2)</translation>
    </message>
    <message>
        <source>Sweep</source>
        <translation>Barrido</translation>
    </message>
    <message>
        <source>analog</source>
        <translation>analógico</translation>
    </message>
    <message>
        <source>Unpin %1 (%2, %3 MHz)</source>
        <translation>Quitar el fijado de %1 (%2, %3 MHz)</translation>
    </message>
    <message>
        <source>Pin %1 (%2, %3 MHz)</source>
        <translation>Fijar %1 (%2, %3 MHz)</translation>
    </message>
    <message>
        <source>Right-click a channel mark to pin it</source>
        <translation>Clic derecho en una marca de canal para fijarlo</translation>
    </message>
    <message>
        <source>Unpin all</source>
        <translation>Quitar todos los fijados</translation>
    </message>
</context>
<context>
    <name>StubBackend</name>
    <message>
        <source>Demo mode (no adapter)</source>
        <translation>Modo demo (sin adaptador)</translation>
    </message>
    <message>
        <source>Scanning (simulated)...</source>
        <translation>Escaneando (simulado)...</translation>
    </message>
</context>
<context>
    <name>UpdateBanner</name>
    <message>
        <source>What&apos;s new in %1 %2</source>
        <translation>Novedades de %1 %2</translation>
    </message>
    <message>
        <source>A new version of %1 is available: %2.</source>
        <translation>Hay una versión nueva de %1: %2.</translation>
    </message>
    <message>
        <source>What&apos;s new</source>
        <translation>Novedades</translation>
    </message>
    <message>
        <source>Download</source>
        <translation>Descargar</translation>
    </message>
    <message>
        <source>Update</source>
        <translation>Actualizar</translation>
    </message>
    <message>
        <source>Later</source>
        <translation>Más tarde</translation>
    </message>
</context>
<context>
    <name>UpdateProgress</name>
    <message>
        <source>Updating %1 to version %2</source>
        <translation>Actualizando %1 a la versión %2</translation>
    </message>
    <message>
        <source>Installing the new version...</source>
        <translation>Instalando la versión nueva...</translation>
    </message>
    <message>
        <source>Opening the new version...</source>
        <translation>Abriendo la versión nueva...</translation>
    </message>
</context>
<context>
    <name>VideoWidget</name>
    <message>
        <source>NO SIGNAL</source>
        <translation>SIN SEÑAL</translation>
    </message>
    <message>
        <source>Last picture %1 s ago</source>
        <translation>Última imagen hace %1 s</translation>
    </message>
</context>
<context>
    <name>WaterfallView</name>
    <message>
        <source>%1 min</source>
        <translation>%1 min</translation>
    </message>
    <message>
        <source>%1 s ago</source>
        <translation>hace %1 s</translation>
    </message>
    <message>
        <source>peak %1 dB · %2 s ago</source>
        <translation>pico %1 dB · hace %2 s</translation>
    </message>
</context>
<context>
    <name>WebRadioBackend</name>
    <message>
        <source>The adapter is no longer available. Plug it back in, or connect again and choose it.</source>
        <translation>El adaptador ya no está disponible. Vuelve a enchufarlo, o conecta otra vez y elígelo.</translation>
    </message>
    <message>
        <source>This browser cannot use the WiFi adapter (it has no WebUSB): open the page in Chrome or Edge.</source>
        <translation>Este navegador no puede usar el adaptador WiFi (no tiene WebUSB): abre la página en Chrome o Edge.</translation>
    </message>
    <message>
        <source>No adapter was chosen. Plug in the RTL8812BU adapter, connect again and choose it in the browser&apos;s list. On Windows it needs the WinUSB driver, which the FPV-PitScope app for Windows installs (File &gt; Install adapter driver).</source>
        <translation>No se ha elegido ningún adaptador. Enchufa el adaptador RTL8812BU, conecta otra vez y elígelo en la lista del navegador. En Windows necesita el driver WinUSB, que instala la app FPV-PitScope para Windows (Archivo &gt; Instalar driver del adaptador).</translation>
    </message>
</context>
<context>
    <name>WifiScanner</name>
    <message>
        <source>hidden network</source>
        <translation>red oculta</translation>
    </message>
</context>
<context>
    <name>main</name>
    <message>
        <source>%1: analog 5.8 GHz FPV receiver with an RTL8812BU adapter. Without options it connects the adapter on startup (configurable in Options).</source>
        <translation>%1: receptor FPV analógico de 5,8 GHz con un adaptador RTL8812BU. Sin opciones conecta el adaptador al abrir (configurable en Opciones).</translation>
    </message>
    <message>
        <source>No hardware: simulated video and pilots</source>
        <translation>Sin hardware: vídeo y pilotos simulados</translation>
    </message>
    <message>
        <source>Connect and scan on startup (even if disabled in Options)</source>
        <translation>Conectar y escanear al abrir (aunque esté desactivado en Opciones)</translation>
    </message>
    <message>
        <source>Don&apos;t connect the adapter on startup</source>
        <translation>No conectar el adaptador al abrir</translation>
    </message>
    <message>
        <source>Debug log</source>
        <translation>Log de depuración</translation>
    </message>
    <message>
        <source>Connect and watch this frequency on startup</source>
        <translation>Conectar y ver esta frecuencia al abrir</translation>
    </message>
    <message>
        <source>Sample rate when watching: 40 or 20 (MS/s)</source>
        <translation>Muestreo al ver: 40 o 20 (MS/s)</translation>
    </message>
    <message>
        <source>Start in full screen</source>
        <translation>Arrancar en pantalla completa</translation>
    </message>
    <message>
        <source>Interface language: en, es or system (saved)</source>
        <translation>Idioma de la interfaz: en, es o system (se guarda)</translation>
    </message>
    <message>
        <source>%1 is already open. Use the window that is already open: it has the adapter and the ESP32-C5.</source>
        <translation>%1 ya está abierto. Usa la ventana que ya está abierta: tiene el adaptador y el ESP32-C5.</translation>
    </message>
</context>
</TS>

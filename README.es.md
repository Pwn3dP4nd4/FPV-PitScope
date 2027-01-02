<p align="center"><img src="assets/icons/app-128.png" width="96" alt="logo"></p>

<p align="center"><a href="README.md">English</a> · <b>Español</b></p>

# FPV-PitScope

![Demo de la app: canales de 5,8 GHz recomendados, seguimiento de la carrera, informe, consejos para ELRS en 2,4 GHz y vídeo analógico](docs/img/demo-es.webp)

Analizador de canales y asistente de carreras FPV para **Windows y Linux**, con un receptor de vídeo **analógico** de
5,8 GHz integrado. Usa un adaptador WiFi USB **RTL8812BU** como SDR (o, para el analizador de 5,8 GHz y el vídeo
analógico, una placa **ESP32-C5**), y se puede conectar a un cronometrador **[RotorHazard](#rotorhazard)**:

- **Analizador de 5,8 GHz:** recomienda canales de vídeo para varios pilotos; el **seguimiento de carrera** los vigila.
  Guarda tus pilotos y mangas, o los toma de RotorHazard.
- **Se puede conectar a [RotorHazard](#rotorhazard):** toma los pilotos y canales de la manga actual, empieza y para el
  seguimiento a la vez que el cronometrador y añade las vueltas de cada piloto al informe (app de escritorio, con un
  plugin).
- **Analizador de 2,4 GHz:** muestra lo ocupada que está la banda y sugiere cómo configurar ELRS.
- **Vídeo analógico:** NTSC y PAL, con capturas y grabación en MP4. **Vídeo HDZero** con su OSD
  (720p60, 540p y 1080p30, una antena: [detalles](#hdzero)).

**Versión web** del analizador de 5,8 GHz y del vídeo analógico, con el adaptador (en Chrome en un ordenador; nuevo) o
con una placa ESP32-C5 (vídeo de poca resolución y color aproximado, experimental): [pwn3dp4nd4.com/FPV-PitScope](https://pwn3dp4nd4.com/FPV-PitScope/), en
Chrome o Edge en un ordenador o en Chrome en Android. Cabe en la pantalla de un móvil, se instala como una app y
funciona sin red ([detalles](#placa-esp32-c5-firmware-pitscope-c5)).

**Para ver vídeo de verdad en un móvil o unas gafas, o con las dos antenas, usa
[kepyur](https://github.com/gilankpam/kepyur):** recibe analógico y HDZero en Android y Meta Quest 3 / 3S y puede
combinar las dos antenas del adaptador (esta app usa una). También tiene una versión web para Chrome y Edge, solo con
analógico.

Adaptadores: cualquier RTL8812BU — BrosTrend AC1200 (AC1L/AC3L/AC5L, USB `0bda:b812`), TP-Link Archer T4U v3
(`2357:0115`), T3U (`2357:012d`), T3U Plus (`2357:0138`), Linksys WUSB6300 **V2** (`13b1:0045`; la V1,
`13b1:003f`, es un RTL8812AU y no vale). Probado con un BrosTrend AC1200 (`0bda:b812`).
Hace falta un **puerto USB 3** para 40 MS/s (con USB 2 funciona más limitado, a 20 MS/s o menos).

**Qué puerto USB 3 usar:** conecta el adaptador **directamente a un puerto USB 3 trasero de la placa base** que
dependa del controlador USB de la CPU (en placas AMD, los que no comparten controlador con el chipset), sin hub,
alargador ni puertos frontales de la caja. En algunos controladores USB 3 el adaptador se atasca cada pocos
segundos (la imagen se corta un instante; ver [docs/windows-usb.md](docs/windows-usb.md#5-cortes-del-flujo-según-el-puerto-usb-3)).
Medido en un PC con placa AMD: en un puerto del chipset, compartido con ratón, teclado y audio USB, ~26 atascos
en 5 minutos; en un puerto del controlador de la CPU, ninguno.

## Descargar

Windows 10/11 x64: descarga el `.zip` de la última versión en
[Releases](https://github.com/Pwn3dP4nd4/FPV-PitScope/releases/latest), descomprímelo y abre
`FPV-PitScope.exe` con doble clic. La primera vez, instala el driver WinUSB del adaptador desde la app: *Archivo → Instalar driver del
adaptador* (ver [Windows 10/11](#windows-1011), paso 3). En Linux hay un binario x64 en el mismo sitio (necesita Qt 6,
Qt 6 SerialPort y libusb del sistema, y el programa `ffmpeg`, de cualquier versión, para grabar vídeo), o compílalo como se explica abajo.

Desde entonces la app avisa cuando sale una versión nueva: un aviso arriba de la ventana ofrece **Actualizar** (descarga
la versión nueva, la comprueba y reinicia la app, con una ventana pequeña que te dice cómo va) y **Novedades**. Espera
mientras hay una carrera en marcha, y **Opciones → Buscar versiones nuevas** lo desactiva. Solo se abre una copia de la
app a la vez: si la abres otra vez, trae al frente la ventana que ya está abierta.

¿Vienes de FPVDesktopWiFiReceiver, el nombre anterior de la app? Los ajustes se conservan la primera vez; las
capturas, grabaciones y logs anteriores siguen en las carpetas con el nombre viejo.

## Opiniones y fallos

¿Lo has probado? Cuéntanoslo, aunque todo haya ido bien. En español o en inglés:

- [**Hardware report**](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=hardware_report.yml):
  tu adaptador, sistema y puerto USB, y si funcionó.
- [**Race day feedback**](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=race_day_feedback.yml):
  cómo fueron los canales, el seguimiento de carrera y el informe con pilotos de verdad.
- [**Measurement**](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=measurement.yml):
  lo que vio el analizador de 5,8 GHz con tu VTX (*Exportar... → Compartir medición...*), para mejorarlo.
- [**Bug report**](https://github.com/Pwn3dP4nd4/FPV-PitScope/issues/new?template=bug_report.yml), con el log
  (*Archivo → Abrir carpeta del log*).
- Ideas y preguntas: [Discussions](https://github.com/Pwn3dP4nd4/FPV-PitScope/discussions).

## Cómo usa kepyur y fpvDROID esta app

```
FPV-PitScope/
├── src/                     GUI Qt: ventana, vídeo, backend real y backend demo
│   ├── radio/               fpv::Radio: la radio (escaneo, vista, grabación IQ), derivada de la de kepyur
│   └── kp_ext/              detector de señales digitales (HDZero; las demás, experimental)
├── third_party/kepyur/      submódulo -> github.com/gilankpam/kepyur  (SIN modificar)
│   └── third_party/wifi-sdr, libusb (submódulos fijados por kepyur)
│       └── external/devourer
├── third_party/fpvdroid/    submódulo -> github.com/Auburn/fpvDROID  (SIN modificar)
│   └── native/dsp           sus decodificadores de vídeo analógico y HDZero
├── web/radio/               fpv::Radio en el navegador (WebUSB), para la app web, y su página de pruebas
├── test/                    bancos de prueba; radio_sim.cpp: fpv::Radio sin adaptador (grabación)
├── compat/win32/            WinUSB en Windows (RAW_IO en el endpoint de streaming)
├── scripts/                 build, actualización de dependencias, binutils MIPS, despliegue Windows
├── assets/                  logo (logo.svg) e iconos generados (scripts/make-icons.sh)
├── translations/            traducciones de la interfaz (español: FPV-PitScope_es.ts)
└── packaging/               Linux: regla udev y .desktop · Windows: icono y versión del .exe
```

- Los decodificadores de vídeo son los de [fpvDROID](https://github.com/Auburn/fpvDROID), que partió de los de
  kepyur: `native/dsp` (`FrontEnd`, `Psd`, `find_humps`, `check_video`, la tabla de canales `kp::fpv_channels()` y, en
  `native/dsp/hdz`, HDZero) y el dibujo del OSD de HDZero (`native/radio/osd_draw`), sin modificar. De fpvDROID no se
  compila nada más, y sus submódulos no hacen falta.
- De kepyur se usan wifi-sdr + devourer, que llegan como submódulos suyos, con
  `add_subdirectory(third_party/kepyur/native)`. Su `native/dsp` no se enlaza: define los mismos nombres que el de
  fpvDROID.
- La radio es propia: `src/radio` (`fpv::Radio`, GPL-2.0-only) deriva de una versión anterior de
  `native/radio/radio.cpp` de kepyur y va directamente sobre `wsdr::Receiver`, así que los cambios en la radio de
  kepyur no llegan al actualizar el submódulo. De ella conserva la parte analógica (escaneo por pasos a 40 MS/s,
  vista con el decodificador en otro hilo, caída a 20 MS/s, prueba de flujo, grabación IQ) y añade, como código
  normal: escanear solo los canales elegidos (`set_scan_plan`), cómo se dibuja la imagen (`set_picture`), las
  señales digitales en el escaneo (`set_digital_scan`, detector en `src/kp_ext/digital_scan.cpp`) y los huecos del
  flujo en el `.json` de las grabaciones IQ. `native/radio` de kepyur ya no se compila.
- `src/radio_backend.cpp` cumple el papel de `native/jni/kepyur_jni.cpp` en Android: crea un `fpv::Radio`, pide el
  cambio USB 2 → USB 3 (`wsdr::request_usb3`), abre el adaptador y lanza `scan()` / `watch()`. Los fotogramas
  (`kp::Frame`, RGBX 720×480/576) salen como `QImage` hacia la ventana en vez de a una `Surface`; el estado se lee
  del `Radio::status_json()` propio de esta app.
- Los submódulos no se modifican nunca. Lo poco que sigue cambiando en kepyur se aplica al compilar sobre copias
  en la carpeta de compilación, como sustituciones de texto listadas en `cmake/kepyur_patches.cmake`: `rxdma`
  (desatascar el RX DMA del 8822B en wifi-sdr), `gapped` (capturar a huecos para el analizador, también en
  wifi-sdr) y `linksys` (el Linksys WUSB6300 V2 en la lista de adaptadores de wifi-sdr). Si upstream cambia alguna de esas líneas, CMake se para diciendo cuál.
- Sin adaptador: `cmake --build build/msys2 --target radio_sim` y
  `KP_SIM_FILE=grabacion.cs16 build/msys2/radio_sim --scan [--digital]` (o `--watch MHZ`), que reproduce una
  grabación de 40 MS/s centrada en 5770 MHz como si fuera el adaptador (`sim_receiver.cpp` de kepyur).
  `digital_scan_test --write` genera grabaciones sintéticas.

## Actualizar las dependencias cuando haya mejoras en los repos originales

```bash
scripts/update-deps.sh          # kepyur y fpvDROID -> último main; wifi-sdr/devourer/libusb -> lo que kepyur fije
scripts/build.sh                # recompilar y probar
git commit -am "deps: kepyur $(git -C third_party/kepyur rev-parse --short HEAD)"
```

`scripts/update-deps.sh --latest` además lleva wifi-sdr y devourer a la última versión de sus ramas (sin
esperar a que kepyur las fije; experimental). El CI de GitHub (`.github/workflows/build.yml`) también se puede
lanzar a mano con la opción "actualizar dependencias" para comprobar que lo último sigue compilando en
Linux y Windows.

## Compilar

Primero clona con los submódulos (no uses `--recursive`: devourer arrastra GBs de drivers de referencia
que no hacen falta):

```bash
git clone https://github.com/Pwn3dP4nd4/FPV-PitScope.git
cd FPV-PitScope
scripts/update-deps.sh --init
```

### Linux (Debian/Ubuntu; Fedora/Arch también vía `--deps`)

```bash
scripts/build.sh --deps         # instala Qt6, libusb, ffmpeg, binutils-mipsel-linux-gnu, xxd... y compila
build/release/FPV-PitScope
sudo cmake --install build/release   # opcional: menú con icono + regla udev en /etc/udev/rules.d (recarga udev)
```

Permisos USB (una vez), y desenchufa/enchufa el adaptador:

```bash
sudo cp packaging/linux/60-kepyur.rules /etc/udev/rules.d/ && sudo udevadm control --reload && sudo udevadm trigger
```

El driver del kernel `rtw88_8822bu` se desconecta solo al abrir el adaptador.

La barra de menú (*Archivo*, *Ver*, *Opciones*...) se dibuja siempre dentro de la
ventana, también en escritorios con menú global en el panel superior (el *Menú global* de KDE Plasma, como en
Garuda): ahí Qt la llevaría al panel y la ventana se quedaría sin menú. `KP_GLOBAL_MENU=1` deja el menú global.

La grabación de vídeo (MP4) lanza el programa `ffmpeg` de la distribución (lo instala `--deps`), sea cual sea su
versión: la app no enlaza FFmpeg, así que sigue abriendo cuando la distribución lo actualiza. H.264 con libx264 o
libopenh264, o MPEG-4 si la distribución no trae codificador H.264. Sin `ffmpeg`, el botón *Grabar vídeo* sale
desactivado. En Windows usa Media Foundation, que viene con Windows:
nada que instalar y ninguna DLL más en el zip (las ediciones "N" de Windows necesitan el *Media Feature Pack* de
Microsoft).

### Windows 10/11

1. Instala [MSYS2](https://www.msys2.org) (`winget install MSYS2.MSYS2`).
2. Desde PowerShell, en la carpeta del repo:

   ```powershell
   .\scripts\build-windows.ps1 -Deps
   ```

   La primera vez compila GNU binutils para `mipsel` (wifi-sdr ensambla el programa que corre dentro del chip
   con ellas y MSYS2 no las empaqueta): 5-10 minutos, se guarda en `tools/`. Resultado: carpeta portable
   `dist\FPV-PitScope\` con Qt y libusb incluidos. **Se abre con doble clic en
   `FPV-PitScope.exe`**, sin consola ni MSYS2; se puede copiar a cualquier PC con Windows 10/11 x64.
   *Archivo → Crear acceso directo en el escritorio* deja un icono para abrirlo. (`build\msys2\` es solo la
   compilación intermedia: su `.exe` no lleva las DLL al lado y no abre con doble clic.)

   (O desde la consola *MSYS2 UCRT64*: `scripts/build.sh --deps`, que también deja la carpeta lista.)

   Sin compilar: cada versión publicada (`git tag v0.2.0 && git push --tags`) deja un `.zip` para Windows en
   [Releases](https://github.com/Pwn3dP4nd4/FPV-PitScope/releases), y cada push uno en los
   *artifacts* de [Actions](https://github.com/Pwn3dP4nd4/FPV-PitScope/actions).

3. **Driver WinUSB, una sola vez**: en la app, *Archivo → Instalar driver del adaptador (WinUSB)…* (Windows pide
   permiso de administrador), y después desenchufa y vuelve a enchufar el adaptador. Sin la app:
   `powershell -ExecutionPolicy Bypass -File driver\windows-driver.ps1` como administrador (en el repositorio,
   `scripts\windows-driver.ps1`). `-Status` muestra qué driver tiene el adaptador y `-Uninstall` lo quita todo.

   Por qué no Zadig: Windows trae su propio driver Realtek para este adaptador (`netrtwlanu.inf`), y el WinUSB de
   Zadig empata con él en puntuación y pierde el desempate por fecha (2012 frente a 2019). Por eso Windows volvía a
   poner el Realtek **en cada re-enumeración**: cada vez que se enchufaba y en cada cambio de USB 2 a USB 3, que la
   app hace al conectar. Este paquete (`packaging/windows/driver`) coincide además con el ID más específico del
   adaptador (`USB\VID_0BDA&PID_B812&REV_0210`), así que gana en puntuación al Realtek, y lleva una fecha más reciente
   para los otros modelos. Probado: se mantiene al desenchufar y al cambiar entre USB 2 y USB 3 sin pasos extra, y
   la app se reconecta sola tras desenchufar el adaptador.

   Windows solo instala drivers firmados, así que el script crea un certificado local de firma de código, firma el
   paquete, **borra la clave privada** (el certificado ya no puede firmar nada más) y añade el certificado público a
   los almacenes *Entidades de certificación raíz de confianza* y *Editores de confianza* del equipo, igual que hace
   Zadig. `-RemoveZadig` borra además las copias que deja Zadig en el almacén de drivers (una por cada uso).
   Mientras tiene WinUSB, el adaptador no funciona como tarjeta WiFi normal.

   No instales UsbDk: mientras está instalado falla el cambio de USB 2 a USB 3 (ver `docs/windows-usb.md`).

### Notas de Windows

- **WinUSB RAW_IO**: sin él, WinUSB entrega las lecturas bulk de una en una y el chip pierde su deadline
  (`deadline: bank 0 ended ... us after due`) incluso a 20 MS/s. `compat/win32/winusb_raw_io.cpp` lo activa en
  el endpoint de streaming (0x84) envolviendo `libusb_submit_transfer` al enlazar (`-Wl,--wrap`), sin tocar
  wifi-sdr. Necesita libusb ≥ 1.0.30 (la de MSYS2 lo es). `KP_RAW_IO=0` lo desactiva (diagnóstico).
- **20 MS/s por defecto al ver un canal** (seleccionable en la GUI o con `--rate 40`): a 40 MS/s hacen falta
  ~24.400 transferencias USB/s y en Windows aparecen fallos de deadline cada pocos segundos (la app entonces
  cae a 20 MS/s sola). La imagen es la misma: el filtro RX deja ±10 MHz en ambos casos. El escaneo sí va a
  40 MS/s (capturas cortas) sin problemas.
- Atasco del RX DMA del 8822B en algunos controladores USB 3 (`no packet within timeout`): al reiniciar el flujo
  se apaga y enciende el RX DMA (parche `rxdma` en `cmake/kepyur_patches.cmake`) y la imagen vuelve en
  10-240 ms. Tras el 2.º y el 4.º fallo seguido, wifi-sdr reabre el adaptador solo. Si no puede, o si aun así se
  rinde, la app lo cierra, lo reabre y sigue con lo que hacía (~10 s, como mucho una vez cada 15 s).
- Probado con BrosTrend AC1200 (`0bda:b812`) en USB 3, Windows 11: escaneo completo de 29 pasos a 40 MS/s sin
  fallos; 2 minutos viendo a 20 MS/s con 0 bancos perdidos y 0 reinicios.

### Versión web

Qt for WebAssembly (de un hilo) y Emscripten, en las versiones que dice el principio de `scripts/build-wasm.sh`;
luego la página, el manifiesto, los iconos y el service worker en `dist/web`, y su prueba sin red (Chromium o Chrome):

```bash
scripts/build-wasm.sh && scripts/build-web-radio.sh && scripts/package-web.sh
scripts/web-offline-test.py
python3 -m http.server -d dist/web 8000   # http://localhost:8000 en Chrome o Edge
```

La CI la publica en GitHub Pages con cada push a `main`.

## Uso

Abre `FPV-PitScope.exe` (o el icono del menú en Linux): **conecta el adaptador solo** y se abre en
**Canales 5,8 GHz**. La primera vez que entras en **Vídeo**, vuelve al último canal que estabas viendo, o escanea si
no hay ninguno (no si ya has hecho un análisis). No hace falta ninguna línea de comandos.

La interfaz está en **español e inglés**: menú **Idioma** (*Idioma del sistema*, *English*, *Español*). Cambia al
momento, sin reiniciar, y se recuerda. Por defecto sigue el idioma del sistema (español en un Windows/Linux en
español, inglés en otro caso).

- **Conectar adaptador** y el enchufe verde (**Receptores**) de la barra lateral, que conecta o desconecta cada
  receptor por separado (tarda ~5 s en arrancar el chip; si estaba en USB 2 primero lo pasa a USB 3).
  Si al abrir no encuentra el adaptador, lo indica un aviso arriba: enchúfalo y pulsa *Conectar adaptador*.
- **Escanear 5.8 GHz**: barre las bandas A/B/E/F/R y L, lista los pilotos y sintoniza el más fuerte. El engranaje
  (⚙) de al lado elige qué canales escanear: el barrido completo son 29 pasos de 20 MHz (~1,5-2 s en Windows) y una
  sola banda unos 4. Con **Buscar también HDZero** (marcada de entrada), los canales donde puede haber HDZero
  (R1-R8, L1-L8, E1, F1, F2, F4) se ven en morado: en ellos se buscan los dos, con un paso centrado en cada uno para
  ver entera la señal de 27 MHz de HDZero. La selección se recuerda.
  Clic en un piloto para verlo, o elige un canal en **Canal**: una fila por banda (R, F, A, B, E, L) con sus 8
  canales (al pasar por encima, sus MHz), y encima **Analógico** o **HDZero**. Con HDZero solo se pueden elegir sus
  canales (R, L, E1, F1, F2, F4); cambiar de tipo viendo un canal lo ve en el mismo canal con el otro.
  El canal que se ve queda resaltado con el color de su tipo, azul analógico y morado HDZero (todos los posibles
  mientras no se sepa cuál es). En un móvil las bandas son pestañas, con los canales de la elegida debajo.
  **Clic derecho en un canal → Fijar** (o arrastrarlo a la lista de pilotos) lo deja arriba de la lista, con su tipo
  (analógico o HDZero, el elegido): un clic lo ve. Se recuerda; clic derecho en su tarjeta para quitarlo.
  La tarjeta de lo que se ve queda resaltada (borde y ▶), venga de un clic o de elegirlo en **Canal**.
  Varias bandas tienen canales casi en la misma frecuencia (R5 5806 / A4 5805 / B5 5809, R7 = F8...) y la medida se
  desvía 1-3 MHz, así que la frecuencia sola no dice cuál es: si hay varios a ±4 MHz salen todos (*R5/A4/B5*).
  **Clic derecho** en el piloto para decir cuál es el tuyo; se recuerda (también en el OSD, los nombres de fichero
  y el analizador). Elegir un canal en **Canal** cuenta igual.
  Si la imagen analógica sigue enganchada 5 s con el VTX a **3 MHz o más** de la frecuencia sintonizada (F4 y R5,
  por ejemplo, están a 6 MHz y uno puede engancharse en el otro), un aviso encima del vídeo dice dónde parece
  estar. Un termómetro recuerda que un VTX también puede desviarse tanto si se calienta demasiado.
  **Sintonizar** va a esa frecuencia; **Ignorar** lo quita hasta que se sintonice otra. Nunca cambia de
  frecuencia por su cuenta.
  Las **señales digitales** también salen en la lista, en cursiva: *HDZero* (27 MHz) y *HDZero estrecho* (17 MHz, modo 540p60) siempre; con **Opciones → Modo
  experimental** activado, además las otras señales digitales con su ancho (DJI,
  Walksnail...). Solo las HDZero llevan nombre de canal; de las
  demás salen sus MHz. Un clic en una *HDZero* muestra su vídeo (ver [HDZero](#hdzero)); el de las
  demás no se puede ver: sirven para saber qué canales están ocupados y para grabar su señal.
- **Opciones → Modo desarrollador** (desactivado por defecto, se recuerda) muestra lo que un usuario normal no
  necesita: muestreo 40/20 MS/s y ganancia (AGC o fija), **Grabar IQ 5 s** (guarda
  `Documentos/FPV-PitScope/rec-*.cs16` + `.json`, reproducible con `kp_replay` de kepyur, y un
  `.sigmf-meta` para abrirla en inspectrum, GNU Radio o Universal Radio Hacker), *Archivo →
  Abrir carpeta de grabaciones* y los datos técnicos del receptor bajo los botones (chip, USB, enganche, fps,
  perdidos). Al desactivarlo, muestreo y ganancia vuelven a sus valores por defecto (20 MS/s en Windows, 40 en
  Linux; AGC). Los errores y el aviso de USB 2 se ven en los dos modos.
- **Captura** (tecla **S**): guarda la imagen actual en PNG tal como se ve (forma del menú *Ver* y bordes
  recortados, sin el OSD) en `Imágenes/FPV-PitScope/fpv-AAAAMMDD-HHMMSS-R4.png`.
- **● Grabar vídeo** (tecla **R**): graba el vídeo decodificado en MP4 (H.264, 59,94 fps NTSC / 50 PAL, unos
  60 MB por minuto) en `Vídeos/FPV-PitScope/fpv-AAAAMMDD-HHMMSS-R4.mp4`; se pulsa otra vez para parar.
  Mientras graba el botón se pone rojo con el tiempo transcurrido y en el vídeo parpadea **● REC**, también en
  pantalla completa. Se graban todos los fotogramas decodificados aunque la pantalla se salte alguno; si se pierde
  la señal la grabación sigue y el rato sin imagen se salta. El MP4 se escribe en trozos de una fracción de
  segundo: si el programa se cierra de golpe (cuelgue, proceso matado, corte de luz) solo se pierde el último
  instante, no todo el archivo. Si falla la escritura o el disco está a punto de llenarse, para en el acto y
  avisa. Las dos carpetas se cambian en
  **Archivo → Carpeta de capturas / Carpeta de vídeos → Cambiar...** y se recuerdan.
- **F**, doble clic en el vídeo o el botón de su esquina inferior derecha: pantalla completa · **O**: OSD ·
  **S**: captura · **R**: grabar vídeo · **Av Pág / Re Pág**: ver el piloto siguiente / anterior de la lista ·
  **Esc**: salir de pantalla completa.
- En todas las secciones: **Ctrl+1 / Ctrl+2 / Ctrl+3** abren Canales 5,8 GHz, ELRS y Vídeo; **F5** empieza o para
  el análisis del analizador que está en pantalla.
- Menú **Ver**: forma de la imagen 4:3 (analógico estándar), 16:9 (cámaras en modo panorámico) o estirada a la
  ventana, y *Recortar los bordes* (activo por defecto: oculta un 3 % por lado, los bordes sucios de la imagen
  analógica, como hace un televisor). Ambos se recuerdan. *Colores para daltónicos* (desactivado por defecto, se
  recuerda): limpio, algo de interferencia y ocupado en azul, amarillo y rojo en lugar de verde, amarillo y rojo, y las
  marcas de canal de los dos analizadores también cambian de forma (llena, a medias, tachada).
- Menú **Opciones**: *Conectar el adaptador al abrir* (activado por defecto) y qué hacer al entrar en Vídeo por primera vez
  (*Volver al último canal visto* o *Escanear las bandas*). *Modo desarrollador*. Menú **Archivo**: captura, grabar vídeo, carpetas de
  capturas, vídeos y log (grabaciones IQ en modo desarrollador), acceso directo en el escritorio (Windows).
- Ajustes: Windows `%APPDATA%\FPV-PitScope\FPV-PitScope.ini`, Linux
  `~/.config/FPV-PitScope/FPV-PitScope.ini`.
- Log: Windows `%LOCALAPPDATA%\FPV-PitScope\FPV-PitScope.log`, Linux
  `~/.local/share/FPV-PitScope/FPV-PitScope.log`.

Opciones de línea de comandos (opcionales, para pruebas): `--demo` sin hardware (barras de color) ·
`--auto` conectar y escanear · `--watch 5800` conectar y ver esa frecuencia · `--rate 20|40` muestreo al ver · `--fullscreen` arrancar en pantalla completa ·
`--no-connect` no conectar al abrir · `--lang en|es|system` idioma de la interfaz (se guarda) ·
`--verbose` log de depuración.

## Analizador de 5,8 GHz (vídeo)

**Canales 5,8 GHz**, en la barra lateral (en versiones anteriores, *Herramientas → Analizador de 5,8 GHz (vídeo)*;
hasta la v0.12, *Analizador de canales*), recomienda qué canales usar cuando varios pilotos vuelan a la vez. Cada
gráfica (espectro y cascada) tiene un botón **Leyenda** en la línea de encima, que muestra sobre ella qué significa
cada color y marca; se cierra con un clic encima o con el mismo botón:

1. Elige las **bandas** a analizar (A, B, E, F, R, L) y cuántos pilotos **analógicos** y **HDZero** van a volar
   (y si los HDZero van en modo estrecho, unos 17 MHz). El ▾ junto a cada banda deja fuera canales sueltos
   (*R  Raceband (6/8)*): no se recomiendan, y quitar los de los extremos acorta el barrido. Si los quitas todos, la
   banda se desmarca.
2. **Empezar el análisis**: el adaptador barre esas bandas sin parar (no se ve vídeo mientras tanto). Todo lo que
   esté en el aire se toma como ocupado, salvo los pilotos en un canal fijado (paso 4): apaga tus otros VTX o
   márcalos en la lista **En el aire** (solo para ese análisis): su señal y sus bandas laterales no cuentan como
   interferencia. Tus pilotos y los canales fijados siguen en esa lista aunque no se vean (un punto verde si están en
   el aire, un círculo gris si no), y **+** añade uno de tus pilotos antes de verlo. Con tu canal fijado, perder la
   imagen un rato o una lectura floja no hacen que tu canal parezca ocupado ni se inventan redes WiFi a su lado. Un
   piloto analógico a más de 3 MHz de su canal lleva ahí y en la gráfica un termómetro, y en la
   gráfica se sombrea lo que se aparta de su canal: puede estar en un canal cercano, o su VTX desviándose porque se ha
   calentado demasiado.
3. La gráfica muestra el nivel medio sobre el ruido, una línea fina con el último barrido solo (lo que hay ahora: se
   separa de la media en cuanto un VTX se enciende o se apaga), la ráfaga más fuerte reciente y las zonas con
   interferencia a ráfagas (WiFi de 5 GHz), los pilotos que ya están en el aire (analógicos y HDZero) y cada canal
   coloreado (verde limpio, amarillo con algo de interferencia, rojo ocupado o con ruido). Debajo, los canales
   **recomendados** con su interferencia, el % de tiempo con ráfagas y notas. Sigue más o menos el último minuto de la
   banda: lo que aparece o se va se nota enseguida. Bajo la gráfica, la **cascada** guarda el momento más fuerte de
   cada barrido, con el alto de lo que duró (el más reciente arriba, hasta los últimos 6 minutos si la ventana es lo
   bastante alta), así que hasta las ráfagas cortas de WiFi se ven: cuándo se encendió un VTX, uno que se desplaza al
   calentarse, el ritmo de un WiFi. **Retener máximos**, encima de la gráfica, guarda el nivel más alto visto en cada
   frecuencia (línea discontinua, y *máx.* bajo el ratón) para pillar las señales que van y vienen; empieza de cero al
   encenderlo o al empezar el análisis. **Comparar** guarda la media de ese momento como referencia (línea
   discontinua) y marca lo que cambia 3 dB o más: relleno, lo que ha aparecido; rayado, lo que se ha ido. La
   referencia se conserva al limpiar o al empezar otro análisis, para ver el antes y el después de que lleguen los
   pilotos. **Limpiar**, junto al botón del análisis, borra las gráficas y la media y vuelve a barrer desde cero sin
   parar (en carrera no). **Exportar...** guarda lo medido: los datos en CSV (una fila por frecuencia, en dB sobre el
   suelo de ruido) o la gráfica como imagen PNG. Su opción **Compartir medición...** guarda en un solo archivo la
   medición y lo que ha detectado la app, sin nombres de pilotos ni de redes WiFi: **Guardar informe...** te pregunta
   dónde, y **Publicar en GitHub...** te abre el [formulario](#opiniones-y-fallos) para mandárnoslo, con el receptor y
   los canales fijados ya puestos. La respuesta avisa si el receptor se satura: el suelo de ruido de toda la banda
   sube desde el principio (una emisora a mucha potencia junto al adaptador, aunque no emita en 5,8 GHz) o hay una
   señal tan fuerte cerca que el adaptador ha tenido que bajar ahí su ganancia.
4. **Fija** los canales que ya has dado a los pilotos (casilla en la tabla, o clic derecho sobre una marca de
   canal): se conservan entre análisis y la recomendación solo elige los demás. O elige una **manga** arriba (una
   guardada, o la que lleve RotorHazard): fija sus canales, cada uno con el nombre de su piloto, y antes de la carrera la
   respuesta dice qué pilotos irían mejor en otro canal. En carrera, el **Seguimiento de
   carrera** (pestaña *Carrera*) vigila cada canal fijado (SNR, cortes, intrusos, interferencia) y dice cuáles tienen
   un problema; al parar la carrera, dice a qué canal cambiar a cada piloto para la próxima (*R3 → F3*) cuando otro
   canal libre sería claramente mejor, y *Aplicar* lo fija (en plena carrera no se mueve a nadie). Puede empezar
   solo cuando despegan los pilotos (*Empezar al salir los pilotos*): antes de la carrera, la tabla dice en vivo quién
   está en el aire, quién falta y qué señales sin fijar podrían ser suyas, en otro canal. Guarda un *Historial* (en la misma pestaña) de sus avisos, con una
   imagen del vídeo degradado de cada piloto y sus cortes, y qué señal ajena pisa un canal (analógica, HDZero, DJI o
   WiFi, y en qué frecuencia). Al acabar, el botón *Informe...* crea una página web o un PDF, lo que elijas, con una gráfica y una tabla para
   comparar a todos los pilotos y, de cada uno, una gráfica de SNR, sus vídeos degradados con sus imágenes y sus cortes, un termómetro en los pilotos que volaron fuera de su canal (un
   VTX que se calienta se desvía), los cambios de canal para la próxima carrera, y un resumen del día por canal. El
   informe se guarda solo al parar cada carrera (el engranaje junto a *Informe...* lo guarda también en PDF, y los datos,
   CSV e imágenes). El botón de la carpeta abre los informes
   guardados antes
   ([detalles](https://github.com/Pwn3dP4nd4/FPV-PitScope/wiki/Seguir-una-carrera#revisar-el-historial)).

**Pilotos y mangas.** El lápiz que hay junto al selector de manga abre los pilotos, las mangas y el canal de cada
piloto en cada una. La tabla de la carrera, los consejos, el historial y el informe usan entonces sus nombres. La app
también guarda, de un día para otro, cómo le fue a cada piloto con nombre en cada carrera y qué canales le han ido
mejor (*Historial...*, en la misma ventana).

### RotorHazard

Con el plugin [fpvpitscope-rotorhazard](https://github.com/Pwn3dP4nd4/fpvpitscope-rotorhazard) instalado en un
cronometrador RotorHazard, la app de escritorio usa los pilotos y canales de la manga que lleve, y empieza y para la
carrera a la vez que él. En modo práctica fija las frecuencias de sus nodos. Escribe la dirección del cronometrador en
la ventana de pilotos y mangas, pulsa **Probar conexión** y elige *RotorHazard* como manga. El plugin solo lee: en
RotorHazard no cambia nada. Con la versión 0.2.0 del plugin o posterior, el informe de carrera también muestra las
vueltas de cada piloto y cómo fue el vídeo en cada una. La versión web no puede llegar al cronometrador (el navegador no la deja). Probado con un
RotorHazard 4.5.2 simulado y un VTX real (las vueltas, solo con señales simuladas), todavía no con un cronometrador de verdad
([detalles](https://github.com/Pwn3dP4nd4/FPV-PitScope/wiki/Seguir-una-carrera#con-rotorhazard)).

Cómo mide: con ganancia fija, así todos los pasos del barrido están en la misma escala (si un VTX cercano satura
un paso, ese paso se mide con 10 dB menos y se corrige). Cada paso se mide sobre su
suelo, pero ese suelo solo puede subir 2 dB sobre el de los pasos vecinos (el del chip cambia despacio: ~8 dB de
5950 a 5640 MHz); un WiFi de 40/80/160 MHz que llena un paso entero sube su suelo de golpe y se ve igual.
Por cada 156 kHz guarda la media, la ráfaga más fuerte y qué parte del tiempo pasa
6 dB del suelo, todo de los últimos segundos (15, 30, 60 o 120: **Recordar**) (`src/radio/survey.cpp`, banco: `survey_test`).

Cómo elige: cada canal se puntúa por la interferencia media dentro de su ancho (analógico 20 MHz, HDZero 27 o 17
MHz) más la parte del tiempo que lo pisan señales intermitentes (WiFi); un canal donde ya hay un piloto queda
descartado. Además reconoce las **redes WiFi** (un canal de la rejilla WiFi que se enciende a ráfagas en casi
todos sus ~17 MHz) aunque ahora estén calladas: un AP sin tráfico solo emite beacons y apenas pisa el canal, pero
en cuanto alguien usa esa red se lo come. Como un AP callado se pilla a ratos, cada red vista se **recuerda 5
minutos**. Cada red suma según su ráfaga más fuerte (hasta 6 dB) en los canales que pisa y, mientras no se le ha
visto tráfico (no se sabe su ancho), la mitad en el resto de su bloque; con tráfico, lo que usa se enciende y se ve.
Los bloques siguen las **Reglas WiFi** elegidas (Europa: sin los canales 144 ni 169–177). En la gráfica salen como
*WiFi 149* o *WiFi 100–112*. En qué se basa: [Analizador de 5,8 GHz](https://github.com/Pwn3dP4nd4/FPV-PitScope/wiki/Analizador-de-canales), en la wiki. Entre los elegidos exige una separación mínima (25 MHz entre analógicos; con HDZero, que no se toquen
los bordes), penaliza quedar por debajo de la ideal (37, 40 y 37 MHz), evita la intermodulación de 3.er orden
(2·f1 − f2 de dos analógicos sobre un canal elegido, también HDZero; cuentan también los VTX ajenos que ya están en el
aire, y la tabla dice de qué dos viene), desempata con las mezclas de tres (f1 + f2 − f3) y,
con la banda limpia, los separa todo lo posible (4 pilotos en Raceband: R1, R3, R6, R8). Si no caben con
separación segura, lo dice. El cálculo está en `src/channel_advisor.cpp` (banco: `channel_advisor_test`).

## Placa ESP32-C5 (firmware pitscope-c5)

El analizador de 5,8 GHz también puede medir con una placa **ESP32-C5** en lugar del adaptador: es el único receptor
de la versión web, y la app de escritorio también la usa si está enchufada al conectar, junto al adaptador (cada
analizador deja entonces elegir el receptor). En el escritorio se pueden enchufar hasta cuatro placas a la vez, y
cada tarea usa una distinta (por ejemplo, el vídeo con una y el analizador de 5,8 GHz con otra). Con
**Ver → Mosaico** (tecla `M`) se ve a la vez el vídeo de cada receptor libre: pantalla dividida con dos, mosaico con
más. El panel de la izquierda controla la imagen resaltada; tocar otra pasa a controlarla (las demás siguen viendo su
canal). Sirve
cualquier placa ESP32-C5 con puerto **USB nativo** y 2 MB de flash o más (el firmware está probado en placas tipo
ESP32-C5-DevKitC-1 y en la Seeed Studio XIAO ESP32-C5). Necesita el
[firmware pitscope-c5](https://github.com/Pwn3dP4nd4/fpvpitscope-c5-firmware) (GPL-3.0), el fork de esta app del
[firmware ESPsoup](https://github.com/pit711/espsoup-firmware); ESPsoup también sirve, con la orden `SWEEP` que usa la
app. El firmware ESP-SDR de serie (el instalador web de ESPARGOS) no la tiene, y la app dice entonces que la placa "no
tiene un firmware compatible".

Con ESPsoup 0.7.0 o posterior (`DEMODFM`), la placa también muestra el **vídeo analógico de un piloto, en blanco y
negro** (experimental): demodula la FM en el chip y manda las líneas de la imagen por USB, de 48 píxeles cada una (con
más, el USB no deja pasar todas las líneas), a unas 25-30 imágenes por segundo. Con ESPsoup 0.7.1 (`VFMCOLOR`) es en
**color**: la placa calcula un color aproximado en algunas líneas de cada imagen (16 valores por línea) y la app rellena el
resto, con 40 píxeles por línea para que el color también quepa por el USB. El engranaje sobre la imagen (como en
YouTube) elige **Nítida** (por defecto: 96 píxeles por línea, se lee el OSD, pero solo cabe la mitad de las líneas y
cada una se renueva una imagen de cada dos) o **Fluida** (todas las líneas, de 40-48 píxeles), y **Color** (por defecto) o **Blanco y negro**. Con el
[firmware pitscope-c5](https://github.com/Pwn3dP4nd4/fpvpitscope-c5-firmware) (el fork de ESPsoup de esta app) las
líneas llegan comprimidas y la placa da para más píxeles: Fluida tiene 96 píxeles por línea y casi todas las
líneas, Nítida 128 y unas cuatro quintas partes de ellas. **Experimental:** en una placa con un ESP32-P4 junto al
C5 (Wireless-Tag WTDKP4C5-S1, con ese firmware en los dos chips, que lo graba el
[instalador web](https://pwn3dp4nd4.com/FPV-PitScope/c5-firmware/#wtdkp4c5-s1)), Nítida tiene 256
píxeles, y hay una tercera opción,
**Detallada**: el propio P4 decodifica el vídeo, a 526 píxeles por línea, a todo color y con todas las líneas. Con
vídeo NTSC y el firmware actual, unas 30 imágenes por segundo en Windows y en el navegador, donde llegan en H.264, y
unas 18 en Linux, porque no caben más por el USB de la placa. Basta para
reconocer
un canal y un dron, no para volar con él. *Escanear* barre la banda y muestra el piloto más fuerte. La placa hace
una cosa cada vez: al
empezar el analizador, el vídeo se para. En la app de escritorio, Vídeo usa el adaptador y, si no está enchufado, la
placa; con los dos conectados, *Receptor* en Vídeo elige (viendo con la placa, el analizador de 5,8 GHz mide con el
adaptador sin parar el vídeo).

La **versión web**, [pwn3dp4nd4.com/FPV-PitScope](https://pwn3dp4nd4.com/FPV-PitScope/), mide con la placa desde el
navegador: Chrome o Edge en un ordenador (Web Serial), o Chrome en Android con la placa en un adaptador USB-C OTG
(WebUSB). En una pantalla pequeña, como la de un móvil, las secciones van en una barra abajo, los ajustes del analizador
se pliegan encima de la gráfica y los controles del vídeo van encima de la imagen. Se puede instalar como una app (el
botón *Instalar* del navegador) y, una vez cargada, funciona sin red. También avisa cuando hay una versión nueva,
mantiene la pantalla encendida mientras hay una placa abierta, conserva el historial de carreras al recargar la página
y se vuelve a conectar sola al enchufar otra vez la placa. Con el móvil en horizontal, el analizador deja el espectro a
la vista y Vídeo pone la imagen al lado de sus controles; el botón de abajo a la derecha de la imagen la pone en
pantalla completa (en Android, también en horizontal). En Android, el informe de carrera y los archivos exportados se
comparten en lugar de descargarse. Ahí la placa también necesita el mismo firmware.

La versión web también admite el **adaptador RTL8812BU**, por WebUSB: *Adaptador* en la barra de arriba, y elígelo en la
lista del navegador (la primera vez la página se recarga una vez). En Windows necesita el mismo driver que la app de
escritorio, y solo un programa puede usar el adaptador a la vez. Probado en Chrome en Windows con el escaneo y el
analizador de 5,8 GHz; Android, HDZero y el analizador de 2,4 GHz, aún sin probar. Va a 20 MS/s, así que cada barrido
tarda más que en la app de escritorio, las señales DJI no salen en la lista y no graba vídeo.

Para instalarlo, una vez, lo más fácil: en Chrome o Edge en un ordenador, abre el instalador de la versión web,
[pwn3dp4nd4.com/FPV-PitScope/c5-firmware](https://pwn3dp4nd4.com/FPV-PitScope/c5-firmware/) (en la app, **Ayuda >
Instalar el firmware del ESP32-C5**), conecta la placa por su USB nativo y pulsa **Conectar e instalar**: puede
descargar antes una copia de toda la flash, comprueba las imágenes antes de escribir y la placa verifica lo escrito.
Luego, el paso 3. El instalador necesita Web Serial, así que no funciona en Chrome en Android: flashea la placa desde
un ordenador (basta una vez).

Para la **Wireless-Tag WTDKP4C5-S1** (versión 1V3, módulo N16R32X), elígela en *Placa* en esa misma página y conéctala
por el USB-C J1. La primera vez, el ESP32-C5 necesita además un adaptador serie en su UART (J7), y la página avisa
cuándo. Desde entonces los dos chips se actualizan solo por el USB-C; si el firmware nuevo del C5 no contesta, la placa
vuelve al que tenía.

O con esptool, para una placa con solo un ESP32-C5:

1. Descarga los ficheros de la [última versión](https://github.com/Pwn3dP4nd4/fpvpitscope-c5-firmware/releases/latest)
   (`bootloader.bin`, `partition-table.bin`, `pitscope-c5-firmware-*-esp32c5.bin` y `flash_args`) en una carpeta.
2. Conecta la placa por su USB nativo (no por el puente UART), instala esptool (`pip install esptool`) y, en esa
   carpeta, guarda una copia de lo que tiene la placa y escribe el firmware (`PUERTO`: `/dev/ttyACM0` en Linux,
   `COM5` o similar en Windows):

   ```sh
   python -m esptool --chip esp32c5 -p PUERTO read-flash 0 ALL copia.bin
   python -m esptool --chip esp32c5 -p PUERTO -b 921600 write-flash @flash_args
   ```

3. Desenchufa y vuelve a enchufar la placa, y pulsa **Conectar ESP32-C5**. En Linux, tu usuario tiene que poder abrir
   el puerto (grupo `dialout`, o `uucp` en Arch). En el navegador (Chrome o Edge en un ordenador, Chrome en
   Android), la primera vez pregunta qué placa usar.

## Analizador de 2,4 GHz (ELRS)

**ELRS 2,4 GHz**, en la barra lateral, barre 2402–2482 MHz sin parar con el mismo adaptador (el RTL8812BU
es de doble banda) y muestra lo ocupada que está la banda para un enlace ExpressLRS de 2,4 GHz: el espectro, las redes
WiFi de los canales 1–13 (con tráfico o solo beacons), otras emisiones (ráfagas cortas que saltan, como Bluetooth o
las emisoras de otros pilotos; señales que no paran nunca, como un emisor de vídeo analógico de 2,4 GHz; y cualquier
cosa muy fuerte cerca) y los **80 canales de ELRS** (2400,4–2479,4 MHz) coloreados como limpio / ocupado a ratos /
ocupado a menudo. Mientras está en marcha no se ve vídeo, y no puede ir a la vez que el analizador de 5,8 GHz (al
empezar uno se para el otro). Con **Parar cuando el resultado no cambie** (marcado por defecto) se para solo cuando el
veredicto y las sugerencias llevan 15 s sin cambiar (tras al menos 30 s y la media completa), y a los 2 minutos en
cualquier caso.

ELRS salta por los 80 canales y no se puede quitar ninguno, así que en vez de canales sugiere **cómo configurar
ELRS** para lo que ha medido, según lo que vuelas (carreras, freestyle, largo alcance), el dominio regulatorio de tu
firmware (ISM2G4 / CE_LBT) y **cuántos pilotos más con ELRS** van a volar a la vez: tasa de paquetes (LoRa antes que
FLRC si hay interferencia; DVDA D500/D250), Gemini, potencia dinámica, ratio de telemetría, qué hacer con las WiFi
cercanas (también la del propio ELRS en el TX, el receptor y el backpack), antenas, y cuándo compensa 900 MHz. Para los
modos que encajan con lo que vuelas muestra una tabla con una **estimación de los paquetes perdidos**: lo medido y, con
más pilotos, cuántas veces uno de sus paquetes cae en el mismo canal y en el mismo momento que el tuyo (según el tiempo
en el aire de cada modo; es un máximo, porque el paquete más fuerte suele llegar igual). Los modos, tiempos en el aire,
sensibilidades, repeticiones de DVDA y lo demás salen de la documentación y del código de ExpressLRS (`common.cpp`,
`FHSS.cpp`, `LBT.cpp`).
Lo primero es el veredicto. Debajo, una tarjeta destacada dice **qué poner en el script Lua de ExpressLRS de la emisora**, con los nombres y
valores de su menú: Packet Rate, Telem Ratio, Antenna Mode (cuando Gemini ayuda), Max Power y Dynamic. Los nombres son
los de los módulos SX1280 en ELRS 3.5.3 y 4.1.0. Max Power es un punto de partida de esta app, no una recomendación de
ELRS: no pases de tu límite legal. Las explicaciones y la tabla de modos están en **Por qué y más consejos**, plegado al
principio.
Mide donde está el adaptador, no en el dron; los dos canales de ELRS más bajos (2400,4 y 2401,4 MHz) quedan fuera
de lo que mide (2402–2482 MHz). La lógica está en `src/elrs_advisor.cpp` (banco: `elrs_advisor_test`).

## HDZero

HDZero es un sistema de vídeo **digital** (OFDM de unos 27 MHz, con un códec propio de Divimath, sin
documentación pública). Este programa lo decodifica con el **decodificador de fpvDROID** (`native/dsp/hdz`), una
versión mejorada del de kepyur.
El **escaneo** y el **analizador de 5,8 GHz** buscan siempre las señales digitales. Las HDZero salen siempre; las
demás (DJI...) solo con **Opciones → Modo experimental** activado (desactivado por defecto, se
recuerda). Lo que hace:

1. **Lo detecta al escanear.** Busca bloques anchos y planos en el espectro (así es una señal OFDM), presentes todo
   el tiempo (HDZero emite sin parar; el WiFi va a ráfagas). Por ancho y frecuencia los marca como *HDZero*
   (22-31 MHz centrado en un canal de HDZero: R1-R8, E1, F1, F2, F4, L1-L8), *HDZero estrecho* (14-22 MHz en un canal
   de HDZero) u otra señal digital. *DJI* (modos de 10, 20 o 40 MHz: ocupa unos 9, 18 o 36 MHz) se distingue por su
   trama, que se repite cada 2,5 ms. Cada paso del escaneo ve ±16,5 MHz y los pasos van cada 20 MHz, así que una
   señal de 27 MHz casi nunca cabe en uno: si un paso la ve cortada por un borde y el anterior por el otro, se
   unen (un DJI de 40 MHz puede ocupar tres pasos, todos con su trama). Al terminar el escaneo se sintoniza el
   piloto **analógico** más fuerte, nunca uno digital.
2. **Muestra su vídeo**: clic en un piloto *HDZero*, o elige **HDZero** y su canal en **Canal** (sin escanear).
   Se sintoniza en la frecuencia de su canal, siempre a **40 MS/s**
   (sus 27 MHz no caben en 20: necesita un puerto USB 3), solo con la antena A. El modo del VTX se reconoce solo:
   720p60 y 960x720p60 (960 × 720 a 60 imágenes/s), 540p90, 540p90 crop y 540p60, el estrecho (720 × 536), y 1080p30
   (1440 × 1080). En un modo que no sabe decodificar (720p50, 720p30, 1080p24) lo dice, en vez de mostrar ruido. El
   **OSD** se dibuja como en las gafas HDZero, con su fuente de Betaflight, y sale en las capturas y grabaciones. Los
   bloques mal recibidos dejan ver un momento la imagen anterior en vez de parpadear, y perder unas pocas muestras ya
   no cuesta una imagen. La ganancia es fija: la elegida en modo
   desarrollador o, con AGC, sigue el nivel de la señal (`src/radio/hdz_gain.h`, desde 12 dB). A 40 MS/s, el USB de
   Windows hace que el chip termine algunos bancos tarde o los corte, y cada uno reiniciaba el flujo: ahora wifi-sdr
   los entrega (desde kepyur 2c27910, wifi-sdr 7619def; lo que falta, a ceros) en todo flujo continuo a 40 MS/s,
   también el analógico y el del analizador. **Medido** con la versión anterior de esta app de la misma idea
   (2026-12-02, un PC, adaptador en el controlador USB del chipset, 20 s por prueba): sin ella, un 3 % de las muestras
   y 66 reinicios; con ella, un 99 % y ninguno. Con un VTX HDZero en R1 a 3 m y 25 mW: 299
   imágenes en 5 s (59 por segundo), EVM −24 dB, y las dañadas donde llegaron bancos tarde. Con la de wifi-sdr, en
   esta app (2026-12-23, R1 a 720p60): alrededor de un minuto a 60 por segundo, EVM −26 dB y ningún reinicio. Las capturas y la
   grabación en MP4 van al tamaño y ritmo de su modo. Si no sale imagen, la señal puede ser demasiado fuerte: a 60 cm
   y 200 mW no salió imagen.
3. **Graba su señal** para analizarla: en modo desarrollador, **Grabar IQ 5 s** mientras se ve (o viendo su
   frecuencia a **40 MS/s**: a 20 MS/s, lo que usa Windows por defecto, solo cabe parte de los 27 MHz). El `.json` anota los huecos del flujo (`gaps`, `gap_at`: muestra del fichero tras cada uno) y el
   `.sigmf-meta` los marca como discontinuidades, con la señal anotada. A 40 MS/s son 160 MB por segundo.

Límites conocidos del vídeo: probado con **un VTX, en R1 y en un PC**, a 720p60 y alrededor de un minuto seguido. Los
demás modos solo se han probado con un transmisor sintético. Los puntos
de colores sueltos de versiones anteriores son menos, pero no han desaparecido: en una grabación de R1 saltan unos 21
bloques por imagen, frente a 136 antes; en una de R2 quedan más. En el otro controlador USB
de este PC (el de la CPU), una prueba anterior a 40 MS/s tuvo unos 2 cortes `no packet` por segundo, que
entregar los bancos tarde no cubre; ese día otras pruebas también los tuvieron hasta reconectar el adaptador, así que puede que no
sea el puerto. Un hilo decodifica a unas 1,7 veces tiempo real en un Ryzen 7 3800X; un PC más lento puede perder
imágenes.

Límites conocidos del detector: se ha probado con señales sintéticas (`test/digital_scan_test.cpp`: OFDM continuo
de 27 y 17 MHz, WiFi a ráfagas, FM analógica con barras e imagen cargada), y con un VTX HDZero real (R1 y R7,
2026-12-03); los umbrales pueden necesitar ajuste con más capturas de verdad. **La detección de DJI de 10 y 40 MHz es experimental**: la
trama de DJI solo se ha medido con un VTX real en el modo de 20 MHz, y esos dos modos se han probado con señales
sintéticas que suponen la misma (con los flancos y la ondulación medidos en uno de 20 MHz de cerca). El de 60 MHz (O4)
no se detecta. Con WiFi cerca, un DJI de 20 MHz puede salir con el ancho y el centro equivocados, y pueden parecer
ocupados canales que están libres. También afecta al analizador de 5,8 GHz con el modo experimental desactivado. En
mezclas artificiales de grabaciones reales de DJI y WiFi salió demasiado estrecho (unos 8-11 MHz, con el centro
desviado 2-4 MHz) o demasiado ancho (unos 22-34 MHz, con el centro desviado 2-8 MHz en los casos revisados). El WiFi
estaba incompleto y una de sus dos grabaciones tenía además un ritmo de 2,5 ms de origen desconocido (el mismo periodo
que la trama de DJI), así que esto no indica con qué frecuencia pasa. Un DJI de 10 MHz con mucho multitrayecto
(ondulación que se repite cada 6 MHz o así) no se ve: es tan poco plano como el FM analógico. Con mucho
multitrayecto, uno de 40 MHz también puede no verse, según dónde caigan los pasos. Dos DJI de
20 MHz seguidos (canales 1 y 2 del O4) no han salido como uno de 40 MHz en ninguna prueba sintética, pero según dónde
caigan los pasos puede no verse uno de ellos, o ninguno. Una señal de 17 MHz de otro sistema centrada en un canal de
HDZero se marcaría como *HDZero estrecho*. Con una selección de canales que no centre un paso en el canal HDZero
(p. ej. la banda F entera) o en L1, en el extremo del barrido, puede no verse.

```bash
cmake --build build/release --target digital_scan_test && build/release/digital_scan_test
```

**Uso responsable:** recibe solo tus propios equipos, o los de otros pilotos con su permiso. Grabar o difundir el
vídeo de otra persona sin permiso puede vulnerar su intimidad o el secreto de las comunicaciones.

## Logo

`assets/logo.svg` (el analizador con un pico por piloto en el aire). Tras modificarlo, `scripts/make-icons.sh` regenera
`assets/icons/app-*.png` y `app.ico` (necesita el módulo Qt SVG solo para eso; el programa no).

## Traducciones

Los textos de la interfaz están en inglés en el código (`tr()`); la traducción al español es
`translations/FPV-PitScope_es.ts` y va compilada dentro del ejecutable. Tras cambiar textos, actualiza
los `.ts` con `cmake --build build/release --target update_translations` (`build/msys2` en Windows) y traduce las entradas nuevas con Qt
Linguist (o cualquier editor). Otro idioma: añade `translations/FPV-PitScope_<código>.ts` a
`KP_TS_FILES` en `CMakeLists.txt` y una entrada en el menú Idioma (`src/main_window_build.cpp`, `src/i18n.cpp`).
Para compilar hace falta Qt Linguist (`lrelease`): MSYS2 `qt6-tools`, Debian/Ubuntu `qt6-tools-dev
qt6-l10n-tools`; sin él el programa se compila solo en inglés.

## Créditos

FPV-PitScope debe mucho a otros proyectos libres:

- [kepyur](https://github.com/gilankpam/kepyur), de gilankpam: el punto de partida de la radio y los
  decodificadores originales de vídeo analógico y HDZero.
- [fpvDROID](https://github.com/Auburn/fpvDROID), de Auburn, que partió de kepyur: la versión mejorada de esos
  decodificadores que usa esta app, y el dibujo del OSD de HDZero.
- [Play RX](https://github.com/scerstt/PlayRX), de scerstt: las líneas suaves del vídeo analógico, que llegaron a
  través de fpvDROID.
- [hdzero-goggle](https://github.com/hd-zero/hdzero-goggle), de The HDZero Goggle Project: la fuente y la disposición
  del OSD de HDZero.
- [wifi-sdr](https://github.com/gilankpam/wifi-sdr) (gilankpam), [devourer](https://github.com/snokvist/devourer)
  (snokvist) y [libusb](https://libusb.info): convierten el adaptador WiFi en un receptor.
- [ESPsoup](https://github.com/pit711/espsoup-firmware), de pit711: el firmware del que sale pitscope-c5, el de la
  placa ESP32-C5.
- [esptool-js](https://github.com/espressif/esptool-js), de Espressif: lo usa la página web que instala ese firmware.
- [Qt](https://www.qt.io), para la interfaz, y [FFmpeg](https://ffmpeg.org), para grabar vídeo en Linux.

## Licencia

GPL-2.0 (como kepyur, fpvDROID y wifi-sdr, que es GPL-2.0-only).

# Cambios a kepyur que se aplican al compilar, sobre copias en la carpeta de compilacion: el submodulo
# third_party/kepyur no se modifica nunca y scripts/update-deps.sh lo sigue actualizando sin conflictos.
# Cada cambio es "texto de anclaje -> texto nuevo" (sin \r). Si upstream cambia un anclaje, la configuracion
# falla diciendo cual: revisar aqui. Los de wifi-sdr valen para las dos versiones (la de kepyur, en el escritorio, y la
# de web/radio, en el navegador). Cuando upstream incorpore un conjunto, se borra de esta lista.
#
# Conjuntos:
#   rxdma      wifi-sdr Receiver: tras un "no packet within timeout" del 8822B, apagar y encender el RX DMA
#              (REG_CR) antes de reiniciar el flujo; desatasca el C2H en ~10 ms sin reabrir (test/wedge_test.cpp)
#   gapped     wifi-sdr Receiver: con RxSettings::allow_gapped, a cualquier velocidad se captura a huecos (un
#              banco, parar, enviar, rearmar): el analizador de canales (fpv::Radio::survey) no necesita muestras
#              contiguas y asi el 8812BU no falla por "deadline" al resintonizar sin parar. A huecos, un cambio
#              de ganancia reinicia el flujo (receiver.h, live_gain)
#   linksys    wifi-sdr kUsbAliases (session.h): el Linksys WUSB6300 V2 (13b1:0045) es un RTL8812BU con el ID de
#              Linksys; sin esto wifi-sdr no lo reconoce como adaptador y no lo abre
#   simgap     receptor simulado de radio_sim (native/tools/sim_receiver.cpp): con RxSettings::allow_gapped, sus bancos
#              van marcados "a huecos", como los del 8812BU con el conjunto gapped
#   simstate   el mismo receptor simulado con el wifi-sdr de web/radio, mas nuevo: set_state lleva un argumento mas
#   halt       wifi-sdr Cpu8822b::halt: parar de verdad el programa del chip antes de tocar sus registros (por ahora, solo
#              la radio del navegador; test/web_halt_test.cpp)
#   diag       solo la radio del navegador (web/radio): por stderr, al empezar cada tramo del flujo, los registros de los
#              que depende que el ADC escriba, y al acabar, cuantos bancos llegaron sin reescribir y unas muestras
#
#   osdwidth   fpvDROID, no kepyur (native/dsp/channel_filter.h): con ruido, su filtro de canal queda en 7 MHz y se
#              come lo blanco: las cifras del OSD se leen mal (un 29 parece un 25). Algo mas ancho. Medido sobre
#              una grabacion de R4 con ruido anadido, OSD perdido: a 12 dB, del 15 al 1,6 %; a 8 dB, del 36 al 12 %.
#              A cambio engancha algo menos con senal muy debil: a 8 dB, del 80 al 74 % del tiempo; a 6, del 54 al 44
#
# Ya no esta "soft" (soft_deadline): desde kepyur 2c27910, wifi-sdr 7619def entrega los bancos tarde y los que pierden
# su ultimo paquete en todo flujo continuo a 40 MS/s del 8822B (StreamCfg::late_ok_us, lapped_ok; RxStatus::late_banks,
# missing_packets).
#
# La radio ya no se parchea: es propia (src/radio) y native/radio de kepyur no se compila.
#
# Uso desde CMake:  include(cmake/kepyur_patches.cmake) y kp_patch_files(<origen> <destino> <conjuntos...>)
# Uso suelto (p.ej. probar un conjunto sobre un clon de kepyur, en el sitio):
#   cmake -DKP_SRC=<kepyur> -DKP_DST=<kepyur> -DKP_SETS=rxdma -P cmake/kepyur_patches.cmake

set(_KP_PATCH_FILES "")

# funcion (no macro: una macro sustituye los argumentos como texto y romperia comillas y barras del C++)
function(_kp_change set file anchor new)
  set(i ${_kp_n})
  set(_KP_ANCHOR_${set}_${file}_${i} "${anchor}" PARENT_SCOPE)
  set(_KP_NEW_${set}_${file}_${i} "${new}" PARENT_SCOPE)
  set(files ${_KP_PATCH_FILES} "${file}")
  set(_KP_PATCH_FILES "${files}" PARENT_SCOPE)
  set(idx ${_KP_IDX_${set}_${file}} ${i})
  set(_KP_IDX_${set}_${file} "${idx}" PARENT_SCOPE)
  math(EXPR i "${i} + 1")
  set(_kp_n ${i} PARENT_SCOPE)
endfunction()
set(_kp_n 0)

# ---- rxdma -------------------------------------------------------------------------------------------------
# En algunos controladores USB 3 (aqui AMD 1022:43D5 en Windows; wifi-sdr lo vio en Linux con 1022:15b9) el
# camino RX DMA -> bulk-IN del 8822B se atasca: la peticion C2H queda colgada (r294 BIT16) y cada reinicio del
# flujo pierde su primer paquete, hasta que wifi-sdr se rinde ("stream keeps failing") y la app reabria el
# adaptador (~10 s). Medido con test/wedge_test.cpp: 3 de 3 atascos vuelven con este ciclo de REG_CR (~10 ms);
# 0x294 = 0, clear_halt del endpoint o reintentar sin mas, no. Desde kepyur 01109ba wifi-sdr tambien reabre el
# adaptador tras el 2.o y el 4.o fallo seguido (una puesta en marcha entera); esto va antes, en cada fallo por tiempo.
# Desde kepyur 8eeb161 (wifi-sdr 6b70d22, snokvist/wifi-sdr#26) el propio flujo apaga y enciende RXDMA_EN cuando, al
# arrancar, no llega el primer paquete: eso cubre el mismo atasco despues del reinicio. Esto se queda (sin probar
# quitarlo): lo hace antes de reiniciar y es lo medido aqui. Hacerlo dos veces no molesta (el ciclo es el mismo).
_kp_change(rxdma third_party/wifi-sdr/src/receiver.cpp
  [=[    std::string why = "stream fault (restarting): " + ss.error;
]=]
  [=[    // [FPV-PitScope, added at build time] 8822B on some USB 3 host controllers: the RX DMA ->
    // bulk-IN path locks up (C2H request stuck, r294 BIT16) and every restart then misses its first packet.
    // Turning the RX DMA off and on in REG_CR recovers it in ~10 ms (measured: 3 of 3 lock-ups on Windows,
    // AMD 1022:43D5), where otherwise only a full re-init did. Only after a timeout: the stream is stopped.
    if (!_caps.cu && ss.error.find("no packet within timeout") != std::string::npos && _s->reg().alive()) {
      try {
        const uint16_t cr = _s->reg().r16(0x0100);
        _s->reg().w16(0x0100, static_cast<uint16_t>(cr & ~0x000Au)); // HCI_RXDMA_EN | RXDMA_EN
        std::this_thread::sleep_for(std::chrono::milliseconds(2));
        _s->reg().w16(0x0100, cr);
        ss.error += " [rx dma reset]"; // in last_fault: the app's log shows it was done
      } catch (const std::exception &) {
      }
    }
    std::string why = "stream fault (restarting): " + ss.error;
]=])

# ---- gapped ------------------------------------------------------------------------------------------------
# El analizador resintoniza cada ~15 ms y en continuo el firmware del 8812BU termina bancos tarde ("deadline:
# bank N ended X us after due"): unos 3.5 reinicios del flujo por segundo frente a ~1.2 escaneando (medido). A
# huecos no hay plazo que cumplir (wifi-sdr no comprueba el deadline). RxSettings::allow_gapped ya existia
# (velocidades que el enlace no da en continuo); aqui ademas fuerza los huecos a cualquier velocidad.
_kp_change(gapped third_party/wifi-sdr/src/receiver.cpp
  [=[c.gapped = cur.rate_sel < ]=]
  [=[c.gapped = /* [FPV-PitScope, added at build time] at any rate (channel survey) */ cur.allow_gapped ||
             cur.rate_sel < ]=])
# Con ganancia fija, set() no reinicia el flujo si solo cambia la ganancia: la aplica el flujo en marcha, pero solo
# el continuo (stream88xx.cpp). wifi-sdr sabe si lo es por la velocidad, y aqui hay huecos a cualquiera: sin esto,
# con ganancia manual el paso que el analizador repite sin huecos (misma frecuencia) se quedaba a huecos. Como la
# tupla de set() lleva 0 en continuo y el IGI (nunca 0) a huecos, pasar de uno a otro tambien reinicia el flujo.
_kp_change(gapped third_party/wifi-sdr/src/receiver.h
  [=[    return !_caps.cu && !x.agc && x.rate_sel >= _caps.min_rate_sel && !sweeping;
]=]
  [=[    return !_caps.cu && !x.agc && x.rate_sel >= _caps.min_rate_sel && !sweeping &&
           !x.allow_gapped; // [FPV-PitScope, added at build time] gapped runs do not follow it
]=])

# ---- linksys -----------------------------------------------------------------------------------------------
# kUsbAliases es la unica lista de IDs USB de wifi-sdr (session.cpp, usbmode.cpp y src/usb3_switch.cpp la usan): el
# chip lo distingue devourer por registro, asi que basta con anadir el ID. 13b1:0045 = Linksys WUSB6300 V2
# (RTL8812BU; la V1, 13b1:003f, es un RTL8812AU y no vale). Es un .h: ver en CMakeLists.txt como se compila.
_kp_change(linksys third_party/wifi-sdr/src/session.h
  [=[inline constexpr UsbAlias kUsbAliases[] = {
]=]
  [=[inline constexpr UsbAlias kUsbAliases[] = {
    {0x13b1, 0x0045, kPid8812bu}, // [FPV-PitScope, added at build time] Linksys WUSB6300 V2
]=])

# ---- simgap ------------------------------------------------------------------------------------------------
# El analizador toma otra vez sin huecos (misma frecuencia) el paso con una joroba; los bancos de antes del cambio que
# aun esperan en la cola se reconocen por venir "a huecos" (BankMeta::gapped, fpv::Radio::capture). sim_receiver no los
# marcaba: la comprobacion empezaba con ellos y el reinicio que pedia el propio cambio contaba como uno del paso (uno
# por paso tomado otra vez en radio_sim; con kStepRestarts el paso se salta). scripts/radio-sim-test.sh lo comprueba.
_kp_change(simgap native/tools/sim_receiver.cpp
  [=[      m.shift_hz = s.freq - m.centre_hz;
]=]
  [=[      m.shift_hz = s.freq - m.centre_hz;
      m.gapped = s.allow_gapped;  // [FPV-PitScope, added at build time] as the 8812BU with "gapped"
]=])

# ---- simstate -----------------------------------------------------------------------------------------------
_kp_change(simstate native/tools/sim_receiver.cpp
  [=[void Receiver::set_state(RxState s, const std::string &err) {
]=]
  [=[void Receiver::set_state(RxState s, const std::string &err, RxGaveUp) { // [FPV-PitScope, added at build time]
]=])

# ---- halt --------------------------------------------------------------------------------------------------
# Con su programa en marcha, el chip ejecuta casi todas las escrituras con el dato de la ultima lectura (medido por
# wifi-sdr, FINDINGS "Gain changes while streaming": 4 de cada 5). halt() lee el registro 3 y lo escribe con un bit
# menos: se queda como estaba, el programa sigue y los registros que se devuelven despues reciben basura. Visto con el
# adaptador en Chrome en Windows (2026-12-24), tras el analizador: REG_CR 06ff -> 0101 y 0x808 2e028233 -> 0000ff33 (OFDM
# apagado: el ADC deja de escribir y todos los bancos repiten lo mismo). Lo que falla es esto y no las lecturas que
# Chrome no corta, pero sin cortarlas el programa sigue enviando mientras se devuelven los registros.
# Como con la ganancia en marcha (stream88xx.cpp, kIgiTabReg): leer antes un byte que ya valga lo que se va a escribir.
_kp_change(halt third_party/wifi-sdr/src/cpu88xx.cpp
  [=[  _r.m8(0x0003, 0x04, 0x00); // SYS_FUNC_EN+1 [2]: CPU enable
]=]
  [=[  // [FPV-PitScope, added at build time] SYS_FUNC_EN+1 [2]: CPU enable. While its program runs the chip executes most
  // writes with the data of the last control-IN transfer: the byte is read first from the live-gain table (byte i = i
  // at 0x8800, stream88xx.cpp), so it lands either way, and the register is read back.
  constexpr int kHaltTries = 20;
  for (int i = 0;; i++) {
    const uint8_t on = _r.r8(0x0003);
    const uint8_t off = static_cast<uint8_t>(on & ~0x04);
    if (on == off)
      break;
    if (i == kHaltTries)
      throw std::runtime_error("the chip's CPU does not halt");
    // the plain write first (a program that is not the streamer has no table); then only with the byte in place
    if (i == 0 || _r.r8(static_cast<uint16_t>(0x8800 + off)) == off)
      _r.w8(0x0003, off);
  }
]=])

# ---- diag --------------------------------------------------------------------------------------------------
# Visto con el adaptador en Chrome (2026-12-24): los bancos llegan bien formados, pero todos los pasos del analizador
# dan el mismo espectro. O el ADC no escribe (wifi-sdr lo sabe, StreamStats::stale, y no lo cuenta fuera), o escribe sin
# radio delante. Las lecturas van antes de arrancar el programa del chip: despues estorbarian al flujo.
_kp_change(diag third_party/wifi-sdr/src/stream88xx.cpp
  [=[    rd.start();
    st.depth =]=]
  [=[    // [FPV-PitScope, added at build time] what the ADC writer and the front end depend on
    std::fprintf(stderr, "diag: start cr %04x rcr %08x 808 %08x 838 %08x 95c %08x c50 %02x e50 %02x cbc %08x gapped %d\n",
                 r.r16(0x0100), r.r32(0x0608), r.r32(0x0808), r.r32(0x0838), r.r32(0x095C), r.r8(0x0C50),
                 r.r8(0x0E50), r.r32(0x0CBC), _c.gapped ? 1 : 0);
    rd.start();
    st.depth =]=])
_kp_change(diag third_party/wifi-sdr/src/stream88xx.cpp
  [=[  st.wall_s = std::chrono::duration<double>(clk::now() - t0).count();
]=]
  [=[  st.wall_s = std::chrono::duration<double>(clk::now() - t0).count();
  { // [FPV-PitScope, added at build time] stale: banks the ADC had not rewritten; then samples of the last one
    std::string s;
    char w[20];
    for (size_t i = 0; i < 4; i++) {
      std::snprintf(w, sizeof w, " %016llx", *reinterpret_cast<const unsigned long long *>(bank.data() + 8192 + 8 * i));
      s += w;
    }
    std::fprintf(stderr, "diag: end banks %llu stale %llu strays %llu, samples%s\n",
                 static_cast<unsigned long long>(st.banks), static_cast<unsigned long long>(st.stale),
                 static_cast<unsigned long long>(st.strays), s.c_str());
  }
]=])

list(REMOVE_DUPLICATES _KP_PATCH_FILES)

# kp_patch_files(src dst sets...): escribe en dst cada fichero tocado por esos conjuntos (solo si cambia, para no
# recompilar de mas) y deja en KP_PATCHED_FILES la lista de rutas relativas escritas.
function(kp_patch_files src dst)
  set(sets ${ARGN})
  set(written "")
  foreach(f IN LISTS _KP_PATCH_FILES)
    set(touched FALSE)
    foreach(s IN LISTS sets)
      if(DEFINED _KP_IDX_${s}_${f})
        set(touched TRUE)
      endif()
    endforeach()
    if(NOT touched)
      continue()
    endif()
    file(READ "${src}/${f}" txt)
    string(REPLACE "\r\n" "\n" txt "${txt}")
    foreach(s IN LISTS sets)
      foreach(i IN LISTS _KP_IDX_${s}_${f})
        set(a "${_KP_ANCHOR_${s}_${f}_${i}}")
        string(FIND "${txt}" "${a}" p1)
        string(FIND "${txt}" "${a}" p2 REVERSE)
        if(p1 LESS 0 OR NOT p1 EQUAL p2)
          message(FATAL_ERROR "Ha cambiado ${f} en ${src}: el anclaje del cambio '${s}' no aparece una sola vez "
                              "(cmake/kepyur_patches.cmake). Anclaje:\n${a}")
        endif()
        string(REPLACE "${a}" "${_KP_NEW_${s}_${f}_${i}}" txt "${txt}")
      endforeach()
    endforeach()
    set(out "${dst}/${f}")
    if(EXISTS "${out}")
      file(READ "${out}" old)
      string(REPLACE "\r\n" "\n" old "${old}")
    else()
      set(old "")
    endif()
    if(NOT old STREQUAL txt)
      file(WRITE "${out}" "${txt}")
    endif()
    list(APPEND written "${f}")
  endforeach()
  set(KP_PATCHED_FILES "${written}" PARENT_SCOPE)
endfunction()

_kp_change(osdwidth native/dsp/channel_filter.h
  "kDepths = 6, kMinMhz = 7, kMaxMhz = 13;"
  "kDepths = 7, kMinMhz = 7, kMaxMhz = 15;")

if(CMAKE_SCRIPT_MODE_FILE AND KP_SRC AND KP_DST AND KP_SETS)
  string(REPLACE "," ";" _sets "${KP_SETS}")
  kp_patch_files("${KP_SRC}" "${KP_DST}" ${_sets})
  message(STATUS "aplicado ${KP_SETS}: ${KP_PATCHED_FILES}")
endif()

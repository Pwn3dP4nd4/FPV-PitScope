# Cambios a kepyur que se aplican al compilar, sobre copias en la carpeta de compilacion: el submodulo
# third_party/kepyur no se modifica nunca y scripts/update-deps.sh lo sigue actualizando sin conflictos.
# Cada cambio es "texto de anclaje -> texto nuevo" (sin \r). Si upstream cambia un anclaje, la configuracion
# falla diciendo cual: revisar aqui. Cuando upstream incorpore un conjunto, se borra de esta lista.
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
#   soft       wifi-sdr: RxSettings::soft_deadline, de gilankpam/wifi-sdr PR 1 (BojanJ, sin fusionar): un banco que
#              acaba tarde o cuyo cierre llega antes que sus datos se entrega (marcado tarde / danado) en lugar de
#              reiniciar el flujo. Para ver HDZero a 40 MS/s en Windows (src/radio/hdz_watch.h)
#   hdzdc      decodificador HDZero (native/dsp/hdz/frontend.cpp): quitar la DC tambien con una antena; si no, en los
#              canales de la rejilla de 5 MHz del chip (R2, R7) no engancha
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
  [=[    RxState next = RxState::Starting;
    std::string why = "stream fault (restarting): " + ss.error;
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
    RxState next = RxState::Starting;
    std::string why = "stream fault (restarting): " + ss.error;
]=])

# ---- gapped ------------------------------------------------------------------------------------------------
# El analizador resintoniza cada ~15 ms y en continuo el firmware del 8812BU termina bancos tarde ("deadline:
# bank N ended X us after due"): unos 3.5 reinicios del flujo por segundo frente a ~1.2 escaneando (medido). A
# huecos no hay plazo que cumplir (wifi-sdr no comprueba el deadline). RxSettings::allow_gapped ya existia
# (velocidades que el enlace no da en continuo); aqui ademas fuerza los huecos a cualquier velocidad.
_kp_change(gapped third_party/wifi-sdr/src/receiver.cpp
  [=[    c.gapped = cur.rate_sel < _caps.min_rate_sel;
]=]
  [=[    // [FPV-PitScope, added at build time] allow_gapped: gapped at any rate (channel survey)
    c.gapped = cur.rate_sel < _caps.min_rate_sel || cur.allow_gapped;
]=])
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

# ---- soft ---------------------------------------------------------------------------------------------------
# A 40 MS/s, en Windows, el chip termina algunos bancos tarde ("deadline", 186-491 us frente a 184,8) o manda el cierre
# de un banco (168 bytes) cuando aun faltan datos ("framing"). Cada uno reiniciaba el flujo (~150 ms sin muestras).
# MEDIDO (2026-12-02, 8812BU en el controlador 43D5, 20 s por prueba): sin esto, 3,0 y 3,2 % de los bancos y 66
# reinicios; con esto, 99,2-99,3 % y 0 reinicios (32-45 bancos tarde y 8-12 danados). Con HDZero, las imagenes
# danadas coinciden con esos bancos (docs: README, HDZero). Despues de 64 bancos malos seguidos falla como antes.
# soft_deadline entra en la comparacion de hw de set(): cambiarlo reinicia el flujo (pasar de analogico a HDZero en la
# misma frecuencia, si no, no lo aplicaria).
_kp_change(soft third_party/wifi-sdr/src/stream88xx.h
  [=[  const std::atomic<int> *live_igi = nullptr;
]=]
  [=[  const std::atomic<int> *live_igi = nullptr;
  // [FPV-PitScope, added at build time] deliver a bank that ships late, or whose data packets the chip cut
  // short (missing chunks zeroed), instead of faulting; fault after kMaxLateRun such banks in a row
  bool soft_deadline = false;
]=])
_kp_change(soft third_party/wifi-sdr/src/stream88xx.h
  [=[  bool pattern_bad = false; // synthetic: payload differs from the fill pattern
]=]
  [=[  bool pattern_bad = false; // synthetic: payload differs from the fill pattern
  bool late = false;       // [FPV-PitScope] soft_deadline: shipped past the deadline
  bool damaged = false;    // [FPV-PitScope] soft_deadline: data packets lost, missing chunks zeroed
]=])
_kp_change(soft third_party/wifi-sdr/src/stream88xx.cpp
  [=[constexpr unsigned kStartRetries = 2;
]=]
  [=[constexpr unsigned kStartRetries = 2;
constexpr unsigned kMaxLateRun = 64; // [FPV-PitScope] soft_deadline: ~13 ms of bad banks at 40 MS/s
]=])
_kp_change(soft third_party/wifi-sdr/src/stream88xx.cpp
  [=[    for (uint32_t seq = 0;; seq++) {
]=]
  [=[    unsigned late_run = 0; // [FPV-PitScope] soft_deadline: late / damaged banks in a row
    for (uint32_t seq = 0;; seq++) {
]=])
_kp_change(soft third_party/wifi-sdr/src/stream88xx.cpp
  [=[        const bool trailer = part == 4;
]=]
  [=[        if (part < 4 && _c.soft_deadline && static_cast<size_t>(d.len) == 24 + kTrailerPayload &&
            std::memcmp(d.data, trl_desc, 12) == 0) {
          // [FPV-PitScope] the trailer came while data was still due: the chip cut data packets short
          // (they arrived as strays). It still closes this bank (its seq is checked below): zero what is missing.
          for (int k = part; k < 4; k++)
            std::memset(bank.data() + chunk_off(k), 0, kChunk);
          bi.damaged = true;
          part = 4;
        }
        const bool trailer = part == 4;
]=])
_kp_change(soft third_party/wifi-sdr/src/stream88xx.cpp
  [=[          if (!_c.gapped && bi.end_us * 5 > budget5) // gapped: the LA is stopped while a bank ships
            throw std::runtime_error("deadline: bank " + std::to_string(seq) + " ended " +
                                     std::to_string(bi.end_us) + " us after due");
]=]
  [=[          if (bi.damaged && ++late_run > kMaxLateRun)
            throw std::runtime_error("framing: " + std::to_string(late_run) + " damaged/late banks in a row");
          if (!_c.gapped && bi.end_us * 5 > budget5) { // gapped: the LA is stopped while a bank ships
            if (!_c.soft_deadline || (!bi.damaged && ++late_run > kMaxLateRun))
              throw std::runtime_error("deadline: bank " + std::to_string(seq) + " ended " +
                                       std::to_string(bi.end_us) + " us after due");
            bi.late = true; // [FPV-PitScope] soft_deadline
          } else if (!bi.damaged) {
            late_run = 0;
          }
]=])
_kp_change(soft third_party/wifi-sdr/src/receiver.h
  [=[  int depth = 0;        // bulk-IN]=]
  [=[  bool soft_deadline = false; // [FPV-PitScope, added at build time] StreamCfg::soft_deadline
  int depth = 0;        // bulk-IN]=])
_kp_change(soft third_party/wifi-sdr/src/receiver.h
  [=[  uint64_t banks = 0, restarts = 0;
]=]
  [=[  uint64_t banks = 0, restarts = 0;
  uint64_t late_banks = 0, damaged_banks = 0; // [FPV-PitScope] delivered by soft_deadline
]=])
_kp_change(soft third_party/wifi-sdr/src/receiver.cpp
  [=[                             x.agc || live_gain(x, !_sweep.empty()) ? 0 : igi_for(x.gain_db, _caps.cu),
                             x.depth);]=]
  [=[                             x.agc || live_gain(x, !_sweep.empty()) ? 0 : igi_for(x.gain_db, _caps.cu),
                             x.depth, x.soft_deadline); // [FPV-PitScope] soft_deadline: a new run]=])
_kp_change(soft third_party/wifi-sdr/src/receiver.cpp
  [=[    c.live_igi = live_gain(cur, step >= 0) ? &_live_igi : nullptr;
]=]
  [=[    c.live_igi = live_gain(cur, step >= 0) ? &_live_igi : nullptr;
    c.soft_deadline = cur.soft_deadline; // [FPV-PitScope, added at build time]
]=])
_kp_change(soft third_party/wifi-sdr/src/receiver.cpp
  [=[        _st.banks++;
]=]
  [=[        _st.banks++;
        _st.late_banks += bi.late;       // [FPV-PitScope] soft_deadline
        _st.damaged_banks += bi.damaged;
]=])

# ---- hdzdc -------------------------------------------------------------------------------------------------
# El 8812BU solo sintoniza en saltos de 5 MHz: en R2 (5695) y R7 (5880) su DC cae en el centro vacio del HDZero.
# kepyur la quita (Resampler::remove_dc) solo con dos antenas: en su T4U la A tenia ~2,4 de DC. Medido (2026-12-03,
# antena A del 8812BU): DC 10,4 frente a 229 de rms en R2 (no depende de la ganancia); el decodificador no daba ninguna
# imagen (EVM -7 dB). Quitandola, 128 imagenes en 3 s de esa misma toma; en R1 nada cambia (EVM -24,5 -> -24,7 dB).
# Cuesta ~6 % de un remuestreador (README de kepyur hdz, "Two antennas"). test/hdz_watch_test.cpp: "en la rejilla".
_kp_change(hdzdc native/dsp/hdz/frontend.cpp
  [=[  if (ants_ == 2) rs_.remove_dc(), rs_b_.remove_dc();  // (push only: push_resampled's caller has its own resamplers)
]=]
  [=[  // [FPV-PitScope, added at build time] the DC out of antenna A too: one antenna on a 5 MHz grid channel
  rs_.remove_dc();  // (push only: push_resampled's caller has its own resamplers)
  if (ants_ == 2) rs_b_.remove_dc();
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
          message(FATAL_ERROR "kepyur ha cambiado ${f}: el anclaje del cambio '${s}' no aparece una sola vez "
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

if(CMAKE_SCRIPT_MODE_FILE AND KP_SRC AND KP_DST AND KP_SETS)
  string(REPLACE "," ";" _sets "${KP_SETS}")
  kp_patch_files("${KP_SRC}" "${KP_DST}" ${_sets})
  message(STATUS "aplicado ${KP_SETS}: ${KP_PATCHED_FILES}")
endif()

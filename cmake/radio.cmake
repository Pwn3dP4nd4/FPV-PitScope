# La radio propia (fpv::Radio: wifi-sdr y devourer de kepyur, decodificadores de fpvDROID) y sus pruebas sin
# adaptador. La incluyen la app (CMakeLists.txt) y la radio para el navegador (web/radio/CMakeLists.txt): por eso las
# rutas van desde FPV_ROOT. Quien la incluye decide KP_WITH_RADIO.
get_filename_component(FPV_ROOT "${CMAKE_CURRENT_LIST_DIR}/.." ABSOLUTE)

# ---- upstream kepyur (git submodule third_party/kepyur, sin modificar) -----------------------------------------
# De kepyur se usan wifi-sdr + devourer (sus submodulos) y su receptor simulado; los decodificadores, de fpvDROID.
# La radio (src/radio, fpv::Radio) es propia: deriva de native/radio de kepyur.
set(KEPYUR_DIR "${FPV_ROOT}/third_party/kepyur" CACHE PATH "Arbol de kepyur (submodulo)")
# Donde esta third_party/wifi-sdr: el que fija kepyur o, en la radio del navegador, uno mas nuevo (web/radio)
if(NOT WSDR_BASE)
  set(WSDR_BASE "${KEPYUR_DIR}")
endif()
if(NOT EXISTS "${KEPYUR_DIR}/native/CMakeLists.txt")
  message(FATAL_ERROR "Falta ${KEPYUR_DIR}. Ejecuta: scripts/update-deps.sh --init")
endif()

if(KP_WITH_RADIO)
  if(NOT EXISTS "${WSDR_BASE}/third_party/wifi-sdr/external/devourer/CMakeLists.txt")
    message(FATAL_ERROR "Faltan los submodulos de kepyur (wifi-sdr/devourer). Ejecuta: scripts/update-deps.sh --init")
  endif()
  # binutils mipsel para el firmware on-chip de wifi-sdr. KEPYUR_MIPS_PREFIX (entorno o -D) = ".../mipsel-linux-gnu-"
  if(NOT KEPYUR_MIPS_PREFIX AND DEFINED ENV{KEPYUR_MIPS_PREFIX})
    set(KEPYUR_MIPS_PREFIX "$ENV{KEPYUR_MIPS_PREFIX}")
  endif()
  if(NOT KEPYUR_MIPS_PREFIX AND EXISTS "${FPV_ROOT}/tools/mipsel-binutils/bin")
    set(KEPYUR_MIPS_PREFIX "${FPV_ROOT}/tools/mipsel-binutils/bin/mipsel-linux-gnu-")
  endif()
  if(KEPYUR_MIPS_PREFIX)
    # la extension de este equipo, no la del destino (con Emscripten, CMAKE_EXECUTABLE_SUFFIX es .js)
    set(_exe "")
    if(CMAKE_HOST_WIN32)
      set(_exe .exe)
    endif()
    set(MIPS_AS "${KEPYUR_MIPS_PREFIX}as${_exe}" CACHE FILEPATH "")
    set(MIPS_LD "${KEPYUR_MIPS_PREFIX}ld${_exe}" CACHE FILEPATH "")
    set(MIPS_OBJCOPY "${KEPYUR_MIPS_PREFIX}objcopy${_exe}" CACHE FILEPATH "")
  endif()
  find_program(MIPS_AS mipsel-linux-gnu-as)
  if(NOT MIPS_AS)
    message(FATAL_ERROR "No encuentro mipsel-linux-gnu-as. Ejecuta scripts/get-mips-binutils.sh "
                        "(Linux: sudo apt install binutils-mipsel-linux-gnu) o compila con -DKP_WITH_RADIO=OFF.")
  endif()
  # wifi-sdr (via devourer) usa pkg-config para libusb-1.0; xxd para los arrays de firmware.
  find_program(XXD xxd)
  if(NOT XXD)
    message(FATAL_ERROR "Falta xxd (Debian: apt install xxd; MSYS2: pacman -S vim)")
  endif()
endif()

# De kepyur solo se usa su wifi-sdr: se anade directamente, sin native/ (desde kepyur 8f5d4e4, native/ parchea su propio
# fpvDROID con `patch`, que MSYS2 no trae, y pide zlib para su DVR, que Emscripten no encuentra; nada de eso se enlaza).
# EXCLUDE_FROM_ALL: solo se compila lo que enlaza la GUI.
if(KP_WITH_RADIO OR NOT WSDR_BASE STREQUAL KEPYUR_DIR)
  add_subdirectory("${WSDR_BASE}/third_party/wifi-sdr" wifi-sdr EXCLUDE_FROM_ALL)
endif()

# ---- cambios a kepyur aplicados al compilar (cmake/kepyur_patches.cmake) ---------------------------------------
# Copias en el build con los cambios: el submodulo no se toca.
#   rxdma: desatascar el RX DMA del 8822B al reiniciar el flujo (wifi-sdr receiver.cpp)
#   gapped: allow_gapped captura a huecos a cualquier velocidad, para el analizador (wifi-sdr receiver.cpp y .h)
#   scanstep, hop: el cambio de frecuencia rapido entre pasos del escaneo (wifi-sdr receiver, session y stream88xx)
#   linksys: el Linksys WUSB6300 V2 (13b1:0045) en la lista de adaptadores de wifi-sdr (session.h, kUsbAliases)
include(${FPV_ROOT}/cmake/kepyur_patches.cmake)
set(_kp_out "${CMAKE_BINARY_DIR}/kepyur_patched")
if(KP_WITH_RADIO)
  # hop: solo en un wifi-sdr que aun no lo traiga (el del escritorio; el de web/radio, si)
  file(STRINGS "${WSDR_BASE}/third_party/wifi-sdr/src/session.h" _ws_hop REGEX "void hop\\(")
  set(_ws_sets rxdma gapped linksys scanstep)
  if(NOT _ws_hop)
    list(APPEND _ws_sets hop)
  endif()
  kp_patch_files("${WSDR_BASE}" "${_kp_out}" ${_ws_sets} ${KP_EXTRA_PATCHES})
endif()
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${FPV_ROOT}/cmake/kepyur_patches.cmake")
if(TARGET wsdrcore)
  # Los .h parcheados llevan codigo inline: todo lo que los incluye tiene que ver el mismo. Un #include "x.h" mira
  # antes la carpeta del fichero que lo incluye (tambien si es otro .h), asi que wifi-sdr se compila entero desde una
  # copia de src con los parcheados dentro, sin depender de que fichero incluye a cual. Fuera de wifi-sdr, la copia
  # se ve por el include BEFORE.
  set(_ws_src "${WSDR_BASE}/third_party/wifi-sdr/src")
  set(_ws_out "${_kp_out}/third_party/wifi-sdr/src")
  file(GLOB _ws_files CONFIGURE_DEPENDS RELATIVE "${WSDR_BASE}" "${_ws_src}/*.cpp" "${_ws_src}/*.h")
  list(REMOVE_ITEM _ws_files ${KP_PATCHED_FILES})
  foreach(_f IN LISTS _ws_files)
    configure_file("${WSDR_BASE}/${_f}" "${_kp_out}/${_f}" COPYONLY)
  endforeach()
  # fuera las de ficheros que wifi-sdr ya no tiene: un .h viejo se encontraria antes que el nuevo
  file(GLOB _ws_stale RELATIVE "${_kp_out}" "${_ws_out}/*.cpp" "${_ws_out}/*.h")
  list(REMOVE_ITEM _ws_stale ${_ws_files} ${KP_PATCHED_FILES})
  foreach(_f IN LISTS _ws_stale)
    file(REMOVE "${_kp_out}/${_f}")
  endforeach()
  get_target_property(_src wsdrcore SOURCES)
  list(TRANSFORM _src REPLACE "^(.*/)?src/([^/]+\\.cpp)$" "${_ws_out}/\\2")
  # sus grabaciones (recording.cpp, desde wifi-sdr 3cb238e) solo compilan en Linux (fsync, O_DIRECTORY,
  # sync_file_range...) y solo las usan sus herramientas: la app graba por su cuenta (fpv::Radio::record)
  list(FILTER _src EXCLUDE REGEX "/recording\\.cpp$")
  set_property(TARGET wsdrcore PROPERTY SOURCES ${_src})
  target_include_directories(wsdrcore BEFORE PUBLIC "${_ws_out}")
  list(TRANSFORM KP_PATCHED_FILES PREPEND "${WSDR_BASE}/" OUTPUT_VARIABLE _ws_patched)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${_ws_patched})
endif()

# ---- decodificadores de video: fpvDROID (git submodule third_party/fpvdroid, sin modificar) ---------------------
# github.com/Auburn/fpvDROID (GPL-2.0), derivado de kepyur: native/dsp es su decodificador analogico y HDZero. De
# fpvDROID solo se compila eso, con el dibujo del OSD (native/dsp/hdz/osd_draw); sus submodulos no hacen falta. Sustituye a
# native/dsp de kepyur, del que solo queda wifi-sdr: definen los mismos simbolos (kp::, hdz::), no enlazar los dos.
set(FPVDROID_DIR "${FPV_ROOT}/third_party/fpvdroid" CACHE PATH "Arbol de fpvDROID (submodulo)")
if(NOT EXISTS "${FPVDROID_DIR}/native/dsp/video.cpp")
  message(FATAL_ERROR "Falta ${FPVDROID_DIR}. Ejecuta: scripts/update-deps.sh --init")
endif()
# Se compila una copia, con el cambio "osdwidth" (cmake/kepyur_patches.cmake): es una cabecera, y las demas la
# buscan antes en su propia carpeta
set(_dsp_out "${CMAKE_BINARY_DIR}/fpvdroid")
kp_patch_files("${FPVDROID_DIR}" "${_dsp_out}" osdwidth)
set(_dsp_patched ${KP_PATCHED_FILES})
file(GLOB _dsp_files CONFIGURE_DEPENDS RELATIVE "${FPVDROID_DIR}" "${FPVDROID_DIR}/native/dsp/*.cpp"
     "${FPVDROID_DIR}/native/dsp/*.h" "${FPVDROID_DIR}/native/dsp/hdz/*.cpp" "${FPVDROID_DIR}/native/dsp/hdz/*.h")
set(_dsp_src "")
set(_hdz_src "")
foreach(_f IN LISTS _dsp_files)
  if(NOT _f IN_LIST _dsp_patched)
    configure_file("${FPVDROID_DIR}/${_f}" "${_dsp_out}/${_f}" COPYONLY)
  endif()
  if(_f MATCHES "/hdz/.*\\.cpp$")
    list(APPEND _hdz_src "${_dsp_out}/${_f}")
  elseif(_f MATCHES "\\.cpp$")
    list(APPEND _dsp_src "${_dsp_out}/${_f}")
  endif()
endforeach()
add_library(fpv_dsp STATIC EXCLUDE_FROM_ALL ${_dsp_src})
target_include_directories(fpv_dsp PUBLIC "${_dsp_out}/native/dsp")
target_compile_options(fpv_dsp PRIVATE -O3 -ffast-math -Wall -Wextra)  # como las compila fpvDROID
# (el dibujo del OSD, osd_draw, esta en native/dsp/hdz desde fpvDROID 84bc675: entra con el resto de hdz/)
add_library(fpv_hdz_dsp STATIC EXCLUDE_FROM_ALL ${_hdz_src})
target_include_directories(fpv_hdz_dsp PUBLIC "${_dsp_out}/native/dsp/hdz")
target_link_libraries(fpv_hdz_dsp PUBLIC fpv_dsp)
target_compile_options(fpv_hdz_dsp PRIVATE -O3 -ffast-math -Wall -Wextra)

# ---- radio propia (src/radio): fpv::Radio sobre wsdr::Receiver, con el DSP de fpvDROID --------------------------
# Deriva de native/radio de kepyur; lleva como codigo normal lo que antes eran parches: plan de escaneo, peine,
# senales digitales (src/kp_ext) y huecos en la grabacion de IQ. native/radio de kepyur ya no se compila.
if(KP_WITH_RADIO)
  # HDZero: src/radio/hdz_watch (decodificador de fpvDROID, fpv_hdz_dsp) y su ganancia (src/radio/hdz_gain, propia)
  set(_fpv_radio_src radio/radio.cpp radio/radio.h radio/survey.cpp radio/survey.h kp_ext/digital_scan.cpp
    kp_ext/digital_scan.h radio/hdz_watch.cpp radio/hdz_watch.h radio/hdz_gain.cpp radio/hdz_gain.h
    radio/boost_thread.cpp radio/boost_thread.h)
  list(TRANSFORM _fpv_radio_src PREPEND "${FPV_ROOT}/src/")
  add_library(fpv_radio STATIC ${_fpv_radio_src})
  target_include_directories(fpv_radio PUBLIC ${FPV_ROOT}/src/radio PRIVATE ${FPV_ROOT}/src/kp_ext)
  target_link_libraries(fpv_radio PUBLIC fpv_dsp fpv_hdz_dsp wsdrcore)
  target_compile_options(fpv_radio PRIVATE -O2 -Wall -Wextra)
  # radio_sim: fpv::Radio sin adaptador (KP_SIM_FILE=grabacion.cs16), como kp_sim de kepyur: sim_receiver.cpp
  # da todos los simbolos de wsdr::Receiver, asi que el receiver.o de wsdrcore no se enlaza.
  #   cmake --build build/msys2 --target radio_sim  ->  radio_sim --scan [--digital] (ver test/radio_sim.cpp)
  find_package(Threads REQUIRED)
  # simgap: sus bancos a huecos van marcados, como los del 8812BU (cmake/kepyur_patches.cmake)
  # simstate (lo pide web/radio, con un wifi-sdr mas nuevo): no si sim_receiver ya lleva el argumento (kepyur cfd63b2)
  file(STRINGS "${KEPYUR_DIR}/native/tools/sim_receiver.cpp" _sim_gaveup REGEX "RxGaveUp")
  set(_sim_sets ${KP_SIM_PATCHES})
  if(_sim_gaveup)
    list(REMOVE_ITEM _sim_sets simstate)
  endif()
  kp_patch_files("${KEPYUR_DIR}" "${_kp_out}" simgap ${_sim_sets})
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${KEPYUR_DIR}/native/tools/sim_receiver.cpp")
  add_executable(radio_sim EXCLUDE_FROM_ALL ${FPV_ROOT}/test/radio_sim.cpp ${FPV_ROOT}/src/scan_plan.cpp
    ${FPV_ROOT}/src/channel_advisor.cpp ${FPV_ROOT}/src/elrs_advisor.cpp
    ${_fpv_radio_src} "${_kp_out}/native/tools/sim_receiver.cpp")
  target_include_directories(radio_sim PRIVATE ${FPV_ROOT}/src ${FPV_ROOT}/src/radio ${FPV_ROOT}/src/kp_ext)
  target_link_libraries(radio_sim PRIVATE fpv_dsp fpv_hdz_dsp wsdrcore Threads::Threads)
  target_compile_options(radio_sim PRIVATE -O2 -Wall -Wextra)
  if(WIN32)
    target_link_options(radio_sim PRIVATE -static-libgcc -static-libstdc++)
  endif()
  # radio_stream_test: ordenes en el ultimo paso y reinicios en mitad de una captura, con su propio wsdr::Receiver
  # (tampoco se enlaza receiver.o). Lo lanza scripts/radio-sim-test.sh
  add_executable(radio_stream_test EXCLUDE_FROM_ALL ${FPV_ROOT}/test/radio_stream_test.cpp ${_fpv_radio_src})
  target_include_directories(radio_stream_test PRIVATE ${FPV_ROOT}/src/radio ${FPV_ROOT}/src/kp_ext)
  target_link_libraries(radio_stream_test PRIVATE fpv_dsp fpv_hdz_dsp wsdrcore Threads::Threads)
  target_compile_options(radio_stream_test PRIVATE -O2 -Wall -Wextra)
  if(WIN32)
    target_link_options(radio_stream_test PRIVATE -static-libgcc -static-libstdc++)
  endif()
  # scan_hop_test: el wsdr::Receiver de verdad, con sus cambios, y un Session y un Stream8822b de mentira. Lo lanza
  # scripts/radio-sim-test.sh
  add_executable(scan_hop_test EXCLUDE_FROM_ALL ${FPV_ROOT}/test/scan_hop_test.cpp)
  target_link_libraries(scan_hop_test PRIVATE wsdrcore Threads::Threads)
  target_compile_options(scan_hop_test PRIVATE -O2 -Wall -Wextra)
  if(WIN32)
    target_link_options(scan_hop_test PRIVATE -static-libgcc -static-libstdc++)
  endif()
endif()

# Detector de senales digitales con senales sinteticas (sin adaptador): cmake --build <dir> --target digital_scan_test
add_executable(digital_scan_test EXCLUDE_FROM_ALL ${FPV_ROOT}/test/digital_scan_test.cpp
  ${FPV_ROOT}/src/kp_ext/digital_scan.cpp)
target_include_directories(digital_scan_test PRIVATE ${FPV_ROOT}/src/kp_ext)
target_link_libraries(digital_scan_test PRIVATE fpv_dsp)
if(WIN32)
  target_link_options(digital_scan_test PRIVATE -static-libgcc -static-libstdc++)
endif()

# fpv::HdzWatch (src/radio/hdz_watch.h, decodificador HDZero de fpvDROID) sin adaptador, con su transmisor
# HDZero sintetico (native/tools/hdz_tx.h): no necesita wifi-sdr
find_package(Threads REQUIRED)
add_executable(hdz_watch_test EXCLUDE_FROM_ALL ${FPV_ROOT}/test/hdz_watch_test.cpp
  ${FPV_ROOT}/src/radio/hdz_watch.cpp ${FPV_ROOT}/src/radio/hdz_watch.h ${FPV_ROOT}/src/radio/boost_thread.cpp)
target_include_directories(hdz_watch_test PRIVATE ${FPV_ROOT}/src/radio "${FPVDROID_DIR}/native/tools")
target_link_libraries(hdz_watch_test PRIVATE fpv_hdz_dsp fpv_dsp Threads::Threads)
target_compile_options(hdz_watch_test PRIVATE -O2 -Wall -Wextra)

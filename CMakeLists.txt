cmake_minimum_required(VERSION 3.22)
project(FPV-PitScope VERSION 0.25.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
if(MSVC)
  message(FATAL_ERROR "kepyur/wifi-sdr/devourer usan extensiones GCC/Clang: en Windows compila con MSYS2 UCRT64 "
                      "(scripts/build.sh o scripts/build-windows.ps1), no con MSVC.")
endif()

find_package(Qt6 REQUIRED COMPONENTS Widgets)
if(NOT EMSCRIPTEN)
  # una sola copia de la app: la segunda le pide a la primera que se muestre (QLocalServer, src/instance_link.h).
  # Viene con Qt base (qt6-base-dev, qt6-base de MSYS2): nada que instalar aparte
  find_package(Qt6 REQUIRED COMPONENTS Network)
endif()
find_package(Qt6 QUIET COMPONENTS LinguistTools)  # traducciones (lupdate/lrelease)

option(KP_WITH_RADIO "Compilar el backend real (adaptador RTL8812BU por USB)" ON)
if(EMSCRIPTEN)
  # La version web (Qt for WebAssembly, scripts/build-wasm.sh), sin hilos: el ESP32-C5 por Web Serial y el adaptador
  # con la radio compilada aparte (web/radio), en un Worker
  set(KP_WITH_RADIO OFF CACHE BOOL "" FORCE)
endif()

# ---- la radio (cmake/radio.cmake; la comparte la radio para el navegador, web/radio) ---------------------------
include(cmake/radio.cmake)
if(KP_WITH_RADIO)
  # radio_live: lo mismo con el adaptador de verdad (p.ej. grabar IQ desde la consola)
  #   radio_live --watch 5658 --rate 1 --record 5 rec/hdzero --seconds 12
  add_executable(radio_live EXCLUDE_FROM_ALL test/radio_sim.cpp src/scan_plan.cpp src/channel_advisor.cpp
                 src/elrs_advisor.cpp src/usb3_switch.cpp)
  target_include_directories(radio_live PRIVATE src)
  target_compile_definitions(radio_live PRIVATE KP_LIVE_ADAPTER)  # pasa el adaptador a USB 3 antes de abrir
  target_link_libraries(radio_live PRIVATE fpv_radio Threads::Threads)
  target_compile_options(radio_live PRIVATE -O2 -Wall -Wextra)
  if(WIN32)
    target_sources(radio_live PRIVATE compat/win32/winusb_raw_io.cpp)
    target_link_libraries(radio_live PRIVATE winmm)
    target_link_options(radio_live PRIVATE -Wl,--wrap=libusb_submit_transfer -Wl,--wrap=libusb_close
                        -static-libgcc -static-libstdc++)
  endif()
endif()
if(WIN32)
  # GCC/MinGW comprueba printf con las reglas de msvcrt y avisa de %zu, que UCRT si soporta: falso positivo.
  foreach(t fpv_dsp fpv_radio radio_sim radio_stream_test radio_live)
    if(TARGET ${t})
      target_compile_options(${t} PRIVATE -Wno-format -Wno-format-extra-args)
    endif()
  endforeach()
endif()

# ---- GUI ----------------------------------------------------------------------------------------------------
# El barrido de los analizadores con la radio que toca (RTL8812BU o ESP32-C5) y el control para elegirla
set(KP_SURVEY_SRC src/survey_link.cpp src/survey_link.h src/receiver_picker.cpp src/receiver_picker.h
                  src/receivers.cpp src/receivers.h)
# La ventana del analizador de 5,8 GHz: ChannelAnalyzer va repartida en varios .cpp, y su grafica aparte
set(KP_ANALYZER_SRC src/channel_analyzer.cpp src/channel_analyzer.h src/channel_analyzer_build.cpp
  src/channel_analyzer_pins.cpp src/channel_analyzer_race.cpp src/analyzer_parts.h src/spectrum_view.cpp src/spectrum_view.h
  src/measurement.cpp src/measurement.h)
# (KP_GUI_SRC: la ventana sin main(); tambien la usa test/main_window_shot.cpp)
set(KP_GUI_SRC
  src/main_window.cpp src/main_window.h src/main_window_build.cpp src/main_window_media.cpp src/main_window_radios.cpp
  src/c5_firmware.h
  src/video_widget.cpp src/video_widget.h src/video_mosaic.cpp src/video_mosaic.h
  src/mosaic_layout.cpp src/mosaic_layout.h
  src/backend.h
  src/stub_backend.cpp src/stub_backend.h
  src/scan_plan.cpp src/scan_plan.h
  src/scan_channels_dialog.cpp src/scan_channels_dialog.h src/channel_picker.cpp src/channel_picker.h
  ${KP_ANALYZER_SRC} src/channel_advisor.cpp src/channel_advisor.h
  src/waterfall.cpp src/waterfall.h src/waterfall_view.cpp src/waterfall_view.h
  src/collapsible.cpp src/collapsible.h src/card.cpp src/card.h
  src/elrs_analyzer.cpp src/elrs_analyzer.h src/elrs_advisor.cpp src/elrs_advisor.h ${KP_SURVEY_SRC}
  src/wifi_scanner.cpp src/wifi_scanner.h src/wifi_names.cpp src/wifi_names.h src/wifi_labels.h
  src/race_monitor.cpp src/race_monitor.h src/race_history.cpp src/race_history.h src/analyzer_style.h
  src/race_evidence.cpp src/race_evidence.h src/race_record.cpp src/race_record.h
  src/heats.cpp src/heats.h src/heats_dialog.cpp src/heats_dialog.h src/pilot_log.cpp src/pilot_log.h
  src/pilot_history.cpp src/pilot_history.h src/rotorhazard.cpp src/rotorhazard.h
  src/race_report.cpp src/race_report.h src/race_chart.cpp src/race_chart.h src/paper.cpp src/paper.h
  src/channel_names.cpp src/channel_names.h src/pinned_channels.cpp src/pinned_channels.h
  src/status_text.cpp src/status_text.h
  src/driver_install.cpp src/driver_install.h
  src/tuning_hint.cpp src/tuning_hint.h src/update_banner.cpp src/update_banner.h
  src/update_progress.cpp src/update_progress.h
  src/i18n.cpp src/i18n.h src/theme.cpp src/theme.h
  src/pilot_card.cpp src/pilot_card.h src/pilot_delegate.cpp src/pilot_delegate.h
  src/icons.cpp src/icons.h src/nav_bar.cpp src/nav_bar.h src/action_button.cpp src/action_button.h
  src/app_settings.h src/survey_session.h src/air_ids.h src/video_system.h
  src/video_recorder.cpp src/video_recorder.h src/video_encoder.h src/video_params.cpp
  assets/icons.qrc
)
if(NOT EMSCRIPTEN)
  # RotorHazard: se le pregunta por http (Qt Network); la web no puede (https), alli no sale
  list(APPEND KP_GUI_SRC src/rotorhazard_link.cpp src/rotorhazard_link.h)
endif()
# La tarjeta WiFi del equipo (WifiScanner::system), solo en la app: Windows con wlanapi, Linux con NetworkManager por
# D-Bus (QtDBus viene con qt6-base-dev / qt6-qtbase-devel); sin ninguna, sin nombres de redes WiFi
if(WIN32)
  set(KP_WIFI_SRC src/wifi_scanner_win.cpp)
  set(KP_WIFI_LIBS wlanapi)
elseif(EMSCRIPTEN)
  set(KP_WIFI_SRC src/wifi_scanner_none.cpp)  # el navegador no deja ver las redes WiFi
else()
  find_package(Qt6 QUIET COMPONENTS DBus)
  if(TARGET Qt6::DBus)
    set(KP_WIFI_SRC src/wifi_scanner_nm.cpp)
    set(KP_WIFI_LIBS Qt6::DBus)
  else()
    set(KP_WIFI_SRC src/wifi_scanner_none.cpp)
    message(STATUS "Sin QtDBus: sin nombres de redes WiFi (wifi_scanner_none.cpp)")
  endif()
endif()
if(EMSCRIPTEN)
  # qt_add_executable: con las opciones de enlace de Qt wasm (embind, la pagina .html y qtloader.js)
  qt_add_executable(FPV-PitScope src/main.cpp src/instance_lock.cpp src/instance_lock.h ${KP_WIFI_SRC} ${KP_GUI_SRC})
else()
  add_executable(FPV-PitScope src/main.cpp src/instance_lock.cpp src/instance_lock.h ${KP_WIFI_SRC} ${KP_GUI_SRC}
                 src/instance_link.cpp src/instance_link.h src/update_check.cpp src/update_check.h
                 src/self_update.cpp src/self_update.h)
  target_link_libraries(FPV-PitScope PRIVATE Qt6::Network)
endif()
target_link_libraries(FPV-PitScope PRIVATE Qt6::Widgets fpv_dsp ${KP_WIFI_LIBS})

# ---- ESP32-C5: con Qt SerialPort (se busca al conectar el adaptador), siempre: sin el, la app no veia un C5 enchufado
# y no decia por que (paso el 2026-12-15). En la web, por Web Serial o WebUSB (src/serial_link_web.h; su JavaScript,
# serial_link_web.js, con --pre-js), y el adaptador, por src/radio_port_web.h
set(KP_C5_SRC src/c5_backend.cpp src/c5_backend.h src/c5_sweep.cpp src/c5_sweep.h src/c5_video.cpp src/c5_video.h
               src/h264_fields.cpp src/h264_fields.h
               src/serial_link.h)
# los campos en H.264 del puente ESP32-P4, con el decodificador de Windows o el del navegador; en Linux, siguen en JPEG
if(WIN32)
  set(KP_H264_SRC src/h264_decoder_mf.cpp)
  set(KP_H264_LIBS mfplat mfuuid wmcodecdspuuid ole32)
elseif(EMSCRIPTEN)
  set(KP_H264_SRC src/h264_decoder_web.cpp)  # y su JavaScript, h264_decoder_web.js (--pre-js)
  set(KP_H264_LIBS "")
else()
  set(KP_H264_SRC src/h264_decoder_none.cpp)
  set(KP_H264_LIBS "")
endif()
target_sources(FPV-PitScope PRIVATE ${KP_H264_SRC} src/h264_decoder.h)
if(EMSCRIPTEN)  # el video se amplia con esto y no con Qt; con SIMD (Chrome y Edge lo tienen desde 2021)
  target_sources(FPV-PitScope PRIVATE src/smooth_scale.cpp src/smooth_scale.h)
  set_source_files_properties(src/smooth_scale.cpp PROPERTIES COMPILE_OPTIONS "-O3;-msimd128")
endif()
target_link_libraries(FPV-PitScope PRIVATE ${KP_H264_LIBS})
if(NOT EMSCRIPTEN)
  find_package(Qt6 QUIET COMPONENTS SerialPort)
  if(NOT TARGET Qt6::SerialPort)
    message(FATAL_ERROR "Falta Qt SerialPort (para el ESP32-C5). scripts/build.sh --deps lo instala; o a mano: "
                        "MSYS2: pacman -S mingw-w64-ucrt-x86_64-qt6-serialport; Debian/Ubuntu: apt install "
                        "qt6-serialport-dev; Fedora: dnf install qt6-qtserialport-devel; Arch: pacman -S qt6-serialport")
  endif()
endif()
if(EMSCRIPTEN)
  target_sources(FPV-PitScope PRIVATE ${KP_C5_SRC} src/radio/survey.cpp src/serial_link_web.cpp src/serial_link_web.h
                 src/web_save.cpp src/web_save.h src/radio_port_web.cpp src/radio_port_web.h)
  target_compile_definitions(FPV-PitScope PRIVATE KP_WITH_C5=1)
  foreach(js serial_link_web radio_port_web h264_decoder_web)
    target_link_options(FPV-PitScope PRIVATE "--pre-js=${CMAKE_CURRENT_SOURCE_DIR}/src/${js}.js")
    set_property(TARGET FPV-PitScope APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/src/${js}.js)
  endforeach()
else()
  target_sources(FPV-PitScope PRIVATE ${KP_C5_SRC} src/serial_link_qt.cpp src/serial_link_qt.h)
  if(NOT KP_WITH_RADIO)
    target_sources(FPV-PitScope PRIVATE src/radio/survey.cpp)  # con la radio, ya va en fpv_radio
  endif()
  target_link_libraries(FPV-PitScope PRIVATE Qt6::SerialPort)
  target_compile_definitions(FPV-PitScope PRIVATE KP_WITH_C5=1)
endif()

# el adaptador en la web; en el escritorio no se usa: va para que lupdate vea sus textos
target_sources(FPV-PitScope PRIVATE src/web_radio_backend.cpp src/web_radio_backend.h src/radio_port.h
               src/radio_status.cpp src/radio_status.h)

# ---- Grabacion de video (MP4 H.264): el codificador del sistema -----------------------------------------------
# Windows: Media Foundation (viene con Windows, ninguna DLL que copiar). Linux: el programa ffmpeg de la distro, que se
# busca al grabar (sin el, el boton de grabar video sale desactivado; src/ffmpeg_cli.h). Las capturas PNG van siempre.
# (KP_VIDEO_SRC / KP_VIDEO_LIBS: los usan la app y test/video_recorder_test.cpp)
if(WIN32)
  set(KP_VIDEO_SRC src/video_encoder_mf.cpp)
  set(KP_VIDEO_LIBS mfplat mfreadwrite mfuuid ole32)
elseif(EMSCRIPTEN)
  set(KP_VIDEO_SRC src/video_encoder_none.cpp)  # sin video (solo el C5)
  set(KP_VIDEO_LIBS "")
else()
  set(KP_VIDEO_SRC src/video_encoder_ffmpeg.cpp src/ffmpeg_cli.cpp)  # el programa ffmpeg, no libavcodec
  set(KP_VIDEO_LIBS "")
endif()
target_sources(FPV-PitScope PRIVATE ${KP_VIDEO_SRC})
target_link_libraries(FPV-PitScope PRIVATE ${KP_VIDEO_LIBS})
target_compile_definitions(FPV-PitScope PRIVATE KP_VERSION="${PROJECT_VERSION}")
if(WIN32)
  # Archivo > Instalar driver lanza windows-driver.ps1 como administrador desde la carpeta de la app (que el usuario
  # puede escribir): la app solo lo lanza si el script y el INF son estos (src/main_window.cpp, installDriver)
  set(_kp_driver_ps1 "${CMAKE_CURRENT_SOURCE_DIR}/scripts/windows-driver.ps1")
  set(_kp_driver_inf "${CMAKE_CURRENT_SOURCE_DIR}/packaging/windows/driver/fpv-pitscope_winusb.inf")
  file(SHA256 "${_kp_driver_ps1}" KP_DRIVER_PS1_SHA256)
  file(SHA256 "${_kp_driver_inf}" KP_DRIVER_INF_SHA256)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_kp_driver_ps1}" "${_kp_driver_inf}")
  target_compile_definitions(FPV-PitScope PRIVATE KP_DRIVER_PS1_SHA256="${KP_DRIVER_PS1_SHA256}"
                             KP_DRIVER_INF_SHA256="${KP_DRIVER_INF_SHA256}")
endif()

# ---- Idiomas: textos fuente en ingles; espanol en translations/*.ts, compilado (.qm) dentro del ejecutable ----
# Tras cambiar textos: cmake --build build/release (Windows: build/msys2) --target update_translations (actualiza los .ts con lupdate)
set(KP_TS_FILES translations/FPV-PitScope_es.ts)
if(TARGET Qt6::lrelease)
  qt_add_translations(FPV-PitScope TS_FILES ${KP_TS_FILES} RESOURCE_PREFIX "/i18n"
                      LUPDATE_OPTIONS -no-obsolete -locations none)
else()
  message(WARNING "Qt LinguistTools no encontrado: la interfaz solo estara en ingles "
                  "(MSYS2: pacman -S mingw-w64-ucrt-x86_64-qt6-tools; Debian/Ubuntu: apt install qt6-tools-dev qt6-l10n-tools)")
endif()
if(KP_WITH_RADIO)
  # la fuente del OSD de HDZero (la de las gafas HDZero, MIT), desde el submodulo de fpvDROID
  configure_file(assets/osd_font.qrc.in "${CMAKE_BINARY_DIR}/osd_font.qrc" @ONLY)
  target_sources(FPV-PitScope PRIVATE "${CMAKE_BINARY_DIR}/osd_font.qrc" src/radio_backend.cpp src/radio_backend.h src/radio_status.cpp
                 src/radio_status.h src/usb3_switch.cpp src/usb3_switch.h)
  target_link_libraries(FPV-PitScope PRIVATE fpv_radio)
  target_compile_definitions(FPV-PitScope PRIVATE KP_WITH_RADIO=1)
  if(WIN32)
    # WinUSB RAW_IO en el endpoint de streaming (sin el, 40 MS/s pierde el deadline del chip): se envuelve
    # libusb_submit_transfer en el enlazado, wifi-sdr/devourer quedan sin modificar.
    target_sources(FPV-PitScope PRIVATE compat/win32/winusb_raw_io.cpp)
    target_link_options(FPV-PitScope PRIVATE -Wl,--wrap=libusb_submit_transfer -Wl,--wrap=libusb_close)
  endif()
endif()

if(WIN32)
  # Aplicacion de ventana (doble clic, sin consola) con icono y version en el .exe
  enable_language(RC)
  configure_file(packaging/windows/app.manifest.in "${CMAKE_CURRENT_BINARY_DIR}/app.manifest" @ONLY)
  configure_file(packaging/windows/app.rc.in "${CMAKE_CURRENT_BINARY_DIR}/app.rc" @ONLY)
  target_sources(FPV-PitScope PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/app.rc")
  set_target_properties(FPV-PitScope PROPERTIES WIN32_EXECUTABLE ON)
  target_link_libraries(FPV-PitScope PRIVATE winmm)  # timeBeginPeriod
  # Ejecutable autocontenido respecto al runtime de GCC (Qt y libusb se copian con scripts/deploy-windows.sh)
  target_link_options(FPV-PitScope PRIVATE -static-libgcc -static-libstdc++)
endif()

# ---- Banco de pruebas de reapertura (no se instala ni se compila por defecto) --------------------------------
# cmake --build build/msys2 --target reopen_test  ->  build/msys2/reopen_test.exe --help (ver test/)
# Captura del analizador con el backend de demo: QT_QPA_PLATFORM=offscreen analyzer_shot salida.png [N M [s]]
add_executable(analyzer_shot test/analyzer_shot.cpp ${KP_ANALYZER_SRC}
               ${KP_SURVEY_SRC}
               src/waterfall.cpp src/waterfall_view.cpp src/waterfall_view.h
               src/wifi_scanner.cpp src/wifi_scanner.h src/wifi_names.cpp src/wifi_names.h
               src/collapsible.cpp src/card.cpp src/card.h
               src/action_button.cpp src/action_button.h src/icons.cpp
               src/channel_advisor.cpp src/race_monitor.cpp src/race_history.cpp src/channel_names.cpp src/stub_backend.cpp
               src/race_evidence.cpp src/race_record.cpp src/race_report.cpp src/race_chart.cpp src/paper.cpp src/heats.cpp src/heats_dialog.cpp
               src/pilot_log.cpp src/pilot_history.cpp src/rotorhazard.cpp src/rotorhazard_link.cpp
               src/stub_backend.h src/backend.h src/video_widget.cpp src/theme.cpp)
target_include_directories(analyzer_shot PRIVATE src)
target_link_libraries(analyzer_shot PRIVATE Qt6::Widgets Qt6::Network fpv_dsp)

# Ventana del analizador de 2,4 GHz sin adaptador ni pantalla (que no salte a cada barrido): --target elrs_window_test
add_executable(elrs_window_test EXCLUDE_FROM_ALL test/elrs_window_test.cpp src/elrs_analyzer.cpp src/elrs_analyzer.h
               ${KP_SURVEY_SRC}
               src/wifi_scanner.cpp src/wifi_scanner.h src/wifi_names.cpp src/wifi_names.h
               src/collapsible.cpp src/card.cpp src/card.h
               src/action_button.cpp src/action_button.h src/icons.cpp
               src/elrs_advisor.cpp src/backend.h)
target_include_directories(elrs_window_test PRIVATE src)
target_link_libraries(elrs_window_test PRIVATE Qt6::Widgets fpv_dsp)  # log.h (KP_LOGI)

# Captura del analizador de 2,4 GHz (ELRS) con el backend de demo: QT_QPA_PLATFORM=offscreen elrs_shot salida.png [s]
add_executable(elrs_shot EXCLUDE_FROM_ALL test/elrs_shot.cpp src/elrs_analyzer.cpp src/elrs_analyzer.h src/elrs_advisor.cpp
               ${KP_SURVEY_SRC}
               src/wifi_scanner.cpp src/wifi_scanner.h src/wifi_names.cpp src/wifi_names.h
               src/collapsible.cpp src/card.cpp src/card.h
               src/action_button.cpp src/action_button.h src/icons.cpp
               src/stub_backend.cpp src/stub_backend.h src/backend.h src/video_widget.cpp src/theme.cpp)
target_include_directories(elrs_shot PRIVATE src)
target_link_libraries(elrs_shot PRIVATE Qt6::Widgets fpv_dsp)

# Logica de la ventana del analizador (ritmo de barridos, parar/empezar, auto-inicio y fin de la carrera) con un
# backend falso y sin pantalla: cmake --build <dir> --target analyzer_logic_test
add_executable(analyzer_logic_test EXCLUDE_FROM_ALL test/analyzer_logic_test.cpp ${KP_ANALYZER_SRC}
               ${KP_SURVEY_SRC}
               src/waterfall.cpp src/waterfall_view.cpp src/waterfall_view.h
               src/wifi_scanner.cpp src/wifi_scanner.h src/wifi_names.cpp src/wifi_names.h
               src/collapsible.cpp src/card.cpp src/card.h
               src/action_button.cpp src/action_button.h src/icons.cpp
               src/channel_advisor.cpp src/race_monitor.cpp src/race_history.cpp src/channel_names.cpp
               src/race_evidence.cpp src/race_record.cpp src/race_report.cpp src/race_chart.cpp src/paper.cpp src/heats.cpp src/heats_dialog.cpp
               src/pilot_log.cpp src/pilot_history.cpp src/rotorhazard.cpp src/rotorhazard_link.cpp
               test/fake_rotorhazard.h src/backend.h src/video_widget.cpp)
target_include_directories(analyzer_logic_test PRIVATE src test)
target_link_libraries(analyzer_logic_test PRIVATE Qt6::Widgets Qt6::Network Qt6::Test fpv_dsp)

# Medida del analizador (src/radio/survey.cpp) con IQ sinteticos: cmake --build <dir> --target survey_test
add_executable(survey_test EXCLUDE_FROM_ALL test/survey_test.cpp src/radio/survey.cpp)
target_include_directories(survey_test PRIVATE src/radio)
target_link_libraries(survey_test PRIVATE fpv_dsp)
target_compile_options(survey_test PRIVATE -O2 -Wall -Wextra)
if(WIN32)
  target_link_options(survey_test PRIVATE -static-libgcc -static-libstdc++)
endif()

# Recomendador de canales (analizador) con espectros sinteticos: cmake --build <dir> --target channel_advisor_test
add_executable(channel_advisor_test EXCLUDE_FROM_ALL test/channel_advisor_test.cpp src/channel_advisor.cpp)
target_include_directories(channel_advisor_test PRIVATE src)
target_link_libraries(channel_advisor_test PRIVATE fpv_dsp)
target_compile_options(channel_advisor_test PRIVATE -Wall -Wextra)
if(WIN32)
  target_link_options(channel_advisor_test PRIVATE -static-libgcc -static-libstdc++)
endif()

# Reparto de la zona del video en el mosaico: cmake --build <dir> --target mosaic_layout_test
add_executable(mosaic_layout_test EXCLUDE_FROM_ALL test/mosaic_layout_test.cpp src/mosaic_layout.cpp
               src/mosaic_layout.h)
target_include_directories(mosaic_layout_test PRIVATE src)
target_compile_options(mosaic_layout_test PRIVATE -Wall -Wextra)
target_link_libraries(mosaic_layout_test PRIVATE Qt6::Core)

# Reparto de receptores (RTL8812BU y ESP32-C5): cmake --build <dir> --target receivers_test
add_executable(receivers_test EXCLUDE_FROM_ALL test/receivers_test.cpp src/receivers.cpp src/receivers.h)
target_include_directories(receivers_test PRIVATE src)
target_compile_options(receivers_test PRIVATE -Wall -Wextra)
if(WIN32)
  target_link_options(receivers_test PRIVATE -static-libgcc -static-libstdc++)
endif()

# Barrido de espectro del ESP32-C5 (ESPsoup), con tramas sinteticas y una captura real:
# cmake --build <dir> --target c5_sweep_test
add_executable(c5_sweep_test EXCLUDE_FROM_ALL test/c5_sweep_test.cpp src/c5_sweep.cpp src/c5_sweep.h
               src/radio/survey.cpp src/channel_advisor.cpp src/elrs_advisor.cpp)
target_include_directories(c5_sweep_test PRIVATE src)
target_link_libraries(c5_sweep_test PRIVATE fpv_dsp)
target_compile_definitions(c5_sweep_test PRIVATE KP_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/test/data")
target_compile_options(c5_sweep_test PRIVATE -Wall -Wextra)
if(WIN32)
  target_link_options(c5_sweep_test PRIVATE -static-libgcc -static-libstdc++)
endif()

# Video FM del C5 (orden VFM, tramas VFL sinteticas): cmake --build <dir> --target c5_video_test
add_executable(c5_video_test EXCLUDE_FROM_ALL test/c5_video_test.cpp src/c5_video.cpp src/c5_video.h src/c5_sweep.cpp
               src/c5_sweep.h src/radio/survey.cpp src/channel_advisor.cpp)
target_include_directories(c5_video_test PRIVATE src)
target_link_libraries(c5_video_test PRIVATE fpv_dsp)
target_compile_options(c5_video_test PRIVATE -Wall -Wextra)
if(WIN32)
  target_link_options(c5_video_test PRIVATE -static-libgcc -static-libstdc++)
endif()

# Los campos en H.264 del puente, en orden, con decodificadores falsos: --target h264_fields_test
add_executable(h264_fields_test EXCLUDE_FROM_ALL test/h264_fields_test.cpp src/h264_fields.cpp src/h264_fields.h
               src/h264_decoder.h src/c5_video.cpp src/c5_sweep.cpp src/radio/survey.cpp src/channel_advisor.cpp)
target_include_directories(h264_fields_test PRIVATE src)
target_link_libraries(h264_fields_test PRIVATE fpv_dsp)
target_compile_options(h264_fields_test PRIVATE -Wall -Wextra)
if(WIN32)
  target_link_options(h264_fields_test PRIVATE -static-libgcc -static-libstdc++)
endif()

# C5Backend con un ESP32-C5 falso (contesta como ESPsoup, barridos de una captura real): --target c5_backend_test
add_executable(c5_backend_test EXCLUDE_FROM_ALL test/c5_backend_test.cpp src/backend.h src/c5_backend.cpp src/c5_backend.h
               src/serial_link.h src/c5_sweep.cpp src/c5_video.cpp src/radio/survey.cpp src/channel_advisor.cpp
               src/receivers.cpp src/h264_fields.cpp ${KP_H264_SRC})
target_include_directories(c5_backend_test PRIVATE src)
target_link_libraries(c5_backend_test PRIVATE Qt6::Gui fpv_dsp ${KP_H264_LIBS})
target_compile_definitions(c5_backend_test PRIVATE KP_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/test/data")
target_compile_options(c5_backend_test PRIVATE -Wall -Wextra)
if(WIN32)
  target_link_options(c5_backend_test PRIVATE -static-libgcc -static-libstdc++)
endif()

# WebRadioBackend (el RTL8812BU en el navegador) con una radio falsa: --target web_radio_backend_test
add_executable(web_radio_backend_test EXCLUDE_FROM_ALL test/web_radio_backend_test.cpp src/backend.h
               src/web_radio_backend.cpp src/web_radio_backend.h src/radio_port.h src/radio_status.cpp)
target_include_directories(web_radio_backend_test PRIVATE src)
target_link_libraries(web_radio_backend_test PRIVATE Qt6::Gui fpv_dsp)
target_compile_options(web_radio_backend_test PRIVATE -Wall -Wextra)

# c5_live: el video del ESP32-C5 de verdad, sin ventana (solo la placa): c5_live DIR [--watch MHz] [--seconds N]
if(TARGET Qt6::SerialPort)
  add_executable(c5_live EXCLUDE_FROM_ALL test/c5_live.cpp src/backend.h src/c5_backend.cpp src/c5_backend.h
                 src/serial_link.h src/serial_link_qt.cpp src/serial_link_qt.h src/c5_sweep.cpp src/c5_video.cpp
                 src/radio/survey.cpp src/channel_advisor.cpp src/receivers.cpp src/radio_status.cpp
                 src/h264_fields.cpp ${KP_H264_SRC})
  target_include_directories(c5_live PRIVATE src)
  target_link_libraries(c5_live PRIVATE Qt6::Gui Qt6::SerialPort fpv_dsp ${KP_H264_LIBS})
  target_compile_options(c5_live PRIVATE -Wall -Wextra)
endif()

# Analizador de 2,4 GHz para ELRS con espectros sinteticos: cmake --build <dir> --target elrs_advisor_test
add_executable(elrs_advisor_test EXCLUDE_FROM_ALL test/elrs_advisor_test.cpp src/elrs_advisor.cpp)
target_include_directories(elrs_advisor_test PRIVATE src)
target_compile_definitions(elrs_advisor_test PRIVATE KP_TEST_DATA="${CMAKE_CURRENT_SOURCE_DIR}/test/data")
target_compile_options(elrs_advisor_test PRIVATE -Wall -Wextra)
if(WIN32)
  target_link_options(elrs_advisor_test PRIVATE -static-libgcc -static-libstdc++)
endif()

# Parametros del video grabado (tamano, ritmo, forma del pixel): cmake --build <dir> --target video_params_test
# Ganancia de HDZero (fpv::HdzGain): sigue el nivel sin perseguir bajadas cortas
add_executable(hdz_gain_test EXCLUDE_FROM_ALL test/hdz_gain_test.cpp src/radio/hdz_gain.cpp src/radio/hdz_gain.h)
target_include_directories(hdz_gain_test PRIVATE src/radio)
target_compile_options(hdz_gain_test PRIVATE -O2 -Wall -Wextra)

add_executable(video_params_test EXCLUDE_FROM_ALL test/video_params_test.cpp src/video_params.cpp)
target_include_directories(video_params_test PRIVATE src)
target_link_libraries(video_params_test PRIVATE Qt6::Core)
target_compile_options(video_params_test PRIVATE -Wall -Wextra)

# ffmpeg del sistema para grabar en Linux (codificador elegido, argumentos, sin ffmpeg): --target ffmpeg_cli_test
add_executable(ffmpeg_cli_test EXCLUDE_FROM_ALL test/ffmpeg_cli_test.cpp src/ffmpeg_cli.cpp src/video_params.cpp
               src/video_encoder_ffmpeg.cpp)
target_include_directories(ffmpeg_cli_test PRIVATE src)
target_link_libraries(ffmpeg_cli_test PRIVATE Qt6::Core fpv_dsp ${KP_VIDEO_LIBS})
target_compile_options(ffmpeg_cli_test PRIVATE -Wall -Wextra)

# Grabacion de video con el codificador del sistema y fotogramas sinteticos: --target video_recorder_test
add_executable(video_recorder_test EXCLUDE_FROM_ALL test/video_recorder_test.cpp src/video_recorder.cpp
               src/video_recorder.h src/video_params.cpp ${KP_VIDEO_SRC})
target_include_directories(video_recorder_test PRIVATE src)
target_link_libraries(video_recorder_test PRIVATE Qt6::Gui fpv_dsp ${KP_VIDEO_LIBS})

# Nombres de las redes WiFi detectadas (tarjeta del equipo): cmake --build <dir> --target wifi_names_test
add_executable(wifi_names_test EXCLUDE_FROM_ALL test/wifi_names_test.cpp src/wifi_names.cpp src/wifi_names.h)
target_include_directories(wifi_names_test PRIVATE src)
target_compile_options(wifi_names_test PRIVATE -Wall -Wextra)
if(WIN32)
  target_link_options(wifi_names_test PRIVATE -static-libgcc -static-libstdc++)
endif()

# Una sola copia de la app abierta: cmake --build <dir> --target instance_lock_test
add_executable(instance_lock_test EXCLUDE_FROM_ALL test/instance_lock_test.cpp src/instance_lock.cpp
               src/instance_lock.h src/instance_link.cpp src/instance_link.h)
target_include_directories(instance_lock_test PRIVATE src)
target_link_libraries(instance_lock_test PRIVATE Qt6::Network)

# Lectura del estado de la radio (status_json) para la GUI: cmake --build <dir> --target radio_status_test
add_executable(radio_status_test EXCLUDE_FROM_ALL test/radio_status_test.cpp src/radio_status.cpp src/radio_status.h
               src/backend.h)
target_include_directories(radio_status_test PRIVATE src)
target_link_libraries(radio_status_test PRIVATE Qt6::Gui)

# Orden con que se instala el driver (Windows), con un script inofensivo: --target driver_install_test
add_executable(driver_install_test EXCLUDE_FROM_ALL test/driver_install_test.cpp src/driver_install.cpp
               src/driver_install.h)
target_include_directories(driver_install_test PRIVATE src)
target_link_libraries(driver_install_test PRIVATE Qt6::Core)
# el script y el INF de verdad, para ver que la orden usa el nombre de INF que ellos esperan
target_compile_definitions(driver_install_test PRIVATE KP_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")

# Textos del estado de la radio en la ventana principal (OSD e info): --target status_text_test
add_executable(status_text_test EXCLUDE_FROM_ALL test/status_text_test.cpp src/status_text.cpp src/status_text.h
               src/channel_names.cpp src/backend.h)
target_include_directories(status_text_test PRIVATE src)
target_link_libraries(status_text_test PRIVATE Qt6::Gui fpv_dsp)

# Aviso de sintonia desplazada (cuando sale y cuando se va): --target tuning_hint_test
add_executable(tuning_hint_test EXCLUDE_FROM_ALL test/tuning_hint_test.cpp src/tuning_hint.cpp src/tuning_hint.h)
target_include_directories(tuning_hint_test PRIVATE src)
target_link_libraries(tuning_hint_test PRIVATE Qt6::Core)

# Nombre de canal de un piloto (analogico, HDZero y otras digitales): --target channel_names_test
add_executable(channel_names_test EXCLUDE_FROM_ALL test/channel_names_test.cpp src/channel_names.cpp
               src/channel_names.h src/backend.h)
target_include_directories(channel_names_test PRIVATE src)
target_link_libraries(channel_names_test PRIVATE Qt6::Gui fpv_dsp)

# Canales fijados en la lista de pilotos de Video (como se guardan en el .ini): --target pinned_channels_test
add_executable(pinned_channels_test EXCLUDE_FROM_ALL test/pinned_channels_test.cpp src/pinned_channels.cpp
               src/pinned_channels.h src/channel_names.cpp src/channel_names.h src/backend.h)
target_include_directories(pinned_channels_test PRIVATE src)
target_link_libraries(pinned_channels_test PRIVATE Qt6::Gui fpv_dsp)

# Plan del escaneo para una seleccion de canales (analogicos y HDZero): --target scan_plan_test
add_executable(scan_plan_test EXCLUDE_FROM_ALL test/scan_plan_test.cpp src/scan_plan.cpp src/scan_plan.h)
target_include_directories(scan_plan_test PRIVATE src)

# Filas de la cascada del analizador (una por pasada del barrido): --target waterfall_test
add_executable(waterfall_test EXCLUDE_FROM_ALL test/waterfall_test.cpp src/waterfall.cpp src/waterfall.h src/backend.h)
target_include_directories(waterfall_test PRIVATE src)
target_link_libraries(waterfall_test PRIVATE Qt6::Gui fpv_dsp)

# Ajustes tras el cambio de nombre (se copia el .ini del nombre anterior): --target app_settings_test
add_executable(app_settings_test EXCLUDE_FROM_ALL test/app_settings_test.cpp src/app_settings.h src/app_name.h
               src/log_file.h)
target_include_directories(app_settings_test PRIVATE src)
target_link_libraries(app_settings_test PRIVATE Qt6::Core)

# Pilotos con nombre y mangas guardadas: --target heats_test
add_executable(heats_test EXCLUDE_FROM_ALL test/heats_test.cpp src/heats.cpp src/heats.h src/stored_json.h)
target_include_directories(heats_test PRIVATE src)
target_link_libraries(heats_test PRIVATE Qt6::Core fpv_dsp)

# RotorHazard: lo que sirve su plugin, la manga, la carrera y la conexion (con uno falso): --target rotorhazard_test
add_executable(rotorhazard_test EXCLUDE_FROM_ALL test/rotorhazard_test.cpp test/fake_rotorhazard.h src/rotorhazard.cpp
               src/rotorhazard.h src/rotorhazard_link.cpp src/rotorhazard_link.h src/heats.cpp src/heats.h
               src/channel_advisor.cpp src/channel_advisor.h)
target_include_directories(rotorhazard_test PRIVATE src test)
target_link_libraries(rotorhazard_test PRIVATE Qt6::Network Qt6::Test fpv_dsp)

# Ventana de pilotos y mangas, por sus controles y sin pantalla: --target heats_dialog_test
add_executable(heats_dialog_test EXCLUDE_FROM_ALL test/heats_dialog_test.cpp test/fake_rotorhazard.h
               src/heats_dialog.cpp src/heats_dialog.h src/icons.cpp src/icons.h
               src/heats.cpp src/heats.h src/channel_advisor.cpp src/pilot_log.cpp src/pilot_history.cpp
               src/race_record.cpp src/rotorhazard.cpp src/rotorhazard_link.cpp src/rotorhazard_link.h)
target_include_directories(heats_dialog_test PRIVATE src test)
target_link_libraries(heats_dialog_test PRIVATE Qt6::Widgets Qt6::Network Qt6::Test fpv_dsp)

# Historial por piloto entre sesiones: --target pilot_log_test
add_executable(pilot_log_test EXCLUDE_FROM_ALL test/pilot_log_test.cpp src/pilot_log.cpp src/pilot_log.h
               src/race_record.cpp src/race_record.h)
target_include_directories(pilot_log_test PRIVATE src)
target_link_libraries(pilot_log_test PRIVATE Qt6::Gui fpv_dsp)

# El video suavizado de la web, contra lo que pinta Qt: --target smooth_scale_test
add_executable(smooth_scale_test EXCLUDE_FROM_ALL test/smooth_scale_test.cpp src/smooth_scale.cpp src/smooth_scale.h)
target_include_directories(smooth_scale_test PRIVATE src)
target_link_libraries(smooth_scale_test PRIVATE Qt6::Gui)

# Tema de la interfaz (sistema, claro, oscuro), sin pantalla: --target theme_test
add_executable(theme_test EXCLUDE_FROM_ALL test/theme_test.cpp src/theme.cpp src/theme.h src/app_settings.h)
target_include_directories(theme_test PRIVATE src)
target_link_libraries(theme_test PRIVATE Qt6::Widgets)

# Icono maskable de la version web (Android): --target web_icon_test
add_executable(web_icon_test EXCLUDE_FROM_ALL test/web_icon_test.cpp)
target_compile_definitions(web_icon_test PRIVATE KP_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(web_icon_test PRIVATE Qt6::Gui)

# Tarjeta de un piloto en la lista de la ventana principal (textos, nivel de SNR): --target pilot_card_test
add_executable(pilot_card_test EXCLUDE_FROM_ALL test/pilot_card_test.cpp src/pilot_card.cpp src/pilot_card.h
               src/status_text.cpp src/status_text.h src/channel_names.cpp src/backend.h)
target_include_directories(pilot_card_test PRIVATE src)
target_link_libraries(pilot_card_test PRIVATE Qt6::Gui fpv_dsp)

# Captura de la ventana principal con el backend de demo: QT_QPA_PLATFORM=offscreen main_window_shot salida.png [s]
add_executable(main_window_shot EXCLUDE_FROM_ALL test/main_window_shot.cpp ${KP_GUI_SRC} ${KP_VIDEO_SRC})
target_include_directories(main_window_shot PRIVATE src)
target_compile_definitions(main_window_shot PRIVATE KP_VERSION="${PROJECT_VERSION}")
target_link_libraries(main_window_shot PRIVATE Qt6::Widgets Qt6::Network fpv_dsp ${KP_VIDEO_LIBS})
if(WIN32)
  target_compile_definitions(main_window_shot PRIVATE KP_DRIVER_PS1_SHA256="${KP_DRIVER_PS1_SHA256}"
                             KP_DRIVER_INF_SHA256="${KP_DRIVER_INF_SHA256}")
endif()

# Ventana principal y su barra lateral (secciones, analisis en marcha, atajos), sin pantalla: --target main_window_test
add_executable(main_window_test EXCLUDE_FROM_ALL test/main_window_test.cpp ${KP_GUI_SRC} ${KP_VIDEO_SRC})
target_include_directories(main_window_test PRIVATE src)
target_compile_definitions(main_window_test PRIVATE KP_VERSION="${PROJECT_VERSION}")
# Qt Test (viene con qtbase): solo QTest::touchEvent, para tocar como en un movil (el desplazamiento con el dedo)
find_package(Qt6 REQUIRED COMPONENTS Test)
target_link_libraries(main_window_test PRIVATE Qt6::Widgets Qt6::Network Qt6::Test fpv_dsp ${KP_VIDEO_LIBS})
if(WIN32)
  target_compile_definitions(main_window_test PRIVATE KP_DRIVER_PS1_SHA256="${KP_DRIVER_PS1_SHA256}"
                             KP_DRIVER_INF_SHA256="${KP_DRIVER_INF_SHA256}")
endif()

# Aviso de version nueva (escritorio): leer la respuesta de GitHub y preguntar a un fichero: --target update_check_test
add_executable(update_check_test EXCLUDE_FROM_ALL test/update_check_test.cpp src/update_check.cpp
               src/update_check.h)
target_include_directories(update_check_test PRIVATE src test)
target_link_libraries(update_check_test PRIVATE Qt6::Network Qt6::Test)

# Actualizarse sola: carpetas, instalar con vuelta atras y un paquete de verdad (tar): --target self_update_test
add_executable(self_update_test EXCLUDE_FROM_ALL test/self_update_test.cpp src/self_update.cpp src/self_update.h
               src/update_check.cpp src/update_check.h)
target_include_directories(self_update_test PRIVATE src)
target_link_libraries(self_update_test PRIVATE Qt6::Network Qt6::Test fpv_dsp)

# Informe HTML de la carrera con un historial hecho a mano: cmake --build <dir> --target race_report_test
add_executable(race_report_test EXCLUDE_FROM_ALL test/race_report_test.cpp src/race_report.cpp src/race_report.h
               src/race_chart.cpp src/race_chart.h src/paper.cpp src/paper.h
               src/race_record.cpp src/race_record.h)
target_include_directories(race_report_test PRIVATE src)
target_link_libraries(race_report_test PRIVATE Qt6::Gui fpv_dsp)

# Seguimiento de carrera (canales fijados) con espectros sinteticos: cmake --build <dir> --target race_monitor_test
add_executable(race_monitor_test EXCLUDE_FROM_ALL test/race_monitor_test.cpp src/race_monitor.cpp src/race_evidence.cpp
               src/channel_advisor.cpp)
target_include_directories(race_monitor_test PRIVATE src)
target_link_libraries(race_monitor_test PRIVATE fpv_dsp)
target_compile_options(race_monitor_test PRIVATE -Wall -Wextra)
if(WIN32)
  target_link_options(race_monitor_test PRIVATE -static-libgcc -static-libstdc++)
endif()

if(KP_WITH_RADIO)
  add_executable(reopen_test EXCLUDE_FROM_ALL test/reopen_test.cpp src/usb3_switch.cpp)
  target_include_directories(reopen_test PRIVATE src)
  target_link_libraries(reopen_test PRIVATE fpv_radio)
  if(WIN32)
    target_sources(reopen_test PRIVATE compat/win32/winusb_raw_io.cpp compat/win32/usb_backend.cpp test/diag_wraps.cpp)
    target_include_directories(reopen_test PRIVATE compat/win32)
    target_link_libraries(reopen_test PRIVATE winmm)
    target_link_options(reopen_test PRIVATE -Wl,--wrap=libusb_submit_transfer -Wl,--wrap=libusb_close
                        -Wl,--wrap=libusb_init -Wl,--wrap=libusb_reset_device
                        -static-libgcc -static-libstdc++)
  endif()
  # Atasco del flujo USB (C2H): cmake --build build/msys2 --target wedge_test  (ver test/wedge_test.cpp)
  add_executable(wedge_test EXCLUDE_FROM_ALL test/wedge_test.cpp)
  target_link_libraries(wedge_test PRIVATE fpv_dsp wsdrcore)
  if(WIN32)
    target_sources(wedge_test PRIVATE compat/win32/winusb_raw_io.cpp compat/win32/usb_backend.cpp)
    target_include_directories(wedge_test PRIVATE compat/win32)
    target_link_libraries(wedge_test PRIVATE winmm)
    target_link_options(wedge_test PRIVATE -Wl,--wrap=libusb_submit_transfer -Wl,--wrap=libusb_close -Wl,--wrap=libusb_init
                        -static-libgcc -static-libstdc++)
  endif()
endif()

# Fuzzing (test/fuzz; lo compila y lanza scripts/fuzz.sh): lo que entra de fuera, el puerto del ESP32-C5 y el JSON
# de estado de la radio. Los objetivos, solo con clang (libFuzzer) y -DKP_FUZZ=ON. En ellos las sumas de las tramas
# del C5 no se comprueban (FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION, c5::checksumOk): la app no lleva esa definicion
option(KP_FUZZ "Objetivos de fuzzing (clang, libFuzzer)" OFF)
# las semillas del video, tramas bien hechas (test/c5_vfl.h): con cualquier compilador
add_executable(c5_fuzz_seeds EXCLUDE_FROM_ALL test/fuzz/c5_fuzz_seeds.cpp src/c5_sweep.cpp src/radio/survey.cpp
               src/channel_advisor.cpp)
target_include_directories(c5_fuzz_seeds PRIVATE src)
target_link_libraries(c5_fuzz_seeds PRIVATE fpv_dsp)
if(KP_FUZZ)
  if(NOT CMAKE_CXX_COMPILER_ID MATCHES "Clang")
    message(FATAL_ERROR "KP_FUZZ: hace falta clang (libFuzzer); scripts/fuzz.sh lo configura con CC=clang CXX=clang++")
  endif()
  set(_fuzz_flags -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -g)
  function(kp_fuzz name)
    add_executable(${name} EXCLUDE_FROM_ALL ${ARGN})
    target_include_directories(${name} PRIVATE src)
    target_compile_definitions(${name} PRIVATE FUZZING_BUILD_MODE_UNSAFE_FOR_PRODUCTION)
    target_compile_options(${name} PRIVATE ${_fuzz_flags})
    target_link_options(${name} PRIVATE ${_fuzz_flags})
  endfunction()
  kp_fuzz(c5_sweep_fuzz test/fuzz/c5_sweep_fuzz.cpp src/c5_sweep.cpp src/radio/survey.cpp src/channel_advisor.cpp
          src/elrs_advisor.cpp)
  target_link_libraries(c5_sweep_fuzz PRIVATE fpv_dsp)
  kp_fuzz(c5_video_fuzz test/fuzz/c5_video_fuzz.cpp src/c5_video.cpp src/c5_sweep.cpp src/radio/survey.cpp
          src/channel_advisor.cpp)
  target_link_libraries(c5_video_fuzz PRIVATE fpv_dsp)
  kp_fuzz(radio_status_fuzz test/fuzz/radio_status_fuzz.cpp src/radio_status.cpp src/backend.h)
  target_link_libraries(radio_status_fuzz PRIVATE Qt6::Gui)
endif()

include(GNUInstallDirs)
install(TARGETS FPV-PitScope RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
if(UNIX AND NOT APPLE)
  install(FILES packaging/linux/FPV-PitScope.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
  foreach(n 16 24 32 48 64 128 256 512)
    install(FILES assets/icons/app-${n}.png DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/${n}x${n}/apps
            RENAME FPV-PitScope.png)
  endforeach()
  # udev solo lee /etc/udev/rules.d, /usr/lib/udev/rules.d y /run: nunca <prefijo>/lib/udev (con el prefijo
  # por defecto /usr/local la regla quedaria ignorada). Ruta absoluta, independiente de CMAKE_INSTALL_PREFIX.
  set(KP_UDEV_RULES_DIR "/etc/udev/rules.d" CACHE PATH "Donde instalar la regla udev (paquetes: /usr/lib/udev/rules.d)")
  install(FILES packaging/linux/60-kepyur.rules DESTINATION "${KP_UDEV_RULES_DIR}")
  install(CODE [[
    find_program(_udevadm udevadm PATHS /usr/bin /bin /sbin /usr/sbin)
    if(_udevadm AND "$ENV{DESTDIR}" STREQUAL "")
      execute_process(COMMAND "${_udevadm}" control --reload RESULT_VARIABLE _r1 OUTPUT_QUIET ERROR_QUIET)
      execute_process(COMMAND "${_udevadm}" trigger --subsystem-match=usb RESULT_VARIABLE _r2 OUTPUT_QUIET ERROR_QUIET)
      if(_r1 EQUAL 0 AND _r2 EQUAL 0)
        message(STATUS "udev recargado: desenchufa y vuelve a enchufar el adaptador")
      else()
        message(STATUS "No se pudo recargar udev (sin root?): sudo udevadm control --reload && sudo udevadm trigger")
      endif()
    endif()
  ]])
endif()

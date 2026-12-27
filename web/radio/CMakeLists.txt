# La radio (fpv::Radio, cmake/radio.cmake) para el navegador: WebAssembly con hilos y el RTL8812BU por WebUSB, con el
# backend de Emscripten de libusb. Es un modulo aparte de la app web (Qt de un hilo): va en un Worker (worker.js), asi
# la ventana no frena las lecturas USB. Deriva de web/ de kepyur (GPL-2.0), de donde se usan libusb y usb_abort.cpp.
# Lo configura scripts/build-web-radio.sh, con emcmake.
cmake_minimum_required(VERSION 3.22)
project(fpv_radio_web C CXX)
if(NOT EMSCRIPTEN)
  message(FATAL_ERROR "Se configura con emcmake (scripts/build-web-radio.sh)")
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
# JSPI (las llamadas de libusb que esperan a WebUSB) pide las excepciones de wasm; con hilos, la memoria es compartida
# y la pagina tiene que estar aislada (COOP/COEP)
add_compile_options(-fwasm-exceptions -pthread -msimd128)
set(LIBUSB_PREFIX "" CACHE PATH "Donde dejo web/libusb de kepyur su libusb-1.0.a")
add_link_options(-fwasm-exceptions -pthread -sJSPI -lembind "-L${LIBUSB_PREFIX}/lib")  # embind: libusb habla con WebUSB

set(KP_WITH_RADIO ON CACHE BOOL "" FORCE)
# wifi-sdr 802ecae, mas nuevo que el de kepyur (el del escritorio, 7619def): si el navegador se retrasa tira un banco en
# vez de reiniciar el flujo. Medido con el 8812BU en Chrome en Windows (2026-12-24), viendo video a 20 MS/s en tres
# pruebas: 0 reinicios, frente a 0-25
set(WSDR_BASE "${CMAKE_CURRENT_SOURCE_DIR}")
set(KP_SIM_PATCHES simstate)
set(KP_EXTRA_PATCHES halt diag)  # parar el chip de verdad y lo que mide la pagina (cmake/kepyur_patches.cmake)
include(${CMAKE_CURRENT_SOURCE_DIR}/../../cmake/radio.cmake)
# las lecturas del flujo, encoladas desde JavaScript (wifi-sdr bulkin_js.h; web/site/wsdr_bulkin.js, en worker.js). Medido
# por kepyur a 20 MS/s: por libusb llegaba el 90,8 % de los bancos; asi, el 100 %
target_compile_definitions(wsdrcore PRIVATE WSDR_JS_BULKIN)

set(_common radio_web.cpp ${FPV_ROOT}/src/usb3_switch.cpp ${FPV_ROOT}/src/scan_plan.cpp
  ${KEPYUR_DIR}/web/usb_abort.cpp)
# fpv-radio: con el adaptador. fpv-radio-sim: el mismo modulo con el receptor simulado de radio_sim (una grabacion)
add_executable(fpv-radio ${_common})
target_link_libraries(fpv-radio PRIVATE fpv_radio)
add_executable(fpv-radio-sim ${_common} ${_fpv_radio_src} "${_kp_out}/native/tools/sim_receiver.cpp")
target_include_directories(fpv-radio-sim PRIVATE ${FPV_ROOT}/src/radio ${FPV_ROOT}/src/kp_ext)
target_link_libraries(fpv-radio-sim PRIVATE fpv_dsp fpv_hdz_dsp wsdrcore)
foreach(t fpv-radio fpv-radio-sim)
  target_include_directories(${t} PRIVATE ${FPV_ROOT}/src)
  target_compile_options(${t} PRIVATE -O2 -Wall -Wextra)
  # memoria fija (crecer con hilos frena cada acceso) y los hilos creados de antemano, como kepyur
  target_link_options(${t} PRIVATE -sENVIRONMENT=web,worker -sMODULARIZE -sEXPORT_ES6
    -sEXPORT_NAME=createRadio -sINITIAL_MEMORY=512MB -sSTACK_SIZE=1MB -sDEFAULT_PTHREAD_STACK_SIZE=1MB
    -sPTHREAD_POOL_SIZE=20 -Wl,--wrap=libusb_cancel_transfer -Wl,--wrap=libusb_submit_transfer
    -sEXPORTED_FUNCTIONS=_radio_init,_radio_cmd,_radio_frame_taken,_malloc,_free
    -sEXPORTED_RUNTIME_METHODS=stringToNewUTF8,HEAPU8,HEAP32,ENV,FS)
endforeach()

# Cpu8822b::halt con un chip falso (cambio "halt"): su libusb_control_transfer es el de la prueba
set(_ws "${_kp_out}/third_party/wifi-sdr/src")
add_executable(web_halt_test EXCLUDE_FROM_ALL ${FPV_ROOT}/test/web_halt_test.cpp ${_ws}/cpu88xx.cpp ${_ws}/la88xx.cpp
  ${_ws}/rtlreg.cpp)
target_include_directories(web_halt_test PRIVATE $<TARGET_PROPERTY:wsdrcore,INTERFACE_INCLUDE_DIRECTORIES>)
target_compile_options(web_halt_test PRIVATE -O2 -Wall -Wextra)

# Las pruebas sin adaptador, con Node: scripts/radio-sim-test.sh build/web-radio/wasm
foreach(t radio_sim radio_stream_test scan_hop_test digital_scan_test hdz_watch_test web_halt_test)
  target_link_options(${t} PRIVATE -sENVIRONMENT=node,worker -sNODERAWFS -sPROXY_TO_PTHREAD -sEXIT_RUNTIME
    -sINITIAL_MEMORY=1GB -sSTACK_SIZE=1MB -sDEFAULT_PTHREAD_STACK_SIZE=1MB -sPTHREAD_POOL_SIZE=16
    "--pre-js=${CMAKE_CURRENT_SOURCE_DIR}/node_env.js")
  set_property(TARGET ${t} APPEND PROPERTY LINK_DEPENDS ${CMAKE_CURRENT_SOURCE_DIR}/node_env.js)
endforeach()

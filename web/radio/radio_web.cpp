// SPDX-License-Identifier: GPL-2.0-only
// fpv::Radio en el navegador: lo que ve worker.js. Deriva de web/kepyur_web.cpp de kepyur (GPL-2.0).
//
// Los hilos de la radio son pthreads, como en la app. libusb pasa sus llamadas al hilo principal del modulo (el del
// worker), que no puede bloquearse: radio_cmd() solo encola, y las ordenes las ejecuta un hilo aparte.
//
// Ordenes (una linea de texto cada una); cada una se contesta con {"ev":"reply","cmd","ok","text"}:
//   usb3              pasar el adaptador a USB 3 si hace falta; text "requested": se va a desconectar y volver
//   open              abrirlo (~5 s); text "USB 3" o "USB 2"
//   close | idle
//   scan              escanear 5,8 GHz (tambien senales digitales); al acabar, ve el piloto mas fuerte
//   survey LO HI      el analizador: barrer LO..HI MHz sin parar
//   peaks MHZ         lo mas fuerte del ultimo survey, y lo que hay en MHZ
//   watch MHZ KIND    ver un canal: KIND 0 analogico, 1 HDZero
//   watchrate RATE    para el siguiente watch analogico (RATE, como en test)
//   test RATE SECS    solo contar lo que llega por USB (RATE 1: 40 MS/s, 2: 20 MS/s)
// Ademas, cada 250 ms: {"ev":"status","st":<fpv::Radio::status_json()>}
#include <emscripten.h>
#include <emscripten/threading.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <exception>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include "radio.h"
#include "scan_plan.h"
#include "usb3_switch.h"

namespace {

std::unique_ptr<fpv::Radio> g_radio;
std::mutex g_m;
std::condition_variable g_cv;
std::deque<std::string> g_cmds;

void to_page(const std::string &json) {
  char *p = strdup(json.c_str());
  MAIN_THREAD_ASYNC_EM_ASM({ Module.onEvent(UTF8ToString($0)); _free($0); }, p);
}

std::string quoted(const std::string &s) {
  std::string o = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') o += '\\';
    if (static_cast<unsigned char>(c) >= 0x20) o += c;
  }
  return o + "\"";
}

// Ejecuta una orden y devuelve el texto de la respuesta; si algo va mal, lanza con el motivo
// Los 5 picos del espectro, a 10 MHz o mas unos de otros, y lo que hay cerca de `mhz`: "MHz media/pico" en dB sobre
// el ruido. Con un VTX que no sale dice si la radio oye algo (WiFi, otra frecuencia) o nada
std::string peaks(std::vector<fpv::SurveyBin> bins, double floor_db, double mhz) {
  std::sort(bins.begin(), bins.end(), [](const auto &a, const auto &b) { return a.peak_db > b.peak_db; });
  std::ostringstream o;
  o.precision(1);
  o << std::fixed << "floor " << floor_db << " dB; strongest";
  const auto add = [&o](const fpv::SurveyBin &b) { o << ' ' << b.mhz << " (" << b.mean_db << '/' << b.peak_db << ')'; };
  std::vector<double> shown;
  for (const auto &b : bins) {
    if (shown.size() == 5) break;
    if (std::any_of(shown.begin(), shown.end(), [&b](double s) { return std::fabs(s - b.mhz) < 10; })) continue;
    shown.push_back(b.mhz);
    add(b);
  }
  o << "; near " << mhz;
  const auto near = std::find_if(bins.begin(), bins.end(), [mhz](const auto &b) { return std::fabs(b.mhz - mhz) < 5; });
  if (near != bins.end()) add(*near);
  return o.str();
}

std::string run(const std::string &op, std::istringstream &in) {
  const auto args = [&in](auto &...v) {
    if (!(in >> ... >> v)) throw std::runtime_error("bad arguments");
  };
  if (op == "usb3") {
    const auto r = kpd::request_usb3_first_adapter();
    return r.requested ? "requested" : r.text;
  }
  if (op == "open") {
    g_radio->open(-1);
    return g_radio->superspeed() ? "USB 3" : "USB 2";
  }
  if (op == "close") return g_radio->close(), "closed";
  if (op == "idle") return g_radio->idle(), "idle";
  if (op == "scan") {
    g_radio->set_scan_plan({});  // el completo (survey pone el suyo)
    g_radio->scan();
    return "scanning";
  }
  if (op == "survey") {
    double lo = 0, hi = 0;
    args(lo, hi);
    g_radio->set_scan_plan(survey_plan_for(lo, hi));
    g_radio->survey();
    return "surveying";
  }
  if (op == "peaks") {
    double mhz = 0;
    args(mhz);
    return peaks(g_radio->survey_spectrum(), g_radio->survey_health().floor_db, mhz);
  }
  if (op == "watchrate") {
    int rate = 1;
    args(rate);
    g_radio->set_watch_rate(rate);
    return "set";
  }
  if (op == "watch") {
    double mhz = 0;
    int kind = 0;
    args(mhz, kind);
    g_radio->watch(mhz * 1e6, kind == 1 ? fpv::VideoKind::Hdzero : fpv::VideoKind::Analog);
    return "watching";
  }
  if (op == "test") {
    int rate = 2;
    double secs = 20;
    args(rate, secs);
    g_radio->stream_test(rate, secs);
    return "testing";
  }
  throw std::runtime_error("unknown command");
}

void command_loop() {
  for (;;) {
    std::unique_lock<std::mutex> l(g_m);
    g_cv.wait(l, [] { return !g_cmds.empty(); });
    std::istringstream in(g_cmds.front());
    g_cmds.pop_front();
    l.unlock();
    std::string op, text;
    in >> op;
    bool ok = true;
    try {
      text = run(op, in);
    } catch (const std::exception &e) {
      ok = false;
      text = e.what();
    }
    to_page("{\"ev\":\"reply\",\"cmd\":" + quoted(op) + ",\"ok\":" + (ok ? "true" : "false") + ",\"text\":" +
            quoted(text) + "}");
  }
}

void status_loop() {
  for (;;) {
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    to_page("{\"ev\":\"status\",\"st\":" + g_radio->status_json() + "}");
  }
}

}  // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE void radio_init() {
  if (g_radio) return;
  g_radio = std::make_unique<fpv::Radio>([](const kp::Frame &) {});  // aun sin video en la pagina
  g_radio->set_max_rate(2);  // WebUSB no llega a 40 MS/s seguidos (radio.h)
  g_radio->set_digital_scan(true);  // como la app (RadioBackend::ensureObjects)
  std::thread(command_loop).detach();
  std::thread(status_loop).detach();
}

EMSCRIPTEN_KEEPALIVE void radio_cmd(const char *line) {
  {
    std::lock_guard<std::mutex> l(g_m);
    g_cmds.emplace_back(line);
  }
  g_cv.notify_one();
}

}  // extern "C"

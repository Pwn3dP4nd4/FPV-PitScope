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
//   channels [MHZ...] [hdz MHZ...] los canales de los siguientes scan (tras hdz, donde buscar HDZero); ninguno, toda
//                     la banda
//   survey LO HI      el analizador (5,8 o 2,4 GHz): barrer LO..HI MHz sin parar
//   memory N          del analizador: los barridos en la media
//   shots [LO HI...]  del analizador: imagenes de los pilotos de estas bandas (MHz)
//   gain DB           ganancia fija; negativa, automatica
//   peaks MHZ         lo mas fuerte del ultimo survey, y lo que hay en MHZ
//   watch MHZ KIND    ver un canal: KIND 0 analogico, 1 HDZero
//   watchrate RATE    para el siguiente watch analogico (RATE, como en test)
//   test RATE SECS    solo contar lo que llega por USB (RATE 1: 40 MS/s, 2: 20 MS/s)
// Ademas, cada 250 ms: {"ev":"status","st":<fpv::Radio::status_json()>}; con el analizador en marcha, su espectro:
// {"ev":"survey","sweeps","floor","clipped":[MHz],"bins":[[mhz,mean,peak,duty,seq,last_peak,last_mean],...]};
// y las imagenes (Module.onPicture): el video que se ve y las que pide shots.
#include <emscripten.h>
#include <emscripten/threading.h>

#include <algorithm>
#include <atomic>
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
#include "radio_setup.h"
#include "scan_plan.h"
#include "usb3_switch.h"

namespace {

std::unique_ptr<fpv::Radio> g_radio;
std::mutex g_m;
std::condition_variable g_cv;
std::deque<std::string> g_cmds;

constexpr int kRate = 2;  // 20 MS/s: WebUSB no llega a 40 seguidos (radio.h, set_max_rate)
std::vector<double> g_scan_plan;  // el de scan (survey pone el suyo); vacio, el completo. Solo del hilo de las ordenes
// Cada cuantos estados (250 ms) sale el espectro; 0, sin analizador. A 2,4 GHz un barrido son 3 pasos: siempre. A 5,8,
// uno si y otro no, la mitad que en RadioBackend::poll: aqui va en JSON (113 KB; medido en un PC: ~4 ms escribirlo y
// ~2 leerlo, y un movil es varias veces mas lento)
std::atomic<int> g_survey_every{0};
// El video que la pagina aun no ha tomado: con mas, se tira (el ultimo gana, el DSP no espera)
std::atomic<int> g_in_flight{0};
constexpr int kMaxInFlight = 2;

void to_page(const std::string &json) {
  char *p = strdup(json.c_str());
  MAIN_THREAD_ASYNC_EM_ASM({ Module.onEvent(UTF8ToString($0)); _free($0); }, p);
}

// Una copia de la imagen para la pagina. shot: de un piloto, del analizador; si no, el video
void picture_to_page(bool shot, const uint8_t *rgbx, int width, int height, double mhz, double snr_db) {
  const size_t bytes = static_cast<size_t>(width) * height * 4;
  auto *copy = static_cast<uint8_t *>(malloc(bytes));
  if (!copy) return;
  std::memcpy(copy, rgbx, bytes);
  MAIN_THREAD_ASYNC_EM_ASM({
    const pixels = HEAPU8.slice($1, $1 + $2 * $3 * 4);
    _free($1);
    Module.onPicture({shot: !!$0, width: $2, height: $3, mhz: $4, snr: $5, pixels});
  }, shot, copy, width, height, mhz, snr_db);
}

void on_frame(const kp::Frame &f) {
  if (g_in_flight.load() >= kMaxInFlight) return;
  g_in_flight++;
  picture_to_page(false, f.data, f.width, f.height, 0, 0);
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

// los numeros que quedan de la orden
std::vector<double> rest(std::istringstream &in) {
  std::vector<double> v;
  for (double x; in >> x;) v.push_back(x);
  if (!in.eof()) throw std::runtime_error("bad arguments");
  return v;
}

std::string run(const std::string &op, std::istringstream &in) {
  if (op == "close" || op == "idle" || op == "scan" || op == "watch" || op == "test") g_survey_every = 0;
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
    g_radio->set_scan_plan(g_scan_plan);
    g_radio->scan();
    return "scanning";
  }
  if (op == "channels") {
    std::vector<double> analog;
    for (double x; in >> x;) analog.push_back(x);  // hasta "hdz" o el final
    std::vector<double> hdzero;
    if (!in.eof()) {
      in.clear();
      std::string word;
      if (!(in >> word) || word != "hdz") throw std::runtime_error("bad arguments");
      hdzero = rest(in);
    }
    g_scan_plan = scan_plan_for(analog, hdzero);
    return "set";
  }
  if (op == "memory") {
    double seconds = 0;
    args(seconds);
    g_radio->set_survey_memory(seconds);
    return "set";
  }
  if (op == "shots") {
    const std::vector<double> v = rest(in);
    if (v.size() % 2) throw std::runtime_error("bad arguments");
    std::vector<std::pair<double, double>> bands;
    for (size_t i = 0; i < v.size(); i += 2) bands.emplace_back(v[i], v[i + 1]);
    g_radio->set_survey_shots(bands);
    return "set";
  }
  if (op == "gain") {
    double db = -1;
    args(db);
    g_radio->set_gain(db);
    return "set";
  }
  if (op == "survey") {
    double lo = 0, hi = 0;
    args(lo, hi);
    const bool ghz24 = hi < 3000;  // solo el espectro (ELRS), en pasos que la radio puede sintonizar ahi
    g_radio->set_scan_plan(ghz24 ? survey_plan_24(lo, hi) : survey_plan_for(lo, hi));
    if (ghz24) g_radio->survey(lo * 1e6, hi * 1e6, true);
    else g_radio->survey();
    g_survey_every = ghz24 ? 1 : 2;
    return "surveying";
  }
  if (op == "peaks") {
    double mhz = 0;
    args(mhz);
    return peaks(g_radio->survey_spectrum(), g_radio->survey_health().floor_db, mhz);
  }
  if (op == "watchrate") {
    int rate = kRate;
    args(rate);
    g_radio->set_watch_rate(std::max(rate, kRate));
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

void send_survey(int64_t &last_shot_ms) {
  for (const auto &s : g_radio->survey_shots(last_shot_ms)) {
    last_shot_ms = std::max(last_shot_ms, s.t_ms);
    picture_to_page(true, s.rgbx.data(), s.width, s.height, s.mhz, s.snr_db);
  }
  const auto num = [](double v) { return std::isfinite(v) ? v : 0.0; };  // JSON no tiene inf ni nan
  int sweeps = 0;
  const std::vector<fpv::SurveyBin> bins = g_radio->survey_spectrum(&sweeps);
  const fpv::Radio::SurveyHealth health = g_radio->survey_health();
  std::ostringstream o;
  o << "{\"ev\":\"survey\",\"sweeps\":" << sweeps << ",\"floor\":" << num(health.floor_db) << ",\"clipped\":[";
  for (size_t i = 0; i < health.clipping_mhz.size(); i++) o << (i ? "," : "") << health.clipping_mhz[i];
  o << "],\"bins\":[";
  o.precision(9);  // MHz con sus 156,25 kHz
  for (size_t i = 0; i < bins.size(); i++) {
    const auto &b = bins[i];
    o << (i ? ",[" : "[") << b.mhz << ',' << num(b.mean_db) << ',' << num(b.peak_db) << ',' << num(b.duty) << ','
      << b.seq << ',' << num(b.last_peak_db) << ',' << num(b.last_mean_db) << ']';
  }
  o << "]}";
  to_page(o.str());
}

void status_loop() {
  int64_t last_shot_ms = 0;
  for (unsigned n = 1;; n++) {
    std::this_thread::sleep_for(std::chrono::milliseconds(250));
    to_page("{\"ev\":\"status\",\"st\":" + g_radio->status_json() + "}");
    const int every = g_survey_every;
    if (every && n % every == 0) send_survey(last_shot_ms);
  }
}

}  // namespace

extern "C" {

EMSCRIPTEN_KEEPALIVE void radio_init() {
  if (g_radio) return;
  g_radio = std::make_unique<fpv::Radio>(on_frame);
  g_radio->set_max_rate(kRate);
  setupRadio(*g_radio);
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

EMSCRIPTEN_KEEPALIVE void radio_frame_taken() { g_in_flight--; }

}  // extern "C"

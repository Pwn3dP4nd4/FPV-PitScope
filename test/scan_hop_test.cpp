// Cuanto tarda un paso del escaneo en volver a escuchar: el wsdr::Receiver de verdad, con los cambios
// de cmake/kepyur_patches.cmake, sobre un Session y un Stream8822b de mentira (aqui se dan sus simbolos: los .o de wsdrcore
// no se enlazan). Con RxSettings::scan_step el receptor no espera 30 ms por si llega otro ajuste, cambia de canal con
// FastRetune y vacia el USB 2 ms en vez de 30; sin el, o tras un fallo, hace lo de siempre.
// Lo que no prueba: que el chip de verdad lo aguante (solo con el adaptador).
#include <libusb.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <thread>
#include <vector>

#include "receiver.h"
#include "session.h"
#include "stream88xx.h"
#include "stream_cu.h"

namespace {
using Clock = std::chrono::steady_clock;

struct Run {  // un tramo del flujo: como empezo
  Clock::time_point at;
  unsigned drain_ms;
  int hops, tunes;  // cambios de canal hasta entonces
};
std::mutex g_m;
std::vector<Run> g_runs;
std::atomic<int> g_hops{0}, g_tunes{0}, g_banks{0};
std::atomic<bool> g_fault{false};      // el tramo en marcha acaba con un fallo
std::atomic<bool> g_hop_fails{false};  // el proximo cambio rapido falla a medias

bool g_failed = false;
void check(const char *what, bool ok) {
  if (!ok) g_failed = true;
  std::printf("%-76s %s\n", what, ok ? "ok" : "FALLO");
}

bool wait_for(const std::function<bool()> &done) {
  for (int i = 0; i < 2000 && !done(); i++) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  return done();
}
size_t runs() {
  std::lock_guard<std::mutex> l(g_m);
  return g_runs.size();
}
// espera a que haya mas de n tramos y a que el ultimo entregue bancos; devuelve el ultimo
Run next_run(size_t n) {
  const bool started = wait_for([&] { return runs() > n; });
  const int banks = g_banks;
  if (!started || !wait_for([&] { return g_banks > banks + 1; })) {
    check("el flujo sigue", false);
    return {};
  }
  std::lock_guard<std::mutex> l(g_m);
  return g_runs.back();
}
double ms(Clock::duration d) { return std::chrono::duration<double, std::milli>(d).count(); }
}  // namespace

// el registro que mira Reg::alive() tras un fallo: a cero seria un adaptador desenchufado
extern "C" int LIBUSB_CALL libusb_control_transfer(libusb_device_handle *, uint8_t, uint8_t, uint16_t, uint16_t,
                                                  unsigned char *data, uint16_t len, unsigned) {
  std::memset(data, 1, len);
  return len;
}

namespace wsdr {
Session::Session(Logger_t logger) : _log(std::move(logger)), _s(_log) {}
Session::~Session() = default;
void Session::open(const OpenOpts &) {
  _ss = true;
  _reg = std::make_unique<Reg>(nullptr, true);
}
void Session::tune(int, int, int) { g_tunes++; }
void Session::hop(int, int, int) {
  if (g_hop_fails.exchange(false)) throw std::runtime_error("hop");
  g_hops++;
}
StreamStats Stream8822b::run(const std::function<bool(const uint8_t *, const BankInfo &)> &on_bank,
                             const std::atomic<bool> *stop) {
  {
    std::lock_guard<std::mutex> l(g_m);
    g_runs.push_back({Clock::now(), _c.drain_ms, g_hops, g_tunes});
  }
  StreamStats st;
  const std::vector<uint8_t> bank(kBankBytes);
  while (!(stop && *stop)) {
    if (g_fault.exchange(false)) {
      st.error = "fallo de prueba";
      break;
    }
    std::this_thread::sleep_for(std::chrono::microseconds(200));
    g_banks++;
    if (!on_bank(bank.data(), BankInfo{})) break;
  }
  return st;
}
StreamStats Stream8822c::run(const std::function<bool(const uint8_t *, const BankInfo &)> &,
                             const std::atomic<bool> *) {
  return {};
}
}  // namespace wsdr

int main() {
  wsdr::Receiver rx(nullptr);
  wsdr::RxSettings s;
  s.freq = 5650e6;
  s.rate_sel = 1;
  s.allow_gapped = true;
  rx.open(wsdr::kPid8812bu, s, -1, "", 3);  // un fd ya abierto: open() no pregunta a libusb por el puerto
  rx.start([](const uint8_t *, size_t, const wsdr::BankMeta &) {});
  Run before = next_run(0);
  check("el primer tramo vacia el USB 30 ms", before.drain_ms == 30);

  // un ajuste: el tramo que empieza con el y lo que tardo
  double took = 0;
  const auto set = [&](double mhz, bool scan) {
    const size_t n = runs();
    s.freq = mhz * 1e6;
    s.scan_step = scan;
    const auto t0 = Clock::now();
    rx.set(s);
    const Run r = next_run(n);
    took = ms(r.at - t0);
    return r;
  };

  double fastest = 1e9;  // la mejor de varias: el planificador de Windows puede retrasar una
  Run r{};
  for (int i = 1; i <= 5; i++) {
    r = set(5650 + 20 * i, true);
    fastest = std::min(fastest, took);
  }
  std::printf("paso del escaneo: %.1f ms hasta el tramo siguiente\n", fastest);
  check("paso del escaneo: con FastRetune", r.hops == 5 && r.tunes == before.tunes);
  check("paso del escaneo: vacia el USB 2 ms", r.drain_ms == 2);
  check("paso del escaneo: sin esperar 30 ms a otro ajuste", fastest < 20);

  s.allow_gapped = false;  // el mismo paso, otra vez sin huecos (la comprobacion del video)
  r = set(5750, true);
  check("el mismo paso otra vez: sin cambiar de canal", r.hops == 5 && r.tunes == before.tunes && r.drain_ms == 2);

  const size_t n = runs();
  g_fault = true;
  r = next_run(n);
  check("tras un fallo, el tramo siguiente no usa los 2 ms", r.drain_ms != 2);
  r = set(5790, true);
  check("tras un tramo bueno, otra vez 2 ms", r.drain_ms == 2);

  g_hop_fails = true;
  r = set(5810, true);
  check("si el cambio rapido falla, se repite y vacia 30 ms", r.hops == 7 && r.drain_ms != 2);

  r = set(5830, false);  // ver un canal
  std::printf("ver un canal: %.1f ms hasta el tramo siguiente\n", took);
  check("ver un canal: el cambio completo y 30 ms", r.tunes == before.tunes + 1 && r.drain_ms == 30);
  check("ver un canal: espera por si llega otro ajuste", took >= 29);
  rx.stop();
  std::printf("%s\n", g_failed ? "FALLA" : "OK");
  return g_failed ? 1 : 0;
}

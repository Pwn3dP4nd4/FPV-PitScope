// fpv::Radio (src/radio/radio.cpp) con un wsdr::Receiver de mentira, sin adaptador, en dos casos que radio_sim no puede
// provocar (siempre empieza seq de cero al reiniciar, y sus ordenes llegan cuando quieren):
//   - una orden que llega mientras se procesa el ultimo paso de un escaneo o de un barrido
//   - un reinicio del flujo en mitad de la captura de un paso: wsdr cambia gen y sigue con seq (BankMeta)
//   - un flujo continuo que se reinicia siempre antes de acabar la captura (8812BU a 40 MS/s en algunos puertos USB 3)
//   radio_stream_test fm.cs16     (digital_scan_test --write fm.cs16 fm 5769 20); sale con 1 si algo falla
// Para dar la orden justo en el ultimo paso se usa el log: "scan: ... VIDEO" sale en el hilo DSP, sin bloqueos, despues
// de comprobar la senal y antes de acabar el paso.
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <functional>
#include <random>
#include <string>
#include <thread>
#include <vector>

#include "log.h"
#include "radio.h"
#include "receiver.h"
#include "stream88xx.h"

namespace {
std::vector<int16_t> g_rec;                // I,Q (valor << 4), 40 MS/s
std::atomic<bool> g_break_run{false};      // cada flujo nuevo se estropea y se reinicia una vez
std::atomic<bool> g_break_always{false};  // un flujo continuo se reinicia cada kBreakEvery bancos, sin fin
constexpr int kBreakEvery = 150;           // medido con el 8812BU en AMD 1022:43D5: falla antes del banco ~200
constexpr int kGoodBanks = 120;            // 40 de espera + 59 del espectro (12 ms) y algunos de la captura
constexpr int kNoiseBanks = 350;           // ~72 ms sin senal: el reinicio, a ~2 ms de acabar la captura (90 ms)
constexpr double kMHz = 5770;              // el centro de la grabacion: el VTX esta en 5769
}  // namespace

namespace wsdr {
const char *rx_state_name(RxState) { return "streaming"; }
Receiver::Receiver(Logger_t log) : _log(std::move(log)) {}
Receiver::~Receiver() { close(); }
void Receiver::open(uint16_t pid, const RxSettings &initial, int, const std::string &, int) {
  _set = initial;
  _caps = {};
  _caps.pid = pid;
  _caps.superspeed = true;
  _caps.min_rate_sel = 1;
  _open = true;
}
void Receiver::close() {
  stop();
  _open = false;
}
void Receiver::start(BankSink sink) {
  _sink = std::move(sink);
  _active = true;
  _worker = std::thread([this] { worker(); });
}
void Receiver::stop() {
  _active = false;
  if (_worker.joinable()) _worker.join();
}
void Receiver::set(const RxSettings &s) {
  std::lock_guard<std::mutex> l(_m);
  _set = s;
  _restart = true;
}
RxSettings Receiver::settings() const {
  std::lock_guard<std::mutex> l(_m);
  return _set;
}
RxStatus Receiver::status() const {
  std::lock_guard<std::mutex> l(_m);
  RxStatus s = _st;
  s.running = _active;
  return s;
}
void Receiver::worker() {
  std::mt19937 rng(7);
  std::normal_distribution<float> nd(0, 3);
  const size_t N = Stream8822b::kBankSamples;
  std::vector<uint8_t> bank(N * 8);
  size_t pos = 0;
  int run_banks = 0;
  bool broken = false;  // este flujo ya se ha reiniciado
  BankMeta m;           // seq no vuelve a cero: cuenta desde start(), como en wsdr
  while (_active) {
    {
      std::lock_guard<std::mutex> l(_m);
      if (_restart.exchange(false) || m.gen == 0) {
        m.gen = ++_gen;
        m.fs = rate_of(_set.rate_sel);
        m.centre_hz = _set.freq;
        m.gapped = _set.allow_gapped;
        run_banks = 0;
        broken = false;
      }
    }
    if (g_break_always && !m.gapped && run_banks > 0 && run_banks % kBreakEvery == 0) m.gen = ++_gen;
    if (g_break_run && !broken && run_banks == kGoodBanks + kNoiseBanks) {
      m.gen = ++_gen;
      broken = true;
    }
    const bool noise = g_break_run && !broken && run_banks >= kGoodBanks;
    run_banks++;
    for (size_t i = 0; i < N; i++) {
      const float re = (noise ? 0 : g_rec[pos] / 16.f) + nd(rng), im = (noise ? 0 : g_rec[pos + 1] / 16.f) + nd(rng);
      pos = (pos + 2) % g_rec.size();
      const uint64_t w = static_cast<uint64_t>(static_cast<int>(re) & 0xFFF) |
                         (static_cast<uint64_t>(static_cast<int>(im) & 0xFFF) << 12);
      std::memcpy(bank.data() + 8 * i, &w, 8);
    }
    _sink(bank.data(), bank.size(), m);
    m.seq++;
    // mas despacio que en la realidad, para que la radio no pierda ninguno (su hueco en seq tambien cortaria la captura)
    std::this_thread::sleep_for(std::chrono::microseconds(500));
  }
}
}  // namespace wsdr

namespace {
int failures = 0;
void check(bool ok, const std::string &what) {
  std::printf("%-76s %s\n", what.c_str(), ok ? "ok" : "FALLO");
  if (!ok) failures++;
}

std::function<void()> g_order;  // se da una vez, en el primer "VIDEO" (se pone antes de empezar el escaneo)
std::atomic<bool> g_armed{false};
void on_log(kp::LogLevel, const char *line) {
  if (std::strstr(line, "-> VIDEO") && g_armed.exchange(false)) g_order();
}

bool wait_for(const std::function<bool()> &done, int seconds) {
  for (int i = 0; i < seconds * 20; i++) {
    if (done()) return true;
    std::this_thread::sleep_for(std::chrono::milliseconds(50));
  }
  return done();
}

bool has(const std::string &status, const char *text) {
  return status.find(text) != std::string::npos;
}

// un plan de un solo paso (es el ultimo) con un VTX; la orden llega mientras se procesa
void order_in_last_step(const char *what, bool survey, const std::function<void(fpv::Radio &)> &order,
                        const char *expect) {
  fpv::Radio radio([](const kp::Frame &) {});
  radio.open(-1);
  radio.set_scan_plan({kMHz * 1e6});
  g_order = [&] { order(radio); };
  g_armed = true;
  if (survey) radio.survey();
  else radio.scan();
  const bool given = wait_for([] { return !g_armed; }, 20);
  check(given, std::string(what) + ": la orden llega en el ultimo paso");
  std::this_thread::sleep_for(std::chrono::seconds(1));
  const std::string st = radio.status_json();
  check(given && has(st, expect), std::string(what) + ": se cumple");
  g_armed = false;
}
}  // namespace

int main(int argc, char **argv) {
  if (argc != 2) {
    std::fprintf(stderr, "uso: radio_stream_test fm.cs16\n");
    return 2;
  }
  FILE *f = std::fopen(argv[1], "rb");
  if (!f) {
    std::fprintf(stderr, "no se puede abrir %s\n", argv[1]);
    return 2;
  }
  std::vector<int16_t> buf(1 << 16);
  for (size_t n; (n = std::fread(buf.data(), 2, buf.size(), f)) > 0;) g_rec.insert(g_rec.end(), buf.begin(), buf.begin() + n);
  std::fclose(f);
  if (g_rec.size() < 2 || g_rec.size() % 2) {
    std::fprintf(stderr, "grabacion incorrecta\n");
    return 2;
  }
  kp::set_log_sink(on_log);

  order_in_last_step("escaneo, parar", false, [](fpv::Radio &r) { r.idle(); }, "\"mode\":\"idle\"");
  order_in_last_step("escaneo, ver otro canal", false, [](fpv::Radio &r) { r.watch(5880e6); }, "\"watch_hz\":5.88e+09");
  order_in_last_step("analizador, parar", true, [](fpv::Radio &r) { r.idle(); }, "\"mode\":\"idle\"");
  // sin otra orden, el escaneo acaba viendo el VTX que ha encontrado
  order_in_last_step("escaneo, sin otra orden", false, [](fpv::Radio &) {}, "\"mode\":\"watch\"");

  {
    g_break_run = true;
    fpv::Radio radio([](const kp::Frame &) {});
    radio.open(-1);
    radio.set_scan_plan({kMHz * 1e6});
    radio.scan();
    const bool done = wait_for([&] { return !has(radio.status_json(), "\"mode\":\"scan\""); }, 20);
    check(done, "reinicio en mitad de la captura: el escaneo acaba");
    check(done && radio.pilots().size() == 1, "reinicio en mitad de la captura: encuentra el VTX");
  }

  // el paso que comprueba un VTX necesita ~550 bancos seguidos (espera, espectro y 90 ms de captura); si el flujo
  // continuo nunca llega (medido: 89 reinicios en 30 s y ningun barrido), el paso se deja y el resto sigue
  g_break_run = false;
  g_break_always = true;
  {
    fpv::Radio radio([](const kp::Frame &) {});
    radio.open(-1);
    radio.set_scan_plan({kMHz * 1e6});
    radio.scan();
    const bool done = wait_for([&] { return !has(radio.status_json(), "\"mode\":\"scan\""); }, 20);
    check(done, "flujo continuo que siempre se reinicia: el escaneo acaba");
  }
  {
    fpv::Radio radio([](const kp::Frame &) {});
    radio.open(-1);
    radio.set_scan_plan({kMHz * 1e6});
    radio.survey();
    const bool swept = wait_for([&] { return has(radio.status_json(), "\"sweeps\":2"); }, 20);
    check(swept, "flujo continuo que siempre se reinicia: el analizador sigue barriendo");
  }
  g_break_always = false;

  std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
  return failures ? 1 : 0;
}

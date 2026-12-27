// fpv::Radio (src/radio/radio.cpp) con un wsdr::Receiver de mentira, sin adaptador, en dos casos que radio_sim no puede
// provocar (siempre empieza seq de cero al reiniciar, y sus ordenes llegan cuando quieren):
//   - una orden que llega mientras se procesa el ultimo paso de un escaneo o de un barrido
//   - un reinicio del flujo en mitad de la captura de un paso: wsdr cambia gen y sigue con seq (BankMeta)
//   - un flujo continuo que se reinicia siempre antes de acabar la captura (8812BU a 40 MS/s en algunos puertos USB 3)
//   - un VTX que se debilita en mitad del analisis (g_noise)
//   - los bancos de antes de un cambio que llegan despues de pedirlo (g_late_banks)
//   radio_stream_test fm.cs16     (digital_scan_test --write fm.cs16 fm 5769 20); sale con 1 si algo falla
// Para dar la orden justo en el ultimo paso se usa el log: "scan: ... VIDEO" sale en el hilo DSP, sin bloqueos, despues
// de comprobar la senal y antes de acabar el paso.
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <mutex>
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
std::mutex g_set_m;
wsdr::RxSettings g_set;                    // lo ultimo que la radio pidio al receptor (Receiver::set)
std::atomic<bool> g_break_always{false};  // un flujo continuo se reinicia cada g_break_every bancos, sin fin
constexpr int kBreakEvery = 150;           // medido con el 8812BU en AMD 1022:43D5: falla antes del banco ~200
std::atomic<int> g_break_every{kBreakEvery};
constexpr int kGoodBanks = 120;            // 40 de espera + 59 del espectro (12 ms) y algunos de la captura
constexpr int kNoiseBanks = 350;           // ~72 ms sin senal: el reinicio, a ~2 ms de acabar la captura (90 ms)
constexpr double kMHz = 5770;              // el centro de la grabacion: el VTX esta en 5769
std::vector<wsdr::RxSettings> g_asked;      // todo lo que ha pedido, en orden (con g_set_m)
std::atomic<int> g_wide{0};                // flujos pedidos a 40 MS/s seguidos (no a huecos)
std::atomic<bool> g_close{false};          // un VTX muy cerca: con ganancia fija satura, menos cuanto mas baja
std::atomic<float> g_close_db{0};          // g_close: su nivel, respecto al que solo cabe con 0 dB
std::atomic<float> g_gapped_gain{0};       // la ganancia del ultimo flujo a huecos
// Los bancos que el flujo viejo aun da tras un set(). En WebAssembly la radio tarda mas en analizar el paso y se le
// juntan en la cola los de ese rato: mas que los de la espera (kSettleBanks, 40), y su reinicio contaba como un fallo
std::atomic<int> g_late_banks{0};
std::atomic<float> g_noise{3};             // ruido anadido (desviacion); la grabacion trae el suyo, a 20 dB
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
  {
    std::lock_guard<std::mutex> g(g_set_m);
    g_set = s;
    g_asked.push_back(s);
  }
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
  std::normal_distribution<float> nd(0, 1);
  const size_t N = Stream8822b::kBankSamples;
  std::vector<uint8_t> bank(N * 8);
  size_t pos = 0;
  int run_banks = 0;
  bool broken = false;  // este flujo ya se ha reiniciado
  float gain = 1;       // g_close
  bool half = false;    // a 20 MS/s: una muestra por cada dos de la grabacion
  int late = 0;         // g_late_banks: los que faltan para atender el set()
  BankMeta m;           // seq no vuelve a cero: cuenta desde start(), como en wsdr
  auto next = std::chrono::steady_clock::now();
  while (_active) {
    {
      std::lock_guard<std::mutex> l(_m);
      if (m.gen == 0 || (_restart && late-- <= 0)) {
        _restart = false;
        late = g_late_banks;
        m.gen = ++_gen;
        m.fs = rate_of(_set.rate_sel);
        // a 20 MS/s, como el chip: centro en la rejilla de 5 MHz (aqui, el de la grabacion) y lo que falta, en shift
        half = _set.rate_sel == 2;
        m.centre_hz = half ? kMHz * 1e6 : _set.freq;
        m.shift_hz = _set.freq - m.centre_hz;
        m.gapped = _set.allow_gapped;
        gain = g_close && !_set.agc ? std::pow(10.f, (static_cast<float>(_set.gain_db) + g_close_db) / 20) : 1;
        if (m.gapped) g_gapped_gain = static_cast<float>(_set.gain_db);
        else if (!half) g_wide++;
        run_banks = 0;
        broken = false;
      }
    }
    if (g_break_always && !m.gapped && !half && run_banks > 0 && run_banks % g_break_every == 0) m.gen = ++_gen;
    if (g_break_run && !broken && run_banks == kGoodBanks + kNoiseBanks) {
      m.gen = ++_gen;
      broken = true;
    }
    const bool noise = g_break_run && !broken && run_banks >= kGoodBanks;
    run_banks++;
    for (size_t i = 0; i < N; i++) {
      const float k = noise ? 0 : gain / 16.f, sd = g_noise;
      float re = 0, im = 0;
      for (int j = half ? 2 : 1; j > 0; j--) {
        re += (half ? k / 2 : k) * g_rec[pos];
        im += (half ? k / 2 : k) * g_rec[pos + 1];
        pos = (pos + 2) % g_rec.size();
      }
      re = std::clamp(re + sd * nd(rng), -2047.f, 2047.f);
      im = std::clamp(im + sd * nd(rng), -2047.f, 2047.f);
      const uint64_t w = static_cast<uint64_t>(static_cast<int>(re) & 0xFFF) |
                         (static_cast<uint64_t>(static_cast<int>(im) & 0xFFF) << 12);
      std::memcpy(bank.data() + 8 * i, &w, 8);
    }
    _sink(bank.data(), bank.size(), m);
    m.seq++;
    // mas despacio que en la realidad, para que la radio no pierda ninguno (su hueco en seq tambien cortaria la captura).
    // Con su reloj, no un sleep_for por banco: en la CI de Windows cada espera corta dura mucho mas (medido: 3 barridos
    // con la captura larga, 1,1 s aqui y mas de 37 s alli); asi va a rafagas cortas, pero la media es la misma
    next += std::chrono::microseconds(500);
    std::this_thread::sleep_until(next);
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
std::atomic<int> g_checks{0}, g_videos{0}, g_pictures{0}, g_skips{0}, g_restarts{0};  // lineas del log, para explicar un fallo
void on_log(kp::LogLevel, const char *line) {
  if (std::strstr(line, "-> VIDEO") && g_armed.exchange(false)) g_order();
  if (std::strstr(line, "-> VIDEO")) g_videos++;
  if (std::strstr(line, " hump ")) g_checks++;
  if (std::strstr(line, "picture taken")) g_pictures++;
  if (std::strstr(line, "skipped")) g_skips++;
  if (std::strstr(line, "restart")) g_restarts++;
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
    // HDZero (src/radio/hdz_watch.h): siempre 40 MS/s y ganancia fija (12 dB si es automatica, como kepyur); el
    // analogico de despues, como antes (la tasa elegida, AGC del chip). Los bancos tarde y los paquetes que no llegan los
    // entrega wifi-sdr a 40 MS/s en continuo (StreamCfg::late_ok_us, desde 7619def): el estado los cuenta
    fpv::Radio radio([](const kp::Frame &) {});
    radio.open(-1);
    const auto last = [] {
      std::lock_guard<std::mutex> l(g_set_m);
      return g_set;
    };
    radio.set_watch_rate(2);  // el usuario ve el analogico a 20 MS/s
    radio.watch(5658e6, fpv::VideoKind::Hdzero);
    // el estado cambia con la orden; el receptor, cuando el hilo DSP la atiende
    bool ok = wait_for([&] { return has(radio.status_json(), "\"kind\":\"hdzero\"") && last().freq == 5658e6; }, 5);
    const auto h = last();
    check(ok && has(radio.status_json(), "\"watch_msps\":40"), "HDZero: el estado lo dice, a 40 MS/s");
    check(has(radio.status_json(), "\"late_banks\":0,\"missing_packets\":0"),
          "HDZero: el estado cuenta bancos tarde y paquetes que faltan");
    check(h.rate_sel == 1 && !h.agc && h.gain_db == 12, "HDZero: 40 MS/s y ganancia fija de 12 dB");
    radio.set_gain(20);
    radio.watch(5658e6, fpv::VideoKind::Hdzero);
    wait_for([&] { return last().gain_db == 20; }, 5);
    check(!last().agc && last().gain_db == 20, "HDZero con ganancia fija elegida: esa");
    radio.set_gain(-1);
    radio.watch(5769e6);
    ok = wait_for([&] { return has(radio.status_json(), "\"kind\":\"analog\"") && last().freq == 5769e6; }, 5);
    const auto a = last();
    check(ok && a.rate_sel == 2 && a.agc, "analogico despues: 20 MS/s, AGC");
  }

  {
    // escanear viendo HDZero: el VTX analogico que encuentra se ve como analogico. Antes heredaba el tipo de lo que se
    // veia y lo decodificaba como HDZero: sin imagen hasta elegir el canal a mano
    fpv::Radio radio([](const kp::Frame &) {});
    radio.open(-1);
    radio.set_scan_plan({kMHz * 1e6});
    radio.watch(5658e6, fpv::VideoKind::Hdzero);
    wait_for([&] { return has(radio.status_json(), "\"kind\":\"hdzero\""); }, 5);
    radio.scan();
    const bool found = wait_for([&] {
      const std::string st = radio.status_json();
      return has(st, "\"mode\":\"watch\"") && has(st, "\"locked\":true");
    }, 20);
    check(found && has(radio.status_json(), "\"kind\":\"analog\""), "escaneo viendo HDZero: el VTX analogico, enganchado");
    // sin encontrar nada vuelve a lo de antes, con su tipo
    radio.watch(5658e6, fpv::VideoKind::Hdzero);
    g_noise = 400;
    radio.scan();
    const bool back = wait_for([&] {
      const std::string st = radio.status_json();
      return has(st, "\"mode\":\"watch\"") && has(st, "\"watch_hz\":5.658e+09");
    }, 20);
    check(back && has(radio.status_json(), "\"kind\":\"hdzero\""), "escaneo viendo HDZero, sin nada: vuelve a HDZero");
    g_noise = 3;
    // al cambiar de canal, el estado no dice que el nuevo engancha con lo que se midio en el de antes
    radio.watch(5769e6);
    const bool was = wait_for([&] { return has(radio.status_json(), "\"locked\":true"); }, 10);
    radio.watch(5880e6);
    const std::string st = radio.status_json();
    check(was && has(st, "\"locked\":false") && has(st, "\"fps\":0,"), "otro canal: el estado empieza de cero");
  }

  {
    // los pasos del escaneo piden el cambio de frecuencia rapido (RxSettings::scan_step, test/scan_hop_test.cpp); ver
    // un canal, no: ahi la espera por si llega otro ajuste ahorra reinicios
    fpv::Radio radio([](const kp::Frame &) {});
    radio.open(-1);
    radio.set_scan_plan({5690e6, kMHz * 1e6});
    {
      std::lock_guard<std::mutex> l(g_set_m);
      g_asked.clear();
    }
    radio.scan();
    const bool done = wait_for([&] { return has(radio.status_json(), "\"mode\":\"watch\""); }, 20);
    wait_for([] {
      std::lock_guard<std::mutex> l(g_set_m);
      return !g_asked.empty() && !g_asked.back().scan_step;
    }, 5);
    std::lock_guard<std::mutex> l(g_set_m);
    const auto slow = std::count_if(g_asked.begin(), g_asked.end(), [](const auto &r) { return !r.scan_step; });
    check(done && g_asked.size() >= 3 && slow == 1, "escaneo: cada paso, con el cambio rapido");
    check(done && !g_asked.back().scan_step, "al acabar, ver el canal: con el cambio normal");
  }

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
  // con imagenes del VTX pedidas (la carrera), su paso captura 130 ms (~790 bancos seguidos) en vez de 90 (~550): un
  // flujo que aguanta los 90 ms pero no los 130 no debe hacer que se salte el paso y se deje de ver al piloto
  g_break_every = 650;
  {
    fpv::Radio radio([](const kp::Frame &) {});
    radio.open(-1);
    radio.set_scan_plan({kMHz * 1e6});
    radio.set_survey_shots({{5764, 5774}});
    radio.survey();
    g_videos = g_pictures = g_skips = g_restarts = 0;
    const auto t0 = std::chrono::steady_clock::now();
    const bool swept = wait_for([&] { return has(radio.status_json(), "\"sweeps\":3"); }, 30);
    const size_t pilots = radio.pilots().size();
    std::printf("%s, %.1f s, %zu piloto(s); lineas: %d VIDEO, %d picture taken, %d skipped, %d restart\n",
                swept ? "3 barridos" : "sin 3 barridos",
                std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count(), pilots, g_videos.load(),
                g_pictures.load(), g_skips.load(), g_restarts.load());
    std::fflush(stdout);
    check(swept && pilots == 1, "imagenes pedidas y un flujo que no aguanta su captura larga: el VTX se sigue viendo");
  }
  g_break_every = kBreakEvery;
  {
    // WebUSB en Chrome en Windows (medido con el 8812BU, 2026-12-24): a 40 MS/s seguidos no llega, a 20 si. El analizador
    // veia el VTX en el espectro (47 dB) y no lo listaba nunca
    fpv::Radio radio([](const kp::Frame &) {});
    radio.set_max_rate(2);
    radio.open(-1);
    radio.set_scan_plan({kMHz * 1e6});
    radio.set_survey_shots({{5764, 5774}, {5755, 5761}});  // el segundo, sin VTX: dos candidatos en el paso
    g_skips = g_checks = 0;
    radio.survey();
    const bool swept = wait_for([&] { return has(radio.status_json(), "\"sweeps\":2"); }, 20);
    const auto p = radio.pilots();
    check(swept && p.size() == 1 && std::fabs(p[0].mhz - 5769) < 1.5, "enlace de 20 MS/s: el analizador lista el VTX");
    check(swept && g_skips == 0, "enlace de 20 MS/s: ningun paso se salta");
    check(swept && g_checks >= 4, "enlace de 20 MS/s: comprueba los dos candidatos del paso");
    check(radio.survey_shots().size() == 1, "enlace de 20 MS/s: con su imagen");
    g_restarts = 0;
    radio.watch(5769e6);
    const bool locked = wait_for([&] { return has(radio.status_json(), "\"locked\":true"); }, 10);
    check(locked && has(radio.status_json(), "\"watch_msps\":20") && g_restarts == 0,
          "enlace de 20 MS/s: y se ve a 20 desde el principio");
  }
  g_break_every = kBreakEvery;  // a 40 MS/s seguidos no acaba ningun paso
  struct Near {
    const char *name;
    bool close;
    float level_db;   // g_close_db
    int late_banks;   // g_late_banks
    float gain_db;    // la ganancia con la que el paso ya no satura
  };
  // Los dos ultimos, con bancos de antes del cambio de ganancia aun por llegar. Con pocos mas que los de la espera, el
  // reinicio del cambio contaba como un fallo del flujo, y al tercero se saltaba el paso; con muchos mas, el espectro
  // salia de ellos, saturados, y se bajaba la ganancia otra vez sin haber probado la nueva
  for (const Near &c : {Near{"", false, 0, 0, 30}, Near{", VTX muy cerca", true, 0, 45, 0},
                        Near{", VTX cerca", true, -20, 100, 20}}) {
    // el escaneo, igual: en Chrome pedia 40 MS/s seguidos y saltaba los pasos con algo que comprobar
    const std::string what = std::string("enlace de 20 MS/s, escaneo") + c.name + ": ";
    fpv::Radio radio([](const kp::Frame &) {});
    radio.set_max_rate(2);
    radio.open(-1);
    radio.set_scan_plan({kMHz * 1e6});
    g_close = c.close;
    g_close_db = c.level_db;
    g_late_banks = c.late_banks;
    g_skips = g_wide = 0;
    radio.scan();
    const bool locked = wait_for([&] {
      const std::string st = radio.status_json();
      return has(st, "\"mode\":\"watch\"") && has(st, "\"locked\":true");
    }, 20);
    const auto p = radio.pilots();
    check(p.size() == 1 && std::fabs(p[0].mhz - 5769) < 1.5, what + "lista el VTX");
    check(locked && has(radio.status_json(), "\"watch_msps\":20"), what + "y acaba viendolo, a 20");
    check(g_skips == 0 && g_wide == 0, what + "sin saltar pasos ni pedir 40 MS/s seguidos");
    if (c.close) check(g_gapped_gain == c.gain_db, what + "el paso que satura, otra vez con la ganancia justa");
    g_close = false;
    g_late_banks = 0;
  }
  g_break_always = false;
  {
    // un VTX fuerte y cerca: su paso se ha comprobado una vez y luego el flujo continuo falla siempre (medido con el
    // 8812BU: R1 a 53 dB, saltado en 13 de ~16 barridos). La pasada con huecos aun ve su joroba: sigue en la lista,
    // y no deja el canal a la memoria de WiFi del recomendador (channel_advisor.cpp) como "red WiFi en uso"
    fpv::Radio radio([](const kp::Frame &) {});
    radio.open(-1);
    radio.set_scan_plan({kMHz * 1e6});
    radio.survey();
    const bool seen = wait_for([&] { return radio.pilots().size() == 1; }, 20);
    check(seen, "VTX cuyo paso luego se salta: primero se lista");
    g_skips = 0;
    g_break_always = true;
    // los primeros kSurveyRecheckSweeps barridos no se comprueba otra vez (ni se salta); despues, se salta en cada uno.
    // Sin tiempo fijo (en la CI de Windows, 8 s no llegaban al primer salto): mas de kSurveyLostSweeps barridos
    // saltados seguidos y mas de 3 s (los barridos cuentan como de 1 s como minimo) desde el primero
    const bool skipping = wait_for([] { return g_skips > 0; }, 40);
    const int first = g_skips;
    const auto t0 = std::chrono::steady_clock::now();
    const bool skipped = skipping && wait_for([&] {
      return g_skips >= first + 4 && std::chrono::steady_clock::now() - t0 > std::chrono::seconds(4);
    }, 40);
    check(skipped, "VTX cuyo paso luego se salta: se salta");
    check(seen && radio.pilots().size() == 1, "VTX cuyo paso luego se salta: sigue en la lista");
    g_break_always = false;
  }

  // el video de un fijado empeora en plena carrera: cada comprobacion nueva da su SNR, aunque sea mucho mas flojo. Si
  // se quedaba el del primer avistamiento, la carrera no veia empeorar nada (medido con el adaptador, 2026-12-03: R1
  // comprobado a 20 dB y el estado seguia en 42,4)
  {
    fpv::Radio radio([](const kp::Frame &) {});
    radio.open(-1);
    radio.set_scan_plan({kMHz * 1e6});
    radio.set_survey_shots({{5764, 5774}});
    radio.survey();
    const auto snr = [&] { const auto p = radio.pilots(); return p.empty() ? 0.f : p[0].snr_db; };
    const bool seen = wait_for([&] { return has(radio.status_json(), "\"sweeps\":2") && snr() > 0; }, 30);
    const float strong = snr();
    g_noise = 40;  // el suelo sube por encima del de la grabacion: la SNR baja
    const bool swept = wait_for([&] { return has(radio.status_json(), "\"sweeps\":5"); }, 30);
    const float weak = snr();
    std::printf("SNR del VTX: %.1f dB -> %.1f dB\n", strong, weak);
    check(seen && swept && weak > 0 && weak < strong - 6, "el VTX se debilita: su SNR baja con el");
    g_noise = 3;
  }

  std::printf("\n%s\n", failures ? "HAY FALLOS" : "todo bien");
  return failures ? 1 : 0;
}
